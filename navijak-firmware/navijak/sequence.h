// Měřicí řada pro kalibraci radaru: zastávky po krocích, průměr polohy a údaje radaru.
#pragma once
#include <math.h>

struct Sequence {
  static const int MAX = 400;
  struct Row { float target, actual, radar, radarSd; int radarN; };
  Row rows[MAX];
  int count = 0;      // hotové řádky
  int total = 0;      // plánované řádky
  bool running = false;
  float from = 0, step = 0, dwell = 0;

  const char* start(float a, float b, float s, float d) {
    s = fabsf(s);
    if (!(s >= 0.1f)) return "krok musi byt aspon 0.1 mm";
    if (!(d >= 0.5f && d <= 600)) return "cekani musi byt 0.5 az 600 s";
    float n = floorf(fabsf(b - a) / s + 1.001f);
    if (!(n <= MAX)) return "nejvys 400 bodu";
    from = a; step = b >= a ? s : -s; dwell = d; total = (int)n; count = 0;
    running = true; resetPoint();
    return nullptr;
  }
  float target() const { return from + step * count; }
  void stop() { running = false; }

  void resetPoint() { t = 0; posSum = 0; posN = 0; rN = 0; rMean = rM2 = 0; }
  void radar(float x) {                       // Welford
    if (!running) return;
    rN++; double d = x - rMean; rMean += d / rN; rM2 += d * (x - rMean);
  }
  // Volá se jen když naviják stojí na bodu. true = bod hotový.
  bool hold(float dt, float pos) {
    t += dt; posSum += pos; posN++;
    if (t < dwell) return false;
    Row& r = rows[count];
    r.target = target(); r.actual = posSum / posN;
    r.radar = rMean; r.radarN = rN; r.radarSd = rN > 1 ? sqrt(rM2 / (rN - 1)) : 0;
    count++; resetPoint();
    if (count >= total) running = false;
    return true;
  }

 private:
  float t = 0;
  double posSum = 0, rMean = 0, rM2 = 0;
  int posN = 0, rN = 0;
};
