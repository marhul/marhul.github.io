// Naviják lanka se zpětnou vazbou z enkodéru, ESP8266 (Wemos D1 mini) + A4988.
// Knihovny: jen ty, které jsou součástí balíčku ESP8266 pro Arduino.
#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include "config.h"
#include "quadrature.h"
#include "calib.h"
#include "motion.h"
#include "sequence.h"
#include "page.h"

static_assert(PIN_STEP < 16 && PIN_DIR < 16, "STEP a DIR musi byt na GPIO 0-15");
static_assert(PIN_ENC_A < 16 && PIN_ENC_B < 16, "Enkoder musi byt na GPIO 0-15 (preruseni)");

// ---------------------------------------------------------------- nastavení
struct Settings {
  uint32_t magic;
  float mmPerRev, stepsPerMm, maxTravel, vMax, accel;
  float h0, minHeight;                    // režim výšky: výška radaru v nule, nejnižší výška
  int8_t encDir, motorDir, hasHome, heightMode;
  char apPass[16], ssid[33], pass[65];
  uint32_t crc;
};
static const uint32_t MAGIC = 0x4E415632;
static Settings cfg;

static uint32_t crc32(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFF;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320 & -(c & 1));
  }
  return ~c;
}

// ---------------------------------------------------------------- enkodér
static Quadrature quad;

static ALWAYS_INLINE uint8_t readAB() {
  uint32_t in = GPI;
  return (((in >> PIN_ENC_A) & 1) << 1) | ((in >> PIN_ENC_B) & 1);
}
static void IRAM_ATTR onEncoder() { quad.update(readAB()); }

static int32_t zeroCount = 0;
static float zeroMm = 0;
static float revs() { return (float)(cfg.encDir * quad.count) / ENC_CPR; }
static float position() {
  return (float)(cfg.encDir * (quad.count - zeroCount)) * cfg.mmPerRev / ENC_CPR + zeroMm;
}
// Uživatel zadává buď odvinutou délku, nebo výšku radaru nad podlahou.
// Výška = výška v horní poloze minus odvinutá délka. Převod je stejný oběma směry.
static float convert(float x) { return cfg.heightMode ? cfg.h0 - x : x; }
static float toPos(float user) {
  float p = convert(user);
  if (p < 0 && p > -0.01f) p = 0;                      // zaokrouhlení na horním dorazu
  return p;
}
static void setPosition(float mm) { zeroCount = quad.count; zeroMm = mm; }

// ---------------------------------------------------------------- krokování
// Kroky vydává časovač 1. Hlavní smyčka mu dává rychlost a příděl kroků.
// Když se smyčka zasekne, příděl dojde a motor se sám zastaví.
static const uint32_t TICKS_PER_S = 5000000;  // 80 MHz / 16
static const uint32_t PULSE_TICKS = 15;       // 3 us
static volatile uint32_t stepInterval = 0;    // 0 = stát
static volatile int32_t stepBudget = 0;
static volatile int32_t stepCount = 0;
static volatile int8_t wantDir = 1;
static int8_t outDir = 0;
static bool stepHigh = false;

static void IRAM_ATTR onStepTimer() {
  if (stepHigh) {
    GPOC = 1u << PIN_STEP;
    stepHigh = false;
    uint32_t iv = stepInterval;
    timer1_write(iv > 2 * PULSE_TICKS ? iv - PULSE_TICKS : 5000);
    return;
  }
  if (stepInterval == 0 || stepBudget <= 0) { timer1_write(5000); return; }  // za 1 ms znovu
  if (outDir != wantDir) {
    outDir = wantDir;
    if (outDir > 0) GPOS = 1u << PIN_DIR; else GPOC = 1u << PIN_DIR;
    timer1_write(100);                                                       // 20 us na ustálení
    return;
  }
  GPOS = 1u << PIN_STEP;
  stepHigh = true;
  stepCount = stepCount + outDir;
  stepBudget = stepBudget - 1;
  timer1_write(PULSE_TICKS);
}

static void setSpeed(float mmps) {
  float sps = fabsf(mmps) * cfg.stepsPerMm;
  if (sps < 1) { stepInterval = 0; return; }
  if (sps > MAX_STEP_RATE) sps = MAX_STEP_RATE;
  noInterrupts();
  wantDir = (mmps > 0 ? 1 : -1) * cfg.motorDir;
  stepInterval = (uint32_t)(TICKS_PER_S / sps);
  stepBudget = (int32_t)(sps * 0.1f) + 1;                                     // nejvýš 100 ms dopředu
  interrupts();
}
static float motorMm() { return (float)(cfg.motorDir * stepCount) / cfg.stepsPerMm; }

// ---------------------------------------------------------------- stav
static Motion motion;
static Calibration calib;
static Sequence seq;
static bool motorOn = false;
static bool seqMoving = false;
static int seqSent = -1;      // na který bod řady už byl vydán povel k jízdě
static ESP8266WebServer server(80);

static void motorEnable(bool on) { motorOn = on; digitalWrite(PIN_EN, on ? LOW : HIGH); }

static void applySettings() {
  motion.cfg.vMax = cfg.vMax;
  motion.cfg.accel = cfg.accel;
  motion.cfg.maxTravel = cfg.heightMode ? min(cfg.maxTravel, cfg.h0 - cfg.minHeight) : cfg.maxTravel;
  motion.cfg.hasHome = cfg.hasHome;
}
static void saveSettings() {
  cfg.crc = crc32((const uint8_t*)&cfg, offsetof(Settings, crc));
  EEPROM.put(0, cfg);
  EEPROM.commit();
}
static void loadSettings() {
  EEPROM.begin(sizeof(Settings));
  EEPROM.get(0, cfg);
  if (cfg.magic == MAGIC && cfg.crc == crc32((const uint8_t*)&cfg, offsetof(Settings, crc))) return;
  memset(&cfg, 0, sizeof cfg);
  cfg.magic = MAGIC;
  cfg.mmPerRev = DEF_MM_PER_REV; cfg.stepsPerMm = DEF_STEPS_PER_MM;
  cfg.maxTravel = DEF_MAX_TRAVEL; cfg.minHeight = DEF_MIN_HEIGHT; cfg.vMax = DEF_V_MAX; cfg.accel = DEF_ACCEL;
  cfg.encDir = 1; cfg.motorDir = 1; cfg.hasHome = 1;
  static const char abc[] = "abcdefghjkmnpqrstuvwxyz23456789";
  for (int i = 0; i < 10; i++) cfg.apPass[i] = abc[os_random() % (sizeof abc - 1)];
  saveSettings();
}

static bool homeSwitch() {   // NC kontakt: rozpojeno (sepnutý koncák i přerušený kabel) = HIGH
  static uint8_t n = 0;
  static bool st = false;
  bool raw = digitalRead(PIN_HOME) == HIGH;
  n = raw == st ? 0 : n + 1;
  if (n >= 3) { st = raw; n = 0; }
  return st;
}

// ---------------------------------------------------------------- příkazy
// Stejné příkazy platí pro sériovou linku i pro web.
static String err(const char* e) { return e ? String("CHYBA: ") + e : String("ok"); }

static String wifiInfo() {
  String s;
  if (WiFi.getMode() == WIFI_AP) s = String("AP 'Navijak', heslo '") + cfg.apPass + "', http://" + WiFi.softAPIP().toString();
  else s = String("sit '") + cfg.ssid + "', http://" + WiFi.localIP().toString();
  return s;
}

static bool number(const String& s, float& out) {
  String c = s; c.trim(); c.replace(',', '.');
  if (!c.length()) return false;
  char* end;
  out = strtod(c.c_str(), &end);
  return *end == 0 && isfinite(out);
}

static String setValue(const String& key, float x) {
  if (key == "mmrev")        { if (!(x >= 20 && x <= 1000)) return err("20 az 1000"); cfg.mmPerRev = x; }
  else if (key == "stepsmm") { if (!(x >= 1 && x <= 5000)) return err("1 az 5000"); cfg.stepsPerMm = x; }
  else if (key == "max")     { if (!(x >= 10 && x <= 50000)) return err("10 az 50000"); cfg.maxTravel = x; }
  else if (key == "minheight") { if (!(x >= 0 && x <= 20000)) return err("0 az 20000"); if (cfg.heightMode && x > cfg.h0 - 10) return err("je to vys nez horni poloha"); cfg.minHeight = x; }
  else if (key == "speed")   { if (!(x >= 1 && x <= 100)) return err("1 az 100"); cfg.vMax = x; }
  else if (key == "accel")   { if (!(x >= 2 && x <= 200)) return err("2 az 200"); cfg.accel = x; }
  else if (key == "encdir")  { if (fabsf(x) != 1) return err("1 nebo -1"); cfg.encDir = x; setPosition(0); motion.referenced = false; calib.clear(); }
  else if (key == "motordir"){ if (fabsf(x) != 1) return err("1 nebo -1"); cfg.motorDir = x; }
  else if (key == "home")    { if (x != 0 && x != 1) return err("0 nebo 1"); cfg.hasHome = x; }
  else return err("neznamy nazev (mmrev stepsmm max minheight speed accel encdir motordir home)");
  if (cfg.vMax * cfg.stepsPerMm > MAX_STEP_RATE) {
    cfg.vMax = MAX_STEP_RATE / cfg.stepsPerMm;
    applySettings(); saveSettings();
    return "ok, rychlost omezena na " + String(cfg.vMax, 1) + " mm/s";
  }
  applySettings(); saveSettings();
  return "ok";
}

static const char HELP[] =
  "go X | jog D | stop | off | on | home | zero [X] | ack\n"
  "point SKUTECNA_DELKA | points | clear | fit\n"
  "seq OD DO KROK SEKUNDY | r UDAJ_RADARU | csv\n"
  "height VYSKA_NAD_PODLAHOU | height off\n"
  "set mmrev|stepsmm|max|minheight|speed|accel|encdir|motordir|home HODNOTA\n"
  "status | wifi | wifi SSID;HESLO | wifi off | reboot";

static String statusJson() {
  static const char* const ST[] = {"stojí", "odvíjí", "navíjí", "ustaluje se", "zastavuje",
                                   "hledá nulu", "hledá nulu", "hledá nulu", "hledá nulu", "porucha"};
  char b[560];
  snprintf(b, sizeof b,
    "{\"pos\":%.3f,\"target\":%.3f,\"v\":%.2f,\"state\":\"%s\",\"busy\":%d,\"fault\":\"%s\",\"ref\":%d,\"motor\":%d,"
    "\"count\":%d,\"revs\":%.4f,\"encErr\":%u,\"mmrev\":%.4f,\"home\":%d,\"points\":%d,"
    "\"heightMode\":%d,\"top\":%.1f,\"lowest\":%.1f,\"seqRun\":%d,\"seqDone\":%d,\"seqTotal\":%d}",
    convert(position()), convert(motion.target), motion.v, ST[motion.state], motion.busy(), motion.fault, motion.referenced, motorOn,
    (int)quad.count, revs(), (unsigned)quad.errors, cfg.mmPerRev, digitalRead(PIN_HOME) == HIGH, calib.n,
    cfg.heightMode, cfg.h0, convert(motion.cfg.maxTravel), seq.running, seq.count, seq.total);
  return b;
}

static String csvRow(int i) {
  const Sequence::Row& r = seq.rows[i];
  String s = String(i + 1) + ";" + String(r.target, 3) + ";" + String(r.actual, 3) + ";";
  if (r.radarN) s += String(r.radar, 3) + ";" + String(r.radar - r.actual, 3) + ";" + String(r.radarSd, 3);
  else s += ";;";
  return s + ";" + String(r.radarN);
}
static const char CSV_HEAD[] = "bod;cil_mm;enkoder_mm;radar_mm;rozdil_mm;radar_sd_mm;radar_vzorku";

static String run(String line) {
  line.trim();
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? String() : line.substring(sp + 1);
  arg.trim();
  float x = 0;
  bool num = number(arg, x);

  if (cmd == "stop") { seq.stop(); motion.stop(); return "ok"; }
  if (cmd == "off")  { seq.stop(); motion.trip("motor vypnut za jizdy"); setSpeed(0); motorEnable(false); motion.ack(); return "ok, motor bez proudu"; }
  if (cmd == "status") return statusJson();
  if (cmd == "help" || cmd == "") return HELP;
  if (cmd == "r") {
    if (!num) return err("chybi cislo");
    if (!seq.running || motion.busy() || seqMoving) return "preskoceno, navijak nestoji na bodu";
    seq.radar(x); return "ok";
  }
  if (cmd == "csv") return "tabulka je na adrese /api/csv";
  if (cmd == "points") {
    String s = "otacky;skutecna_mm";
    for (int i = 0; i < calib.n; i++) s += "\n" + String(calib.rev[i], 4) + ";" + String(cfg.heightMode ? -calib.mm[i] : calib.mm[i], 2);
    return s;
  }

  // Dál jen když naviják stojí.
  if (motion.busy() || seq.running) return err("navijak jede, nejdriv stop");
  if (cmd == "ack")  { motion.ack(); return "ok"; }
  if (cmd == "on")   { motorEnable(true); return "ok"; }
  if (cmd == "go")   { if (!num) return err("chybi cislo"); const char* e = motion.go(position(), toPos(x)); if (!e) motorEnable(true); return err(e); }
  if (cmd == "jog")  { if (!num) return err("chybi cislo"); const char* e = motion.jog(position(), cfg.heightMode ? -x : x); if (!e) motorEnable(true); return err(e); }
  if (cmd == "home") { const char* e = motion.home(); if (!e) motorEnable(true); return err(e); }
  if (cmd == "zero") {
    if (arg.length() && !num) return err("chybne cislo");
    if (cfg.heightMode && arg.length()) return err("v rezimu vysky pouzij height");
    if (!(x >= 0 && x <= motion.cfg.maxTravel)) return err("mimo rozsah");
    setPosition(x); motion.referenced = true; return "ok";
  }
  if (cmd == "height") {                                     // aktuální výška radaru změřená pásmem
    calib.clear();                                           // body v jiném režimu mají jiný význam
    if (arg == "off") { cfg.heightMode = 0; applySettings(); saveSettings(); return "ok, zadava se odvinuta delka"; }
    if (!num || !(x > 0 && x <= 50000)) return err("napis vysku v mm");
    if (!motion.referenced) return err("nejdriv najdi horni polohu (home nebo zero)");
    float top = x + position();
    if (top - cfg.minHeight < 10) return err("horni poloha je moc nizko");
    cfg.h0 = top; cfg.heightMode = 1;
    applySettings(); saveSettings();
    return "ok, horni poloha " + String(cfg.h0, 1) + " mm, nejniz " + String(convert(motion.cfg.maxTravel), 1) + " mm";
  }
  if (cmd == "point") {
    if (!num) return err("napis skutecnou delku v mm");
    return calib.add(revs(), cfg.heightMode ? -x : x) ? "ok, bodu: " + String(calib.n) : err("bodu je uz 20, dej clear");
  }
  if (cmd == "clear") { calib.clear(); return "ok"; }
  if (cmd == "fit") {
    Calibration::Result r = calib.fit(cfg.mmPerRev);
    if (!r.ok) return err(r.why);
    if (cfg.heightMode && motion.referenced && zeroMm == 0) {  // z bodů plyne i přesná výška horní polohy
      double zeroRev = (double)(cfg.encDir * zeroCount) / ENC_CPR;
      cfg.h0 = -(r.mm0 + r.mmPerRev * (zeroRev - r.rev0));
    }
    String s = setValue("mmrev", r.mmPerRev);
    return s + ": " + String(r.mmPerRev, 4) + " mm/ot, odchylka bodu rms " + String(r.rms, 2) +
           " mm, nejvetsi " + String(r.worst, 2) + " mm" + (cfg.heightMode ? ", horni poloha " + String(cfg.h0, 1) + " mm" : String());
  }
  if (cmd == "seq") {
    float a, b, s, d;
    String t = arg; t.replace(',', '.');
    if (sscanf(t.c_str(), "%f %f %f %f", &a, &b, &s, &d) != 4) return err("seq OD DO KROK SEKUNDY");
    if (motion.state == Motion::FAULT) return err("nejdriv potvrd chybu (ack)");
    if (!motion.referenced) return err("neni nastavena nula (home nebo zero)");
    float pa = toPos(a), pb = toPos(b);
    if (!(min(pa, pb) >= 0 && max(pa, pb) <= motion.cfg.maxTravel)) return err("rada je mimo rozsah");
    const char* e = seq.start(a, b, s, d);
    if (!e) { motorEnable(true); seqMoving = true; seqSent = -1; }
    return e ? err(e) : "ok, bodu: " + String(seq.total);
  }
  if (cmd == "set") {
    int k = arg.indexOf(' ');
    if (k < 0 || !number(arg.substring(k + 1), x)) return err("set NAZEV HODNOTA");
    return setValue(arg.substring(0, k), x);
  }
  if (cmd == "reboot") { ESP.restart(); return "ok"; }
  return err("neznamy prikaz, zkus help");
}

// Wi-Fi údaje jdou číst a měnit jen po USB, ne přes web.
static String runSerial(String line) {
  line.trim();
  if (line == "wifi") return wifiInfo();
  if (line == "csv") {
    Serial.println(CSV_HEAD);
    for (int i = 0; i < seq.count; i++) Serial.println(csvRow(i));
    return "ok";
  }
  if (line.startsWith("wifi ")) {
    if (motion.busy() || seq.running) return err("navijak jede");
    String a = line.substring(5);
    int k = a.indexOf(';');
    if (a == "off") { cfg.ssid[0] = cfg.pass[0] = 0; }
    else if (k > 0 && k <= 32 && a.length() - k - 1 <= 64) {
      strlcpy(cfg.ssid, a.substring(0, k).c_str(), sizeof cfg.ssid);
      strlcpy(cfg.pass, a.substring(k + 1).c_str(), sizeof cfg.pass);
    } else return err("wifi SSID;HESLO");
    saveSettings();
    return "ok, napis reboot";
  }
  return run(line);
}

// ---------------------------------------------------------------- web
static void setupWeb() {
  server.collectHeaders("X-Navijak");
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html; charset=utf-8", PAGE); });
  server.on("/api/status", HTTP_GET, [] { server.send(200, "application/json", statusJson()); });
  server.on("/api/csv", HTTP_GET, [] {
    server.sendHeader("Content-Disposition", "attachment; filename=navijak.csv");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/csv", "");
    server.sendContent(String(CSV_HEAD) + "\n");
    for (int i = 0; i < seq.count; i++) server.sendContent(csvRow(i) + "\n");
    server.sendContent("");
  });
  // Vlastní hlavička brání tomu, aby naviják spustila cizí webová stránka.
  server.on("/api/cmd", HTTP_POST, [] {
    if (!server.hasHeader("X-Navijak")) { server.send(403, "text/plain", "chybi hlavicka X-Navijak"); return; }
    server.send(200, "text/plain; charset=utf-8", run(server.arg("plain")));
  });
  server.begin();
}

static void setupWifi() {
  WiFi.persistent(false);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  if (cfg.ssid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(cfg.ssid, cfg.pass);
    for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) delay(250);
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.println(F("Sit nenalezena, zapinam vlastni pristupovy bod."));
  }
  WiFi.mode(WIFI_AP);
  WiFi.softAP("Navijak", cfg.apPass);
}

// ---------------------------------------------------------------- hlavní smyčka
void setup() {
  digitalWrite(PIN_EN, HIGH); pinMode(PIN_EN, OUTPUT);          // motor bez proudu
#if PIN_HEATER >= 0
  digitalWrite(PIN_HEATER, LOW); pinMode(PIN_HEATER, OUTPUT);   // topení trvale vypnuté
#endif
  digitalWrite(PIN_STEP, LOW); pinMode(PIN_STEP, OUTPUT);
  digitalWrite(PIN_DIR, LOW);  pinMode(PIN_DIR, OUTPUT);
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  pinMode(PIN_HOME, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.println();

  loadSettings();
  applySettings();
  quad.begin(readAB());
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), onEncoder, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), onEncoder, CHANGE);
  timer1_isr_init();
  timer1_attachInterrupt(onStepTimer);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
  timer1_write(5000);

  setupWifi();
  setupWeb();
  Serial.println(F("Navijak pripraven. Napis help."));
  Serial.println(wifiInfo());
}

// Vyšle naviják na bod řady. Vrací true, dokud jízda trvá.
static bool seqStarted() {
  if (seqSent == seq.count && fabsf(position() - toPos(seq.target())) < 0.3f) {
    seqSent = -1; seqMoving = false; seq.resetPoint();
    return false;
  }
  const char* e = motion.go(position(), toPos(seq.target()));
  if (e) { seq.stop(); seqSent = -1; Serial.println(err(e)); return false; }
  seqSent = seq.count;
  return true;
}

static void control(float dt) {
  Motion::State before = motion.state;
  bool sw = homeSwitch();
  setSpeed(motion.update(dt, position(), motorMm(), cfg.hasHome && sw));
  if (motion.zeroRequest) { motion.zeroRequest = false; setPosition(0); }
  if (motion.state == Motion::FAULT && before != Motion::FAULT) {
    seq.stop();
    Serial.print(F("PORUCHA: ")); Serial.println(motion.fault);
  }
  if (!seq.running || motion.busy()) return;
  if (seqMoving) {                                              // vyjet na další bod
    if (seqStarted()) return;
  } else if (seq.hold(dt, convert(position()))) {
    Serial.println(csvRow(seq.count - 1));
    seqMoving = seq.running;
  }
}

void loop() {
  static uint32_t last = micros();
  uint32_t now = micros();
  if (now - last >= 5000) {
    float dt = (now - last) * 1e-6f;
    last = now;
    control(dt > 0.05f ? 0.05f : dt);
  }
  server.handleClient();

  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { if (line.length()) Serial.println(runSerial(line)); line = ""; }
    else if (line.length() < 120) line += c;
  }
}
