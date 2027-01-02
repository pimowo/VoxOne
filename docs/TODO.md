# VoxOne — aktywne zadania

Jedyne kanoniczne otwarte zadania. ID są trwałe. Każdy odsyłacz prowadzi do pełnej pierwotnej treści, której warunki zakończenia i odnośniki do dowodów pozostają obowiązujące. Status sprzętowy: [HIL_STATUS.md](HIL_STATUS.md). Plan wersji: [ROADMAP.md](ROADMAP.md).


## GEN2 (gałąź `main`, wersja w `VERSION`)

Zadania GEN1 poniżej dotyczą kodu zamrożonego na tagu `gen1-r11c-hw07`; na `main` (GEN2)
ten kod nie istnieje. Wersjonowanie i checkpointy: [gen2/VERSIONING.md](gen2/VERSIONING.md).

- [ ] <a id="rel-local"></a> **REL-LOCAL** Po VOX-REL-03 (2026-12-25: `main` `412f3114fe6a` oraz tagi
  `gen1-r11c-hw07` i `2.0.0` publiczne; na GitHubie jedyna gałąź `main`, zdalna `ai-core-audit` usunięta,
  kopia w prywatnym bundle REL-02) lokalnie zostało pięć starych gałęzi spoza GitHuba, otwartych w
  worktree: `ai-core-audit`, `checkpoint/ai-audit-prep-20261123`, `public/0.8.1-sync`,
  `security-production-prep-1`, `wip/security-ota-integration-preflight-1` (unikalne commity lub
  niezatwierdzone zmiany). Porządek lokalny tylko po osobnej decyzji OWNER i backupie; nigdy nie pushować.

- [ ] <a id="g2-auth"></a> **G2-AUTH** (M2c) Pozostałość po VOX-GEN2-09 (konto administratora,
  sesje, CSRF, limiter, serwer HTTP bez Arduino `WebServer`, `PUT /api/v2/config/hardware`
  dla `audio_out`): potwierdzić przez OWNER, że kod `SETUP XXXXX-XXXXX` jest czytelny na TFT L0
  (od 2.0.6 na pasku ekranu PLAYER; HIL widzi tylko konsolę USB, a zrzut ramki jest wtedy
  odrzucany); decyzja architekta, czy setup przez stronę z kodem z
  wyświetlacza spełnia wymóg „bez formularza rejestracji przez LAN”; HTTPS/`Secure` cookie
  (dziś jawne HTTP w LAN, udokumentowane w GEN2_API.md) jako osobny zakres. Dowody HIL L0
  (`ffeded0`, pełny przepływ auth, restart, factory reset, NVS, skan sekretów):
  `VOXONE-GEN2-09-M2C-20261224T184111Z`.
- [ ] <a id="g2-audio"></a> **G2-AUDIO** Pozostałość po M3b-2/M3b-3 (stacje, kolejka, API odtwarzania,
  `network_stall`: `VOXONE-GEN2-10-M3B2-20261224T220907Z`; stos `audioCtl` 12 KiB i reset z
  kasowaniem partycji: `VOXONE-GEN2-11-M3B3-20261224T235702Z`, obraz `a0a6be4`):
  - odsłuch OWNER na obrazie `a0a6be4`: przełączanie stacji, powrót po krótkiej utracie Wi‑Fi;
  - HLS po utracie Wi‑Fi: 6–25 s ciszy (zmienne). Przyczyna zmierzona w M3b-3: wywołanie
    biblioteki blokuje `audioCtl` do 24 s (`ctl_tick_gap_max_ms=24300`; w innym przebiegu
    6371 ms), więc silnik nie może zareagować. Propozycja dopiero po pomiarach na kilku stacjach
    HLS; ewentualna zmiana biblioteki wymaga zgody (nowa łatka);
  - zrzut 10 s: ok. 12,8 s ciszy (ponowne skojarzenie Wi‑Fi + łączenie); bez zmian, chyba że
    architekt uzna inaczej;
  - migawka stanu audio stoi, gdy biblioteka blokuje `audioCtl` (start strumienia: do ok.
    0,9 s, dalekie stacje z wyszukiwarki M4d do 1,27 s; HLS: patrz wyżej) — publiczny status
    może się chwilowo spóźniać;
  - niedobór I2S (licznik P11; łatka P12 — pełny zapas DMA — w serii od 2.0.5). L0 VOX-GEN2-19
    (obraz `0ffa57a`, przebiegi f1–f3: 30, 30 i 60 min obciążenia mieszanego): ciągłe
    odtwarzanie obok 4 WS 0/0 (6 faz); stan ustalony pod obciążeniem mieszanym na stacjach
    testowych 0, poza jedną przerwą 5 buforów (27 ms) 3–4 s po starcie stacji w f1; przerwy
    startowe 0,38–0,53 na start źródła (bez P12: 1,8–2,1). Obraz wydania `34344c3` (f4,
    30 min): 4 WS 0/0, stan ustalony pod obciążeniem mieszanym 4 bufory w 2 przerwach,
    przerwy startowe 0,62 na start. Zostają przerwy z braku danych
    dalekich stacji z wyszukiwarki (f2: 518 buforów w 3 przerwach na jednej stacji AAC
    64 kbit/s), nie z DMA. Do zrobienia: odsłuch OWNERA (start i przełączanie stacji, brak
    trzasku); większy bufor wejściowy dla dalekich stacji tylko po pomiarze i decyzji;
  - odbiór UI radia na L0 (pierwszy UI w 2.0.6, patrz [G2-UX](#g2-ux)). MAX98357A mono pozostaje `planned`;
  - TLS toru audio (zrobione w 2.0.13, VOX-GEN2-27: łatka P14, pakiet CA ESP-IDF + host + daty +
    zegar; HIL L0 `VOXONE-GEN2-27-TLS-20270102T022240Z`, 37/37). Zostaje: wolny serwer TLS blokuje
    `audioCtl` na czas uścisku (zaobserwowane 60 s na `wrong.host.badssl.com`; STOP/zmiana stacji
    czekają — jak przy wolnym TCP); zapas sterty przy https (sesja do 48,5 KB, najniższy punkt
    26 KB przy https + 4 WS + HTTP) zmierzyć ponownie razem z DLNA/HTTPS równolegle;
  - start źródła przy częstych przełączeniach (VOX-GEN2-26 soak L0, przełączanie co ~8 s radio ↔
    media HA WAV): ok. 1 przerwa startowa na start (media i radio po równo) i sporadyczne
    przerwy w stanie ustalonym (19 na 15 min, 55 cykli); w stanie ustalonym bez przełączeń 0
    (radio + 4 WS + HTTP, VoxOneBT 60 s). Porównać z 2.0.11 w tym samym scenariuszu przed
    ewentualną zmianą (bez zmian dźwięku w 2.0.12);
  Dowody wcześniejsze: M3a `VOXONE-GEN2-07-M3A-20261224T120333Z`; M3b-1
  `VOXONE-GEN2-08-M3B1-20261224T132344Z`; niedobór I2S: pakiety GEN2-18 w [G2-NET](#g2-net) oraz
  `VOXONE-GEN2-19-P12-20261228T080923Z` (f1–f3), `…-20261228T140301Z` (m4d, f4).
- [ ] <a id="g2-net"></a> **G2-NET** (G2-NET-STALL) Pozostałość po VOX-GEN2-17/18/19, wydanych
  w 2.0.5. Usunięte i potwierdzone na L0:
  - 15 s zawieszenie na porcie klienta w TIME_WAIT urządzenia (`tw_guard`);
  - resety przy pełnej tablicy gniazd lwIP (budżet gniazd);
  - przyjmowanie połączeń po jednym na obieg.
  Nie wróciły w GEN2-18 (obraz 16: 5 przebiegów po 30 min) ani w GEN2-19 (obraz 2.0.5 z P12:
  f1–f3, 2 h obciążenia mieszanego; obraz wydania `34344c3`: f4, 30 min): `bare_ack=0`, `rst=0`,
  `accept_err=0`, 0 resetów klientów.
  Granice użycia przyjęte przez architekta (GEN2-19, [GEN2_API.md](GEN2_API.md), „Granice
  użycia”): kilka paneli WWW/HA i REST; skrajna seria nowych połączeń może czekać albo dostać
  `503`. Limity 16/16 i backlog 4 bez zmian.
  Zostaje:
  - **Utrata ramek urządzenie → host przez ok. 5 s** (GEN2-17 przebieg 1: 3 incydenty).
    GEN2-18 nie odtworzyło incydentu: 9 przebiegów z przechwyceniem (5,3 h), 95 422 pingi
    co 0,2 s z mostka (15 utraconych) i 95 314 z hosta (13), 446 070 nagłówków ramek
    przechwyconych na mostku. Najdłuższa cisza urządzenie → mostek w całym przechwyceniu:
    obraz 16 — 0,78 s przy `ps=min` i 0,45 s przy `none`; P12 — 0,96 s; backlog 8 — 0,66 s;
    lwIP 24 — 1,86 s. Wszędzie `tx_err=0`, 0 `beacon_timeout`, 0 rozłączeń i 0 zmian
    kanału. GEN2-19 (f1–f3, 2,3 h przechwycenia): 40 986 pingów z mostka i 40 948 z hosta,
    0 utraconych, 191 641 nagłówków ramek, najdłuższa cisza 0,62 s; f4 (obraz wydania,
    0,5 h): 10 647 + 10 644 pingów, 0 utraconych, cisza maks. 0,61 s. Przyczyna nieustalona,
    nie ogłaszać naprawy; nie blokuje 2.0.5. Jeśli incydent powtórzy się w dłuższym teście
    albo na RC: przechwycenie w powietrzu (monitor mode), dziennik i DTIM AP, pomiar prądu.
  - **Opóźnienia połączeń przez ponawianie SYN przy serii 12 równoległych nowych połączeń
    obok 4 WS.** Bez błędów: 287–365 przestojów >1 s na ok. 38–40 tys. żądań w 30 min.
    Przyczyna potwierdzona na urządzeniu (GEN2-18): pierwszy SYN odpada bez odpowiedzi
    (`NETSYN resp=none`) przy pełnej kolejce `listen` (backlog 4) albo puli 16 PCB
    (`pcb_free_min=0`); ponowienie po 1 s dostaje SYN-ACK w ≤4 ms. Sprawdzone i odrzucone:
    - lwIP 24 gniazda / 24 TCP (przebudowane biblioteki, c1): przestoje bez zmian (328),
      `503` do 89, cisza TX 1,0–1,9 s i utracone pingi;
    - backlog 8 (d1): 96 `ECONNABORTED`, resety klientów.
    Zostaje 16/16 z budżetem gniazd (GEN2-19: 355–392 przestojów na 30 min, 689 na 60 min;
    f4: 357).
    Ryzyko rezydualne; dalsze kroki tylko po decyzji architekta, np. mniej równoległych
    połączeń po stronie klienta albo inny model serwera.
  - **Oszczędzanie energii Wi-Fi** (`VXNET1 ps`, tylko bench). `ps=none` obniża RTT: p99
    33–80 ms zamiast 262–268 ms przy `min`. Nie zmienia przestojów ani niedoborów audio.
    Domyślne `min` zostaje (decyzja GEN2-19). Jeśli OWNER zdecyduje o `none`: najpierw pomiar
    prądu i temperatury miernikiem USB.
  Kryteria HIL rozdzielone (decyzja architekta, VOX-GEN2-20 §2; `test/hil/l0_net_load.py`
  `verdict(summary, profile)`, `overall()`; limity 16/16 i backlog 4 bez zmian):
  - profil **normalny** (granice użycia z GEN2_API.md): brak niekontrolowanych błędów
    i przestojów; każda odmowa i każdy przestój to FAIL;
  - profil **skrajny** (seria 12 równoległych nowych połączeń obok 4 WS): kontrolowane
    `429`/`503`/`504` z `Retry-After` w limicie 3 s nie są „unexpected loss” ani FAIL-em;
    `no_stalls` jest raportowane, ale nie jest bramką normalnej gotowości.
  Odmowy WS w danych GEN2-19 nie mają zapisanego `Retry-After`, więc tych przebiegów nie
  przeliczono wstecz; następny przebieg obciążeniowy raportuje oba profile.
  Dowody: `VOXONE-GEN2-17-NETSTALL-20261226T190625Z` (przed),
  `…-20261226T220340Z` (przebieg 1), `…-20261226T235236Z` (przebiegi 2–3);
  GEN2-18 (`REPORT.md` w każdym pakiecie):
  - `VOXONE-GEN2-18-NETSTALL2-20261227T121412Z` — a1–a3 i b1–b2;
  - `…-LWIP24-20261227T121432Z` — c1;
  - `…-BL8EXP-20261227T192210Z` — d1;
  - `…-P12EXP-20261227T205653Z` — e1;
  - `…-20261227T102520Z` — pierwszy a1, przerwany;
  GEN2-19: `VOXONE-GEN2-19-P12-20261228T080923Z` — f1–f3 (kandydat 2.0.5 `0ffa57a`);
  `…-20261228T140301Z` — m4d i f4 (obraz wydania 2.0.5 `34344c3`).
- [ ] <a id="g2-tests"></a> **G2-TESTS** (M2c/M3) Przejrzeć 125 testów GEN1 (tag
  `gen1-r11c-hw07`) i przyjąć do `test/manifest.json` tylko te, które dotyczą kodu GEN2; bez
  harnessów wycinających funkcje z tekstu źródła.
  Kandydaci i klasyfikacja: [GEN1_REUSE_AUDIT.md](gen2/GEN1_REUSE_AUDIT.md) (rozdz. 3.11).
  Niestabilny test hosta `test_burst_of_new_connections_is_answered_without_syn_retries`
  (`test/http/test_http_connections.py`): przyczyna ustalona w 2.0.7. Przy `listen(4)` jądro
  Linux ogranicza kolejkę SYN/accept, a na 2‑rdzeniowym hoście przy rywalizacji o CPU
  (klienci + serwer) część SYN jest gubiona (`TcpExtListenOverflows` rośnie dokładnie w seriach
  z ~1 s ponowieniem; po przypięciu serwera i klientów do różnych CPU 22–36/60 serii wolnych).
  Pozostałości gniazd i limit 16 wykluczone, drugi drenaż `accept` po stronie serwera nie
  pomógł (odrzucony). Test powtarza serię tylko, gdy była wolna i jądro zgłosiło przepełnienie
  (maks. 3 razy); próg 900 ms bez zmian. Zostaje: regresję `accept` jednego połączenia na
  przebieg (`acceptBurst=1`) wykrywa tylko seria połączeń na L0 ([G2-NET](#g2-net)), host jej nie
  rozróżnia.
- [ ] <a id="g2-board"></a> **G2-BOARD** Deskryptor płyty `voxone` (VoxOne / VoxOne-DIN)
  dopiero po ustaleniu pinmapy PCB; bez zgadywania pinów. `voxone-bench` usunąć przed Stable.
- [ ] <a id="g2-ux"></a> **G2-UX** Wdrożyć normę UX GEN2 z `docs/gen2/` (UX_CONTRACT, UI_CORE,
  DISPLAY_LAYOUTS, WWW_PANEL; decyzje UXD-001…061). Pytań produktowych do OWNERA brak (stan
  po VOX-UX-04). Otwarte tylko wartości techniczne z UX_CONTRACT §15.2: debounce z pomiaru,
  fade, czasy komunikatów, kody błędów API poza zakresem M4a, schemat transportu do HA i wykrycie TTS.
  Dokumenty nie zamykają zadania: wdrożenie, testy i HIL.
  Zrobione w 2.0.1 (M4a, host + HIL L0): model ustawień `user.cfg`, wspólna nastawa „Maksymalna
  głośność” / „Poziom LINE”, MUTE, LINE i sesja wyboru stacji w API (`docs/GEN2_API.md`). Z M4a
  zostaje: odsłuch OWNERA na L0 (poziom, brak trzasku przy MUTE i wejściu/wyjściu z LINE);
  `unsupported_for_source` na L0 potwierdzone z VoxOneBT (2.0.11) i HA (2.0.12); zapis `last` przy standby (host PASS w 2.0.7; HIL L0 2.0.7 tylko w trybie `fixed`).
  Zrobione w 2.0.2 (M4b, host + HIL L0): kanał stanu WebSocket `GET /api/v2/ws` tylko do odczytu
  (`docs/GEN2_API.md`). Z M4b zostaje: ewentualne komendy przez WS (dziś 1008; decyzja GEN2-26:
  bez komend zmieniających stan). Transport do HA i test z HA: VoxOneHA 2.0.0 (2.0.12).
  Zrobione w 2.0.3 (M4c, host + HIL L0): aktywny strumień WS utrzymuje sesję (pong odświeża
  tylko bezczynność, 8 h bez zmian; L0: 16,5 min bez REST w Chromium i w kliencie z samymi
  pongami); panel WWW v1 (pełny przepływ w Chromium po Wi-Fi na L0) — Teraz gra, Moje stacje, Audio, Sprzęt,
  System (`docs/gen2/WWW_PANEL.md` §8). Z panelu zostaje: odbiór wyglądu i obsługi przez OWNERA
  (komputer i telefon, prawdziwe stacje i odsłuch), import/eksport i „Artysta - Tytuł” (WWW-032/033), biblioteka (WWW-040), wyświetlacz
  (WWW-060), RTC/OTA/restart (WWW-080…083; Wi‑Fi od 2.0.10; HA w panelu od 2.0.12), źródła inne niż radio; pomiar
  8 h sesji tylko na zegarze hosta. Dalej: mDNS — z HIL i odbiorem OWNERA (VoxOneHA i przejęcie
  przez HA: 2.0.12, niżej; §7a zastąpione decyzją UXD-062).
  Zrobione w 2.0.4 (M4d, host + HIL L0): wyszukiwarka stacji Radio Browser w panelu (WWW-031,
  WWW-100…106; `docs/GEN2_API.md` „Wyszukiwarka stacji”) — HTTPS z weryfikacją ISRG X1/X2 i SNTP,
  odsłuch wyniku jako stacja tymczasowa w RAM, „Dodaj” przez CRUD. Z M4d zostaje: odsłuch
  i ocena wizualna wyszukiwarki przez OWNERA (telefon i komputer); wymiana kotwic CA bez nowego
  obrazu (dziś zmiana CA katalogu = nowy firmware); stacja tymczasowa po SOFT_STANDBY razem
  z wdrożeniem standby; utracone połączenia HTTP pod obciążeniem — patrz [G2-NET](#g2-net).
  Zrobione w 2.0.6 (M5a, host + HIL L0; `docs/gen2/UI_CORE.md` §9, `DISPLAY_LAYOUTS.md` §8,
  `UI_ASSETS.md`, `UI_M0_TESTER.md`): UI Core (ekrany BOOT, PLAYER, GŁOŚNOŚĆ, STACJA, ŹRÓDŁA;
  tabela gestów jako dane, wybór przez sesję RadioPlayer, MUTE/LINE przez LevelControl, VU
  15/350 ms z peakiem, wstrzykiwany zegar), prezentacja `COLOR480x320` na ST7796S L0 (prawdziwe
  AudioService) i `GRAY256x64` na SSD1322 (tester M0 z danymi syntetycznymi, poza katalogiem
  produktu), akcje logiczne `VXUI1` tylko w obrazie bench. Z M5a zostaje:
  - fizyczny odbiór OWNERA obu wyświetlaczy (czytelność, kolory/kontrast, płynność
    przewijania i VU, logo, kod SETUP na TFT, przesunięcie i 16 poziomów szarości SSD1322,
    brak duchów) — PENDING OWNER;
  - `MONO128x64`, motywy (Spectrum), ikony źródeł, źródła inne niż radio na ŹRÓDŁA; ekrany
    ERROR/UPDATE w użyciu (dziś tylko w modelu), OTA.
  Zrobione w 2.0.7 (M5b, host + HIL L0; `docs/gen2/UI_CORE.md` §10, `DISPLAY_LAYOUTS.md` §9,
  `docs/GEN2_API.md`): warstwa wejść EC11 / Buttons3 / POWER z jednym rozpoznawaczem, gesty POWER
  (MUTE, MENU, SOFT_STANDBY), MENU AUDIO / WYŚWIETLACZ / INFORMACJE ze szkicem i rewizją ustawień
  (`409 conflict`), SOFT_STANDBY z wygaszeniem panelu i wybudzeniem, jasność i przewijanie
  z MENU/API, przyrostowe rysowanie VU i tytułu. HIL L0: gesty wstrzykiwane `VXIN1` do tego
  samego silnika wejść (logika i ścieżka zdarzeń, nie elektryka); obraz `09a252a` 16/16 faz,
  pakiet `VOXONE-GEN2-21-M5B-20261231T135043Z` (wcześniejsze przebiegi w jego `REPORT.md`).
  Z M5b zostaje:
  Zrobione w 2.0.8 (G2-INPUT-L0, host + HIL L0 z fizycznym EC11; `docs/gen2/UI_CORE.md` §10):
  przyczyna braku reakcji enkodera na L0 — sonda startowa wymagała A=B=KEY wysokich, a EC11
  spoczywał z zamkniętym stykiem A (`active=none`, piny nieczytane); sonda czyta teraz linię
  z pull‑down i pull‑up (`high|low|open`). Kierunek obrotu zmierzony i poprawiony
  (`encoderReverse`). Pakiety `VOXONE-GEN2-22-INPUT-20261231T190541Z` (16/16 faz, automatyczny)
  i `…-20261231T175408Z` (okna fizyczne OWNERA; pomiar przed poprawką w `hil/diag_2.0.7_direction`).
  Fizycznie potwierdzone na L0: obrót w prawo/lewo (pojedyncze zapadki, poprawny kierunek,
  `invalid=0`, 4 przejścia na zapadkę), KEY KLIK (stop/play na PLAYER, MUTE na GŁOŚNOŚĆ),
  DŁUGO (lista / anulowanie / powrót z GŁOŚNOŚĆ), DWUKLIK→ŹRÓDŁA, POWER‑KLIK (powrót ze ŹRÓDŁA).
  Z G2-INPUT-L0 zostaje:
  - fizycznie na L0 — PENDING OWNER: tryb Nawigacja (obrót podświetla listę, KLIK zatwierdza),
    POWER‑KLIK MUTE/UNMUTE, POWER‑DWUKLIK→MENU, POWER‑DŁUGO→SOFT_STANDBY i wybudzenie (z obrotem
    po wybudzeniu), LINE (POWER‑KLIK bez akcji, obrót nawiguje), start z gałką między zapadkami
    (A zwarte: `probe_a=low`, `active=ec11`), sprawdzenie wybudzenia bez trzasku;
  - Buttons3 fizycznie — PENDING OWNER (na złączu L0 jest EC11; firmware sprawdzony przez `VXIN1`);
  - kalibracja debounce na prawdziwym module (UX_CONTRACT §15.2): przy próbkowaniu 1 ms brak
    widocznych drgań (najkrótszy odcinek A/B 68 ms, KEY 105 ms); pomiar szybkiego obrotu
    (adaptacja kroku 1→2→5) fizycznie — PENDING OWNER;
  - odsłuch OWNERA wejścia i wyjścia ze standby (brak trzasku przy rampie i stopie) oraz odbiór
    wizualny MENU, GOODBYE i czarnego standby na TFT (podświetlenie 0) — PENDING OWNER.
  Zrobione w 2.0.9 (M5c, host + HIL L0; `docs/gen2/UI_CORE.md` §11, `WWW_PANEL.md` §8): koszt
  przewijania i list (ST7796S przez DMA, pasek tekstu dla tytułu i środka list, krok marquee co
  50 ms, pełne przerysowanie bez wypełniania całej ramki) — L0 z tym samym radiem i tytułem
  48 znaków: CPU pętli UI 418 → 290 ‰ (242 ‰ bez czekania na DMA), gesty na listach 369 → 232 ‰,
  najdłuższa klatka 57 → 28 ms, przerwy I2S 0; panel WWW: sekcja „Wyświetlacz” (jasność,
  przewijanie, czas powrotu; na L0 `PANEL backlight=` ~0,45 s po kliknięciu, MENU pokazuje te same
  wartości) i „Sprzęt → Wejście lokalne” (EC11 / Buttons3 / Brak, trwałe po restarcie). Pakiet
  `VOXONE-GEN2-23-M5C-20261231T200714Z`.
  Z M5c zostaje:
  - długi przewijany tytuł nadal ~24–29 % pętli UI (cały pas na krok, odczyt z PSRAM ~6 MB/s);
    dalsze zejście tylko po decyzji: pasek w pamięci wewnętrznej, DMA prosto z PSRAM albo
    rzadszy krok; pełna zmiana ekranu ~25–28 ms rysowania w jednej klatce;
  - odbiór OWNERA: płynność przewijania przy 20 krokach/s i odsłuch (bez trzasków przy
    przewijaniu), wygląd sekcji „Wyświetlacz” i „Wejście lokalne” na komputerze i telefonie — PENDING OWNER;
  - WWW-060 dalej bez kontrastu, inwersji i motywu (brak w API i w panelach), Spectrum „wkrótce”.
  Zrobione w 2.0.10 (M4e, host + HIL L0; `docs/gen2/WIFI.md`, `docs/GEN2_API.md` „Wi‑Fi i portal
  konfiguracji”, `UI_CORE.md` §12, `WWW_PANEL.md` §8): produkcyjne Wi‑Fi (`wifi.cfg`, bez NVS),
  AP konfiguracyjny WPA2 z portalem, ekran NET_SETUP, sekcja panelu „Sieć” ze zmianą i rollbackiem
  (część WWW-080). HIL L0 obrazu `ed5cb24` z klientem Wi‑Fi bridge (wlan0) w roli telefonu,
  pakiet `VOXONE-GEN2-24-M4E-20270101T053442Z`. Z M4e zostaje:
  - fizycznie — PENDING OWNER: prawdziwy telefon (Android i iPhone) — samo otwarcie portalu po
    dołączeniu do AP (captive portal), czytelność formularza, złe i dobre hasło, „Zakończ”;
    odczyt nazwy i hasła AP z TFT ST7796S (kontrast, grupy po 4) i SSD1322; zmiana sieci w panelu
    z telefonu i komputera, w tym na inną sieć z innym adresem IP (na L0 sprawdzona tylko ta sama
    sieć z innym poświadczeniem: PSK hex ↔ hasło);
  - opcja DHCP 114 (adres portalu, RFC 8910) — ustawiona, ale klient NM na bridge jej nie pokazał;
    potwierdzić na telefonie albo przechwyceniem DHCP;
  - poza zakresem M4e: mDNS, HTTPS w LAN, konfiguracja Wi‑Fi enkoderem ([D045](#d045)), wiele
    zapisanych sieci, Enterprise/WEP (świadomie nieobsługiwane), 8 h soak z AP.
  Zrobione w 2.0.11 (M4f, host + HIL L0; `docs/GEN2_API.md` „Źródła i VoxOneBT”, `UI_CORE.md` §13,
  `WWW_PANEL.md`, łatka P13): VoxOneBT 0.7.0 jako źródło GEN2 — UART PROTO2 921600, I2S1 RX, jeden
  tor wyjścia i jedna warstwa głośności, `core/source_manager`, `/api/v2/sources`, ŹRÓDŁA/PLAYER BT,
  panel WWW. HIL L0 obrazu `c46ab45` z BlueALSA na bridge w roli telefonu, 25/25 faz, pakiet
  `VOXONE-GEN2-25-M4F-20270101T123444Z` (przebiegi 1–2 w `…T112056Z`, `…T115133Z` wykryły i
  zweryfikowały poprawki `SAMPLE_RATE` przed `CONNECTED` i flusha P13). Z M4f zostaje:
  - fizycznie — PENDING OWNER: odsłuch przełączania radio ↔ VoxOneBT, przerwy i wznowienia,
    44,1/48 kHz i korekty dryfu (~45–77 ppm pominiętych ramek, bez powtórzeń) — brak trzasków;
    prawdziwy telefon Android i iPhone: skutek PLAY/PAUSE w telefonie, metadane (BlueALSA nie ma
    odtwarzacza AVRCP — na L0 tylko „Brak metadanych”), suwak głośności telefonu w obie strony,
    reconnect telefonu; odbiór ekranów PLAYER/ŹRÓDŁA dla VoxOneBT na TFT i w panelu WWW;
  - tylko L0 ma złącze modułu w deskryptorze płyty; DIN0/S0/M0 oraz soak 8 h z BT nie były testowane;
    tor MAIN→VoxOneBT (A2DP TX, [D039](#d039)/[D056](#d056)) poza zakresem.
  Zrobione w 2.0.12 (M4g, host + HIL L0; `docs/GEN2_API.md` „Źródło Home Assistant”, `UI_CORE.md` §14,
  UX_CONTRACT §7a / UXD-062): HA jako zwykłe źródło bez automatów (`POST /api/v2/ha/media`, tylko
  `http://`, `source_not_active`, STOP/`no_media`), VoxOneHA 2.0.0 (GEN2, orkiestracja w integracji),
  podział `i2s_switch_*` od niedoborów, stos pętli 12 KiB. Pakiet `VOXONE-GEN2-26-M4G-20270101T163937Z`. Z M4g zostaje:
  - fizycznie — PENDING OWNER: odsłuch komunikatów HA (TTS, dzwonek) i powrotu do radia, brak
    trzasku przy przełączeniach; odbiór ekranu HA na TFT i w panelu; instalacja VoxOneHA 2.0.1
    w prawdziwym HA OWNERA (HACS) z prawdziwym silnikiem TTS — na stanowisku (2.0.13) jednorazowy
    HA core 2026.2.3 na DEV-VM z testową platformą TTS (potok `tts.*` → media_player, stały MP3
    24 kHz mono), nie syntezator mowy;
  - TTS przez `https` z publicznie zaufanym certyfikatem HA (Nabu Casa / Let's Encrypt z domeną) —
    PENDING OWNER z realnym HA (2.0.13 + VoxOneHA 2.0.1). Na stanowisku (GEN2-27): prawdziwe TTS HA
    po http gra i kończy się `finished`, media https z publicznym łańcuchem grają, TTS https przez
    proxy z własnym CA odrzucone `cert_untrusted` z przywróceniem źródła;
  - wybudzenie ze SOFT_STANDBY przez media HA (dawne UX-HA-012) odłożone; DLNA/SD/PAUSE przy
    powrocie — gdy te źródła powstaną (realizuje VoxOneHA);
  - tylko L0 testowany; 8 h soak z HA nie wykonywany (decyzja: bez pełnego 8 h).
- [ ] <a id="g2-upstream"></a> **G2-UPSTREAM** Przy każdej aktualizacji ESP32-audioI2S sprawdzić
  kryteria usunięcia P0–P14 z [rejestru](../third_party/UPSTREAM-AUDIO.md); defekty P2, P4, P5,
  P7, P8, P12 są nadal w upstream master 60148c1. Zgłoszenia upstream tylko po decyzji OWNER.


## VU — następne prace po audycie read-only 2026-11-26


- [ ] <a id="d002"></a> **D002** Po wdrożeniu wspólnej skali i filtracji VU 15/350 ms oraz rzeczywistego 12-pasmowego
  Spectrum L0 zmierzyć na kandydującym firmware obciążenie CPU ESP32-S3 Zero/L0, RAM/PSRAM, zapas stosu AudioTask,
  underflow i wpływ na częściowe odświeżanie SSD1322. Fizycznie potwierdzić pasma sinusami i muzyką, RADIO oraz
  BT RX, brak wskazań po STOP i brak regresji audio. Testy software nie zastępują HIL.
  Kalibracja lokalnego PCM i okna Hann: software PASS 2026-11-28; kontrolowany USB APP/readback/BOOT/READY
  PASS 4/4 na DIN0/S0/M0/L0 2026-11-28. Pomiary sprzętowe nadal PENDING.
  [Pełny zakres i dotychczasowe dowody](HISTORY.md#d002).

- [ ] <a id="d003"></a> **D003** Fizycznie sprawdzić VU podczas PAUSE, STOP, MUTE i LINE oraz przy różnych FPS na M0/L0/S0/DIN0;
  oddzielić aktywny motyw L0 od VU audio. Widoczność ST7796S przy userVolume=0 poprawiona software 2026-11-28;
  kandydat wgrany przez USB na cztery profile 2026-11-28, fizyczny HIL nadal PENDING.
  [Pełny zakres, warunki i dowody](HISTORY.md#d003).


## 0. M0 OTA HIL PENDING


- [ ] <a id="d004"></a> **D004** M0: ustalić przyczynę błędu finalizacji aktualizacji MAIN OTA i ponownie potwierdzić OTA
  w osobnym, kontrolowanym teście. Próba 2026-11-29 zwróciła HTTP 400 `Update.end failed`, chociaż niezależny
  readback nieaktywnego APP1 był bajtowo zgodny z kandydatem. Aktywny APP0 pozostał VALID; ten sam obraz zapisano
  przez USB wyłącznie do APP0, a readback/BOOT/READY/WWW przeszły. Nie traktować zapisanego APP1 jako zaliczonego OTA.
  [Pełny zakres, warunki i dowody](HISTORY.md#d004).


## 1. HIL PENDING (do fizycznego przetestowania przez użytkownika)


- [ ] <a id="d005"></a> **D005** DISPLAY INTEGRATION 2026-11-25: fizycznie potwierdzić pozostałe elementy Compact Hi-Fi 128×64 na
  S0 (oraz zgodnych SSD1309/SH1106/CH1116G), LIVE v5 SSD1322 256×64 na M0, Spectrum ST7796S na L0 i Micro Hi-Fi
  128×32 na DIN0. L0 Spectrum: rzeczywiste PCM/FFT przygotowane 2026-11-27;
  poprawka 2026-11-29 ogranicza transmisję LCD do zmienionych pól/słupków,
  wyrównuje napisy, pokazuje 12 częstotliwości z binów FFT i wygładza ruch.
  Natywne/ASan/UBSan, build L0 i pełny verify PASS; BIN przygotowany bez flash.
  Fizycznie potwierdzić brak migotania, geometrię/etykiety, płynność pasm,
  RADIO/BT RX/STOP oraz koszt CPU/RAM i wydajność LCD.
  S0 Compact Hi-Fi: przygotowanie programowe 2026-11-26 PASS (CORE scroll, clipping, pomijanie
  identycznych klatek, build S0 i pełny verify); kontrolowany USB flash `app1` i krótki zdalny HIL boot/WWW/RADIO/STOP
  2026-11-26 PASS. Fizyczny HIL układu, clippingu, braku migania, nazw źródeł i audio: PASS;
  przewijanie: FAIL, VU: BLOCKED w poprzednim BIN. Po poprawce integracji CORE scroll i aktywacji
  opcjonalnego VU S0 wgrano wspólny BIN 2026-11-26 (APP1, readback/remote HIL PASS); ponowić fizyczny HIL przewijania (obie linie, ustawienia WWW), VU OFF/ON,
  RADIO/BT RX/STOP oraz zapis ustawienia po restarcie; nie uznawać testów software za HIL PASS.
  BIN 2026-11-27 ma APP1/readback/BOOT/READY PASS; bieżący BIN VU/Spectrum/Audio Info z 2026-11-28
  ma APP1/readback/BOOT/READY i zdalne RADIO PCM/STOP PASS. Wymieniony fizyczny HIL trzeba powtórzyć
  dla bieżącego BIN. Właściciel 2026-11-29 zgłosił sporadyczny brak elementów
  M0 SSD1322. Naprawiono invalidację renderera przy opuszczeniu PLAYER i
  wyłączono nakładanie starszych widżetów na LIVE; pełny verify PASS. Nowy BIN M0
  wgrano 2026-11-29 do APP0 z readback/BOOT/READY/WWW PASS. Wymaga fizycznej
  próby wielu przejść PLAYER/menu/źródła oraz potwierdzenia braku migotania.
  [Pełny zakres, warunki i dowody](HISTORY.md#d005).

- [ ] <a id="d006"></a> **D006** DIN0 FIRST BOOT/Recovery: zebrać pełny log od zapisu Wi-Fi przez restart do decyzji wejścia w
  Recovery, ustalić i naprawić przyczynę oraz fizycznie potwierdzić trwały start. Sam `display
  hardware=default-missing` oznacza domyślną konfigurację ekranu i nie identyfikuje przyczyny Recovery. [Pełny
  zakres, warunki i dowody](HISTORY.md#d006).

- [ ] <a id="d007"></a> **D007** UI UNIFICATION ETAP 8/8: po osobnej zgodzie wykonać fizyczny HIL nowego PLAYER Hi-Fi na SSD1322
  256x64 na M0 i L0. Potwierdzić czytelność źródła/EQ/głośności/BT/Wi-Fi, niezależne przewijanie stacji,
  wykonawcy i tytułu, PLAY/PAUSE/STOP, dwuwierszowy bitrate/codec oraz rzeczywiste pionowe VU L/R;
  Unavailable/Stale musi pozostać neutralne. [Pełny zakres, warunki i dowody](HISTORY.md#d007).

- [ ] <a id="d008"></a> **D008** UI UNIFICATION ETAP 7/8: po osobnej zgodzie wykonać fizyczny HIL wybieranego SSD1322 256x64 na
  L0. Potwierdzić ekran na magistrali SPI SCK12/MOSI11, CS10, DC9, zachowanie bez przypisanego GPIO RESET oraz
  współdzielenie magistrali z kartą SD na osobnym CS18. [Pełny zakres, warunki i dowody](HISTORY.md#d008).

- [ ] <a id="d009"></a> **D009** UI UNIFICATION ETAP 6/8: po osobnej zgodzie wykonać fizyczny HIL awarii i poprawnego startu
  backendów: M0/SSD1322, L0/ST7796S, S0/OLED 128x64 oraz DIN0 z `display=none`. Potwierdzić, że błąd ekranu nie
  blokuje bootu, FIRST BOOT ani SECURITY Recovery, status runtime jest `failed`, a po poprawnym restarcie
  właściwy backend wraca do `ready`. [Pełny zakres, warunki i dowody](HISTORY.md#d009).

- [ ] <a id="d010"></a> **D010** UI UNIFICATION ETAP 5/8: po osobnej zgodzie wykonać fizyczną regresję ekranów aktualizacji na
  L0/ST7796S (standard i Yamaha) oraz S0/OLED 128x64, a także potwierdzić brak zmian pozostałych widoków
  M0/SSD1322, DIN0/NONE i TX-only. Mechanicznie przeniesiono trzy istniejące klasy pasków postępu z
  `display.cpp` do `src/displays/display_update_widgets.h`; ich ciała i ślady prymitywów renderujących przed/po
  są identyczne. [Pełny zakres, warunki i dowody](HISTORY.md#d010).

- [ ] <a id="d011"></a> **D011** UI UNIFICATION ETAP 4/8: po osobnej zgodzie wykonać fizyczny HIL zatwierdzania/anulowania stacji
  i szybkich sekwencji NEXT/PREV/STOP na L0, M0, S0 oraz DIN0. Potwierdzić dokładnie jeden PLAY po
  zatwierdzeniu, brak PLAY po anulowaniu, poprawną walidację po zmianie playlisty i powrót karuzeli do PLAYER.
  Renderer nie wykonuje już poleceń Playera ani hooka zmiany metadanych. [Pełny zakres, warunki i
  dowody](HISTORY.md#d011).

- [ ] <a id="d012"></a> **D012** UI UNIFICATION ETAP 3/8: po osobnej zgodzie wykonać fizyczny HIL wspólnego modelu danych audio na
  L0/ST7796S, M0/SSD1322 i S0/OLED 128x64. Potwierdzić RADIO MP3/AAC/FLAC, BT i DLNA oraz PLAY/PAUSE/STOP,
  zmianę źródła, brak metadanych i brak fikcyjnych parametrów. Wartości nieznane albo nieaktualne po STOP nie
  mogą pozostać na ekranie. Projekcja informacji audio i bitrate FLAC: software PASS 2026-11-28;
  USB APP/readback/BOOT/READY PASS 4/4, zdalne RADIO PCM/STOP PASS 4/4. Fizyczny HIL informacji
  audio i pozostałych źródeł nadal PENDING. [Pełny zakres, warunki i dowody](HISTORY.md#d012).

- [ ] <a id="d013"></a> **D013** UI UNIFICATION ETAP 2/8: po osobnej zgodzie wykonać fizyczny HIL rozdzielenia
  SUPPORTED/IMPLEMENTED/ACTIVE: M0 SSD1322, L0 ST7796S, S0 małe OLED i DIN0 bez ekranu. Potwierdzić raport
  inicjalizacji/fallbacku, zachowanie zapisanych wyborów i blokadę niedostępnych backendów w WWW. Ten etap nie
  wdraża firmware ani nowych sterowników. Dowody software:
  `/home/piotrek/voxone-hil/VOXONE-UI-BACKENDS-STAGE2-20261121/`. [Pełny zakres, warunki i
  dowody](HISTORY.md#d013).

- [ ] <a id="d014"></a> **D014** M0 SSD1322 UI (2026-11-21): FIRMWARE HIL PASS po zatwierdzonym wdrożeniu wyłącznie APP0; wizualny
  PHYSICAL HIL nadal PENDING. BIN SHA `e926e7274cd0f7ba786179010c213028920a18edef2fe84db4345e0a122e083c`. Pełny
  preflight, dwa backupy, świeży prewrite i readback 16 MiB PASS; wszystkie bajty poza BIN bez zmian. BootId
  `3b9d8102`, ready=true, WWW verified, input=none/audio=none, HTTP obu hostów i WS PASS. [Pełny zakres, warunki
  i dowody](HISTORY.md#d014).

- [ ] <a id="d015"></a> **D015** M0 Recovery KEY / GPIO39: fizycznie potwierdzić świadome KEY->GND przy starcie i prawidłowe
  wejście do Recovery; ten test nadal niewykonany. INPUT_PULLUP wdrożone wyłącznie APP0 2026-11-21, BIN SHA
  `aadf86604586fed4b6b17b6f22acf5875f9f922e4063b1510300b83535ee3e91`. [Pełny zakres, warunki i
  dowody](HISTORY.md#d015).

- [ ] <a id="d016"></a> **D016** M0 FIRST BOOT / SSD1322 / BT (2026-11-20): SOFTWARE PASS, PHYSICAL HIL PENDING. Pełny
  `tools/verify.ps1`: `RESULT: PASS`, exit 0; 197 testów natywnych, sanitizery, sześć scenariuszy Chromium,
  buildy L0/M0/S0/DIN0/TX-only i walidacja pełnych obrazów. Dodatkowo PASS renderer SSD1322 oraz rzeczywisty
  SPIFFS z fault injection na kopii zrzutu. [Pełny zakres, warunki i dowody](HISTORY.md#d016).

- [ ] <a id="d017"></a> **D017** Domknąć finalizację L0 RC2 niezależnym odsłuchem albo pomiarem rzeczywistego wyjścia audio oraz
  zamrozić jeden binarny kandydat do dalszej promocji. Preflight po migracji potwierdził 10/10 unikalnych portów
  USB oraz brak disconnect/reset podczas ponad 3 h obciążenia. [Pełny zakres, warunki i
  dowody](HISTORY.md#d017).

- [ ] <a id="d018"></a> **D018** Po VOXONE-STABILIZE-03 fizycznie potwierdzić na L0/S0 szybkie zmiany
  Tone/Bass/Middle/Treble/presetów i Balance podczas PCM, STOP oraz zmian źródła/sample rate i ponownego PLAY.
  Sprawdzić odsłuchowo przejścia bez dodatkowych trzasków, underflow, CPU i zapas stosu AudioTask. [Pełny
  zakres, warunki i dowody](HISTORY.md#d018).

- [ ] <a id="d019"></a> **D019** Po VOXONE-STABILIZE-02 fizycznie potwierdzić na L0/S0 STOP przy pełnej kolejce, podczas
  ConnectTask i reconnect oraz przy zmianie źródła; starsze PLAY/NEXT/PREV nie mogą ponownie uruchamiać audio.
  Sprawdzić FIFO szybkich NEXT/PREV, jawne odrzucanie przeciążenia WWW i regresję HA/DLNA/Local/BT. [Pełny
  zakres, warunki i dowody](HISTORY.md#d019).

- [ ] <a id="d020"></a> **D020** Po VOXONE-STABILIZE-01B.2B fizycznie potwierdzić Hardware REST na L0/S0: POST `202` → `saved` z
  zapisaną konfiguracją i `restartRequired`, trwałość pojedynczego rekordu NVS, błąd zapisu i ponowienie,
  sesje/Origin oraz kolejność względem WS/HA/Theme/Power. Zapis nie może automatycznie restartować urządzenia
  ani aktywować nowego mapowania GPIO. Osobno, po zgodzie na restart, sprawdzić zastosowanie wyboru sprzętu.
  [Pełny zakres, warunki i dowody](HISTORY.md#d020).

- [ ] <a id="d021"></a> **D021** Po VOXONE-STABILIZE-01B.2A fizycznie potwierdzić Power REST na L0/S0: GET bieżącego trybu, POST
  `202` → `saved`, trwałość i ponowienie po błędzie NVS, sesje/Origin oraz brak restartów `async_tcp`. Zapis
  preferencji nie może sam wywołać standby ani przełączenia przekaźnika. Testy programowe używają symulowanego
  HTTP/NVS, bez sterowania fizycznym zasilaniem. [Pełny zakres, warunki i dowody](HISTORY.md#d021).

- [ ] <a id="d022"></a> **D022** Po VOXONE-STABILIZE-01B.1 fizycznie potwierdzić na L0/S0 zapis HA name i display theme przez REST
  `202` → odczyt wyniku operacji: oczekiwanie, trwałość ustawień, izolację sesji, anulowanie po wygaśnięciu
  uprawnień, kolejność z ustawieniami WS i brak restartów `async_tcp`. Testy natywne używają symulowanego
  HTTP/NVS i nie zastępują HIL ani pomiaru stosu. [Pełny zakres, warunki i dowody](HISTORY.md#d022).

- [ ] <a id="d023"></a> **D023** Po VOXONE-STABILIZE-01A (wraz z otwartym HIL VOXONE-WWW-AUDIO-CONFIG-CRASH-FIX-1) fizycznie
  potwierdzić na L0/S0 zwykłe ustawienia WebSocket (barwa, balance, startup, jasność, encoder/flip,
  timeouty/scroll, interwały czasu, HA discovery, LINE OUT i VU): kolejność przyjętych zmian i szybkich
  presetów/Bass/Middle/Treble, trwałość po restarcie, brak przedwczesnego potwierdzania zapisu i restartów
  `async_tcp`. [Pełny zakres, warunki i dowody](HISTORY.md#d023).

- [ ] <a id="d024"></a> **D024** Po VOXONE-HLS-MEMORY-SAFETY-1 fizycznie potwierdzić na L0 i S0 odtwarzanie HLS z absolutnymi i
  względnymi URL wariantów oraz segmentów, w tym playlistą bazową zakończoną `/`, bez regresji przełączania i
  ponawiania strumienia; po VOXONE-TS-PARSER-SAFETY-1/2/3 objąć ten HIL również standardowymi segmentami
  AAC-in-TS z PAT/PMT zawierającymi pola adaptacyjne, ciągłością wielu segmentów oraz rzeczywistą telemetrią
  AAC, bitrate i sample rate. [Pełny zakres, warunki i dowody](HISTORY.md#d024).

- [ ] <a id="d025"></a> **D025** Po VOXONE-WWW-NEXT-PREV-STACK-FIX-1 fizycznie potwierdzić na L0 przełączanie NEXT/PREV z WWW, w
  tym zawijanie pierwsza/ostatnia i szybką sekwencję poleceń, bez restartu `async_tcp`, utraty kolejności ani
  błędnego zapisu wybranej stacji. [Pełny zakres, warunki i dowody](HISTORY.md#d025).

- [ ] <a id="d026"></a> **D026** Zweryfikować przycisk zasilania na L0 (GPIO42) i S0 (GPIO3): krótki klik (Wakeup/Mute albo Home z
  Menu/karuzeli), dwuklik otwierający Menu Główne wyłącznie z Playera oraz długie naciśnięcie uruchamiające
  shutdown wyłącznie z Playera; potwierdzić, że dwuklik enkodera z Playera otwiera Wybór Źródła jednakowo na TFT
  i OLED; zgodnie z UI-019 długie naciśnięcie enkodera/SW2 w zwykłym Menu ma nie wykonywać akcji, a POWER
  zachowuje osobną obsługę; sprawdzić niezależny timeout Menu UI-020-B (domyślnie 10 s), timeout Listy Stacji
  i transportu BT oraz restart odliczania przez lokalne gesty; sprawdzić nawigację enkoderem bez zmiany
  głośności przy otwartej karuzeli, klik wyboru, dwuklik cofania o poziom oraz zachowane wyjście długim
  kliknięciem z karuzeli Źródeł/DLNA/SD,
  renderowanie hierarchii bez tekstowych wskaźników `>` na TFT/OLED, sekwencję wyłączania „Do widzenia!” z
  natychmiastowym zatrzymaniem audio, płynne odświeżanie Menu, kontekstową belkę Menu na TFT, wygaszenie ekranu
  z ochroną OLED oraz tryby enkodera NORMAL/REVERSED (w tym obrót z wciśniętym przyciskiem i synchronizację
  ustawienia pomiędzy WWW a Menu), głośność po wybudzeniu ze Standby dla `Startup Volume` ustawionego na wartość
  stałą oraz „Ostatnia” (wraz z brakiem trzasku przy odblokowaniu DAC), kontekstowe karuzele po długim
  kliknięciu w trybie NORMAL oraz nakładkę głośności po długim kliknięciu w trybie REVERSED, a także
  transakcyjny ekran „Zapisać zmiany?” na TFT/OLED: zapis przez TAK, pełne przywrócenie wyglądu i ustawień przez
  NIE oraz natychmiastowe wyjście, gdy nie ma zmian; dodatkowo sprawdzić polskie znaki w nazwach stacji i
  metadanych ICY/DLNA/ID3, wyśrodkowanie kontekstowej belki i wielokropki długich nazw na L0 oraz brak migotania
  przy zmianie metadanych/Wi-Fi na TFT i przewijaniu na OLED S0; ocenić widoki stacji, DLNA, Źródła i Menu:
  wspólną centralną prezentację Menu i Stacji (nagłówek, jedna duża pozycja, licznik) na TFT L0
  i OLED S0 zgodnie z UI-019; potwierdzić płynne przewijanie długich
  nazw źródeł (w szczególności „Home Assistant”) zamiast wielokropka oraz poprawne ikony WEB, BT, HA, DLNA
  i SD w dolnej belce Playera na TFT/OLED; dla pustych list DLNA/Źródła potwierdzić wyśrodkowany napis „Brak
  elementów” oraz działające wyjście dwuklikiem (Back) i długim kliknięciem (Home); po zimnym starcie L0
  potwierdzić wzrokowo pełne przejście TFT z logo do widoku Playera (zdalny most nie ma podłączonej kamery).
  [Pełny zakres, warunki i dowody](HISTORY.md#d026).

- [ ] <a id="d027"></a> **D027** Na L0 z rzeczywiście sparowanym i odtwarzającym telefonem potwierdzić słyszalny dźwięk Bluetooth
  po wyborze źródła, niezerowy transfer I2S do DAC także przy opóźnionym stanie AVRCP, synchronizację ustawionej
  głośności oraz zachowanie MUTE; sprawdzić brak słyszalnych ubytków przy krótkiej kontencji I2S, zamknięcie
  toru po fizycznym zatrzymaniu PCM i ograniczenie restartów I2S1 do pięciu kolejnych nieudanych prób. [Pełny
  zakres, warunki i dowody](HISTORY.md#d027). GEN2 2.0.11 (HIL L0, BlueALSA): niezerowy tor I2S → DAC
  zmierzony cyfrowo (wejście −6 dBFS, wyjście zależne od głośności, MUTE 0), zamknięcie toru po zatrzymaniu
  PCM i rozłączeniu; słyszalność, prawdziwy telefon i krótka kontencja I2S — PENDING OWNER (limit restartów
  I2S1 to zachowanie GEN1, w GEN2 tor otwiera się na nowo przy każdym połączeniu).

- [ ] <a id="d028"></a> **D028** Fizycznie przetestować media z Home Assistant jako pasywne źródło `SOURCE_HA`: metadane
  title/artist i `N/A` zamiast bitrate na TFT/OLED, odrzucenie mediów przy innym źródle i w standby, pozostanie
  na HA po EOF oraz po historycznym `return_to_previous=true`, bez powrotu do wcześniejszego źródła; sprawdzić STOP. [Pełny zakres, warunki i
  dowody](HISTORY.md#d028).

- [ ] <a id="d029"></a> **D029** Fizycznie zweryfikować na DIN0 wspólny pinout bazy Zero odziedziczony z S0: I2S
  `BCLK5/DOUT6/LRC4`, enkoder `A9/B8/KEY7`, I2C `SDA1/SCL2` oraz przycisk zasilania GPIO3. Offline przygotowano
  zweryfikowany pełny obraz DIN0 N4R2. Operator zatwierdził nową mapę BT jak S0: UART RX44/TX43, I2S RX
  BCLK11/WS12/DATA13. [Pełny zakres, warunki i dowody](HISTORY.md#d029).

- [ ] <a id="d030"></a> **D030** Fizycznie podłączyć i przetestować przekaźnik dla trybu Hard Power. [Pełny zakres, warunki i
  dowody](HISTORY.md#d030).

- [ ] <a id="d031"></a> **D031** Sprawdzić na L0 i S0 tryb LINE OUT: stały poziom wyjścia wyznaczony przez istniejące „Max głośność” (bez osobnego ustawienia i rekordu NVS poziomu LINE), napis
  `LINE`, konfigurację w WWW i menu oraz automatyczny AVRCP Absolute Volume z rzeczywistym źródłem Bluetooth.
  Potwierdzić MUTE, ochronę anti-pop, brak zmiany normalnej nastawy od zwykłego VOL w LINE oraz brak regresji AVRCP.
  [Pełny zakres, warunki i dowody](HISTORY.md#d031).

- [ ] <a id="d032"></a> **D032** Na L0 przywrócić odpowiedź fizycznej karty microSD po hard resecie (`CMD0` nie odpowiada przy 4
  MHz/1 MHz także wtedy, gdy montowanie odbywa się przed inicjalizacją ST7796S), a następnie potwierdzić
  słuchowo odtwarzanie i stabilność po wdrożeniu blokady FAT/SPI oraz odczytów SD w paczkach 1–4 KiB. HIL R3
  2026-12-04: po kontrolowanym restarcie USB karta zamontowała się przy 4 MHz i zwróciła listę 16 pozycji, ale
  dwa żądania PLAY nie dały PCM; odrębny cold/power-cycle i odsłuch nadal wymagane.
  [Pełny zakres, warunki i dowody](HISTORY.md#d032).

- [ ] <a id="d033"></a> **D033** Dokończyć fizyczny test DLNA na `minidlna`: sprawdzić wykrywanie i przełączanie co najmniej dwóch
  serwerów w panelu WWW oraz kontynuację katalogu po naturalnym EOF bez zmiany źródła; na urządzeniu sprawdzić nawigację
  enkoderem, klik folderu lub utworu, dwuklik do katalogu nadrzędnego oraz płynność renderowania na TFT i OLED;
  historyczny bloker nieobecnego Windows wymaga ponownej oceny: HIL R3 2026-12-04 wykrył równocześnie OMV MiniDLNA
  i Windows WMPNSS na DIN0/M0/L0, lecz nie testował odtwarzania z Windows; na Windows WMPNSS potwierdzić wybór zasobu
  MP3/FLAC/AAC zamiast okładki JPEG lub WMA, poprawne długie URL z encjami XML bez OOM, nagłówek `User-Agent:
  VoxOne/<wersja>`, odtwarzanie po przekierowaniu 302 oraz poprawne WWW/PWA po restarcie. [Pełny zakres, warunki
  i dowody](HISTORY.md#d033).

- [ ] <a id="d034"></a> **D034** Po implementacji DSPmini przetestować posiadany moduł ADAU1701, w tym crossover, Parametric EQ,
  subwoofer i Loudness. [Pełny zakres, warunki i dowody](HISTORY.md#d034).

- [ ] <a id="d036"></a> **D036** Po implementacji W5500 sprawdzić Ethernet na SPI3 profilu L0 pod obciążeniem audio. [Pełny
  zakres, warunki i dowody](HISTORY.md#d036).

- [ ] <a id="d037"></a> **D037** Po dodaniu wyjścia klasy D zweryfikować poziomy i mute z rzeczywistą zewnętrzną końcówką mocy.
  Planowana funkcja nowej generacji (opcja AMP_ENABLE), dziś nieobsługiwana; bez wyboru konkretnego układu. [Pełny zakres, warunki i dowody](HISTORY.md#d037).

- [ ] <a id="d038"></a> **D038** Po implementacji VoxOnePilot sprawdzić ESP32-C3 z WebSocket i odbiornikiem IR. [Pełny zakres,
  warunki i dowody](HISTORY.md#d038).

- [ ] <a id="d039"></a> **D039** Po implementacji VoxOneBT sprawdzić naprzemienne tryby A2DP RX/TX.
  Audyt 2026-11-28: obecna wiązka I2S prowadzi tylko VoxOneBT → MAIN; zdalny test
  TX wymaga najpierw potwierdzonej drogi PCM MAIN → VoxOneBT i odbiornika A2DP Sink.
  [Pełny zakres, warunki i dowody](HISTORY.md#d039).

- [ ] <a id="d040"></a> **D040** Po dodaniu LCD ST7920 sprawdzić renderowanie i obsługę urządzenia na tym ekranie. [Pełny zakres,
  warunki i dowody](HISTORY.md#d040).

- [ ] <a id="d041"></a> **D041** Po wdrożeniu Snapcast sprawdzić słyszalną synchronizację kilku urządzeń z serwerem OMV. [Pełny
  zakres, warunki i dowody](HISTORY.md#d041).


## 2. Wersja 1.2.0 (UI / UX / Sterowanie)


- [ ] <a id="d042"></a> **D042** Dodać trzeci tryb enkodera „Tylko stacje” (bez regulacji głośności) oraz zapewnić jego poprawne
  zachowanie z LINE OUT dla wszystkich trybów enkodera. [Pełny zakres, warunki i dowody](HISTORY.md#d042).

- [ ] <a id="d043"></a> **D043** Rozbudować działający szkielet Menu na TFT i OLED o pełne ekrany konfiguracji oraz odczyt i zapis
  ustawień; zachować obsługę enkoderem. [Pełny zakres, warunki i dowody](HISTORY.md#d043).

- [ ] <a id="d044"></a> **D044** Dodać docelowe widoki `HOME`, `STATIONS`, `SETTINGS`, `UPDATE` i `STANDBY`, zachowując
  kontekstową górną belkę i układy TFT/OLED. [Pełny zakres, warunki i dowody](HISTORY.md#d044).

- [ ] <a id="d045"></a> **D045** Dodać lokalną konfigurację Wi-Fi za pomocą enkodera i ekranu urządzenia. [Pełny zakres, warunki i
  dowody](HISTORY.md#d045).

- [ ] <a id="d046"></a> **D046** Zintegrować VoxOnePilot na ESP32-C3: obsłużyć sterowanie przez WebSocket oraz odbiór poleceń z
  pilota IR. [Pełny zakres, warunki i dowody](HISTORY.md#d046).

- [ ] <a id="d047"></a> **D047** Po przejściu panelu na HTTPS dodać Service Workera i tryb offline do wdrożonego manifestu
  instalacyjnego PWA; nie rejestrować Service Workera przy obecnym transporcie HTTP. [Pełny zakres, warunki i
  dowody](HISTORY.md#d047).

- [ ] <a id="d048"></a> **D048** Dodać opcjonalną obsługę ekranu LCD ST7920 w późniejszym etapie rozwoju. [Pełny zakres, warunki i
  dowody](HISTORY.md#d048).


## 3. Wersja 1.3.0+ (Audio / Sprzęt / Sieć)


- [ ] <a id="d049"></a> **D049** Spectrum: zmierzyć na urządzeniu koszt
  AudioTask prawdziwego 12-pasmowego analizatora PCM/FFT (część programowa
  została wykonana i zweryfikowana). [Pełny zakres i dowody](HISTORY.md#d049).

- [ ] <a id="d050"></a> **D050** Fizycznie zakwalifikować I2C M0/DIN0 przy 400 kHz: potwierdzić model modułu, adres,
  pull-upy/poziomy, przebiegi SDA/SCL i stabilność pod obciążeniem. Deskryptory korzystają już z
  `I2CFREQ_HZ=400000UL` baz DevKit/Zero zamiast błędnych 4 MHz; Config v7 nie przechowuje zegara ani GPIO. DIN0
  używa runtime OLED, M0 domyślnie SPI SSD1322 (bez transferów I2C wyświetlacza). Testy software nie
  potwierdzają fizycznego timingu. [Pełny zakres, warunki i dowody](HISTORY.md#d050).

- [ ] <a id="d051"></a> **D051** Fizycznie potwierdzić pinout M0 po migracji na wspólną bazę ESP32-S3 N16R8 DevKit i zmianie
  domyślnego wyświetlacza na SSD1322 oraz uzupełnić `AMP_ENABLE` i `MUTE/XSMT` dla L0, S0, M0 i DIN0. Offline
  przygotowano zweryfikowany pełny obraz M0; kandydat programowo włącza BT RX na zatwierdzonej mapie jak L0:
  UART RX15/TX16, I2S RX BCLK1/WS2/DATA17. [Pełny zakres, warunki i dowody](HISTORY.md#d051).

- [ ] <a id="d052"></a> **D052** DSPmini: obsłużyć ADAU1701 przez I2C, dodać konfigurację do WWW oraz Parametric EQ, Crossover,
  wyjście subwoofera, Loudness i AutoEQ; wykorzystać posiadany moduł do testów HIL. [Pełny zakres, warunki i
  dowody](HISTORY.md#d052).

- [ ] <a id="d053"></a> **D053** W5500 Ethernet: dodać obsługę przewodowego internetu na profilu L0 przez dedykowaną magistralę
  SPI3. [Pełny zakres, warunki i dowody](HISTORY.md#d053).

- [ ] <a id="d054"></a> **D054** Uzupełnić Multi-DLNA o opcjonalne ręczne adresy IP oraz osobny wybór aktywnego serwera
  bezpośrednio w menu urządzenia. [Pełny zakres, warunki i dowody](HISTORY.md#d054).

- [ ] <a id="d056"></a> **D056** A2DP Transmitter: dodać naprzemienne tryby RX/TX w VoxOneBT, bez ich jednoczesnej pracy.
  Preflight 2026-11-29 BLOCKED dla obecnych stanowisk: profile potwierdzają tylko
  I2S VoxOneBT GPIO18/19/23 → MAIN I2S1 RX. Kandydat bez zmiany pinów MAIN:
  rozgałęzić I2S0 DAC MAIN `BCLK5/WS6/DATA4` (M0/L0) albo `BCLK5/WS4/DATA6`
  (S0/DIN0) trzema nowymi przewodami do osobnych wejść VoxOneBT, np.
  `BCLK25/WS26/DIN27` przy potwierdzeniu wyprowadzeń Wemos D1 mini ESP32.
  Zmierzyć ciągłość, poziomy, obciążenie dwóch odbiorników i PCM stereo; w TX
  VoxOneBT musi być slave RX, a obecne wyjścia 18/19/23 wyłączone. Dopiero po
  tym zatwierdzić piny, DMA/bufory i rollback, implementować A2DP Source, discovery,
  bezpieczny wybór odbiornika, przełączanie ról, timeouty i underflow.
  [Pełny zakres, warunki i dowody](HISTORY.md#d056).

- [ ] <a id="d057"></a> **D057** Dodać wyjście do zewnętrznej końcówki mocy klasy D i opisać wymagania profili sprzętowych.
  Planowana funkcja nowej generacji (opcja AMP_ENABLE), dziś nieobsługiwana; bez wyboru konkretnego układu. [Pełny
  zakres, warunki i dowody](HISTORY.md#d057).

- [ ] <a id="d058"></a> **D058** Multiroom: dodać klienta Snapcast i zsynchronizowane odtwarzanie na wielu urządzeniach z
  wykorzystaniem serwera OMV. [Pełny zakres, warunki i dowody](HISTORY.md#d058).

- [ ] <a id="d059"></a> **D059** Zaprojektować przyszłe rewizje sprzętowe L1, M1, S1 i DIN1. [Pełny zakres, warunki i
  dowody](HISTORY.md#d059).

- [ ] <a id="d060"></a> **D060** Ocenić i opisać zakres większego wariantu VoxOne XL. [Pełny zakres, warunki i
  dowody](HISTORY.md#d060).

- [ ] <a id="d061"></a> **D061** FLAC Optimization: przeprowadzić test HIL strumieni FLAC o wysokim bitrate i ocenić liczniki
  underflow/minimum zapełnienia; przy migracji na framework budowany ze źródeł ustawić kompilacyjne
  `TCP_WND=32768` i `TCP_RECVMBOX_SIZE=32` (obecny Arduino Core 2 używa prekompilowanego lwIP). [Pełny zakres,
  warunki i dowody](HISTORY.md#d061).


## 4. Backlog / Inne


- [ ] <a id="d062"></a> **D062** Przed kolejnym publicznym checkpointem GitHub usunąć z drzewa wydania prywatne raporty HIL,
  bezwzględne ścieżki operatora, rzeczywiste identyfikatory urządzeń i domyślne adresy instalacji. Osobno
  zdecydować, czy już opublikowane historyczne commity z takimi danymi wymagają kontrolowanego przepisania
  historii; do tego czasu nie wypychać przygotowywanej gałęzi audytowej. [Pełny zakres, warunki i
  dowody](HISTORY.md#d062).
  Stan po VOX-REL-02 (2026-12-25): niepubliczny zakres `c6e67ee..main` przepisany, rzeczywiste MAC, adresy
  LAN i numery seryjne USB w `docs/` i `test/` zastąpione syntetycznymi; dokumentacja w HEAD używa tylko
  wartości syntetycznych ([HISTORY](HISTORY.md#rel02-sanitizacja), tabela stary → nowy SHA). Publiczna
  historia do `c6e67ee` nadal zawiera dawne dane (bez przepisywania). Pozostaje: 27 raportów HIL w
  `reports/` z identyfikatorami i ścieżkami operatora (już publiczne, zachowane bez zmian); domyślne
  wartości stanowiska w `scripts/m0_flash_backup.py` i `scripts/security_enforce_hil.py` (już publiczne;
  wymagają zmiany kodu na prywatny rejestr); bezwzględne ścieżki operatora w 8 dokumentach i 2 skryptach;
  osobna decyzja o przepisaniu już opublikowanej historii. Znany dług dla danych już publicznych; nie blokował
  pierwszego pushu (VOX-REL-03).

- [ ] <a id="d063"></a> **D063** Wyjaśnić historyczny problem ścieżki Raspberry -> M0 (timeout TCP, ARP FAILED), jeśli powróci:
  zebrać równoczesne GET bez proxy i ARP/TCP obu hostów oraz log routera. Nie traktować braku odpowiedzi jednego
  hosta jako globalnej niedostępności M0. Późniejsze odczyty DEV-VM i Raspberry potwierdziły IP 192.0.2.19,
  MAC M0 i ready=true; brak dowodu winy proxy. [Pełny zakres, warunki i dowody](HISTORY.md#d063).

- [ ] <a id="d064"></a> **D064** Wyjaśnić różnicę obsługi WWW na starym M0: GET `/` przez urllib przekierowuje do `/voxone.html`,
  po czym zwraca 404; bezpośredni curl `/voxone.html` zwraca 200/gzip, a runtime WWW integrity=verified. Nie
  utożsamiać tego z uszkodzeniem SPIFFS; porównać nagłówki/negocjację. Dowody:
  `VOXONE-M0-FINAL-GPIO39-20261120/` poza repozytorium. [Pełny zakres, warunki i dowody](HISTORY.md#d064).

- [ ] <a id="d065"></a> **D065** WWW `variables.js`: naprawić potwierdzone obcięcie odpowiedzi do 169 B przez `nsBuf[BUFLEN=170]`
  w `handleVariablesJs`. READ-ONLY na M0 2026-11-20 zwrócił brak końcowego `playMode`; zachować bezpieczne
  rozmiary stosu async_tcp i dodać test kompletności odpowiedzi dla AP/STA. Dowód:
  `VOXONE-M0-FIRSTBOOT-BT-DISPLAY-20261120/variables.js.txt` poza repo. [Pełny zakres, warunki i
  dowody](HISTORY.md#d065).

- [ ] <a id="d066"></a> **D066** Dokończyć fizyczną kwalifikację M0_BT/DIN0_BT z MAIN, PCM i audio. Aktualizacja M0 2026-11-21:
  UART PROTO2 i A2DP Source BlueALSA PASS; peer 02:00:00:00:00:0A, jeden WAV 10 s, SBC stereo 48 kHz, aplay exit
  0. BootId 0c0bb4c3 bez zmian, ready=true; po teście A2DP rozłączone. [Pełny zakres, warunki i
  dowody](HISTORY.md#d066).

- [ ] <a id="d067"></a> **D067** Zakwalifikować rzeczywisty prywatny transfer bridge → Proxmox → OMV: potwierdzić konta, ścieżki,
  klucze obu hostów, klucz klienta i niezależne trwałe nośniki. Adapter SSH z Proxmox jako jump hostem jest
  zaimplementowany i objęty testem VERIFY → zdalny odbiorca → restore-preflight bez sieci/portów; nie wymaga NFS
  na Raspberry. [Pełny zakres, warunki i dowody](HISTORY.md#d067).

- [ ] <a id="d068"></a> **D068** WWW/Config — dodać scenariusz Power REST do Chromium. Formularz i kontrakt 202 są objęte
  celowanym testem Node. HA/theme/Hardware oraz sześć istniejących widoków Chromium przeszły pełny verify
  2026-11-20; runner czeka na rzeczywisty wynik asercji przy niezmienionym limicie 60 s, a mock Hardware
  sprawdza 202/pending/saved, readback i brak restartu. Dowody: VOXONE-M0-FINAL-BLOCKERS-20261120/; testy nie
  zastępują HIL. [Pełny zakres, warunki i dowody](HISTORY.md#d068).

- [ ] <a id="d069"></a> **D069** MPEG-TS PSI: dodać weryfikację CRC32 PAT/PMT, poprawnie ignorować duplikaty continuity counter
  podczas składania sekcji wielopakietowych oraz zastąpić albo formalnie uzasadnić limit pierwszych czterech PID
  PMT wraz z wyborem programu; zachować ograniczone bufory i testy ASan/UBSan. [Pełny zakres, warunki i
  dowody](HISTORY.md#d069).

- [ ] <a id="d070"></a> **D070** HLS: dodać testy integracyjne rzeczywistego `Audio::parsePlaylist_M3U8` (nie tylko resolvera)
  oraz kontrolowaną obsługę nieprawidłowych i niekompletnych URL, `#EXTINF` bez następnego URL i rozdzielenie
  błędu playlisty od prawidłowego braku nowego segmentu. [Pełny zakres, warunki i dowody](HISTORY.md#d070).

- [ ] <a id="d071"></a> **D071** HLS/MPEG-TS: dodać pełny test integracyjny ścieżki `Audio::loop()` → `httpPrint()` →
  `parsePlaylist_M3U8()` → `processWebStreamTS()` → rzeczywisty `InBuff`/dekoder oraz zachowania Playera i
  SourceManagera. [Pełny zakres, warunki i dowody](HISTORY.md#d071).

- [ ] <a id="d072"></a> **D072** HLS: zweryfikować i w razie potrzeby skorygować 10-sekundowy timeout transportu, gdy w `InBuff`
  nadal są dostępne dane audio lub dekoder wywiera backpressure; dodać regresję wykluczającą fałszywy
  STOP/reconnect bez maskowania rzeczywistego braku postępu transportu. [Pełny zakres, warunki i
  dowody](HISTORY.md#d072).

- [ ] <a id="d073"></a> **D073** HLS: zastąpić zgodnościowe łączenie URL pełnym rozwiązywaniem referencji według RFC 3986 oraz
  jawnie ograniczyć schematy do HTTP/HTTPS, zabezpieczając `httpPrint` przed błędnym lub niezgodnym schematem.
  [Pełny zakres, warunki i dowody](HISTORY.md#d073).

- [ ] <a id="d074"></a> **D074** GPL / yoRadio: przeprowadzić analizę prawną i w razie potrzeby usunąć zależności. [Pełny zakres,
  warunki i dowody](HISTORY.md#d074).


## DIN0 — korekta domyślnego profilu


- [ ] <a id="d075"></a> **D075** Dokończyć fizyczny HIL DIN0 FIRST BOOT/Recovery, wariantu bez ekranu i przycisków oraz testowego SSD1306 128×32 z 3×SW GPIO9/8/7 i POWER GPIO3. Na poprzednim BIN użytkownik potwierdził PLAYER OLED, POWER, SW3 PLAY/STOP, powitanie, pożegnanie i brak migotania. Stwierdził błędy SW1/SW2 (stacje zamiast głośności), czarny MENU/Źródła i niezgodny cykl scroll. Kandydat naprawy ma 211 testów natywnych, ASan/UBSan i `verify.ps1: RESULT: PASS`; DIN0 APP SHA `926bd5db08c435e49606683817d2c5e04351933caf6292557150aaa9240ead73`. Kontrolowany USB flash do APP0, `verify_flash`, readback oraz BOOT/READY/WWW PASS 2026-11-27. Na tym BIN fizycznie PASS: 3×SW głośność −/+ w PLAYER i nawigacja w MENU, widoczny MENU i karuzela Źródeł z licznikiem x/y oraz Micro Hi-Fi scroll z pauzą początkową, przewijaniem i pauzą końcową. Bieżący BIN VU/Spectrum/Audio Info wgrano 2026-11-28; USB/readback/BOOT/READY i zdalne RADIO PCM/STOP PASS, a obserwacje ekranu i wejść na tym BIN wymagają potwierdzenia. Nadal potwierdzić powrót/powtarzanie scrollu, FIRST BOOT/Recovery/UPDATE, STOP/zmiany źródeł i zachowanie po restarcie; osobno przetestować runtime default `display=none`, `input=none`. [Rozdzielenie stanów](HARDWARE_TARGETS.md#din0--stanowisko-cel-i-aktualny-kod).


## USB — przełączenie po B1


- [ ] <a id="d076"></a> **D076** Po offline B2.2 wdrożyć na bridge minimalny adapter wykonawczy bez prywatnego rejestru; przypiąć runtime i klucz publiczny, zintegrować klientów ROM/SPIFFS, zaktualizować pakiet preflight oraz zamknąć obejście przez stare skrypty i bezpośredni dostęp `dialout` w osobnym etapie administracyjnym. Potwierdzić HIL reenumeracji, utraty SSH i readbacku przed produkcyjnym zapisem. B2 potwierdziło zdalnie 10/10 ról bridge i 0 niezgodności; DEV-VM ma poprawnie 0 ról. W osobnym B3, po sprawdzeniu zależności skryptów oraz powiązań manifestów z właściwymi wersjami rejestru, usunąć identyfikatory instalacji z publicznego `docs/DEV_USB_PORTS.json` i dokumentacji. Zachować archiwalne SHA bez rekonstrukcji brakującego SHA DIN0; brak formalnego manifestu ROM nadal blokuje uznanie historycznego backupu za zweryfikowany. [Kontrakt adaptera](BRIDGE_EXECUTOR.md).


## PLAYER — wspólne nazwy źródeł


- [ ] <a id="d077"></a> **D077** Fizycznie potwierdzić na dostępnych profilach DIN0/S0/M0/L0 wspólne nazwy źródeł w karuzeli i pustym PLAYER po wyborze źródła oraz po STOP: brak poprzednich metadanych i pozostałych pikseli, prawdziwe metadane po PLAY, nazwa `BT_NAME` od VoxOneBT w polu artysty tylko gdy jest dostępna. Sprawdzić ograniczenie karuzeli do capabilities danego profilu. Zdalnie 2026-11-26: RADIO/BT/HA i dostępne DLNA/AUX/SD przełączają się oraz wracają do RADIO STOP na czterech profilach; S0/M0/L0 mają realne metadane podczas PLAY. DIN0 nie ma zapisanych stacji, więc jego RADIO PLAY jest BLOCKED. BIN DIN0 PHYSICAL HIL FIX z 2026-11-27 ma USB/BOOT/READY PASS i fizycznie widoczną karuzelę Źródeł z licznikiem x/y; nazwy źródeł, metadane, BT z połączonym peerem oraz pozostałe próby D077 pozostają PENDING. Zdalny HIL innych profili nie zastępuje obserwacji ich ekranów.


## Wspólny cykl HIL czterech profili


- [ ] <a id="d078"></a> **D078** Dokończyć fizyczny i brakujący zdalny HIL wspólnego BIN ekranów systemowych z 2026-11-27 na DIN0/S0/M0/L0. Software PASS: 211 testów natywnych, ASan/UBSan, pełny `tools/verify.ps1: RESULT: PASS`, cztery BIN-y i pełne obrazy. USB FLASH PASS w kolejności S0/DIN0/M0/L0: by-id/MAC, świeże pełne backupy i kopie APP/OTA Data na dwóch hostach, poprawna inspekcja partycji/NVS/SPIFFS/slotu, `verify_flash` i bajtowy readback; BOOT/READY APP VALID i WWW verified PASS 4/4. Zdalne RADIO PCM/STOP i stabilność po wdrożeniu BIN VU/Spectrum/Audio Info 2026-11-28 PASS 4/4. Właściciel 2026-11-29 fizycznie potwierdził przełączanie źródeł na wszystkich wyświetlaczach oraz powitanie i pożegnanie; pozostały fizyczny HIL głośności/IP po rozłączeniu, przewijania, VU, braku migotania i lokalnych wejść pozostaje otwarty. [Status i SHA](HIL_STATUS.md). DIN0 otrzymał wcześniej osobny BIN PHYSICAL HIL FIX z USB/readback/BOOT/READY PASS i fizycznie potwierdzonymi głośnością 3×SW, MENU/Źródła i trzema fazami scrollu; pozostały HIL bieżącego BIN pozostaje otwarty.


## VoxOneBT — nazwa rozgłaszana przez WWW

- [ ] <a id="d083"></a> **D083** Po dostarczeniu źródłowego
  `VOXONE-BEHAVIOR-CONTRACT.md` dodać kanoniczny `docs/BEHAVIOR_CONTRACT.md`
  oraz wykonać wymagane testy akceptacyjne BT. Na L0 dokończyć pomiary
  RAW/post-volume VoxOneBT, jego I2S TX i analogowego wyjścia DAC oraz
  wykonać fizyczny odsłuch; MAIN I2S1 RX i I2S0 TX potwierdzono w R3.
  Na rzeczywistym telefonie sprawdzić STOP/fallback PAUSE, DISCONNECT,
  reconnect, metadane, standby/wake i zachowanie po spóźnionych zdarzeniach.
  Osobno potwierdzić, czy którykolwiek profil ma fizycznie dostępną bezpieczną
  ścieżkę RESET/EN lub sterowanego zasilania VoxOneBT; jeśli tak, wdrożyć i
  przetestować budżet recovery `BTRX-026/029/035/036`. Bez takiej ścieżki
  zachować jawny status niedostępności i zero pozornych prób resetu.
  Pilot wspólnego zestawu 2026-12-03: M0 STOP nie powoduje już restartu,
  fallback PAUSE uruchamia się po dalszym PCM, lecz BlueALSA nie reaguje na
  AVRCP i końcowy wynik to `UNCONFIRMED`; skutek STOP, NEXT/PREV, metadane,
  standby/wake i zachowanie telefonu pozostają do fizycznego HIL. Historyczny
  brak PCM L0 w R2 wynikał z `ESP_ERR_NOT_FOUND` przy przydziale GDMA RX na
  CPU0, którego ESP-IDF nie przekazał przez wynik `i2s_driver_install`.
  Wspólny R3 ma na L0 `gdma=ESP_OK`, ~192 kB/s MAIN RX/TX przez 45 s oraz
  po disconnect/reconnect, bez błędów i restartów; nie zastępuje to odsłuchu
  ani pomiarów po stronie VoxOneBT. Nie wykonywano kasowania bondów.


- [ ] <a id="d079"></a> **D079** W kontrolowanym HIL na każdym profilu DIN0/S0/M0/L0 z lokalnym VoxOneBT potwierdzić nazwę `VoxOneBT-` z MAC przed zmianą, trwały zapis i faktyczną nazwę widoczną w skanowaniu Bluetooth po restarcie modułu, powrót do domyślnej, zachowanie przy offline/reconnect/reset i odmowę przy połączonym telefonie. Sprawdzić pusty PLAYER źródła Bluetooth, zgodność z poprzednim firmware bez `NAME_SET_1`, brak regresji audio/VU/Spectrum/OTA oraz zachowanie NVS/partycji.
  Software 2026-11-29: odzyskano z zachowanego worktree `VOXONEBT-WWW-NAME-CURRENT-20261127`
  `NAME_SET_1`, `SET_BT_NAME`, `RESET_BT_NAME`, NVS i walidację UTF-8, scalając
  je z nowszymi zmianami VoxOneBT. Test UART i build VoxOneBT PASS. M0 pilot 2026-11-29:
  WWW → UART → BlueZ, trwałość NVS po restarcie, przywrócenie domyślnej nazwy
  i pusty PLAYER PASS. Na M0 pozostaje odmowa przy połączonym telefonie i regresja OTA;
  pozostałe profile oraz fizyczna obserwacja nadal PENDING.

- [ ] <a id="d081"></a> **D081** Domknąć wspólny model BT CORE i zdalną kwalifikację
  DIN0/S0/M0/L0: jawny status Known/Unavailable/Stale dla roli, połączenia,
  nazwy, peer, transportu, metadanych, sample rate, kodeka, bitrate i VU;
  capability-gated WWW i renderery bez zmiany geometrii PLAYER. Potwierdzić
  STOP/PAUSE/disconnect/reconnect, czyszczenie metadanych, 44,1/48 kHz, kanały
  L/R, pomiary CPU/RAM/stosów/UART/I2S/underflow oraz soak. Raspberry
  BlueALSA 2026-11-29: M0 A2DP RX SBC stereo 48 kHz, cztery sygnały i reconnect;
  pasywny UART MAIN potwierdził I2S1 RX, sumaryczne PCM 5 623 808 + 1 404 928 B,
  brak błędów i dropów. Oddzielne L/R i VU nadal bez zdalnego dowodu; STOP przy
  połączonym peerze dał `paused`, więc semantyka STOP wymaga doprecyzowania/testu.
  R3 2026-12-04: DIN0/S0/M0/L0 potwierdziły 48 kHz, GDMA ESP_OK oraz
  I2S1 RX/I2S0 TX około 192 kB/s bez błędów/dropów w krótkich próbach;
  L0 przeszło disconnect/reconnect i pomiar heap/DMA/stosu RX. Oddzielne
  L/R, VU, 44,1 kHz, CPU/underflow/długi soak i fizyczny odsłuch PENDING.
  Nie wyliczać bitrate z sample rate; bez telemetrii bitrate/kodek BT mają
  pozostać Unavailable. [Stan i ograniczenia](HIL_STATUS.md#bluetooth-rx--pilot-m0-2026-11-29).

- [ ] <a id="d082"></a> **D082** FAMILY CONTROLLED UPDATE: po pilocie M0
  dokończyć zdalny pomiar PCM/VU/kanałów, 44,1 kHz, reconnect i soak na nowym
  firmware. DIN0/S0/L0: 2026-11-29
  osobne preflight, świeże kopie na dwóch hostach, MAIN i BT APP
  flash/verify/readback, BOOT/READY/WWW/UART oraz podstawowy A2DP RX 48 kHz
  PASS. WWW/SPIFFS 2026-11-30: świeże backupy na bridge i DEV-VM, obrazy
  połączone z trzema zachowanymi plikami użytkownika na profil, pełny verify
  PASS; po pilocie S0 wdrożono DIN0 i L0. SPIFFS verify_flash/readback,
  WWW READY/verified, konfiguracja i 19 stacji bez zmian PASS 3/3.
  Zdalne PCM/VU/kanały, 44,1 kHz,
  reconnect i soak pozostają otwarte. Fizyczny odsłuch i wygląd
  pozostają PENDING; M0 MAIN OTA wymaga osobnego D004. Nie uruchamiać BT TX bez
  toru PCM. Pakiet software i kolejność:
  `/data/voxone/voxone-hil/VOXONE-FAMILY-UPDATE-PREP-20261129/`.
  Pilot M0 2026-11-29: MAIN APP0 i VoxOneBT APP0 USB flash/verify/readback,
  BOOT/READY, WWW, UART PROTO 2/NAME_SET_1 i podstawowy A2DP RX 48 kHz PASS.
  Świeże pełne backupy i kopie rollback na bridge/DEV-VM; konfiguracja i 19
  stacji zachowane. SPIFFS bez zapisu: osiem aktualnych plików WWW jest bajtowo
  zgodnych z pakietem, a surowy obraz pakietu pominąłby trzy pliki użytkownika.
  Raport i SHA:
  `/data/voxone/voxone-hil/VOXONE-FAMILY-M0-PILOT-20261129/REPORT.txt`.
  Raporty rollout i SHA:
  `/data/voxone/voxone-hil/VOXONE-FAMILY-ROLLOUT-20261129/{DIN0,S0,L0}/REPORT.txt`.
  Raporty WWW/SPIFFS, SHA i kopie rollback:
  `/data/voxone/voxone-hil/VOXONE-WWW-SPIFFS-SAFE-20261129/{DIN0,S0,L0}/REPORT.txt`.
  Historyczny zestaw R2 z 2026-12-03 miał na L0 0 B/s i błąd GDMA.
  `VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328` zastąpił go na
  DIN0/S0/M0/L0: pełny verify PASS, MAIN APP USB verify/readback/BOOT/WWW
  PASS 4/4; A2DP 48 kHz, GDMA ESP_OK oraz rzeczywiste I2S1 RX/I2S0 TX
  około 192 kB/s bez błędów/dropów PASS 4/4. L0 przeszedł także
  disconnect/reconnect i dwie ponowne instalacje RX z identycznym heap/DMA.
  VoxOneBT i SPIFFS są zgodne binarnie z R3 i nie były ponownie zapisywane;
  pełny RC pozostaje PENDING z powodu odsłuchu, telefonu/AVRCP, standby/wake,
  długiego soak i innych otwartych HIL. [Stan R3](HIL_STATUS.md#r3--naprawa-wejscia-bt-l0-i-wspolny-main--2026-12-04).


## INPUT CORE — kontrolowany HIL


- [ ] <a id="d080"></a> **D080** Dokończyć fizyczny test wspólnego INPUT CORE na DIN0/S0/M0/L0: GPIO/pull-up/debounce, LEFT/RIGHT/OK, tryb NORMAL/REVERSED i LINE OUT, gesty POWER, HOME/MUTE/Menu, PLAY/STOP, wybór źródła bez autostartu, timeout, standby/shutdown oraz zapis/odrzucenie zmian menu. USB flash i BOOT/READY/WWW starego kandydata PASS 4/4. DIN0 z `input=buttons3`/SSD1306 128×32: na poprzednim BIN użytkownik potwierdził POWER i SW3 PLAY/STOP, lecz SW1/SW2 zmieniały stacje zamiast głośności; poprawka normalizacji CORE ma USB FLASH/readback/BOOT/READY PASS, a właściciel fizycznie potwierdził głośność −/+ w PLAYER i nawigację 3×SW w MENU. DIN0 INPUT + MICRO DISPLAY PHYSICAL HIL PASS w potwierdzonym zakresie; pozostałe gesty oraz domyślny wariant DIN0 `input=none` pozostają PENDING. S0: właściciel zgłosił brak reakcji EC11 na obrót i KEY w PLAYER/MENU; OLED, scroll, VU i POWER PASS. Runtime `input=ec11`, GPIO9/8/7 i zewnętrzne pull-upy potwierdzone; pomiar zmian poziomu na GPIO podczas gestów jest PENDING, więc przyczyna i karuzela pozostają otwarte. Pilot IR jest poza bieżącym zakresem. [Status i dowody](HIL_STATUS.md#input-core-cleanup--kontrolowany-usb-flash-2026-11-27).
  Nowy fizyczny HIL 2026-11-29: S0 po POWER OFF czasem sam się włącza.
  Kandydat resetuje gest przy wejściu w standby i wymaga stabilnego zwolnienia
  GPIO3 przez 300 ms oraz nowego naciśnięcia przez 180 ms; loguje źródło wake.
  Pełny verify PASS; BIN S0 wgrano 2026-11-29 do APP1 z
  readback/BOOT/READY/WWW PASS. Nie wykonano programowego POWER OFF, bo brak
  udokumentowanej bezpiecznej ścieżki; `/api/power` zapisuje tylko preferencję.
  Fizycznie rozróżnić wake od restartu przez `bootId`/reset reason/log `##[POWER]#`,
  zmierzyć GPIO3 i potwierdzić OFF oraz świadome ON. Bez tego naprawa HIL PENDING.


## UI-019 + UI-020-B — kontrolowany HIL

- [ ] <a id="d084"></a> **D084** Po ukończeniu bramki software UI-019/UI-020-B przeprowadzić fizyczny HIL
  menu i timeoutów na DIN0/S0/M0/L0: centralny wygląd wszystkich poziomów, wartości i wskaźnik edycji,
  scroll, 3×SW i EC11 NORMAL/REVERSED, brak zawijania statycznego menu, dwuklik, LONG/VeryLong i POWER,
  transakcyjny zapis/anulowanie oraz błąd NVS. Sprawdzić trzy niezależne timeouty 0–120 s, migrację
  starego NVS z domyślnymi 10 s Menu, standby/WAKE, timeout z dirty draft i synchronizację SOURCE
  podczas zmiany źródła z WWW bez przypadkowego PLAY. Potwierdzić brak regresji audio, metadanych,
  PLAYER SSD1322/ST7796S i brak migotania. Build ani test native nie zamykają fizycznego HIL.

## UI-021 — odbiór ekranów nawigacyjnych

- [ ] <a id="d086"></a> **D086** Przeprowadzić kontrolowany HIL UI-021 na DIN0/S0/M0/L0:
  VOL z procentem, IP oraz MUTE/LINE; WEB z licznikiem, „GRA”, scroll bez pauzy i
  ponownym wyborem bez restartu; BT z metadanymi i transportem (w tym osobny widok M0);
  nagłówki katalogów SD/DLNA, niepełne listy oraz brak fałszywego „GRA”.
  Potwierdzić czytelność małych OLED, brak migotania, brak autostartu i brak regresji
  PLAYER/SSD1322 LIVE v5. Build i testy natywne nie zastępują fizycznego HIL.


## Kontrakt produktu — decyzje LINE-A / RESET-A / BOOT-A

- [ ] <a id="d085"></a> **D085** Dokończyć weryfikację LINE-A, RESET-A i BOOT-A według `docs/VOXONE_SPEC.md`: fizycznie sprawdzić limit NORMAL i stały poziom LINE, pełny factory reset z potwierdzonym skasowaniem bondów VoxOneBT także po restarcie oraz brak fałszywego sukcesu przy niedostępnym module. Potwierdzić bramkę CORE odrzucania komend odtwarzania przed READY dla wszystkich adapterów i Recovery, bez starej kolejki. Zachować MUTE, anti-pop, AVRCP i istniejącą konfigurację WWW; build nie potwierdza HIL.

## CORE STABILIZATION 01 — kontrolowany HIL

- [ ] <a id="d087"></a> **D087** Po bramce software fizycznie sprawdzić na DIN0/S0/M0/L0: odrzucenie mediów HA przy WEB/BT/DLNA/SD i w standby, brak starej kolejki HA po powrocie; STOP/EOF HA pozostawia HA nawet przy `return_to_previous=true`; cold boot i WAKE wybierają skonfigurowane źródło bez aktywnej stacji WEB, PLAY/retry/metadanych, z MUTE OFF i poziomem LAST/FIXED ograniczonym Max bez zmiany zapisanej nastawy; nieprawidłowa nastawa daje 0% i błąd. Sprawdzić autoryzowany zdalny WAKE/status WWW, brak starego A2DP i przypadkowego PLAY przy szybkich komendach oraz brak dodatkowych restartów MCU. Potwierdzić oddzielnie startowe WEB i poprawne źródło czasowo offline. Build/testy natywne nie są HIL.

## RC PREPARATION / PAKIET 1 — pozostała logika MAIN

- [ ] <a id="d088"></a> **D088** Dokończyć odbiór DLNA na DIN0/M0/L0 i SD na L0; S0 DLNA pozostaje N/A. Brak PCM pliku DLNA „On The Floor (feat. Pitbull)” na M0 występuje także na R9 bez seek i historii SHUFFLE: nie jest potwierdzoną regresją R10B. Plik pobiera się w całości i dekoduje poza VoxOne; test natywny na oryginalnym pliku potwierdził wadę parsera ID3v2.2 w R10B i przejście do MPEG po poprawce R10C, ale nie potwierdził jeszcze fizycznego PCM na M0. Osobne zadanie parsera D090 obejmuje brakującą macierz ID3 i HIL; standardowy `verify.ps1` R10C jest PASS po zatwierdzeniu przypiętego runtime, lecz pełna kwalifikacja D090 i kontrolowany HIL pozostają przed dalszymi testami D088. Nadal brak pełnego 231-elementowego obiegu SHUFFLE DLNA z tożsamością utworów i historią, granic 24/25/50/100/5000+ przy dostępnych katalogach, długiej stabilności/pamięci, standby/wake po PLAY/PAUSE, rzeczywistych błędów NAS/FAT i odzyskiwania bez autostartu, zmian zawartości i niepełnych list, powtórzonej regresji STOP/PAUSE/seek/EOF/REPEAT/SHUFFLE/WEB/BT/DLNA/SD po naprawie oraz licznika/GRA i ekranu. Fizyczne wyjęcie karty SD, odsłuch analogowy i trzaski, kanały L/R, wygląd i migotanie UI-021, VU/DSP zgodnie z capabilities, skuteczność AVRCP na telefonie oraz lokalne menu wymagają oddzielnych prób OWNER. Przed RC pozostaje również fizyczny HIL LINE OUT/Max, konfliktu WWW z lokalnym menu i LONG. M0 jest na R9; L0 na R10B, DIN0/S0 na R9. Ujednolicenie obrazów wymaga odrębnej bramki po dowodach; R10B nie jest Stable.
  R3/R4 2026-12-04: HTTP 202 bez potwierdzonego DLNA/SD PLAY; R4 M0 pobrał 133 797 B, a końcowy log po `stopSong()` pokazał zerowe liczniki. Późniejszy pilot diagnostyczny M0 wykazał **209 zdekodowanych ramek / 963 072 B PCM przy 44,1 kHz w obu ścieżkach HA i DLNA**; rzeczywistą przyczyną był wyzerowany przez `connecttohost()/connecttoFS()` znacznik pierwszego PCM, nie brak dekodowania. [Dowody diagnostyczne](../../../voxone-hil/VOXONE-DLNA-DIAG-20261204-47c681d6-34634328/REPORT.txt).
  R5 `4ae3ab3b` 2026-12-04: pełny verify PASS; po pilocie M0/L0 wgrano R5 MAIN również na DIN0/S0, z `verify_flash`, readbackiem, READY i PROTO2. Wszystkie cztery MAIN są spójne z jednym manifestem, SPIFFS i VoxOneBT pozostają zgodne z R3. Pełny HIL wykrył powyższe awarie DLNA/SD i niski zapas heap M0; D088 i gotowość RC są BLOCKED. [Stan i dowody R5](HIL_STATUS.md).
  R6 `b5b246ce` 2026-12-04: software `verify.ps1` RESULT: PASS (219 native, sanitizery, WWW, SPIFFS, cztery MAIN). Potwierdzono brak pamięci M0 po tworzeniu osobnego tasku 12 KiB na każdą stronę DLNA; jeden worker oraz poprawka wyścigu wyniku WWW dały na M0 231 rekordów/10 stron, browse bez HTTP 503/404, dwa naturalne EOF REPEAT_FOLDER i PCM kolejnych plików, z minimum heap 32,9 KiB. Pilot SD L0 nadal FAIL: PCM 44,1 kHz, lecz po 100,2 s timeout transportu przy `bodyComplete=0`, `buffered=1420`, `progress=1572477`; brak naturalnego EOF. Dokładna przyczyna FAT/odczytu wymaga jednoczesnego pomiaru rozmiaru, pozycji, available, limitu/countera i wyniku lock/read. Wstrzymano rollout; M0/L0 przywrócono do R5 przez APP z verify_flash, readbackiem i niezmienionym OTA Data. DIN0/S0 nie flashowano. Wszystkie profile ponownie mają spójny R5. D088 pozostaje otwarte: poprawić potwierdzony przebieg SD, ponowić piloty DLNA DIN0/L0, granice stron, SHUFFLE/historię, błędy NAS/SD i odbiór fizyczny. [Dowody R6](HIL_STATUS.md).
  Diagnostyka SD L0 2026-12-04: jednorazowy obraz pomiarowy po pełnym verify PASS wykazał plik 3 721 585 B, pozycję FAT 1 572 477 B, 2 149 108 B dostępnych, mutex 0 ms bez timeoutu, brak remountu i żądanie odczytu 0 B. Pierścień PSRAM 524 288 B miał 24 241 B wolnych łącznie, ale tylko 387 B ciągłego końca; `localFileReadRequest()` odrzucił fragment <1024 B, więc wskaźnik nie mógł zawinąć, bufor się opróżnił i watchdog zgłosił błąd przed EOF. Naprawić wyłącznie ten przypadek granicy pierścienia, testować krótkie końce, częściowy/błędny odczyt, mutex, STOP/PAUSE oraz naturalny EOF z kolejnym PCM. L0 przywrócono do R5 APP0 z verify_flash, readbackiem i niezmienionym OTA Data; DIN0/S0/M0 nie aktualizowano. R7 i pełny odbiór D088 nadal PENDING. [Dowody diagnostyczne](HIL_STATUS.md).
  R7 `e75e97a4` 2026-12-04: naprawiono dodatni krótki odczyt przy zawinięciu pierścienia; pełny verify RESULT: PASS (219 native, sanitizery, WWW, SPIFFS, cztery MAIN). L0 na R7 przeszedł dawną pozycję FAT 1 572 477 B z odczytem 387/387 B, osiągnął rzeczywisty EOF pliku 3 721 585 B i dwa kolejne EOF REPEAT_FOLDER z PCM następnych utworów. Próba PAUSE po tych przejściach była niejednoznaczna (przyrost PCM mógł być ramką w toku); kontrolna PAUSE miała stabilne PCM przez 4 s, ale wykazała zmianę `bootId` przed 8 s. Ustalić przyczynę resetu i ponowić PAUSE/RESUME oraz stabilność; dokończyć próby błędu FAT i timeoutu mutex, po czym wrócić do bramkowanych pilotów M0/DIN0/L0 DLNA i pełnego odbioru D088. Rollout zatrzymano, L0 przywrócono do R5 przez APP z verify_flash/readbackiem; wszystkie profile kończą na R5. R7 nie jest ujednoliconym wydaniem. [Dowody R7](HIL_STATUS.md).
  R8 `400b37a8` 2026-12-05: test referencyjny na R5 odtworzył reset po PAUSE z `task_wdt` (`IDLE0` głodzone przez `loopTask`, `esp_reset_reason()=6`); przyczyny historycznego restartu R7 nie odczytano bezpośrednio. Wspólny `Player::loop()` oddaje 1 tick planisty podczas PAUSE. Pełny verify RESULT: PASS, sanitizery, WWW, SPIFFS i cztery MAIN PASS. Tylko L0 otrzymał R8 APP0 po kontroli aliasu/R5/rollbacku, z `verify_flash`, readbackiem i niezmienionym OTA Data. Fizycznie: trzy cykle PAUSE/RESUME po 12,5 s ze stałym PCM i `bootId`, dwa naturalne EOF REPEAT_FOLDER z kolejnym PCM 44,1 kHz, STOP i powrót źródła bez autostartu; heap minimum 25 796 B. Pierwszy skrypt HIL zwrócił fałszywy FAIL przez wymóg identycznego offsetu krótkiego odczytu co w R7; surowy wynik zachowano, a niezależna ocena logów oraz uzupełniający test STOP/źródło dały PASS w zakresie pilota L0. **DIN0/S0/M0 pozostają R5, L0 R8; to nie jest jednolite wydanie.** Dalszy HIL DLNA na M0/DIN0/L0, błąd FAT/mutex, granice stron, SHUFFLE/historia, NAS/SD i odbiór fizyczny pozostają otwarte; D088 nie usuwać. [Dowody R8](HIL_STATUS.md).
  R8 rollout `400b37a8` 2026-12-05: po poprawieniu kryterium pierścienia pilot L0 ponownie PASS bez flashowania. M0/DIN0/S0 otrzymały R8 tylko do APP po preflight; cztery SHA readback zgadzają się z jednym manifestem, READY/WWW/PROTO2 PASS. DLNA DIN0/M0/L0: 231/10, trzy EOF→PCM, NEXT/PREV i PAUSE/RESUME PASS; 0 HTTP 503 w 279/283/286 browse podczas PLAY. M0 REPEAT_ONE dwa EOF i przejście 23↔24 PASS. SHUFFLE DLNA: 26 startów na każdym profilu, 23 spoza pierwszej strony, bez powtórzeń jednoznacznych tytułów. SD L0: REPEAT_ONE po naturalnym EOF, pełny obieg 15 plików i granica obiegu PASS. **FAIL P1-A/SRC-002:** M0 DLNA i L0 SD wracają po PAUSE jako STOP/stopped; świadome PLAY daje PCM. Minimum heap L0 przy SHUFFLE 11 004 B, bez restartu, ale z ciasnym marginesem. WEB 180 s i A2DP RX/TX PASS na czterech profilach. R8 jest jednolitym zestawem kontrolnym, a D088 i RC pozostają BLOCKED. Surowe błędy skryptów i poprawione przebiegi zachowano osobno. [Dowody R8 rollout](HIL_STATUS.md).
  R9 — wznowienie z pozycji 2026-12-06: po PAUSE i zmianie źródła zapisywany jest licznik zaakceptowanych ramek PCM oraz częstotliwość dla wybranego utworu i sesji. Świadome PLAY dekoduje ten sam plik od początku bez wyjścia PCM aż do zapisanej próbki, po czym emituje dalsze próbki; nie korzysta z offsetu transportu ani HTTP Range. Pełne `tools/verify.ps1`: RESULT: PASS (220 testów natywnych, sanitizery, Chromium WWW, SPIFFS, cztery MAIN). Pilot M0 DLNA i L0 SD: PAUSED i 0 PCM po powrocie, zapis/osiągnięcie odpowiednio 814 464 i 279 936 próbek przy 44,1 kHz, naturalny EOF i stały bootId — PASS. DIN0/S0/M0/L0 mają jeden zestaw R9 po `verify_flash`, readback SHA-256, READY/WWW/WEB/PROTO2; S0 działa w APP1, pozostałe w APP0. Dodatkowe automatyczne próby D088 potwierdziły katalog M0 231/10 oraz wybrane przejścia SHUFFLE, lecz ich skrócone skrypty nie rozstrzygnęły całej historii i powrotu po PLAY; D088 i RC pozostają otwarte. [Raport i dowody R9](../../../voxone-hil/VOXONE-R9-RESUME-20261206/REPORT.txt).
  R9 końcowy automatyczny HIL 2026-12-06: wszystkie aliasy MAIN/BT zgodne z by-id, profilami i PROTO2; bez flashowania. DIN0/M0/L0 DLNA: 231/10 (ostatnia strona 15), REPEAT_ONE po dwóch EOF, granica 23↔24, powroty po PLAY/PAUSE/STOP, 26 startów SHUFFLE bez powtórzeń jednoznacznych tytułów; L0 SD: pełny obieg 15 plików SHUFFLE z historią i granicą nowego obiegu, REPEAT_ONE po EOF oraz powroty po PLAY/PAUSE/STOP. Długi seek MP3 M0/L0 osiągnął zapisane 3 409 920 / 3 378 816 próbek przy 44,1 kHz po 19,757 / 17,522 s z zerowym PCM do osiągnięcia pozycji. **Nowy bloker D088:** STOP wysłany podczas kolejnego seek pozostawił PAUZA i 0 PCM przez 32,457 / 31,763 s na M0/L0; po próbie stan bezpiecznie wyczyszczono, bez resetu. Zatrzymano dalszy stres odtwarzania; pełne 231 startów DLNA nie zostało zaliczone. Reboot DIN0/S0/M0/L0 wrócił do WEB/STOP bez wybranego pliku i PCM; 120 s obserwacji READY/WWW/PROTO2 bez resetów. Minimum heap L0 w 26-startowym DLNA 14 908 B, w pełnym SD SHUFFLE 25 252 B; R8 miało 11 004 B w innej próbie. Standby/wake, rzeczywiste awarie NAS/FAT i testy fizyczne nadal PENDING. [Dowody końcowego HIL R9](../../../voxone-hil/VOXONE-R9-RESUME-20261206/REPORT-FINAL-AUTO-20261206.md).
  Osiągalność NAS w sieci S0 nie zmienia wyłączonej capability firmware.
  R10 pilot 2026-12-06: pełny verify RESULT: PASS (220 testów natywnych, sanitizery, WWW, SPIFFS, cztery MAIN). M0 DLNA na R10: STOP podczas seek przy 0%, 47% i 71,5% pominiętych próbek dał STOP WWW po 0,307/0,299/0,294 s, koniec dekodera po 0,118/0,110/0,110 s, 0 PCM i stały bootId. PAUSE→WEB→DLNA→PLAY osiągnął zapisane 816 768 próbek przy 44,1 kHz i naturalny EOF, bez resetu. Zmiana źródła na BT podczas seek nie anulowała starego dekodera: po >8 s brak końca sesji, dekoder doszedł do celu, a zakończenie nastąpiło dopiero przy powrocie/cleanup. Przyczyna: wewnętrzny PR_STOP SourceManager był kierowany do BT po zmianie aktywnego źródła. Rollout zatrzymano; M0 przywrócono do R9 APP0 z verify_flash, readback SHA i późniejszym READY/WWW/PROTO2; DIN0/S0/L0 pozostały R9. Próba R10B ma oddzielny software gate opisany poniżej; R10 nie był ponownie flashowany. D088 i RC pozostają BLOCKED. [Dowody pilota R10](../../../voxone-hil/VOXONE-R10-STOP-SEEK-20261206/).
  R10B software gate 2026-12-10: pełny `tools/verify.ps1` zakończył się `RESULT: PASS`, exit 0 (220 testów natywnych, sanitizery, WWW, SPIFFS, cztery MAIN, walidacja obrazów). Test pary MAIN↔VoxOneBT PROTO2 PASS; zestaw 9 BIN z manifestem i SHA256SUMS zweryfikowany, SPIFFS i BT bajtowo zgodne z R9. W chwili zamknięcia bramki kandydat nie był jeszcze wgrywany. [Raport software i artefakty R10B](../../../voxone-hil/VOXONE-R10B-BT-SOURCE-CANCEL-20261206/REPORT.md).
  R10B kontrolowany HIL 2026-12-10: po sprawdzeniu R9 w aktywnym APP i identyfikacji portów `/dev/serial/by-id/` zapisano tylko MAIN APP0 M0 oraz L0; `verify_flash`, readback SHA, READY/WWW/PROTO2 PASS. Automatyczny pilot D088: M0 DLNA seek→STOP 10/10 i seek→BT 10/10 PASS; L0 SD seek→STOP 10/10 i seek→BT 10/10 PASS, zawsze z dowodem aktywnego seek, bez późnego PCM/EOF, panic/watchdog i nieoczekiwanych restartów. Jedna próba M0 zakończyła się błędem narzędzia przed seek i jest INVALID; surowy wynik zachowano. Regresja świadomego PLAY/STOP i powrotu bez autostartu PASS. DIN0/S0 pozostały R9, M0/L0 mają R10B; rollback nie był potrzebny. Fizyczna cisza/odsłuch, ekrany i lokalne wejścia wymagają OWNER, a pozostały szerszy zakres D088 (SHUFFLE, standby/wake, błędy NAS/FAT i odbiór fizyczny) pozostaje otwarty. R10B nie jest Stable; **D088 nadal otwarte**. [Raport i dowody HIL](../../../voxone-hil/VOXONE-R10B-HIL-20261210T180510Z/REPORT.md).
  R10B rozszerzony HIL 2026-12-10: M0 potwierdził katalog DLNA 231/10, lecz próba pełnego SHUFFLE zatrzymała się na żądaniu nr 93, pliku „On The Floor (feat. Pitbull)”, bez PCM i z końcowym STOP. Oddzielne świadome PLAY tego pliku przy HTTP 202 pozostało STOP/0 PCM przez 35 s bez restartu: **krytyczny FAIL D088**, pełny obieg niezaliczony. 92 wcześniejsze żądania miały obserwacje PCM, lecz opóźnienie tytułu/statusu nie dowodzi pełnej tożsamości każdej sesji. Wcześniejsze przebiegi narzędzia przed PLAY są zachowane osobno; 409 wynikał z przeglądania innej strony cache katalogu. Zatrzymano dalszy automatyczny HIL R10B, nie testowano L0 ponownie. M0 przywrócono tylko MAIN APP0 do R9 z `verify_flash`, odczytem SHA i późniejszym READY/PROTO2 oraz krótkim PLAY/STOP PASS. Surowy skrypt rollbacku zwrócił exit 1 przez zbyt wczesny pojedynczy odczyt PROTO2; sam zapis i kontrola R9 zakończyły się poprawnie. OWNER HIL przygotowany, lecz wstrzymany do ponownej bramki. [Raport i dowody](../../../voxone-hil/VOXONE-R10B-HIL-EXT-20261210T192729Z/REPORT.md).
  D088 ROOT CAUSE 2026-12-10: na niezmienionym M0 R9 APP0 ten sam plik `1$4$175` (`MediaItems/21928.mp3`) nie dał PCM w trzech bezpośrednich PLAY/STOP, po „Heads Will Roll” ani po NEXT z poprzednika (5/5 FAIL po 40 s); sąsiednie pliki i „Heads Will Roll” miały PCM, bootId stały. Serwer dał pełny GET 200 i zgodne Range 206; niezależny dekoder uzyskał 51 522 048 B PCM. W R10B żądanie nr 93 zostało przyjęte i otworzyło transport, bez seek/cancel; HTTP 202 dotyczy osobnej próby bezpośredniej, nie `next=1`. Gałąź parsera ID3v2.2 pomija ramkę `PIC` 54 503 B jednorazowym zwrotem, który bufor może przyciąć do dostępnych bajtów; dokładnego wypełnienia bufora na urządzeniu nie zmierzono, więc mechanizm pozostaje do potwierdzenia. Werdykt **ROOT CAUSE PARTIAL**: problem wcześniejszy niż R10B, nie wykazano regresji cancel/seek ani błędu samego SHUFFLE. Bez flashowania i zmian firmware; L0/OWNER nietknięte. [Raport i dowody](../../../voxone-hil/VOXONE-D088-ROOT-20261210T195945Z/REPORT.md).


## Parser audio ID3 — powiązane z D088

- [ ] <a id="d090"></a> **D090** Dokończyć kwalifikację parsera ID3 po poprawce R10D: mapowanie TT2/TP1/TAL oraz TIT2/TPE1/TALB, brak tytułu w callbacku albumu, syntetyczne ID3v2.2/v2.3/v2.4, MP3 bez ID3 i przejście do MPEG na oryginalnych plikach z dużą PIC/APIC mają natywny PASS pod ASan/UBSan. RED R10B/R10C i GREEN R10D zachowano. Zamrożony snapshot 751 plików pozostał zgodny po bramce; standardowe 220 native, sanitizery, PROTO2, MAIN DIN0/S0/M0/L0 i pełne `tools/verify.ps1` zakończyły się **RESULT: PASS, exit 0** z zatwierdzonym runtime. Nadal brak obowiązkowych prób podziału nagłówków między porcjami, ramki większej od całej pojemności bufora, uszkodzonych/niepełnych ID3, przedwczesnego EOF, rzeczywistego zawinięcia ringu, pełnych granic i długotrwałego wzrostu pamięci, Unicode, renderowania okładki i pełnego toru streaming/dekoder. Fizyczne PLAY/PCM R10D też jest NOT RUN. Osobny pakiet R10D z czterema MAIN BIN, manifestem i SHA256SUMS pozostaje **UNQUALIFIED**, bez flashowania; R10C zachowano jako osobny niezakwalifikowany punkt. D090 i D088 pozostają otwarte, R10D nie jest Stable ani READY FOR CONTROLLED HIL. [Historia](HISTORY.md#d090), [raport R10D](../../../voxone-hil/VOXONE-R10D-ID3-UNQUALIFIED-20261211T160603Z/REPORT.md).
