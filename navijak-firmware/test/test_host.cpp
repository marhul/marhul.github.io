// Test logiky na PC: g++ -std=c++17 -Wall -Wextra -I navijak test/test_host.cpp -o test/test_host && test/test_host
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "quadrature.h"
#include "calib.h"
#include "motion.h"
#include "sequence.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("CHYBA r. %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Model: motor -> vůle převodu -> lanko -> enkodér 2400 dílků na 200 mm.
struct Sim {
  Motion m;
  float motor = 0, cord = 0, zero = 0, backlash = 2, reelScale = 1.05f, gearPos = 0;
  float switchAt = 0; int sign = 1; bool jam = false;
  float maxOver = 0;
  float pos() const { return sign * floorf(cord * 12) / 12 - zero; }
  bool sw() const { return cord <= switchAt; }
  void step(float dt) {
    float v = m.update(dt, pos(), motor, m.cfg.hasHome && sw());
    if (m.zeroRequest) { m.zeroRequest = false; zero = sign * floorf(cord * 12) / 12; }
    motor += v * dt;
    float old = gearPos;
    if (motor > gearPos + backlash) gearPos = motor - backlash;
    if (motor < gearPos) gearPos = motor;
    if (!jam) cord += (gearPos - old) * reelScale;
  }
  float run(float tmax, float dt = 0.005f) {
    float t = 0;
    while (m.busy() && t < tmax) { step(dt); t += dt; }
    return t;
  }
};

int main() {
  // --- enkodér
  {
    Quadrature q; q.begin(0);
    const uint8_t f[4] = {2, 3, 1, 0};
    for (int i = 0; i < 2400; i++) q.update(f[i % 4]);
    CHECK(q.count == 2400 && q.errors == 0);
    const uint8_t b[4] = {1, 3, 2, 0};
    for (int i = 0; i < 2400; i++) q.update(b[i % 4]);
    CHECK(q.count == 0 && q.errors == 0);
    for (int i = 0; i < 100; i++) { q.update(2); q.update(0); }   // zákmit na hraně
    CHECK(q.count == 0 && q.errors == 0);
    q.update(3); CHECK(q.errors == 1);
  }
  // --- kalibrace
  {
    Calibration c;
    CHECK(!c.fit(200).ok);
    for (int i = 0; i <= 5; i++) c.add(i * 2.5f + 7, 300 + i * 2.5f * 199.3f + (i % 2 ? .2f : -.2f));
    auto r = c.fit(200);
    CHECK(r.ok && fabsf(r.mmPerRev - 199.3f) < 0.05f && r.worst < 0.3f);
    c.clear(); c.add(0, 0); c.add(5, -1000); CHECK(!c.fit(200).ok);
    c.clear(); c.add(0, 0); c.add(5, 1300); CHECK(!c.fit(200).ok);
    c.clear(); c.add(0, 0); c.add(.5f, 100); CHECK(!c.fit(200).ok);
  }
  // --- hledání nuly a najíždění
  for (float start : {150.f, 0.f, -0.5f}) {
    Sim s; s.cord = start; s.m.cfg.maxTravel = 3000;
    CHECK(s.m.go(s.pos(), 100) != nullptr);          // bez nuly nesmí jet
    CHECK(s.m.home() == nullptr);
    s.run(200);
    CHECK(s.m.state == Motion::IDLE && s.m.referenced && fabsf(s.pos()) < 0.2f);
    CHECK(s.m.go(s.pos(), -1) && s.m.go(s.pos(), 3001) && s.m.go(s.pos(), NAN));
    for (float x : {100.f, 100.25f, 100.5f, 99.f, 2500.f, 1234.5f, 3.f, 0.f}) {
      CHECK(s.m.go(s.pos(), x) == nullptr);
      float t = s.run(400);
      if (s.m.state != Motion::IDLE || fabsf(s.pos() - x) > 0.16f)
        { printf("cil %.2f pol %.3f stav %d %s\n", x, s.pos(), s.m.state, s.m.fault); fails++; }
      if (x == 2500.f) printf("2400 mm za %.0f s, chyba %.3f mm\n", t, s.pos() - x);
    }
  }
  // --- pomalejší a nepravidelná smyčka (Wi-Fi zdrží)
  {
    Sim s; s.m.cfg.hasHome = false; s.m.referenced = true; srand(1);
    CHECK(s.m.go(0, 500) == nullptr);
    float t = 0; while (s.m.busy() && t < 200) { float dt = 0.005f + (rand() % 20 == 0 ? 0.045f : 0); s.step(dt); t += dt; }
    CHECK(s.m.state == Motion::IDLE && fabsf(s.pos() - 500) < 0.16f);
  }
  // --- poruchy
  {
    Sim s; s.m.cfg.hasHome = false; s.m.referenced = true; s.m.go(0, 1000);
    for (int i = 0; i < 2000; i++) s.step(.005f);
    s.jam = true; float m0 = s.motor; s.run(100);
    CHECK(s.m.state == Motion::FAULT && s.motor - m0 < 25 && !s.m.referenced);
    printf("zaseknuti: motor zastavi po %.1f mm (%s)\n", s.motor - m0, s.m.fault);
    CHECK(s.m.go(s.pos(), 10) != nullptr); s.m.ack(); CHECK(s.m.state == Motion::IDLE);
  }
  {
    Sim s; s.sign = -1; s.m.cfg.hasHome = false; s.m.referenced = true; s.m.go(0, 1000); s.run(100);
    CHECK(s.m.state == Motion::FAULT && s.motor < 25);
    printf("opacny enkoder: %.1f mm (%s)\n", s.motor, s.m.fault);
  }
  {
    Sim s; s.switchAt = 1e6; CHECK(s.m.home() == nullptr); s.run(200);   // odpojený koncák
    CHECK(s.m.state == Motion::FAULT); printf("koncak: %s\n", s.m.fault);
    s.m.ack(); s.m.jog(s.pos(), -20); s.run(50); CHECK(s.m.state == Motion::FAULT);
  }
  {
    Sim s; s.m.cfg.hasHome = false; s.m.referenced = true; s.m.go(0, 1000);
    for (int i = 0; i < 1000; i++) s.step(.005f);
    float m0 = s.motor; s.m.stop(); s.run(10);
    CHECK(s.m.state == Motion::IDLE && s.motor - m0 < 8);
  }
  // --- měřicí řada
  {
    static Sequence q;
    CHECK(q.start(0, 100, 0, 1) && q.start(0, 3000, 1, 1) && q.start(0, 100, 1, 0));
    CHECK(q.start(100, 105, 0.25f, 1) == nullptr && q.total == 21);
    while (q.running) { q.radar(q.target() + 7); q.hold(.1f, q.target()); }
    CHECK(q.count == 21 && fabsf(q.rows[20].target - 105) < 1e-3 && fabsf(q.rows[20].radar - 112) < 1e-3);
    CHECK(q.start(500, 100, 100, 1) == nullptr && q.total == 5); q.count = 4; CHECK(q.target() == 100);
  }
  printf(fails ? "%d CHYB\n" : "vse v poradku\n", fails);
  return fails != 0;
}
