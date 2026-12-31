# VOX-GEN1-REUSE-AUDIT — co z GEN1 można wykorzystać w GEN2

Status: audyt analityczny, read-only. Źródło: wyłącznie tag `gen1-r11c-hw07` (obiekt tagu `e08c7f9b`,
commit `8c5804b`, 2026-12-23). Stan GEN2 do porównania: `main` po wydaniu `2.0.7`.
Konwencje jak w [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md): źródło zapisuję jako `tag:ścieżka[:linia]`,
[F] oznacza fakt odczytany z tagu, [W] wniosek audytora, OTWARTE sprawę nierozstrzygniętą.
Audyt niczego nie przenosi do GEN2. Wskazuje tylko kandydatów i warunki ich przyjęcia.

## 1. Zakres, metoda, luki

### Zakres

Przejrzane części tagu (1433 pliki, w tym 559 w `reference/`):

- `src/` (moduły VoxOne w `src/core`, pochodne yoRadio, biblioteki i sterowniki), `profiles/`,
  `locale/`, `myoptions.h`, `mytheme.h`, `partitions_voxone.csv`, `platformio.ini` (środowiska
  m0/s0/din0/l0 oraz warianty diagnostyczne i rollback-test);
- `assets/` (branding, czcionki, `yoradio_glcdfont.c`), `web-src/`, `data/www`;
- `test/` (273 pliki, 212 `*_native.cpp`, testy Python, `test/d090`);
- `scripts/` i `tools/`;
- `docs/`: ARCHITECTURE, YORADIO_LEGACY, STABLE_CONTRACT, DISPLAY_CONTRACT, HIL_STATUS,
  REGRESSION_BASELINE, ROADMAP, TODO (D0xx), a także HISTORY i VOXONE_SPEC;
- `reports/` (47 raportów GEN1);
- `reference/VoxOne` (stara referencja projektu z `VOXONE_BT_PROTOCOL.md` i szkicem VoxOneBT) oraz
  `reference/yoradio-main`, wyłącznie do ustalenia pochodzenia plików.

### Metoda

1. Lista plików tagu poza `reference/` z rozmiarami, porównana po nazwach z
   `reference/yoradio-main`. Pokrywające się nazwy to kandydaci na pochodne yoRadio. Potwierdzałem
   je nagłówkami plików i treścią `docs/YORADIO_LEGACY.md`.
2. Nagłówki licencyjne i adnotacje autorskie w plikach `src/` (BSD, LGPL, GPL, V-Tom, igorantolic).
3. Poziom dowodu ustalałem z `docs/HIL_STATUS.md`, `docs/STABLE_CONTRACT.md`, `docs/TODO.md` (D0xx)
   oraz raportów. Skala:
   - **kod**: tylko kod, brak testu;
   - **test hosta**: test natywny lub Python w tagu;
   - **HIL sw**: automatyczny HIL software (logi, konsola, API) bez oceny człowieka;
   - **HIL fiz**: fizyczny HIL potwierdzony przez OWNER (obraz, dźwięk, przyciski).
4. Każdy element oceniłem względem decyzji GEN2:
   - Stable to nowa aplikacja;
   - L0 jest targetem;
   - nowe API i UI Core;
   - wyświetlacze ST7796S, SSD1322 i 128×64;
   - bez starych profili;
   - MQTT nieużywane;
   - HA jako zwykłe źródło, bez automatyzacji HA w firmware.

### Klasyfikacja

- **USE**: można przyjąć treść (np. wartości, dane, zasób, narzędzie) bez zmian merytorycznych, po
  teście.
- **ADAPT**: przyjąć projekt lub algorytm i przenieść go do struktur GEN2 (`firmware/*`, API v2,
  UI Core). Kod wymaga przepisania interfejsu, logika zostaje.
- **REWRITE**: potrzeba jest realna, ale implementację GEN1 trzeba zastąpić. Z GEN1 bierzemy tylko
  wnioski i znane błędy.
- **DROP**: nie przenosić.
- **MISSING**: GEN2 tego wymaga, a GEN1 nie ma dojrzałego kandydata.

### Luki

- Historia tagu jest spłaszczona do jednego commitu `8c5804b` ("freeze cleaned GEN1 tree after
  HW-02..HW-07"). Nie da się datować zmian w kodzie ani przypisać ich autorom. Daty dowodów
  pochodzą wyłącznie z dokumentów.
- Tag przeszedł sanitizację. Nie odtwarzałem usuniętych identyfikatorów (MAC, adresy, nazwy sieci,
  ścieżki), a odwołania do nich w raportach traktuję jako niedostępne.
- `docs/VOXONE_SPEC.md` (4814 linii) i `docs/HISTORY.md` (1441 linii) przejrzałem wyrywkowo, według
  słów kluczowych i obszarów. 47 raportów przejrzałem po tytułach i wnioskach, nie w całości.
- Źródło firmware VoxOneBT (osobne MCU) nie występuje w drzewie tagu poza szkicem
  `reference/VoxOne/VoxOneBT/src/main.cpp`. Strona BT jest więc oceniona tylko od strony MAIN
  i protokołu. OTWARTE: gdzie jest źródło produkcyjnego VoxOneBT.
- Nie uruchamiałem testów GEN1. „Test hosta” oznacza, że test istnieje w tagu i według dokumentów
  przechodził, a nie że przeszedł w tym audycie.
- Nie oceniałem jakości audio ani obrazu. To wymaga HIL fizycznego.

## 2. Krótka ocena GEN1

[F] GEN1 to fork yoRadio (Audio.cpp/ESP32-audioI2S, AsyncWebServer, `display*`, `player`,
`netserver`, `config`) z dużą warstwą własnych modułów VoxOne w `src/core` (ok. 257 plików). Do tego
ok. 200 testów natywnych i rozbudowane narzędzia HIL. `docs/STABLE_CONTRACT.md` notuje
„RELEASE-GATING HIL PASS 2026-11-06” dla L0 i S0, a M0 i DIN0 mają build z HIL nieblokującym.

[W] Wartość GEN1 dla GEN2 leży w trzech miejscach:

1. **Własne moduły czyste logicznie**, zwykle nagłówkowe i testowane natywnie. Dotyczy to
   sekwencji folderów, klienta DLNA, parserów WAV, MPEG-TS i bitrate FLAC, polityk OTA, pierwszego
   uruchomienia, wznowienia PCM, scrolla, układów 128×64 i 128×32 oraz modelu VU/FFT. Można je
   przenieść jako algorytm z testami.
2. **Wiedza sprzętowa i wartości strojone na HIL**: kolejność CS karty SD przed resetem TFT,
   rejestry SSD1322, sterownik CH1116G, czasy POWER/KEY, wake guard, kontrakt UART i I2S z
   VoxOneBT.
3. **Narzędzia**: soak `chaos_v2`, walidacja pełnego obrazu, wersjonowane artefakty, generator
   brandingu, podglądy SSD1322. Duża część skryptów HIL i recovery jest już w GEN2 `scripts/`.

[W] Nie należy przenosić szkieletu aplikacji: `main.cpp`, `config` v7/EEPROM, profili,
`netserver`/AsyncWebServer, REST, `display*` yoRadio, MQTT. GEN2 zastąpił go własną architekturą.
To samo dotyczy rzeczy, które GEN2 już ma lepiej: radio i katalog, wyszukiwarka z weryfikowanym
TLS, auth, WS, warstwa wejść, UI Core.

[F] Fizycznych dowodów w GEN1 jest mało. Fizycznie potwierdzone są:

- wygląd Hi-Fi v5 na SSD1322 (M0, 2026-11-29);
- obsługa 3×SW na DIN0 (2026-11-27);
- nazwa BT (M0, 2026-11-29);
- bramka L0 i S0 z 2026-11-06.

Reszta stoi na teście hosta albo HIL sw. Wiele pozycji D0xx zostało otwartych: D080 (EC11 na S0),
D088 (DLNA/SD), D004 (OTA M0 `Update.end failed`), D090 (ID3), D081 (BT CORE).

## 3. Macierz GEN1 → GEN2

Skróty dowodów: kod / test hosta / HIL sw / HIL fiz. Ścieżki względem `gen1-r11c-hw07:`.

### 3.1 Zasoby wizualne

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 1 | Logo VoxOne (SVG, ciemne tło) | `assets/branding/svg/voxone-logo-dark-background.svg` | Znak marki | kod (zasób) | USE (już przyjęte) | Odnotowane w [UI_ASSETS.md](UI_ASSETS.md) jako własny znak z GEN1 `fdac598`; GEN2 go używa | brak nowych |
| 2 | Bitmapy logo startowego 480×320, 128×64, 128×32 | `assets/branding/display/*`, `src/displays/fonts/voxone_boot_logo_*.h` | Logo na ekranie startowym | test hosta (generator), HIL sw | ADAPT | Własny zasób; GEN2 potrzebuje logo na 128×64 w M5. Format nagłówka trzeba dopasować do `firmware/gfx` | podgląd bitmapy, pomiar rozmiaru flash, ocena wizualna na panelu (OWNER) |
| 3 | Generator brandingu | `tools/generate_display_boot_branding.py` | SVG/PNG → nagłówki 1-bit/RGB565 | test hosta | ADAPT | Lepiej generować z jednego źródła niż trzymać bitmapy ręcznie | test powtarzalności wyjścia (ten sam hash) |
| 4 | Ikony źródeł | `src/core/source_icons.h` | Ikony RADIO/BT/DLNA/SD/WEB w karuzeli | test hosta | ADAPT | GEN2 ma własny zestaw ikon w [UI_ASSETS.md](UI_ASSETS.md); GEN1 jest wzorem dla 1-bit 128×64 | porównanie z UI_ASSETS, czytelność na 128×64 (OWNER) |
| 5 | Sprite WWW i ikony PWA | `web-src/sprite.svg`, `web-src/icons/*`, `manifest.json` | Ikony panelu WWW | kod | DROP / do decyzji | GEN2 ma panel WWW v1 z własnymi zasobami ([WWW_PANEL.md](WWW_PANEL.md)). Nadają się tylko jako inspiracja | — |
| 6 | Czcionka zegara V-Tom 20 px | `src/displays/fonts/voxone_vtom_clock20.h` | Zegar na SSD1322 | HIL fiz (w Hi-Fi v5) | DROP / do decyzji | Nagłówek: GPL-3.0, VaraiTamas/yoRadio. Licencja zgodna, ale GEN2 ma własne czcionki w `third_party/`. Patrz rozdz. 6 | jeśli przyjęta: render na SSD1322 |
| 7 | Czcionki DS_DIGI, dsfont52/70 | `src/displays/fonts/DS_DIGI*`, `dsfont*.h` | Duże cyfry zegara yoRadio | kod | DROP | Pochodzenie DS-Digital niejasne (rozdz. 6); GEN2 ma czcionki z udokumentowaną licencją | — |
| 8 | `yoradio_glcdfont.c` + `patch_glcdfont` | `assets/yoradio_glcdfont.c`, `scripts/patch_glcdfont*` | Font 5×7 z łatkami PL/RU | test hosta | DROP | yoRadio; GEN2 ma własny render tekstu z polskimi glifami | — |
| 9 | Bootlogo yoRadio | `src/displays/fonts/bootlogo21x32.h`, `bootlogo99x64.h` | Logo yoRadio | kod | DROP | Cudzy znak; GEN2 ma własne logo | — |
| 10 | Motyw kolorów | `mytheme.h` | Paleta RGB565 dla ST7796 | kod | DROP | GEN2 ma tokeny UI Core; wartości z GEN1 można użyć tylko jako odniesienie | — |
| 11 | Podglądy Hi-Fi SSD1322 | `tools/render_ssd1322_hifi_previews.py` | Renderuje PNG podglądów 256×64 | test hosta | ADAPT | GEN2 ma `docs/gen2/ui_frames`. Narzędzie może posłużyć do generowania ramek referencyjnych M5 | porównanie z ramką z urządzenia |

### 3.2 Renderery i sterowniki

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 12 | Hi-Fi v5 SSD1322 | `src/displays/ssd1322_live_v5.h` | Samodzielny renderer 256×64: stacja, tytuł, VU L/R, zegar, scroll | **HIL fiz** (M0, 2026-11-29: scroll, przycinanie, brak migotania, VU) | ADAPT | Jedyny fizycznie potwierdzony wygląd GEN1. Układ i reguły przycinania są wzorem dla motywu SSD1322 w UI Core; kod do przepisania | testy ramek UI Core, porównanie z podglądem, ocena OWNER na M0/L0 |
| 13 | Compact Hi-Fi 128×64 | `src/displays/compact_hifi_128x64.h` | Wspólny układ 1-bit OLED, diff zmienionych pikseli | test hosta (`compact_hifi*`) | ADAPT | M5 potrzebuje 128×64. Układ i diff są cenne. Wada: UTF-8 Latin → ASCII, brak polskich glifów; GEN2 wymaga PL | testy ramek z polskimi znakami, diff = pełny render, ocena OWNER |
| 14 | Micro Hi-Fi 128×32 | `src/displays/micro_hifi_128x32.h` | Układ 128×32 | test hosta, HIL fiz częściowo (DIN0 3×SW scroll, 2026-11-27) | DROP / do decyzji | 128×32 nie jest na liście wyświetlaczy GEN2 | — |
| 15 | Sterownik CH1116G | `src/displays/ch1116g_driver.{cpp,h}` | Własny sterownik OLED 128×64 (zgodny z SH1106 z różnicami) | test hosta, HIL sw | ADAPT | Kandydat na sterownik 128×64, jeśli panel docelowy to CH1116G; własny kod VoxOne | inicjalizacja na panelu, przesunięcie kolumn, kontrast, standby panelu |
| 16 | Wybór backendu OLED (SSD1306/SSD1309/SH1106/CH1116G) | `src/displays/displayOLED128x64Runtime*`, `src/displays/display_backend_selection*` | Wybór sterownika w runtime | test hosta | REWRITE | GEN2 nie ma profili; wybór panelu robi `firmware/board`. Wiedza o różnicach paneli jest cenna | testy wyboru panelu w GEN2 |
| 17 | Rejestry SSD1322 | `src/displays/displaySSD1322*`, `src/displays/conf/displaySSD1322conf.h` | Inicjalizacja i geometria (V-Tom) | HIL fiz (M0) | USE (już przyjęte) | [UI_ASSETS.md](UI_ASSETS.md) odnotowuje wartości rejestrów z GEN1 M0 jako fakty; GEN2 `firmware/drivers/ssd1322.cpp` jest przepisany | brak nowych |
| 18 | Sterownik ST7796S (Adafruit_ST7796S_kbv) | `src/displays/...ST7796S_kbv*` | TFT 480×320 | HIL fiz (L0/S0, 2026-11-06) | DROP | GEN2 ma `firmware/drivers/st7796s.cpp`; biblioteka BSD zbędna | — |
| 19 | GC9A01A, ST7920, SSD1306 yoRadio, ILI9488 | `src/displays/display{GC9A01A,ST7920,...}` | Inne wyświetlacze | kod (GC9A01A i ST7920 „planned, not compiled”) | DROP | Poza listą wyświetlaczy GEN2 | — |
| 20 | Silnik scrolla | `src/core/display_scroll.h` (754 l.) | Pauza startowa → ruch → pauza końcowa → cykl; marquee karuzeli | test hosta (`display_scroll_*`), HIL fiz w Hi-Fi v5 | ADAPT | Semantyka czasów i stanów jest dopracowana; GEN2 UI Core ma własny scroll. Porównać i przejąć brakujące reguły | testy czasu scrolla w UI Core, test długich tytułów UTF-8 |
| 21 | Model VU/FFT | `src/core/audio_visual_core.h`, `local_pcm_vu_policy.h`, `bt_vu_state` | Pasma FFT dla L0, producenci i konsumenci VU bez blokad | test hosta, HIL sw | ADAPT | Wartościowy projekt bez blokad. Znany błąd: lokalny PCM i BT miały różne skale VU (globalny audyt VU) | test wspólnej skali, pomiar obciążenia CPU, ocena wizualna |
| 22 | Spectrum L0 z PCM | `src/displays/spectrum_preview.h` | Spectrum z PCM, rysuje tylko zmienione obszary | test hosta, HIL sw PASS 2026-11-29; HIL fiz PENDING | ADAPT | Wcześniejsza wersja była animacją demo niezależną od PCM. Tę poprawioną można przenieść | korelacja z sygnałem testowym, FPS, ocena OWNER |
| 23 | Model ekranów systemowych | `src/core/system_screen_model.h`, `update_display_view.h`, `update_bar_render_state.h` | Ekrany: start, aktualizacja, błąd, standby, pasek postępu | test hosta, HIL sw (D078 otwarte) | ADAPT | M5 przewiduje ekrany systemowe. Model stanów i teksty są dobrym wzorem | testy ramek UI Core dla każdego stanu |
| 24 | Karuzela źródeł | `src/core/unified_carousel_renderer*`, `carousel_marquee.h` | Karuzela źródeł na wszystkich panelach | test hosta, HIL fiz częściowo (DIN0) | REWRITE | GEN2 ma własny UX karuzeli ([UX_CONTRACT.md](UX_CONTRACT.md)); D077 otwarte | — |
| 25 | Tekst UTF-8 | `src/core/utf8_text.h`, `utf8Rus` (yoRadio) | Długość, obcinanie, mapowanie znaków | test hosta (`utf8_text`) | DROP | GEN2 ma własny tekst UTF-8 z PL; `utf8Rus` to yoRadio | — |
| 26 | Widżety yoRadio | `src/displays/widgets*`, `pages`, `commongfx`, `psframebuffer` | Stary system widżetów | kod, HIL fiz (L0/S0) | DROP | Zastąpione przez UI Core | — |

### 3.3 UI i sterowanie

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 27 | Transakcje menu | `src/core/ui_menu.{cpp,h}`, `menu_settings_merge.h` | Edycja ustawień z zatwierdzeniem lub odrzuceniem | test hosta (`ui_menu*`) | REWRITE | GEN2 ma menu UI Core i M5b. Z GEN1 wziąć listę przypadków brzegowych | porównanie przypadków testowych |
| 28 | Powrót do PLAYER po czasie | `src/core/return_player_timeout*` | Auto-powrót z menu | test hosta | DROP | Już w GEN2 (UX_DECISIONS) | — |
| 29 | Zdarzenia wejść UI | `src/core/ui_input*`, `local_input_backend*`, `encoder_ui_config*` | Zdarzenia LEFT/RIGHT/OK, NORMAL/REVERSED | test hosta, HIL fiz DIN0 3×SW | DROP | GEN2 `firmware/input` (M5b) to zastępuje | — |
| 30 | MUTE, LINE OUT, balans | `src/core/mute_state*`, `line_out_volume*`, `audio_balance*` | Stan MUTE, stały poziom LINE, balans L/R | test hosta, HIL fiz L0/S0 (balans 2026-11-06) | DROP (MUTE/LINE) / ADAPT (balans) | MUTE i LINE są w GEN2. Balansu GEN2 nie ma; jeśli będzie potrzebny, przenieść regułę | test balansu na PCM, odsłuch (OWNER) |
| 31 | Locale PL/EN/RU | `locale/displayL10n_{pl,en,ru}.h`, `l10n.h` | Teksty ekranu | kod | DROP | GEN2 ma własne teksty PL; RU nie jest wymagany | — |
| 32 | Serial CLI | `src/core/serialcli*` | Polecenia diagnostyczne przez UART | HIL sw | DROP | GEN2 ma konsolę ławy z białą listą VX. Przy dodawaniu poleceń wziąć z GEN1 tylko pomysły | — |

### 3.4 Radio i metadane

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 33 | Player yoRadio | `src/core/player.{cpp,h}` | Sterowanie Audio.cpp, kolejka komend | HIL fiz (L0/S0) | DROP | GEN2 `firmware/audio` i `firmware/radio` | — |
| 34 | Audio.cpp z łatkami VoxOne | `src/audioI2S/Audio.cpp`, `AudioEx.h` | Dekodowanie strumieni | HIL fiz | DROP | GEN2 używa `third_party` ESP32-audioI2S. Znane: `setInsecure` (Audio.cpp:308). Łatki GEN1 przejrzeć tylko pod kątem błędów, które GEN2 może mieć | porównanie łatek z third_party (osobne zadanie) |
| 35 | Łączenie URL HLS | `src/core/radio_url_resolution*`, `radio_url_request_parts.h` | Względne URL w M3U8 | test hosta (`hls*`) | ADAPT | Przydatne, jeśli GEN2 obsłuży HLS. Znane: łączenie „zgodnościowe”, nie RFC 3986 (D073) | testy RFC 3986 §5.4 |
| 36 | Parser MPEG-TS AAC | `src/audioI2S/mpeg_ts_aac_parser.{cpp,h}` | Wyciąga AAC z segmentów TS (HLS) | test hosta | ADAPT | Własny i czysty. Znane braki: CRC32 PAT/PMT, duplikaty continuity counter (D069), brak testu integracyjnego `Audio::loop()` (D071) | D069, D071, test z rzeczywistym strumieniem (HIL sw) |
| 37 | Polityka ponownego łączenia | `src/core/radio_reconnect_policy*`, `radio_connect_lifetime*` | Backoff, limity prób | test hosta | ADAPT | Porównać z polityką GEN2; wziąć wartości, jeśli GEN2 nie ma odpowiednika | test backoffu, soak z zerwaniami (chaos) |
| 38 | Wykrywanie formatu | `src/core/radio_format_detection*` | Content-Type ma pierwszeństwo nad rozszerzeniem | test hosta | ADAPT | Reguła jest dobra; sprawdzić, czy GEN2 ją ma | testy tabeli MIME |
| 39 | Watchdog mediów | `src/core/source_media_watchdog*` | Wykrywa zawieszony strumień lub brak PCM | test hosta, HIL sw | ADAPT | Przydatne dla stabilności Stable | test zawieszenia strumienia, brak fałszywych alarmów na wolnym starcie |
| 40 | Licznik bitrate FLAC | `src/core/flac_bitrate_meter.h`, `src/audioI2S/flac_decoder/flac_bitrate_math.h` | Bitrate do wyświetlenia | test hosta | ADAPT | Drobne, czyste; przydatne przy SD/DLNA | testy natywne |
| 41 | Metadane Artist–Title (ovol, zamiana) | SUPPLEMENT_AUDIT | Reguły zamiany Artist/Title | patrz [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) | — | Ocenione w SUPPLEMENT_AUDIT; tu nie powtarzam | — |
| 42 | `station_format`, `playlist_store`, `playlist_validation` | `src/core/station_format*`, `playlist_*` | Format listy stacji, walidacja | test hosta | DROP | GEN2 ma katalog i selekcję (`firmware/config/catalog`, `selection`) | — |

### 3.5 Katalog stacji i wyszukiwanie

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 43 | Katalog Radio Browser | `src/core/station_directory.cpp` | Wyszukiwanie de1/nl1 | HIL sw | DROP | `client.setInsecure()` (`station_directory.cpp:70`). GEN2 M4d ma weryfikowany TLS | — |
| 44 | „Moje stacje”, wyszukiwarka UX | SUPPLEMENT_AUDIT | — | — | — | Ocenione w [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) | — |

### 3.6 SD/VFAT, DLNA, kolejka

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 45 | Sekwencja folderów | `src/core/folder_sequence.h` (403 l.) | Następny/poprzedni, losowo, powtarzanie, koniec folderu | test hosta (`folder_sequence*`) | ADAPT | GEN2 nie ma SD (M4). Czysta logika z testami, najmocniejszy kandydat w tej grupie | testy natywne GEN1 przeniesione do manifestu GEN2, HIL SD |
| 46 | Katalog folderów | `src/core/folder_catalog.h` | Listowanie i sortowanie folderu | test hosta | ADAPT | Jak wyżej | test dużych folderów, nazwy PL/UTF-8, limit RAM |
| 47 | Runtime odtwarzania folderu | `src/core/folder_playback_runtime*`, `sd_menu_controller*` | Spina sekwencję z playerem i menu | test hosta, HIL sw (D088 częściowo) | REWRITE | Zależne od playera i menu GEN1 | — |
| 48 | Ścieżki SD | `src/core/sd_path*` | Normalizacja i bezpieczeństwo ścieżek | test hosta | ADAPT | Przydatne przeciw `..` i złym znakom | testy ścieżek złośliwych |
| 49 | Karta SD: kolejność CS | `src/core/sd_card.h:47-49` | Odznacza wszystkie CS przed sekwencją resetu TFT; bez tego CS karty może „pływać” nisko i karta wypada ze stanu SPI idle | kod + komentarz przyczyny; HIL fiz nieudokumentowany osobno | USE (wiedza) | Fakt sprzętowy L0: brak tej kolejności psuje init. Przyjąć jako regułę w `firmware/board` | HIL init SD + TFT na L0, zimny start |
| 50 | Polityka odczytu FAT | `src/audioI2S/local_file_read_policy.h` | Łączy odczyty FAT w bloki 1–4 KiB | test hosta, HIL sw | ADAPT | Mniej przerw przy odtwarzaniu z SD | pomiar przepływności i underrun na L0 |
| 51 | Parser nagłówka WAV | `src/audioI2S/wav_header_parser.h` | Przyrostowy RIFF | test hosta (`wav_*`) | ADAPT | Czysty, własny | testy z uszkodzonymi plikami (fuzz) |
| 52 | Parsowanie ID3 i testy D090 | parser w `src/audioI2S/Audio.cpp` (ESP32-audioI2S/yoRadio z łatkami R10D); testy `test/d090/*`, `test/id3_parser_execution_native.py`, `test/id3_metadata_contract_native.py` | ID3v2.2/2.3/2.4: TT2/TP1/TAL i TIT2/TPE1/TALB | test hosta; D090 otwarte | ADAPT (testy) / DROP (kod) | Parser nie jest własnym modułem VoxOne, tylko częścią Audio.cpp, który GEN2 zastępuje `third_party`. Wartość mają przypadki testowe D090 i znany błąd R10D (tytuł w callbacku albumu) jako kontrola parsera używanego w GEN2 | przypadki d090 uruchomione na parserze GEN2, syntetyczne v2.2/2.3/2.4, fuzz |
| 53 | Wznowienie PCM | `src/core/pcm_resume.h` | Wznawia od pozycji w ramkach PCM | test hosta | ADAPT | Przydatne dla SD/DLNA (resume po standby) | test pozycji po wznowieniu dla MP3/FLAC/WAV, odsłuch |
| 54 | Klient DLNA | `src/network/dlna_client.{cpp,h}` (62 KB) | SSDP, ContentDirectory Browse, paginacja; obsługa krótkich i pustych stron | test hosta (`dlna_client*`), HIL sw częściowo (D088) | ADAPT | GEN2 nie ma DLNA (M4). Duży, dopracowany kod; wymaga przepięcia na sieć GEN2 i limitów RAM | testy natywne, test z 2 serwerami (MiniDLNA, inny), D088 seek/stop |
| 55 | Preferencja serwera DLNA | `src/network/dlna_server_preference.h` | Zapamiętany serwer | test hosta | ADAPT | Drobne, zależne od ustawień GEN2 | test zapisu ustawień |
| 56 | Tryby odtwarzania | `src/core/media_play_mode*` | Normal/losowo/powtarzanie | test hosta | ADAPT | Razem z #45 | jak #45 |
| 57 | Kolejka i źródło HA | SUPPLEMENT_AUDIT, D087 | Kolejka mediów HA | HIL sw; D087 otwarte | — | Ocenione w [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md). Automatyzacje HA w firmware: DROP z decyzji GEN2 | — |

### 3.7 Sieć, WWW, API

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 58 | AsyncWebServer + netserver + REST | `src/AsyncWebServer/*`, `src/core/netserver.{cpp,h}` | Serwer WWW, REST, WS | HIL fiz | DROP | GEN2 ma własny `firmware/net` + API v2. Znany błąd: `nsBuf[BUFLEN=170]` obcina `variables.js` (D065) | — |
| 59 | Backpressure netserver | `src/core/netserver_backpressure*` | Ogranicza kolejkę WS przy wolnym kliencie | test hosta | ADAPT (reguła) | GEN2 `ws_feed` powinien mieć to samo zachowanie; porównać | test wolnego klienta WS, pomiar heap |
| 60 | Integralność zasobów WWW | `src/core/www_asset_integrity*`, `scripts/www_asset_manifest*`, `assets.vxwm` | Manifest i hash zasobów WWW | test hosta, Chromium | ADAPT | GEN2 ma `web_assets.h`; manifest z hashami przydaje się przy OTA zasobów | test zgodności hash po buildzie |
| 61 | Budowa zasobów WWW | `scripts/build_web_assets.py` | gzip z mtime=0, powtarzalny | test hosta (REGRESSION_BASELINE) | ADAPT | Powtarzalność buildów; sprawdzić, czy GEN2 już to zapewnia | dwa buildy dają ten sam hash |
| 62 | Panel WWW GEN1 | `web-src/voxone.{html,js,css}`, `dsp-client.js`, `advanced-audio.js` | Stary panel | Chromium, HIL fiz | DROP | GEN2 panel WWW v1 | — |
| 63 | Wi-Fi: ponowne próby i reasocjacja | `src/core/wifi_startup_retry*`, `wifi_reassoc_policy*` | Backoff przy starcie, reasocjacja po utracie | test hosta | ADAPT (wartości) | Porównać z `firmware/net/wifi_sta`; przejąć przypadki z testów | test zaniku AP, soak |
| 64 | Sesje i polityka dostępu | `src/core/security_session*`, `security_access_policy*`, `security_api*` | Logowanie, sesje | test hosta, HIL sw | DROP | GEN2 `firmware/auth` jest nowszy | — |
| 65 | MQTT | `reference/VoxOne/docs/MQTT.md`, wycofane w YORADIO_LEGACY | — | — | DROP | Decyzja GEN2: MQTT nieużywane | — |
| 66 | Nazwa HA | `src/core/ha_name_config*` | Nazwa urządzenia dla HA | test hosta | DROP / do decyzji | HA w GEN2 to zwykłe źródło; nazwa urządzenia należy do ustawień GEN2 | — |

### 3.8 VoxOneBT

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 67 | Protokół UART MAIN↔BT (PROTO2) | `src/core/bt_link*`, `reference/VoxOne/docs/VOXONE_BT_PROTOCOL.md` | Tekstowy protokół 921600 Bd: PROTO, CAPS, NAME_SET_1, BT_CTRL_1, AVRCP_STOP_1, VOL_PEER/VOL_LOCAL_ACK, SAMPLE_RATE, TITLE/ARTIST/ALBUM, OTA_STATE, PING/PONG, STATUS_BEGIN/END, DIAG, STANDBY_REQ, CLEAR_BONDS_REQ | test hosta (`bt_*`), HIL fiz częściowo (nazwa M0) | ADAPT | GEN2 nie ma BT (M4), a firmware VoxOneBT już mówi tym protokołem. Kontrakt trzeba zachować, kod MAIN przepisać | testy parsera, `tools/test_bt_proto2_pair.sh`, HIL z VoxOneBT (D079/D081) |
| 68 | Wejście I2S z BT | `src/core/bt_audio_input*` | I2S_NUM_1 RX, PCM z VoxOneBT | HIL fiz PARTIAL (M0 RX PCM) | ADAPT | Konfiguracja I2S RX jest faktem sprzętowym; GEN2 ma inny silnik audio | HIL PCM na L0, zmiana sample rate, odsłuch |
| 69 | OTA VoxOneBT przez UART | `src/core/bt_firmware_sender*` | MAIN wysyła obraz do BT | test hosta, HIL sw | ADAPT | Bez tego BT nie zaktualizuje się w polu. Wymaga weryfikacji obrazu i ochrony przed przerwaniem | test przerwania transferu, zły hash, powrót do starego obrazu (HIL) |
| 70 | Polityka głośności BT | `src/core/bt_volume*` | Synchronizacja głośności w sesji AVRCP | test hosta; raport VOXONEBT-RC1-BT-VOLUME-DOUBLE-ATTENUATION-AUDIT-1 | ADAPT | Znany błąd: podwójne tłumienie głośności. Przenieść regułę z poprawką | test braku podwójnego tłumienia, odsłuch |
| 71 | Firmware VoxOneBT (osobne MCU) | brak w tagu (tylko szkic w `reference/VoxOne/VoxOneBT`) | — | — | MISSING (w tym audycie) | Źródło produkcyjne poza tagiem. OTWARTE | — |

### 3.9 Wejścia i zasilanie

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 72 | Czasy POWER | `src/core/button_handler.h` | debounce 50, klik ≤ 400, dwuklik 400, długie 3000 ms | test hosta, HIL fiz (L0/S0) | USE (wartości) | Porównać z M5b; jeśli GEN2 ma inne, rozstrzygnąć na HIL fiz | test gestów POWER (OWNER) |
| 73 | Wake guard POWER | `src/core/power_manager.cpp` | Puszczony 300 ms, wciśnięty 180 ms | HIL sw; samobudzenie S0 po POWER OFF nierozwiązane (D080, D026) | ADAPT | GEN2 ma SOFT_STANDBY. Wartości są punktem startowym, a błąd S0 ostrzeżeniem | test samobudzenia przy każdym profilu sprzętu |
| 74 | Czasy KEY (OneButton) | `src/OneButton/*`, `src/core/controls.cpp:44-45` (`BTN_CLICK_TICKS=300`, `BTN_PRESS_TICKS=500`) | Klik i przytrzymanie KEY | HIL fiz DIN0 | USE (wartości) | Biblioteka zbędna (GEN2 `input_logic`); wartości do porównania | test gestów KEY (OWNER) |
| 75 | VoxEncoder (EC11) | `src/VoxEncoder/VoxEncoder.{cpp,h}` (na bazie igorantolic/ai-esp32-rotary-encoder) | ISR w IRAM, przyspieszenie liniowe 200 → 4 ms | test hosta (`ec11_direction`), HIL fiz: S0 EC11 brak reakcji (D080) | DROP | GEN2 M5b ma własny enkoder; z GEN1 tylko krzywa przyspieszenia jako odniesienie | — |
| 76 | Sekwencja wyłączania | `src/core/shutdown_sequence*` | Kolejność: wycisz, zapisz, wyłącz panel, uśpij | test hosta | ADAPT | Przydatne przy pełnym OFF (deep sleep), jeśli GEN2 go doda | test braku trzasku, zapis ustawień |
| 77 | Zegar RTC DS3231 | `src/core/rtcsupport.{cpp,h}`, `timekeeper.{cpp,h}` | RTC i NTP | kod, HIL sw | DROP / do decyzji | Pochodne yoRadio; GEN2 decyduje o RTC osobno | — |
| 78 | DSP ADAU1701 | `src/core/dsp_*` (np. `dsp_model`), `web-src/dsp-client.js` | Sterowanie DSP | HIL sw | DROP (na teraz) | Poza zakresem Stable; wrócić osobną decyzją | — |

### 3.10 OTA, partycje, recovery, skrypty i narzędzia HIL

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 79 | Zdrowie po OTA | `src/core/ota_boot_health*` | Zatwierdza obraz po zdrowym starcie, inaczej rollback | test hosta (`ota_*`), HIL sw (`*-ota-rollback-test`) | ADAPT | GEN2 nie ma OTA (M4). Logika rollbacku jest kluczowa | rollback na L0 w HIL (zły obraz, utrata zasilania) |
| 80 | Polityka aktualizacji | `src/core/ota_update_policy*`, `update_progress*`, `update_restart_coordinator*`, `web_update_state*` | Bramki aktualizacji, postęp, kontrolowany restart | test hosta, Chromium (`voxone_update_headless.py`) | ADAPT | Wzór dla OTA GEN2. Znany błąd: M0 `Update.end failed` (D004) | test przerwania, zły podpis lub hash, D004 |
| 81 | Partycje GEN1 (4 MB) | `partitions_voxone.csv` | app0/app1 po 0x1E0000, spiffs 0x30000 | HIL fiz | DROP | GEN2 ma `partitions/voxone_16MB.csv` z LittleFS | — |
| 82 | Pierwsze uruchomienie | `src/core/first_boot_transaction*`, `first_boot_captive*` | Transakcyjna konfiguracja startowa, portal | test hosta, HIL sw (D075 otwarte) | REWRITE | GEN2 ma SETUP code i provisioning; z GEN1 wziąć przypadki przerwania | lista przypadków przerwania |
| 83 | Recovery AP | `src/core/security_recovery*` | AP awaryjny po KEY przy starcie | test hosta, HIL sw | ADAPT | GEN2 potrzebuje recovery bez kabla. Reguły bezpieczeństwa trzeba dopasować do auth GEN2 | HIL: wejście w recovery, brak sekretów w logach |
| 84 | Kopia i przywracanie konfiguracji | `src/core/config_restore*` (VXCF), `config_format*` | Eksport i import ustawień | test hosta | REWRITE | Format VXCF związany z Config v7. GEN2 potrzebuje własnego formatu; idea i testy są wzorem | test odporności na uszkodzony plik |
| 85 | Config v7 / EEPROM / NVS | `src/core/config.{cpp,h}` | Ustawienia GEN1 | HIL fiz | DROP | GEN2 nie czyta NVS GEN1 (komentarz w `partitions/voxone_16MB.csv`) | — |
| 86 | Reset fabryczny | `src/core/factory_reset*` | Czyszczenie ustawień | test hosta; D085 otwarte | REWRITE | GEN2 ma inne magazyny; zachować listę „co czyścić” | test pełnego resetu |
| 87 | Diagnostyka | `src/core/diagnostics*` | Zrzut stanu | HIL sw | DROP | GEN2 `net_diag`, `net_trace` | — |
| 88 | Skrypty HIL i recovery | `scripts/{bridge_executor,bridge_plan_issue,dev_usb_inventory,esptool_*,hil_credentials,m0_*,recovery_ssh*,rom_flash_recovery,security_enforce_hil,spiffs_usb_recovery,uart_rx_logger,usb_registry_config}` | Stanowisko HIL | HIL sw | USE (już przyjęte) | Są w GEN2 `scripts/` | — |
| 89 | Soak chaos_v2 | `tools/chaos_v2*.py` | Długotrwałe obciążenie: zmiany stacji, zerwania, restart | HIL sw | ADAPT | GEN2 nie ma soaka. Narzędzie trzeba przepiąć na API v2 i WS | sucha próba na M0 tester, ograniczenie częstotliwości poleceń |
| 90 | Walidacja pełnego obrazu | `scripts/full_image_validation*` | Sprawdza bootloader, partycje, app, FS przed flashem | test hosta | ADAPT | Wzmocni bramki RC w HIL_LAB | test na obrazie 2.0.7 |
| 91 | Wersjonowane artefakty i identyfikacja buildu | `scripts/versioned_artifacts*`, `scripts/build_identity*` | Nazwy artefaktów z wersją i hashem | test hosta | ADAPT | GEN2 ma `version.h`; sprawdzić zgodność z [VERSIONING.md](VERSIONING.md) | porównanie z VERSIONING |
| 92 | Replay transportu | `tools/ahfm_transport_replay*` | Odtwarza nagrany transport strumienia | test hosta | ADAPT | Przydatne do testów radia bez sieci | test z nagraniem bez danych prywatnych |
| 93 | `tools/verify.ps1` | `tools/verify.ps1` | Zbiorcza weryfikacja w Windows | test hosta | DROP | GEN2 działa na Linuksie | — |

### 3.11 Testy

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 94 | Testy natywne modułów przenoszonych | `test/{folder_sequence,dlna_client,sd_path,wav_*,mpeg_ts_aac_parser,id3_*,hls*,flac_bitrate_*,ota_*,update_*,pcm_resume,display_scroll_*,compact_hifi*,spectrum*}*_native.cpp`, `test/d090` | Pokrycie logiki | test hosta | ADAPT | Zgodne z G2-TESTS w `docs/TODO.md`: przyjmować tylko razem z przeniesionym kodem | przejście w `test/manifest.json` GEN2, ASan/UBSan |
| 95 | Testy BT | `test/bt_*_native.cpp` | Parser i stan protokołu | test hosta | ADAPT | Razem z #67 | jak wyżej |
| 96 | Testy modułów porzucanych | `test/{config_*,security_*,websocket_*,www_*,station_*,ui_menu*,ui_input_events,button_handler,ec11_direction,local_input_*,oled128x64_*,st7796_*,ssd1322_*,micro_hifi*}*` | Pokrycie kodu GEN1 | test hosta | DROP (jako kod) | Kod docelowy nie istnieje w GEN2. Przypadki brzegowe warto przejrzeć jako listę kontrolną | — |
| 97 | Test Chromium aktualizacji | `test/voxone_update_headless.py` | Przepływ Web Update w przeglądarce | Chromium | ADAPT | Wzór testu OTA w panelu WWW v1 | uruchomienie w środowisku GEN2 (pułapki CDP w pamięci projektu) |
| 98 | Baza regresji rozmiarów | `docs/REGRESSION_BASELINE.md` | Rozmiary BIN jako sygnał | dokument | ADAPT (pomysł) | Rozmiar obrazu jako sygnał w bramce RC | — |

### 3.12 Elementy brakujące (MISSING)

| # | Element | Źródło | Co robił | Dowody | Klasa | Uzasadnienie wobec GEN2 | Testy przed przyjęciem |
|---|---|---|---|---|---|---|---|
| 99 | Polskie glify na 128×64 | — (GEN1 robi fallback do ASCII, #13) | — | — | MISSING | GEN2 wymaga PL na wszystkich wyświetlaczach | testy ramek z ąćęłńóśźż |
| 100 | Weryfikowany TLS dla DLNA/OTA z sieci | — (GEN1 `setInsecure`) | — | — | MISSING | DLNA lokalne jest HTTP; OTA z internetu wymaga podpisu lub TLS. GEN1 nie ma wzoru | decyzja architekta |
| 101 | Podpis obrazu OTA | — | — | — | MISSING | GEN1 sprawdza hash lub rozmiar, nie podpis [W] | decyzja architekta |

Liczba wierszy macierzy: 101 (3.1–3.12).

## 4. Najlepsi kandydaci

Kolejność według stosunku wartości do ryzyka [W]. Bez obietnic terminów.

1. **SD i media lokalne**: sekwencja i katalog folderów (#45, #46), `sd_path` (#48), reguła CS
   SD/TFT (#49), polityka odczytu FAT (#50), parser WAV (#51), `pcm_resume` (#53), a dla ID3 przypadki
   testowe D090 (#52).
   Rodzaj pracy: przeniesienie czystej logiki z testami do `firmware/storage` lub nowego modułu
   mediów, potem HIL SD na L0.
2. **Klient DLNA** (#54–#56): duży i dopracowany, ale trzeba go przepiąć na sieć GEN2 i
   ograniczyć RAM. Otwarte sprawy D088 zostają jako testy wejściowe.
3. **OTA** (#79, #80, #90): rollback, polityka aktualizacji, walidacja obrazu. Rodzaj pracy:
   przeniesienie modelu stanów i testów; D004 trzeba odtworzyć na GEN2 przed zamknięciem.
4. **Kontrakt VoxOneBT** (#67–#70): zachować protokół PROTO2 i I2S RX, bo firmware BT już go
   używa. Rodzaj pracy: nowy parser i stan po stronie MAIN, testy protokołu, HIL z BT.
5. **Wizualne M5**: Compact 128×64 (#13) plus polskie glify (#99), CH1116G (#15), ekrany
   systemowe (#23), Hi-Fi v5 jako wzór motywu SSD1322 (#12), reguły scrolla (#20), VU/Spectrum
   (#21, #22). Rodzaj pracy: przepisanie na UI Core z przejęciem wymiarów i reguł.
6. **Narzędzia**: chaos_v2 (#89), generator brandingu (#3), podglądy SSD1322 (#11), wersjonowanie
   artefaktów (#91).
7. **Wartości wejść i zasilania** (#72–#74): porównanie z M5b i rozstrzygnięcie na HIL fiz.

## 5. Czego nie przenosić

| Element | Powód |
|---|---|
| Szkielet aplikacji yoRadio (`main.cpp`, `player`, `display*`, `widgets`, `pages`, `controls`, `commandhandler`) | GEN2 to nowa aplikacja z UI Core i API v2 |
| Profile `profiles/{l0,m0,s0,din0}.h`, `myoptions.h`, `options.h`, `optionschecker` | Decyzja GEN2: bez starych profili |
| Config v7 / EEPROM / NVS GEN1, format VXCF | GEN2 nie czyta NVS GEN1 |
| AsyncWebServer, `netserver`, stary REST i panel WWW | GEN2 ma własny HTTP/WS i panel v1; znany błąd D065 |
| Katalog stacji z `setInsecure` | GEN2 M4d ma weryfikowany TLS |
| MQTT | Decyzja GEN2 |
| Automatyzacje HA w firmware | Decyzja GEN2 (HA jako zwykłe źródło) |
| GC9A01A, ST7920, ILI9488, VS1053, IRremote, GT911, LiquidCrystal | Poza sprzętem GEN2; częściowo już usunięte w GEN1 |
| Micro 128×32 | Poza listą wyświetlaczy GEN2 (do decyzji, pytanie 3) |
| DS_DIGI, dsfont, `yoradio_glcdfont.c`, `utf8Rus`, bootlogo yoRadio | Cudze zasoby lub niejasne pochodzenie; GEN2 ma własne |
| OneButton, VoxEncoder | GEN2 M5b ma własną warstwę wejść |
| DSP ADAU1701 | Poza Stable |
| Partycje 4 MB | GEN2 ma 16 MB |
| `tools/verify.ps1`, `test_utf8_mapping.ps1` | Środowisko Windows |

## 6. Ryzyka prawne i pochodzenia (tylko fakty)

- [F] Tag GEN1 i GEN2 `main` mają LICENSE GPL-3.0.
- [F] Pochodne yoRadio w tagu: `Audio.cpp`/`AudioEx.h`, dekodery aac/mp3/flac, `commandhandler`,
  `commongfx`, `config`, `controls`, `display*`, `dspcore.h`, `l10n.h`, `main.cpp`, `netserver`,
  `network`, `oledcolorfix`, `optionschecker`, `options.h`, `pages`, `player`, `psframebuffer`,
  `rtcsupport`, `timekeeper`, `tftinverttitle`, `utf8Rus`, `widgets*`, `assets/yoradio_glcdfont.c`,
  bootlogo21x32/99x64. Rozpoznane po zgodności nazw z `reference/yoradio-main` i po nagłówkach.
- [F] Biblioteki z nagłówkami licencji: Adafruit_GC9A01A i Adafruit_ST7796S_kbv (BSD),
  AsyncWebServer (LGPL-2.1), OneButton (BSD, mathertel), SSD1322 (częściowy port Adafruit
  SSD1306, BSD, autor Jamis), ST7920.
- [F] Materiał V-Tom: `voxone_vtom_clock20.h` z adnotacją „GPL-3.0, VaraiTamas/yoRadio”,
  `displaySSD1322conf.h` z adnotacją „V-Tom geometry adapted”. PCB L0 opisana jako „istniejąca PCB
  V-Tom”.
- [F] VoxEncoder ma adnotację, że bazuje na igorantolic/ai-esp32-rotary-encoder. Licencji
  oryginału nie ustalałem w tym audycie.
- [F] Czcionki DS_DIGI wygenerowano Adafruit-GFX-Font-Customiser. Źródłem jest krój DS-Digital,
  którego licencji tag nie dokumentuje.
- [F] `docs/TODO.md` w tagu ma otwarte D074: „GPL / yoRadio: przeprowadzić analizę prawną”.
- [F] Wartości rejestrów SSD1322 GEN2 przyjął jako fakty z GEN1 M0, a kod przepisał
  ([UI_ASSETS.md](UI_ASSETS.md)).
- [W] Elementy z kategorii ADAPT w rozdz. 4 to własne moduły VoxOne z `src/core`. Pochodzenie
  każdego trzeba potwierdzić przed przeniesieniem, bo przy spłaszczonej historii nie da się tego
  sprawdzić w git.
- Audyt nie podejmuje decyzji licencyjnych.

## 7. Proponowana kolejność wykorzystania

**M5 (128×64, motywy, ekrany systemowe)**

- #13 Compact 128×64 jako wzór układu, z dodaniem polskich glifów (#99);
- #15 CH1116G, jeśli docelowy panel to CH1116G (pytanie 2);
- #23 model ekranów systemowych, #2/#3 logo startowe i generator;
- #12 Hi-Fi v5 i #20 scroll jako odniesienie dla motywu SSD1322;
- #21/#22 VU i Spectrum, po rozstrzygnięciu wspólnej skali;
- #11 podglądy do ramek referencyjnych w `docs/gen2/ui_frames`.

**M4 (DLNA/SD/BT/HA/OTA)**

- SD: #45–#53, #56, z regułą CS #49 w `firmware/board`;
- DLNA: #54, #55;
- BT: #67–#70, po ustaleniu źródła VoxOneBT (#71);
- HA: według [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md), bez automatyzacji w firmware;
- OTA: #79, #80, #90, #91, a także #97 dla panelu;
- narzędzia: #89 soak, #92 replay; testy #94/#95 razem z kodem.

**Tylko historia (nie przenosić, czytać przy błędach)**

- D004, D065, D069–D073, D080, D081, D088, D090 jako katalog znanych błędów;
- raporty `reports/` (m.in. VOXONEBT-RC1-BT-VOLUME-DOUBLE-ATTENUATION-AUDIT-1,
  VOXONEBT-PAIRING-HCI-CAPTURE-1) jako kontekst;
- #96 testy modułów porzucanych jako lista przypadków brzegowych.

## 8. Pytania do architekta i OWNER

1. Gdzie jest źródło produkcyjnego firmware VoxOneBT i czy GEN2 ma zachować protokół PROTO2 bez
   zmian (#67, #71)?
2. Jaki sterownik ma docelowy panel 128×64 GEN2: SSD1306, SSD1309, SH1106 czy CH1116G (#15, #16)?
3. Czy 128×32 (DIN0) ma wrócić w GEN2, czy zostaje DROP (#14)?
4. Czy GEN2 ma mieć balans L/R (#30) i pełne wyłączenie (deep sleep) obok SOFT_STANDBY (#76)?
5. Czy OTA GEN2 ma wymagać podpisu obrazu, a nie tylko hasha (#100, #101)?
6. Czy HLS (#35, #36) jest wymagany w Stable?
7. Czy czcionkę zegara V-Tom (#6) można przyjąć, czy GEN2 zostaje przy własnych czcionkach?
8. Czy wartości POWER/KEY GEN1 (#72–#74) mają zastąpić wartości M5b, jeśli się różnią? To wymaga
   porównania na HIL fiz.
9. Czy RTC DS3231 (#77) jest częścią sprzętu L0 dla GEN2?
10. Czy D074 (analiza GPL/yoRadio) ma zostać przeniesiona do `docs/TODO.md` GEN2?

Testy fizyczne wszystkich kandydatów pozostają PENDING. Audyt nie zmienia stanu żadnej pozycji
HIL.
