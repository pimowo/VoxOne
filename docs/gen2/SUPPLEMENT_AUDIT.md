# GEN2 — audyt uzupełniający: źródło HA, VoxOneHA, katalog stacji

Wynik etapu A zadania VOX-UX-02 (2026-12-25), wykonanego tylko do odczytu.
[F] oznacza fakt z kodu lub dokumentu z odnośnikiem, [W] oznacza wniosek.
**OTWARTE** oznacza szczegół, którego audyt nie ustalił.

Źródła:
- GEN1: tag `gen1-r11c-hw07` (obiekt taga `e08c7f9b`, commit `8c5804b`; przed sanitizacją
  historii 2026-12-25 odpowiednio `238d96c9` i `1f2691e`, zob. `docs/HISTORY.md`). Odnośniki
  `tag:ścieżka:linia`; numery linii kodu się nie zmieniły. Historia GEN1 w tagu jest
  spłaszczona do jednego commitu, więc nie da się datować zmian w kodzie.
- VoxOneHA: `https://github.com/pimowo/VoxOneHA`, gałąź `main`, sprawdzony commit
  `0dbd2b7e6561c85c46ee44784cabe0f9a4f01d98` (2026-11-08, „feat(ha): send metadata when
  playing media”), `manifest.json` w wersji `1.1.3`. Odnośniki `ha:ścieżka:linia`.
- GEN2: `docs/GEN2_API.md` (wtedy gałąź `gen2`, od VOX-REL-01 `main`).

Norma GEN2: [UX_CONTRACT.md](UX_CONTRACT.md), decyzje: [UX_DECISIONS.md](UX_DECISIONS.md),
panel: [WWW_PANEL.md](WWW_PANEL.md).

---

## 1. HA jako źródło audio w GEN1

### 1.1. Model i przepływ

- [F] Norma GEN1 definiuje HA jako „pasywne źródło audio”: HA dostarcza materiał, VoxOne go
  odtwarza i nie steruje HA (`tag:docs/VOXONE_SPEC.md:2577-2640`, HA-001…HA-012).
- [F] Dźwięk nie pochodzi z HA jako PCM. HA przekazuje **URL HTTP(S)** komendą WebSocket
  `playurl=` albo `ha_play=` w postaci `URL[&title=…][&artist=…][&return_to_previous=…]`.
  Metadane są kodowane procentowo (`tag:src/core/commandhandler.cpp:97-104`,
  `tag:src/core/source_media_request.h:107-140`). VoxOne sam pobiera i dekoduje strumień
  (`connecttohost(url)`, `tag:src/core/player.cpp:1095-1125`).
- [F] Walidacja URL: tylko `http://` i `https://`, długość poniżej 512 B, drukowalne ASCII,
  bez `\ " < >` i bez `@` w części authority (`tag:src/core/source_media_url.h`).
  Bufor wartości komendy wynosi 1536 B, metadane po 128 B
  (`tag:src/core/source_media_request.h:13-17`, `tag:src/core/netserver.h:266`).
- [F] Formaty: kod nie ma osobnej listy formatów dla HA. Obowiązuje wspólny dekoder Playera.
  API GEN1 podaje `fmt` jako `MP3`, `AAC`, `FLAC`, `OGG`, `WAV` (`tag:docs/voxone_api.md`,
  sekcja „Format serwer → klient”). Formaty faktycznie sprawdzone z HA: **OTWARTE**.
- [F] Media HA są przyjmowane wyłącznie przy aktywnym `SourceId::HomeAssistant`. Inaczej
  `requestSourceMedia()` zwraca `false` (`tag:src/core/player.cpp:958-973`,
  `tag:src/core/source_media_request.h:25-28`). Dotyczy to także standby
  (`powerManager.controlCommandsAllowed()`), OTA i braku lokalnego audio.
- [F] `return_to_previous` jest parsowane, ale nie ma skutku
  (`returnToPreviousAllowed()` zawsze zwraca `false`, `tag:src/core/source_media_request.h:20-23`).
- [F] Wybór źródła: komenda WS `source=ha` (`tag:docs/voxone_api.md`, tabela „Transport, źródło
  i głośność”) albo lokalna karuzela. Lista źródeł pochodzi z capabilities, a `ha` jest źródłem
  bazowym (`tag:src/core/source_catalog.h:58,70,77`).
- [F] Rozbieżność dokumentów GEN1: `voxone_api.md` mówi, że `playurl` „wybiera `SOURCE_HA`”,
  a `true` przywraca poprzednie źródło. Kod i SPEC HA-001/HA-009 stanowią odwrotnie.
- [F] Wybór `media_player` po stronie HA: VoxOne o tym nie decyduje. Użytkownik HA wybiera
  encję `media_player` integracji VoxOneHA (§2).

### 1.2. Stany, sterowanie, UI

- [F] Na PLAYER źródło ma nazwę wyświetlaną „Home Assistant” i krótką „HA”, ma też własną
  ikonę (`tag:src/core/source_catalog.h:77,85`, `tag:src/core/display.h:25`,
  `tag:src/core/source_icons.h:38-39`). Bez strumienia widok pokazuje etykietę bezczynności
  źródła (`tag:src/core/source_manager_state.h:310-315`).
- [F] Metadane: `title`/`artist` z komendy. Bitrate dla HA wyświetla się jako `N/A`
  (`tag:docs/TODO.md`, D028).
- [F] Transport: HA-006/HA-011 zakazują wysyłania PLAY/PAUSE/STOP/NEXT/PREV do HA.
  Lokalny STOP (`stop=`) zatrzymuje media HA (`tag:src/core/commandhandler.cpp:96`).
  W karuzeli GEN1 HA był w kolejności WEB→BT→HA→DLNA→SD (SPEC UI-009).
- [F] Długie naciśnięcie na PLAYER przy HA miało otwierać „ekran informacji” (SPEC
  CTRL-004/CTRL-009). Zawartości tego ekranu w kodzie nie zweryfikowałem: **OTWARTE**.

### 1.3. Dowody

- [F] Fizycznie **niepotwierdzone**. D028 (metadane, `N/A`, odrzucanie przy innym źródle
  i w standby, pozostanie na HA po EOF, STOP) pozostało PENDING (`tag:docs/TODO.md:199-202`).
  Pierwotny tekst D028 w HISTORY zakładał jeszcze powrót po `return_to_previous=true`
  (`tag:docs/HISTORY.md:563-570`).
- [F] Software: testy natywne źródła mediów i kolejki Playera, np.
  `tag:test/player_command_reliability_native.cpp`, `tag:test/web_config_execution_native.py`.
  SPEC przyznaje, że C04/C05 (przejęcie źródła przez HA, legacy `return_to_previous`)
  wymagały korekty i HIL (`tag:docs/VOXONE_SPEC.md:2640`).

### 1.4. Zależności zewnętrzne i autoryzacja (GEN1)

- [F] Kanał sterowania to `ws://<host>/ws` (RFC 6455) z opcjonalnym subprotokołem
  `voxone.v1`. Wymagane są poprawny `Host` i dokładnie jeden `Origin: http://<Host>`.
  W trybie `protected` potrzebne jest cookie `voxone_session` z `POST /api/security/login`.
  Każda wiadomość to jedna ramka tekstowa `komenda=wartość`. Komenda spoza whitelisty zamyka
  połączenie kodem 1008. Brak TLS (`tag:docs/voxone_api.md`, sekcja „WebSocket”;
  `tag:src/core/web_config_command.h:82-91`).
- [F] Discovery: mDNS `_voxone._tcp` z TXT `mac`, `version`, `model`, `host`, `name`,
  `security`, `manufacturer`, rozgłaszane tylko przy `haDiscoveryEnabled`
  (`tag:src/core/network.cpp:542-566`).
- [F] `/api/ha` (GET/POST) zapisuje wyłącznie przyjazną nazwę urządzenia dla HA (`name`)
  (`tag:src/core/netserver.cpp:3101-3135`).
- [F] Brak MQTT (`tag:docs/voxone_api.md`, sekcja „Discovery w sieci”).

---

## 2. VoxOneHA (integracja Home Assistant) @ `0dbd2b7`

### 2.1. Fakty

- [F] Integracja `voxoneha`, `iot_class: local_push`, bez zależności,
  zeroconf `_voxone._tcp.local.` (`ha:custom_components/voxoneha/manifest.json`).
- [F] Konfiguracja: krok ręczny (host, port domyślnie 80, hasło) albo zeroconf z
  potwierdzeniem. Tożsamość i `unique_id` to MAC z TXT albo z `getsystem`.
  Walidacja przez `GET /api/security/state`: `protected` bez hasła daje `password_required`,
  a `unconfigured`/`locked` daje `device_unconfigured`
  (`ha:custom_components/voxoneha/config_flow.py:62-161,213-279`).
  Migracja v1→v2 przenosi tożsamość z hosta na MAC (`ha:…/__init__.py`).
- [F] Autoryzacja: `POST /api/security/login` formularzem `password=` z nagłówkiem `Origin`.
  Cookie z odpowiedzi trafiają do REST i do handshake WS. HTTP 401 oznacza błąd hasła
  (`ha:…/websocket_client.py:130-150,230-239`). Hasło administratora jest przechowywane
  w danych wpisu HA (`CONF_PASSWORD`).
- [F] Połączenie: `ws://host:port/ws`, subprotokół `voxone.v1`, heartbeat 30 s, timeout
  setupu 10 s, timeout wysyłki 5 s. Reconnect z backoffem 1→2→…→60 s. Przy błędzie
  autoryzacji ponowienie po 60 s, a przy setupie `ConfigEntryAuthFailed`
  (`ha:…/const.py:20-31`, `ha:…/websocket_client.py:178-206`, `ha:…/__init__.py`).
- [F] Po połączeniu: `GET /api/stations` (nazwy i `current`), potem `getwebstatus`,
  `getsystem`, `getrssi`, `getindex` (`ha:…/websocket_client.py:208-222`).
  Lista stacji jest zapisywana w stanie, ale **nie korzysta z niej żadna encja**
  (`ha:…/models.py:19-20`, brak innych odwołań).
- [F] Odbierane kształty: `webStatus` (`transport`, `name`, `title`, `artist`, `codec`,
  `volume100`, `muted`, `bitrate`, `activeSource`); `payload` (`nameset`, `meta`,
  `playerwrap`, `rssi`, `volume`); `current`; `systemInfo` (`version`, `mac`, `rssi`,
  `uptimeSeconds`); `networkInfo.ipaddr` (`ha:…/websocket_client.py:241-334`).
- [F] Encje i komendy:

  | Encja | Funkcja | Komenda WS GEN1 |
  |---|---|---|
  | `media_player` | play / pause / turn_on | `webtransport=toggle` |
  | | stop / turn_off | `stop=1` |
  | | next / previous | `webtransport=next` / `prev` |
  | | volume_set, krok ±5 % | `vol100=N` |
  | | mute | `mute=0/1` |
  | | select_source (tylko „Radio”, „Bluetooth”) | `source=radio` / `bt` |
  | | browse_media | media_source HA |
  | | play_media | `playurl=URL&title=Home%20Assistant&artist=<nazwa>` |
  | `sensor` | RSSI, uptime, bitrate | stan |
  | `button` | restart | `reboot=1` |
  | `select` | źródło `radio`/`bt` | `source=…` |

  (`ha:…/media_player.py:26-243`, `ha:…/sensor.py`, `ha:…/button.py`, `ha:…/select.py`).
- [F] Stan `media_player`: tylko `PLAYING` albo `IDLE`, bez `PAUSED`/`OFF`
  (`ha:…/media_player.py:112-116`).

### 2.2. Wady wykryte w kodzie

- [W] **Odtwarzanie z HA w praktyce nie działa, jeśli źródło HA nie jest już aktywne.**
  `async_play_media` wysyła `playurl` bez wcześniejszego `source=ha`
  (`ha:…/media_player.py:212-243`). `source_list` nie zawiera „Home Assistant”
  (`ha:…/media_player.py:26-28`), a firmware GEN1 odrzuca media przy innym źródle
  (§1.1). Błąd `{"error":"command_rejected"}` nie jest przez klienta obsługiwany
  (`ha:…/websocket_client.py:241-271`). Testy sprawdzają tylko wysłany napis
  (`ha:tests/test_media_player.py:116-189`).
- [W] Platforma `select` pobiera koordynator z `hass.data[DOMAIN][entry.entry_id]`
  (`ha:…/select.py:12`), a `__init__` ustawia tylko `entry.runtime_data`, więc setup tej
  platformy prawdopodobnie kończy się błędem. Brak testu.
- [F] Repozytorium śledzi 8 plików `__pycache__/*.pyc` mimo wpisu w `.gitignore`.
- [F] README jest nieaktualny: wspomina warianty „S, M, L, W” i podaje zeroconf jako plan,
  choć manifest już go ma.

### 2.3. Niezgodność z GEN2

- [F] GEN2 nie ma jeszcze WebSocket ani mDNS. Firmware nie zawiera ich implementacji;
  API v2 to wyłącznie REST (`docs/GEN2_API.md`, sekcja „API v2”).
- [F] Logowanie w GEN2 to `POST /api/v2/auth/login` z JSON `{"password"}`. Zapisy wymagają
  sesji i nagłówka CSRF oraz kontrolują `Origin`. Trasy `/api/security/*`, `/api/stations`
  i komendy `komenda=wartość` z GEN1 nie istnieją.
- [F] GEN2 `POST /api/v2/playback` przyjmuje `play` wyłącznie dla zapisanej stacji
  („endpoint nie przyjmuje URL”), więc odpowiednika `playurl` brak.
- [F] GEN2 `next`/`previous` zawijają listę i uruchamiają odtwarzanie
  (`docs/GEN2_API.md`, sekcja „Radio”). Jest to sprzeczne z decyzją UXD-019.

### 2.4. Wymagania zakresu Stable

Decyzje po audycie (2026-12-25): HA jest źródłem Stable z możliwością przejęcia odtwarzania
i automatycznym powrotem (UXD-029, UXD-030, [UX_CONTRACT.md](UX_CONTRACT.md) §7a). NEXT/PREV
dla HA i BT zwraca `unsupported_for_source` (UXD-034). Poniższa lista uwzględnia te decyzje.

**GEN2 musi udostępnić** (do zaprojektowania w API; tutaj tylko zakres):
1. Kanał push stanu do HA (WebSocket zgodnie z decyzją UXD-027, bez MQTT) z wersjonowanym
   protokołem JSON, pełnym snapshotem po połączeniu, zdarzeniami zmian i odpowiedzią
   (ACK/błąd) skorelowaną z żądaniem.
2. Uwierzytelnianie klienta nieprzeglądarkowego zgodne z G2-AUTH, rozstrzygnięte w UXD-054:
   zwykła sesja administratora GEN2 (login, sesja i CSRF, WebSocket z tym samym cookie),
   bez osobnego konta, tokenu integracji ani obejścia. [W] Ponowne logowanie wymaga, by HA
   nadal przechowywało hasło administratora w danych wpisu integracji (jak w GEN1).
3. Discovery mDNS `_voxone._tcp` z TXT zawierającym co najmniej stabilny identyfikator (MAC)
   i wersję protokołu. Bez sekretów.
4. Snapshot: aktywne źródło, lista dostępnych źródeł, stan transportu, stacja (id i nazwa),
   metadane, głośność 0–100 % i MUTE (tylko wyjście lokalne), LINE, RSSI, uptime, wersja
   firmware, MAC.
5. Komendy: wybór źródła (w tym `ha`), PLAY/PAUSE/STOP, wybór stacji z zatwierdzeniem
   (semantyka UXD-019; dla BT i HA `unsupported_for_source`), głośność z twardym limitem
   (UXD-025), MUTE, odtworzenie adresu mediów HA z przejęciem (UXD-030), restart (UXD-029).
   W LINE głośność i MUTE zwracają `unsupported_in_output_mode` (UXD-056). PLAY bez
   materiału (`media_player.play`) to zdalne PLAY, nie przejęcie; bez stacji lub utworu
   `no_media` (UXD-059).
6. Odtwarzanie adresu od HA: walidacja URL jak dla stacji, metadane, zapamiętanie stanu
   sprzed przejęcia, fade, powrót po końcu, błędzie lub odrzuceniu, anulowanie powrotu przez
   ręczne działanie; raport stanu przejęcia i powrotu (UX-HA-009). Walidacja i autoryzacja
   przed przejęciem (UX-HA-011, UXD-049), wybudzenie ze standby i powrót do standby
   (UX-HA-012, UXD-042), co anuluje powrót (UX-HA-007, UXD-050).
7. Transport do HA przy aktywnym źródle HA (UX-HA-013, UXD-038): PLAY/PAUSE z VoxOne jako
   polecenie do HA, stan po potwierdzeniu, odmowa pauzy dla materiału bez pauzy. Schemat
   polecenia i potwierdzenia: wartość techniczna do ustalenia (UX_CONTRACT §15.2).

**VoxOneHA musi zmienić:**
1. Przejść na protokół i uwierzytelnianie GEN2 zamiast `/api/security/*` i `komenda=wartość`
   (UXD-054): `POST /api/v2/auth/login`, sesja i token CSRF tylko w pamięci, ponowne
   logowanie po wygaśnięciu albo 401, backoff respektujący limiter logowania, WebSocket
   z cookie tej sesji.
2. Udostępnić źródło „Home Assistant” w `source_list` i obsłużyć `play_media` zgodnie
   z przejęciem (UXD-030): firmware sam przełącza na HA, integracja nie musi wysyłać
   osobnego wyboru źródła.
3. Obsługiwać błędy i ACK komend zamiast je ignorować; pokazywać stan przejęcia i powrotu
   (UX-HA-009).
4. Naprawić platformę `select` (`runtime_data`) i dodać test.
5. Odwzorować NEXT/PREV zgodnie z UXD-019 (ruch wyboru bez autostartu) i obsłużyć
   `unsupported_for_source` dla BT i HA.
6. Usunąć `.pyc` z repozytorium i zaktualizować README.
7. Przyjmować od VoxOne polecenia transportu (PLAY/PAUSE) dla materiału HA i potwierdzać je;
   dla materiału bez pauzy zgłaszać odmowę (UX-HA-013, UXD-058).
8. Obsłużyć odmowy `unsupported_in_output_mode` (głośność i MUTE w LINE) i `no_media` (PLAY
   bez materiału) bez udawanego stanu; w LINE nie pokazywać aktywnej głośności ani MUTE
   (UXD-056, UXD-059). `media_player.play` wysyłać jako zdalne PLAY, a `play_media` jako
   przejęcie (UX-HA-014).
9. Przed Stable: test z prawdziwym Home Assistant na urządzeniu (UX-HA-010).

---

## 3. Lista „Moje stacje” i wyszukiwarka katalogu w WWW GEN1

### 3.1. Wyszukiwarka (Radio Browser)

- [F] Katalog to publiczne API Radio Browser przez **proxy w urządzeniu**:
  `GET /api/directory/search` (`tag:src/core/station_directory_routes.h:8-9`).
  Lustra `de1.api.radio-browser.info`, a potem `nl1.api.radio-browser.info`, odpytywane
  sekwencyjnie z przejściem na kolejne przy błędzie
  (`tag:src/core/station_directory.cpp:15-18,125-150`).
- [F] Zapytanie upstream: `https://<mirror>/json/stations/search?name=<q>[&countrycode=PL]&limit=<n>&hidebroken=true`
  (`tag:src/core/station_directory_format.cpp:307-311`). User-Agent `VoxOne/<wersja>`.
- [F] TLS bez weryfikacji certyfikatu (`client.setInsecure()`, z komentarzem o braku CA
  i zegara), `tag:src/core/station_directory.cpp:68-70`.
- [F] Parametry: `q` 1–80 B, `country` = `PL` albo `ALL`, `limit` 1–20 (domyślnie 20).
  **Brak paginacji** (brak offsetu) (`tag:src/core/station_directory_format.h:9-13`,
  `:277-288`).
- [F] Limity: odpowiedź upstream do 32 KiB, wynik do 16 KiB, wymagane co najmniej 64 KiB
  wolnej sterty. Timeout połączenia 2,5 s, odczytu 3,5 s, stos zadania 8 KiB
  (`tag:src/core/station_directory.cpp:19-21,61-67`).
- [F] Model asynchroniczny: start zwraca `202 {"status":"pending","job":N}`, a polling
  `?job=N` zwraca 202 albo wynik. Jednocześnie działa jedno zadanie (`429 directory_busy`),
  `503 offline`, `503 insufficient_memory`, `404 job_not_found`
  (`tag:src/core/station_directory_job.h`, `tag:src/core/netserver.cpp:1769-1830`).
  Frontend odpytuje co 250 ms, maksymalnie 80 razy, czyli około 20 s, potem pokazuje
  timeout (`tag:web-src/voxone.js:3185-3239`).
- [F] Cache: brak, ani w urządzeniu (pojedynczy ostatni wynik zadania), ani w przeglądarce
  (`cache: "no-store"`).
- [F] Filtr wyników: tylko rekordy działające według upstream (`lastcheckok`) z `stationuuid`,
  poprawną nazwą i URL HTTP(S) do 169 znaków. Preferowany jest `url_resolved`
  (`tag:src/core/station_directory_format.cpp:227-237`).
- [F] Pola wyniku: `directoryId`, `name`, `url`, `country`, `countryCode`, `codec`,
  `bitrate`, `hls`, `favicon` (`tag:docs/voxone_api.md`, „Stacje i katalog internetowy”).
- [F] Prezentacja wyniku: nazwa, linia „Polska / kraj · kodek · N kbps / bitrate nieznany”
  i przycisk „Dodaj”, który zmienia się w „Dodawanie…” i „Dodano”. Komunikaty błędów są po
  polsku i zależą od kodu: brak internetu, brak pamięci, zła odpowiedź, timeout, zajęte
  (`tag:web-src/voxone.js:3145-3182`).
- [F] Dodanie wyniku: `POST /api/stations/add` z `name`, `url`, `ovol=0` i blokadą `revision`.
  Wcześniej lista jest ładowana, jeśli nie była gotowa (`tag:web-src/voxone.js:3850-3872`).
  Wynik katalogu nie ma przycisku odsłuchu przed dodaniem.
- [F] Dowody fizyczne wyszukiwarki: w HIL_STATUS, HISTORY i TODO tagu nie znaleziono
  żadnego. Istnieje test natywny `tag:test/station_directory_native.cpp`.

### 3.2. „Moje stacje”

- [F] Wiersz zawiera numer, nazwę, URL, znak „GRA” przy grającej stacji, korektę głośności
  `ovol` i przycisk „GRAJ”, który wysyła WS `playstation=<nr>`. Są też lokalny filtr
  tekstowy, dodawanie, edycja, usuwanie i zmiana kolejności, przełącznik zamiany
  „Artysta - Tytuł”, import/eksport TSV (do 192 KiB) z optymistyczną blokadą `revision`
  (`tag:web-src/voxone.js:2978-3060,3955`, `tag:docs/voxone_api.md`, „Stacje…”).
- [F] GEN2 ma już listę stacji: do 64 pozycji, `id`, `name`, `url`, `position`, `hls`,
  odtwarzanie wyłącznie zapisanej stacji (`docs/GEN2_API.md`, „Radio”). Nie ma katalogu,
  importu/eksportu, `ovol` ani zamiany metadanych.

### 3.3. Do zachowania funkcjonalnie w GEN2 [W]

1. Wyszukiwanie po nazwie z filtrem „Polska / wszystkie”, wynik z krajem, kodekiem,
   bitrate i flagą HLS, jednym kliknięciem „Dodaj” do „Moich stacji”.
2. Zapytanie wykonywane przez urządzenie (proxy), bez wymogu dostępu przeglądarki do
   internetu, z asynchronicznym zadaniem, limitem rozmiaru i czytelnymi komunikatami błędów
   i offline.
3. Kilka luster z przełączaniem.
4. Filtr rekordów niedziałających i niepoprawnych URL. Walidacja wyniku taka sama jak dla
   ręcznie dodanej stacji GEN2 (UTF-8 nazwy, URL ≤ 256, brak danych logowania).
5. Odporność na równoległe żądania (jedno zadanie, 429).

Rozstrzygnięte 2026-12-25 (UXD-035): wyszukiwarka tylko w WWW, odsłuch lub odtworzenie
wyniku, nowy bezpieczny backend bez dziedziczenia `setInsecure()`, import/eksport opcjonalny,
jeśli prosty. Dalej (UXD-052, UXD-053): weryfikacja łańcucha do zaufanego CA albo blokada
funkcji, lustra z przełączaniem, do 20 wyników bez paginacji, bez trwałego cache; odsłuch
nie zapisuje stacji. `ovol` odrzucony, zamiana „Artysta - Tytuł” jako opcja (UXD-060, §4).

---

## 4. W-04: `ovol` i zamiana „Artysta - Tytuł” w GEN1

Rozstrzygnięte 2026-12-25 (UXD-060): propozycje z §4.1 i §4.2 przyjęte — `ovol` odrzucony w
zakresie Stable (bez kontrolki, bez migracji wartości), zamiana „Artysta - Tytuł” jako
opcjonalna flaga stacji, domyślnie wyłączona, w zachowaniu z §4.2. Pomysł tłumienia w dB po
Stable nie jest przyjęty; wymagałby osobnej decyzji.

### 4.1. `ovol` — korekta głośności stacji

- [F] Pole stacji `ovol`: liczba całkowita od −30 do +30, domyślnie 0
  (`tag:src/core/playlist_validation.h:57`, `tag:src/core/config.cpp:1215`). Zapisywane jako
  czwarte pole wiersza listy stacji (`tag:src/core/station_format.h:87-99`) i edytowane w WWW
  polem „OVOL (−30 do 30)” w formularzu stacji (`tag:web-src/voxone.html:181`). Wiersz listy
  pokazuje je jako `+N`/`−N` (`tag:web-src/voxone.js:3020-3022`). Stacja dodana z katalogu
  dostaje `ovol=0` (§3.1).
- [F] Działanie: przy wyjściu lokalnym poziom do I2S to
  `map(volume, 0, 254 − ovol·3, 0, 254)`, a potem ograniczenie do „Max głośność”
  (`tag:src/core/player.cpp:1216-1222`). Dodatnie `ovol` zwęża zakres wejściowy, czyli
  podgłaśnia stację: przy +30 pełną skalę osiąga się już przy 164/254 głośności użytkownika.
  Ujemne ścisza: przy −30 maksimum użytkownika daje około 188/254. W LINE `ovol` nie działa
  (`tag:src/core/player.cpp:1218-1219`). Ta sama formuła ogranicza głośność przy płynnych
  przejściach (`tag:src/core/player.cpp:1342-1348`).
- [F] Zmiana `ovol` aktywnej stacji wywołuje akcję `Refresh` („active metadata/OVOL refresh”),
  a nie ponowne łączenie, które API GEN1 opisuje tylko dla zmiany URL
  (`tag:src/core/playlist_mapping.h:57`, `tag:src/core/netserver.cpp:3982-4010`,
  `tag:docs/voxone_api.md:141`).
- [F] Testy natywne formatu i magazynu (`tag:test/station_format_native.cpp`,
  `tag:test/station_store_hardening_native.cpp`). Dowodu fizycznego ani wpisu w SPEC, TODO,
  HISTORY i HIL_STATUS tagu nie znaleziono.
- [W] Cel: wyrównanie różnic głośności między stacjami. Formuła zmienia nachylenie skali
  użytkownika, więc przy dodatnim `ovol` górna część skali nic nie zmienia. Jest to sprzeczne
  z modelem GEN2, w którym 0–100 % jest liniowo względne wobec jednej nastawy „Maksymalna
  głośność” (UX-LVL-001, UX-LVL-007).
- **Propozycja:** odrzucić w Stable. Po Stable ewentualnie jako opcja: tłumienie per stacja
  w dB, wyłącznie w dół, nigdy ponad limit, bez zmiany skali użytkownika. Import listy z GEN1
  pomija pole `ovol` z informacją.

### 4.2. Zamiana „Artysta - Tytuł”

- [F] Flaga stacji `metadataMode` = `normal` albo `swap`, w API również `swapArtistTitle`
  (`tag:src/core/netserver.cpp:1728-1731`). Przełącznik „A↔T” („Zamień artystę i utwór”)
  w wierszu „Moich stacji”, zapisywany od razu (`tag:web-src/voxone.js:3036-3041,3961-3965`).
- [F] Działanie: metadane ICY (`StreamTitle`) dzieli pierwsze wystąpienie ` - `. W trybie
  `normal` lewa część to artysta, prawa to tytuł; w trybie `swap` odwrotnie. Bez separatora
  cały tekst jest tytułem, a flaga nic nie zmienia (`tag:src/core/station_metadata.h:18-34`,
  `tag:src/core/player_display_view.h:126-133`). Dotyczy wyłącznie radia; wpływa na PLAYER,
  WWW i odpowiedzi API, nie na dźwięk.
- [F] Test natywny `tag:test/station_meta_native.cpp:10-28` (podział, zamiana, brak
  separatora). Dowodu fizycznego nie znaleziono.
- [W] Cel: stacje wysyłające „Tytuł - Artysta”. Funkcja jest tania, odizolowana i bez ryzyka
  dla audio.
- **Propozycja:** zachować jako opcjonalną flagę stacji w „Moich stacjach” (domyślnie wyłączona),
  tylko dla metadanych radia (przyjęte: UXD-060, [WWW_PANEL.md](WWW_PANEL.md) WWW-033).
