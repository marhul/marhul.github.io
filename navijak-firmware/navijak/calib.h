// Kalibrace délky: přímka proložená body (otáčky enkodéru, skutečná délka z pásma).
#pragma once
#include <math.h>

struct Calibration {
  static const int MAX = 20;
  float rev[MAX];
  float mm[MAX];
  int n = 0;

  struct Result { bool ok; const char* why; float mmPerRev; float rms; float worst; double rev0, mm0; };

  void clear() { n = 0; }
  bool add(float r, float m) {
    if (n >= MAX) return false;
    rev[n] = r; mm[n] = m; n++;
    return true;
  }

  // nominal hlídá hrubé omyly (překlep, zaměněné A/B).
  Result fit(float nominal) const {
    Result res = {false, "", 0, 0, 0, 0, 0};
    if (n < 2) { res.why = "jsou potreba aspon 2 body"; return res; }
    double sr = 0, sm = 0;
    for (int i = 0; i < n; i++) { sr += rev[i]; sm += mm[i]; }
    double ar = sr / n, am = sm / n, srr = 0, srm = 0;
    for (int i = 0; i < n; i++) {
      srr += (rev[i] - ar) * (rev[i] - ar);
      srm += (rev[i] - ar) * (mm[i] - am);
    }
    float lo = rev[0], hi = rev[0];
    for (int i = 1; i < n; i++) { lo = fminf(lo, rev[i]); hi = fmaxf(hi, rev[i]); }
    if (hi - lo < 1.0f) { res.why = "body jsou moc blizko, chce to aspon 1 otacku"; return res; }
    double k = srm / srr;
    if (k <= 0) { res.why = "delka klesa, kdyz enkoder roste: zmen 'set encdir'"; return res; }
    if (fabs(k - nominal) > 0.1 * nominal) { res.why = "vysledek je o vic nez 10 % mimo, zkontroluj body"; return res; }
    double ss = 0;
    for (int i = 0; i < n; i++) {
      double e = mm[i] - (am + k * (rev[i] - ar));
      ss += e * e;
      if (fabs(e) > res.worst) res.worst = fabs(e);
    }
    res.ok = true; res.why = "ok"; res.mmPerRev = k; res.rms = sqrt(ss / n); res.rev0 = ar; res.mm0 = am;
    return res;
  }
};
