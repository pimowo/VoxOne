# GEN2 — panel WWW

Panel WWW w zakresie Stable (UXD-061). Decyzje: UXD-027, UXD-028, UXD-035, UXD-036, UXD-051…056
oraz UXD-058…060 w
[UX_DECISIONS.md](UX_DECISIONS.md). Norma zachowania: [UX_CONTRACT.md](UX_CONTRACT.md).
Fakty GEN1 (lista stacji, katalog, HA): [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md).
API: [`../GEN2_API.md`](../GEN2_API.md).

Wymagania WWW-xxx są normatywne. Kwestie otwarte są w §7.

---

## 1. Wygląd i technika

- **WWW-001** Wyłącznie ciemny motyw. Styl nowoczesny i spokojny („Hi-Fi”), responsywny
  (telefon i komputer), z jednym kolorem akcentu. Paleta i typografia: do zaprojektowania.
- **WWW-002** Etykiety po polsku, dozwolone skróty `BT`, `LINE`, `VU`, `IP` (UX-GEN-003).
- **WWW-003** Lekkie CSS i JS, bez ciężkich frameworków. Bezpieczne operacje na DOM: dane
  z urządzenia i z sieci (nazwy stacji, metadane, wyniki katalogu) trafiają do strony
  wyłącznie jako tekst, nigdy jako HTML. Bez kopiowania kodu i wyglądu V-Tom.
- **WWW-004** Przyciski i wskaźniki pokazują stan potwierdzony przez urządzenie, nie
  optymistyczny. Do potwierdzenia widoczny jest stan „w toku”.
  *Test:* PLAY przy zablokowanej odpowiedzi: przycisk nie przechodzi w „gra” przed
  potwierdzeniem.
- **WWW-005** Panel nigdy nie pokazuje kodu SETUP ani hasła sesyjnego (UX-SEC-001).
- **WWW-006** Panel pokazuje stan logiczny urządzenia i własne kontrolki. Nie odzwierciedla
  ekranu lokalnego: otwartej listy, podświetlenia, ŹRÓDEŁ ani MENU (UXD-055).
  *Test:* otwarta lista STACJA z podświetleniem na urządzeniu: panel bez zmian, pokazuje
  stację, która gra.

## 2. Stały nagłówek

- **WWW-010** Na każdej sekcji widoczne są: stan połączenia z urządzeniem, aktywne źródło
  i co gra, stan odtwarzania, głośność i MUTE (w LINE zamiast nich stały poziom `LINE`)
  oraz przycisk wylogowania.

## 3. Sekcje

### 3.1. Teraz gra (pilot)

- **WWW-020** Pokazuje źródło, stację lub utwór, wykonawcę lub audycję, kodek, bitrate oraz
  stan połączenia, buforowania lub błędu.
- **WWW-021** Sterowanie: PREV, PLAY/PAUSE, NEXT, STOP, głośność, MUTE. PLAY/PAUSE ma znaczenie
  zależne od źródła (UX-PLY-009): dla radia LIVE to STOP i nowe połączenie, dla SD i DLNA
  pauza z pozycją, dla HA polecenie transportu; dla materiału HA bez pauzy panel pokazuje
  odmowę i stan bez zmian, a do zatrzymania służy jawny STOP (UXD-058).
- **WWW-022** NEXT i PREV tylko przesuwają wybór o jedną pozycję, bez startu i bez zawijania.
  Panel czeka na zatwierdzenie wyboru przez użytkownika (UX-LST-006). Dla BT i HA panel
  pokazuje odpowiedź `unsupported_for_source` jako niedostępność, bez udawania powodzenia.
- **WWW-023** Głośność: skala 0–100 % względna wobec „Maksymalnej głośności” (UX-LVL-001,
  UX-LVL-004). W LINE kontrolki głośności i MUTE są wyłączone albo ukryte, a odpowiedź
  `unsupported_in_output_mode` panel pokazuje jako niedostępność, bez udawanego stanu
  (UX-LVL-009).
  *Test:* LINE: brak aktywnych kontrolek głośności i MUTE; ręczne wywołanie API: błąd
  `unsupported_in_output_mode`, poziom bez zmian.

### 3.2. Stacje

- **WWW-030** „Moje stacje”: dodaj, edytuj, usuń, zmień kolejność, odtwórz. Znacznik „GRA”
  tylko przy stacji faktycznie odtwarzanej.
- **WWW-031** „Wyszukaj stacje”: wyniki z możliwością odsłuchania lub odtworzenia i dodania
  do „Moich stacji” (UXD-035). Szczegóły w §4.
- **WWW-032** Import i eksport listy: opcjonalnie, jeśli prosty w realizacji. Import listy GEN1
  pomija pole `ovol` (UXD-060).
- **WWW-033** Zamiana „Artysta - Tytuł”: opcjonalna flaga stacji w „Moich stacjach”, domyślnie
  wyłączona (UXD-060). Działa jak w GEN1 ([SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) §4.2):
  metadane radia dzieli pierwsze wystąpienie ` - `; z flagą lewa część jest tytułem, a prawa
  artystą; bez separatora tekst się nie zmienia. Wpływa tylko na wyświetlane metadane (PLAYER,
  WWW, API), nie na dźwięk.
  *Test:* `StreamTitle` „Tytuł - Artysta” z flagą: artysta „Artysta”, tytuł „Tytuł”; bez
  separatora: tekst bez zmian.
- **WWW-034** Brak korekty głośności stacji (`ovol`): panel nie ma takiej kontrolki (UXD-060).

### 3.3. Biblioteka

- **WWW-040** SD i DLNA: przeglądanie folderów i utworów, kolejka. Sekcja widoczna tylko dla
  skonfigurowanych (dostępnych) źródeł.

### 3.4. Audio

- **WWW-050** Głośność, MUTE, jedna nastawa „Maksymalna głośność” / „Poziom LINE” (etykieta
  zależna od trybu, UX-LVL-007), tryb wyjścia (lokalne/LINE), głośność po starcie, tryb
  enkodera. W LINE głośność i MUTE są nieaktywne (WWW-023). Bez DSP i EQ.

### 3.5. Wyświetlacz

- **WWW-060** Jasność; kontrast i inwersja, jeśli panel je wspiera; motyw TFT (Domyślny /
  Spectrum, jeśli Spectrum jest dostępne według UX-DSP-002); prędkość i pauza przewijania;
  czas powrotu; informacja o zainstalowanym panelu.

### 3.6. Sprzęt

- **WWW-070** Do wyboru tylko pozycje katalogu w stanie `supported`. Pozycje `planned`
  wyłącznie informacyjnie albo w roadmapie. Konieczność restartu (`restartRequired`) jest
  zawsze pokazana jawnie. Żadnych atrap modułów.

### 3.7. Sieć i system

- **WWW-080** IP, Wi-Fi (stan i konfiguracja), wersja firmware, pamięć, uptime, RTC,
  aktualizacja OTA z postępem, wynikiem i wersją (UXD-051).
- **WWW-081** Restart urządzenia z jawnym potwierdzeniem. Panel uprzedza, że restart przerywa
  dźwięk i sesje (UXD-051).
  *Test:* restart bez potwierdzenia nie startuje; po potwierdzeniu dźwięk ustaje, a sesja
  wymaga ponownego logowania, jeśli wygasła.
- **WWW-082** W zakresie Stable panel nie ma kopii ani przywracania konfiguracji ani factory
  reset. Factory reset jest wyłącznie fizyczny, przez konsolę USB (UXD-051).
- **WWW-083** Działania z §3.7 (restart, OTA, konfiguracja Wi-Fi) wymagają zalogowanego
  administratora (G2-AUTH).

### 3.8. Poza panelem 1.0

- **WWW-090** Brak: DSP, EQ, MQTT, pogody, imienin, serwera DLNA i lustra ekranu lokalnego
  (WWW-006).

## 4. Wyszukiwarka stacji

### 4.1. Stan w GEN1 (fakty z [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) §3)

Katalog Radio Browser przez proxy w urządzeniu (`/api/directory/search`). Lustra `de1` i
`nl1`, odpytywane po kolei. Do 20 wyników, bez paginacji. Filtr „Polska / wszystkie”.
Asynchroniczne zadanie z odpytywaniem, jedno naraz. Brak cache. TLS bez weryfikacji
certyfikatu (`setInsecure()`). Przycisk „Dodaj”, bez odsłuchu. Brak dowodu fizycznego.

### 4.2. Wymagania GEN2

- **WWW-100** Wyszukiwarka istnieje tylko w WWW, nie w menu lokalnym (UXD-035).
- **WWW-101** Funkcja zostaje zachowana: wyszukiwanie po nazwie z filtrem kraju; wynik
  z nazwą, krajem, kodekiem, bitrate i HLS; odsłuch lub odtworzenie; dodanie do „Moich
  stacji” ze stanami „Dodawanie…” i „Dodano”.
- **WWW-102** Nowy, bezpieczny backend (UXD-053): HTTPS z weryfikacją łańcucha certyfikatów do
  zaufanego CA, bez `setInsecure()` i bez innego wyłączania weryfikacji. Gdy weryfikacja jest
  niemożliwa (np. brak paczki CA albo czasu), funkcja jest zablokowana z jasnym komunikatem;
  nie ma przejścia na połączenie bez weryfikacji. Paczka CA, źródło czasu i zachowanie przy
  braku zegara: ustalone w 2.0.4 — ISRG Root X1/X2, SNTP, brak zegara = blokada
  ([../GEN2_API.md](../GEN2_API.md), „Wyszukiwarka stacji”).
  *Test:* serwer z certyfikatem spoza zaufanych CA: błąd TLS, brak wyników, brak drugiej
  próby bez weryfikacji.
- **WWW-106** Zapytanie wykonuje urządzenie (proxy), z przełączaniem luster Radio Browser przy
  błędzie. Do 20 wyników, bez paginacji. Każde wyszukiwanie to świeże zapytanie, bez trwałego
  cache w urządzeniu i w przeglądarce (UXD-053).
- **WWW-103** Jasna obsługa stanów: offline, timeout, limit rozmiaru odpowiedzi, zajęte
  (jedno zadanie naraz), błędna odpowiedź katalogu — każdy z osobnym komunikatem.
- **WWW-104** Wynik przed dodaniem przechodzi tę samą walidację co ręcznie dodana stacja
  GEN2 (nazwa, URL, brak danych logowania). Rekordy oznaczone przez katalog jako
  niedziałające są pomijane.
- **WWW-105** Odsłuch wyniku jest jawnym przełączeniem bieżącego radia na ten wynik, według
  zwykłych zasad (jedno źródło, UX-GEN-005; UXD-052). Odsłuch nie zapisuje wyniku do „Moich
  stacji”; zapis jest wyłącznie przyciskiem „Dodaj”. Wynik, który już jest w „Moich
  stacjach”, odtwarza się jako ta stacja (jej stałe ID, znacznik „GRA”). Po STOP poprzednia
  stacja nie wraca automatycznie.
  *Test:* odsłuch wyniku spoza listy, STOP: cisza, lista bez nowej pozycji; odsłuch wyniku
  już zapisanego: „GRA” przy tej stacji.

## 5. Ustawienia wspólne z menu lokalnym

- **WWW-110** Ustawienia dostępne w WWW i w MENU mają jedno źródło prawdy w urządzeniu
  (UXD-036).
- **WWW-111** Zmiana z dowolnej strony jest natychmiast widoczna po drugiej: w panelu bez
  przeładowania strony, a lokalnie bez ponownego otwarcia menu.
  *Test:* zmiana jasności w WWW przy otwartym MENU WYŚWIETLACZ: menu pokazuje nową wartość.
- **WWW-112** Restart tylko tam, gdzie jest wymagany, i zawsze z jawną informacją.

## 6. Home Assistant

- **WWW-120** Integracja przez lokalny REST i WebSocket (local_push), bez MQTT (UXD-027,
  UXD-029). Panel WWW nie jest potrzebny do pracy HA.
- **WWW-121** Przejęcie odtwarzania przez HA i powrót (UX-HA-002…009) są widoczne
  w nagłówku i w „Teraz gra” (np. źródło HA i informacja o źródle powrotu).
  *Zastąpione w 2.0.12 (UXD-062):* panel pokazuje źródło HA jak każde inne — stan, metadane
  i „z <host>” (tylko host, kanał WS administratora); przejęcie i powrót prowadzi VoxOneHA i panel
  ich nie raportuje.
- **WWW-122** VoxOneHA uwierzytelnia się zwykłym mechanizmem GEN2 jako administrator (UXD-054):
  logowanie istniejącym endpointem, sesja i CSRF tylko w pamięci integracji, ponowne
  logowanie po wygaśnięciu albo 401, backoff zgodny z limiterem, WebSocket z tym samym cookie
  sesji. Brak obejścia uwierzytelniania, osobnego konta i tokenu integracji w tym etapie.
- Wymagania dla API i dla VoxOneHA: [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) §2.4.

## 7. Kwestie otwarte

Brak otwartych kwestii produktowych (stan po VOX-UX-04). Wartości techniczne:
[UX_CONTRACT.md](UX_CONTRACT.md) §15.2 (TLS wyszukiwarki ustalony w 2.0.4).

Rozstrzygnięte 2026-12-25: W-01 (treść decyzji WWW, UXD-028); W-02 (UXD-051, WWW-081…083);
W-03 (UXD-053, WWW-102, WWW-106); W-04 (import/eksport opcjonalnie, WWW-032; `ovol`
odrzucony, zamiana „Artysta - Tytuł” jako opcja, UXD-060, WWW-033, WWW-034); W-05 (UXD-054,
WWW-122); W-06 (UXD-055, WWW-006); W-07 (UXD-052, WWW-105).

## 8. Stan obecny GEN2

Panel WWW v1 (2.0.3, M4c, VOX-GEN2-15) z wyszukiwarką stacji (2.0.4, M4d, VOX-GEN2-16):
pierwszy docelowy panel, jeszcze nie Stable.

- [F] `GET /` serwuje panel: `index.html`, `app.css`, `favicon.svg` i moduły `*.mjs` z `web/`
  (wbudowane w firmware, bez CDN i bibliotek). CSP bez `unsafe-*`; style tylko z pliku i przez
  CSSOM; dane z urządzenia wyłącznie przez `textContent` (WWW-003). Wyłącznie ciemny motyw,
  jeden akcent, etykiety po polsku (WWW-001, WWW-002). Komputer: nawigacja boczna; telefon:
  nawigacja dolna, bez poziomego przewijania. Fokus widoczny z klawiatury, `aria-*`,
  `prefers-reduced-motion`.
- [F] Logowanie, pierwsze utworzenie konta (kod z wyświetlacza), wylogowanie. Hasło tylko
  w polu formularza, CSRF tylko w pamięci karty, bez `localStorage`/`sessionStorage`/własnych
  cookie i bez danych w URL. Wygaśnięcie sesji (4001, `401`, `csrf_invalid`) i `503
  setup_required` wracają do ekranu logowania i czyszczą panel.
- [F] Stan na żywo przez WebSocket (`snapshot` → `update`, `seq`/`rev`; luka → `resync`;
  ponowne łączenie z narastającym odstępem; brak ramek 45 s → zerwane). Bez łącza panel
  pokazuje ostatni znany stan oznaczony jako nieaktualny. Aktywny strumień utrzymuje sesję
  do 8 h ([`../GEN2_API.md`](../GEN2_API.md), WebSocket → Sesja).
- [F] Stały nagłówek (WWW-010): stan łącza (na żywo / ponowne łączenie / brak połączenia),
  źródło, stacja, stan odtwarzania, głośność i MUTE albo stały `LINE`, wylogowanie; wersja
  firmware w stopce i w sekcji System.
- [F] Teraz gra (WWW-020…023): stacja, tytuł z metadanych, kodek, bitrate, częstotliwość, stan
  łączenia/ponawiania/błędu, VU tylko z danych urządzenia podczas grania. PREV/NEXT tylko
  przesuwają wybór (bez dźwięku); Zatwierdź/Anuluj; PLAY/STOP; głośność 0–100 % z debounce;
  MUTE. Polecenie jest „w toku” do potwierdzenia przez urządzenie (`requests.applied`), bez
  stanu optymistycznego (WWW-004). W LINE kontrolki głośności i MUTE są ukryte i pokazany jest
  „LINE — stały poziom”.
- [F] Źródło (2.0.11, M4f): przyciski dostępnych źródeł w „Teraz gra” (widoczne, gdy jest ich
  więcej niż jedno; `PUT /api/v2/sources`, aktywne wyróżnione i nieaktywne do kliknięcia, zablokowane
  w trakcie przełączania). Przy VoxOneBT: stan modułu/telefonu, album albo „Brak metadanych” /
  „Brak telefonu”, „Artysta – Tytuł” z AVRCP, częstotliwość (kodek i bitrate nieznane — nie są
  pokazywane), VU z urządzenia, PLAY/PAUZA do telefonu, PREV/NEXT wyłączone (źródło bez listy).
  Dane z sekcji WebSocket `sources`; bez nazw urządzeń i MAC.
- [F] Sekcja „Stacje” z zakładkami „Moje stacje” i „Wyszukaj” (`role=tablist`, strzałki,
  Home/End).
- [F] Moje stacje (WWW-030): lista, odtwórz, dodaj, edytuj, usuń (z `409 station_in_use`),
  kolejność strzałkami (`PATCH position`). URL wyświetlany bez części zapytania. Znacznik GRA
  tylko przy stacji faktycznie odtwarzanej.
- [F] Wyszukaj (WWW-031, WWW-100…106, 2.0.4): pole „Nazwa stacji” z etykietą, filtr „Wszystkie
  kraje / Polska”, „Szukaj” i Enter, „Anuluj” (przestaje czekać na wynik; zapytanie w
  urządzeniu kończy się samo). Stany: wyszukiwanie, brak wyników, błąd sieci, TLS, brak czasu,
  pamięci, limit rozmiaru, zajęte/za często (z czasem z `Retry-After`), błędna odpowiedź,
  timeout — każdy z osobnym komunikatem. Wynik: nazwa, kraj, kodek, bitrate, HLS, sam host URL;
  „Odtwórz” (odsłuch bez zapisu: nagłówek i Teraz gra pokazują „Z wyszukiwania — niezapisana”)
  i „Dodaj” („Dodawanie…” → „Zapisana”); wynik już zapisany ma znacznik „Zapisana”, odtwarza się
  jako ta stacja (GRA). Wyniki tylko w pamięci karty, kasowane przy wylogowaniu; ponowne
  wyszukiwanie po odświeżeniu strony. Dane z katalogu wyłącznie przez `textContent`.
- [F] Audio (WWW-050): „Maksymalna głośność” / „Poziom LINE”, tryb wyjścia, głośność po
  starcie, tryb enkodera — jednym `PATCH` tylko zmienionych pól, z błędem przy polu i
  ostrzeżeniem, gdy inne okno zmieniło te same ustawienia (bez cichego nadpisania).
- [F] Wyświetlacz (WWW-060, 2.0.9, M5c): jasność podświetlenia 5–100 %, prędkość
  przewijania 10–120 px/s, pauza przewijania 0–10 s (pole w sekundach z jednym miejscem po
  przecinku, wysyłane jako `scrollPauseDs`), czas powrotu 0–120 s (0 = bez powrotu). To ten sam
  magazyn co MENU → WYŚWIETLACZ: `PATCH /api/v2/settings` tylko ze zmienionymi polami tej
  sekcji i z `revision` (`409 conflict` zamiast cichego nadpisania), błąd przy polu
  (`aria-invalid`, `role=alert`), zmiana z MENU albo z innego okna pokazana jako komunikat,
  ten sam klucz zmieniony z obu stron wymaga drugiego „Zapisz”. Zmiana działa od razu (L0:
  `PANEL backlight=` po kliknięciu). Karta „Obsługiwane panele” według `config.effective.display`
  (ST7796S 480×320 — wszystkie cztery ustawienia; OLED planowane). „Wizualizacja: Analizator
  widma (Spectrum)” — nieaktywne, znacznik „wkrótce”, bez makiety. Kontrast, inwersja i motyw
  TFT nie są w API — brak w panelu.
- [F] Sprzęt (WWW-070): katalog z dostępnością i wybór `audio_out` z jawnym `restartRequired`;
  od 2.0.9 „Wejście lokalne”: EC11 / Buttons3 / Brak (`PUT /api/v2/config/hardware
  {"input":"ec11"|"buttons3"|"input_none"}`, po restarcie) z opisem skutku — „Brak” wyłącza
  enkoder i KEY, POWER działa zawsze. Stan „Teraz działa: … / Po ponownym uruchomieniu: …”.
  Zmiana z innego okna (WebSocket `config`) jest ogłaszana, a zapis ponad nią wymaga drugiego
  „Zapisz” (konfiguracja sprzętu nie ma rewizji w API — sprawdzenie po stronie panelu na
  podstawie stanu z WebSocket).
- [F] System (część WWW-080): firmware, build, płyta, adres IP, czas pracy, pamięć, stan sieci.
- [F] Sieć (część WWW-080, 2.0.10, M4e; [WIFI.md](WIFI.md)): stan, SSID w użyciu, adres IP,
  sygnał, „Zapisana w urządzeniu”, wynik ostatniej zmiany; „Szukaj sieci” (lista 2,4 GHz jako
  tekst, Enterprise/WEP wyłączone) i formularz zmiany: SSID, hasło ukryte z „Pokaż hasło” (puste =
  bez zmian dla zapisanej sieci), „Sieć otwarta” z ostrzeżeniem i potwierdzeniem. Hasło nigdy nie
  jest wyświetlane ani zwracane przez API; pole czyszczone po wysłaniu. Po „Zmień sieć” panel
  śledzi zmianę do 90 s: sukces („Połączono z nową siecią i zapisano ją”), rollback z błędem przy
  polu („Błędne hasło. Przywrócono poprzednią sieć.”) albo utrata urządzenia pod starym adresem
  (podpowiedź: nowy adres na wyświetlaczu).
- [F] Portal konfiguracji Wi‑Fi (`web/portal/`, osobny frontend, tylko na AP konfiguracyjnym):
  lista sieci, sieć ukryta, hasło z „Pokaż hasło”, ostrzeżenie o sieci otwartej, stany
  szukania/braku sieci/łączenia/złego hasła/braku DHCP/przekroczenia czasu/sukcesu z adresem w
  sieci domowej i „Zakończ konfigurację”.
- [F] Nieaktywne pozycje „wkrótce” w nawigacji: Biblioteka, Home Assistant,
  Aktualizacja — bez kontrolek.
- Brakuje do Stable: import/eksport i zamiana
  „Artysta - Tytuł” (WWW-032, WWW-033), biblioteka SD/DLNA (WWW-040), z WWW-060 kontrast/inwersja/motyw
  (gdy panel i API je obsłużą), RTC, OTA i restart z panelu (WWW-080…083; Wi‑Fi od 2.0.10), HA (§6), źródła inne niż radio w pilocie,
  odbiór wyglądu i obsługi przez OWNERA. HTTP bez TLS w LAN.
