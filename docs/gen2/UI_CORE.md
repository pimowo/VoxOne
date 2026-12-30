# GEN2 — UI Core: architektura

Opis, jak firmware GEN2 realizuje [UX_CONTRACT.md](UX_CONTRACT.md). Decyzje:
[UX_DECISIONS.md](UX_DECISIONS.md) (zwłaszcza UXD-003, UXD-004). Układy:
[DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md).

Oznaczenia: elementy wynikające z decyzji OWNERA są normatywne; elementy oznaczone [P] to
propozycja architektoniczna do zatwierdzenia przez architekta, a „DO USTALENIA” to parametr
bez wartości.

Stan od 2.0.6 (M5a, VOX-GEN2-20): UI Core (`firmware/ui/`) z prezentacjami `COLOR480x320`
(ST7796S na L0) i `GRAY256x64` (SSD1322, tester M0) — zob. §9. Nie ma jeszcze wejść fizycznych
(EC11, POWER), MENU, standby ani `MONO128x64`.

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

