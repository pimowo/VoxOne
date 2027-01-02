# GEN2 — konfiguracja sprzętu, katalog możliwości, API v2

Dotyczy GEN2 na gałęzi `main` (od M2b; wersja w `VERSION`, pole `firmware` w `GET /api/v2/system`). Treść katalogu nie jest tu powtarzana — jedynym źródłem jest
`firmware/config/catalog.cpp`. Bieżący stan dla płyty zwraca `GET /api/v2/catalog`.

## Magazyn

- Partycja `voxone` (data/littlefs, 0xC10000, 3,8 MiB) z `partitions/voxone_16MB.csv`.
  Montowana jako LittleFS przez `firmware/storage/data_partition.cpp`.
- Formatowanie następuje tylko wtedy, gdy partycja jest pusta (wymazana, 0xFF).
  Partycja z danymi, której nie da się zamontować, zostaje nietknięta (`mount_failed`).
- Pliki GEN2 leżą w katalogu `/voxone`. NVS nie jest używane, NVS GEN1 nie jest czytane.
  Sterownik Wi‑Fi działa bez NVS (`nvs_enable=0`, `WIFI_STORAGE_RAM`; M4e): poza `phy/cal_data`
  (kalibracja radia IDF) NVS się nie zmienia, w `nvs.net80211` nie ma haseł.
- Sieć domowa (M4e): `/voxone/wifi.cfg` (VXWF v1 z długością i CRC, zapis atomowy;
  [gen2/WIFI.md](gen2/WIFI.md) §3). Hasło Wi‑Fi leży tam **jawnie** (WPA2 go wymaga, nie da się
  go haszować) i, jak reszta danych GEN2, bez szyfrowania; usuwa je factory reset.
- Ochrona danych (M3b-3): dane GEN2 (konto jako PBKDF2, `hardware.cfg`, stacje z URL, które
  mogą zawierać tokeny, od M4e hasło Wi‑Fi w `wifi.cfg`) **nie są szyfrowane**; flash nie ma szyfrowania. Usunięcie lub zmiana
  stacji przez API nie gwarantuje wymazania: LittleFS zwalnia bloki bez kasowania, stara treść
  może zostać w surowym flashu do nadpisania. Fizyczne usunięcie zapewnia wyłącznie factory
  reset (kasowanie całej partycji, niżej). Kto ma fizyczny dostęp do flasha (USB/JTAG,
  odczyt kości), odczyta bieżące dane GEN2.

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

Wartości zapisane, ale niedozwolone (nieznane — w tym pozycje usunięte z katalogu zakresu Stable —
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

Katalog obejmuje wyłącznie zakres Stable (17 pozycji). Pozycje odłożone po Stable
(DSPmini, MAX98357A stereo, GC9A01A, ST7920, W5500, IR, INA, RGB, XSMT/AMP_ENABLE, Hard Power)
nie są w katalogu, WWW ani menu — opisuje je [ROADMAP.md](ROADMAP.md#gen2--po-zakresie-stable).
`planned` nigdy nie jest możliwością (np. `max98357a_mono`).

Kody odmowy zmiany: `unknown_id`, `wrong_category`, `planned`, `unavailable`,
`storage_unavailable`, `storage_failed`; brak zmiany to `unchanged`.

## API v2

Odczyt stanu jest publiczny w sieci lokalnej (jak w M2b). Zapisy: endpointy administratora i
`PUT`/`PATCH /api/v2/config/hardware` (M2c), lista stacji i sterowanie odtwarzaniem (M3b-2,
sekcja „Radio”), ustawienia użytkownika (M4a, sekcja „Ustawienia użytkownika i poziom”). Lista
stacji (z URL) jest dostępna tylko dla zalogowanego administratora. Od M4e administrator zmienia
sieć Wi‑Fi (sekcja „Wi‑Fi i portal konfiguracji”), od M4f wybiera źródło (sekcja „Źródła i
VoxOneBT”). Brak OTA, restartu i zapisu innych kluczy przez sieć.

| Metoda i ścieżka | Dostęp | Treść |
|---|---|---|
| `GET /api/v2/catalog` | publiczny | kategorie, pozycje ze stanem dostępności i powodem, `capabilities` |
| `GET /api/v2/config` | publiczny | `format`, `load`, `stored`, `effective`, `default`, `issues`, `restartRequired`, `services`, `writable` (czy obraz ma API zapisu), `writableKeys` (`["audio_out"]`); nigdy poświadczenia |
| `GET /api/v2/system` | publiczny | produkt, firmware, build, płyta, chip, pamięć, magazyn, stan sieci (bez sekretów) |
| `GET /api/v2/audio` | publiczny | stan usługi audio (jak w M3b-1) + `radio{stationId,stationName}` i `requests{accepted,applied}` (M3b-2); M4a: `activeSource`, `lastStationId`, `level{…}`, `selection{…}` (sekcja „Ustawienia użytkownika i poziom”); M4d: `radio.temporary`, `resumable` (sekcja „Wyszukiwarka stacji”); bez URL; tylko gdy usługa audio wystartowała |
| `GET /api/v2/settings` | publiczny | ustawienia użytkownika: `format`, `load`, `settings`, `default`, `effective`, `limits`, `restartRequired` (zawsze `false`), `writable`, `writableKeys` |
| `PATCH /api/v2/settings` | sesja + CSRF | dowolny niepusty podzbiór `{"maxVolume","startupMode","startupVolume","outputMode","encoderMode","returnTimeoutS"}` → `200` `changed`/`unchanged`, `ticket` (poziom wyjścia) albo `null`, `settings` (pełny dokument GET); zapis atomowy z CRC tylko przy zmianie; działa od razu |
| `GET /api/v2/auth/session` | publiczny | `account` (`setup_required`/`ready`/`corrupt`/`storage_unavailable`), `authenticated`, `csrfToken` (tylko zalogowany, inaczej `null`), `idleLeftS`, `ageLeftS`, `idleTimeoutS`, `maxAgeS`, `setup{available,validS,channel}`, `passwordPolicy{minChars,maxBytes}`; nigdy id sesji |
| `POST /api/v2/auth/setup` | kod z wyświetlacza | `{"setupCode","password"}` → konto + sesja (jak login) |
| `POST /api/v2/auth/login` | — | `{"password"}` → `Set-Cookie` + dokument sesji z `csrfToken` |
| `POST /api/v2/auth/logout` | sesja + CSRF | unieważnia bieżącą sesję, czyści cookie |
| `POST /api/v2/auth/password` | sesja + CSRF | `{"currentPassword","newPassword"}` → unieważnia wszystkie sesje, czyści cookie |
| `PUT`/`PATCH /api/v2/config/hardware` | sesja + CSRF | `{"audio_out":"pcm5102a"|"audio_none"}` (identyfikator z katalogu, tylko dostępny); odpowiedź `result` (`changed`/`unchanged`), `changed`, `restartRequired`, `config` (pełny dokument `GET /api/v2/config`); zapis atomowy z CRC tylko przy zmianie; urządzenie nie restartuje się samo |
| `GET /api/v2/stations` | sesja | lista stacji z URL, limity, `load`, `activeStationId`, `playback` (sekcja „Radio”) |
| `POST /api/v2/stations` | sesja + CSRF | `{"name","url"}` albo wynik wyszukiwania `{"searchId","result"}` (M4d) → `201`, nowa lista |
| `GET /api/v2/stations/search` | sesja | `?q=…[&country=CC]` start, `?id=N` odczyt; do 20 wyników z katalogu Radio Browser przez HTTPS z weryfikacją CA (sekcja „Wyszukiwarka stacji”, M4d) |
| `PATCH /api/v2/stations/{id}` | sesja + CSRF | dowolny podzbiór `{"name","url","position"}` → `200` `changed`/`unchanged` |
| `DELETE /api/v2/stations/{id}` | sesja + CSRF | `200`; `409 station_in_use`, gdy stacja gra lub czeka w kolejce |
| `POST /api/v2/playback` | sesja + CSRF | `{"action":"play"[,"stationId":N]}`, `{"action":"play","searchId":N,"result":I}` (odsłuch wyniku bez zapisu, M4d), `stop`, `next`, `previous`, `browse`, `{"action":"select","stationId":N}`, `confirm`, `cancel`, `{"action":"volume","volume":0-100}`, `{"action":"mute","muted":true|false}` (sekcja „Radio”, M4a), `pause` (M4f: radio = `stop`, VoxOneBT = AVRCP PAUSE) |
| `GET /api/v2/sources` | publiczny | aktywne i dostępne źródła, `switching`, `writable`, `bluetooth` (stan modułu VoxOneBT, metadane, trasa PCM, liczniki; `null` = obraz bez łącza) — sekcja „Źródła i VoxOneBT” (M4f) |
| `PUT /api/v2/sources` | sesja + CSRF | `{"source":"radio"|"bluetooth"}` → `200` `changed`/`unchanged`, `active` |
| `GET /api/v2/network` | sesja | sieć: `state`, `error`, `ip`, `rssi`, `ssid` (w użyciu), `saved`, `bench`, `change{…}`, `scan{…}`; nigdy hasło (sekcja „Wi‑Fi i portal konfiguracji”, M4e) |
| `GET`/`POST /api/v2/network/scan` | sesja / sesja + CSRF | wynik skanu 2,4 GHz / start skanu (`202`) |
| `PUT /api/v2/network/wifi` | sesja + CSRF | `{"ssid"[,"password"][,"open":true]}` → `202` `accepted` (zmiana z rollbackiem) albo `200` `unchanged` |
| `GET /api/v2/onboarding`, `POST …/scan`, `…/connect`, `…/finish` | tylko klient AP konfiguracyjnego + token portalu | portal konfiguracji Wi‑Fi (M4e); poza AP `404` |
| `GET /api/v2/ws` | sesja (Origin) | WebSocket `voxone.v2`: `hello`, `snapshot`, `update` (tylko odczyt, sekcja „WebSocket”, M4b) |
| `GET /` (`index.html`), `/app.css`, `/favicon.svg`, `/*.mjs` (moduły panelu z `web/`) | publiczny | panel WWW v1 (M4c, [WWW_PANEL.md](WWW_PANEL.md) §8): sam kod i style, dane wyłącznie przez API po zalogowaniu; ta sama CSP |

Błąd ma postać `{"error":{"code":…,"message":…[,"reason":…]}}`. Kolejność decyzji (z samego
nagłówka, zanim ciało zostanie odczytane): nieznana ścieżka `404 not_found` (każda metoda) →
metoda `405 method_not_allowed` z `Allow` → dla zapisów i odczytów administratora nagłówek `Origin` różny od
`http://<Host>` albo `Sec-Fetch-Site` inny niż `same-origin`/`none` `403 origin_mismatch` →
brak konta `503 setup_required` (`account_corrupt`, `storage_unavailable`) → brak/wygasła sesja
`401 unauthenticated` → brak/zły `X-CSRF-Token` `403 csrf_invalid` (każda metoda poza `GET`;
token innej sesji też jest zły) → metoda bez ciała (`GET`, `DELETE`) z ciałem
`413 payload_too_large` → `Content-Type` inny niż
`application/json` `415 unsupported_media_type` → `Content-Length` ponad limit
`413 payload_too_large`. Po odczycie ciała: niepoprawny JSON `400 invalid_json` (dozwolony tylko
płaski obiekt z wartościami string/null/bool/liczba całkowita — najwyżej 15 cyfr, bez zer
wiodących, ułamków i wykładnika — bez duplikatów, poprawny UTF-8), złe/nadmiarowe
pola `400 invalid_request`, wartość spoza katalogu/niedostępna `400 invalid_value`
(`reason`: `unknown_id`, `wrong_category`, `planned`, `unavailable`), błąd zapisu
`500 storage_failed` (plik bez zmian). Auth: `401 invalid_credentials` (jednakowo dla każdej
przyczyny), `429 rate_limited` + `Retry-After`, `409 already_configured`,
`401 setup_code_invalid`, `403 setup_unavailable`, `400 weak_password` (`reason`: `too_short`,
`too_long`, `invalid_utf8`, `control_char`). GET nigdy nie zmienia stanu (wyjątek bez skutków
dla dźwięku: odczyt może zamknąć wybór, którego czas powrotu już minął).

Kody stanu (M4a, UX_CONTRACT §15.2): polecenie poprawne składniowo, ale niewykonalne w bieżącym
stanie urządzenia, dostaje `409` z jednym z kodów poniżej i niczego nie zmienia (dźwięk, pliki,
kolejka audio, wybór):

| Kod | Status | Kiedy | `reason` |
|---|---|---|---|
| `unsupported_for_source` | 409 | `next`, `previous`, `browse`, `select`, `confirm`, `cancel` przy źródle bez listy (VoxOneBT, HA, brak źródła; UX-LST-006); od M4f także `play` ze `stationId` / wynikiem wyszukiwania, gdy aktywny jest VoxOneBT (najpierw jawny wybór radia) | id źródła: `bluetooth`, `home_assistant`, `none` |
| `bt_not_connected` | 409 | `play`/`pause`/`stop` przy VoxOneBT bez połączonego telefonu (M4f) | — |
| `bt_unavailable` | 409 / 503 | moduł nie odpowiada, jest niezgodny albo obraz nie ma łącza VoxOneBT (503) | — |
| `source_unavailable` | 409 | `PUT /api/v2/sources`: źródło niewykryte (VoxOneBT) albo niedostępne w tym obrazie (HA bez usługi audio; od 2.0.12 HA jest wdrożone) | id źródła |
| `source_busy` | 409 + `Retry-After: 1` | `PUT /api/v2/sources` w trakcie powrotu do radia (czekanie na opróżnienie toru BT) | — |
| `unsupported_in_output_mode` | 409 | `volume` i `mute` w trybie LINE (UX-LVL-009) | `line` |
| `no_media` | 409 | `play` bez `stationId`, gdy od startu nie odtworzono żadnej stacji albo została usunięta (UXD-039, UXD-059); przy HA — gdy media nie grają (M4g) | — / `home_assistant` |
| `source_not_active` | 409 | `POST /api/v2/ha/media`, gdy HA nie jest aktywnym źródłem (M4g; media nigdy nie przełączają źródła) | aktywne źródło |
| `no_selection` | 409 | `confirm` bez otwartego wyboru (zamknięty, anulowany, po czasie powrotu) | — |

Błąd wartości ustawienia ma dodatkowo pole `field` (nazwa klucza API), np.
`{"error":{"code":"invalid_value","message":…,"reason":"out_of_range","field":"maxVolume"}}`.

### Konto administratora (M2c)

- Jedno lokalne konto, bez rejestracji publicznej i bez domyślnego hasła. Plik
  `/voxone/admin.cred` (64 B): `VXAD`, wersja 1, algorytm 1 = PBKDF2-HMAC-SHA256, liczba iteracji,
  sól 16 B (CSPRNG `esp_fill_random`, osobna dla każdego konta), klucz 32 B, CRC-32. Zapis atomowy
  (plik tymczasowy, odczyt kontrolny, rename). Hasło nie trafia do plików, logów ani odpowiedzi.
- Iteracje: `kAuthIterations` = 8000 w `firmware/app/main.cpp`, dobrane pomiarem na L0 (mbedTLS
  z akceleratorem SHA: ok. 59 µs na iterację, czyli ok. 0,48 s na weryfikację; linia startowa
  `AUTH kdf=pbkdf2-sha256 … est_verify_ms=`; każde wywołanie loguje `AUTH kdf iterations= ms=`).
  KDF działa w zadaniu `http` (rdzeń 1, priorytet 1), nie w `loop()` ani w zadaniach audio.
  Rekord przechowuje swoje iteracje, więc zmiana stałej dotyczy nowych haseł.
- Hasło: co najmniej 10 znaków (punktów kodowych), najwyżej 128 bajtów UTF-8, bez znaków
  sterujących, bez reguł składu.
- Pierwsze utworzenie wyłącznie z fizycznym dostępem: po pierwszym połączeniu Wi-Fi (RNG
  zasilany szumem RF) urządzenie bez konta generuje jednorazowy kod (10 znaków Crockford base32,
  ok. 50 bitów, `XXXXX-XXXXX`; wielkość liter, `-` i spacje bez znaczenia, O→0, I/L→1). Kod jest
  pokazywany na TFT (`SETUP XXXXX-XXXXX`) i raz na konsoli USB (`AUTH setup_code=… valid_s=900`),
  ważny 15 min, tylko raz, 5 błędnych prób blokuje go do restartu. Nowy kod daje restart
  urządzenia. Bez kodu nie ma żadnej ścieżki utworzenia konta przez sieć. Do czasu utworzenia
  konta wszystkie zapisy dają `503 setup_required`.
- Reset: wyłącznie fizyczny — linia `VXRESET1 factory` na natywnej konsoli USB (w każdym
  obrazie). Pod blokadą API (żadne żądanie HTTP nie widzi stanu pośredniego, aż do restartu):
  sesje, limiter i kod setup są czyszczone, magazyny konta/konfiguracji/stacji usuwają pliki i
  stan w pamięci, potem **cała partycja `voxone` jest kasowana** (`esp_partition_erase_range`
  na 0x3D0000 B w krokach 64 KiB, także zwolnione bloki) i odczytywana kontrolnie jako same 0xFF;
  potem restart (`RESET result=ok account=removed config=removed stations=removed settings=removed data=erased
  erase_ms=… verify_ms=… restarting=1`), a start tworzy na wymazanej partycji nowy LittleFS
  (`storage=formatted`). Watchdog nie jest wyłączany. Kasowanie działa także przy partycji
  niemożliwej do zamontowania (`mount_failed`). Błąd: `result=error` z
  `data=<erase_failed|not_blank|no_partition>`. Dotyka wyłącznie partycji
  `voxone` (data/littlefs); NVS (w tym GEN1 i `phy`), otadata, app0/app1 i bootloader nie są
  adresowane. Uszkodzony plik konta (`account_corrupt`) blokuje logowanie i setup do resetu.
  Brak furtki serwisowej w HTTP.

### Sesje, CSRF, limity

- Id sesji 256 bitów z CSPRNG, tylko w cookie
  `vx_session=…; HttpOnly; SameSite=Strict; Path=/; Max-Age=28800`. Bez `Secure`: urządzenie
  serwuje zwykłe HTTP w LAN (HTTPS poza zakresem M2c), więc cookie i hasło idą w sieci lokalnej
  jawnym tekstem — ograniczenie udokumentowane, do rozwiązania osobnym zadaniem.
- Sesje tylko w RAM (restart je unieważnia): bezczynność 15 min, czas absolutny 8 h, najwyżej 4;
  przy braku miejsca usuwana jest najdawniej używana. Bezczynność odświeża żądanie REST z
  cookie, a od M4c także ramka klienta otwartego strumienia WebSocket tej sesji (sekcja
  „WebSocket”, „Sesja”); czasu absolutnego nic nie przedłuża. Logout usuwa bieżącą, zmiana hasła i
  reset — wszystkie. Id nie pojawia się w JSON ani w logach (logi: `session=<numer porządkowy>`).
- Token CSRF 256 bitów na sesję, tylko w pamięci strony (z `GET /api/v2/auth/session`), w
  nagłówku `X-CSRF-Token`, porównanie w czasie stałym. Strona: bez `localStorage`, bez parametrów
  w URL, tylko `textContent`.
- Limiter logowania (także kod setup i bieżące hasło przy zmianie): na adres IP 5 prób bez
  opóźnienia, potem blokada 30 s podwajana do 15 min; sukces zeruje licznik; 8 śledzonych adresów
  (nowe adresy nie wypychają aktywnych blokad). Globalnie 20 błędów/60 s daje 30 s przerwy dla
  wszystkich — chwilowe, bez trwałej blokady właściciela. Zablokowana próba nie uruchamia KDF.
- Serwer HTTP (`firmware/net/http_server`, gniazda BSD, wspólny dla urządzenia i hosta):
  nagłówek ≤ 2048 B, ≤ 24 pola, cel ≤ 512 B, tylko `HTTP/1.0`/`1.1`, bez `Transfer-Encoding`
  (`501`), wymagany `Host`; ciało logowania ≤ 1 KiB, konfiguracji ≤ 4 KiB, stacji ≤ 2 KiB,
  `playback` ≤ 1 KiB, odczyty i `DELETE` bez ciała.
  Zbyt duże i nieautoryzowane ciała są odrzucane po nagłówku, bez czytania. Serwer nie loguje
  żądań (koniec z `E … _parseArguments()` Arduino `WebServer`, który usunięto). Nagłówki:
  `Cache-Control: no-store` (API), `nosniff`, `Content-Security-Policy` (API: `default-src
  'none'`), `Referrer-Policy: no-referrer`, brak CORS.
- Połączenia (G2-HTTP, od VOX-GEN2-12):
  - **HTTP/1.1 keep-alive.** Po odpowiedzi serwer czeka na kolejne żądanie na tym samym
    połączeniu i obsługuje je po kolei. Odpowiedź zawiera `Connection: keep-alive` i
    `Keep-Alive: timeout=5, max=<pozostało>`; `Content-Length` jest zawsze podany. Pipelining
    jest dozwolony: żądania obsługiwane są po kolei, a odpowiedzi idą w tej samej kolejności.
  - **Zamknięcie** (`Connection: close`; po odpowiedzi serwer odrzuca dane wejściowe, aż klient
    zamknie, najwyżej 500 ms / 64 KiB, potem zamyka gniazdo; bez zamknięcia półstronnego):
    - `HTTP/1.0` (zawsze);
    - nagłówek `Connection: close`;
    - limit 1000 żądań na połączenie;
    - każda odpowiedź wygenerowana przez sam serwer (400, 408, 413, 414, 431, 501, 503, 505);
    - każde odrzucenie po nagłówku (ciało nieprzeczytane, np. 401/403/404/415).
  - **Klient zamyka pierwszy:** serwer tylko zamyka gniazdo; TIME_WAIT zostaje po stronie
    klienta.
  - **Limity:** najwyżej 4 połączenia obsługiwane naraz, 2 kolejne czekają (nieczytane) na slot
    do 2 s, potem `503 server_busy` z `Retry-After: 1`. Najwyżej 8 gniazd serwera łącznie (z
    czekającymi i zamykanymi). Przy 8 zajętych serwer przyjmuje jeszcze 1 połączenie wyłącznie po
    to, by od razu odpowiedzieć `503 server_busy` (`Retry-After: 1`, `Connection: close`), zamiast
    zostawiać klienta w kolejce `listen`. lwIP odrzuca w niej nadmiarowe SYN po cichu (backlog 4;
    Linux ponawia SYN co 1 s, potem coraz rzadziej). Seria nowych połączeń większa niż backlog
    nadal czeka na ponowienie SYN (L0: do kilku sekund, bez błędów). Serwer odbiera w jednym
    obiegu pętli do 8 oczekujących połączeń, aż do `EWOULDBLOCK` (od VOX-GEN2-17; wcześniej 1 na obieg i żadnego
    przy pełnej tablicy — L0 przed poprawką: 965 SYN bez odpowiedzi w sesji z 45 min obciążenia).
  - **Budżet gniazd stosu (od VOX-GEN2-17, tylko urządzenie):** lwIP ma 16 gniazd na wszystko
    (nasłuch, gniazda HTTP, 4 WebSocket, strumień audio, wyszukiwarka). L0: 8 HTTP + 4 WS + nasłuch
    + 2 wychodzące = 15/16. Następne `accept()` kończyło się `ENFILE`, a lwIP kasował nawiązane
    już połączenie (klient: reset). Serwer przyjmuje połączenie tylko wtedy, gdy wolne są więcej
    niż 3 gniazda (rezerwa na ponowne połączenie audio, wyszukiwarkę i jedno zapasowe). Inaczej
    połączenie czeka w kolejce `listen`: najwyżej opóźnienie (ponowienie SYN), bez resetu.
    Limitów lwIP (`CONFIG_LWIP_MAX_SOCKETS`, `CONFIG_LWIP_MAX_ACTIVE_TCP` = 16) nie zmieniono: są
    wkompilowane w gotowe biblioteki Arduino-ESP32.
  - **Granice użycia (VOX-GEN2-18/19, decyzja architekta):** normalne użycie to kilka paneli WWW
    i klient HA (do 4 WebSocket) oraz zwykły REST. Skrajna seria nowych równoległych połączeń
    (L0: 12 SYN naraz obok 4 WS) może czekać na ponowienie SYN (pierwszy SYN odpada bez
    odpowiedzi przy pełnej kolejce `listen` albo puli 16 PCB, ponowienie po 1 s dostaje SYN-ACK)
    albo dostać `503 server_busy` z `Retry-After: 1` — bez resetów i bez utraty nawiązanych
    połączeń. Backlog 4 i 16/16 zostają: lwIP 24/24 (przebudowane biblioteki) nie usunęło
    opóźnień i pogorszyło RTT oraz liczbę 503, a backlog 8 zamieniał opóźnienia w resety
    (`ECONNABORTED`).
  - **Odzyskiwanie slotu:** czekające połączenie przejmuje slot połączenia keep-alive
    bezczynnego co najmniej 1 s (najdłużej bezczynnego). Aktywny poller nie traci więc
    połączenia.
  - **Limity czasu:**
    - 5 s od pierwszego bajtu żądania do pełnego nagłówka i ciała (`408`);
    - 10 s na wysłanie odpowiedzi;
    - 5 s bezczynności (połączenie nowe lub keep-alive bez bajtu żądania) — ciche zamknięcie bez
      `408`.
  - **Sprawiedliwość:** wszystkie gniazda są nieblokujące i obsługiwane w jednej pętli
    `select()`. Wolny klient zajmuje najwyżej swój slot; jedyny dłuższy krok to KDF przy
    logowaniu (~0,5 s).
  - **Sesja nie jest związana z połączeniem:** każde żądanie jest uwierzytelniane osobno po
    cookie i CSRF. Bufory żądania (ciało, nagłówki z cookie/CSRF) są zerowane po każdej
    odpowiedzi.
  - **PCB lwIP (tylko urządzenie):** serwer nie zmienia priorytetów PCB ani TIME_WAIT i nie
    używa `SO_LINGER`/RST. Przy pełnej puli 16 PCB `tcp_alloc()` lwIP (ESP-IDF 5.5) sam
    zwalnia najstarszy PCB w TIME_WAIT, LAST_ACK, CLOSING, FIN_WAIT_2 lub FIN_WAIT_1. Dlatego
    pozostałości zamkniętych gniazd nie blokują nowych SYN. Dopóki gniazdo jest otwarte, jego PCB
    jest tylko w ESTABLISHED lub CLOSE_WAIT (bez `shutdown(SHUT_WR)`). Powód (VOX-GEN2-12, L0):
    gniazdo półzamknięte po FIN klienta ma PCB w TIME_WAIT. lwIP może go zwolnić dla nowego
    połączenia bez powiadomienia gniazda. Wtedy kolejne `recv()`/`close()` trafiały w nowe
    połączenie (zamknięte bez odpowiedzi) albo w zwolnioną pamięć (panic). Priorytet
    `TCP_PRIO_MIN` dla PCB HTTP dokładał ofiary `tcp_kill_prio`, więc go wycofano.
  - **Ponowne użycie portu klienta po TIME_WAIT urządzenia (od VOX-GEN2-17):** gdy to urządzenie
    zamyka pierwsze (zamknięcie WebSocket, odpowiedzi z `Connection: close` po czasie
    odrzucania), jego PCB czeka 120 s w TIME_WAIT (`TCP_MSL` 60 s). Linux klienta używa portów
    ponownie już po ok. 135 s, a przy skoku sekwencji także wcześniej. lwIP odpowiada na taki SYN
    (poza oknem TIME_WAIT) samym ACK, a RST klienta ignoruje (RFC 1337). L0: SYN 8 razy przez
    ~10,5 s bez SYN-ACK, czyli 15 s zawieszenia w panelu (`search_listen`) i `ws_load`.
    `firmware/net/tw_guard` filtruje wejście STA w wątku `tcpip` przed `ethernet_input`. Dla SYN
    na port 80, którego czwórka (lokalny adres, zdalny adres:port) pasuje do PCB w TIME_WAIT bez
    gniazda (`callback_arg == NULL`), wywołuje `tcp_abort()` na tym PCB (bez wysyłania niczego).
    Potem ten sam SYN trafia do `tcp_listen`, jak w RFC 6191. PCB z gniazdem jest pomijany
    (`tw_attached`). Instalacja tylko wtedy, gdy `netif->input == tcpip_input`; konsola:
    `NET twguard=on port=80` albo `NET twguard=off reason=unexpected_input`.
  - Stos zadania `http`: 12 KiB (8 KiB dawało w M3b-3 min. 3284 B zapasu).
- Logi `AUTH event=…` zawierają tylko zdarzenia (`login_ok session=N`, `login_fail failures=N`,
  `login_rate_limited`, `csrf_reject`, `logout`, `password_changed`, `setup_ok`,
  `factory_reset`), nigdy haseł, kodów ani tokenów; `CONFIG write key=audio_out value=…
  result=… restart_required=…` (wartość spoza katalogu jako `?`).
- `HTTPSTAT` co 10 s; w obrazie bench także na żądanie `VXNET1 httpstat` (tylko odczyt). Pola:
  - liczniki serwera: `accepted`, `served`, `rejected`, `timeouts`, `malformed`, `stack_free`;
  - błędy wywołań gniazd (M3b-3): `accept_err`/`accept_errno`/`select_err`;
  - od G2-HTTP:
    - `reused` (żądania na utrzymanym połączeniu), `queued`, `busy` (503), `evicted`,
      `idle_closed`, `peer_closed`;
    - bieżące `conns` (gniazda serwera), `serving`, `waiting`, `conns_max`;
  - lwIP: `sockets=<otwarte>/<max>`, PCB `tcp` (lista aktywnych), `est`, `fin`
    (`fin1`+`fin2`+`lastack`), `cw`, `syn`, `tw` (TIME_WAIT) i `pcb_max`;
  - od VOX-GEN2-17:
    - lwIP: `synsent`, `bound`, `pcb_free` (wolne PCB w puli), `lpend`/`lbacklog` (połączenia
      czekające na `accept()` na porcie 80 i limit);
    - serwer: `full_polls` (obiegi bez nasłuchu przy pełnej tablicy), `rejected_full` (natychmiastowe
      `503` przy pełnej tablicy, liczone też w `busy`), `budget_polls` (obiegi bez nasłuchu, bo
      osiągnięto rezerwę gniazd stosu), `accept_nosock` (`accept()` z `ENFILE`/`EMFILE`);
    - maksima okna od poprzedniej linii: `win_poll_ms` (obieg pętli), `win_handle_ms` (obsługa
      żądania), `win_first_byte_ms` (accept → pierwszy bajt), `win_first_done_ms` (accept →
      koniec pierwszej odpowiedzi), `win_queued_ms` (czekanie na slot);
    - `tw_reaped`/`tw_attached`/`twguard` (ochrona TIME_WAIT, niżej).
- Obraz bench (`VOXONE_BENCH_PROVISIONING`, tylko konsola USB): podgląd SYN na port 80 na
  wejściu/wyjściu STA (pierścień 256). Linia co 10 s `NETTRACE`. `VXNET1 trace` wypisuje
  `NETSYN t= port= peer= resp=<synack|ack|rst|other|none> resp_ms= rep=` (`peer` to numer
  porządkowy, nigdy adres) i `NETSYN end lost=`, a `VXNET1 tw` wypisuje PCB w TIME_WAIT
  (`NETTW`). VOX-GEN2-18 (diagnoza A/B utraty ramek urządzenie → host): `NETTRACE` ma też
  `rssi= chan= chan2= ps=<none|min|max> listen= bcn_timeout= disc= disc_reason= chan_change=
  rssi_low=`; zdarzenia sterownika Wi-Fi (beacon timeout, rozłączenie z powodem, zmiana kanału,
  RSSI low, koniec skanu) idą od razu jako `NETWEV t=<uptime_ms> ev=…`. `VXNET1 ps` wypisuje
  `NETPS err= ps=`, `VXNET1 ps none|min|max` ustawia oszczędzanie energii stacji do restartu
  (`NETPS set= err= ps=`; nic nie jest zapisywane, domyślne pozostaje `min` sterownika),
  `VXNET1 wifistat` woła `esp_wifi_statis_dump` (`NETWSTAT err=`). W obrazie produkcyjnym tego
  kodu nie ma.

## Radio: stacje i odtwarzanie (M3b-2)

`firmware/radio/` (czysty C++, testy `test/test_radio`, `test/http/test_radio_http.py`):

- `station_list` — model i walidacja. Stacja: `id` (liczba 1…4294967294 nadawana przy
  dodaniu, nigdy ponownie używana, nie zmienia się przy edycji), `name`, `url`. Nazwa: 1–64 bajty
  UTF-8, bez znaków sterujących (C0, DEL, C1) i spacji na brzegach. URL: `http://`/`https://`,
  drukowalne ASCII, ≤ 256 znaków, host `[A-Za-z0-9.-_]` albo IPv6 w nawiasach, port 1–65535,
  bez `\`; dane logowania w URL (`użytkownik:hasło@`) są odrzucane (`url_credentials`) —
  ewentualny token może być w zapytaniu. Ten sam URL drugi raz: `409 duplicate_url`. Najwyżej
  64 stacje (`409 stations_full`). Kolejność listy ustala użytkownik (`position` w `PATCH`).
- Plik `/voxone/stations.bin` (osobny od `hardware.cfg`), format v1: nagłówek 16 B jak w
  `hardware.cfg` (`VXST`, wersja 1, rozmiar nagłówka 16, długość ładunku ≤ 21 328 B, CRC-32 nagłówka
  i ładunku), ładunek `next=<id>\n` i linie `<id>\t<url>\t<nazwa>\n` w kolejności listy.
  `station_store`: odczyt przy starcie nic nie zapisuje (brak pliku = pusta lista, `load=empty`);
  pozostałość `.tmp` jest usuwana. Pliku, którego nie da się odczytać (`load=rejected`,
  `reason` jak `crc_mismatch`/`bad_structure`/`too_large`), nic nie nadpisuje: lista jest pusta,
  a pierwsza zmiana najpierw przenosi go do `stations.rejected` (dowód), potem zapisuje nową
  listę. Każda zmiana: walidacja na kopii → plik tymczasowy → odczyt kontrolny → `rename` →
  podmiana w pamięci; błąd (`500 storage_failed`) zostawia plik i listę bez zmian, zmiana bez
  efektu (`unchanged`) nic nie zapisuje.
- `radio_player` — odtwarzanie wyłącznie zapisanych stacji (endpoint nie przyjmuje URL), przez
  kolejkę `audio_control` (jedyny właściciel strumienia):
  - `play` z `stationId`: nowa sesja (także po `error`/`idle`); ta sama stacja już zlecona lub
    żywa (`connecting`/`playing`/`retrying`/`waiting_network`) → `200 unchanged`. Jawne
    odtworzenie stacji jest wyborem: zamyka otwarty wybór;
  - `play` bez `stationId` (M4a, zdalne PLAY, UXD-059): wznawia stację odtworzoną ostatnio
    (`lastStationId`; radio LIVE: nowa sesja, UX-PLY-009); gdy od startu nic nie grało albo
    stację usunięto → `409 no_media`; wybór zostaje bez zmian;
  - `stop`: aktywny lub zlecony strumień → `202`, nic do zatrzymania → `200 unchanged`; wybór
    zostaje (późniejsze `confirm` uruchamia podświetloną stację);
  - pełna kolejka kontrolera (4) → `429 busy` z `Retry-After: 1`, nic się nie zmienia; brak
    usługi audio (`audio_none`) → `503 audio_unavailable` (listę można dalej edytować).
  Z kilku poleceń play/stop czekających w kolejce na jeden krok kontrolera stosowane jest tylko
  ostatnie (wcześniejsze liczą się jako zastosowane, nie łączą się), więc seria `play` otwiera
  najwyżej jeden strumień.
- Wybór stacji (M4a, `core/selection_session` + `radio_player`, UX-LST-001…006): stan
  podświetlenia wspólny dla API i przyszłego UI Core. **Zmiana znaczenia względem M3b-2:**
  `next`/`previous` nie zawijają i nie uruchamiają odtwarzania; tylko przesuwają wybór.
  - `next`/`previous`: zamknięty wybór otwiera się na stacji odniesienia (aktywnej, inaczej
    ostatnio odtworzonej) i od razu przesuwa o jedną pozycję (UX-PLY-002); bez stacji
    odniesienia — pierwsza pozycja w obu kierunkach. Otwarty wybór przesuwa się o jedną pozycję
    i zatrzymuje na pierwszej/ostatniej (`result: unchanged`, bez zawijania);
  - `browse`: otwiera wybór na stacji odniesienia bez przesuwania (otwarty: `unchanged`, odlicza
    czas od nowa); `select` + `stationId`: podświetla wskazaną stację (`404 station_not_found`);
  - ruch wyboru nigdy nie trafia do kolejki audio: `200`, `ticket: null`, bez nowego połączenia,
    bez zmiany sesji i metadanych (UX-LST-003);
  - `confirm`: inna stacja niż grająca → przełącza (`202` + `ticket`); dowolna stacja w STOP/
    `idle`/`error` → uruchamia (`202`); stacja żywa (gra albo łączy się) → `200 unchanged`, bez
    ponownego wczytania i nowej sesji (UX-LST-004); zamyka wybór. Bez otwartego wyboru
    `409 no_selection`; przy pełnej kolejce `429 busy` i wybór zostaje otwarty;
  - `cancel`: zamyka wybór (`cancelled`; zamknięty: `unchanged`), dźwięk bez zmian;
  - czas powrotu: wspólne „Czas powrotu” (`returnTimeoutS`, domyślnie 10 s, 0 = bez
    auto-anulowania) liczony od ostatniego zdarzenia wyboru (otwarcie, ruch, `select`,
    `browse`); po nim wybór się zamyka (`lastClose: timeout`), dźwięk bez zmian;
  - usunięcie podświetlonej stacji zamyka wybór (`list_changed`), zmiana kolejności go
    zachowuje (podświetlenie to id); inne aktywne źródło zamyka wybór (`source_changed`);
  - źródło bez listy (VoxOneBT, HA, brak): akcje wyboru → `409 unsupported_for_source`; w tym
    obrazie jedynym źródłem jest radio (pozostałe źródła w kolejnych etapach);
  - pusta lista → `409 no_stations`.
- Usunięcie stacji, która gra albo czeka w kolejce (także w stanie `error`): `409
  station_in_use` — najpierw `stop`. Zmiana URL grającej stacji nie przerywa strumienia; nowy
  adres działa od następnego `play` (odpowiedź `appliesOnNextPlay: true`). Restart: lista
  zostaje, sesje nie, nic nie startuje samo.

Kontrakt asynchroniczny: `202 accepted` znaczy „przyjęte do kolejki” (`ticket` = numer
polecenia), nie „gra”. Wynik czyta się z `GET /api/v2/audio`: polecenie jest zastosowane, gdy
`requests.applied ≥ ticket`; wtedy `state` (`connecting`→`playing`, `retrying`, `error` …) i
`radio.stationId` mówią, co faktycznie robi usługa audio. Żądanie HTTP nie czeka na połączenie
ze stacją.

Odpowiedzi akcji wyboru (`next`, `previous`, `browse`, `select`, `cancel`): `200`, `result`
(`moved`/`unchanged`/`cancelled`), `action`, `ticket: null`, `station` (podświetlona, `null`
po zamknięciu), `selection{…}`, `status`. `play`/`stop`/`confirm`: jak dotąd `result`
(`accepted`/`unchanged`), `ticket`, `station`, plus `selection{…}`. `volume`/`mute`: `202`
`accepted` + `ticket` albo `200 unchanged` (`ticket: null`), `level{…}`.

Odpowiedzi: `GET`/`POST`/`PATCH`/`DELETE` stacji zwracają listę (`id`, `name`, `url`, `hls`,
`count`, `limits{maxStations,nameMaxBytes,urlMaxBytes}`, `load{status,reason}`,
`activeStationId`, `playback`); zapisy dodatkowo `result` (`created`/`changed`/`unchanged`/
`deleted`), `id`, `appliesOnNextPlay` i listę w `list`. `playback`: `result`, `action`,
`ticket` (`null` przy `unchanged`), `station{id,name}`, `status` (`/api/v2/audio`). Błędy
walidacji: `400 invalid_request` (brak/nadmiarowe pola, zły typ: `select` wymaga `stationId`,
`volume` liczby całkowitej `volume`, `mute` wartości logicznej `muted`), `invalid_action`,
`invalid_name`, `invalid_url`, `url_credentials`, `invalid_position`, `invalid_volume`;
`404 station_not_found` (także id spoza zakresu); błędne id w ścieżce (`0`, zera wiodące,
nie-cyfry, > 4294967295) to `404 not_found` przed uwierzytelnieniem.

Prywatność: URL (mogą zawierać tokeny) zwraca tylko `GET /api/v2/stations` i odpowiedzi zapisów
administratora; publiczne `GET /api/v2/audio` podaje tylko id i nazwę zapisanej stacji. Logi:
`RADIO station action=<add|update|delete> id=N result=… [count=N]`, `RADIO playback action=…
station=N result=… ticket=N` (wybór: `RADIO playback action=next result=moved selection=N|closed`,
poziom: `RADIO playback action=volume result=changed ticket=N`), `RADIO selection closed
reason=<confirmed|cancelled|timeout|list_changed|source_changed>`, `SETTINGS write keys=… result=…
[field=…] ticket=N` — bez nazw i URL; silnik loguje jak dotąd tylko
`scheme://host[:port]`. Start: `RADIO stations load=… reason=… count=N max=64 playback=ready|off`;
`AUDIOSTAT` zawiera `station=<id>` i `req=<applied>/<accepted>`.

## Wyszukiwarka stacji (M4d)

`firmware/search/` (czysty C++, testy `test/test_search`, `test/http/test_search_http.py`,
`test/py/test_search_tls_policy.py`, `test/web/search_chromium.test.mjs`; połączenie TLS tylko
w `search_esp.cpp`). Katalog Radio Browser przez proxy w urządzeniu (WWW-100…106, UXD-052/053).
Wyszukiwarka jest tylko w panelu WWW, menu lokalne jej nie ma (UXD-035).

### Źródło i TLS (W-03, WWW-102)

- Wyłącznie HTTPS na stałą listę luster (`search_client.cpp`, `kMirrors`), po kolei:
  `de1.api.radio-browser.info`, `fi1.api.radio-browser.info`, `at1.api.radio-browser.info`, port
  443. Klient nie przekazuje hosta, URL ani ścieżki: urządzenie samo buduje
  `/json/stations/search?name=<q>&limit=20&hidebroken=true&order=clickcount&reverse=true[&countrycode=CC]`.
  Wyszukiwanie nie łączy się z hostami z wyników (to robi dopiero silnik audio po „Odtwórz”).
- Kotwice zaufania wbudowane w obraz (`search/ca_roots.h`): ISRG Root X1 (RSA 4096, do 2035)
  i ISRG Root X2 (ECDSA P-384, do 2040), z odciskami SHA-256 w pliku, ok. 2,7 KB PEM. Łańcuch
  katalogu (pomiar 2026-12-26): certyfikat `*.radio-browser.info` ← Let's Encrypt YR1/YR2 ← ISRG
  Root YR (krzyżowo podpisany przez X1). Inny CA niż X1/X2 = błąd TLS. Zmiana CA katalogu
  wymaga nowego obrazu.
- Weryfikacja: `esp_tls` z `cacert_buf`, SNI i sprawdzaniem nazwy (`skip_common_name=false`),
  potem drugie, jawne `mbedtls_x509_crt_verify` łańcucha z tą samą nazwą i z kontrolą dat
  (mbedTLS w SDK nie zna czasu, więc daty `notBefore`/`notAfter` sprawdza VoxOne). Każdy błąd
  (nieznany CA, zła nazwa, certyfikat wygasły/jeszcze nieważny) = `tls` na tym lustrze, potem
  następne lustro z tą samą weryfikacją. Nie ma `setInsecure`, trybu bez weryfikacji ani
  przejścia na HTTP (pilnuje tego `test_search_tls_policy.py`).
- Czas: SNTP (`pool.ntp.org`, `time.cloudflare.com`, `time.google.com`) startuje po pierwszym
  połączeniu Wi-Fi (`TIME sntp=started`, po pierwszej synchronizacji `TIME sntp=synced`). Zegar
  przed 2026-12-01 blokuje wyszukiwanie: worker czeka na czas najwyżej 3 s, potem
  `time_unavailable` (`503`), bez próby połączenia. RTC ESP32 liczy dalej przez restart
  programowy, więc po resecie zegar bywa ważny jeszcze przed SNTP (wartość z wcześniejszej
  synchronizacji): `TIME valid=1 source=rtc|sntp` mówi, skąd była pierwsza ważna wartość; SNTP
  i tak ją potem poprawia. Po zaniku zasilania zegar startuje od 1970 i czeka na SNTP.
- Pamięć: przed każdą próbą TLS sprawdzana jest sterta wewnętrzna (wolne ≥ 48 KiB, największy
  blok ≥ 20 KiB); za mało → `no_memory` (`503 insufficient_memory`), bez połączenia. Bufory
  mbedTLS 16 KiB we/wy (konfiguracja SDK).
- Czasy i limity: połączenie + handshake ≤ 4 s, jedna próba ≤ 6 s, całe wyszukiwanie ≤ 12 s
  (kolejne lustro tylko, gdy zostało ≥ 1 s), odczyt w krokach 250 ms; nagłówki ≤ 4 KiB, treść
  ≤ 64 KiB (więcej = `too_large`, bez parsowania). Odpowiedź tylko `200`, `identity`
  (`Content-Length`, `chunked` albo do zamknięcia); inne kodowanie, zły nagłówek, ucięta treść
  = `bad_response`, kod inny niż 200 = `http_status`. Żądanie: `GET`, `Host`, `User-Agent:
  VoxOne/<wersja>`, `Accept: application/json`, `Accept-Encoding: identity`, `Connection: close`.
- Worker: zadanie FreeRTOS (stos 10 240 B, rdzeń 1, priorytet 1) tworzone przy starcie
  wyszukiwania i usuwane po nim. Pętla serwera HTTP i audio nie czekają na katalog.

### Endpoint

`GET /api/v2/stations/search` — tylko zalogowany administrator (cookie sesji; `401` bez
sesji, `503 setup_required` przed utworzeniem konta), bez CSRF (GET nic nie zapisuje). Brak
trasy (`404`) w obrazie bez usługi wyszukiwania.

- `?q=<tekst>[&country=CC]` — start. `q`: 1–80 bajtów UTF-8 po normalizacji (tabulator =
  spacja, spacje zwinięte i obcięte), bez znaków sterujących; `country`: dwie litery (wielkość
  bez znaczenia), brak = wszystkie kraje; tylko parametry `q`, `country`, `id`, każdy raz, surowe
  zapytanie ≤ 512 B. Błąd → `400 invalid_query` z `reason` `missing`/`empty`/`too_long`/
  `bad_utf8`/`bad_country`/`bad_syntax`.
  - nic nie trwa → nowe wyszukiwanie (nowe `id`), `202` z `state: running`;
  - to samo zapytanie już trwa → jego `id` (`202`), bez drugiego żądania do katalogu;
  - inne zapytanie trwa → `429 search_busy`; mniej niż 1 s od poprzedniego startu →
    `429 search_rate_limited`; oba z `Retry-After`.
- `?id=<n>` — odczyt: `202` (`running`, `pollMs: 400`), `200` (`done`) albo błąd katalogu
  z nagłówkiem `X-Search-Id`; nieznane, zastąpione albo wygasłe `id` → `404 search_not_found`.

Błędy katalogu (`reason` = szczegół z workera): `502 upstream_tls` (`tls`), `503
time_unavailable`, `503 insufficient_memory` (`no_memory`), `502 upstream_too_large`
(`too_large`), `502 upstream_bad_response` (`bad_response`, `http_status`), `504
upstream_timeout` (`timeout`), `503 upstream_unavailable` (`dns`, `connect`: żadne lustro nie
odpowiada). Przy kilku błędach luster liczy się najpoważniejszy: `tls` > `time_unavailable` >
`no_memory` > `too_large` > `bad_response`/`http_status` > `timeout` > `dns`/`connect`.

Odpowiedź: `search{id, state (running|done|failed), query, country (null = wszystkie),
elapsedMs, mirror (de1|fi1|at1|null), attempts, error, count}`, `limits{maxResults: 20,
queryMaxBytes: 80}`, `pollMs` (tylko `running`), `results[]`: `index`, `name`, `url`, `uuid`,
`country`, `countryCode`, `codec`, `bitrate`, `hls`, `tags` (brak = `null`), `stationId`
(zapisana stacja z tym samym URL, liczone przy każdym odczycie; `null` = niezapisana). Najwyżej
20 wyników, bez paginacji.

Mapowanie i sanityzacja (`results.cpp`, WWW-104): URL = `url_resolved`, inaczej `url`, przez ten
sam walidator co stacje (`radio::checkUrl`: http/https, bez danych logowania, ≤ 256 znaków);
nazwa przez `radio::checkName` po oczyszczeniu tekstu (znaki sterujące → spacja, znaki
zerowej szerokości i sterujące kierunkiem pisma usunięte, spacje zwinięte, cięcie do 64 B na
granicy znaku UTF-8); kraj/kodek/tagi tak samo czyszczone i przycinane. Pomijane: `lastcheckok`
= 0, zły URL lub nazwa, adresy lokalne i prywatne (`localhost`, `.local`/`.lan`/`.home.arpa`/
`.internal`, IPv4 prywatne/loopback/link-local/CGNAT/multicast i ich zapisy liczbowe, IPv6
`::1`/`fc00::/7`/`fe80::/10`/`::ffff:…`), duplikaty URL. JSON z błędnym UTF-8, zbyt głęboki lub
nie tablica = `bad_response`. Pusta tablica = `200`, `count: 0`.

### Odsłuch i dodanie (W-07, WWW-105)

Wynik wskazuje się tokenem `{"searchId": n, "result": i}` (indeks z `results`). API nie
przyjmuje URL z wyszukiwania: urządzenie bierze swoją kopię zwalidowanego wyniku, a silnik audio
sprawdza ją ponownie (`checkUrl`).

- `POST /api/v2/playback` `{"action":"play","searchId":n,"result":i}` (sesja + CSRF):
  - wynik zapisany (URL jak w „Moich stacjach”) → odtwarza tę stację jak `play` z jej
    `stationId` (stałe ID, „GRA” na liście, bez duplikatu);
  - wynik niezapisany → **stacja tymczasowa**: bieżące radio z nazwą wyniku, `station: null`,
    `temporary: {name}`; nazwa i URL tylko w RAM (nigdy `stations.bin` ani `user.cfg`);
  - odpowiedzi jak `play` (`202` + `ticket`, `200 unchanged` dla tego samego, żywego wyniku,
    `429 busy`, `503 audio_unavailable`); token: `409 search_running`, `404 result_not_found`,
    `404 search_not_found`.
- `POST /api/v2/stations` `{"searchId":n,"result":i}` („Dodaj”, sesja + CSRF): ten sam zapis co
  ręczne dodanie (walidacja, `409 duplicate_url`, `409 stations_full` przy 64, zapis atomowy
  z CRC) → `201` z nowym stałym `id`. Gdy właśnie gra ta stacja tymczasowa (ten sam URL, także
  przy ręcznym dodaniu tego URL), staje się zapisaną stacją bez restartu strumienia
  (`temporaryAdopted: true`; od tej chwili `stationId`/`lastStationId` = nowe id). Grająca
  wcześniej zapisana stacja nie jest usuwana ani zmieniana.

Stan w `GET /api/v2/audio` i w sekcji WS `audio`: `radio{stationId, stationName, temporary}` —
dla stacji tymczasowej `stationId: null`, `stationName` = nazwa wyniku, `temporary: true`
(nigdy URL); `resumable` (czy `play` bez stacji ma cel). `lastStationId` i `activeStationId`
podają tylko zapisane id: stacja tymczasowa nie tworzy fałszywego `lastStationId`. Wyniki
wyszukiwania nie trafiają do publicznego `GET /api/v2/audio` ani do WebSocket.

Cykl życia:
- nowe wyszukiwanie zastępuje poprzednie: stare tokeny → `404 search_not_found`; grająca
  stacja tymczasowa gra dalej (ma własną kopię), a PLAY po STOP dalej ją wznawia;
- odsłuch innego wyniku albo `play` zapisanej stacji zastępuje stację tymczasową (poprzednia
  znika z RAM); STOP jej nie usuwa: `play` bez stacji (zdalne PLAY) wznawia ją (`resumable:
  true`), a nie stację graną przed nią — STOP nigdy nie wraca do poprzedniej stacji;
- wyniki żyją w RAM do następnego wyszukiwania, restartu albo 10 min od ich nadejścia, potem
  `404 search_not_found`; nic nie jest zapisywane do pliku, przeglądarka też nie trzyma cache;
- dodanie odtwarzanego wyniku: patrz `temporaryAdopted` wyżej;
- wybór stacji (`next`/`previous`/`browse`) przy stacji tymczasowej zaczyna od pierwszej
  zapisanej stacji (tymczasowa nie jest na liście); jej czas powrotu działa jak dotąd;
- restart (i zimny start): stacja tymczasowa i wyniki znikają, `lastStationId: null`,
  `resumable: false`, nic nie startuje samo. SOFT_STANDBY nie istnieje jeszcze w GEN2; gdy
  powstanie, po standby wraca co najwyżej zapisana stacja, nigdy tymczasowy URL (nie ma go
  w `user.cfg`).

### Konsola i logi

Bez treści zapytania, nazw i URL wyników:
- start: `SEARCH service=ready mirrors=3 roots=isrg_x1,isrg_x2 stack=10240 clock_wait_ms=3000
  tls_heap_min=…`;
- `SEARCH start id=N q_bytes=N country=CC|ALL`, `SEARCH start result=busy|too_soon`;
- po każdym wyszukiwaniu trzy linie (każda < 255 znaków — limit linii konsoli):
  `SEARCH done id=N result=ok|<błąd> mirror=… ms=N attempts=de1:ok:N[,…] bytes=N`,
  `SEARCH parse id=N records=N kept=N broken=N invalid=N local=N duplicate=N overflow=N`,
  `SEARCH cost id=N override=0|1 stack=10240 stack_free=… heap_before=… heap_free_min=…
  tls_heap_max=… handshake_ms_max=… verify_ms_max=… tls_last=<untrusted|name_mismatch|cert_expired|…|->`
  (wartości `*_max`/`heap_free_min`/`tls_last` od startu);
- `TIME sntp=started servers=3`, `TIME sntp=synced uptime_ms=N`, `TIME valid=1 source=rtc|sntp uptime_ms=N`;
- `RADIO playback action=play_result search=N index=N station=<id|temporary> result=…`,
  `RADIO station action=add_result id=N result=changed count=N [adopted=1]`.

Stanowisko (tylko `voxone-bench`, `VOXONE_BENCH_PROVISIONING=1`; w obrazie kontrolnym brak):
`VXSEARCH1 status` (`SEARCHSTAT clock=valid|unset sntp=<liczba synchronizacji> epoch=… …`), `VXSEARCH1 mirror <ipv4>:<port> <nazwa>` (jedno lustro
testowe pod podanym adresem z weryfikacją tej nazwy — do testów negatywnych TLS; ten sam
łańcuch CA, bez wyłączania weryfikacji), `VXSEARCH1 mirror default`, `VXSEARCH1 clock <epoch>`
(ustawia zegar, np. wygasły certyfikat), `VXSEARCH1 clock sync` (ponowne SNTP).

## Ustawienia użytkownika i poziom (M4a)

`firmware/config/user_settings` (model, plik), `firmware/audio/level_control` (stan i jedyne
mapowanie poziomu), testy `test/test_levels`, `test/test_selection`, `test/http/test_levels_http.py`.
Jedno źródło prawdy dla ustawień zmienianych przez użytkownika (UX_CONTRACT §11, §12,
UX-INP-001), oddzielone od `hardware.cfg`; WWW, API i przyszłe menu/enkoder/WebSocket/HA widzą
tę samą wartość (UXD-036). Żadne z nich nie wymaga restartu (`restartRequired: false`).

| Klucz API (plik) | Zakres | Domyślnie | Znaczenie |
|---|---|---|---|
| `maxVolume` (`max_volume`) | 1–100 | 75 | jedna nastawa „Maksymalna głośność” (wyjście lokalne: sufit skali) / „Poziom LINE” (LINE: stały poziom), UX-LVL-007 |
| `startupMode` (`startup_mode`) | `fixed`, `last` | `fixed` | głośność po starcie (UX-LVL-003) |
| `startupVolume` (`startup_volume`) | 0–100 | 25 | wartość `fixed` w skali użytkownika; to nie jest bieżąca głośność |
| `lastVolume` (`last_volume`) | 0–100 | 25 | tylko odczyt: ostatnia niewyciszona głośność dla `last` (zapisuje ją `level_control`) |
| `outputMode` (`output_mode`) | `local`, `line` | `local` | tryb wyjścia (UX-LVL-005, UX-LVL-009) |
| `encoderMode` (`encoder_mode`) | `volume`, `navigation` | `volume` | trwały wybór; w LINE efektywnie `navigation` bez zmiany wyboru; trzeciego trybu nie ma |
| `returnTimeoutS` (`return_timeout_s`) | 0–120 | 10 | „Czas powrotu”, 0 = bez auto-powrotu (UX-TMO-001); wybór stacji, GŁOŚNOŚĆ, ŹRÓDŁA i MENU |
| `brightness` (`brightness`) | 5–100 | 100 | jasność podświetlenia panelu w % (M5b) |
| `scrollSpeed` (`scroll_speed`) | 10–120 | 40 | prędkość przewijania środka w px/s (M5b) |
| `scrollPauseDs` (`scroll_pause_ds`) | 0–100 | 15 | pauza przewijania w dziesiątych sekundy (M5b) |

Plik `/voxone/user.cfg`, format v2 (od 2.0.7; v1 bez trzech kluczy ekranu jest nadal czytany, a
brakujące klucze dostają wartości domyślne): nagłówek 16 B jak w `hardware.cfg` (`VXUS`, wersja 2,
rozmiar nagłówka 16, długość ładunku ≤ 256 B, CRC-32 nagłówka i ładunku), ładunek
`klucz=wartość\n` — każdy klucz z tabeli dokładnie raz (przy odczycie dowolna kolejność, zapis
w stałej), liczby dziesiętnie bez zer wiodących, tryby po identyfikatorze. Odczyt przy starcie
nic nie zapisuje: brak pliku = wartości domyślne (`load=defaults`, plik nie powstaje); pozostałość
`.tmp` jest usuwana; plik, którego nie da się odczytać (`load=rejected` z `reason` jak
`crc_mismatch`, `bad_structure`, `unsupported_version`, `too_large`; albo `read_failed`), zostaje
nietknięty, a w pamięci są bezpieczne wartości domyślne (wyjście lokalne). Pierwszy jawny zapis
(`PATCH`) przenosi go do `user.cfg.rejected` (dowód), potem zapisuje nowy; automatyczny zapis
`lastVolume` nigdy nie zastępuje odrzuconego pliku. Każda zmiana: walidacja całego żądania →
plik tymczasowy → odczyt kontrolny → `rename` → podmiana w pamięci; błąd (`500 storage_failed`,
`503 storage_unavailable`) zostawia plik, wartości i poziom bez zmian; zmiana bez efektu nic nie
zapisuje. Factory reset usuwa plik razem z kopią `.rejected`.

Stan w RAM (nigdy w pliku): bieżąca głośność użytkownika 0–100 i MUTE.
- Start, restart, zanik zasilania (i przyszłe wybudzenie): głośność = `startupVolume` (`fixed`)
  albo `lastVolume` (`last`), MUTE wyłączony, brak autoodtwarzania (UX-LVL-008, UXD-039).
- MUTE (`{"action":"mute","muted":true}`) wycisza bez zmiany zapamiętanej głośności; `volume`
  w MUTE zmienia zapamiętaną wartość, MUTE zostaje (UX-VOL-002).
- `last`: głośność zapisywana z debounce 2 s po ostatniej zmianie (ścieżka `loop()` co 100 ms)
  i przy standby (SOFT_STANDBY), nigdy na każdy krok; MUTE jej nie nadpisuje.
  Przełączenie na `last` zapisuje bieżącą głośność w tym samym zapisie.
- LINE: `volume` i `mute` → `409 unsupported_in_output_mode`, nic się nie zmienia; lokalna
  głośność jest zachowana na powrót. Wejście w LINE kończy MUTE; powrót do `local` przywraca
  zapamiętaną głośność bez MUTE. Zmiana trybu idzie przez kontrolowane przejściowe wyciszenie:
  poziom 0, po 300 ms poziom docelowy (`level.transition: true` w tym czasie); biblioteka
  dodatkowo rampuje każdą zmianę wzmocnienia, więc nie ma skoku ponad poziom docelowy.

Mapowanie (jedno miejsce: `audio::outputLevel`), poziom wyjścia w procentach skali biblioteki
(ESP32-audioI2S, 100 kroków głośności 1:1, jej krzywa i rampa wzmocnienia bez zmian):
- `local`, bez MUTE: `round(volume × maxVolume / 100)`, zaokrąglenie połówek w górę
  (`(v·m + 50) / 100` w liczbach całkowitych), więc 0 ≤ wyjście ≤ `maxVolume`, `volume` 100 =
  dokładnie `maxVolume`, a funkcja jest monotoniczna (np. 25 % z 75 = 19, 55 % z 75 = 41);
- `local` + MUTE: 0; `line`: `maxVolume` niezależnie od lokalnej głośności.
Obniżenie `maxVolume` od razu obniża wyjście (UX-LVL-004). Limit obowiązuje każde wejście:
API/WWW (`playback`), konsolę stanowiska (`VXAUDIO1 volume` też w skali użytkownika) i przyszłe
enkoder, WebSocket i HA, bo wszystkie przechodzą przez `level_control`. Korekty `ovol` nie ma
(UXD-060).

Kontroler audio przyjmuje poziom w osobnym rejestrze „ostatnia wartość” obok kolejki play/stop:
nigdy `busy`, z numerem `ticket` jak inne polecenia; kilka zmian przed jednym krokiem daje jedną
zmianę w silniku, a wszystkie ich numery liczą się jako zastosowane.

`GET /api/v2/audio` (M4a): `volume` = poziom faktycznie ustawiony w usłudze audio (migawka),
`level{outputMode, volume (skala użytkownika), muted, maxVolume, output (poziom żądany przez
mapowanie), volumeAdjustable, muteAvailable, encoderMode, encoderModeEffective, transition}`,
`activeSource` (`radio`), `lastStationId` (cel `play` bez stacji, `null` po zimnym starcie),
`selection{open, source, stationId, stationName, index, count, timeoutS, leftMs, opened,
lastClose}` — tylko id i nazwy, nigdy URL. `GET /api/v2/settings`: `format{magic:"VXUS",
version:2}`, `load{status,reason}`, `revision`, `settings{…}` (jak tabela), `default{…}`,
`effective{maxVolumeLabel ("Maksymalna głośność"|"Poziom LINE"), volumeAdjustable,
muteAvailable, encoderMode, startupVolumeActive}`, `limits{maxVolume,startupVolume,
returnTimeoutS: {min,max}}`, `restartRequired`, `writable`, `writableKeys`. `PATCH`: tylko klucze
z `writableKeys` (`lastVolume` i inne → `400 invalid_request`), typy: liczby całkowite dla
`maxVolume`/`startupVolume`/`returnTimeoutS`, tekst dla trybów; wartość spoza zakresu albo
nieznany tryb → `400 invalid_value` z `field`; całe żądanie albo nic.

Konsola: przy starcie `SETTINGS load=… reason=… max_volume=… startup=… startup_volume=…
last_volume=… output_mode=… encoder=… return_timeout_s=… volume=… output_level=…`; co 10 s
`LEVELSTAT mode=… volume=… muted=… max=… output=… last_pending=… last_saves=…
last_save_failures=… settings_writes=…`, a `AUDIOSTAT` ma dodatkowo `level=` (zastosowany)
i `level_target=`. `VXAUDIO1 volume <0-100>` działa w skali użytkownika; w LINE odpowiada
`AUDIO result=error code=unsupported_in_output_mode`.

### Rewizja, SOFT_STANDBY i wejścia lokalne (M5b)

- **Rewizja ustawień:** `GET /api/v2/settings` zwraca `revision` (liczba ≥ 1 w RAM, rośnie przy
  każdej skutecznej zmianie, nie przy automatycznym zapisie `lastVolume`; po restarcie liczy od
  1). `PATCH` może podać `revision` jako warunek: inna wartość niż bieżąca → `409 conflict`
  i nic się nie zmienia. Bez `revision` zapis jest bezwarunkowy (zgodność). Sam `revision` bez
  kluczy → `400 invalid_request` („Brak ustawienia do zmiany”). Panel WWW wysyła rewizję z chwili
  odczytu i przy 409 prosi o ponowne sprawdzenie. Lokalne MENU zapisuje przez to samo wywołanie
  z rewizją z chwili wejścia w edycję.
- **SOFT_STANDBY:** `POST /api/v2/playback {"action":"standby"}` → `200 {result:"changed"|
  "unchanged"}` (`503 standby_unavailable`, gdy usługa nie działa). Wejście: rampa do 0,
  zapamiętanie głośności (`last`), po 350 ms stop radia, GOODBYE 1,2 s, panel i podświetlenie
  wyłączone. Sieć, HTTP i WS działają. `GET`, `PATCH` ustawień i `volume` nie wybudzają.
  Wybudzenie: POWER‑KLIK (bez autoodtwarzania) albo przyjęte `play` / `play_result` / `confirm`
  (odtwarza). Po wybudzeniu MUTE wyłączony, głośność według reguły startu. `GET /api/v2/system`:
  `power{state:"on"|"standby", cause:"none"|"button"|"api"|"play"}`.
- **Wejście lokalne:** `PUT /api/v2/config/hardware` przyjmuje dokładnie jeden z kluczy
  `audio_out` albo `input` (`ec11`, `buttons3`, `input_none` — identyfikatory katalogu); `writableKeys: ["audio_out","input"]`,
  zmiana działa po restarcie. Katalog: `ec11`, `buttons3`, `soft_standby` są `supported`.
- **Konsola:** przy starcie `INPUT service=… kind=… active=… probe_a=… probe_b=… probe_key=…
  power_released=… reverse=0|1 pins=… sample_ms=1` (`probe_*` = `high|low|open`, od 2.0.8); na każde zdarzenie `INPUT event=… age_ms=…
  screen=<z>><do> handled=0|1 service=…` (bez UI: `INPUT event=… headless=…`); co 10 s
  `INPUTSTAT kind= active= events= invalid= masked= dropped= injected= power=`; zmiany stanu
  `POWER state=standby cause=…` / `POWER state=on`, `POWER audio=stop result=…`,
  `PANEL power=off backlight=0` / `PANEL power=on`. Tylko bench: `VXIN1 <skrypt>|stat|pins|probe|watch MS`
  (`probe` — odczyt każdej linii z pull‑down / pull‑up / bez podciągania; `watch MS` — surowe
  zbocza A/B/KEY/POWER przez 100…120000 ms niezależnie od `active`: `INPUT watch_done …`
  i `INPUT edges <ms>:<linia><poziom> …`; gesty `rotl|rotr N`, `fastl|fastr N`, `click`, `double`, `long`, `pclick`, `pdouble`, `plong`,
  `hold MS`, `a|b|k|p MS`) — poziomy linii wstrzykiwane do tego samego silnika wejść.

## Źródła i VoxOneBT (M4f)

Jeden mechanizm wyboru źródła (`core/source_manager`) obsługuje urządzenie (UI Core, ekran
ŹRÓDŁA), panel WWW i API. Kolejność Radio internetowe → VoxOneBT (dalej HA, DLNA, SD), bez
zawijania. VoxOneBT jest na liście tylko wtedy, gdy płyta ma złącze modułu i moduł został
rozpoznany jako zgodny (albo jest aktywnym źródłem) — bez pozycji zastępczej (UX-SRC-005).
Połączenie telefonu nigdy nie przełącza źródła (UX-SRC-006); tylko jawny wybór. Rozłączenie
telefonu lub utrata modułu zostawia VoxOneBT wybrane (trasa PCM się zamyka).

**Moduł.** VoxOneBT (ESP32, A2DP Sink, repo `pimowo/VoxOneBT` ≥ 0.7.0) łączy się z MAIN przez
UART protokołu 2 (921600 8N1, L0: RX15/TX16) i wysyła PCM jako master I2S (L0: BCLK1, WS2,
DIN17 → I2S1 RX slave). `bt/bt_link` (czysty C++, testy hosta) składa linie z twardym limitem
256 B, odrzuca linie z bajtami sterującymi, zbyt długie i niedokończone po 200 ms, liczy każde
odrzucenie i niczego nie blokuje. Obecność nie zależy od poziomów linii: moduł jest obecny dopiero
po pełnej migawce `STATUS_BEGIN … PROTO 2 … STATUS_END`. Sondowanie `GET_STATUS` co 500 ms przez
4 s, potem co 5 s; rozpoznany moduł dostaje `PING`, 6 s ciszy = `lost`. Zgodny = `PROTO 2`
z `CAPS PCM_UNITY_1 VOL_SESSION_1`; MAIN wysyła wtedy `PCM_UNITY 1` i uznaje moduł za gotowy
dopiero, gdy migawka potwierdzi `PCM_UNITY 1`. Moduł 0.6.x (bez `PCM_UNITY_1`) jest `incompatible`
i nie jest oferowany. Nazwa modułu, nazwa domyślna (zawierają sufiks MAC) i nazwa telefonu
(`DEVICE`) nie są zapisywane ani publikowane.

**Jedna warstwa głośności.** Z `PCM_UNITY 1` moduł wysyła PCM bez skalowania Absolute Volume
telefonu; jedynym tłumieniem jest `level_control` + Gain biblioteki (ta sama krzywa co radio).
Suwak telefonu (`VOL_PEER` bieżącej sesji) zmienia głośność MAIN tylko przy aktywnym VoxOneBT
i wyjściu lokalnym; zmiany MAIN idą do telefonu (`SET_VOLUME_SESSION`, najwyżej co 150 ms, bez
echa). W LINE telefon dostaje 127 i nie zmienia poziomu; MUTE i „Maksymalna głośność” działają
jak dla radia.

**Tor PCM (P13).** `audio/bt_rx_esp` odbiera I2S1 RX (DMA 6×480 ramek, pierścień 8192 ramek
w PSRAM) wyłącznie w `AudioTask` biblioteki przez słaby hak `audio_external_pcm()` łatki P13:
próbki idą do `SamplesBuff` → `playChunk()` (VU, EQ, Gain, I2S0 TX) — jeden właściciel DAC,
jedno VU. `audio/pcm_feed` trzyma poziom kolejki wokół 40 ms za pierścieniem DMA (pominięcie
albo powtórzenie jednej ramki najwyżej co 480 ramek: różnica kwarców), po przerwie ≥ 60 ms
(PAUSE w telefonie) startuje od nowa z pełnym zapasem i nie liczy tego jako niedoboru I2S.
Trasa otwiera się tylko przy aktywnym VoxOneBT, gotowym module, połączonym telefonie i
częstotliwości 16–48 kHz; każda zmiana (44,1 ↔ 48 kHz, nowe połączenie) zamyka starą trasę
z opróżnieniem kolejki (pierścień DMA ≤ 80 ms dogrywa się, potem zera). Radio → VoxOneBT: radio zatrzymuje się od razu (zapamiętany zamiar
grania). VoxOneBT → radio: trasa zamyka się, a radio wznawia ostatnią stację (nowe połączenie
LIVE) dopiero po potwierdzeniu opróżnienia przez `AudioTask` (najwyżej 300 ms) i tylko, jeśli
grało przed przełączeniem. Obraz bez złącza lub bez modułu zachowuje się jak przed P13.

**Sterowanie.** Przy aktywnym VoxOneBT `POST /api/v2/playback` `play` / `pause` (`stop` = PAUSE)
idą do telefonu przez AVRCP (`200` `{"result":"accepted","source":"bluetooth"}`; stan wraca
z telefonu); `next`/`previous`/`browse`/`select`/`confirm`/`cancel` oraz `play` ze stacją →
`409 unsupported_for_source`. SOFT_STANDBY przy VoxOneBT wysyła PAUSE.

`GET /api/v2/sources` (publiczny, jak `/api/v2/audio`):

```json
{"api":"voxone.v2","active":"bluetooth","switching":false,"writable":true,
 "available":[{"id":"radio","name":"Radio internetowe","active":false},
              {"id":"bluetooth","name":"VoxOneBT","active":true}],
 "bluetooth":{"state":"playing","present":true,"compatible":true,"pcmUnity":true,"firmware":"0.7.0",
   "protocol":2,"connected":true,"playing":true,"sampleRate":44100,"codec":null,"bitrate":null,
   "artist":"…","title":"…","album":null,"metaSeq":7,"volumeSession":true,
   "route":{"on":true,"applied":true,"sampleRate":44100},
   "link":{"lines":…,"badLines":0,"overlong":0,"partialDrops":0,"unknown":0,"errors":0,"statusTimeouts":0,
           "snapshots":…,"identifies":1,"reboots":0,"lost":0,"sent":…,"outDrops":0,"peerVolumes":…,"staleVolumes":0},
   "stream":{"frames":…,"starts":1,"gaps":0,"drops":…,"repeats":…,"overflowFrames":0,"rxOverflows":0,"readErrors":0}}}
```

`state`: `absent`, `probing`, `boot`, `incompatible`, `ready` (bez telefonu), `connected`,
`playing`, `paused`, `lost`. `codec` i `bitrate` są zawsze `null` (moduł ich nie podaje; bitrate
nie jest wyliczany z częstotliwości). Metadane tylko przy połączonym telefonie; nowe połączenie,
rozłączenie i restart modułu je czyszczą (`metaSeq` rośnie). `bluetooth` = `null`, gdy obraz nie
ma łącza VoxOneBT.

`PUT /api/v2/sources` `{"source":"radio"|"bluetooth"}` (sesja + CSRF) → `200`
`{"result":"changed"|"unchanged","active":…}`; `400 invalid_request`, `409 source_unavailable`,
`409 source_busy` + `Retry-After`, `503 sources_unavailable`. Zdarzenie konsoli
`SOURCE select=<id> result=<changed|unchanged|unavailable|busy>`.

Konsola: `BT service=<ready|failed|off> rx=… uart=rx15,tx16 baud=921600 i2s_rx=bclk1,ws2,din17 …`
przy starcie, `BT route=<on|off> rate=… gen=…` przy każdej zmianie trasy i co 10 s
`BTSTAT state= compatible= pcm_unity= proto= fw= source= connected= playing= rate= vol_session=
route= applied= route_rate= frames= starts= gaps= drops= repeats= ovf_frames= rx_ovf= read_err=
lines= bad= overlong= partial= unknown= err= status_timeouts= identifies= reboots= lost= sent=
out_drops= peer_vol= stale_vol= link_stack_free=` — bez MAC, nazw i metadanych.

## Źródło Home Assistant (M4g, 2.0.12)

Home Assistant jest **zwykłym źródłem** (`home_assistant`, na liście ŹRÓDŁA po VoxOneBT, zawsze
dostępne w obrazie z usługą audio). Firmware nie ma automatów, MQTT ani powrotów: wybór tylko
jawny (ekran ŹRÓDŁA, panel WWW, `PUT /api/v2/sources` `{"source":"home_assistant"}`), wybór
zatrzymuje bieżące źródło (radio zapamiętuje zamiar grania jak przy VoxOneBT; BT → HA czeka na
opróżnienie toru jak BT → radio, `switching=true`). Opuszczenie HA zatrzymuje media HA, a radio
wznawia ostatnią stację tylko, jeśli grało przed przełączeniem. Zapis, odtworzenie i powrót do
poprzedniego źródła (TTS, dzwonki) robi wyłącznie integracja VoxOneHA ≥ 2.0.0.

**Media.** `POST /api/v2/ha/media` (sesja administratora + CSRF + Origin, ciało ≤ 4096 B):

```json
{"url":"http://ha.lan:8123/api/tts_proxy/….mp3?authSig=…","title":"…","artist":"…",
 "album":"…","contentType":"audio/mpeg","length":12345}
```

- `url` wymagany, pozostałe opcjonalne (`null` = brak). Metadane idą osobnymi polami i nie są
  doklejane do URL-a.
- `url`: `http://` albo `https://` (małe litery, jak stacje; `https://` od 2.0.13, weryfikowane —
  akapit TLS), ≤ 768 B (stacje: 256 B), bez danych logowania w części autorytetu (`user@host`).
- Teksty: poprawny UTF-8 bez znaków sterujących, ≤ 128 B. `contentType` ≤ 64 drukowalnych ASCII.
- Przyjęcie → `202 {"result":"accepted","source":"home_assistant","mediaId":n,"ticket":t,
  "status":"/api/v2/sources"}`. Nowe media zastępują poprzednie (`mediaId` rośnie).

Odmowy:

| Status | Kod | Kiedy |
|---|---|---|
| `409` | `source_not_active` (`reason` = aktywne źródło) | HA nie jest aktywne; bieżący dźwięk gra dalej, źródło się nie zmienia |
| `409` | `source_busy` + `Retry-After: 1` | trwa przełączanie źródła |
| `400` | `invalid_request` | brak `url` lub zły typ albo nieznane pole |
| `400` | `url_userinfo` (`field`=`url`) | dane logowania w URL-u |
| `400` | `invalid_url` (`field`=`url`) | inny schemat, długość, znaki |
| `400` | `invalid_text` (`field` = pole) | zły tekst metadanych |

URL jest czyszczony z pamięci zaraz po przekazaniu do silnika. Nigdy nie trafia do logów, API
ani WS; publicznie nie ma nawet hosta.

**TLS (2.0.13, VOX-GEN2-27).** Media HA `https://` przechodzą tę samą weryfikację co stacje
`https://` ([Audio HTTPS](#audio-https-weryfikacja-tls-2013)): zaufany łańcuch (pakiet CA ESP-IDF),
nazwa hosta z URL-a (SNI, CN/SAN), daty ważności, brak połączenia bez ważnego zegara. Odmowa
certyfikatu → stan `error`, `error`=`tls`, `tlsError` = powód; brak czasu → `time_unavailable`.
Obiekt stanu ma `"tls":"verified"`. `http://` działa bez zmian (transport bez TLS w LAN —
akceptowana słabość). 2.0.12 odrzucało `https://` kodem `tls_unverified` (już nie występuje).

**Odtwarzanie.** Silnik gra media HA jako plik skończony (`PlayKind::Media`): naturalny koniec
strumienia → `finished`, bez ponawiania i bez „network stall”. Czekanie na sieć jest tylko przed
startem; błąd po starcie → `error`. Stan HA:
- `idle`: brak mediów albo po STOP;
- `connecting`, `playing`;
- `finished`: koniec naturalny, źródło zostaje HA;
- `error`: `error` = kod audio, np. `http_status` z `httpStatus`, `connect_failed`, `tls`
  z `tlsError`, `time_unavailable`.

`POST /api/v2/playback` przy HA:
- `stop` / `pause` zatrzymują media (`202`, bez udawanej pauzy; `pause` = STOP);
- `play`: `200 unchanged`, gdy media grają, inaczej `409 no_media` (PLAY nie odtwarza starych
  mediów ponownie);
- `next` / `previous` / `browse` / `select` / `confirm` / `cancel` oraz `play` ze stacją →
  `409 unsupported_for_source` (`reason` `home_assistant`);
- `volume` / `mute` jak dla każdego źródła; w LINE `unsupported_in_output_mode`.

SOFT_STANDBY zatrzymuje media HA (`POWER audio=stop source=home_assistant`).

**Stan.** `GET /api/v2/sources` (publiczny) i sekcja WS `sources`:

```json
"homeAssistant":{"state":"playing","error":null,"httpStatus":null,"tlsError":null,"mediaId":4,
 "title":"Dzwonek","artist":null,"album":null,"finished":3,"errors":0,"tls":"verified",
 "urlMaxBytes":768}
```

- `tlsError`: przy `state`=`error` powód odmowy TLS (`cert_untrusted`, `cert_name_mismatch`,
  `cert_expired`, `cert_not_yet_valid`, `cert_bad_date`, `time_unavailable`, `handshake`,
  `no_memory`), inaczej `null`.

- `host` (sam host URL-a, bez ścieżki i zapytania) jest tylko w kanale WS dla sesji
  administratora; panel pokazuje „z <host>”.
- `title`: tytuł z HA, a bez niego tytuł strumienia.
- `homeAssistant` = `null`, gdy obraz nie ma usługi audio (wtedy także `ha/media` → `404`).
- UI: PLAYER pokazuje „Czeka na Home Assistant” / „Łączenie…” / „Gra” / „Zakończono” /
  „Błąd: …” (UI_CORE §14).

**Konsola.**
- `HA service=<ready|off> tls=verified url_max=768` przy starcie.
- `HA media result=<accepted|invalid|busy|…> [check=…] media= ticket=` oraz
  `HA media result=source_not_active source=…` — bez URL-a, hosta i metadanych.
- Co 10 s, razem z AUDIOSTAT: `HASTAT state= error= tls= media= finished= errors= engine_finished=
  source=`.

## WebSocket: kanał stanu (M4b)

`firmware/net/ws_frame` (kodek RFC 6455), `firmware/net/ws_server` (tablica połączeń),
`firmware/api/ws_feed` (zdarzenia stanu), trasa w `api_v2`; testy `test/test_ws`,
`test/http/test_ws_http.py`, klient `test/hil/ws_client.py`. Kanał dla przyszłego WWW i
VoxOneHA (UXD-027/029/054: lokalne REST + WebSocket `local_push`, bez MQTT, ta sama sesja co
WWW, bez tokenów). **Tylko odczyt:** każda zmiana stanu dalej idzie przez REST z CSRF; komend
WebSocket nie ma.

### Połączenie

`GET /api/v2/ws` na porcie HTTP (80), `HTTP/1.1` z `Upgrade`. Żądanie:

```
GET /api/v2/ws HTTP/1.1
Host: <adres>
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Key: <16 B w base64>
Sec-WebSocket-Version: 13
Sec-WebSocket-Protocol: voxone.v2        (opcjonalnie)
Origin: http://<adres>                   (przeglądarka; klient bez Origin jest dopuszczony)
Cookie: vx_session=<id>
```

Odpowiedź `101 Switching Protocols` z `Upgrade: websocket`, `Connection: Upgrade`,
`Sec-WebSocket-Accept` i — tylko gdy klient go zaproponował — `Sec-WebSocket-Protocol: voxone.v2`.
Bez rozszerzeń (bez kompresji). Decyzje, w tej kolejności, zanim powstanie strumień:

| Warunek | Odpowiedź |
|---|---|
| metoda inna niż `GET` | `405` z `Allow: GET` |
| `Origin` różny od `http://<Host>` albo `Sec-Fetch-Site` inny niż `same-origin`/`none` | `403 origin_mismatch` |
| brak konta | `503 setup_required` (jak każda trasa administratora) |
| brak/wygasła sesja (jedynie cookie `vx_session`; hasło ani token w URL nie są przyjmowane) | `401 unauthenticated` |
| `HTTP/1.0` | `400 ws_handshake` (`reason: http_version`) |
| brak `Upgrade: websocket` lub `Connection: upgrade` | `426 upgrade_required` z `Upgrade: websocket`, `Sec-WebSocket-Version: 13` |
| `Sec-WebSocket-Version` ≠ 13 | `426 ws_version` z `Sec-WebSocket-Version: 13` |
| `Sec-WebSocket-Key` nie jest base64 z 16 B | `400 ws_handshake` (`reason: key`) |
| żądanie z ciałem | `413 payload_too_large` |
| tablica WebSocket pełna | `503 ws_limit` z `Retry-After: 5` |

Odrzucenie jest zwykłą odpowiedzią HTTP z zamknięciem połączenia (bez danych stanu). Obraz bez
usługi administratora (KDF nie przeszedł self-testu) nie ma tej trasy (`404`).

**Rozdział od HTTP.** Po `101` gniazdo przechodzi z tablicy HTTP do osobnej tablicy WebSocket
(to samo zadanie `http`, jedna pętla `select()`): nie zajmuje żadnego z 4 slotów HTTP ani
budżetu 8 gniazd HTTP. Limit WebSocket: **4 strumienie** (`kWsMaxClients`, `firmware/app/main.cpp`;
`WsLimits::maxClients`), liczone razem z zamykanymi. Budżet gniazd lwIP (16, stała
prekompilowanego Arduino-ESP32): nasłuch 1 + HTTP ≤ 8 + WebSocket ≤ 4 + strumień audio 1–2 + DNS
1 = najwyżej 16. Więcej strumieni wymaga najpierw większej puli gniazd lwIP.

### Sesja

- Strumień należy do sesji z handshake'u. Feed sprawdza ją co 100 ms (bez odświeżania) i zamyka
  strumień kodem **4001 `session_ended`**, gdy sesji już nie ma: logout tej sesji, zmiana hasła
  (wszystkie sesje), wyparcie przez 5. logowanie, bezczynność 15 min, czas absolutny 8 h.
- **Restart i factory reset nie wysyłają ramki close.** Factory reset (konsola USB) trzyma
  blokadę API aż do restartu, a restart (także zanik zasilania) kończy połączenia i sesje (RAM)
  bez FIN: stary strumień po prostu milknie (HIL L0: 30 s bez żadnej ramki i bez pingu serwera).
  Klient uznaje strumień za zerwany, gdy przez 2 × `pingS` (40 s) nie przyszła żadna ramka
  serwera; pierwsza ramka klienta wysłana do zrestartowanego urządzenia dostaje RST (L0: 0,33 s).
  Nowy handshake ze starym cookie: `401`, a po factory reset `503 setup_required`.
- **Aktywny strumień utrzymuje sesję (M4c), ale nie dłużej niż czas absolutny 8 h.** Licznik
  bezczynności 15 min odświeża każda poprawna ramka klienta: pong protokołu WebSocket
  (odpowiedź na ping serwera co 20 s; przeglądarka odsyła go sama), ping protokołu oraz
  wiadomości `ping`, `resync`, `hello`. Sam ping serwera bez odpowiedzi niczego nie przedłuża;
  ramka odrzucona (1002/1003/1007/1008/1009) też nie. Czasu absolutnego nic nie przedłuża:
  strumień dostaje 4001 najpóźniej w 100 ms po 8 h od logowania. Odświeżenie przez strumień
  przechodzi przez tę samą tablicę sesji co REST (`AuthService::keepAlive`, licznik tylko rośnie);
  sesja, której już nie ma, nie zostaje wskrzeszona — strumień od razu dostaje 4001.
  Logout, zmiana hasła, wyparcie przez limit sesji i wygaśnięcie dalej zamykają strumień
  natychmiast (≤ 100 ms).
- Klient integracji (VoxOneHA) musi: łączyć się ponownie po zerwaniu (z narastającym odstępem),
  po 4001 albo `401` przy handshake'u zalogować się od nowa, a po `503 setup_required` przestać
  próbować do czasu utworzenia konta; po każdym połączeniu zaczyna od `snapshot`u. Odpowiadanie
  na ping serwera (pong) wystarcza do utrzymania sesji do 8 h — bez okresowego REST.
- Id sesji nie pojawia się w strumieniu ani w logach (log: `session=<numer porządkowy>`).

### Wiadomości

Ramki tekstowe, JSON UTF-8. Protokół `voxone.v2`, wersja **1** (`protocol`). Każda wiadomość
serwera ma `type` i `seq`: numer kolejny w tym połączeniu, od 1, bez przerw — luka oznacza błąd
klienta (należy wysłać `resync` albo połączyć się ponownie). Każda sekcja stanu ma `rev`:
licznik zmian sekcji od startu urządzenia, wspólny dla wszystkich klientów, tylko rośnie
(po restarcie liczy od nowa).

1. `hello` (`seq` 1):

```json
{"type":"hello","seq":1,"protocol":1,"api":"voxone.v2",
 "sections":["audio","meter","level","selection","settings","config","stations","system"],
 "limits":{"maxMessage":512,"pingS":20,"idleS":60},"readOnly":true}
```

2. `snapshot` (`seq` 2): pełny stan wszystkich sekcji i ich `rev`:

```json
{"type":"snapshot","seq":2,
 "revs":{"audio":3,"meter":5,"level":2,"selection":1,"settings":1,"config":1,"stations":2,"system":4},
 "state":{"audio":{…},"meter":{…},"level":{…},"selection":{…},"settings":{…},"config":{…},
          "stations":{…},"system":{…}}}
```

3. `update`: jedna sekcja z **całą** nową treścią (nie różnica):

```json
{"type":"update","seq":17,"section":"level","rev":9,
 "data":{"outputMode":"local","volume":40,"muted":false,"maxVolume":75,"output":30,
         "volumeAdjustable":true,"muteAvailable":true,"encoderMode":"volume",
         "encoderModeEffective":"volume","transition":false,"applied":30}}
```

4. `pong`: odpowiedź na `{"type":"ping"}` klienta: `{"type":"pong","seq":18}`.

Klient może wysłać tylko: `{"type":"ping"}`, `{"type":"resync"}` (nowy `snapshot`, najwyżej raz
na 1 s; `seq` biegnie dalej) i `{"type":"hello"}` (ignorowane). Każda inna wiadomość (polecenie,
nieznany typ, dodatkowe pola, nie-JSON) zamyka połączenie kodem **1008 `read_only`**. Ramki
ping/pong protokołu WebSocket działają niezależnie od tych wiadomości. Każda z dozwolonych
wiadomości i każda ramka ping/pong klienta odświeża bezczynność sesji (sekcja „Sesja”).

Model klienta: po połączeniu zastąp cały stan `snapshot`em; potem podmieniaj sekcję z każdego
`update`. Po rozłączeniu zawsze połącz się od nowa i zacznij od nowego `snapshot`u (nie
wznawia się od numeru). `rev` pozwala odrzucić stare dane, `seq` wykryć zgubioną wiadomość.

### Sekcje

| Sekcja | Treść | Kiedy `update` |
|---|---|---|
| `audio` | `state`, `error`, `cause`, `errorClass`, `httpStatus`, `retries`, `maxRetries`, `session`, `attempts`, `recoveries`, `netStalls`, `source`, `hls`, `codec`, `sampleRate`, `channels`, `bitsPerSample`, `streamStation`, `title` (metadane ICY), `activeSource`, `stationId`, `stationName` (zapisana nazwa albo nazwa stacji tymczasowej), `temporary`, `resumable` (M4d), `lastStationId`, `requests{accepted,applied}`, `retryInMs` | każda zmiana stanu usługi audio, stacji, metadanych, liczników; sam upływ `retryInMs` nie jest zmianą (wartość aktualna w chwili zmiany) |
| `meter` | `bitrate`, `vu{left,right}` (0–255) | zmiana, najwyżej raz na 1 s |
| `level` | jak `level` w `GET /api/v2/audio` + `applied` (= `volume` z `GET /api/v2/audio`: poziom ustawiony w usłudze audio) | każda zmiana (głośność, MUTE, limit, LINE, przejście trybu, zastosowanie poziomu) |
| `selection` | jak `selection` w `GET /api/v2/audio` | otwarcie, ruch, zatwierdzenie, anulowanie, czas powrotu, zmiana listy; sam upływ `leftMs` nie jest zmianą |
| `settings` | dokument `GET /api/v2/settings` | każdy zapis ustawień (także automatyczny `lastVolume`) |
| `config` | dokument `GET /api/v2/config` (z `restartRequired`) | każdy zapis `hardware.cfg` |
| `stations` | `count`, `max`, `load`, `changes` (liczba zapisów listy od startu), `list` (`"/api/v2/stations"`) | dodanie, zmiana, usunięcie, przestawienie stacji; nazwy i URL tylko przez `GET /api/v2/stations` (sesja) |
| `system` | `firmware`, `build`, `board`, `uptimeS`, `heap{free,min}`, `network{state,rssi}` (dBm, `null` = brak) | co 10 s (czas pracy, sterta, RSSI); zmiana stanu sieci najpóźniej w tym cyklu |
| `sources` (M4f) | dokument `GET /api/v2/sources` bez liczników `bluetooth.link` i `bluetooth.stream` | zmiana źródła, listy, stanu modułu lub telefonu, metadanych (`metaSeq`), trasy PCM |

Sekcja niedostępna w obrazie (np. brak usługi audio) ma wartość `null`. W strumieniu nigdy nie
ma: URL stacji, adresu IP, MAC, id sesji, tokenu CSRF, hasła, cookie ani logów.

Źródłem są te same obiekty co REST (AudioService/Controller, `level_control`, RadioPlayer,
magazyny) — sekcje są odczytywane co 100 ms tylko wtedy, gdy jest co najmniej jeden klient,
i wysyłane wyłącznie po zmianie (bez odpytywania HTTP). `settings`/`config`/`stations` czytane
są przy zmianie licznika zapisów, kontrolnie co 5 s.

### Limity, czasy, zamknięcie

- Wiadomość klienta ≤ 512 B (także złożona z fragmentów) — większa: **1009**; nagłówek ramki
  zapowiadający więcej jest odrzucany od razu, bez alokacji. Ramki klienta muszą być maskowane,
  bez bitów RSV, z minimalnym kodowaniem długości; ramki sterujące ≤ 125 B bez fragmentacji;
  ramki binarne **1003**; zły UTF-8 **1007**; inne naruszenia **1002**.
- Wyjście na połączenie ≤ 16 KiB w kolejce. **Bez kolejki zdarzeń:** nowe `update` idą tylko,
  gdy w kolejce jest ≤ 2 KiB; do tego czasu kolejne zmiany sekcji zastępują się (klient dostaje
  najnowszą treść). Kolejka, która nie maleje przez 10 s, albo przekroczenie 16 KiB: **4003
  `slow_consumer`**.
- Serwer wysyła ping co 20 s; brak jakiejkolwiek ramki klienta (także pong) przez 60 s: **4002
  `idle_timeout`**. Handshake (wysłanie `101`) najwyżej 10 s.
- Zamknięcie: ramka close z kodem, potem serwer czyta i odrzuca dane do ramki close klienta albo
  jego FIN (najwyżej 2 s) i zamyka gniazdo — bez `shutdown()`, bez `SO_LINGER`/RST; nieprzeczytane
  dane są wcześniej odczytywane, więc lwIP wysyła FIN, nie RST (lekcja VOX-GEN2-12). Ramka close
  klienta jest odsyłana z tym samym kodem (brak kodu → 1000).
- Kody: 1000 (normalne), 1002, 1003, 1007, 1008 `read_only`, 1009, 4001 `session_ended`, 4002
  `idle_timeout`, 4003 `slow_consumer`.

### Konsola

`WS event=open id=N session=<numer> clients=K` i `WS event=close id=N code=C reason=R updates=U
clients=K`, nigdy cookie. Co 10 s (z `HTTPSTAT`, w obrazie bench także `VXNET1 httpstat`):
`WSSTAT open= open_max= max= upgrades= opened= closed= refused_full= in= out= out_bytes= pings=
proto_err= slow= idle= backlog_max= snapshots= updates= pongs= keepalives= session_closed= policy_closed=
snapshot_bytes_max= refresh_us_max= tick_us_max= cpu_us= ticks= window_ms=` (`cpu_us`: czas
feedu w ostatnim pełnym oknie `window_ms`, jeden rdzeń; `keepalives`: odświeżenia sesji przez
ramki klienta, M4c).

## Wi‑Fi i portal konfiguracji (M4e)

Opis przepływu, stanów, czasów i miejsca przechowywania danych: [gen2/WIFI.md](gen2/WIFI.md).
Obraz nie zawiera poświadczeń. Bez `wifi.cfg` urządzenie samo uruchamia AP `VoxOne-XXXX` (WPA2,
losowe hasło na TFT i konsoli USB) z portalem pod `http://192.168.4.1/`.

**Stan sieci** (`network.state` w `GET /api/v2/system` i w sekcji `system` WebSocket; od 2.0.10
zamiast `off`/`connecting`/`connected`/`failed`): `unconfigured`, `connecting`, `online`,
`retrying`, `provisioning_ap`, `failed`. Błędy (`error`): `none`, `wrong_password`, `not_found`,
`timeout`, `no_dhcp`, `connect_failed`, `config_rejected`, `storage_failed`, `ap_failed`,
`driver_failed`, `lost`. Powód AP (`reason`): `no_config`, `saved_failed`, `config_rejected`.

**Zmiana** (`change`, portal i panel): `seq` (rośnie z każdą przyjętą próbą), `kind`
(`none`/`portal`/`panel`), `state` (`idle`/`pending`/`connecting`/`succeeded`/`failed`), `error`,
`saved` (zapisano `wifi.cfg`), `rolledBack` (panel wrócił do poprzedniej sieci), `ip` (adres po
sukcesie, inaczej `null`). **Skan** (`scan`): `running`, `seq`, `ageS`, `networks[]` z `ssid`,
`rssi`, `channel`, `security` (`open`/`wep`/`personal`/`enterprise`/`unknown`), `wpa3`,
`supported` (WEP i Enterprise nieobsługiwane). Sieci ukryte i SSID nie będące tekstem są pomijane;
najwyżej 24 pozycje, po RSSI.

**Portal** (tylko `provisioning_ap`, tylko żądanie przychodzące na adres AP 192.168.4.1):

| Metoda i ścieżka | Treść |
|---|---|
| `GET /`, `/portal.css`, `/portal.mjs` | frontend portalu (`web/portal/`); każda inna ścieżka GET → `302` na `http://192.168.4.1/` |
| `GET /api/v2/onboarding` | `portal:true`, `state`, `reason`, `error`, `csrf` (token portalu tej sesji AP), `change{…}`, `scan{…}` |
| `POST /api/v2/onboarding/scan` | `202` `started`; `429 rate_limited` (co 4 s), `409 busy` |
| `POST /api/v2/onboarding/connect` | `{"ssid","password"}` (puste hasło = sieć otwarta) → `202` `{"result":"accepted","seq"}`; wynik w `change` |
| `POST /api/v2/onboarding/finish` | po sukcesie: AP znika po 2 s (`202` `closing`); bez tego po 20 s |

Kolejność kontroli portalu: `Host` różny od `192.168.4.1` → GET/HEAD `302`, reszta `403
host_mismatch`; ścieżka spoza portalu `404` (cała reszta API, panel i WebSocket są z AP
niedostępne); zła metoda `405`; POST: `Origin` inny niż `http://192.168.4.1` albo `Sec-Fetch-Site`
spoza `same-origin`/`none` `403 origin_mismatch`, brak/zły `X-CSRF-Token` `403 csrf_invalid`;
`connect` bez JSON `415`, ciało ponad 512 B (`scan`/`finish` 64 B) `413`. Po stronie sieci
domowej ścieżki portalu nie istnieją (`404`, a żądanie przyjęte tuż przed zamknięciem AP `409
not_provisioning`).

**Administrator** (zasady jak każdy zapis administratora: sesja, CSRF, Origin):
`PUT /api/v2/network/wifi` przyjmuje `ssid` (wymagane), `password` (string albo `null`; puste
= bez zmian, dozwolone tylko dla zapisanej sieci) i `open` (`true` = jawna zgoda na sieć
otwartą). Odpowiedź `202` `{"result":"accepted","seq","reconnect":true}` wychodzi przed
rozłączeniem (0,8 s); urządzenie trzyma starą sieć, aż nowa da adres, a inaczej wraca do
starej (`change.state=failed`, `rolledBack=true`, `wifi.cfg` bez zmian). Ten sam SSID i puste
hasło → `200` `unchanged`.

Błędy (portal i panel): `400 invalid_request` (pola), `400 invalid_value` z `field`
(`ssid`/`password`) i `reason` (`ssid_length`, `ssid_chars`, `password_length`,
`password_chars`), `400 password_required` (`field:"password"`; inna sieć bez hasła i bez
`open`), `409 not_provisioning` (portal poza AP), `409 not_online` (panel, gdy urządzenie nie
jest w sieci), `409 busy` (próba albo skan w toku), `429 rate_limited` + `Retry-After: 10`
(5 prób na 60 s). Żadna odpowiedź nie zawiera hasła.

Konsola USB: `NETCFG load=<ok|missing|rejected|read_failed|storage_unavailable|not_loaded> reason=<błąd
dekodowania> saved=0|1 storage=ram_driver nvs=off` (start); przejścia `NET wifi=<stan>
error=<błąd> ap=0|1 saved=0|1 uptime_ms=…` i `NET ip=…`; zdarzenia `NET ap=starting|up|down|failed
reason=… channel=… session=…`, `NET attempt start kind=<boot|reconnect|portal|panel|rollback|ap_retry|bench> n=…`,
`NET attempt result=ok|failed error=… ms=…`, `NET change kind=… state=… [error=…] [saved=…]`,
`NET scan result=… count=…`; co 10 s `NETSTAT state= error= ap= ap_reason= ap_clients=
ap_sessions= channel= saved= bench= attempt= change=<kind>/<state>/<error> change_seq= scans=
scan_count= dns_queries= dns_answered= dns_task= rssi=`. Nigdy SSID ani hasła sieci domowej.
Wyjątek celowy: `NETSETUP ap_ssid=… ap_password=… portal=http://192.168.4.1/ channel=…` (dane AP
dla użytkownika bez wyświetlacza; przy każdej nowej sesji AP i co 60 s) — pakiety HIL redagują
`ap_password`. Factory reset dopisuje do linii `RESET` pole `wifi=removed|failed`.

## Wi-Fi na stanowisku (tylko `voxone-bench`)

Build `voxone-bench` ma flagę `VOXONE_BENCH_PROVISIONING=1`
i tylko wtedy kompiluje `firmware/net/bench_provisioning` (bez flagi obiekt jest pusty —
`test/py/test_bench_provisioning_gate.py`). Od 2.0.10 obraz bench startuje jak produkcyjny
(zapisana sieć albo AP konfiguracyjny); dodatkowo po `READY` konsola USB przyjmuje jedną linię
(dane stanowiska tylko w RAM, zamyka AP, nie zapisuje `wifi.cfg`, `bench=true` w stanie):

```
VXWIFI1 <SSID w hex> <hasło w hex>\n
```

Hex usuwa niejednoznaczność spacji i znaków specjalnych; SSID 1–32 bajty (UTF-8 dozwolone),
hasło puste (sieć otwarta), 8–63 znaki ASCII drukowalne albo 64 cyfry hex (PSK). Urządzenie
nie robi echa i odpowiada wyłącznie `PROV result=ok wifi=starting` albo `PROV result=error
code=<kod>`. Poświadczenia trafiają tylko do RAM (menedżer Wi‑Fi i sterownik z `WIFI_STORAGE_RAM`,
`nvs_enable=0`), bufory konsoli są zerowane po każdej linii, jedna próba na uruchomienie; po
restarcie obowiązuje znowu `wifi.cfg` (albo AP). Po połączeniu: `NET ip=…`; serwer HTTP startuje raz, przy pierwszym `online` albo AP: `NET http=listening port=80 task_stack=…` (od 2.0.10 bez adresu w tej linii).

Stroną hosta jest `scripts/bench_secret.py`: czyta `/data/voxone/secrets/bench_wifi.env`
(właściciel, katalog 0700, plik 0600; linie `VOXONE_BENCH_WIFI_SSID=` i
`VOXONE_BENCH_WIFI_PASSWORD=`, wartość dosłownie, bez powłoki) i buduje linię w buforze, który
proces testowy zeruje po wysłaniu. Test HIL API/WWW: `test/hil/test_l0_http.py`
(`VOXONE_L0_URL`).

## Audio (M3a, M3b-1, M3b-2)

Usługa audio startuje, gdy efektywny `audio_out` = `pcm5102a` (mechanizm `svc.audio_i2s`,
domyślny dla `voxone-bench`); `audio_none` = brak usługi (`AUDIO service=off`,
`services.audio_out = absent`).

Biblioteka ESP32-audioI2S 4.0.1 + P0–P14 jest materializowana przy buildzie przez
`scripts/audio_lib.py` (`audio_patchset.py apply` do `.pio/audioi2s`, ponowne użycie tylko przy
zgodnym hashu drzewa z locka; bez pobierania z sieci). P10 zamienia komunikaty biblioteki o
nieobsługiwanym `Content-Type` (HTML i nieznane typy; INFO/WARN) na `LOGE "unsupported content
type"` widoczny przy `CORE_DEBUG_LEVEL=1` ([rejestr](../third_party/UPSTREAM-AUDIO.md)). P12
wypełnia cały pierścień DMA I2S po starcie źródła i po każdym opróżnieniu kolejki (wcześniej
biblioteka zostawiała zapas 0–3 buforów, przez co opóźnienia `AudioTask` dawały przerwy); koszt:
do ok. 80 ms większego opóźnienia wyjścia raz przy starcie. P13 (M4f) dodaje wejście zewnętrznego
PCM (VoxOneBT) do tego samego toru `playChunk()` — opis w sekcji „Źródła i VoxOneBT”. P14
(2.0.13) usuwa `setInsecure()`: każde połączenie `https://` biblioteki jest weryfikowane
([Audio HTTPS](#audio-https-weryfikacja-tls-2013)).
`firmware/audio/`:

- `audio_engine` — czysta maszyna stanów z wstrzykiwanym zegarem:
  `idle → connecting → playing`, błędy do `retrying`, `waiting_network` albo `error`.
  Klasy błędów (`errorClass`):
  - `permanent`, bez ponowień: `bad_url`, `http_status` 4xx (bez 408/429; np. 400/401/403/404/410),
    `unsupported_content` (np. `text/html`), `unsupported` (kodek/kontener), `tls` (2.0.13:
    odrzucony certyfikat, powód w `tls`);
  - `transient`, z backoffem: `connect_failed` (DNS/TCP, odmowa, błąd protokołu TLS `tls`=
    `handshake`/`no_memory`), `timeout` (brak pierwszych
    ramek PCM w 15 s albo timeout nagłówka biblioteki), `http_status` 5xx/408/429,
    `stream_ended` (zamknięcie/przedwczesny koniec), `stalled`, `time_unavailable` (2.0.13:
    `https://` przed ustawieniem zegara — ponowienie po synchronizacji SNTP);
  - `network` (`no_network`): czekanie w `waiting_network` bez zużywania prób; po powrocie sieci
    i 1 s stabilności automatyczne wznowienie tej samej sesji.
  Backoff jak w GEN1: 1/2/5/10/15/30 s, dalej 30 s; maks. 10 ponowień na sesję, potem
  `error=retries_exhausted` z `cause` i ręczne `play`. Licznik i backoff zerują się po 15 s
  stabilnego grania. `stop` anuluje zaplanowaną próbę i czekanie na sieć; nowe `play`
  (także w `retrying`/`error`) zaczyna nową sesję (`session`+1, liczniki od zera).
  Watchdog postępu: źródłem postępu są zdekodowane ramki PCM (cisza też je daje; VU nie jest
  używane). Brak nowych ramek przez 10 s (strumień zwykły) albo 20 s (HLS, URL `*.m3u8`) =
  `stalled`; przy braku sieci zamiast tego `waiting_network`. Wyjątek po świeżej utracie Wi‑Fi
  (M3b-2, pomiar na L0): otwarte połączenie TCP nie dostarcza już danych po powrocie Wi‑Fi
  (także po zrzucie 2 s), bufor tylko się opróżnia. Dla strumienia zwykłego (nie HLS), gdy w
  trakcie `playing` sieć zniknęła, wróciła i jest stabilna od 1 s, a od 2 s nie ma nowych ramek
  PCM, silnik od razu łączy się ponownie (zdarzenie `event=network_stall`, licznik `netStalls`,
  bez zużycia próby, jak po `waiting_network`). Działa tylko po rzeczywistej utracie sieci w tym
  połączeniu i przez 120 s od jej powrotu; HLS zachowuje limit 20 s. Biblioteka ma własne odzyskiwanie:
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
  mutexem. M3b-2: każde przyjęte polecenie dostaje kolejny `ticket`, migawka podaje
  `requestsAccepted`/`requestsApplied` i `sourceTag` (id stacji zastosowanego `play`); z
  kilku play/stop czekających na ten sam krok stosowany jest tylko ostatni. Silnik i biblioteka są dotykane tylko z jednego zadania, więc nie ma równoległych
  strumieni ani callbacków starej sesji (adapter przed `connect` zamyka źródło i dostarcza jego
  zaległe zdarzenia).
- `audioi2s_backend` — jedyne miejsce z obiektem `Audio`; I²S0 BCLK5/LRCK6/DOUT4 (PCM5102A),
  AudioTask biblioteki 10 240 B na rdzeniu 0, VU z biblioteki, głośność 0–100; callbacki
  tylko kopiują dane pod spinlockiem, tekst błędów biblioteki jest redagowany.
- `audio_service` — zadanie `audioCtl` (12 KiB od M3b-3, rdzeń 1) wywołuje `Audio::loop()` i
  `Controller::step()` (tick co 50 ms).

Sterowanie (tylko `voxone-bench`, flaga `VOXONE_BENCH_AUDIO_CONTROL=1`, wymaga konsoli
provisioningu; bez flagi `bench_audio_commands` kompiluje się do pustego obiektu —
`test/py/test_bench_audio_gate.py`). Przez HTTP steruje się wyłącznie zapisanymi stacjami po
zalogowaniu (`POST /api/v2/playback`, sekcja „Radio”); strumień uruchomiony z konsoli nie ma
`radio.stationId`, ale `stop` z API go zatrzymuje. Linie konsoli USB:

```
VXAUDIO1 play <http(s)://…>   VXAUDIO1 stop   VXAUDIO1 volume <0-100>   VXAUDIO1 status
VXNET1 drop <ms>              (1–600000: rozłącz Wi-Fi i wstrzymaj ponowne łączenie)
VXFAULT1 stations-corrupt     (test HIL: przekłamuje 1 bajt CRC w stations.bin; efekt po restarcie)
VXFAULT1 wifi-badpsk          (test HIL M4e: zapisuje wifi.cfg z jednym znakiem hasła zmienionym;
                               poprawny format i CRC; efekt po restarcie: 3 próby, awaryjny AP)
```

Odpowiedzi: `AUDIO result=ok cmd=…` (dla `play` tylko `source=<origin>`), `AUDIO result=error
code=<bad_format|bad_url|bad_volume|busy|unsupported_in_output_mode>` (głośność w skali
użytkownika przez `level_control`, sekcja „Ustawienia użytkownika i poziom”) albo linia stanu `AUDIO state=… error=… cause=…
class=… http=… retries=n/max retry_in_ms=… session=… attempts=… recoveries=… net_stalls=… hls=… …
lib_reconnects=… tls=… station=… title=…`.
`VXFAULT1` (tylko obraz bench, tylko konsola USB): `FAULT result=ok cmd=stations-corrupt
applies_after_restart=1` albo `FAULT result=error code=<bad_format|busy|storage_unavailable|missing|
read_failed|write_failed>`; po restarcie lista jest odrzucona (`RADIO stations load=rejected`),
a pierwszy zapis przez API przenosi plik do `stations.rejected`. `wifi-badpsk`: `FAULT result=ok
cmd=wifi-badpsk applies_after_restart=1` albo `FAULT result=error code=<busy|storage_unavailable|
missing|open_network|write_failed>`; bieżące połączenie się nie zmienia.
`VXNET1`: `NET result=ok cmd=drop ms=…` albo `NET result=error
code=<bad_format|bad_duration|not_connected>`; przejścia stanu Wi-Fi: `NET wifi=<stan>
error=… ap=… saved=… uptime_ms=…` (sekcja „Wi‑Fi i portal konfiguracji”). Zdarzenia: `AUDIO event=…`; okresowo `AUDIOSTAT …` (stan, klasa, sesja, próby,
VU, zapas stosów, `ctl_tick_gap_max_ms` — najdłuższa przerwa między publikacjami migawki
audio w ostatnim okresie, czyli czas blokującego wywołania biblioteki w `audioCtl`; liczniki
wyjścia I2S od startu: `i2s_underrun_buf` — bufory DMA wysłane bez nowych danych w trakcie
odtwarzania źródła, `i2s_underrun_gaps` — liczba takich przerw, `i2s_start_buf`/`i2s_start_gaps` — ich część w
pierwszych 3 s źródła (rozruch), `i2s_switch_buf`/`i2s_switch_gaps` (od 2.0.12) — zamierzona cisza przy zmianie źródła, STOP, zmianie trasy i pauzie BT: pierwsza przerwa po każdym rozbrojeniu licznika (do 3 s po następnym PCM, także ogon PCM starego źródła po rozbrojeniu) liczona jest tylko tutaj, nie w `i2s_underrun_*` — te liczą już wyłącznie rzeczywiste przerwy DMA; sam pomiar, bez zmiany dźwięku, `i2s_ovf` — wszystkie takie
bufory, także na biegu jałowym i po końcu źródła, `i2s_buf_frames` — ramek na bufor, `rate=`
— częstotliwość próbkowania, `i2s_write_waits` (od 2.0.13) — komunikaty biblioteki „Writing timeout”
o czekaniu zapisu I2S na wolny bufor DMA (poniżej ~25,6 kHz jeden bufor trwa dłużej niż stały limit
10 ms zapisu): to przeciwciśnienie przy pełnym DMA, nie błąd źródła ani sieci; sygnał z przerwania I2S przez łatkę P11, niedobór w ramkach =
`i2s_underrun_buf × i2s_buf_frames`) i `STATUS … cpu0=… cpu1=… fps=…` (obciążenie rdzeni z czasu zadań IDLE,
liczba klatek na sekundę wzoru testowego). Brak autoodtwarzania po starcie.

### Audio HTTPS: weryfikacja TLS (2.0.13)

VOX-GEN2-27. Do 2.0.12 biblioteka na Arduino 3.x wywoływała w konstruktorze `Audio`
`clientsecure.setInsecure()` (P0 zachowało wybór z 4.0.1), więc każdy strumień, playlista,
segment HLS, zapytanie Range i TTS `https://` szedł z `MBEDTLS_SSL_VERIFY_NONE`. Od 2.0.13:

- **Jedno miejsce.** Łatka P14 ([rejestr](../third_party/UPSTREAM-AUDIO.md)): jedyny klient TLS
  biblioteki (`AudioTlsClient`) jest uzbrajany przed każdym połączeniem (`arm()`: bez trybu
  insecure, pakiet CA, wyzerowany błąd — `stop()` Arduino kasuje cały kontekst, więc samo
  `setCACertBundle()` działałoby tylko przy pierwszym połączeniu) i wszystkie połączenia idą
  przez `Audio::clientConnect()`. Polityka jest w `firmware/audio/audio_tls_esp` (haki P14) i
  `firmware/net/tls_policy` (klasy, daty; wspólne z wyszukiwarką). Radio, HLS, media HA i
  przyszłe DLNA przez tę bibliotekę używają tego samego kodu.
- **CA.** Pełny pakiet CA ESP-IDF 5.5.2 wbudowany w obraz (`esp_crt_bundle_attach`,
  `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL`, lista Mozilla z IDF; ok. 69 KB we flashu,
  certyfikat główny parsowany na czas weryfikacji). Odtwarzalny: wersja IDF przypięta przez
  platformę pioarduino 55.03.37. Bez przypiętych certyfikatów stacji. `authmode` musi być
  `REQUIRED`, inaczej połączenie jest odrzucane (fail closed).
- **Nazwa hosta.** Host z URL-a trafia do `mbedtls_ssl_set_hostname` (SNI + sprawdzenie CN/SAN).
- **Daty.** mbedTLS tego SDK nie ma `MBEDTLS_HAVE_TIME_DATE`. Callback weryfikacji (po werdykcie
  pakietu CA) sprawdza `notBefore`/`notAfter` każdego certyfikatu przesłanego przez serwer
  (liść i pośrednie) względem zegara. Certyfikat główny z pakietu nie jest sprawdzany co do dat.
- **Zegar.** Bez wiarygodnego zegara (≥ 2026-12-01, SNTP albo RTC po restarcie) nie ma połączenia
  `https://`: błąd `time_unavailable` (klasa `transient`, ponowienia z backoffem; po
  synchronizacji SNTP kolejna próba łączy się normalnie). Media HA: `time_unavailable` kończy
  media błędem (bez ponawiania, jak każdy błąd mediów).
- **Błędy.** `GET /api/v2/audio` i sekcja WS `audio` mają pole `tls`: `none`, `cert_untrusted`
  (self-signed, nieznany CA, zły podpis), `cert_name_mismatch`, `cert_expired`,
  `cert_not_yet_valid`, `cert_bad_date`, `time_unavailable`, `handshake`, `no_memory`.
  Odmowa certyfikatu → `error=tls` (`permanent`); `handshake`/`no_memory` → `connect_failed`
  (`transient`). Kolejność przy kilku wadach: daty, nazwa, zaufanie. Panel i TFT pokazują powód
  („certyfikat odrzucony”, „brak czasu (TLS)”). Nigdy URL, host ani treść certyfikatu.
- **HTTP** bez zmian: stacje `http://` grają jak dotąd (transport bez TLS = jawna słabość; HTTPS
  nie jest wymuszany).
- **Konsola.** Przy każdym połączeniu TLS: `AUDIOTLS connect result=<ok|refused|failed>
  reason=<tls> code=<mbedTLS> certs=<n> ms=<czas DNS+TCP+handshake> heap_free=<B>`; co 10 s
  `AUDIOTLS stat attempts= ok= refused= failed= certs= handshake_ms_last= handshake_ms_max=
  session_heap_max= heap_free_min= last= untrusted= name= expired= not_yet_valid=
  time_unavailable= handshake= no_memory= clock=`. Start: `AUDIO service=… lib=…+P0-P14
  tls=ca_bundle,host,dates,clock …`.

Coredump: tablica partycji nie ma partycji `coredump`, więc zrzut paniki (stosy zadań, w tym
bufory Wi-Fi) nie trafia do flasha; log paniki na konsoli pozostaje.
