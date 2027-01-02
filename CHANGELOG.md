# Changelog

Wszystkie istotne zmiany VoxOne. Format: [Keep a Changelog](https://keepachangelog.com/pl/1.1.0/),
numeracja `x.y.z` według [docs/gen2/VERSIONING.md](docs/gen2/VERSIONING.md). Wersja bieżącego
kodu jest w pliku [VERSION](VERSION); każdy wpis ma tag git o tej samej nazwie.

## [Unreleased]

## [2.0.13] - 2027-01-02

Wersja rozwojowa (VOX-GEN2-27, G2-AUDIO-TLS): weryfikacja certyfikatów w torze audio HTTPS i dla
mediów HA. Nadal etap rozwojowy, nie wydanie Stable.

HIL L0, obraz `64d8ee9`, VoxOneBT 0.7.0, VoxOneHA 2.0.1 (`478510c`), pakiet
`VOXONE-GEN2-27-TLS-20270102T022240Z`: 37 faz, 283 sprawdzenia, wszystkie PASS.
- HTTPS z zaufanym łańcuchem gra: MP3, AAC, Opus z przekierowaniem 302 (oba uściski
  zweryfikowane), HLS. Uścisk 0,47–0,76 s, 3 certyfikaty łańcucha, 0 przerw I2S w stanie ustalonym.
- Odrzucone bez ponowień i bez fallbacku: badssl self-signed / wrong host / expired
  (`cert_untrusted` / `cert_name_mismatch` / `cert_expired`). Cztery lokalne serwery TLS (własne CA,
  self-signed, zła nazwa, wygasły): 0 zakończonych uścisków i 0 żądań HTTP (token mediów HA nie
  wysłany). TFT „Błąd: certyfikat odrzucony”.
- Zegar: bez czasu `time_unavailable` i 0 połączeń TCP/TLS, po SNTP stacja gra (9,1 s). Zegar
  2031 → `cert_expired`, przed `notBefore` → `cert_not_yet_valid`.
- HTTP bez zmian. Media HA: WAV http, MP3/OGG https → `finished`.
- Prawdziwy HA core (DEV-VM): TTS HA po http gra, kończy się i przywraca stację; `play_media` https
  gra; https self-signed oraz TTS za proxy TLS z własnym CA → `tls cert_untrusted`, źródło
  przywrócone.
- Regresja: BT 60 s 0 przerw, radio + 4 WS + HTTP po http i https 0 przerw, 20 cykli połączeń
  https bez trendu sterty, 10 min HLS https bez przerw i błędów TLS.
- Stan po teście: NVS tylko `phy`, coredump pusty, 0 sekretów.
- Koszt: sesja TLS do 48,5 KB sterty, najniższy punkt 26,4 KB bez błędów alokacji, flash +74 KB
  (pakiet CA ~69 KB).
- PENDING OWNER: TTS https z publicznie zaufanym certyfikatem HA, odsłuch, VoxOneHA 2.0.1 w HA OWNERA.

Bezpieczeństwo (łatka biblioteki P14, zgoda OWNERA):
- ESP32-audioI2S 4.0.1 na Arduino 3.x łączyło każde `https://` (stacje, playlisty, HLS, Range,
  TTS) przez `setInsecure()`. Teraz jedyny klient TLS biblioteki jest uzbrajany przed każdym
  połączeniem (pakiet CA ESP-IDF, nazwa hosta SNI + CN/SAN), a wszystkie połączenia idą przez
  `Audio::clientConnect()`; `stop()` Arduino kasował callback pakietu CA, więc samo
  `setCACertBundle()` nie wystarczało;
- polityka w firmware (`audio/audio_tls_esp`, `net/tls_policy` wspólne z wyszukiwarką): daty
  ważności każdego certyfikatu serwera (mbedTLS SDK nie ma `MBEDTLS_HAVE_TIME_DATE`), brak
  połączenia bez wiarygodnego zegara (`time_unavailable`, ponowienie po SNTP), fail closed bez
  callbacku pakietu lub bez `authmode` REQUIRED;
- błędy: `error=tls` (permanent) z polem `tls` = `cert_untrusted` / `cert_name_mismatch` /
  `cert_expired` / `cert_not_yet_valid` / `cert_bad_date`; `time_unavailable` (transient);
  `handshake` / `no_memory` jako `connect_failed`. API, WS, panel i TFT pokazują powód, nigdy URL.
- HTTP bez zmian (stacje `http://` grają jak dotąd).

Home Assistant:
- `POST /api/v2/ha/media` przyjmuje `https://` (ta sama walidacja URL-a); kod `tls_unverified`
  znika; stan `homeAssistant` ma `"tls":"verified"` i `tlsError`.
- VoxOneHA 2.0.1: README i teksty błędów dla `https://`, powód TLS w atrybucie `error`.

Audio (znalezisko HIL, poza TLS): pliki poniżej ~25,6 kHz (np. TTS Home Assistant MP3 24 kHz mono)
kończyły się `error=timeout` zamiast `finished`. Biblioteka zgłasza zwykłe czekanie zapisu I2S na
wolny bufor DMA (256 ramek to >10 ms przy 24 kHz) jako LOGE „Writing timeout”, a backend brał każdy
tekst z „timeout” za przekroczenie czasu sieci. Teraz ten komunikat jest tylko liczony
(`AUDIOSTAT … i2s_write_waits=`, `audio/library_log.h`, test hosta); bez zmiany biblioteki.

Konsola: `AUDIOTLS connect …` przy każdym połączeniu TLS i `AUDIOTLS stat …` co 10 s (czas,
sterta, liczniki odmów); `AUDIO service=… +P0-P14 tls=ca_bundle,host,dates,clock`; `HA service=…
tls=verified`; `HASTAT … tls=`.

## [2.0.12] - 2027-01-01

Wersja rozwojowa (VOX-GEN2-26, M4g): ogólne źródło Home Assistant w MAIN oraz integracja
VoxOneHA 2.0.0 (osobne repo, GEN2). HA jest zwykłym źródłem bez automatów i bez MQTT:
- samo otrzymanie adresu mediów nie przełącza źródła (`409 source_not_active`);
- zapis stanu, przełączenie i powrót robi integracja.

Nadal etap rozwojowy, nie wydanie Stable.

HIL L0, obraz `64babe6`, VoxOneBT 0.7.0, VoxOneHA `d728f01`, pakiet
`VOXONE-GEN2-26-M4G-20270101T163937Z`: 29 faz, 27 w pełni PASS. Dwa sprawdzenia prywatności to
fałszywe alarmy harnessu (tytuł w zrzucie `VXUI1 state`, `http_only` w linii startowej).

Źródło HA na L0:
- media przy aktywnym radiu i VoxOneBT → 409 `source_not_active`, bez przełączenia i bez pobrania;
- radio/BT → HA w ~0,2 s, bez niedoboru I2S;
- `no_media` / `unsupported_for_source`;
- media WAV z metadanymi (API, PLAYER, VU), host tylko w WS administratora; EOF → `finished`,
  źródło zostaje HA;
- zastąpienie mediów, STOP/PAUSE;
- poziomy 100/30 %, MUTE 0, LINE stały i `volume` → 409;
- błędy 404 (PLAYER „serwer odmówił (HTTP 404)”), `connect_failed`, `https`/userinfo/długość/tekst
  → 400; auth/CSRF/Origin;
- wyjście z HA: radio wznawia stację tylko, gdy grało.

Prawdziwy Home Assistant core 2026.2.3 na DEV-VM (jednorazowy, nie HA OWNERA) z VoxOneHA 2.0.0:
- config flow;
- radio gra → `play_media` z `media_source` → koniec → ta sama stacja;
- radio STOP → zostaje STOP;
- ręczna zmiana w trakcie → bez nadpisania;
- `https` → błąd i przywrócenie;
- głośność z HA.

Regresja:
- radio + 4 WS + HTTP 60 s i VoxOneBT 60 s: 0 przerw I2S w stanie ustalonym;
- soak 15 min: 55 cykli radio ↔ media HA, heap stabilny.

Stosy i zasoby:
- `loop_stack_free` min 6160 B (2.0.11: 1364 B), HTTP 5564, AudioTask 6588, audioCtl 8096 B;
- heap wolny min 77,5 kB, 0 paniki/WDT;
- NVS bez zmian, coredump pusty, 0 sekretów w logach i flashu (SSID w `wifi.cfg` jak od 2.0.10).

Odsłuch, ekran i HA OWNERA z prawdziwym TTS: PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX).

### Added

- Źródło Home Assistant (`firmware/ha/ha_source`):
  - na liście ŹRÓDŁA po VoxOneBT; wybór tylko jawny i zatrzymuje bieżące źródło;
  - przy wyjściu z HA radio wznawia ostatnią stację tylko, jeśli grało (BT → HA czeka na
    opróżnienie toru jak BT → radio);
  - stany `idle` / `connecting` / `playing` / `finished` / `error`;
  - po końcu mediów urządzenie zostaje na HA;
  - SOFT_STANDBY zatrzymuje media.
- `POST /api/v2/ha/media` (sesja administratora + CSRF + Origin):
  - pole `url` plus osobne `title` / `artist` / `album` / `contentType` / `length`;
  - tylko `http://`: `https://` → `400 tls_unverified`, bo biblioteka nie weryfikuje TLS;
  - URL do 768 B, bez danych logowania; walidacja UTF-8 metadanych;
  - nowe media zastępują poprzednie;
  - URL nie trafia do logów, API ani WS (admin WS pokazuje tylko host).
- Sterowanie przy HA:
  - STOP / PAUSE zatrzymują media (bez udawanej pauzy);
  - PLAY bez grających mediów → `409 no_media`;
  - NEXT / PREV / stacja → `409 unsupported_for_source`;
  - głośność, MUTE i LINE jak dla każdego źródła.
- Silnik audio: tryb mediów skończonych (`PlayKind::Media`). Naturalny koniec → `event=finished`,
  bez ponawiania i bez „network stall”; czekanie na sieć tylko przed startem.
- `GET /api/v2/sources` i sekcja WS `sources`: obiekt `homeAssistant` (stan, błąd z `httpStatus`,
  `mediaId`, metadane, liczniki, `tls=http_only`).
- UI PLAYER HA: „Czeka na Home Assistant”, „Łączenie…”, „Gra”, „Zakończono”, „Błąd: …”, album albo
  „Brak mediów”; KLIK = STOP / PLAY (`no_media`).
- Panel WWW: „Teraz gra” dla HA (metadane, „z <host>”), PLAY/NEXT/PREV zablokowane bez mediów / listy.
- Konsola: `HA service=… tls=http_only url_max=768`, `HA media result=…` (bez URL-a, hosta
  i metadanych), `HASTAT` co 10 s.
- Pomiar I2S: `i2s_switch_buf` / `i2s_switch_gaps` — zamierzona cisza przy zmianie źródła, STOP,
  zmianie trasy i pauzie BT (także ogon PCM starego źródła po rozbrojeniu licznika, rozbrojenie
  przy żądaniu trasy BT). `i2s_underrun_*` liczą teraz wyłącznie rzeczywiste przerwy DMA; bez
  zmiany dźwięku.
- Testy: `test_ha` (silnik, walidacja, HaSource, SourceManager, UI), `test_ha_http` (serwer hosta
  `--ha 1` z symulowanymi mediami skończonymi i błędami HTTP), model panelu, nowy test licznika
  przerw I2S.

### Changed

- Stos zadania pętli Arduino (UI, wejścia, konsola bench) 8 → 12 KiB. `uiFrame`, `inputPoll`,
  `printUiStat` nie są już wklejane w `loop()`: ramka `loop()` spadła z 1712 do 640 B, więc
  ramki gałęzi się nie sumują.
- `AudioControl` kopiuje tylko ostatnie polecenie z kolejki; bufor URL poleceń 768 B dla mediów,
  stacje nadal 256 B.

### Security

- Stwierdzone: ESP32-audioI2S 4.0.1 na Arduino 3.x łączy strumienie `https://` przez
  `setInsecure()`. Media HA są dlatego tylko `http://`. Stacje radiowe `https://` nadal nie są
  weryfikowane (ryzyko w TODO G2-AUDIO); wyszukiwarka stacji weryfikuje TLS osobnym klientem.

## [2.0.11] - 2027-01-01

Wersja rozwojowa (VOX-GEN2-25, M4f): VoxOneBT jako drugie źródło audio GEN2 (UART PROTO2 + I2S RX,
jeden tor wyjścia i jedna warstwa głośności). Nadal etap rozwojowy, nie wydanie Stable. Wymaga
VoxOneBT 0.7.0 (`PCM_UNITY_1`); moduł 0.6.x jest rozpoznawany jako niezgodny i nie jest oferowany.
HIL L0 obrazu `c46ab45` z VoxOneBT 0.7.0 (`8f5ce8a`, zapis do aktywnego slotu app1) i BlueALSA
na bridge w roli telefonu, pakiet `VOXONE-GEN2-25-M4F-20270101T123444Z`, 25/25 faz: 921600 8N1,
RX15/TX16, I2S BCLK1/WS2/DIN17, handshake `PCM_UNITY 1` także po flashu modułu przy działającym
MAIN i po restarcie; moduł 0.6.7 = `incompatible`, nieoferowany; połączenie telefonu nie zmienia
źródła; jawny wybór zatrzymuje radio i otwiera trasę 48 kHz w 0,1 s, VU reaguje; kanały L/R
poprawne; wejście stałe 16386 (−6 dBFS, jedna warstwa tłumienia), wyjście 4892 przy 100 %,
40 przy 30 %, 0 przy MUTE, LINE = poziom 100 %; 44,1 i 48 kHz; PAUSE/PLAY wysłane (skutek
w telefonie UNCONFIRMED: BlueALSA bez odtwarzacza AVRCP), `next` → 409; Absolute Volume telefonu
64/127 → głośność MAIN 50; przerwa w strumieniu bez starej próbki, wznowienie 0,7 s;
rozłączenie zamyka trasę w 0,2 s, VoxOneBT zostaje wybrane, radio milczy; powrót do radia je
wznawia; 60 s BT: 0 przepełnień RX, 0 przerw I2S, korekta dryfu ~45 ppm (44,1 kHz ~77 ppm);
radio + 4 WS + HTTP bez nowych przerw I2S; NVS zmienia się tylko w `phy`, coredump pusty, 0
sekretów i adresów MAC w logach i API. Wcześniejsze przebiegi tego etapu wykryły dwa błędy,
poprawione przed wydaniem: `SAMPLE_RATE` zgłaszany przez stos A2DP przed `CONNECTED` był gubiony
(trasa się nie otwierała) oraz flush P13 wołał `zeroI2Sbuff()` na działającym kanale (błąd w logu
przy każdej zmianie trasy). Odsłuch (trzaski), prawdziwy telefon (AVRCP, metadane) i ekran TFT:
PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX).

### Added

- Łącze VoxOneBT (`firmware/bt/bt_link`, `bt_link_esp`): UART1 921600 8N1 (L0: RX15/TX16),
  własne zadanie z pierścieniami RX/TX, składanie linii z limitem 256 B i timeoutem 200 ms,
  odrzucanie śmieci bez blokowania, obecność dopiero po pełnej migawce `PROTO 2`, sondowanie
  500 ms/5 s, `PING`, utrata po 6 s; zgodność = `PCM_UNITY_1` + `VOL_SESSION_1`, potem
  `PCM_UNITY 1` potwierdzony migawką. Nazwy modułu i telefonu nie są zapisywane.
- Tor PCM VoxOneBT → PCM5102A: I2S1 RX slave (L0: BCLK1, WS2, DIN17), pierścień 8192 ramek
  w PSRAM, `audio/pcm_feed` (zapas 40 ms za pierścieniem DMA, korekta dryfu zegarów jedną ramką,
  ponowny start po pauzie bez liczenia niedoboru), dynamiczne 44,1/48 kHz.
- Lokalna łatka ESP32-audioI2S **P13** (`0013-external-pcm-input.patch`, zgoda architekta):
  słaby hak `audio_external_pcm()` w gałęzi bez dekodera wkłada PCM do `SamplesBuff` →
  `playChunk()` (VU, EQ, Gain, I2S0) i liczy VU także dla strumienia zewnętrznego; bez haka
  (obraz bez VoxOneBT) zachowanie jak po P12. Rejestr, lock i test integralności zaktualizowane.
- `core/source_manager`: jeden wybór źródła dla urządzenia, WWW i API (Radio → VoxOneBT, bez
  zawijania); połączenie telefonu nie przełącza; radio zatrzymywane przy wyborze BT i wznawiane
  po powrocie dopiero po opróżnieniu toru BT; rozłączenie zostawia BT wybrane.
- `bt/volume_sync`: suwak telefonu ↔ głośność MAIN (Absolute Volume sesji), w LINE telefon
  dostaje 127; MUTE i „Maksymalna głośność” działają dla BT.
- API: `GET`/`PUT /api/v2/sources`, sekcja WebSocket `sources`, `pause` w `POST /api/v2/playback`,
  kody `bt_not_connected`, `bt_unavailable`, `source_unavailable`, `source_busy`,
  `sources_unavailable`; konsola `BT service=…`, `BT route=…`, `SOURCE select=…`, `BTSTAT` co 10 s.
- UI: ŹRÓDŁA z VoxOneBT, PLAYER BT (stan modułu/telefonu, album albo „Brak metadanych” /
  „Brak telefonu”, „44,1 kHz”), KLIK = PLAY/PAUSE do telefonu, „Brak listy”; panel WWW: przyciski
  źródeł, stan i metadane BT, PLAY/PAUZA do telefonu.
- Deskryptor płyty: `btModule` (piny UART i I2S modułu) w kontroli konfliktów.
- Testy: `test_bt` (łącze, SourceManager, PcmFeed, VolumeSync), `test_sources_http` (serwer hosta
  z `--bt` i symulowanym modułem), klatki golden `player_bt_*`, model panelu.

### Changed

- `unsupported_for_source` także dla `play` ze stacją przy aktywnym VoxOneBT.
- Sekcje WebSocket: dodana `sources` (klienci powinni ignorować nieznane sekcje).

## [2.0.10] - 2027-01-01

Wersja rozwojowa (VOX-GEN2-24, M4e): produkcyjne Wi‑Fi, AP konfiguracyjny i portal onboardingu
(wariant A). Nadal etap rozwojowy, nie wydanie Stable. HIL L0 obrazu `ed5cb24` z klientem Wi‑Fi
na bridge w roli telefonu: po factory reset AP WPA2 `VoxOne-XXXX` (złe hasło AP odrzucone),
portal (DNS, przekierowanie, blokada reszty API, CSRF/Origin), złe hasło sieci → błąd bez zapisu,
dobre → IP, zapis i zamknięcie AP, kod SETUP, konto; restart łączy się sam; zmiana z panelu: złe
hasło → rollback (6 s), PSK hex i hasło → sukces i zapis; zapisany zły PSK → 3 próby → awaryjny AP
→ odzyskanie przez portal; factory reset usuwa `wifi.cfg` (0 trafień sekretów w surowym flashu);
NVS zmienia się tylko w `phy`; radio + 4 WS + HTTP bez regresji. Fizyczny telefon, router i odczyt
TFT: PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX).

### Added

- `/voxone/wifi.cfg` (VXWF v1: długość, CRC, zapis temp → odczyt → rename; uszkodzony plik
  zostaje jako dowód, potem `wifi.cfg.rejected`). Sterownik Wi‑Fi bez NVS (`nvs_enable=0`,
  `WIFI_STORAGE_RAM`). Hasło Wi‑Fi jest w partycji GEN2 jawnie (WPA2 go wymaga; partycja nie jest
  szyfrowana — [docs/gen2/WIFI.md](docs/gen2/WIFI.md) §3); factory reset je usuwa (`RESET … wifi=removed`).
- Menedżer Wi‑Fi (`firmware/net/wifi_manager`): stany `unconfigured`/`connecting`/`online`/
  `retrying`/`provisioning_ap`/`failed`, 3 próby startowe → awaryjny AP, backoff po utracie sieci
  bez portalu, limity prób i skanów.
- AP konfiguracyjny `VoxOne-XXXX` (WPA2‑PSK, losowe hasło 12 liter na sesję, tylko TFT i natywna
  konsola USB `NETSETUP`), DHCP z DNS (opcja 114 ustawiona, na L0 niepotwierdzona klientem), lokalny DNS na adresie AP, portal
  `web/portal/` (po polsku, bez CDN) tylko dla klientów AP: Host, token portalu, Origin, limity ciała.
- Panel WWW „Sieć” i `GET /api/v2/network`, `GET|POST /api/v2/network/scan`,
  `PUT /api/v2/network/wifi` ze zmianą z rollbackiem; hasło nigdy nie jest zwracane.
- Ekran NET_SETUP „KONFIGURACJA WI‑FI” (ST7796S i SSD1322): nazwa AP, hasło w grupach po 4 (przy
  szerokich literach mniejszy font, nigdy ucięte), adres, stan; `VXUI1 snap` odmawia, gdy hasło
  AP jest na ekranie.
- Konsola: `NETCFG`, `NET wifi=<stan> error= ap= saved=`, `NET ap=…`, `NET attempt …`,
  `NET change …`, `NETSTAT` co 10 s (bez SSID i haseł); tylko bench: `VXFAULT1 wifi-badpsk`.
- Testy: `test_wifi` (stan, format, portal, API, ekran), `test_wifi_http` (serwer hosta z
  symulowanym sterownikiem, AP na 127.0.0.2), `network.test.mjs`, `wifi_chromium`,
  `test_net_setup_fits`/`renders` w `test_ui`.

### Changed

- `network.state` w API i WebSocket: `unconfigured`/`connecting`/`online`/`retrying`/
  `provisioning_ap`/`failed` (było `off`/`connecting`/`connected`/`failed`).
- Obraz bench startuje jak produkcyjny (zapisana sieć albo AP); `VXWIFI1` dalej podaje dane
  stanowiska tylko do RAM. `NET http=listening` nie zawiera już adresu (jest w `NET ip=`).
- Serwer HTTP podaje frazy statusu 201/202/204/302/304 (były „Error”).

## [2.0.9] - 2026-12-31

Wersja rozwojowa (VOX-GEN2-23, M5c): koszt przewijania i list na wyświetlaczu oraz ustawienia
wyświetlacza i wejścia w panelu WWW. Nadal etap rozwojowy, nie wydanie Stable. HIL L0 obrazu
`9095756` wobec obrazu kontrolnego 2.0.8 (to samo radio, tytuł 48 znaków): CPU pętli UI przy
długim przewijanym tytule 418 → 290 ‰ (242 ‰ bez czekania na DMA), gesty na listach 369 → 232 ‰
i najdłuższa klatka 57 → 28 ms, radio + 4 WS + HTTP 442 → 330 ‰; przerwy I2S 0; ustawienia z WWW
na panelu po ~0,45 s; tryb wejścia trwały po restarcie; NVS bez zmian VoxOne (tylko kalibracja
`phy` ESP-IDF). Odbiór płynności i wyglądu: PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX).

### Changed

- Sterownik ST7796S (`firmware/drivers/st7796s`) wysyła piksele przez ESP-IDF `spi_master` z DMA
  (dwa bufory 8 KiB w pamięci wewnętrznej, 40 MHz): pętla UI kopiuje i zamienia bajty, a
  transfer idzie w tle. Wcześniej `writePixels` czekało na każde 64 B FIFO, więc CPU było zajęte
  przez cały przesył (~3,2 MB/s). Porcja flush na przebieg pętli: 8192 px.
- Przewijany środek listy (STACJE, ŹRÓDŁA, MENU): przesunięcie nie jest już częścią klucza
  regionu; krok przewijania kopiuje gotowy pasek tekstu (`TextStrip`) do pasa 392×60 zamiast
  przerysowania i wysłania całej strefy 480×192 (host: 2,17 → 0,37 Mpx/s). Tytuł PLAYER korzysta
  z tego samego paska. Wysyłane tylko, gdy tekst przesunął się o piksel.
- Przewijanie (tytuł i środek list) co najwyżej co 50 ms — 20 kroków/s, krok 2 px przy 40 px/s;
  VU dalej 30 FPS. Zmienia się tylko klatka wzorcowa `player_scroll` (przesunięcie kwantowane do
  50 ms); pozostałe klatki bez zmian.
- Pełne przerysowanie nie wypełnia już całej ramki 300 KiB: PLAYER wypełnia tylko szczeliny
  między regionami, inne ekrany pokrywają panel regionami; `Rgb565Canvas::fill` zapisuje słowa
  32‑bit, `mask` używa tablicy mieszania 16 poziomów alfa dla bieżącego tła (te same piksele).
- Porcja flush kończy się na ostatnim całym wierszu, który mieści się w budżecie (kandydat
  `6530f95` dokładał wiersz i czekał na DMA poprzedniej porcji).

### Added

- Panel WWW, sekcja „Wyświetlacz” (WWW-060): jasność, prędkość i pauza przewijania, czas powrotu
  (`PATCH /api/v2/settings` tylko zmienionych pól, z `revision`; konflikt z MENU / innym oknem
  bez cichego nadpisania), obsługiwane panele, „Spectrum — wkrótce” (nieaktywne).
- Panel WWW, „Sprzęt → Wejście lokalne”: EC11 / Buttons3 / Brak (`PUT /api/v2/config/hardware
  {"input"}`, po restarcie), opis skutku (POWER działa zawsze), ostrzeżenie o zmianie z innego okna.
- Konsola: `PANEL backlight=<n>` przy każdej zmianie podświetlenia; `UISTAT … wait_pm=` (czas
  czekania na wolny bufor DMA) i `render_max_screen=`; tylko bench: `VXUI1 bench` (czasy rysowania stałych scen i flush).
- Testy: region kroku przewijania listy, glify kB40 w pasie, ≤ 20 kroków tytułu na sekundę,
  pełne przerysowanie każdej sceny na śmieciach = świeża ramka, formularze wyświetlacza i wejścia
  (walidacja, konflikty, XSS, nazwy dostępności), Chromium komputer i telefon.

### Fixed

- `docs/GEN2_API.md`: identyfikator braku wejścia to `input_none` (był podany `none`).

## [2.0.8] - 2026-12-31

Wersja rozwojowa (VOX-GEN2-22, G2-INPUT-L0): poprawka wejścia lokalnego na L0. Po 2.0.7 enkoder
EC11 na L0 nie reagował ani na obrót, ani na KEY; POWER działał. Nadal etap rozwojowy, nie
wydanie Stable. HIL L0 obrazu `5afc50b`: 16/16 faz automatycznych (gesty przez `VXIN1`), NVS
bez zmian po factory reset, coredump pusty, zero sekretów w logach i we flash; fizycznie na L0
(OWNER): obrót w obie strony, KLIK, DŁUGO, DWUKLIK gałką i POWER‑KLIK. Pozostałe gesty POWER,
tryb Nawigacja, LINE i Buttons3 fizycznie: PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX).

### Fixed

- Wykrycie modułu wejścia przy starcie (`firmware/input/input_esp`): sonda wymagała stanu
  wysokiego A, B i KEY z wewnętrznym pull‑down, a EC11 może spoczywać z zamkniętym stykiem.
  Na L0 gałka stała z A zwartym do GND (`probe_a=0`), więc wejście dostawało `active=none`
  i piny A/B/KEY nie były czytane przez całą sesję. Teraz każda linia jest czytana z pull‑down
  i z pull‑up; moduł jest obecny, gdy wszystkie trzy linie są trzymane (`high` albo `low`), a
  linia otwarta (`open`) nadal wyłącza wejście lokalne (bez fantomowych obrotów).
- Kierunek obrotu na L0/M0: pomiar surowych zboczy na L0 pokazał, że obrót w prawo ściąga B
  przed A, czyli odwrotnie niż przyjęta konwencja; deskryptor `voxone_bench` ma
  `encoderReverse = true` (zgodnie z działającym GEN1).

### Added

- Diagnostyka wejść tylko w obrazie bench: `VXIN1 probe` (odczyt linii z pull‑down / pull‑up /
  bez podciągania) i `VXIN1 watch MS` (surowe zbocza A/B/KEY/POWER, czasy stanów, zdarzenia
  silnika). Konsola startowa podaje `probe_*=high|low|open` i `reverse=`.
- Testy hosta: tabela sondy, start z zamkniętym stykiem A bez fantomowych zdarzeń, odtworzenie
  zboczy zarejestrowanych na L0 (5 w prawo, 5 w lewo, 3 kliki, 1 długie).

## [2.0.7] - 2026-12-31

Wersja rozwojowa (VOX-GEN2-21, M5b): wejścia lokalne EC11 / Buttons3 / POWER, lokalne MENU,
SOFT_STANDBY i optymalizacja UI na ST7796S (L0). Nadal etap rozwojowy, nie wydanie Stable.
Gesty na L0 sprawdzone przez wstrzyknięcie poziomów linii (`VXIN1`) do tego samego silnika
wejść; fizyczny moduł EC11 / przycisk POWER, odsłuch wejścia w standby i odbiór wizualny MENU:
PENDING OWNER ([docs/TODO.md](docs/TODO.md), G2-UX). HIL L0 obrazu `09a252a`: 16/16 faz
(93 sprawdzenia, 8 zapisów pomiarów i zrzutów), NVS bez zmian po factory reset, coredump pusty,
zero sekretów w logach i we flash.

### Added

- Warstwa wejść lokalnych (`firmware/input/`, [docs/gen2/UI_CORE.md](docs/gen2/UI_CORE.md) §10):
  kwadratura EC11 z filtrem drgań i kierunkiem z deskryptora płyty, Buttons3 jako enkoder 1:1
  z powtarzaniem, jeden rozpoznawacz KLIK / DWUKLIK / DŁUGO dla KEY (500 / 300 ms) i POWER
  (debounce 50, okno 400, DŁUGO 3000 ms). KLIK bez czekania, gdy dwuklik nie ma akcji; DŁUGO
  raz. Zadanie 1 ms bez ISR, ograniczona kolejka do UI Core, wykrycie obecności modułu.
  `input=none` / brak UI: tylko POWER.
- Gesty POWER: KLIK = MUTE (wyjście lokalne), DWUKLIK = MENU (z PLAYER), DŁUGO = SOFT_STANDBY
  z każdego ekranu.
- MENU: AUDIO / WYŚWIETLACZ / INFORMACJE. Szkic z podglądem (jasność), KLIK zapisuje przez tę
  samą usługę co WWW, DWUKLIK / DŁUGO / czas powrotu / POWER odrzucają szkic. INFORMACJE bez MAC
  i numerów seryjnych; SSID nie trafia do logów.
- SOFT_STANDBY (`core::PowerState`): rampa do 0 i stop radia, zapamiętanie głośności,
  „Do widzenia!”, czarna ramka, podświetlenie 0 i uśpienie panelu; w standby działa tylko POWER
  (guard wybudzenia). Wybudzenie POWER‑KLIK (PLAYER bez autoodtwarzania, MUTE wyłączony,
  głośność według reguły startu) albo `play` z API. `POST /api/v2/playback {"action":"standby"}`,
  `GET /api/v2/system` → `power{state,cause}`.
- Ustawienia `brightness`, `scrollSpeed`, `scrollPauseDs` (`user.cfg` v2, v1 nadal czytany)
  i `revision` w `GET /api/v2/settings`; `PATCH` z `revision` daje `409 conflict` przy zmianie
  w międzyczasie (MENU i panel WWW nie nadpisują się po cichu).
- `PUT /api/v2/config/hardware` przyjmuje `input` (`ec11`, `buttons3`, `none`); katalog: `ec11`,
  `buttons3`, `soft_standby` jako `supported`.
- Obraz bench: `VXIN1 <skrypt>|stat|pins`, `INPUTSTAT` co 10 s, linie `INPUT`, `POWER`, `PANEL`.

### Changed

- UI L0: odcinki VU i bufor paska tytułu rysowane przyrostowo, szybka ścieżka pikseli SPI,
  kolejka prostokątów wysyłana porcjami między przebiegami pętli. PLAYER z radiem: CPU UI
  47 % → 15 %, przy 4 WS + HTTP 15–17 %, 29–30 FPS; zmiana ekranu nie blokuje pętli przesyłem
  110 ms (porcje ≤ 11–15 ms). Zatrzymany PLAYER pokazuje stację, którą wznowi KLIK (także po
  wybudzeniu), bez artysty i tytułu zakończonego strumienia.

### Fixed

- Log `POWER state=standby` podawał przyczynę poprzedniego przejścia; wybudzenie panelu nie
  czeka już 120 ms w klatce (5 ms po SLPOUT według noty ST7796S).
- Niestabilny test hosta serii połączeń HTTP: przyczyna — przepełnienie kolejki `listen` jądra
  Linux przy rywalizacji o CPU; test powtarza serię tylko przy wolnej serii z potwierdzonym
  przepełnieniem, próg 900 ms bez zmian.

## [2.0.6] - 2026-12-31

Wersja rozwojowa (VOX-GEN2-20, M5a): pierwszy lokalny interfejs. UI Core i prawdziwe ekrany
na ST7796S (L0), ta sama prezentacja w skali szarości na SSD1322 (tester M0). Nadal etap
rozwojowy, nie wydanie Stable. Fizyczna ocena obu wyświetlaczy przez OWNERA: PENDING. Wejścia
fizyczne, MENU, standby, 128×64 i OTA w kolejnych etapach ([docs/TODO.md](docs/TODO.md), G2-UX).

### Added

- UI Core (`firmware/ui/`, [docs/gen2/UI_CORE.md](docs/gen2/UI_CORE.md) §9). Ekrany BOOT,
  PLAYER, GŁOŚNOŚĆ, STACJA i ŹRÓDŁA, przejścia według tabeli gestów UX_CONTRACT §3 zapisanej
  jako dane. Podekrany otwierają się tylko z PLAYER i wracają do PLAYER przez wyjście,
  anulowanie albo czas powrotu. Komendy idą do tych samych usług co API (RadioPlayer,
  LevelControl): wybór stacji to wspólna sesja z M4a (obrót lub NEXT z API tylko podświetla,
  zatwierdzenie nie przeładowuje grającej stacji), w LINE nie ma GŁOŚNOŚĆ ani MUTE, MUTE stoi
  zamiast liczby. Filtr VU 15/350 ms z podtrzymaniem i opadaniem peaku, neutralny bez audio.
  Zegar wstrzykiwany, przewijanie tylko w strefie aktywnej.
- Ekrany L0 (ST7796S 480×320, ciemny motyw). Plansza startowa z logo i wersją, bez
  sztucznego opóźnienia, potem PLAYER: źródło, stacja, artysta i tytuł z ICY, stan połączenia
  i błędu, kodek i bitrate, VU L/P, kod SETUP. Do tego GŁOŚNOŚĆ, STACJA (`x/y`, `GRA` tylko
  przy grającej) i ŹRÓDŁA (tylko istniejące źródło). Ramka w PSRAM, do panelu idą tylko
  zmienione prostokąty. `UISTAT` co 10 s: FPS, CPU, czasy rysowania i przesyłu, stos, sterta.
- Prezentacja `GRAY256x64` (SSD1322, 16 poziomów) z tego samego modelu widoku oraz osobny,
  nieproduktowy env `voxone-m0-uitest`: tester wyświetlacza na M0 z danymi syntetycznymi
  oznaczonymi TEST, plansza szarości i krawędzi, własny sterownik SSD1322
  ([docs/gen2/UI_M0_TESTER.md](docs/gen2/UI_M0_TESTER.md), kopia i przywrócenie firmware M0).
- Obraz bench: `VXUI1 <akcja>|state|stats|snap` (akcje logiczne przed wejściami fizycznymi,
  model widoku z zamaskowanym kodem SETUP, ramka do PNG przez `scripts/ui_frames.py`; zrzut
  odrzucany, gdy kod SETUP jest na ekranie). W obrazie control tych poleceń nie ma.
- Zasoby: logo z wektora marki VoxOne, czcionki DejaVu Sans 2.37 z polskimi literami
  (licencja w `third_party/fonts/`), generator `scripts/ui_assets.py` bez zależności
  zewnętrznych ([docs/gen2/UI_ASSETS.md](docs/gen2/UI_ASSETS.md)). Złote ramki do przeglądu
  w `docs/gen2/ui_frames/`.
- Testy hosta `test_ui` (gesty, przejścia, czasy, VU, teksty, rysowanie przyrostowe, złote
  skróty obu klas), `test_ui_services` (UI Core na prawdziwych usługach), `test_ui_assets`.

### Changed

- Kryteria HIL obciążenia L0: profil normalny i skrajny (`test/hil/l0_net_load.py`,
  [docs/HIL_LAB.md](docs/HIL_LAB.md)). W profilu skrajnym kontrolowane `429`/`503`/`504`
  z `Retry-After` w limicie nie są FAIL-em, a przestoje są tylko raportowane. Limity 16/16
  i backlog 4 bez zmian.

### Fixed

- Akcje UI nie docierały do usług (lista, MUTE, głośność, stop, nawigacja w LINE):
  `ServicePort` trzymał kopię jeszcze pustych `Services` z chwili planszy startowej. Teraz
  trzyma referencję. Wykrył to HIL L0, test hosta podłącza usługi w kolejności firmware.
- Sesja wyboru stacji nie zamyka się już od razu "po czasie", gdy `tick` dostanie znacznik
  czasu sprzed ostatniego zdarzenia (czas rundy pętli sprzed ramki UI i konsoli, albo REST
  `next` z wątku HTTP). `SelectionSession` liczy to jako zero upływu, a `housekeeping` bierze
  czas dopiero po zajęciu blokady API.

### Removed

- Wzorzec testowy TFT z M2a (`TestPattern`, czcionka 5×7), który zastąpiło UI.

### HIL

- L0, obraz bench `e81d34b`: 14/14 faz PASS. Plansza → PLAYER (`splash_ms=119`), prawdziwe
  radio, VU z audio, GŁOŚNOŚĆ/MUTE, STACJA z `GRA`, NEXT/cancel z REST na panelu, ŹRÓDŁA,
  LINE, stop i wznowienie, kod SETUP: zrzut odrzucony i zamaskowany w `state`.
  - Regresja 60 s (4 WS + HTTP + radio przy rysującym UI): 29,6–30 FPS, CPU UI 45–50%,
    rysowanie ≤ 21 ms, przesył ≤ 48 ms, 0 przerw I2S.
  - Zmiana ekranu, czyli pełna ramka 480×320 przy 40 MHz: przesył do 110 ms.
  - Stos pętli min. 2820 B, sterta min. 131 KB.
  - NVS bez zmian, coredump pusty, 0 sekretów w logach i we flash.
  - Dwa wcześniejsze przebiegi znalazły oba powyższe błędy.
- M0 (tester `e81d34b`): 30 FPS, rysowanie ≤ 8,7 ms, przesył ≤ 8,7 ms, 7 zrzutów bez
  niezgodności FNV. Oba wyświetlacze: ocena wzrokowa OWNERA PENDING.

## [2.0.5] - 2026-12-28

Wersja rozwojowa (VOX-GEN2-17…19, G2-NET-STALL / G2-AUDIO): stabilność serwera HTTP/WS pod
obciążeniem i ciągłość wyjścia I2S. Nadal etap rozwojowy, nie wydanie Stable. Zostają: odsłuch
i ocena wizualna przez OWNERA, ponawianie SYN przy skrajnej serii nowych połączeń i
nieodtworzony incydent utraty ramek z GEN2-17 ([docs/TODO.md](docs/TODO.md), G2-NET, G2-AUDIO).
HIL L0 kandydata (`0ffa57a`, VOX-GEN2-19, 2 h obciążenia mieszanego w trzech przebiegach):
niedobór I2S przy ciągłym odtwarzaniu obok 4 WS 0, w stanie ustalonym pod obciążeniem mieszanym
na stacjach testowych 0 (poza jedną przerwą 27 ms 3–4 s po starcie stacji), przerwy startowe
0,38–0,53 na start (wcześniej 1,8–2,1); 0 resetów klientów, `accept_err=0`, bez paniki i WDT.
Obraz wydania (`34344c3`, po poprawce panelu): pełna regresja M4c/M4b/M4d na L0 (panel i
wyszukiwarka w Chromium, TLS, restart, factory reset) i 30 min obciążenia mieszanego z tym
samym wynikiem (4 WS 0/0, stan ustalony 4 bufory w 2 przerwach, przerwy startowe 0,62 na start).

### Fixed

- Przerwy w dźwięku przy starcie źródła i pod obciążeniem (VOX-GEN2-19, łatka biblioteki P12).
  ESP32-audioI2S po pierwszym fragmencie źródła i po każdym opróżnieniu kolejki DMA ustawiał
  licznik wolnych buforów na 0, więc zapas wyjścia był równy ostatniemu niedoborowi (0–3 bufory
  po 5,3 ms) i każde opóźnienie zadania audio dawało przerwę. P12 wypełnia cały pierścień DMA
  (`DMA_DESC_NUM - 1`); koszt do ok. 80 ms większego opóźnienia raz przy starcie. Bez zmian API,
  dekoderów i rozmiarów buforów ([third_party/UPSTREAM-AUDIO.md](third_party/UPSTREAM-AUDIO.md)).
- Panel, „Wyszukaj”: „Anuluj” kliknięte przed pierwszą odpowiedzią urządzenia na start
  wyszukiwania nic nie robiło, więc wyszukiwanie trwało do limitu czasu. Przycisk działa teraz od
  chwili pokazania. Spóźniona odpowiedź nie wznawia odpytywania i nie nadpisuje „Anulowano”.
  Usterkę wykrył niestabilny test `test/web/search_chromium.test.mjs` (4 na 40 przebiegów), który
  teraz sprawdza oba przypadki deterministycznie.
- Ostrzeżenie kompilatora w buildzie bez funkcji bench (`search_esp.cpp`).
- Brak odpowiedzi do 15 s na nowe połączenie HTTP/WS (VOX-GEN2-17, L0: `search_listen`,
  `ws_load`). Gdy urządzenie zamknęło połączenie pierwsze (np. WebSocket), jego PCB lwIP trwał
  120 s w TIME_WAIT. Klient (Linux) używał tego portu ponownie wcześniej, a lwIP odpowiadał na
  SYN samym ACK. `net/tw_guard` usuwa taki PCB w TIME_WAIT bez gniazda przed obsługą SYN na
  port 80 (RFC 6191), więc SYN otwiera nowe połączenie.
- Resety połączeń pod obciążeniem. Przy 8 gniazdach HTTP, 4 WS, nasłuchu, audio i wyszukiwarce
  tablica 16 gniazd lwIP była pełna, `accept()` kończyło się `ENFILE`, a lwIP kasował nawiązane
  połączenie. Serwer HTTP trzyma teraz rezerwę 3 wolnych gniazd stosu i przy jej braku zostawia
  połączenie w kolejce `listen`.
- Serwer odbiera w jednym obiegu do 8 czekających połączeń (wcześniej 1), a przy pełnej tablicy
  odpowiada od razu `503 server_busy` z `Retry-After: 1`. Ponawianie SYN przy serii nowych
  połączeń większej niż backlog lwIP (4) zostaje: L0 ma tyle samo przestojów co przed
  poprawką, ale bez błędów ([docs/TODO.md](docs/TODO.md), G2-NET).

### Added

- HTTPSTAT: liczniki PCB i kolejki `listen` lwIP, maksima czasów obsługi w oknie,
  `rejected_full`, `budget_polls`, `accept_nosock`, `tw_reaped`/`tw_attached`/`twguard`. Obraz
  bench: podgląd SYN na port 80 (`NETTRACE`, `VXNET1 trace`, `VXNET1 tw`), bez adresów.
- HIL `test/hil/l0_net_load.py`: obciążenie mieszane L0 (HTTP keep-alive/close/1.0, sesja, serie,
  4 WS z wolnym czytelnikiem, błędne ramki, wyszukiwania, audio) z pomiarem przestojów. Klient
  keep-alive zapisuje kod i `Retry-After` odpowiedzi innych niż 200; odpytywanie audio pomija
  odpowiedź `503`. `BrokenPipeError` wolnego czytelnika WS przy wysyłaniu jest oczekiwany tylko
  wtedy, gdy konsola urządzenia pokazuje jego zamknięcie `4003 slow_consumer` w czasie trwania
  tego połączenia (VOX-GEN2-19, test hosta `test/py/test_l0_net_load.py`).
- Twardy licznik niedoboru I2S (VOX-GEN2-18). Łatka biblioteki P11 rejestruje `on_send_q_ovf`
  sterownika I2S: bufor DMA wysłany bez nowych danych. `AUDIOSTAT` ma pola `i2s_underrun_buf`,
  `i2s_underrun_gaps`, `i2s_start_buf`/`i2s_start_gaps` (pierwsze 3 s źródła), `i2s_ovf`,
  `i2s_buf_frames` i `rate`. Do niedoboru liczą się tylko
  przerwy w trakcie odtwarzania źródła. Baner `AUDIO service` podaje serię łatek (`P0-P12`).
- Obraz bench: zdarzenia sterownika Wi-Fi (`NETWEV`), kanał, oszczędzanie energii i liczniki
  zdarzeń w `NETTRACE`. Komenda `VXNET1 ps none|min|max` przełącza oszczędzanie energii do
  restartu, tylko na potrzeby testu A/B. Komenda `VXNET1 wifistat` wypisuje statystyki
  sterownika.
- `scripts/pio_env_check.py` i opis izolowanego katalogu PlatformIO w
  `docs/DEV_ENVIRONMENT.md`. Skrypt sprawdza wersje i biblioteki lwIP toolchainu firmware.

## [2.0.4] - 2026-12-26

Wersja rozwojowa (VOX-GEN2-16, M4d): wyszukiwarka stacji Radio Browser w ciemnym panelu WWW na
nowym backendzie GEN2, z weryfikowanym TLS. Nadal etap rozwojowy, nie wydanie Stable; odsłuch
i ocena wizualna wyszukiwarki przez OWNERA, import/eksport, wyświetlacz, sieć/OTA, biblioteka
i HA są w [docs/TODO.md](docs/TODO.md) (G2-UX).

### Added

- `GET /api/v2/stations/search?q=…[&country=CC]` / `?id=N` (tylko zalogowany administrator,
  bez CSRF): jedno wyszukiwanie naraz w osobnym zadaniu, do 20 wyników bez paginacji, wyniki
  tylko w RAM (10 min, do następnego wyszukiwania albo restartu). Walidacja `q` (1–80 B UTF-8,
  bez znaków sterujących), `400 invalid_query`, `429 search_busy`/`search_rate_limited`
  z `Retry-After`, błędy katalogu `502`/`503`/`504` z osobnymi kodami
  ([docs/GEN2_API.md](docs/GEN2_API.md), „Wyszukiwarka stacji”).
- Katalog wyłącznie przez HTTPS na stałą listę luster (`de1`, `fi1`, `at1`
  `.api.radio-browser.info`) z failoverem: kotwice ISRG Root X1/X2 w obrazie, SNI i sprawdzenie
  nazwy, jawna kontrola łańcucha i dat certyfikatu, czas z SNTP (brak czasu =
  `503 time_unavailable`, bez połączenia), sprawdzenie sterty przed TLS, limity czasu
  (4 s połączenie, 6 s próba, 12 s całość) i rozmiaru (64 KiB). Brak `setInsecure`, trybu bez
  weryfikacji i przejścia na HTTP. Klient nie podaje hosta ani URL.
- Wyniki mapowane i oczyszczane (nazwa, URL z `url_resolved` przez walidator stacji, kraj,
  kodek, bitrate, HLS, tagi); pomijane niedziałające, adresy lokalne/prywatne i duplikaty.
- Odsłuch wyniku bez zapisu: `POST /api/v2/playback` `{"action":"play","searchId","result"}`
  — stacja tymczasowa tylko w RAM (`radio.temporary`, bez fałszywego `lastStationId`, nic
  w `stations.bin`/`user.cfg`); wynik już zapisany gra jako ta stacja. „Dodaj”:
  `POST /api/v2/stations` `{"searchId","result"}` przez zwykły zapis (limit 64, unikalność URL);
  dodanie odtwarzanego wyniku zamienia stację tymczasową w zapisaną bez restartu strumienia.
  STOP nie wraca do poprzedniej stacji; PLAY wznawia bieżącą (`resumable`).
- Panel: sekcja „Stacje” z zakładkami „Moje stacje” i „Wyszukaj” (pole z etykietą, filtr kraju,
  Enter, anulowanie, osobne komunikaty stanów, „Odtwórz”/„Dodaj”, znacznik „Zapisana”,
  klawiatura i `aria`, telefon bez poziomego przewijania).
- Konsola: `SEARCH service=…`, `SEARCH start …`, `SEARCH done|parse|cost …` (lustra, czasy,
  liczniki, stos, sterta TLS, czasy handshake/weryfikacji, powód odmowy TLS; bez zapytania i URL),
  `TIME sntp=…`, `TIME valid=1 source=rtc|sntp`. Stanowisko:
  `VXSEARCH1` (status, lustro testowe do testów negatywnych TLS, zegar) — tylko `voxone-bench`.

### Changed

- `GET /api/v2/audio` i sekcja WS `audio`: `radio.temporary` oraz `resumable`; dla stacji
  tymczasowej `stationId: null` i nazwa wyniku (nigdy URL).
- Nawigacja panelu: „Stacje” zamiast „Moje stacje”; „Wyszukaj stacje” nie jest już „wkrótce”.

### Fixed

- Panel, „Moje stacje” (od 2.0.3): starsza odpowiedź `GET /api/v2/stations`, wysłana przed
  edycją, mogła po niej nadpisać listę starą nazwą; zmiana z kanału lub własny zapis w trakcie
  pobierania wymusza teraz ponowne pobranie (wykryte na L0, test Chromium z wstrzymaną odpowiedzią).

## [2.0.3] - 2026-12-26

Wersja rozwojowa (VOX-GEN2-15, M4c): pierwszy docelowy, ciemny panel WWW v1 na kanale
WebSocket oraz utrzymanie sesji przez aktywny strumień. Nadal etap rozwojowy, nie wydanie
Stable; wyszukiwarka stacji, wyświetlacz, sieć/OTA, biblioteka, HA i odbiór panelu przez OWNERA
są w [docs/TODO.md](docs/TODO.md) (G2-UX).

### Added

- Panel WWW v1 (`web/`, wbudowany w firmware, bez CDN i bibliotek; stan w
  [docs/gen2/WWW_PANEL.md](docs/gen2/WWW_PANEL.md) §8): wyłącznie ciemny motyw, nawigacja boczna
  (komputer) i dolna (telefon), stały nagłówek ze stanem łącza, źródłem, stacją, stanem
  odtwarzania, głośnością/MUTE albo `LINE` i wylogowaniem. Sekcje: Teraz gra (PREV/NEXT tylko
  przesuwają wybór, Zatwierdź/Anuluj, PLAY/STOP, głośność z debounce, MUTE, VU z danych
  urządzenia), Moje stacje (dodaj, edytuj, usuń, kolejność, odtwórz), Audio (`PATCH` ustawień
  z ostrzeżeniem o zmianach z innego okna), Sprzęt, System; przyszłe sekcje tylko jako
  nieaktywne „wkrótce”.
- Stan na żywo z `GET /api/v2/ws` (`seq`/`rev`, luka → `resync`, ponowne łączenie z narastającym
  odstępem, ostatni stan oznaczony jako nieaktualny bez łącza); polecenia „w toku” do
  potwierdzenia przez urządzenie, bez stanu optymistycznego. Hasło tylko w formularzu, CSRF
  tylko w pamięci karty; bez `localStorage`/`sessionStorage` i danych w URL; CSP bez zmian.
- Konsola: `WSSTAT … keepalives=` (odświeżenia sesji przez strumień). Serwer testowy hosta:
  opcja `--port`.

### Changed

- **Aktywny strumień WebSocket utrzymuje sesję** (UXD-054, potrzeba WWW i VoxOneHA): każda
  poprawna ramka klienta — pong na ping serwera (co 20 s), ping, `ping`/`resync`/`hello` —
  odświeża bezczynność 15 min. Ping serwera bez odpowiedzi niczego nie przedłuża; czas
  absolutny 8 h bez zmian (4001 najpóźniej 100 ms po nim). Logout, zmiana hasła, wyparcie
  i wygaśnięcie nadal zamykają strumień od razu. Klient VoxOneHA: ponowne łączenie, nowe
  logowanie po 4001/`401`, wstrzymanie przy `503 setup_required`
  ([docs/GEN2_API.md](docs/GEN2_API.md), WebSocket → Sesja).
- Tablica sesji: znacznik ostatniego użycia tylko rośnie (odczyt zegara sprzed innego
  dotknięcia sesji go nie cofa).
- Strona „Sprzęt” z 2.0.2 zastąpiona panelem; jej funkcja jest sekcją „Sprzęt”.

## [2.0.2] - 2026-12-26

Wersja rozwojowa (VOX-GEN2-14, M4b): uwierzytelniony kanał WebSocket ze zdarzeniami stanu dla
przyszłego WWW i VoxOneHA. Nadal etap rozwojowy, nie wydanie Stable; mDNS, integracja HA,
docelowy frontend WWW i UI ekranów są w [docs/TODO.md](docs/TODO.md) (G2-UX).

### Added

- `GET /api/v2/ws` — WebSocket (RFC 6455, protokół `voxone.v2` w wersji 1) na porcie HTTP,
  **tylko do odczytu**: `hello`, pełny `snapshot` z `seq`/`rev`, potem `update` jednej sekcji
  z pełną treścią po każdej zmianie (`audio`, `meter`, `level`, `selection`, `settings`,
  `config`, `stations`, `system`); klient może wysłać tylko `ping`/`resync`/`hello`, wszystko
  inne zamyka połączenie (1008). Komendy zostają w REST z CSRF.
- Wyłącznie istniejąca sesja administratora (cookie), Origin jak dla HTTP; bez sesji `401` bez
  strumienia. Koniec sesji (logout, zmiana hasła, wygaśnięcie, wyparcie) zamyka strumienie
  kodem 4001; strumień nie przedłuża sesji. Factory reset i restart kończą strumienie bez ramki
  close (restart urządzenia); klient wykrywa to brakiem pingu serwera (2 × 20 s).
- Osobna tablica WebSocket (4 strumienie, `503 ws_limit` ponad limit), poza slotami i budżetem
  gniazd HTTP; parser ramek przyrostowy z twardymi limitami (512 B na wiadomość, bez alokacji z
  długości klienta), kolejka wyjścia ≤ 16 KiB z koalescencją zamiast kolejki zdarzeń (4003 dla
  klienta, który nie czyta), ping 20 s / idle 60 s (4002), zamknięcie bez half-close i RST.
- `network.rssi` w `GET /api/v2/system`. Konsola: `WS event=open|close`, linia `WSSTAT` (liczniki,
  bajty, koszt CPU feedu w oknie 10 s).

### Fixed

- Tablica sesji: znacznik czasu nowszy niż `now` wywołującego (odczyt zegara sprzed dotknięcia
  sesji przez inne żądanie) liczy się jako 0 ms zamiast ~49 dni — wcześniej taki odczyt usuwał
  ważną sesję.

## [2.0.1] - 2026-12-25

Wersja rozwojowa (VOX-GEN2-13, M4a): model ustawień użytkownika, poziomu i sesji wyboru stacji
według `docs/gen2/UX_CONTRACT.md`. Nadal etap rozwojowy, nie wydanie Stable; UI ekranów, WWW,
WebSocket, HA i pozostałe źródła są w [docs/TODO.md](docs/TODO.md) (G2-UX).

### Added

- Ustawienia użytkownika w osobnym pliku `/voxone/user.cfg` (format `VXUS` v1: wersja, długość,
  CRC-32, zapis atomowy z odczytem kontrolnym; odczyt nic nie zapisuje; uszkodzony plik zostaje
  jako dowód, a urządzenie startuje z bezpiecznymi wartościami domyślnymi i jawnym statusem):
  `maxVolume` (wspólna nastawa „Maksymalna głośność” / „Poziom LINE”, domyślnie 75), głośność po
  starcie `fixed` (25 %) albo `last` (zapis z debounce 2 s, nie na każdy krok), tryb wyjścia
  `local`/`line`, tryb enkodera `volume`/`navigation`, „Czas powrotu” 0–120 s (domyślnie 10).
- `GET /api/v2/settings` (publiczny) i `PATCH /api/v2/settings` (sesja + CSRF): wartości,
  domyślne, efektywne, limity; zmiany działają od razu, całe żądanie albo nic.
- Jedno mapowanie poziomu (`audio::outputLevel`, zaokrąglenie połówek w górę): bieżąca głośność
  0–100 % jest względna wobec `maxVolume`, który ogranicza każde wejście (API, konsola).
  MUTE (`{"action":"mute"}`) nigdy nie jest zapisywany. LINE: stały poziom `maxVolume`, głośność
  i MUTE wyłączone (`409 unsupported_in_output_mode`), wejście kończy MUTE, powrót przywraca
  lokalną głośność; przełączenie przez krótkie wyciszenie (300 ms).
- Sesja wyboru stacji (`core::SelectionSession`, testowalna na hoście) i akcje `browse`,
  `select`, `confirm`, `cancel`; `play` bez `stationId` wznawia ostatnio odtwarzaną stację albo
  zwraca `409 no_media`. Stabilne kody: `unsupported_for_source`, `unsupported_in_output_mode`,
  `no_media`, `no_selection`; `invalid_value` z polem `field`.
- `GET /api/v2/audio`: `level{…}`, `selection{…}`, `activeSource`, `lastStationId`. Konsola:
  `SETTINGS load=…` przy starcie, `LEVELSTAT`, `level=`/`level_target=` w `AUDIOSTAT`,
  `RADIO selection closed reason=…`; factory reset usuwa też `user.cfg` (`settings=removed`).

### Changed

- **Zmiana znaczenia API:** `next`/`previous` w `POST /api/v2/playback` tylko przesuwają wybór
  (bez odtwarzania, bez zawijania, `200` z `ticket: null`); stację uruchamia `confirm`.
  `confirm` stacji już grającej nie wczytuje jej ponownie.
- `volume` jest głośnością użytkownika (0–100 % z `maxVolume`), a nie bezpośrednim poziomem
  silnika: po starcie z ustawieniami domyślnymi 25 % z 75 daje poziom 19 (wcześniej 25).
  `VXAUDIO1 volume` na stanowisku działa w tej samej skali.
- Kontroler audio: poziom w rejestrze „ostatnia wartość” obok kolejki play/stop (nigdy `busy`,
  z numerem `ticket`); `Controller::requestVolume` zastąpiono `requestLevel`.

## [2.0.0] - 2026-12-25

Pierwsza numerowana wersja linii GEN2: **etap rozwojowy, nie wydanie Stable ani kandydat
do wydania**. Kod GEN2 (`firmware/`) powstał od nowa obok zamrożonego GEN1. Funkcje poniżej
są zweryfikowane testami hosta i, gdzie zaznaczono w [docs/TODO.md](docs/TODO.md), testami
HIL na stanowisku L0; brakujące warstwy (UI Core, wejścia, menu, BT, DLNA, HA) są w TODO.

### Added

- Szkielet platformy ESP32-S3 (`voxone-bench`): start, health, deskryptor płyty jako jedyne
  miejsce numerów GPIO, panel ST7796S z wzorem testowym orientacji (domyślnie 180°).
- Partycja danych LittleFS, wersjonowana konfiguracja sprzętu (format v2 z migracją z v1),
  katalog możliwości w zakresie Stable 1.0 i logika dostępności opcji.
- API v2 z routerem JSON, strona WWW „Sprzęt” (odczyt), `GET /api/v2/system` z polami
  `firmware` (wersja) i `build` (commit).
- Lokalne konto administratora: PBKDF2, sesje, CSRF, limiter prób, kod `SETUP` z wyświetlacza,
  własny serwer HTTP na gniazdach (bez Arduino `WebServer`), zapis `audio_out`.
- Usługa radia internetowego na ESP32-audioI2S 4.0.1 z łatkami P0–P10: klasy błędów, backoff,
  czekanie na sieć, watchdog postępu, stacje, kolejka i uwierzytelnione API odtwarzania.
- Wi-Fi stanowiska z konsoli USB do RAM (bez NVS, tylko `voxone-bench`) oraz polecenia
  konsoli `VXAUDIO1` do testów HIL.
- Bramka testów hosta `scripts/gen2_tests.py` z manifestem `test/manifest.json` (Unity w dwóch
  ABI z ASan/UBSan, HTTP, Node, Chromium) i procedury HIL dla L0.
- Norma UX dla Stable 1.0 w `docs/gen2/` (decyzje, kontrakt, UI Core, układy ekranów, panel WWW,
  audyt uzupełnień).
- Jedno źródło wersji: plik `VERSION`, ten plik i zasady `docs/gen2/VERSIONING.md`.

### Changed

- Serwer HTTP: keep-alive, ograniczona liczba gniazd i kolejka z odpowiedzią 503, odzyskiwanie
  bezczynnych połączeń, brak półzamknięcia przy zamykanych odpowiedziach.
- Repozytorium ma jedną gałąź `main`; kod GEN1 nie jest na niej kompilowany.

### Removed

- Drzewo aplikacji GEN1 (`src/`, dawne WWW `data/www`, profile DIN0/S0/M0/L0) z gałęzi `main`;
  pozostaje dostępne pod tagiem `gen1-r11c-hw07`.

### Fixed

- Stos `audioCtl` 12 KiB; factory reset czyści całą partycję danych GEN2 bez panic WDT;
  wczesne ponowne łączenie strumienia po świeżej utracie Wi-Fi (`network_stall`).

### Security

- Historia sprzed pierwszej publikacji (od `c6e67ee`) oczyszczona z rzeczywistych identyfikatorów
  stanowiska (adresy MAC, adresy LAN, numery seryjne USB); dokumentacja używa wartości syntetycznych
  (D062, [docs/HISTORY.md](docs/HISTORY.md#rel02-sanitizacja)).

[Unreleased]: https://github.com/pimowo/VoxOne/compare/2.0.4...main
[2.0.4]: https://github.com/pimowo/VoxOne/compare/2.0.3...2.0.4
[2.0.3]: https://github.com/pimowo/VoxOne/compare/2.0.2...2.0.3
[2.0.2]: https://github.com/pimowo/VoxOne/compare/2.0.1...2.0.2
[2.0.1]: https://github.com/pimowo/VoxOne/compare/2.0.0...2.0.1
[2.0.0]: https://github.com/pimowo/VoxOne/releases/tag/2.0.0
