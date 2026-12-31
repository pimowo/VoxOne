# GEN2 — układy ekranów

Klasy ekranów, szablon trzystrefowy, przewijanie, orientacja, VU i motywy w zakresie Stable
(UXD-061).
Norma zachowania: [UX_CONTRACT.md](UX_CONTRACT.md). Architektura: [UI_CORE.md](UI_CORE.md).
Decyzje: [UX_DECISIONS.md](UX_DECISIONS.md).

Geometria pikselowa, czcionki i kolory **nie są jeszcze zaprojektowane**. Miejsca oznaczone
„DO ZAPROJEKTOWANIA” wymagają projektu i akceptacji OWNERA. Opisy GEN1 służą tylko jako punkt
wyjścia dla zasady „ewolucja, nie rewolucja” (UXD-006).

---

## 1. Klasy ekranów

| Klasa | Kontrolery (zakres Stable) | Rozdzielczość logiczna | Głębia | Uwagi |
|---|---|---|---|---|
| `COLOR480x320` | ST7796S | 480×320 | kolor RGB565 | domyślna orientacja obrócona o 180° względem GEN1 (§4); motywy (§5) |
| `GRAY256x64` | SSD1322 | 256×64 | skala szarości (4 bpp) | — |
| `MONO128x64` | SSD1306, SSD1309, SH1106, CH1116G | 128×64 | mono | jeden układ i te same piksele logiczne; różnice tylko w backendzie |
| `NONE` | — | — | — | brak rysowania; kody tylko przez konsolę USB (UX-SEC-001); działa tylko POWER (UX-INP-007) |

Usunięte z Stable: 128×32. Po Stable: GC9A01A, ST7920 i inne (UXD-002).

## 2. Szablon trzystrefowy

Ekrany GŁOŚNOŚĆ, STACJA, PLIKI i MENU (UX-SCR-001…004):

| Strefa | Treść | Ruch |
|---|---|---|
| Nagłówek | nazwa ekranu albo poziomu (`GŁOŚNOŚĆ`, `GŁOŚNOŚĆ • MUTE`, `STACJA`, `MENU`, nazwa działu, nagłówek listy) | nieruchomy |
| Środek | duża wartość albo nazwa aktywnej pozycji | przewijanie tylko tu (§3) |
| Dół | `x/y`, `GRA`, `IP: <adres>` / `IP: ---` | nieruchomy |

Wariant `GŁOŚNOŚĆ • LINE` jest wycofany (UXD-046); w LINE ekran GŁOŚNOŚĆ się nie pojawia.

W PLIKI pierwsza pozycja katalogu niebędącego korzeniem to wirtualny wpis `.. — folder
wyżej`, liczony w `x/y` (UX-LST-007); w korzeniu go nie ma (UXD-048).

MENU → INFORMACJE: pozycje tylko do odczytu w szablonie MENU (UX-MNU-005, UXD-045). Układ
długich wartości (wersja z buildem, IP, SSID) w każdej klasie: DO ZAPROJEKTOWANIA. Odróżnienie folderu od pliku (ikona albo znak): DO
ZAPROJEKTOWANIA.

Dla każdej klasy DO ZAPROJEKTOWANIA: wysokości stref, czcionki z polskimi znakami (rozmiary
dla nagłówka, środka i dołu), położenie `GRA` względem `x/y`, przycinanie tekstu w nagłówku
i dole, wariant dużej liczby `0–100%` w środku.

## 3. Przewijanie

- Przewija się tylko aktywna pozycja w strefie środka, płynnie, po pauzie początkowej,
  z resetem przy każdej zmianie. Tekst mieszczący się stoi (UX-SCR-005).
- Prędkość i pauza to wspólne ustawienia z MENU i WWW (UX-MNU-005).
- Na PLAYER przewijanie dotyczy pól, które UI Core uzna za aktywne. Które pola PLAYER się
  przewijają: DO ZAPROJEKTOWANIA.
- Wartości prędkości i pauz, zachowanie na końcu tekstu i krok ruchu per klasa: DO
  ZAPROJEKTOWANIA. Odniesienie GEN1 (bez zobowiązania): WWW oferował pauzę „NIE, 1–5 s”
  i prędkość „Wolno / Normalnie / Szybko” (`tag:web-src/voxone.html`, „Przewijanie tekstu”).

## 4. Orientacja

- `COLOR480x320`: domyślnie obrót o 180° względem obrazu GEN1. GEN1 przyjmował rotację
  biblioteki 3 jako naturalną, a „Odwróć ekran” dawał rotację 1
  (`tag:src/displays/displayST7796.cpp:30-32`). Przy tej samej bibliotece domyślna GEN2
  odpowiada więc dawnej rotacji 1 (wniosek do potwierdzenia na sprzęcie).
- Opcja orientacji w MENU tylko tam, gdzie backend ją wspiera (UX-MNU-005).
- Kierunek obrotu enkodera nie zależy od orientacji ekranu; ustala go deskryptor płyty
  (UX-INP-003).

## 5. PLAYER, VU i motywy

Punkt wyjścia z GEN1 (do ewolucji, nie do kopiowania):
- **`COLOR480x320`, motyw domyślny:** pas metadanych (nazwa) u góry, dwie linie tytułu,
  VU, dolny pas z ramkami statusu (odtwarzanie, źródło, tryb), IP, Wi-Fi i ikona BT
  (`tag:src/displays/conf/displayST7796conf.h:18-74`).
- **`GRAY256x64`:** układ Hi-Fi v5 z dwoma pionowymi VU L/P i odświeżaniem zmienionych pól.
  Jedyny wygląd GEN1 potwierdzony fizycznie (`tag:docs/ARCHITECTURE.md`).
- **`MONO128x64`:** Compact Hi-Fi: trzy wiersze (stacja, artysta, tytuł) i dolny pasek
  ze stanem odtwarzania, źródłem, głośnością lub MUTE, BT i Wi-Fi
  (`tag:docs/STABLE_CONTRACT.md`, „OLED128x64”).

Wymagania:
- VU z realnego audio, stabilne opadanie peaku, neutralne bez audio (UX-DSP-001). Czy VU
  występuje na każdej klasie i jak (pionowe, poziome, L/P): DO ZAPROJEKTOWANIA.
- Slider głośności i VU zostają. Brak heapbaru i paska bufora (UX-DSP-003).
- Motywy `COLOR480x320`: „Domyślny” (zachowuje charakter GEN1) oraz opcjonalny „Spectrum”
  z prawdziwym FFT, warunkowo (UX-DSP-002). Liczba pasm, skala i kolory: DO ZAPROJEKTOWANIA.
- Wskazanie MUTE (tylko wyjście lokalne) i LINE na PLAYER: DO ZAPROJEKTOWANIA. W LINE nie
  ma stanu MUTE (UX-LVL-009).
- Ikony źródeł (Radio, BT, HA, DLNA, SD): DO ZAPROJEKTOWANIA.

## 6. Ekrany systemowe

| Ekran | Treść (zakres) | Uwagi |
|---|---|---|
| Start | logo, stan uruchamiania | szczegóły DO ZAPROJEKTOWANIA |
| Aktualizacja | cel, postęp `%`, aktywność | polskie etykiety (UX-GEN-003) |
| SETUP / Recovery | kod SETUP albo hasło sesyjne AP Recovery i adres | każda klasa z ekranem: `COLOR480x320`, `GRAY256x64`, `MONO128x64` (UX-SEC-001); przy `NONE` tylko konsola USB; układ kodu dla 128×64 DO ZAPROJEKTOWANIA (czytelność) |
| Komunikat krótki | `LINE — stały poziom`, `Brak listy`, krótki raport błędu HA (UX-HA-006), odmowa pauzy HA (UX-HA-013) | czas wyświetlania i położenie DO ZAPROJEKTOWANIA |
| SOFT_STANDBY | panel wyczyszczony i fizycznie wygaszony | wybudzenie rysuje PLAYER od nowa (UXD-009) |

Brak wygaszaczy, screensaverów i auto-przyciemniania (UX-GEN-004).

## 7. Jasność, kontrast, inwersja

Zależą od możliwości backendu danej klasy. MENU pokazuje tylko nastawy wspierane
(UX-MNU-005). Zakresy i kroki: DO ZAPROJEKTOWANIA.

## 8. Projekt M5a (2.0.6) — PENDING OWNER

Pierwszy projekt dwóch klas; fizyczny odbiór OWNERA otwarty. Złote ramki (PNG z testu hosta)
w [ui_frames/](ui_frames/), pochodzenie zasobów w [UI_ASSETS.md](UI_ASSETS.md).

- **Czcionki:** DejaVu Sans / Sans Bold 2.37 z polskimi literami (wygładzane, 16 poziomów).
- **`COLOR480x320`** (ciemny motyw, akcent z gradientu logo):
  - PLAYER: pasek górny 40 px (źródło, Wi-Fi, głośnik, `n%` / `MUTE` / `LINE`), stacja B30,
    artysta R24, tytuł R28 przewijany tylko w swojej strefie, VU L/P poziome 420×24 z peakiem,
    pasek kodu SETUP, pasek stanu (kropka stanu, „Gra” / „Łączenie…” / „Błąd: …”, kodek
    i bitrate);
  - trzy strefy: nagłówek 64 px B26, środek 192 px (cyfry B96 i suwak albo nazwa B40
    z trójkątami krawędzi listy), dół 64 px (`x/y` / `IP:` R24, plakietka `GRA` / `AKTYWNE`);
  - BOOT: logo i wersja z buildem; GOODBYE: logo i „Do widzenia!”.
- **`GRAY256x64`** (ewolucja Hi-Fi v5): PLAYER z wierszem stanu R10, stacją B16, tytułem R13
  przewijanym, artystą i formatem R10, dwoma pionowymi VU 8×64 przy prawej krawędzi; kod
  SETUP zastępuje dolny wiersz. Trzy strefy: nagłówek R10, środek B34 (cyfry) albo B24
  (nazwa), dół R10; margines 2 px.
- **MUTE i LINE na PLAYER:** w miejscu głośności, a w LINE bez ikony głośnika.
- **Komunikat krótki:** ramka na środku, 1500 ms.


## 9. Projekt M5b (2.0.7) — PENDING OWNER

Ekrany dodane w M5b, w szablonie trzystrefowym §2 (te same strefy i czcionki co M5a). Odbiór
wizualny OWNERA na L0: PENDING OWNER.

- **MENU:** nagłówek = poziom (`MENU`, `AUDIO`, `WYŚWIETLACZ`, `INFORMACJE`; w edycji
  `<POZIOM> • EDYCJA`), środek = `Etykieta: wartość` (długie wartości przewijane jak nazwy
  list), dół: `x/y`, a w edycji po prawej `KLIK zapisuje`. Wartości: procenty `n%`, prędkość
  `n px/s`, pauza `1,5 s`, czas powrotu `n s` / `wyłączony`, pamięć `X KiB / PSRAM Y KiB`, czas
  pracy `H h MM min`, sieć `SSID, -NN dBm` albo `brak sieci`.
- **Jasność:** 5…100 % w krokach 5, podgląd na żywo w edycji (PWM podświetlenia 10 kHz na L0);
  kontrast i inwersja nie są oferowane (backend ST7796S ich nie wystawia).
- **Przewijanie:** prędkość 10…120 px/s (domyślnie 40), pauza 0…10 s (domyślnie 1,5 s) —
  wspólne z WWW / API (`scrollSpeed`, `scrollPauseDs`).
- **GOODBYE:** logo i „Do widzenia!” przez 1200 ms po POWER‑DŁUGO lub `standby` z API.
- **SOFT_STANDBY:** czarna ramka, podświetlenie 0, panel `DISPOFF` + `SLPIN`; wybudzenie budzi
  panel (`SLPOUT` 120 ms) i rysuje PLAYER od nowa. `GRAY256x64`: czarna ramka (tester M0).
- **UPDATE:** tylko układ w modelu (bez ekranu w działaniu).
