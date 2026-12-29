// Dekodér kvadraturního signálu A/B, čtyřnásobné rozlišení. Bez závislosti na Arduinu.
#pragma once
#include <stdint.h>

#define ALWAYS_INLINE inline __attribute__((always_inline))

struct Quadrature {
  volatile int32_t count = 0;
  volatile uint32_t errors = 0;  // přeskočený stav = ztracený pulz nebo rušení
  volatile uint8_t last = 0;

  void begin(uint8_t ab) { last = ab & 3; }

  // ab = (A << 1) | B. Volá se z přerušení při každé změně A nebo B.
  ALWAYS_INLINE void update(uint8_t ab) {
    uint8_t prev = last;
    if (ab == prev) return;
    last = ab;
    if ((ab ^ prev) == 3) { errors = errors + 1; return; }
    // Dopředu: 00 -> 10 -> 11 -> 01 -> 00
    bool forward;
    // Směr plyne z toho, která hrana přišla a jaká je druhá úroveň.
    if ((ab ^ prev) & 2) forward = ((ab >> 1) != (ab & 1));   // změnilo se A
    else                 forward = ((ab >> 1) == (ab & 1));   // změnilo se B
    count = count + (forward ? 1 : -1);
  }
};
