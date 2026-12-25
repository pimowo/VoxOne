# GEN2 — konfiguracja sprzętu, katalog możliwości, API v2

Dotyczy GEN2 na gałęzi `main` (od M2b; wersja w `VERSION`, pole `firmware` w `GET /api/v2/system`). Treść katalogu nie jest tu powtarzana — jedynym źródłem jest
`firmware/config/catalog.cpp`. Bieżący stan dla płyty zwraca `GET /api/v2/catalog`.

## Magazyn

- Partycja `voxone` (data/littlefs, 0xC10000, 3,8 MiB) z `partitions/voxone_16MB.csv`.
  Montowana jako LittleFS przez `firmware/storage/data_partition.cpp`.
- Formatowanie następuje tylko wtedy, gdy partycja jest pusta (wymazana, 0xFF).
  Partycja z danymi, której nie da się zamontować, zostaje nietknięta (`mount_failed`).
- Pliki GEN2 leżą w katalogu `/voxone`. NVS nie jest używane, NVS GEN1 nie jest czytane.
- Ochrona danych (M3b-3): dane GEN2 (konto jako PBKDF2, `hardware.cfg`, stacje z URL, które
  mogą zawierać tokeny) **nie są szyfrowane**; flash nie ma szyfrowania. Usunięcie lub zmiana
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
sekcja „Radio”). Lista stacji (z URL) jest dostępna tylko dla zalogowanego administratora.
Brak OTA, restartu i zapisu innych kluczy przez sieć.

| Metoda i ścieżka | Dostęp | Treść |
|---|---|---|
| `GET /api/v2/catalog` | publiczny | kategorie, pozycje ze stanem dostępności i powodem, `capabilities` |
| `GET /api/v2/config` | publiczny | `format`, `load`, `stored`, `effective`, `default`, `issues`, `restartRequired`, `services`, `writable` (czy obraz ma API zapisu), `writableKeys` (`["audio_out"]`); nigdy poświadczenia |
| `GET /api/v2/system` | publiczny | produkt, firmware, build, płyta, chip, pamięć, magazyn, stan sieci (bez sekretów) |
| `GET /api/v2/audio` | publiczny | stan usługi audio (jak w M3b-1) + `radio{stationId,stationName}` i `requests{accepted,applied}` (M3b-2); bez URL; tylko gdy usługa audio wystartowała |
| `GET /api/v2/auth/session` | publiczny | `account` (`setup_required`/`ready`/`corrupt`/`storage_unavailable`), `authenticated`, `csrfToken` (tylko zalogowany, inaczej `null`), `idleLeftS`, `ageLeftS`, `idleTimeoutS`, `maxAgeS`, `setup{available,validS,channel}`, `passwordPolicy{minChars,maxBytes}`; nigdy id sesji |
| `POST /api/v2/auth/setup` | kod z wyświetlacza | `{"setupCode","password"}` → konto + sesja (jak login) |
| `POST /api/v2/auth/login` | — | `{"password"}` → `Set-Cookie` + dokument sesji z `csrfToken` |
| `POST /api/v2/auth/logout` | sesja + CSRF | unieważnia bieżącą sesję, czyści cookie |
| `POST /api/v2/auth/password` | sesja + CSRF | `{"currentPassword","newPassword"}` → unieważnia wszystkie sesje, czyści cookie |
| `PUT`/`PATCH /api/v2/config/hardware` | sesja + CSRF | `{"audio_out":"pcm5102a"|"audio_none"}` (identyfikator z katalogu, tylko dostępny); odpowiedź `result` (`changed`/`unchanged`), `changed`, `restartRequired`, `config` (pełny dokument `GET /api/v2/config`); zapis atomowy z CRC tylko przy zmianie; urządzenie nie restartuje się samo |
| `GET /api/v2/stations` | sesja | lista stacji z URL, limity, `load`, `activeStationId`, `playback` (sekcja „Radio”) |
| `POST /api/v2/stations` | sesja + CSRF | `{"name","url"}` → `201`, nowa lista |
| `PATCH /api/v2/stations/{id}` | sesja + CSRF | dowolny podzbiór `{"name","url","position"}` → `200` `changed`/`unchanged` |
| `DELETE /api/v2/stations/{id}` | sesja + CSRF | `200`; `409 station_in_use`, gdy stacja gra lub czeka w kolejce |
| `POST /api/v2/playback` | sesja + CSRF | `{"action":"play","stationId":N}`, `next`, `previous`, `stop`, `{"action":"volume","volume":0-100}` → `202 accepted` + `ticket` albo `200 unchanged` |
| `GET /`, `/app.mjs`, `/view.mjs`, `/auth.mjs`, `/app.css` | publiczny | strona „Sprzęt” z panelem administratora (pliki z `web/`) |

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
`too_long`, `invalid_utf8`, `control_char`). GET nigdy nie zmienia stanu.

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
  potem restart (`RESET result=ok account=removed config=removed stations=removed data=erased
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
  przy braku miejsca usuwana jest najdawniej używana. Logout usuwa bieżącą, zmiana hasła i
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
    czekającymi i zamykanymi); dalsze połączenia zostają w kolejce `listen` tylko do zwolnienia
    gniazda, które ograniczają limity czasu poniżej.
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
    (`fin1`+`fin2`+`lastack`), `cw`, `syn`, `tw` (TIME_WAIT) i `pcb_max`.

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
  - `play` istniejącej stacji: nowa sesja (także po `error`/`idle`); ta sama stacja już
    zlecona lub żywa (`connecting`/`playing`/`retrying`/`waiting_network`) → `200 unchanged`;
  - `next`/`previous` według kolejności listy z zawinięciem (ostatnia → pierwsza i odwrotnie);
    punkt odniesienia to ostatnio zlecona stacja, a gdy jej już nie ma — stacja aktywnego
    strumienia, inaczej `next` zaczyna od pierwszej, `previous` od ostatniej; pusta lista
    `409 no_stations`; jedna stacja grająca → `unchanged`;
  - `stop`: aktywny lub zlecony strumień → `202`, nic do zatrzymania → `200 unchanged`;
  - `volume` 0–100 (liczba całkowita), stosowana przez silnik; głośność nie jest zapisywana
    (po starcie 25 %);
  - pełna kolejka kontrolera (4) → `429 busy` z `Retry-After: 1`, nic się nie zmienia; brak
    usługi audio (`audio_none`) → `503 audio_unavailable` (listę można dalej edytować).
  Z kilku poleceń play/stop czekających w kolejce na jeden krok kontrolera stosowane jest tylko
  ostatnie (wcześniejsze liczą się jako zastosowane, nie łączą się), więc seria `next` otwiera
  najwyżej jeden strumień.
- Usunięcie stacji, która gra albo czeka w kolejce (także w stanie `error`): `409
  station_in_use` — najpierw `stop`. Zmiana URL grającej stacji nie przerywa strumienia; nowy
  adres działa od następnego `play` (odpowiedź `appliesOnNextPlay: true`). Restart: lista
  zostaje, sesje nie, nic nie startuje samo.

Kontrakt asynchroniczny: `202 accepted` znaczy „przyjęte do kolejki” (`ticket` = numer
polecenia), nie „gra”. Wynik czyta się z `GET /api/v2/audio`: polecenie jest zastosowane, gdy
`requests.applied ≥ ticket`; wtedy `state` (`connecting`→`playing`, `retrying`, `error` …) i
`radio.stationId` mówią, co faktycznie robi usługa audio. Żądanie HTTP nie czeka na połączenie
ze stacją.

Odpowiedzi: `GET`/`POST`/`PATCH`/`DELETE` stacji zwracają listę (`id`, `name`, `url`, `hls`,
`count`, `limits{maxStations,nameMaxBytes,urlMaxBytes}`, `load{status,reason}`,
`activeStationId`, `playback`); zapisy dodatkowo `result` (`created`/`changed`/`unchanged`/
`deleted`), `id`, `appliesOnNextPlay` i listę w `list`. `playback`: `result`, `action`,
`ticket` (`null` przy `unchanged`), `station{id,name}`, `status` (`/api/v2/audio`). Błędy
walidacji: `400 invalid_request` (brak/nadmiarowe pola, zły typ), `invalid_action`,
`invalid_name`, `invalid_url`, `url_credentials`, `invalid_position`, `invalid_volume`;
`404 station_not_found` (także id spoza zakresu); błędne id w ścieżce (`0`, zera wiodące,
nie-cyfry, > 4294967295) to `404 not_found` przed uwierzytelnieniem.

Prywatność: URL (mogą zawierać tokeny) zwraca tylko `GET /api/v2/stations` i odpowiedzi zapisów
administratora; publiczne `GET /api/v2/audio` podaje tylko id i nazwę zapisanej stacji. Logi:
`RADIO station action=<add|update|delete> id=N result=… [count=N]`, `RADIO playback action=…
station=N result=… ticket=N` — bez nazw i URL; silnik loguje jak dotąd tylko
`scheme://host[:port]`. Start: `RADIO stations load=… reason=… count=N max=64 playback=ready|off`;
`AUDIOSTAT` zawiera `station=<id>` i `req=<applied>/<accepted>`.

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
restarcie Wi-Fi jest wyłączone. Po połączeniu: `NET http=listening ip=… port=80 task_stack=…`.

Stroną hosta jest `scripts/bench_secret.py`: czyta `/data/voxone/secrets/bench_wifi.env`
(właściciel, katalog 0700, plik 0600; linie `VOXONE_BENCH_WIFI_SSID=` i
`VOXONE_BENCH_WIFI_PASSWORD=`, wartość dosłownie, bez powłoki) i buduje linię w buforze, który
proces testowy zeruje po wysłaniu. Test HIL API/WWW: `test/hil/test_l0_http.py`
(`VOXONE_L0_URL`).

## Audio (M3a, M3b-1, M3b-2)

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
```

Odpowiedzi: `AUDIO result=ok cmd=…` (dla `play` tylko `source=<origin>`), `AUDIO result=error
code=<bad_format|bad_url|bad_volume|busy>` albo linia stanu `AUDIO state=… error=… cause=…
class=… http=… retries=n/max retry_in_ms=… session=… attempts=… recoveries=… net_stalls=… hls=… …
lib_reconnects=…`.
`VXFAULT1` (tylko obraz bench, tylko konsola USB): `FAULT result=ok cmd=stations-corrupt
applies_after_restart=1` albo `FAULT result=error code=<bad_format|busy|storage_unavailable|missing|
read_failed|write_failed>`; po restarcie lista jest odrzucona (`RADIO stations load=rejected`),
a pierwszy zapis przez API przenosi plik do `stations.rejected`.
`VXNET1`: `NET result=ok cmd=drop ms=…` albo `NET result=error
code=<bad_format|bad_duration|not_connected>`; przejścia stanu Wi-Fi: `NET wifi=<stan>
uptime_ms=…`. Zdarzenia: `AUDIO event=…`; okresowo `AUDIOSTAT …` (stan, klasa, sesja, próby,
VU, zapas stosów, `ctl_tick_gap_max_ms` — najdłuższa przerwa między publikacjami migawki
audio w ostatnim okresie, czyli czas blokującego wywołania biblioteki w `audioCtl`) i `STATUS … cpu0=… cpu1=… fps=…` (obciążenie rdzeni z czasu zadań IDLE,
liczba klatek na sekundę wzoru testowego). Brak autoodtwarzania po starcie.

Coredump: tablica partycji nie ma partycji `coredump`, więc zrzut paniki (stosy zadań, w tym
bufory Wi-Fi) nie trafia do flasha; log paniki na konsoli pozostaje.
