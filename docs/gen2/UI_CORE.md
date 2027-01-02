# GEN2 — UI Core: architektura

Opis, jak firmware GEN2 realizuje [UX_CONTRACT.md](UX_CONTRACT.md). Decyzje:
[UX_DECISIONS.md](UX_DECISIONS.md) (zwłaszcza UXD-003, UXD-004). Układy:
[DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md).

Oznaczenia: elementy wynikające z decyzji OWNERA są normatywne; elementy oznaczone [P] to
propozycja architektoniczna do zatwierdzenia przez architekta, a „DO USTALENIA” to parametr
bez wartości.

Stan od 2.0.7 (M5b, VOX-GEN2-21): UI Core (`firmware/ui/`) z prezentacjami `COLOR480x320`
(ST7796S na L0) i `GRAY256x64` (SSD1322, tester M0) — zob. §9; warstwa wejść lokalnych EC11 /
Buttons3 / POWER, lokalne MENU i SOFT_STANDBY — zob. §10. Nie ma jeszcze `MONO128x64`,
motywu Spectrum ani ekranów UPDATE w działaniu.

---

## 1. Granice odpowiedzialności

| Warstwa | Odpowiada za | Nie może |
|---|---|---|
| Adapter wejścia (EC11, Buttons3, POWER) | odczyt GPIO, debounce, kierunek z deskryptora płyty, surowe zdarzenia | interpretować gestów w kontekście ekranu |
| Rozpoznawacz gestów | KLIK / DWUKLIK / DŁUGO, krok adaptacyjny, guard wybudzenia; od UI Core dostaje tylko flagę „dwuklik ma akcję” dla każdego przycisku [P] | znać ekranów ani usług |
| **UI Core** | stan ekranów, przejścia (tabela §3 kontraktu), wybór (pending), szkic MENU, czas powrotu, przewijanie, animacje, filtr VU, treść tekstów, komendy do usług | rysować, znać kontroler panelu |
| Prezentacja (per klasa ekranu) | rozmieszczenie modelu widoku w szablonie klasy, czcionki, wybór regionów do odświeżenia | podejmować decyzji o treści i stanie |
| Backend (sterownik) | inicjalizacja, przesył pikseli, orientacja, jasność, kontrast, inwersja, offsety i adresowanie kontrolera, fizyczne wygaszenie | podejmować decyzji biznesowych |
| Usługi CORE (audio, źródła, radio, ustawienia) | wykonanie komend, publikacja stanu (snapshot) | rysować; zmieniać ekranu |

API i WebSocket rozmawiają z usługami CORE, nie z UI Core. UI Core obserwuje zmiany stanu
usług tak samo jak WWW.

## 2. Przepływ

```
GPIO → adapter → rozpoznawacz gestów → UiEvent ─┐
                                                 ├─> UI Core ──> komendy ──> usługi CORE
snapshot usług (audio, źródło, stacje, sieć) ───┘        │
                                                         └─> model widoku → prezentacja(klasa) → backend
```

- Jedno zadanie (wątek) jest właścicielem stanu UI Core. Snapshoty usług przychodzą przez
  skrzynkę lub kolejkę, a UI Core nie blokuje się na sieci ani na audio. [P]
- Audio ma pierwszeństwo: rysowanie, FFT i VU nie mogą powodować underflow
  (UXD-007, UXD-008).

## 3. Model ekranów

- Stan ekranu: `PLAYER | VOLUME | LIST(STATIONS|FILES) | SOURCES | MENU(poziom, edycja) |
  SYSTEM(rodzaj)` oraz nakładka „komunikat krótki” (np. `LINE — stały poziom`).
- Przejścia wyłącznie według tabeli gestów w [UX_CONTRACT.md](UX_CONTRACT.md) §3. Tabelę
  należy zakodować jako dane: jedna tablica przejść, testowana bezpośrednio. [P]
- Pending (podświetlenie STACJA/PLIKI/ŹRÓDŁA) jest stanem UI Core i znika przy wyjściu bez
  zatwierdzenia.
- NEXT/PREV z API przesuwa wybór o jedną pozycję bez startu (UX-LST-006). Gdzie trzymać ten
  wybór, by był wspólny dla API i lokalnego ekranu (usługa CORE albo UI Core) oraz jak
  zachowuje się przy otwartej liście: **DO USTALENIA** z architektem.
- Szkic MENU (UX-MNU-006): kopia nastawy w trakcie edycji, trzymana tylko w UI Core. KLIK
  zapisuje wartość przez usługę ustawień (od tej chwili widzą ją WWW i API) i zostaje na
  pozycji. DŁUGO i DWUKLIK odrzucają szkic i zostają na pozycji (UXD-057), a POWER‑KLIK
  i czas powrotu odrzucają szkic i zamykają MENU; jeśli edycja zmieniała sprzęt na żywo (podgląd, np. jasność
  przez backend), UI Core przywraca wartość zapisaną. Snapshot publikowany do API i WS
  zawiera tylko wartości zapisane.
- Lista PLIKI dokłada wirtualny wpis `..` jako pierwszą pozycję katalogu niebędącego
  korzeniem. Jest on pozycją modelu (liczoną w `x/y`), a nie elementem źródła DLNA/SD
  (UX-LST-007). W korzeniu wpisu `..` nie ma (UXD-048).
- Źródła bez listy (VoxOneBT, HA): obrót lub DŁUGO, które dla innych źródeł otwierają listę,
  dają nakładkę `Brak listy` bez zmiany stanu (UX-PLY-008). Odpowiedź API
  `unsupported_for_source` dla NEXT/PREV należy do usługi źródeł, nie do UI Core.
- Przejęcie przez HA (§7a kontraktu): zapamiętany stan powrotu, kolejne materiały, powrót
  i anulowanie trzyma usługa źródeł w CORE, nie UI Core. UI Core reaguje na zmianę aktywnego
  źródła ze snapshotu jak na każdą inną, a ręczny wybór źródła, STOP i standby wysyła jako
  zwykłe komendy, które usługa traktuje jako anulowanie powrotu (UX-HA-007). [P]
  Usługa źródeł waliduje i autoryzuje polecenie HA przed przejęciem (UX-HA-011), zapamiętuje
  także stan SOFT_STANDBY, jeśli przejęcie wybudziło urządzenie, i po końcu wraca do standby
  (UX-HA-012). PLAY/PAUSE przy źródle HA usługa przekazuje do HA jako transport i publikuje
  stan dopiero po potwierdzeniu (UX-HA-013; schemat: UX_CONTRACT §15.2). Przy materiale bez
  pauzy UI Core pokazuje komunikat odmowy, bez zmiany gestu na STOP (UXD-058). HA
  `media_player.play` bez materiału usługa traktuje jak zwykłe zdalne PLAY, bez stanu
  powrotu, albo zwraca `no_media` (UX-HA-014).
- LINE (UX-LVL-009): usługa audio odrzuca polecenia głośności i MUTE kodem
  `unsupported_in_output_mode`, a przy wejściu w LINE kasuje MUTE. UI Core w LINE nie wysyła
  MUTE: POWER‑KLIK na PLAYER nie ma akcji, a przy `display=NONE` działa tylko standby
  i wybudzenie.
- Ustawienia wspólne z WWW (UXD-036): UI Core nie trzyma własnej kopii trwałej. Czyta je
  z jednej usługi ustawień i zapisuje przez nią, a zmiana z WWW dociera do UI przez
  snapshot. Konflikt ze szkicem MENU przy zmianie tej samej nastawy z WWW: **DO USTALENIA**.
- Kod SETUP i hasło sesyjne trafiają z usługi auth wyłącznie do prezentacji lokalnego ekranu
  i do natywnej konsoli USB. Nie są częścią snapshotu publikowanego do API i WS (UX-SEC-001).

## 4. Model widoku

- **Szablon trzystrefowy:** `header` (tekst, statyczny), `center` (tekst aktywnej pozycji,
  może się przewijać), `footer` (`x/y`, znacznik `GRA`, `IP: …`), wskaźniki (ikony).
  Zawartość według UX-SCR-001…004.
- **Metadane radia:** artysta i tytuł z `StreamTitle` dzielone na pierwszym ` - `, z opcjonalną
  zamianą stron według flagi stacji (UXD-060; WWW-033). Podział liczy usługa radia, a UI Core,
  WWW i API dostają już gotowe pola.
- **PLAYER:** źródło, nazwa stacji albo pozycji, artysta i tytuł, stan transportu, głośność,
  MUTE, LINE, parametry audio, poziomy VU L/P, stan sieci, ikona BT. Brak danych to puste
  pole, nigdy dane poprzedniej pozycji.
- Teksty w UTF-8. Czcionki każdej klasy muszą mieć polskie znaki (DO USTALENIA w
  [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md)).
- Model widoku jest deterministyczny: ten sam stan i czas dają ten sam model, co
  umożliwia testy złote (§8).

## 5. Czas, przewijanie, VU

- **Czas powrotu:** jeden timer, restartowany każdym zdarzeniem użytkownika na ekranie
  innym niż PLAYER (UX-TMO-001/002).
- **Przewijanie** (UX-SCR-005): tylko `center`; sekwencja: pauza początkowa, ruch, reset
  przy zmianie. Zachowanie po dojściu do końca (pauza końcowa, powrót, pętla), prędkości
  i pauzy: **DO USTALENIA**.
- **VU** (UX-DSP-001): pomiar z PCM po stronie audio, filtr w UI Core (narastanie,
  podtrzymanie i opadanie peaku), stany „brak danych” i „STOP” jako neutralne. Parametry
  **DO USTALENIA**. Kandydatem z planów GEN1 było 15/350 ms (`tag:docs/TODO.md` D002), bez
  weryfikacji.
- **Spectrum** (UX-DSP-002): FFT liczone poza zadaniem UI, z budżetem CPU/FPS (liczby
  **DO USTALENIA**) mierzonym na urządzeniu. Wynik pomiaru decyduje o dostępności w Stable.

## 6. Gesty

- Jeden rozpoznawacz (jeden kod i te same testy) dla KEY enkodera, KEY Buttons3 i POWER
  (UX-INP-002), z dwoma zestawami parametrów: KEY (EC11 i Buttons3) oraz POWER. Wartości
  startowe według UX-INP-004 (UXD-043): KEY — DŁUGO 500 ms, okno dwukliku 300 ms; POWER —
  debounce 50 ms, okno dwukliku 400 ms, DŁUGO 3000 ms. Debounce EC11 i przycisków: z pomiaru
  (**DO USTALENIA**). Wartości są kalibracyjne, trzymane w jednym miejscu konfiguracji
  i nie zmieniają semantyki gestów. [P]
- Rozstrzyganie KLIK/DWUKLIK (UX-INP-005): UI Core podaje rozpoznawaczowi dla każdego
  przycisku, czy DWUKLIK ma na bieżącym ekranie akcję (KEY: PLAYER i MENU; POWER: PLAYER).
  Gdy nie ma, KLIK jest emitowany od razu; gdy ma, dopiero po oknie dwukliku. [P]
- DŁUGO jest emitowane raz, w chwili przekroczenia progu; zwolnienie po DŁUGO nie emituje
  KLIK (UX-INP-006).
- `display=NONE` (UX-INP-007): UI Core odrzuca gesty enkodera i KEY, a dla POWER zgłasza brak
  akcji DWUKLIK, więc POWER‑KLIK działa bez okna.
- Guard wybudzenia (UX-PWR-003): po wejściu w standby wymagane jest stabilne zwolnienie
  POWER, a dopiero potem nowe naciśnięcie. GEN1 próbował 300 ms zwolnienia i 180 ms
  naciśnięcia bez potwierdzenia HIL (`tag:docs/TODO.md` D080); wartości **DO USTALENIA**.
- Krok adaptacyjny głośności (UX-VOL-003): 1 → 2 → 5 punktów. Progi prędkości obrotu
  i czasu przytrzymania (Buttons3): **DO USTALENIA**. Krok jest liczony tylko dla ekranu
  GŁOŚNOŚĆ.
- Deskryptor płyty określa piny i kierunek obrotu (UX-INP-003, G2-BOARD).

## 7. Prezentacja i backend

- Logiczne płótno klasy: `MONO128x64` 1 bpp (1 KiB ramki), `GRAY256x64` 4 bpp (8 KiB),
  `COLOR480x320` RGB565 (300 KiB pełnej ramki, w praktyce rysowanie regionami) — arytmetyka,
  nie pomiar. `NONE` nie ma płótna.
- Prezentacja oznacza regiony zmienione, a backend przesyła tylko je. Cel: brak migotania
  i minimalny ruch na magistrali. [P]
- Interfejs backendu [P]: `init`, `setOrientation`, `setBrightness`, `setContrast`,
  `setInvert` (jeśli wspierane), `flush(region)`, `panelOff` / `panelOn` (standby, UXD-009).
- `MONO128x64` ma jeden kod prezentacji, a różnice SSD1306/SSD1309/SH1106/CH1116G
  (offsety kolumn, adresowanie, inicjalizacja) są wyłącznie w backendzie (UXD-004).

## 8. Testowanie

1. **Host, rozpoznawacz gestów:** skrypty zdarzeń z czasem (naciśnięcia, zwolnienia,
   impulsy enkodera), oczekiwane gesty i kroki; identyczne dla EC11 i Buttons3.
2. **Host, UI Core:** testy sterowane tabelą przejść kontraktu §3. Każda komórka to
   przypadek: oczekiwany ekran, komendy do usług i brak efektów ubocznych.
3. **Host, model widoku:** złote zapisy tekstowe modeli dla scenariuszy UX-SCR (MUTE, LINE,
   `GRA`, `x/y`, długie nazwy, puste dane).
4. **Host, prezentacja:** render do pamięci dla każdej klasy i porównanie ze złotym obrazem
   lub skrótem. Kontrola, czy tekst nie wychodzi poza strefę.
5. **HIL automatyczny:** obraz bench udostępnia przez konsolę USB skrót bieżącej ramki
   i model widoku [P]. Testy wykonują sekwencje gestów (symulowane wejście albo API) i
   porównują skróty. W GEN1 zdalny HIL nie widział ekranu (`getscreen` dawał tylko
   konfigurację), przez co prawie żaden test UX nie przeszedł fizycznie.
6. **Odbiór fizyczny OWNERA:** orientacja, czytelność, migotanie, płynność przewijania i VU,
   kierunek obrotu — dla każdej klasy ekranu osobno.
7. **Budżet:** pomiar CPU, FPS i braku underflow dla Spectrum i VU (UX-DSP-002).

## 9. Wdrożenie M5a (2.0.6)

Kod: `firmware/ui/` (`ui_core`, `vu_filter`, `canvas`, `renderer_color`, `renderer_gray`,
`ui_services`, `demo_feed`, `assets_generated`), testy `test/test_ui` i `test/test_ui_services`.

- **Ekrany:** BOOT, PLAYER, GŁOŚNOŚĆ, STACJA, ŹRÓDŁA; przygotowane w modelu: MENU, ERROR,
  UPDATE, GOODBYE (bez gestów). POWER‑DWUKLIK (MENU) i POWER‑DŁUGO (SOFT_STANDBY) nie mają
  jeszcze skutku (liczone jako gest bez akcji).
- **Tabela gestów** jako dane (`UiCore::effectFor`): wiersze PLAYER Głośność / Nawigacja / LINE,
  GŁOŚNOŚĆ, STACJA, ŹRÓDŁA. Podekrany otwierają się tylko z PLAYER i wracają tylko do PLAYER
  (test każdej akcji na każdym podekranie).
- **Jedno źródło prawdy:** `UiInput` jest kopią stanu usług (AudioService, LevelControl,
  RadioPlayer, sieć) branej pod blokadą API, a komendy idą przez `ServicePort` do tych samych
  wywołań co API. Wybór stacji to sesja RadioPlayer z M4a (odpowiedź na „DO USTALENIA” z §3):
  NEXT/PREV z API otwiera STACJA na PLAYER, a „Czas powrotu” STACJA liczy RadioPlayer.
  GŁOŚNOŚĆ i ŹRÓDŁA mają timer w UI Core.
- **Wartości techniczne (UX_CONTRACT §15.2):** komunikat krótki 1500 ms; krok adaptacyjny:
  obroty co ≤120 ms w jednym kierunku, od 4. kroku 2, od 8. kroku 5; VU: narastanie 15 ms,
  opadanie 350 ms, podtrzymanie peaku 800 ms, opadanie peaku 1200 ms (pełna skala, liniowo,
  bez danych → 0); przewijanie: pauza 1500 ms, ruch 40 px/s (kolor) / 24 px/s (szarość), pauza
  na końcu 1500 ms, potem od początku.
- **Kod SETUP:** tylko w prezentacji (pasek PLAYER). `ViewModel::toText()` i `VXUI1 state` go
  maskują, a `VXUI1 snap` jest odrzucany, gdy kod jest na ekranie.
- **L0:** ramka RGB565 w PSRAM (300 KiB), klatka co 33 ms w `loopTask` (rdzeń 1), blokada API
  z czekaniem 5 ms (przy zajętej klatka jest pomijana). Wysyłane są tylko zmienione prostokąty
  (`St7796s::blitStride`). `UISTAT` co 10 s.
- **Konsola bench:** `VXUI1 <akcja>|state|stats|snap`, tylko w obrazie bench (brak w control).


## 10. Wdrożenie M5b (2.0.7)

Kod: `firmware/input/` (`input_logic` — host, `input_esp` — ESP32), `firmware/core/power_state`,
MENU i STANDBY w `firmware/ui/ui_core`, testy `test/test_input`, `test/test_ui`, `test/test_levels`.

- **Warstwa wejść** (niezależna od UI Core): zadanie `input` (1 ms, priorytet 3, rdzeń 1, bez
  ISR) próbkuje linie, filtruje drgania (KEY i Buttons3 20 ms, POWER 50 ms), dekoduje kwadraturę
  EC11 (tablica Graya, zdarzenie w stanie spoczynku przy |suma| ≥ 2, niepoprawne skoki liczone
  jako `invalid`, kierunek i spoczynek 00/11 z deskryptora płyty `LocalInputPins`) i wkłada
  zdarzenia do ograniczonej kolejki SPSC (32 pozycje, przepełnienie liczone jako `dropped`).
  UI Core odbiera je w `loopTask` pod blokadą API (≤ 8 zdarzeń na przebieg).
- **Rozpoznawacz** (`GestureRecognizer`, jeden kod dla KEY EC11, KEY Buttons3 i POWER):
  KEY — DŁUGO 500 ms, okno dwukliku 300 ms; POWER — DŁUGO 3000 ms, okno 400 ms. KLIK idzie od
  razu, gdy DWUKLIK nie ma akcji na bieżącym ekranie (flagi z `keyDoubleHasAction()`
  / `powerDoubleHasAction()` po każdym zdarzeniu). DŁUGO raz, w chwili progu. Przycisk wciśnięty
  przy starcie jest ignorowany do zwolnienia.
- **Buttons3** = enkoder 1:1: A = lewo, B = prawo, przytrzymanie A/B powtarza (400 ms, potem co
  100 ms), KEY przez ten sam rozpoznawacz. `input=none` — działa tylko POWER (bez UI tylko
  POWER: `headlessPower` — KLIK = MUTE poza LINE, DŁUGO = standby, w standby KLIK = wybudzenie).
- **Wykrycie modułu (od 2.0.8, G2-INPUT-L0):** przy starcie każda z linii A/B/KEY jest czytana
  raz z wewnętrznym pull‑down i raz z pull‑up (`probeLine`). Linia trzymana przez moduł
  (zewnętrzny pull‑up albo styk zwarty do GND — EC11 może spoczywać z zamkniętym A lub B) daje
  oba odczyty równe (`probe_a=high|low`); linia otwarta idzie za podciąganiem (`open`). Moduł
  jest obecny, gdy żadna linia nie jest `open`; inaczej linie są podawane jako spoczynkowe
  (`INPUT ... active=none`) i działa tylko POWER (GPIO42, pull‑up). W 2.0.7 sonda wymagała
  stanu wysokiego na wszystkich trzech liniach, więc EC11 zatrzymany z zamkniętym stykiem A
  wyłączał wejście lokalne na całą sesję (L0: `probe_a=0`, obrót i KEY bez reakcji).
- **Kierunek na L0/M0 (pomiar 2026-12-31):** obrót w prawo zamontowanego EC11 ściąga B przed A
  (11 → 10 → 00 → 01 → 11), więc deskryptor `voxone_bench` ma `encoderReverse = true` (tak samo
  liczył GEN1, `gen1-r11c-hw07` VoxEncoder). Moduł: 4 przejścia na zapadkę, spoczynek 11,
  najkrótszy stabilny odcinek A/B 69 ms, KEY 146 ms przy próbkowaniu 1 ms (bez widocznych drgań).
- **Gesty POWER (UX_CONTRACT §3):** KLIK = MUTE (tylko wyjście lokalne; w LINE brak akcji),
  DWUKLIK = MENU (tylko z PLAYER), DŁUGO ≈ 3 s = SOFT_STANDBY z każdego ekranu (pending wyboru
  jest anulowany). W MENU POWER‑KLIK odrzuca szkic i wraca do PLAYER.
- **MENU:** poziomy AUDIO / WYŚWIETLACZ / INFORMACJE. Nagłówek = poziom (`<POZIOM> • EDYCJA`
  w edycji), środek = pozycja i wartość, stopka `x/y`. Pozycje: AUDIO — tryb wyjścia, maks.
  głośność / poziom LINE, głośność po starcie, wartość po starcie (tylko stała i nie LINE), tryb
  enkodera; WYŚWIETLACZ — jasność (5…100, podgląd na żywo), prędkość przewijania (10…120 px/s),
  pauza przewijania (0…10 s), czas powrotu (0 = wyłączony); INFORMACJE — wersja, IP, sieć (SSID
  i RSSI; SSID nie wychodzi do logów: `center=<private>`), źródło, pamięć, czas pracy. Bez MAC,
  numerów seryjnych, sprzętu, WiFi, OTA i resetu.
- **Szkic:** KLIK zapisuje przez `LevelControl::update` — to samo wywołanie co
  `PATCH /api/v2/settings` — z warunkiem `expectedRevision` (rewizja z chwili wejścia w edycję).
  Zmiana z WWW w trakcie edycji daje `conflict` i komunikat „Zmieniono w WWW”; nic nie jest
  nadpisane (odpowiedź na „DO USTALENIA” z §3). DWUKLIK / DŁUGO odrzucają szkic i zostają na
  pozycji; POWER‑KLIK i czas powrotu odrzucają szkic i zamykają MENU. Podgląd jasności jest tylko
  w modelu widoku; snapshot API ma wartości zapisane.
- **SOFT_STANDBY** (`core::PowerState`, przyczyny `button|api|play`): wejście — `LevelControl`
  zapamiętuje głośność, wyjście jest ściszane przez rampę (`requestLevel(0)`), po 350 ms
  `RadioPlayer::stop` (bez trzasku), GOODBYE „Do widzenia!” 1200 ms, potem czarna ramka,
  podświetlenie 0 i panel `DISPOFF`+`SLPIN`. W standby aktywny jest tylko POWER (A/B/KEY liczone
  jako `masked`), a guard wymaga zwolnienia POWER po wejściu. Wybudzenie POWER‑KLIK lub API play
  — PLAYER z zapamiętanym źródłem i stacją, bez autoodtwarzania (poza play z API), MUTE wyłączony,
  głośność według reguły startu. Sieć zostaje włączona.
- **Wydajność (L0, HIL 2.0.7, obraz `09a252a`):** kolejka prostokątów flush (wyrównanie do
  parzystych x/w, szybka ścieżka `writePixels`), odcinki VU i bufor paska tytułu, flush porcjami
  ≤ 480×24 px między przebiegami pętli. PLAYER z radiem i przewijanym tytułem: 30 FPS, CPU UI
  15 % (M5a: 47 %), transfer ~85 KB/s, najdłuższa porcja flush 11 ms; radio + 4 WS + HTTP:
  29–30 FPS, CPU 15–17 %; przełączanie ekranów gestami: 24–25 FPS, CPU 22–27 %, najdłuższe
  rysowanie pełnej listy 40–61 ms (rysowanie w pętli; przesył już porcjami). Wybudzenie panelu
  kosztuje 5 ms (SLPOUT), nie 120. Przerwy I2S poza startem strumienia: 0. Stos `loopTask`: min.
  2592 B wolnego, sterta min. 121 KB.
- **Konsola bench:** `VXIN1 <skrypt>|stat|pins` — wstrzyknięcie poziomów linii (z drganiami)
  do tego samego `InputEngine`; `INPUTSTAT` co 10 s. Tylko obraz bench.


## 11. Wdrożenie M5c (2.0.9)

Koszt przewijania i list na L0 (VOX-GEN2-23) oraz ustawienia wyświetlacza i wejścia w WWW
(`docs/gen2/WWW_PANEL.md` §8).

- **Gdzie szedł czas (pomiar 2.0.8 na L0, `VXUI1 bench` + UISTAT):** wysyłanie pikseli
  (`writePixels` czekało na każde 64 B FIFO — CPU zajęte przez cały transfer, ~3,2 MB/s; pełna
  ramka 97 ms, pasek tytułu 9 ms), pełne wypełnianie ramki 300 KiB w PSRAM (9,5 ms) dwa razy na
  zmianę ekranu, przewijany środek list przerysowywał i wysyłał całą strefę 480×192 na każdy
  krok, a przewijany tytuł wysyła cały pas tekstu (448 × ~42 px) na każdy krok. Na L0 każdy
  wysłany bajt jest czytany z ramki w PSRAM (~6 MB/s z kopiowaniem), więc koszt zależy od liczby
  kroków, nie od prędkości.
- **Zmiany:** ST7796S przez `spi_master` z DMA (dwa bufory 8 KiB w pamięci wewnętrznej; pętla
  kopiuje i zamienia bajty, transfer idzie w tle; porcja flush na przebieg = 8192 px, tylko całe
  wiersze); `TextStrip` — gotowy pasek tekstu dla tytułu PLAYER i środka list (klucz regionu bez
  przesunięcia, krok = kopia pasa 392×60 lub 448×42); marquee co najwyżej co 50 ms (20 kroków/s,
  krok 2 px przy 40 px/s; VU dalej 30 FPS); pełne przerysowanie bez wypełniania całej ramki
  (PLAYER wypełnia tylko szczeliny między regionami; test: każda scena narysowana na śmieciach =
  świeża ramka); tablica mieszania alfa dla bieżącego tła; wypełnienia słowami 32‑bit.
- **Wynik HIL L0 (to samo radio, tytuł 48 znaków przez przekaźnik ICY hosta; 2.0.8 → 2.0.9):**
  długi tytuł 40 px/s: CPU pętli UI 418 → 290 ‰ (bez blokującego czekania na DMA 242 ‰), przesył
  630 → 459 KB/s; krótki tytuł (bez przewijania) 140 → 174 ‰ (148 ‰ bez czekania DMA); długi tytuł
  120 px/s 315 → 248 ‰; gesty na listach 369 → 232 ‰, najdłuższa klatka 57 → 28 ms, 23,8 → 25,7 FPS;
  radio + 4 WS + HTTP 442 → 330 ‰, 27,6 → 28,7 FPS. Bench: pełny PLAYER 33,8 → 17,5 ms, pełna
  lista 24,7 → 13,4 ms, GŁOŚNOŚĆ 23,3 → 12,5 ms, pełna ramka na przewodzie 97 → 64 ms (granica
  40 MHz). Przerwy I2S poza startem: 0 (P12 bez regresji). `cpu_permille` liczy czas ścienny pracy
  UI razem z blokującym czekaniem na DMA (`wait_pm`), gdy rdzeń jest wolny dla innych zadań.
- **Zostaje:** krótki tytuł kosztuje ~15 % (VU 30 FPS, rdzeń UI ~7 %); długi tytuł dalej
  przesyła cały pas na krok — dalsze zejście wymaga ramki/paska w pamięci wewnętrznej, DMA prosto
  z PSRAM (ramka w kolejności bajtów panelu) albo rzadszego kroku; pełna zmiana ekranu to nadal
  ~25–28 ms rysowania w jednej klatce i ~64 ms przesyłu porcjami.
- **Konsola:** `UISTAT … wait_pm=<‰> render_max_screen=<ekran>`; `PANEL backlight=<n>` przy
  każdej zmianie podświetlenia (WWW, MENU, wybudzenie); tylko bench: `VXUI1 bench` → `UI bench
  render player_full=<avg/max µs> scroll_steps= step_avg= step_max= scroll_px= list_full=
  list_move= volume_full= fill_full= text_b40=` i `UI bench flush full_call= full_wire=
  strip_call= strip_wire= spi_hz=` (sceny na osobnym płótnie, potem ponowne wysłanie bieżącej
  ramki).


## 12. Wdrożenie M4e (2.0.10): ekran NET_SETUP

Ekran systemowy **KONFIGURACJA WI‑FI** (`Screen::NetSetup`, id `net_setup`) dla AP
konfiguracyjnego ([WIFI.md](WIFI.md)). UI Core otwiera go, gdy `UiInput.netSetup` (AP działa albo
startuje; wypełnia `ui_services::fillNetSetup` ze stanu menedżera Wi‑Fi), z każdego ekranu poza
GOODBYE i SOFT_STANDBY (otwarty wybór stacji jest anulowany), i wraca do PLAYER, gdy AP znika.
Gesty: tylko POWER‑DŁUGO → SOFT_STANDBY (`powerOnly`); enkoder i KEY nic nie robią.

- **COLOR480x320:** pasek 0–52 z nagłówkiem; środek 52–280: „1. Połącz telefon z siecią Wi‑Fi:”
  i nazwa AP (B30), „Hasło (bez spacji):” i hasło (B40, kolor ostrzegawczy, grupy po 4 znaki
  rozdzielone spacją; hasło z samych szerokich liter, do 532 px w B40, rysowane B30 — nigdy ucięte), „2. Otwórz w przeglądarce:” i `http://192.168.4.1` (B26); pasek stanu
  z tonem: uruchamianie, brak sieci / zapisana sieć niedostępna (z przyczyną) / uszkodzona
  konfiguracja, „Łączenie z wybraną siecią…”, „Nie połączono: <przyczyna> — spróbuj ponownie”,
  „Połączono: IP … — kończenie konfiguracji”. Nic nie jest przewijane; każdy wiersz jest
  dopasowany do szerokości (`test_ui` `test_net_setup_fits`: najszersza możliwa nazwa AP i hasło
  mieszczą się w obu układach).
- **GRAY256x64:** 4 wiersze: `WI-FI: <AP>` (R13), `HASŁO: <hasło>` (B16, przy szerokich literach
  R13), adres (R13), stan (R10).
- **Sekret:** hasło AP jest w modelu widoku tylko na czas rysowania tego ekranu i jest zerowane po
  użyciu; `toText` (golden, logi) pisze `password=<redacted>`, a `VXUI1 snap` podaje tylko
  `ap_password_visible`. Zrzut tego ekranu nie trafia do pakietów HIL.
- **display=NONE:** te same dane na natywnej konsoli USB (`NETSETUP …`, [GEN2_API.md](../GEN2_API.md)
  „Wi‑Fi i portal konfiguracji”).
- **Zostaje — PENDING OWNER:** czytelność nazwy i hasła na fizycznym ST7796S z odległości
  telefonu (kontrast koloru ostrzegawczego, grupowanie po 4) i SSD1322.

## 13. Wdrożenie M4f (2.0.11): VoxOneBT jako źródło

Drugie źródło po radiu. ŹRÓDŁA pokazuje listę z `SourceManager::available()` (Radio internetowe,
VoxOneBT — tylko gdy moduł został rozpoznany jako zgodny albo jest aktywny); zatwierdzenie idzie
przez `ServicePort::selectSource` → `SourceManager::select`, ten sam mechanizm co
`PUT /api/v2/sources` ([GEN2_API.md](../GEN2_API.md) „Źródła i VoxOneBT”). Połączenie telefonu
nie zmienia ekranu ani źródła.

- **UiInput:** `btState` (`BtUiState`: Unavailable, Waiting, Connected, Playing, Paused,
  Switching — `ui_services::btUiState` z widoku łącza i trasy PCM), `album`; `artist`/`title` to
  metadane AVRCP tylko przy połączonym telefonie, `sampleRate` z A2DP. Pola radia (kodek,
  bitrate, tytuł ICY) są dla VoxOneBT czyszczone; VU pochodzi z tego samego toru PCM biblioteki
  (P13), więc skala i filtr są jak dla radia.
- **PLAYER:** pasek stanu „Moduł BT niedostępny” (ton błędu), „Czekam na telefon”, „Połączono”,
  „Gra” (ton OK), „Pauza”, „Przełączanie…” (ton zajętości); format tylko przy graniu: „44,1 kHz”
  / „48 kHz” (kodek nieznany — nie jest zgadywany). Wiersz stacji pokazuje album, a bez niego
  `ViewModel::placeholder`: „Brak metadanych” (telefon połączony) albo „Brak telefonu”; radio
  zachowuje „Brak stacji”. Nic z radia (stacja, tytuł) nie zostaje na ekranie VoxOneBT.
- **Gesty (UX_CONTRACT §3, źródło bez listy):** KLIK = PLAY/PAUSE do telefonu (AVRCP; stan wraca
  z telefonu), obrót w trybie Nawigacja i DŁUGO w trybie Głośność = nakładka „Brak listy”,
  DŁUGO w trybie Nawigacja = GŁOŚNOŚĆ, DWUKLIK = ŹRÓDŁA. Głośność, MUTE i LINE działają jak dla
  radia (jedna warstwa tłumienia w MAIN; suwak telefonu przestawia głośność MAIN).
- **Klatki golden:** `player_bt_playing`, `player_bt_waiting`, `player_bt_unavailable` w obu
  prezentacjach; klatki radia bez zmian (`toText` dopisuje `placeholder=` tylko, gdy różni się
  od „Brak stacji”).
- **HIL L0 (obraz `c46ab45`, BlueALSA w roli telefonu):** `VXUI1 state` po rozłączeniu telefonu:
  PLAYER, źródło „VoxOneBT”, stan „Czekam na telefon”, pusta stacja z „Brak telefonu”; ekran
  logicznie zgodny z klatką `player_bt_waiting` (pakiet `VOXONE-GEN2-25-M4F-20270101T123444Z`).
- **Zostaje — PENDING OWNER/HIL:** odbiór wyglądu ekranów VoxOneBT na ST7796S i SSD1322 z
  prawdziwym telefonem; ikony źródeł w belce (poza M4f).


## 14. Wdrożenie M4g (2.0.12): źródło Home Assistant

Trzecie źródło (po radiu i VoxOneBT), zwykłe i bez automatów: ŹRÓDŁA → „Home Assistant” wybiera
je przez ten sam `SourceManager::select` co `PUT /api/v2/sources`, a bieżące źródło się zatrzymuje.
Urządzenie nigdy samo nie przełącza na HA ani z powrotem. Media przychodzą tylko przez
`POST /api/v2/ha/media` przy aktywnym HA ([GEN2_API.md](../GEN2_API.md) „Źródło Home Assistant”).

- **UiInput:** `haState` (`HaUiState`: Idle, Connecting, Playing, Finished, Error —
  `ui_services::haUiState` z `ha::HaSource::view()`). `title` / `artist` / `album` pochodzą z
  metadanych HA; bez tytułu pokazywany jest tytuł strumienia. `audioError` / `httpStatus` są
  ustawione przy błędzie. Pola radia (stacja) są czyszczone.
- **PLAYER:** pasek stanu:
  - „Czeka na Home Assistant” (brak mediów albo po STOP);
  - „Łączenie…” (ton zajętości);
  - „Gra” (ton OK), format przy graniu;
  - „Zakończono”;
  - „Błąd: serwer odmówił (HTTP n)” / „Błąd: …” (ton błędu).

  Wiersz stacji pokazuje album, a bez niego placeholder: „Brak mediów” (idle) albo
  „Home Assistant”. Nic z radia nie zostaje na ekranie HA.
- **Gesty (źródło bez listy):**
  - KLIK zatrzymuje grające media. Bez grających mediów KLIK to PLAY → `no_media`: urządzenie
    nie odtwarza starych mediów ponownie i nie udaje pauzy.
  - Obrót w trybie Nawigacja oraz DŁUGO w trybie Głośność → nakładka „Brak listy”.
  - DWUKLIK → ŹRÓDŁA.
  - Głośność, MUTE i LINE jak dla radia.
- **Panel WWW:** „Teraz gra” dla HA pokazuje tytuł/wykonawcę/album i „z <host>” (tylko host,
  z kanału WS administratora). PLAY jest wyłączony bez mediów, poprzednia/następna wyłączone,
  z podpowiedzią, że media wysyła Home Assistant.
- **HIL L0 (obraz `64babe6`):** `VXUI1 state` po wyborze HA: PLAYER, źródło „Home Assistant”,
  „Czeka na Home Assistant”, „Brak mediów”; przy mediach „Gra”, tytuł i album z HA, „WAV · 1411 kbit/s”;
  po końcu „Zakończono”; 404 → „Błąd: serwer odmówił (HTTP 404)”; `loop_stack_free` min 6160 B przy
  gestach ŹRÓDŁA/MENU (pakiet `VOXONE-GEN2-26-M4G-20270101T163937Z`).
- **2.0.13 (GEN2-27, TLS):** odrzucony certyfikat `https://` (stacja lub media HA) → „Błąd:
  certyfikat odrzucony”, brak zegara → „Błąd: brak czasu (TLS)” (ton błędu; powód tylko w API/WS
  `tls` / `tlsError`, panel dopisuje go do tekstu błędu). HIL L0 (obraz `64d8ee9`, pakiet
  `VOXONE-GEN2-27-TLS-20270102T022240Z`): tekst TFT dla badssl ×3, 4 lokalnych serwerów TLS i mediów
  HA; `loop_stack_free` min 6368 B.
- **Zostaje — PENDING OWNER/HIL:** odbiór wyglądu ekranu HA na ST7796S i SSD1322, odsłuch
  komunikatów TTS z prawdziwego HA.
