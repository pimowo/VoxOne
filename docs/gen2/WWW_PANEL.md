# GEN2 — panel WWW

Panel WWW Stable 1.0. Decyzje: UXD-027, UXD-028, UXD-035 i UXD-036 w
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

## 2. Stały nagłówek

- **WWW-010** Na każdej sekcji widoczne są: stan połączenia z urządzeniem, aktywne źródło
  i co gra, stan odtwarzania, głośność i MUTE oraz przycisk wylogowania.

## 3. Sekcje

### 3.1. Teraz gra (pilot)

- **WWW-020** Pokazuje źródło, stację lub utwór, wykonawcę lub audycję, kodek, bitrate oraz
  stan połączenia, buforowania lub błędu.
- **WWW-021** Sterowanie: PREV, PLAY/PAUSE, NEXT, STOP, głośność, MUTE.
- **WWW-022** NEXT i PREV tylko przesuwają wybór o jedną pozycję, bez startu i bez zawijania.
  Panel czeka na zatwierdzenie wyboru przez użytkownika (UX-LST-006). Dla BT i HA panel
  pokazuje odpowiedź `unsupported_for_source` jako niedostępność, bez udawania powodzenia.
- **WWW-023** Głośność: skala 0–100 % względna wobec „Maksymalnej głośności” (UX-LVL-001,
  UX-LVL-004). W LINE regulacja jest nieaktywna.

### 3.2. Stacje

- **WWW-030** „Moje stacje”: dodaj, edytuj, usuń, zmień kolejność, odtwórz. Znacznik „GRA”
  tylko przy stacji faktycznie odtwarzanej.
- **WWW-031** „Wyszukaj stacje”: wyniki z możliwością odsłuchania lub odtworzenia i dodania
  do „Moich stacji” (UXD-035). Szczegóły w §4.
- **WWW-032** Import i eksport listy: opcjonalnie, jeśli prosty w realizacji.

### 3.3. Biblioteka

- **WWW-040** SD i DLNA: przeglądanie folderów i utworów, kolejka. Sekcja widoczna tylko dla
  skonfigurowanych (dostępnych) źródeł.

### 3.4. Audio

- **WWW-050** Głośność, MUTE, jedna nastawa „Maksymalna głośność” / „Poziom LINE” (etykieta
  zależna od trybu, UX-LVL-007), tryb wyjścia (lokalne/LINE), głośność po starcie, tryb
  enkodera. Bez DSP i EQ.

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
  aktualizacja OTA z postępem i wynikiem.

### 3.8. Poza panelem 1.0

- **WWW-090** Brak: DSP, EQ, MQTT, pogody, imienin i serwera DLNA.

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
- **WWW-102** Nowy, bezpieczny backend. Nie dziedziczy automatycznie `setInsecure()`:
  połączenie z katalogiem musi mieć określony model zaufania TLS (sposób: §7, W-03).
- **WWW-103** Jasna obsługa stanów: offline, timeout, limit rozmiaru odpowiedzi, zajęte
  (jedno zadanie naraz), błędna odpowiedź katalogu — każdy z osobnym komunikatem.
- **WWW-104** Wynik przed dodaniem przechodzi tę samą walidację co ręcznie dodana stacja
  GEN2 (nazwa, URL, brak danych logowania). Rekordy oznaczone przez katalog jako
  niedziałające są pomijane.
- **WWW-105** Odsłuch wyniku jest odtwarzaniem w źródle Radio według zwykłych zasad (jedno
  źródło, UX-GEN-005). Czy i jak odsłuch wpływa na zapamiętaną stację: §7, W-07.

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
- Wymagania dla API i dla VoxOneHA: [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md) §2.4.

## 7. Kwestie otwarte

| ID | Kwestia |
|---|---|
| W-02 | Czy w WWW są restart, kopia i przywracanie konfiguracji oraz factory reset. OTA jest (WWW-080). |
| W-03 | Model zaufania TLS dla katalogu (paczka CA, wymaganie zegara/RTC, przypinanie), paginacja i liczba wyników. |
| W-04 | Korekta głośności stacji (`ovol`) i zamiana „Artysta - Tytuł” z GEN1: czy w Stable. |
| W-05 | Uwierzytelnianie klienta HA (WebSocket) wobec modelu konta G2-AUTH. |
| W-06 | Czy panel odzwierciedla na żywo stan ekranu lokalnego (np. otwartą listę i wybór). |
| W-07 | Odsłuch wyniku katalogu: czy zmienia zapamiętaną stację i co się dzieje po zakończeniu odsłuchu. |

Rozstrzygnięte 2026-12-25: W-01 (treść decyzji WWW, UXD-028); W-03 w części „odsłuch przed
dodaniem” (tak, UXD-035); W-04 w części import/eksport (opcjonalnie, WWW-032).

## 8. Stan obecny GEN2

- [F] `GET /` serwuje stronę „Sprzęt” z panelem administratora (`/app.mjs`, `/view.mjs`,
  `/auth.mjs`, `/app.css`; pliki z `web/`).
- [F] Logowanie, konto i sesja z CSRF (G2-AUTH). HTTP bez TLS w LAN.
- [F] Lista stacji (do 64) i sterowanie przez REST. `next`/`previous` są niezgodne
  z WWW-022 ([UX_CONTRACT.md](UX_CONTRACT.md) §16).
- [F] Brak WebSocket, katalogu stacji, biblioteki, ustawień audio i wyświetlacza oraz OTA
  w WWW.
