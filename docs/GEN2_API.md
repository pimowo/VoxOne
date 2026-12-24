# GEN2 — konfiguracja sprzętu, katalog możliwości, API v2

Dotyczy gałęzi `gen2` (od M2b). Treść katalogu nie jest tu powtarzana — jedynym źródłem jest
`firmware/config/catalog.cpp`. Bieżący stan dla płyty zwraca `GET /api/v2/catalog`.

## Magazyn

- Partycja `voxone` (data/littlefs, 0xC10000, 3,8 MiB) z `partitions/voxone_16MB.csv`.
  Montowana jako LittleFS przez `firmware/storage/data_partition.cpp`.
- Formatowanie następuje tylko wtedy, gdy partycja jest pusta (wymazana, 0xFF).
  Partycja z danymi, której nie da się zamontować, zostaje nietknięta (`mount_failed`).
- Pliki GEN2 leżą w katalogu `/voxone`. NVS nie jest używane, NVS GEN1 nie jest czytane.

## Plik `/voxone/hardware.cfg` (format v1)

Nagłówek ma 16 B (LE):
- magic `VXHW`;
- wersja `1`;
- rozmiar nagłówka `16`;
- długość danych (≤ 512);
- CRC-32 (ISO-HDLC) liczone z bajtów 0–11 nagłówka i danych.

Dane to linie `klucz=wartość\n`. Każdy klucz występuje dokładnie raz:
- `display`, `audio_out`, `input`, `power` — tekstowe id z katalogu albo pusto, gdy na danej
  płycie i w danym buildzie nic nie da się wybrać;
- `options` — posortowana lista włączonych opcji, rozdzielona przecinkami.

Identyfikatory są tekstowe i stabilne; liczby z enumów nie trafiają do pliku. Kodowanie jest
kanoniczne: ten sam wybór daje te same bajty.

Przykład (domyślny `voxone-bench`):

```
display=st7796s_480x320
audio_out=audio_none
input=input_none
power=
options=
```

| Sytuacja przy starcie | `load.status` | Działanie |
|---|---|---|
| plik poprawny | `ok` | nic nie jest zapisywane |
| brak pliku | `created` | zapis wartości domyślnych |
| brak pliku, zapis nieudany | `create_failed` | wartości domyślne tylko w RAM |
| zły magic, wersja, nagłówek, CRC, długość albo struktura | `rejected` + `load.reason` | wartości domyślne; pliku nie zmienia się |
| błąd odczytu | `read_failed` | wartości domyślne; pliku nie zmienia się |
| brak systemu plików | `storage_unavailable` | wartości domyślne; zmiany są odrzucane |

Zapis jest atomowy:
1. zapis do `hardware.cfg.tmp`;
2. odczyt kontrolny;
3. `rename` na `hardware.cfg`.

Pozostałość `.tmp` jest usuwana przy starcie. Pierwszy zapis po odrzuceniu pliku zachowuje go
jako `hardware.cfg.rejected`.

Wartości zapisane, ale niedozwolone (nieznane, planowane, niedostępne) nie są używane.
Działa wtedy wartość domyślna, a wpis trafia do `issues`. Zmiana wyboru przez usługę
wewnętrzną (`SettingsStore::select/setOption`) dotyczy następnego startu, a
`restartRequired = true`. W M2b nie ma żadnej ścieżki zapisu przez sieć.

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

Kody odmowy zmiany: `unknown_id`, `wrong_category`, `planned`, `unavailable`,
`storage_unavailable`, `storage_failed`; brak zmiany to `unchanged`.

## API v2 (tylko odczyt)

| Metoda i ścieżka | Treść |
|---|---|
| `GET /api/v2/catalog` | kategorie, pozycje ze stanem dostępności i powodem, `capabilities` |
| `GET /api/v2/config` | `format`, `load`, `stored`, `effective`, `default`, `issues`, `restartRequired`, `services`, `writable:false` |
| `GET /api/v2/system` | produkt, firmware, build, płyta, chip, pamięć, magazyn, stan sieci (bez sekretów) |
| `GET /api/v2/audio` | stan usługi audio: `state`, `error`, `cause`, `retries`, `volume`, `source` (bool), `codec`, `bitrate`, `sampleRate`, `channels`, `bitsPerSample`, `pcmFrames`, `vu{left,right}`, `station`, `title`; bez URL; tylko gdy usługa audio wystartowała |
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

## Audio (M3a)

Biblioteka ESP32-audioI2S 4.0.1 + P0–P9 jest materializowana przy buildzie przez
`scripts/audio_lib.py` (`audio_patchset.py apply` do `.pio/audioi2s`, ponowne użycie tylko przy
zgodnym hashu drzewa z locka; bez pobierania z sieci). `firmware/audio/`:

- `audio_engine` — czysta maszyna stanów `idle → connecting → playing`, błędy do `retrying`
  albo `error`; watchdog strumienia: brak pierwszych ramek PCM w 15 s (`timeout`), brak nowych
  ramek przez 8 s (`stalled`), maks. 3 automatyczne próby z odstępem 2/4/8 s (limit 16 s),
  licznik prób zerowany po 30 s stabilnego grania; potem `error=retries_exhausted` z `cause`
  i ręczne `play`. `http_status` (≥400), `unsupported` i `bad_url` nie są ponawiane.
  Zdarzenia i stan zawierają tylko `scheme://host[:port]`, nigdy pełny URL.
  Ograniczenie: przy `CORE_DEBUG_LEVEL=1` biblioteka zgłasza nieobsługiwany `Content-Type`
  (np. `text/html`) tylko jako ostrzeżenie, które nie dociera do adaptera; taki serwer kończy
  się jako `stream_ended`, po 3 próbach `retries_exhausted` (bez fałszywego `playing`).
- `audioi2s_backend` — jedyne miejsce z obiektem `Audio`; I²S0 BCLK5/LRCK6/DOUT4 (PCM5102A),
  AudioTask biblioteki 10 240 B na rdzeniu 0, VU z biblioteki, głośność 0–100; callbacki
  tylko kopiują dane pod spinlockiem, tekst błędów biblioteki jest redagowany.
- `audio_service` — zadanie `audioCtl` (8 KiB, rdzeń 1) wywołuje `Audio::loop()`, `tick()`
  co 50 ms i publikuje migawkę pod mutexem; inne zadania tylko kolejkują polecenia.

Sterowanie (tylko `voxone-bench`, flaga `VOXONE_BENCH_AUDIO_CONTROL=1`, wymaga konsoli
provisioningu; bez flagi `bench_audio_commands` kompiluje się do pustego obiektu —
`test/py/test_bench_audio_gate.py`). Przez HTTP nie ma sterowania. Linie konsoli USB:

```
VXAUDIO1 play <http(s)://…>   VXAUDIO1 stop   VXAUDIO1 volume <0-100>   VXAUDIO1 status
```

Odpowiedzi: `AUDIO result=ok cmd=…` (dla `play` tylko `source=<origin>`), `AUDIO result=error
code=<bad_format|bad_url|bad_volume|no_network|busy>` albo linia stanu `AUDIO state=… error=…`.
Zdarzenia: `AUDIO event=…`; okresowo `AUDIOSTAT …` ze stanem, VU i zapasem stosów. Brak
autoodtwarzania.

Coredump: tablica partycji nie ma partycji `coredump`, więc zrzut paniki (stosy zadań, w tym
bufory Wi-Fi) nie trafia do flasha; log paniki na konsoli pozostaje.
