# Testy GEN2

Kanoniczny rejestr testów to [`manifest.json`](manifest.json). Każdy plik w `test/` jest w nim
zapisany jako test (z kategorią `area` i bramą `gate`) albo jako plik pomocniczy (`support`).
Bramę uruchamia:

```sh
python3 -I scripts/gen2_tests.py [--log-dir DIR] [--json OUT]
```

Runner:
- przerywa pracę, gdy znajdzie plik testowy spoza manifestu albo wpis bez pliku;
- uruchamia suite'y Unity we wszystkich ABI z `abis`, czyli `native` (char ze znakiem) i
  `native-uchar` (`-funsigned-char`, jak na xtensa), zawsze z ASan i UBSan;
- testy HTTP, Node i Chromium wykonuje na serwerze hosta `support/host_api_server.cpp`, który
  używa routera API i zasobów WWW z firmware, w obu ABI;
- pomija test wyłącznie z jawnym `skip` i powodem w manifeście albo przy braku narzędzia (Node,
  Chromium); każde pominięcie pojawia się w podsumowaniu jako `SKIP` z przyczyną.

Testy z bramą `hil` działają na L0. Testy `test/device/*` buduje się poleceniem
`pio test -e voxone-bench --without-uploading --without-testing`, wgrywa przez mostek HIL, a
wynik odczytuje z konsoli USB (`DEVTEST result=…`). `test/hil/test_l0_http.py` sprawdza API v2
i stronę na prawdziwym L0 po Wi-Fi (`VOXONE_L0_URL`; L0 z `voxone-bench` dostaje poświadczenia
przez konsolę USB do RAM, patrz [GEN2_API.md](../docs/GEN2_API.md)); Chromium uruchamia się
wtedy przez `test/web/test_page_chromium.py` z `VOXONE_API_BASE` ustawionym na adres L0.

M2c (konto administratora): `test_auth` (KDF wobec wektorów RFC 7914 i Python `hashlib`,
format poświadczenia, konto przy awariach zapisu, sesje, limiter, kod setup, `AuthService` z
fałszywym zegarem), `test_http` (parser nagłówka, czytnik JSON, kolejność decyzji routera),
`http/test_auth_http.py` (wszystkie kody, ciała odrzucane bez czytania, wolni klienci, cookie,
restart), `js/auth.test.mjs` i `web/auth_flow_chromium.test.mjs` (pełny przepływ w Chromium przez
DevTools; Runner uruchamia testy Chromium `.mjs` przez `node --test`). Serwer hosta zapisuje kod
setup w `<data>/display_setup_code` (zastępstwo wyświetlacza; ścieżka w `VOXONE_DATA_DIR`).
Na L0 procedurę auth wykonuje `test/hil/l0_auth_flow.py`, importowany przez orkiestrator HIL,
który trzyma hasła i kod setup wyłącznie w pamięci.

M3b-2 (stacje i odtwarzanie): `test_radio` (walidacja nazw/URL, limity, id, CRUD, kolejność,
format `VXST`/CRC/uszkodzone pliki, magazyn z awariami zapisu, odtwarzacz na prawdziwym
`Controller` + silniku z fałszywym backendem: brzegi kolejki, seria poleceń = jeden strumień,
wątki, macierz auth/CSRF/origin dla nowych tras), `http/test_radio_http.py` (przepływ przez
gniazda z symulowanym backendem audio w serwerze hosta, wynik odczytywany z `GET /api/v2/audio`,
nieautoryzowane zapisy bez skutków, restart, uszkodzony plik, brak URL w logach i publicznym JSON).
`test_audio` sprawdza też szybkie ponowne połączenie po świeżej utracie Wi‑Fi (`network_stall`:
tylko strumień zwykły, tylko po rzeczywistej utracie sieci, okno 120 s, HLS bez zmian). Na L0
procedurę stacji i odtwarzania wykonuje `test/hil/l0_radio_flow.py` (orkiestrator HIL trzyma
sesję i CSRF w pamięci; uszkodzenie pliku na L0 robi laboratoryjna linia `VXFAULT1
stations-corrupt` obrazu bench).
M4a (ustawienia użytkownika, poziom, LINE, wybór stacji): `test_levels` (format `VXUS`/CRC,
uszkodzony plik zachowany, mapowanie i zaokrąglenie, limit, MUTE, LINE, debounce `last`, rejestr
poziomu w kontrolerze), `test_selection` (czysta `SelectionSession`, wybór w odtwarzaczu, kontrakt
API: brak połączeń przy ruchu, `confirm`, `no_media`, `unsupported_for_source`,
`unsupported_in_output_mode`, `PATCH /api/v2/settings`), `http/test_levels_http.py` (trwałość
i restart, wybór bez połączeń, źródło `--source bluetooth`, uszkodzony `user.cfg`). Na L0 procedurę
wykonuje `test/hil/l0_levels_flow.py`.
M3b-3: `py/test_l0_radio_eval.py` sprawdza ocenę startu stacji używaną przez HIL
(`evaluate_start`: osobno osiągnięcie `playing`, stałość stanu, postęp ramek, najdłuższa przerwa
bez postępu, „zamrożona” migawka, pierwotna reguła M3b-2 co 0,5 s) — nieudany krok HIL zawsze
mówi, które podkryterium zawiodło.

G2-HTTP (VOX-GEN2-12): `http/test_http_connections.py` sprawdza cykl życia połączeń serwera na
prawdziwych gniazdach hosta:
- keep-alive z poprawnymi `Content-Length`/`Connection`/`Keep-Alive`, `HTTP/1.0` i
  `Connection: close`, pipelining;
- cisza po bezczynności, limit żądań na połączenie, zamykanie po błędach i nieprzeczytanym ciele;
- sloty, kolejka i `503` z `Retry-After`, przejęcie bezczynnego keep-alive;
- wolni klienci obok pollerów 10 Hz;
- sesja i CSRF na współdzielonym połączeniu (sesja idzie za cookie, nie za połączeniem).

Klienci obciążenia są w `hil/http_load.py` (wspólni dla testu hosta i HIL), a
`hil/http_browser_poll.mjs` to Chromium odpytujący stronę urządzenia w HIL.

M4b (VOX-GEN2-14, WebSocket stanu `GET /api/v2/ws`): `test_ws` — kodek RFC 6455 (wektory RFC,
dowolny podział strumienia, maskowanie, fragmentacja, limity bez alokacji z długości klienta,
złe opkody/RSV/UTF-8/close, losowe śmieci), tablica połączeń na parach gniazd (bajty po
handshake'u, ping/pong, close, limit, idle, wolny odbiorca 4003, zniknięcie klienta), model
zdarzeń feedu na sztucznym zegarze (hello/snapshot, `seq`/`rev`, brak zdarzeń bez zmian,
koalescencja dla wolnego klienta, rytm `meter`/`system`, sesje 4001 także przy zegarze żądania
nowszym niż zegar pętli, tylko odczyt 1008, nic nie jest budowane bez klientów) i decyzje
routera przy handshake'u. `http/test_ws_http.py` — całość na gniazdach hosta: 401/403/426/400/503,
zdarzenia po każdej zmianie zgodne z REST, resync i restart, logout/zmiana hasła/bezczynność
sesji (od M4c: pongi utrzymują sesję do absolutnego wieku), 4 strumienie bez zajmowania slotów HTTP przy pollerach 10 Hz, wolny czytelnik, złe ramki,
skan sekretów i URL w strumieniu i logu. Klient `hil/ws_client.py` (wspólny dla hosta i HIL,
także `client_ws` w konwencji `http_load.run_clients`). Na L0 procedurę wykonuje
`test/hil/l0_ws_flow.py` (handshake, zdarzenia z opóźnieniem REST→update, złe ramki, obciążenie
4 strumieniami obok pollerów HTTP i radia, sesje, stabilność).

M4c (VOX-GEN2-15, panel WWW v1): `test_ws` — pong/ping klienta odświeża tylko bezczynność sesji
(seria pongów > 15 min trzyma sesję, cisza ją kończy, pong po 8 h nie ratuje, logout zamyka
strumień). `js/panel.test.mjs` — czyste moduły panelu bez DOM: reduktor `seq`/`rev` (duplikat,
luka → resync), klient WS na sztucznych zegarach (backoff, martwe łącze, 4001, offline), modele
LINE/MUTE/wyboru, formularze (PATCH tylko zmienionych pól, konflikt z innym oknem), błędy,
REST/CSRF oraz skan źródeł pod niebezpieczne wywołania DOM i zewnętrzne zasoby.
`web/panel_chromium.test.mjs` — panel na serwerze hosta przez DevTools (`web/cdp.mjs`): stacje
(walidacja, duplikat, wrogi tekst, kolejność, edycja, usuwanie z 409), pilot (NEXT tylko wybór,
ta sama stacja bez restartu, PLAY bez „Gra” przed urządzeniem — wstrzymane żądanie), głośność
i MUTE, blokada LINE, PATCH z błędem pola i konfliktem z drugą kartą, druga karta przez WS,
klawiatura, brak poziomego scrolla, desktop/telefon, wylogowanie bez śladów; na własnym serwerze
(`--max-age-ms`, stały `--port`) koniec sesji, offline z nieaktualnym stanem i powrót urządzenia.
`web/test_page_chromium.py` — świeże urządzenie: tylko formularz setup, brak panelu przed
logowaniem, zasoby z tego samego źródła, CSP. Zrzuty trafiają do `artifacts_<abi>/`. Na L0 panel sprawdza
`test/hil/l0_panel_chromium.mjs` (prawdziwy Chromium po Wi-Fi: pełny przepływ na prawdziwym radiu
oraz tryb `idle` — karta panelu tylko słucha > 15 min bez REST; hasło na stdin od orkiestratora).

M4d (VOX-GEN2-16, wyszukiwarka stacji): `test_search` — zapytanie (UTF-8, normalizacja, ścieżka
katalogu), czytnik HTTP (ramkowanie, limity nagłówków i treści), mapowanie i sanityzacja wyników
(adresy lokalne, duplikaty, zły JSON), daty certyfikatów, failover i terminy klienta na sztucznym
transporcie i zegarze, cykl życia usługi, stacja tymczasowa w `radio_player`, zarezerwowany tag.
`http/test_search_http.py` — serwer hosta ze sztucznymi lustrami (zwykły TCP tylko na hoście):
dostęp i walidacja, failover i błędy, zajętość i responsywność, limit częstotliwości, złośliwe
wyniki, prywatność logów, odsłuch bez zapisu (sumy `stations.bin`/`user.cfg`), dodanie z CRC
i restart, STOP bez powrotu, limit 64 i TTL. `py/test_search_tls_policy.py` — skan źródeł:
brak trybów bez weryfikacji i HTTP, przypięte kotwice, stałe lustra, transport TCP tylko na
hoście. `web/search_chromium.test.mjs` — zakładki, stany, wyniki jako tekst, odsłuch, dodanie,
układ na telefonie i komputerze, odmowa TLS. Na L0: `test/hil/l0_search_flow.py` (prawdziwy
Radio Browser przez TLS) i `test/hil/l0_search_chromium.mjs` (panel w Chromium po Wi-Fi).

M5a (VOX-GEN2-20, UI Core i ekrany): `test_ui` — tabela gestów dla każdego ekranu (bez
zakazanych skoków), czasy powrotu, MUTE/LINE, krok adaptacyjny, wybór oczekujący, VU, teksty,
przewijanie, maskowanie kodu SETUP, płótna i obie prezentacje: rysowanie tylko zmian, przyrost
równy pełnemu rysowaniu, brak wywołań usług, złote skróty ramek (`test_ui/golden.inc`; PNG do
przeglądu: `scripts/ui_frames.py`, `docs/gen2/ui_frames/`). `test_ui_services` — UI Core na
prawdziwych RadioPlayer, LevelControl i kontrolerze audio. `py/test_ui_assets.py` — odtwarzalność
`firmware/ui/assets_generated.cpp`. `py/test_l0_net_load.py` — także profile akceptacji
normalny/skrajny obciążenia L0.

Testy GEN1 (125) i bramka G1–G7 pozostają na tagu `gen1-r11c-hw07`. Manifest przyjmie je
później jako kolejne wpisy z własnym `area`.
