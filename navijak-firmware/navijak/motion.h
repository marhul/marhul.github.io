// Řízení polohy podle enkodéru. Bez závislosti na Arduinu, testuje se na PC.
// Poloha = délka odvinutého lanka [mm]. Kladná rychlost odvíjí, záporná navíjí.
// Na cíl se vždy najíždí navíjením, aby lanko bylo napnuté stejně jako při kalibraci.
#pragma once
#include <math.h>

struct MotionCfg {
  float vMax = 15, accel = 20, maxTravel = 3000;
  float vHome = 5, vHomeSlow = 1, vApproach = 3, vMin = 0.3f;
  float overshoot = 5;    // o kolik se při odvíjení přejede cíl [mm]
  float tol = 0.1f;       // tolerance dojetí [mm], o něco víc než 1 dílek enkodéru
  float settle = 0.4f;    // klid před potvrzením polohy [s]
  float jamWindow = 10;   // kontrola po tolika mm vypočtených z kroků motoru
  float jamRatio = 0.4f;  // enkodér musí ujet aspoň tuhle část
  float homeRelease = 20; // nejdelší sjezd z koncáku [mm motoru]
  bool hasHome = true;
};

class Motion {
 public:
  enum State { IDLE, OUT, IN, SETTLE, STOPPING, HOME_RELEASE, HOME_FAST, HOME_BACK, HOME_SLOW, FAULT };

  MotionCfg cfg;
  State state = IDLE;
  const char* fault = "";
  float target = 0;
  float v = 0;             // aktuální požadovaná rychlost [mm/s]
  bool referenced = false; // je známá nula?
  bool zeroRequest = false;// volající má nastavit aktuální polohu na 0

  bool busy() const { return state != IDLE && state != FAULT; }

  const char* go(float pos, float x) {
    if (state == FAULT) return "nejdriv potvrd chybu (ack)";
    if (busy()) return "navijak jede";
    if (!referenced) return "neni nastavena nula (home nebo zero)";
    if (!(x >= 0 && x <= cfg.maxTravel)) return "cil je mimo rozsah";
    begin(pos, x);
    return nullptr;
  }

  // Ruční posun, funguje i bez nuly, ale jen po malých kouscích.
  const char* jog(float pos, float d) {
    if (state == FAULT) return "nejdriv potvrd chybu (ack)";
    if (busy()) return "navijak jede";
    if (!(fabsf(d) <= 200)) return "najednou nejvys 200 mm";
    float x = pos + d;
    if (referenced && !(x >= 0 && x <= cfg.maxTravel)) return "cil je mimo rozsah";
    begin(pos, x);
    return nullptr;
  }

  const char* home() {
    if (state == FAULT) return "nejdriv potvrd chybu (ack)";
    if (busy()) return "navijak jede";
    if (!cfg.hasHome) return "koncak je vypnuty, pouzij zero";
    referenced = false; jamDir = 0;
    enter(HOME_RELEASE);
    return nullptr;
  }

  void stop() { if (busy()) enter(STOPPING); }
  void ack() { if (state == FAULT) { state = IDLE; fault = ""; } }

  void trip(const char* why) { state = FAULT; fault = why; v = 0; zeroRequest = false; }

  // motorMm = dráha vypočtená z vydaných kroků. Vrací rychlost [mm/s].
  float update(float dt, float pos, float motorMm, bool homeSw) {
    if (state == IDLE || state == FAULT) return v = 0;
    if (fresh) { mStart = motorMm; fresh = false; t = 0; }
    t += dt;
    float want = 0;

    switch (state) {
      case OUT: {
        float goal = target + cfg.overshoot;
        if (pos >= goal) { if (ramp(0, dt)) enter(IN); return v; }
        want = profile(goal - pos, cfg.vMax);
        break;
      }
      case IN: {
        float err = target - pos;                    // záporná = ještě navíjet
        if (err >= -cfg.tol) { if (ramp(0, dt)) enter(SETTLE); return v; }
        want = profile(err, -err > 2 * cfg.overshoot ? cfg.vMax : cfg.vApproach);
        break;
      }
      case SETTLE:
        v = 0;
        if (t < cfg.settle) return v;
        if (fabsf(target - pos) <= 1.5f * cfg.tol) { state = IDLE; return v; }
        if (++retries > 5) { trip("poloha se neustalila"); return v; }
        enter(target > pos ? OUT : IN);
        return v;
      case STOPPING:
        if (ramp(0, dt)) state = IDLE;
        return v;
      case HOME_RELEASE:                             // koncák je sepnutý hned na začátku
        if (!homeSw) { if (ramp(0, dt)) enter(HOME_FAST); return v; }
        if (motorMm - mStart > cfg.homeRelease) { trip("koncak je porad sepnuty (kabel, NC kontakt?)"); return v; }
        want = cfg.vHomeSlow;
        break;
      case HOME_FAST:
        if (homeSw) { if (ramp(0, dt)) enter(HOME_BACK); return v; }
        if (mStart - motorMm > 1.5f * cfg.maxTravel) { trip("koncak nenalezen"); return v; }
        want = -cfg.vHome;
        break;
      case HOME_BACK:
        if (!homeSw && motorMm - mStart > 3) { if (ramp(0, dt)) enter(HOME_SLOW); return v; }
        if (motorMm - mStart > cfg.homeRelease) { trip("koncak se neuvolnil"); return v; }
        want = cfg.vHomeSlow;
        break;
      case HOME_SLOW:
        if (homeSw) { v = 0; zeroRequest = true; referenced = true; target = 0; state = IDLE; return v; }
        if (mStart - motorMm > 2 * cfg.homeRelease) { trip("koncak nenalezen"); return v; }
        want = -cfg.vHomeSlow;
        break;
      default: break;
    }

    // Koncák sepnutý jinde než u nuly: dál nenavíjet.
    if (state == IN && homeSw && cfg.hasHome && (!referenced || pos > 5)) {
      trip("koncak je sepnuty, dal nenavijim");
      return v;
    }
    ramp(want, dt);
    checkJam(pos, motorMm);
    return v;
  }

 private:
  bool fresh = true;
  float t = 0, mStart = 0;
  int retries = 0;
  int jamDir = 0;
  float jamM = 0, jamP = 0;

  void begin(float pos, float x) {
    target = x; retries = 0; jamDir = 0;
    enter(x > pos + cfg.tol ? OUT : IN);
  }
  void enter(State s) { state = s; fresh = true; }

  float profile(float err, float vmax) const {
    float s = sqrtf(cfg.accel * fabsf(err));         // brzdí s poloviční rezervou
    s = fmaxf(cfg.vMin, fminf(s, vmax));
    return err > 0 ? s : -s;
  }
  // Rozjezd a dojezd po rampě. true = stojí.
  bool ramp(float want, float dt) {
    float dv = cfg.accel * dt;
    if (v < want) v = fminf(want, v + dv); else v = fmaxf(want, v - dv);
    return v == 0;
  }
  // Motor jede, ale kolečko ne: prasklé, povolené nebo zaseknuté lanko,
  // odpojený enkodér, opačný směr počítání.
  void checkJam(float pos, float motorMm) {
    int dir = v > 0 ? 1 : v < 0 ? -1 : 0;
    if (dir == 0) return;
    if (dir != jamDir) { jamDir = dir; jamM = motorMm; jamP = pos; return; }
    float m = (motorMm - jamM) * dir;
    if (m < cfg.jamWindow) return;
    float p = (pos - jamP) * dir;
    // Kolečko mohlo proklouznout nebo enkodér vypadnout, nula už neplatí.
    if (p < cfg.jamRatio * m) referenced = false;
    if (p < -0.2f * m) trip("enkoder pocita opacne (set encdir / motordir)");
    else if (p < cfg.jamRatio * m) trip("motor jede, ale lanko ne (zaseknute, povolene, odpojeny enkoder)");
    jamM = motorMm; jamP = pos;
  }
};
