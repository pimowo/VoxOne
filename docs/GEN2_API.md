# GEN2 — konfiguracja sprzętu, katalog możliwości, API v2

Dotyczy gałęzi `gen2` (od M2b). Treść katalogu nie jest tu powtarzana — jedynym źródłem jest
`firmware/config/catalog.cpp`. Bieżący stan dla płyty zwraca `GET /api/v2/catalog`.

## Magazyn

- Partycja `voxone` (data/littlefs, 0xC10000, 3,8 MiB) z `partitions/voxone_16MB.csv`.
  Montowana jako LittleFS przez `firmware/storage/data_partition.cpp`.
- Formatowanie następuje tylko wtedy, gdy partycja jest pusta (wymazana, 0xFF).
  Partycja z danymi, której nie da się zamontować, zostaje nietknięta (`mount_failed`).
- Pliki GEN2 leżą w katalogu `/voxone`. NVS nie jest używane, NVS GEN1 nie jest czytane.

## Plik `/voxone/hardware.cfg` (format v2)

Nagłówek ma 16 B (LE):
- magic `VXHW`;
- wersja `2` (zapisywana); wersja `1` jest czytana i migrowana;
- rozmiar nagłówka `16`;
- długość danych (≤ 512);
- CRC-32 (ISO-HDLC) liczone z bajtów 0–11 nagłówka i danych.

Dane to linie `klucz=wartość\n`. Każdy klucz występuje dokładnie raz:
- `display`, `audio_out`, `input`, `power` — pusto = **auto** (wartość domyślna płyty i buildu,
  ustalana przy każdym starcie), tekstowe id z katalogu = świadomy wybór użytkownika (także
  pozycja „brak”, np. `audio_none`);
- `options` — posortowana lista włączonych opcji, rozdzielona przecinkami.

Identyfikatory są tekstowe i stabilne; liczby z enumów nie trafiają do pliku. Kodowanie jest
kanoniczne: ten sam wybór daje te same bajty.

Przykład (nowy plik, wszystko auto; dla `voxone-bench` działa `st7796s_480x320` + `pcm5102a`):

```
display=
audio_out=
input=
power=
options=
```

Migracja v1 → v2 (jednorazowa, przy starcie): w M2b–M3a nie było żadnej ścieżki zapisu, więc
id slotów w pliku v1 to kopie ówczesnych wartości domyślnych, a nie decyzje użytkownika
(np. `audio_out=audio_none` sprzed obsługi PCM5102A). Sloty stają się auto, opcje zostają.
Wynik jest zapisywany raz jako v2 (`migrated`); kolejny start widzi `ok` i niczego nie zapisuje.

| Sytuacja przy starcie | `load.status` | Działanie |
|---|---|---|
| plik v2 poprawny | `ok` | nic nie jest zapisywane |
| plik v1 poprawny | `migrated` | zapis v2 (sloty auto, opcje bez zmian) |
| plik v1, zapis v2 nieudany | `migrate_failed` | wynik migracji tylko w RAM; plik v1 bez zmian |
| brak pliku | `created` | zapis pliku „wszystko auto” |
| brak pliku, zapis nieudany | `create_failed` | wartości domyślne tylko w RAM |
| zły magic, wersja (inna niż 1/2), nagłówek, CRC, długość albo struktura | `rejected` + `load.reason` | wartości domyślne; pliku nie zmienia się |
| błąd odczytu | `read_failed` | wartości domyślne; pliku nie zmienia się |
| brak systemu plików | `storage_unavailable` | wartości domyślne; zmiany są odrzucane |

Zapis jest atomowy:
1. zapis do `hardware.cfg.tmp`;
2. odczyt kontrolny;
3. `rename` na `hardware.cfg`.

Pozostałość `.tmp` jest usuwana przy starcie. Pierwszy zapis po odrzuceniu pliku zachowuje go
jako `hardware.cfg.rejected`.

Wartości zapisane, ale niedozwolone (nieznane — w tym pozycje usunięte z katalogu Stable 1.0 —
planowane, niedostępne) nie są używane.
Działa wtedy wartość domyślna, a wpis trafia do `issues`. Zmiana wyboru przez usługę
wewnętrzną (`SettingsStore::select/setOption`) dotyczy następnego startu, a
`restartRequired = true`. Nie ma żadnej ścieżki zapisu przez sieć (dopiero po G2-AUTH).

## Katalog i możliwości

Pozycja katalogu ma:
- id;
- nazwę PL;
- kategorię (`display`, `audio_out`, `input`, `option`, `power`);
- dojrzałość: `supported`, `experimental` albo `planned`;
- wymagane mechanizmy firmware;
- wymóg obecności na płycie (`boardFitted`) albo opcji (`option`);
- flagę domyślności docelowej.

Pozycja jest **dostępna**, gdy:
1. nie jest `planned`;
2. wszystkie jej mechanizmy są wkompilowane (`firmware/app/mechanisms.cpp`);
3. płyta deklaruje ją jako zamontowaną (`board.fitted`), jeśli tego wymaga;
4. wymagana opcja jest włączona.

`capabilities` to wyłącznie pozycje dostępne.

Domyślna wartość slotu to pierwsza z listy:
1. dostępna, nieeksperymentalna pozycja docelowo domyślna;
2. dostępna pozycja „brak” danej kategorii;
3. pusto.

Katalog obejmuje wyłącznie zakres Stable 1.0 (17 pozycji). Pozycje odłożone po Stable
(DSPmini, MAX98357A stereo, GC9A01A, ST7920, W5500, IR, INA, RGB, XSMT/AMP_ENABLE, Hard Power)
nie są w katalogu, WWW ani menu — opisuje je [ROADMAP.md](ROADMAP.md#gen2--po-stable-10).
`planned` nigdy nie jest możliwością (np. `max98357a_mono`).

Kody odmowy zmiany: `unknown_id`, `wrong_category`, `planned`, `unavailable`,
`storage_unavailable`, `storage_failed`; brak zmiany to `unchanged`.

## API v2 (tylko odczyt)

| Metoda i ścieżka | Treść |
|---|---|
| `GET /api/v2/catalog` | kategorie, pozycje ze stanem dostępności i powodem, `capabilities` |
| `GET /api/v2/config` | `format`, `load`, `stored`, `effective`, `default`, `issues`, `restartRequired`, `services`, `writable:false` |
| `GET /api/v2/system` | produkt, firmware, build, płyta, chip, pamięć, magazyn, stan sieci (bez sekretów) |
| `GET /api/v2/audio` | stan usługi audio: `state`, `error`, `cause`, `errorClass`, `httpStatus`, `retries`, `maxRetries`, `retryInMs`, `session`, `attempts`, `recoveries`, `volume`, `source` (bool), `hls`, `codec`, `bitrate`, `sampleRate`, `channels`, `bitsPerSample`, `pcmFrames`, `libraryReconnects`, `vu{left,right}`, `station`, `title`; bez URL; tylko gdy usługa audio wystartowała |
| `GET /`, `/app.mjs`, `/view.mjs`, `/app.css` | strona „Sprzęt” (pliki z `web/`, osadzane przy buildzie) |

Każda inna metoda daje `405` z nagłówkiem `Allow: GET` i kodem `method_not_allowed`. Nieznana
ścieżka daje `404` z kodem `not_found`. Błąd ma postać `{"error":{"code":…,"message":…}}`.

## Wi-Fi na stanowisku (tylko `voxone-bench`)

Obraz nie zawiera poświadczeń. Build `voxone-bench` ma flagę `VOXONE_BENCH_PROVISIONING=1`
i tylko wtedy kompiluje `firmware/net/bench_provisioning` (bez flagi obiekt jest pusty —
`test/py/test_bench_provisioning_gate.py`). Po `READY` (`NET wifi=off
reason=awaiting-console-provisioning`) konsola USB przyjmuje jedną linię:

```
VXWIFI1 <SSID w hex> <hasło w hex>\n
```

Hex usuwa niejednoznaczność spacji i znaków specjalnych; SSID 1–32 bajty (UTF-8 dozwolone),
hasło puste (sieć otwarta), 8–63 znaki ASCII drukowalne albo 64 cyfry hex (PSK). Urządzenie
nie robi echa i odpowiada wyłącznie `PROV result=ok wifi=starting` albo `PROV result=error
code=<kod>`. Poświadczenia trafiają tylko do RAM sterownika (`WIFI_STORAGE_RAM`,
`nvs_enable=0`), bufory konsoli są zerowane po każdej linii, jedna próba na uruchomienie; po
restarcie Wi-Fi jest wyłączone. Po połączeniu: `NET http=listening ip=… port=80`.

Stroną hosta jest `scripts/bench_secret.py`: czyta `/data/voxone/secrets/bench_wifi.env`
(właściciel, katalog 0700, plik 0600; linie `VOXONE_BENCH_WIFI_SSID=` i
`VOXONE_BENCH_WIFI_PASSWORD=`, wartość dosłownie, bez powłoki) i buduje linię w buforze, który
proces testowy zeruje po wysłaniu. Test HIL API/WWW: `test/hil/test_l0_http.py`
(`VOXONE_L0_URL`).

## Audio (M3a, M3b-1)

Usługa audio startuje, gdy efektywny `audio_out` = `pcm5102a` (mechanizm `svc.audio_i2s`,
domyślny dla `voxone-bench`); `audio_none` = brak usługi (`AUDIO service=off`,
`services.audio_out = absent`).

Biblioteka ESP32-audioI2S 4.0.1 + P0–P10 jest materializowana przy buildzie przez
`scripts/audio_lib.py` (`audio_patchset.py apply` do `.pio/audioi2s`, ponowne użycie tylko przy
zgodnym hashu drzewa z locka; bez pobierania z sieci). P10 zamienia komunikaty biblioteki o
nieobsługiwanym `Content-Type` (HTML i nieznane typy; INFO/WARN) na `LOGE "unsupported content
type"` widoczny przy `CORE_DEBUG_LEVEL=1` ([rejestr](../third_party/UPSTREAM-AUDIO.md)).
`firmware/audio/`:

- `audio_engine` — czysta maszyna stanów z wstrzykiwanym zegarem:
  `idle → connecting → playing`, błędy do `retrying`, `waiting_network` albo `error`.
  Klasy błędów (`errorClass`):
  - `permanent`, bez ponowień: `bad_url`, `http_status` 4xx (bez 408/429; np. 400/401/403/404/410),
    `unsupported_content` (np. `text/html`), `unsupported` (kodek/kontener);
  - `transient`, z backoffem: `connect_failed` (DNS/TCP/TLS, odmowa), `timeout` (brak pierwszych
    ramek PCM w 15 s albo timeout nagłówka biblioteki), `http_status` 5xx/408/429,
    `stream_ended` (zamknięcie/przedwczesny koniec), `stalled`;
  - `network` (`no_network`): czekanie w `waiting_network` bez zużywania prób; po powrocie sieci
    i 1 s stabilności automatyczne wznowienie tej samej sesji.
  Backoff jak w GEN1: 1/2/5/10/15/30 s, dalej 30 s; maks. 10 ponowień na sesję, potem
  `error=retries_exhausted` z `cause` i ręczne `play`. Licznik i backoff zerują się po 15 s
  stabilnego grania. `stop` anuluje zaplanowaną próbę i czekanie na sieć; nowe `play`
  (także w `retrying`/`error`) zaczyna nową sesję (`session`+1, liczniki od zera).
  Watchdog postępu: źródłem postępu są zdekodowane ramki PCM (cisza też je daje; VU nie jest
  używane). Brak nowych ramek przez 10 s (strumień zwykły) albo 20 s (HLS, URL `*.m3u8`) =
  `stalled`; przy braku sieci zamiast tego `waiting_network`. Biblioteka ma własne odzyskiwanie:
  po ok. 10 s głodzenia bufora bez napływu bajtów sama łączy się ponownie z tym samym źródłem
  („Stream lost -> reconnect”, licznik `libraryReconnects`); gdy to się uda, ramki wracają i
  watchdog aplikacji nie interweniuje, a gdy nie — źródło zamyka się albo mija limit postępu i
  działa polityka aplikacji. Wszystko dzieje się w jednym zadaniu, więc nie powstają dwa
  połączenia naraz. Podział z biblioteką przy HLS:
  biblioteka sama pobiera playlistę i kolejne segmenty (do 3 prób nagłówka/playlisty), przerwy
  między segmentami nie są błędem; aplikacja restartuje strumień dopiero po limicie HLS albo
  gdy biblioteka zamknie źródło. Komunikat `LOGE` przy działającym źródle (np. „ID3 extended
  header in m3u8 files not supported”) nie zatrzymuje odtwarzania — wskazówki błędów są
  używane tylko, gdy źródło faktycznie się zamknęło.
  Zdarzenia i stan zawierają tylko `scheme://host[:port]`, nigdy pełny URL.
- `audio_control` — kontroler wątkowo bezpieczny (czysty C++, testowany wątkami): ograniczona
  kolejka 4 poleceń (`busy` przy pełnej), `step()` wyłącznie w zadaniu właściciela, migawka pod
  mutexem. Silnik i biblioteka są dotykane tylko z jednego zadania, więc nie ma równoległych
  strumieni ani callbacków starej sesji (adapter przed `connect` zamyka źródło i dostarcza jego
  zaległe zdarzenia).
- `audioi2s_backend` — jedyne miejsce z obiektem `Audio`; I²S0 BCLK5/LRCK6/DOUT4 (PCM5102A),
  AudioTask biblioteki 10 240 B na rdzeniu 0, VU z biblioteki, głośność 0–100; callbacki
  tylko kopiują dane pod spinlockiem, tekst błędów biblioteki jest redagowany.
- `audio_service` — zadanie `audioCtl` (8 KiB, rdzeń 1) wywołuje `Audio::loop()` i
  `Controller::step()` (tick co 50 ms).

Sterowanie (tylko `voxone-bench`, flaga `VOXONE_BENCH_AUDIO_CONTROL=1`, wymaga konsoli
provisioningu; bez flagi `bench_audio_commands` kompiluje się do pustego obiektu —
`test/py/test_bench_audio_gate.py`). Przez HTTP nie ma sterowania. Linie konsoli USB:

```
VXAUDIO1 play <http(s)://…>   VXAUDIO1 stop   VXAUDIO1 volume <0-100>   VXAUDIO1 status
VXNET1 drop <ms>              (1–600000: rozłącz Wi-Fi i wstrzymaj ponowne łączenie)
```

Odpowiedzi: `AUDIO result=ok cmd=…` (dla `play` tylko `source=<origin>`), `AUDIO result=error
code=<bad_format|bad_url|bad_volume|busy>` albo linia stanu `AUDIO state=… error=… cause=…
class=… http=… retries=n/max retry_in_ms=… session=… attempts=… recoveries=… hls=… …
lib_reconnects=…`.
`VXNET1`: `NET result=ok cmd=drop ms=…` albo `NET result=error
code=<bad_format|bad_duration|not_connected>`; przejścia stanu Wi-Fi: `NET wifi=<stan>
uptime_ms=…`. Zdarzenia: `AUDIO event=…`; okresowo `AUDIOSTAT …` (stan, klasa, sesja, próby,
VU, zapas stosów) i `STATUS … cpu0=… cpu1=… fps=…` (obciążenie rdzeni z czasu zadań IDLE,
liczba klatek na sekundę wzoru testowego). Brak autoodtwarzania po starcie.

Coredump: tablica partycji nie ma partycji `coredump`, więc zrzut paniki (stosy zadań, w tym
bufory Wi-Fi) nie trafia do flasha; log paniki na konsoli pozostaje.
