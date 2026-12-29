# Naviják lanka s enkodérem – firmware pro ESP8266

Wemos D1 mini, driver A4988, enkodér E38S6G5-600B-G24N (600 pulzů, čte se 2400 dílků na otáčku).
Polohu určuje enkodér na měřicím kolečku, ne kroky motoru.

## Zapojení

| Co | Kam |
|---|---|
| Enkodér červený (VCC) | 5 V |
| Enkodér černý (0 V), stínění | GND |
| Enkodér bílý (A) | D5 a odpor 4,7 kΩ na **3,3 V** |
| Enkodér zelený (B) | D6 a odpor 4,7 kΩ na **3,3 V** |
| A4988 STEP / DIR / EN | D1 / D2 / D0 |
| A4988 MS1, MS2, MS3 | 3,3 V (1/16 kroku) |
| Koncák nuly, rozpínací kontakt (NC) | D7 a GND |

- **Než připojíš A a B k ESP, změř je.** S odpory na 3,3 V a napájeným enkodérem nesmí nikdy
  ukázat víc než 3,3 V. Pokud ukážou 5 V, má enkodér vlastní odpory a je potřeba převodník úrovní.
- Piny platí pro samostatné zapojení. **U desky Petalot nejsou ověřené**, porovnej je s jejím
  schématem a uprav `navijak/config.h`.
- Hotend odpoj. Pokud použiješ desku Petalot, zapiš její pin topení do `PIN_HEATER`.
- Bez koncáku napiš `set home 0` a nulu nastavuj tlačítkem „Tady je nula“.

## Nahrání

Arduino IDE: balíček desek **esp8266**, deska **LOLIN(WEMOS) D1 R2 & mini**, otevřít
`navijak/navijak.ino`. Další knihovny nejsou potřeba. Nebo PlatformIO: `pio run -t upload`.

Po startu vypíše sériová linka (115200) název Wi-Fi `Navijak`, náhodně vytvořené heslo a adresu
ovládací stránky. Do vlastní sítě se připojí po `wifi SSID;HESLO` a `reboot`. Stránka nemá
přihlášení, ovládat ji může každý v téže síti.

## První spuštění

1. Do kladného přívodu motoru dej nouzové tlačítko s aretací a pojistku 2 A. STOP na webu závisí na Wi-Fi.
Proud A4988 nastav asi na 0,5 A (Vref = 8 × proud × Rs, s Rs 0,1 Ω to je 0,4 V), víc jen když to netáhne. Převod 1:50 vyvine velkou sílu.
2. Bez lanka otoč měřicím kolečkem ve směru odvíjení. Údaj musí růst, jinak `set encdir -1`.
3. S lankem dej `+5`. Musí se odvíjet, jinak `set motordir -1`.
4. Zkontroluj koncák: `status` ukáže `"home":1` při stisku a `0` jinak. Pak „Najít nulu“.
5. Kalibrace: zajeď na 5 a víc míst přes celý rozsah, u každého změř délku ocelovým pásmem a dej
   „Přidat bod“. Nakonec „Spočítat“.

## Radar zavěšený přes horní kladku

Nula (koncák) je horní poloha radaru, odvíjením radar klesá.

1. Najdi nulu. Změř pásmem svisle výšku radaru nad podlahou a dej „Teď je tahle výška“
   (nebo `height 2750`).
2. Od té chvíle se všechno zadává i ukazuje jako **výška nad podlahou**: `go 1500`, `seq 2500 500 100 10`,
   `+` zvedá, `−` spouští. Nastavení přežije vypnutí, jen je po zapnutí potřeba znovu najít nulu.
3. Kalibruj stejně jako výše, jen do bodů piš změřenou výšku. „Spočítat“ zpřesní i horní polohu.
4. Níž než 100 mm nad podlahu radar nesjede, mění se to příkazem `set minheight`.
5. Dobu stání dej aspoň 10 s, ať se závěs uklidní.

Výšku měř ke stejnému místu radaru, od kterého počítá vzdálenost on.
Příkaz `off` a výpadek napájení uvolní motor a radar může sjet dolů. Radar veď po dvou
svislých vodicích lankách s vlastními kotvami a pod nejnižší měřenou výšku dej na ně pevné zarážky.
Nikdy pod radarem nestůj.

## Měřicí řada pro radar

Zadej od, do, krok a dobu stání. Na každém bodu se zprůměruje poloha z enkodéru. Údaje radaru
lze během stání posílat po USB (`r 1234.5`) nebo po síti:

    curl -X POST -H "X-Navijak: 1" -H "Content-Type: text/plain" -d "r 1234.5" http://ADRESA/api/cmd

Údaje poslané za jízdy se ignorují. Výsledek je na `/api/csv`, aktuální poloha na `/api/status`.

## Příkazy

`go X`, `jog D`, `stop`, `off`, `on`, `home`, `zero [X]`, `ack`, `point X`, `points`, `clear`, `fit`,
`height X`, `height off`, `seq OD DO KROK SEKUNDY`, `r X`, `csv`, `set NÁZEV HODNOTA`, `status`, `help`

`set`: `mmrev` (mm lanka na otáčku), `stepsmm`, `max` (dovolené odvinutí), `minheight`, `speed`, `accel`,
`encdir`, `motordir`, `home`.

## Co firmware hlídá

- Motor jede, ale lanko ne: po asi 10 mm se zastaví a chce novou nulu.
- Sepnutý nebo odpojený koncák zastaví navíjení.
- Bez nuly jde jen ruční posun do 200 mm. Po vypnutí napájení je nulu potřeba najít znovu.
- Když se program zasekne, motor dojede nejvýš asi 1,5 mm.

STOP na stránce závisí na Wi-Fi. Není to nouzové tlačítko, měj po ruce vypínač napájení.

## Test logiky na PC

    g++ -std=c++17 -Wall -Wextra -I navijak test/test_host.cpp -o test/test_host && test/test_host
