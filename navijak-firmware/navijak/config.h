// Naviják lanka se zpětnou vazbou - nastavení hardwaru.
// Hodnoty označené (*) jdou měnit i za běhu příkazem "set" a ukládají se do paměti.
#pragma once

// --- Piny (Wemos D1 mini) -------------------------------------------------
// POZOR: zapojení původní desky Petalot není ověřené. Pokud ji použiješ,
// porovnej piny s jejím schématem / souborem pins.hpp a uprav je tady.
#define PIN_ENC_A   14   // D5, bílý vodič, pull-up 4k7 na 3,3 V
#define PIN_ENC_B   12   // D6, zelený vodič, pull-up 4k7 na 3,3 V
#define PIN_STEP     5   // D1, A4988 STEP (musí být GPIO 0-15)
#define PIN_DIR      4   // D2, A4988 DIR  (musí být GPIO 0-15)
#define PIN_EN      16   // D0, A4988 EN, aktivní v nule (po resetu je motor vypnutý)
#define PIN_HOME    13   // D7, koncák proti GND, rozpínací kontakt (NC)

// Výstup topení na desce Petalot. Když sem dáš jeho GPIO, firmware ho drží
// trvale vypnutý. -1 = nepoužito. Hotend stejně fyzicky odpoj.
#define PIN_HEATER  -1

// --- Enkodér E38S6G5-600B-G24N ---------------------------------------------
#define ENC_PPR     600                 // pulzů na otáčku
#define ENC_CPR     (ENC_PPR * 4)       // počítají se všechny 4 hrany = 2400

// --- Výchozí mechanika (*) -------------------------------------------------
#define DEF_MM_PER_REV   200.0f  // lanka na otáčku měřicího kolečka; zpřesní kalibrace
#define DEF_STEPS_PER_MM 500.0f  // 200 kroků x 16 mikrokroků x převod 50 / asi 320 mm na plné cívce
                                 // (první vrstva lanka asi 540; polohu stejně hlídá enkodér)
#define DEF_MAX_TRAVEL   3000.0f // největší povolené odvinutí [mm]
#define DEF_MIN_HEIGHT   100.0f  // v režimu výšky: níž než takhle vysoko nad podlahu radar nesjede [mm]
#define DEF_V_MAX        15.0f   // rychlost [mm/s]
#define DEF_ACCEL        20.0f   // zrychlení [mm/s2]

// Kolik kroků za sekundu smí firmware nejvýš vydat.
#define MAX_STEP_RATE    10000.0f
