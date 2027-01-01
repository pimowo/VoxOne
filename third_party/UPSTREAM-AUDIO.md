# ESP32-audioI2S — rejestr upstream i łatek

| Pole | Wartość |
|---|---|
| Upstream | https://github.com/schreibfaul1/ESP32-audioI2S |
| Baza | tag `4.0.1` = `5bf339285bf681d8be2cc84a5f7529a12f2f7514` (tag lekki) |
| Licencja | GPL-3.0, plik `ESP32-audioI2S/LICENSE`; nagłówki źródeł bez zmian |
| Zawartość `ESP32-audioI2S/` | `git archive 4.0.1` bez `examples/`, `additional_info/`, `.github/` (niebudowane); 42 plików, bez żadnej edycji |
| Hash drzewa upstream | `60a9aa7597eb2fd9a76289bddfe4d31d31f400637a7eb150a45944292034f000` |
| Seria | `patches/ESP32-audioI2S/0000…0013`, stosowane w kolejności nazw, `git apply` bez fuzz |
| Hash drzewa po P0–P13 | `fe51877b651a6ed1b0d723ffc0271128664d65d8153f2dfbc1ac537d8d0b9cd0` (42 plików); po P0–P12 (VOX-GEN2-19) było `9c65a2c4…57e7`, po P0–P11 (VOX-GEN2-18) było `9b89f973…ba87`, po P0–P10 (M3b-1) było `ac6543e1…993e`, po P0–P9 (M3a) `2080a4a2…06bf2` |
| Zgodność z GEN2-02 | P0–P9 = to samo drzewo co obraz `final2` z VOX-GEN2-02 (S1a 35/35); tam hash w formacie `find \| sort \| sha256sum` = `704c88c6…3ef8`. P10 zmienia tylko poziom i tekst trzech logów, P11 dodaje tylko callback diagnostyczny, P12 zmienia dwie linie `playChunk()` (zapas DMA), P13 dodaje wejście zewnętrznego PCM w gałęzi bez dekodera |
| Weryfikacja | `python3 -I scripts/audio_patchset.py verify`; test `test/py/test_audio_patchset.py` |

Metoda hasha drzewa: sha256 z linii `<sha256 pliku>  <ścieżka względna>\n`, ścieżki
sortowane bajtowo (niezależnie od locale). Hashe i kolejność są zapisane w
`ESP32-audioI2S.lock.json`; zmiana dowolnego pliku upstream, łatki lub ich liczby
przerywa weryfikację.

Zasady: kodu upstream nie edytuje się w `third_party/ESP32-audioI2S/`; każda zmiana to
nowa łatka z opisem przyczyny, reprodukcją, testem i kryterium usunięcia, a lock
aktualizuje się świadomie razem z nią. Nic nie jest wysyłane do upstream bez osobnej
decyzji OWNER. Stan upstream na podstawie lokalnego klonu: master `60148c1`
(2026-12-22); żaden tag poza 4.0.1 nie zawiera backportów.

Od M3a biblioteka jest linkowana do `voxone-bench`: `scripts/audio_lib.py` materializuje
4.0.1 + seria do `.pio/audioi2s` przez `audio_patchset.py apply` i sprawdza hash drzewa z
locka. P0–P9 są zamrożone; P10 dodano w VOX-GEN2-08 (M3b-1) za zgodą architekta, wyłącznie dla
klasyfikacji nieobsługiwanego typu treści. P11 dodano w VOX-GEN2-18 (zadanie architekta: twardy
licznik niedoboru I2S), wyłącznie jako sygnał diagnostyczny bez zmiany toru danych. P12 dodano
w VOX-GEN2-19 za zgodą OWNERA po eksperymencie VOX-GEN2-18 (e1): jedyna zmiana toru danych od
P10, ograniczona do licznika wolnych buforów DMA w `playChunk()`. P13 dodano w VOX-GEN2-25 (M4f)
za zgodą architekta jako kontrolowaną lokalną łatkę po P12: wyłącznie strumień VoxOneBT z I2S1 RX,
jeden właściciel I2S TX (AudioTask biblioteki) i jedna warstwa głośności/VU; bez silnego haka
(obraz bez VoxOneBT) gałąź radia działa jak przed P13. Warunek wydania: pełna regresja radia/P12 i
pomiary BT (częstotliwość, niedobory, brak trzasków i podwójnego tłumienia); bez zgłoszenia upstream
bez zgody OWNERA.

| # | Plik | sha256 | Cel | Test | Kryterium usunięcia | Stan upstream |
|---|---|---|---|---|---|---|
| P0 | `0000-arduino3-compile-ca-bundle.patch` | `910fdc84166c6f95240b0a05c3e6e2e549898364495193fb16f7d5b89fa2cff3` | kompilacja 4.0.1 na Arduino 3.x: wybór klienta TLS przez preprocesor zamiast `if` w runtime (`useBuiltinCACertBundle()` nie istnieje w 3.3.7) | build `spike_a` / `voxone-bench` z biblioteką | tag upstream kompilujący się na Arduino 3.x albo przejście na Arduino 4 | master usunął ten kod w ec0582f (inną drogą); brak w tagu |
| P1 | `0001-audiotask-stack-size-configurable.patch` | `b7371c603817acac7f1ac4d8b5f4913f1f5bddbb7376be2f5354dfc0b18e5e8a` | rozmiar stosu AudioTask z `-DAUDIO_TASK_STACK_SIZE` (bajty; domyślnie bez zmian 4100) | HWM stosu AudioTask w macierzy S1a (wymóg ≥ 4 KiB i ≥ 20 % wolnego) | upstream udostępnia rozmiar stosu albo domyślny spełnia zapas | brak w upstream (funkcja konfiguracyjna) |
| P2 | `0002-m4a-progressive-mdat-size.patch` | `6f2f44abc46ae9edf9ee7462d6d21241094990a237f9660f38b843b139762988` | M4A progresywne: nagłówek `mdat` odejmowany dwukrotnie → ucięta ostatnia ramka, EOF ~1,4 s za późno | EOFSTAT: ramki = liczba próbek pliku (±1 ramka), lastPcmToEof < 200 ms; FS i HTTP | upstream poprawia rozmiar `mdat` | **defekt nadal w master 60148c1** |
| P3 | `0003-backport-a449db5-m4a-moov-at-end-http.patch` | `6395124a4dc9a22a6b7e16924e8297b0a8705b41a5f32786c938727bec7b7f86` | backport a449db5 (#1442): M4A z `moov` na końcu po HTTP utyka na timeoucie nagłówka | moov-at-end M4A po HTTP startuje i gra do EOF | przypięty tag zawiera a449db5 | naprawione w master (a449db5), brak w tagu |
| P4 | `0004-ogg-http-file-deferred-codec-detection.patch` | `2d7a3c6f5511906da3efdce46bd010f3fe7223393267c3dfd15994983491a719` | Ogg (Vorbis/Opus/FLAC-in-Ogg) jako plik HTTP nigdy nie startuje; błędy odczytu końca pliku (granule) | Vorbis/Opus po HTTP, FS i stream: właściwy kodek, L/R, EOF na końcu; brak 3 s blokady dla małych plików | upstream odracza detekcję kodeka Ogg i poprawia `getLastGranulePosition()` | **defekt nadal w master 60148c1** |
| P5 | `0005-m4a-header-state-reset.patch` | `0ce68f3527ff5e894dc69d8a74a8c83ad961e5a8ecb4167c9718e429638c7252` | parser M4A czyta niezainicjowany `m_m4aHdr` (HTTP 416, timeout nagłówka, „ftyp not found”) | `/fill?v=90` i `/fill?v=0`: M4A FS/HTTP startuje za każdym razem (`m4a_series.py`) | upstream inicjuje/czyści `m_m4aHdr` przed użyciem | **defekt nadal w master 60148c1** |
| P6 | `0006-backport-8aea423-short-http-file-start.patch` | `9ba2f85e1e8696032064f0c65d0b017c4f0a0930851f8d53cd3aa1c347951595` | backport 8aea423 (#1488): krótkie pliki HTTP (< 128 KiB Ogg, < 36 kB AAC) nie startują | małe pliki Vorbis/Opus/M4A po HTTP startują | przypięty tag zawiera 8aea423 | naprawione w master (8aea423), brak w tagu |
| P7 | `0007-ogg-eof-readptr-relative-to-data-start.patch` | `c54556ebc94ad948aab3d91cf0cea586764785d1230275efb79eb15fd76007ce` | Ogg traci ostatnie strony: EOF o długość nagłówków (~4 KB) za wcześnie | `mark_run.py`: liczba ramek = referencja, 9 markerów z offsetem 0; FS + HTTP | upstream trzyma `m_audioDataReadPtr` i `m_audioDataSize` w jednym układzie odniesienia | **defekt nadal w master 60148c1** |
| P8 | `0008-vorbis-last-page-saved-segment.patch` | `206adc912e38b4bb80abc63ba4257428841258ee77f18fbafc48bcb68d79cd04` | Vorbis: zgubione pakiety na ostatniej stronie Ogg (zapisany segment, pakiety 1-bajtowe) | `mark_run.py`: 9 markerów z offsetem 0 dla Vorbis q0/q4 | upstream obsługuje zapisany segment i pakiety 1-bajtowe na ostatniej stronie | **defekt nadal w master 60148c1** |
| P9 | `0009-backport-354fa4b-slow-ogg-stream-start.patch` | `f0ce0842eabc8b6ccd6a5ebe60e77c36bf20065078fdfb6c0926c141a1131578` | backport 354fa4b: wolny stream Ogg startuje po 2 s zamiast po 64 KB (~18 s ciszy przy 29 kbit/s) | stream Vorbis q4/128k i Opus startuje ≤ 5 s, bez głodzenia przez 60 s | przypięty tag zawiera 354fa4b | naprawione w master (354fa4b), brak w tagu |
| P10 | `0010-unsupported-content-type-as-error.patch` | `df07f40063022e6c794421a03922adaec46ed925dd8f746fb1375d3b7ffb111a` | nieobsługiwany `Content-Type` (np. `text/html`, `text/plain`, nieznany) kończy źródło tylko z logiem INFO/WARN, niewidocznym przy `CORE_DEBUG_LEVEL=1` → aplikacja ponawia jak zerwany strumień; teraz `AUDIO_LOG_ERROR` „unsupported content type: <typ>”, bez URL; przepływ, ponowienie z innym User-Agent i dekodery bez zmian | L0 VOX-GEN2-08: serwer 200 `text/html` → `error=unsupported_content` bez ponowień (przed P10: `stream_ended` ×3 → `retries_exhausted`, VOX-GEN2-07) | upstream zgłasza nie-audio na poziomie ERROR lub zdarzeniem albo VoxOne ma inny publiczny sygnał | **lokalna zmiana; master 60148c1 ma te same INFO/WARN** |
| P11 | `0011-i2s-tx-queue-overflow-hook.patch` | `d7c1faf623ca8281310a3c1a1b2bc29d8f7a561fc42f1894515c31aa3c4dcb9a` | twardy sygnał niedoboru I2S: rejestruje `on_send_q_ovf` (ISR, gdy kolejka wysłanych buforów DMA jest pełna — kolejny bufor wychodzi bez nowych danych, przy `auto_clear` jako cisza) i woła słaby hak `audio_i2s_send_q_ovf()`; tor danych, taktowanie i licznik wolnych deskryptorów bez zmian | L0 VOX-GEN2-18: licznik rośnie na biegu jałowym i przy zatrzymanym źródle, 0 przy ciągłym odtwarzaniu; `AUDIOSTAT i2s_underrun=` | upstream udostępnia licznik/zdarzenie niedoboru albo VoxOne przejmuje kanał I2S | **lokalna zmiana diagnostyczna; master 60148c1 rejestruje tylko `on_sent`** |
| P12 | `0012-full-dma-lead.patch` | `4095cffce9b7a704fb67fea66004aaabd1abb86efe9d4c82b982b9d4a03c1e07` | zapas DMA po starcie źródła: `playChunk()` po pierwszym fragmencie i po opróżnieniu kolejki (`m_dmaFreeDesc > DMA_DESC_NUM`) ustawiał licznik wolnych buforów na 0, choć cały pierścień jest wolny → dalej 1 bufor na `on_sent`, zapas = ostatni niedobór (0–3 bufory po 5,3 ms), każde opóźnienie `AudioTask` > 1 bufor = przerwa; teraz `DMA_DESC_NUM - 1` (= długość kolejki wolnych buforów sterownika `esp_driver_i2s`); bez zmian API, dekoderów i rozmiarów buforów; koszt do ~80 ms opóźnienia raz przy starcie | L0 HIL: niedobór I2S w stanie ustalonym 0/0 pod obciążeniem mieszanym i mniej przerw startowych (`i2s_underrun_*`, `i2s_start_*`; VOX-GEN2-18 e1, VOX-GEN2-19) | upstream wypełnia pierścień po starcie/niedoborze albo udostępnia zapas | **defekt nadal w master 60148c1** (ten sam kod) |
| P13 | `0013-external-pcm-input.patch` | `2d583fd2e5fc1586ef076d31f1881267f73babbbd03327ce7368e9f40375256d` | wejście zewnętrznego PCM (VoxOneBT przez I2S1 RX) do tego samego toru co dekodowane audio: w `performAudioTask()` bez dekodera słaby hak `audio_external_pcm()` (domyślnie: brak strumienia) dostarcza próbki do `SamplesBuff` → `playChunk()` (VU, EQ, głośność, I2S TX); `flush` czyści kolejkę przy zmianie/zatrzymaniu trasy (pierścień DMA, najwyżej 15×256 ramek, dogrywa się, a `auto_clear` wysyła potem zera; `zeroI2Sbuff()` na działającym kanale tylko logowało błąd — usunięte po HIL L0 przebieg 2), start strumienia ustawia `m_f_firstChunkCall` (zapas DMA P12, rampa MUTE), zmiana częstotliwości przez `setSampleRate()`; pętla 2 ms tylko podczas strumienia (inaczej 50 ms jak dotąd); `calculateVUlevel()` mierzy także próbki strumienia zewnętrznego (wcześniej tylko przy dekoderze — VU spadałoby do zera) | host: `test_audio_patchset.py` (usunięte linie upstream: tylko opóźnienie pętli i warunek „tylko dekoder” w VU, oba rozszerzone o `m_f_extPcm`, który ustawia wyłącznie strumień zewnętrzny; słaby hak zwraca brak strumienia); L0 HIL VOX-GEN2-25: regresja radia/P12 i pomiary BT 44,1/48 kHz | upstream udostępnia publiczne wejście PCM albo VoxOne przejmuje kanał I2S TX | **lokalna funkcja; upstream 60148c1 nie ma wejścia zewnętrznego PCM** |

Defekty nadal obecne w upstream (master 60148c1): **P2, P4, P5, P7, P8, P12**. P3, P6, P9 to
backporty z master (a449db5, 8aea423, 354fa4b); P0 rozwiązuje master inaczej (ec0582f);
P1 jest lokalną funkcją konfiguracyjną; P10 lokalną klasyfikacją błędu; P11 lokalnym hakiem diagnostycznym, P13 lokalnym wejściem PCM VoxOneBT, P12 lokalną poprawką zapasu DMA (defekt obecny w
master 60148c1 — ten sam kod `m_dmaFreeDesc = 0`; bez zgłoszenia upstream
bez decyzji OWNER). Pełne reprodukcje i dowody: pakiet
`VOXONE-GEN2-02-S1-RETRY-20261223T095516Z` (`b_patches/`, macierz S1a).
