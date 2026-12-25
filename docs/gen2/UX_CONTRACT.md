# GEN2 — kontrakt UX (Stable 1.0)

Jedyna norma zachowania VoxOne GEN2 widocznego dla użytkownika. Wynika z decyzji OWNERA
w [UX_DECISIONS.md](UX_DECISIONS.md). Architekturę opisuje [UI_CORE.md](UI_CORE.md), układy
ekranów [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md), panel WWW [WWW_PANEL.md](WWW_PANEL.md),
fakty GEN1 i HA [SUPPLEMENT_AUDIT.md](SUPPLEMENT_AUDIT.md). Dokumenty UX GEN1 (`docs/VOXONE_SPEC.md`
i inne) są archiwum i tej normy nie uzupełniają.

Każde wymaganie ma ID i kryterium testu. „Musi” i „nie może” są wiążące. Kwestie
nierozstrzygnięte są wyłącznie w §15 (O-xx) i nie wolno ich implementować na podstawie
domysłu.

---

## 1. Pojęcia

- **Ekrany użytkowe:** PLAYER, GŁOŚNOŚĆ, STACJA (lista stacji radia), PLIKI (lista plików
  i folderów DLNA/SD), ŹRÓDŁA, MENU.
- **Ekrany systemowe:** start, aktualizacja, SETUP/Recovery, komunikat krótki (np.
  `LINE — stały poziom`). Ich zawartość opisuje [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md).
- **Gesty wejścia:** OBRÓT‑L, OBRÓT‑P, KLIK, DWUKLIK, DŁUGO (enkoder EC11 albo Buttons3,
  UX-INP-002) oraz POWER‑KLIK, POWER‑DWUKLIK i POWER‑DŁUGO (osobny przycisk POWER).
- **Tryb enkodera:** Głośność (domyślny) albo Nawigacja (UX-INP-001).
- **Wyjście:** lokalne (regulowana głośność) albo LINE (stały poziom, UX-LVL-005).
- **Pending:** wybór podświetlony na liście albo w ŹRÓDŁACH, jeszcze niezatwierdzony.
- **Szkic:** wartość nastawy w MENU w trakcie edycji, jeszcze niezatwierdzona.
- **Czas powrotu:** wspólny timeout ekranów innych niż PLAYER (UX-TMO-001).

## 2. Zasady ogólne

- **UX-GEN-001** Gest jest interpretowany wyłącznie przez bieżący ekran, według tabeli §3.
  Gest bez przypisania jest ignorowany, bez efektu ubocznego.
  *Test:* każda komórka tabeli §3 jako przypadek; gesty „ignorowany” nie zmieniają ekranu,
  dźwięku ani ustawień.
- **UX-GEN-002** Ekrany GŁOŚNOŚĆ, STACJA, PLIKI, ŹRÓDŁA i MENU otwiera się wyłącznie
  z PLAYER. Z żadnego z nich nie da się gestem przejść bezpośrednio do innego. Najpierw
  musi nastąpić powrót do PLAYER (wyjście, anulowanie albo timeout).
  *Test:* z każdego ekranu niebędącego PLAYER każdy gest prowadzi do tego samego ekranu
  albo do PLAYER, nigdy do trzeciego.
- **UX-GEN-003** Etykiety są po polsku. Dozwolone skróty to `BT`, `LINE`, `VU`, `IP`.
  *Test:* przegląd napisów wszystkich ekranów i panelu WWW.
- **UX-GEN-004** Nie ma wygaszaczy, screensaverów ani automatycznego przyciemniania.
  Podczas pracy widoczne są tylko ekrany z tego kontraktu.
  *Test:* 60 min bezczynności na PLAYER: ekran i jasność bez zmian.
- **UX-GEN-005** Zawsze aktywne jest dokładnie jedno źródło. Opuszczone źródło nie gra
  w tle.
  *Test:* szybkie przełączanie źródeł nie daje jednoczesnego dźwięku dwóch źródeł, a po
  opuszczeniu źródło nie ma aktywnego strumienia.

## 3. Tabela gestów (normatywna)

| Gest | PLAYER — tryb Głośność | PLAYER — tryb Nawigacja | PLAYER — LINE | GŁOŚNOŚĆ | STACJA / PLIKI | ŹRÓDŁA | MENU |
|---|---|---|---|---|---|---|---|
| OBRÓT‑L/P | otwiera GŁOŚNOŚĆ i zmienia poziom | otwiera listę bieżącego źródła z podświetleniem poprzedniej/następnej pozycji; BT/HA: komunikat `Brak listy` | jak tryb Nawigacja | zmienia zapamiętaną głośność (krok adaptacyjny) | przesuwa podświetlenie, bez zawijania | przesuwa podświetlenie, bez zawijania | przesuwa podświetlenie albo w edycji zmienia szkic |
| KLIK | PLAY/PAUSE bieżącego źródła | PLAY/PAUSE bieżącego źródła | PLAY/PAUSE bieżącego źródła | MUTE / UNMUTE | zatwierdza i wraca do PLAYER | zatwierdza i wraca do PLAYER | wejście do podmenu, przełączenie albo zatwierdzenie edycji; zostaje w MENU |
| DWUKLIK | otwiera ŹRÓDŁA | otwiera ŹRÓDŁA | otwiera ŹRÓDŁA | ignorowany | ignorowany | ignorowany | poziom wyżej; w korzeniu PLAYER |
| DŁUGO | lista lub biblioteka bieżącego źródła; BT/HA: komunikat `Brak listy` | otwiera GŁOŚNOŚĆ | komunikat `LINE — stały poziom`, bez zmiany ekranu | zamyka do PLAYER, zachowuje wartość i MUTE | anuluje wybór, wraca do PLAYER | anuluje wybór, wraca do PLAYER | poziom wyżej; w edycji anuluje szkic; w korzeniu PLAYER |
| POWER‑KLIK | MUTE / UNMUTE | MUTE / UNMUTE | MUTE / UNMUTE | wraca do PLAYER bez zmiany dźwięku | wraca do PLAYER bez zatwierdzania | wraca do PLAYER bez zmiany źródła | wraca do PLAYER, odrzuca szkic |
| POWER‑DWUKLIK | otwiera MENU | otwiera MENU | otwiera MENU | brak akcji | brak akcji | brak akcji | brak akcji |
| POWER‑DŁUGO (~3 s) | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY |
| Czas powrotu | — | — | — | zamyka do PLAYER, zachowuje wartość i MUTE | anuluje wybór, wraca do PLAYER | anuluje wybór, wraca do PLAYER | odrzuca szkic, zamyka do PLAYER |

POWER‑DWUKLIK poza PLAYER nie ma akcji, bo MENU otwiera się wyłącznie z PLAYER (UXD-021).
Źródła bez listy (VoxOneBT, HA): UX-PLY-008. Znaczenie PLAY/PAUSE dla źródeł bez pauzy:
O-04. W PLIKI KLIK na folderze lub na `..` zmienia poziom i zostaje w PLIKI (UX-LST-007).

## 4. PLAYER

- **UX-PLY-001** Tryb Głośność z wyjściem lokalnym: pierwszy obrót otwiera GŁOŚNOŚĆ i od razu
  zmienia poziom o krok.
  *Test:* jeden ząbek w prawo na PLAYER daje ekran GŁOŚNOŚĆ i wartość +1 %.
- **UX-PLY-002** Tryb Nawigacja albo LINE: obrót otwiera listę bieżącego źródła (STACJA dla
  radia, PLIKI dla DLNA/SD; dla BT i HA: UX-PLY-008) z podświetloną pozycją następną (w prawo) albo poprzednią
  (w lewo). Na pierwszej albo ostatniej pozycji podświetlenie zostaje na miejscu. Dźwięk
  się nie zmienia.
  *Test:* w trakcie PLAY stacji 3 z 5 obrót w prawo daje STACJA z podświetleniem 4/5, a
  stacja 3 gra dalej; dla stacji 5/5 obrót w prawo daje podświetlenie 5/5.
- **UX-PLY-003** KLIK na PLAYER (bez pending) przełącza PLAY/PAUSE bieżącego źródła.
  *Test:* KLIK w PLAY daje pauzę albo stop zgodnie z O-04; drugi KLIK wznawia.
- **UX-PLY-004** DWUKLIK na PLAYER otwiera ŹRÓDŁA.
- **UX-PLY-005** DŁUGO na PLAYER: tryb Głośność otwiera listę lub bibliotekę bieżącego źródła
  (dla BT i HA: UX-PLY-008); tryb Nawigacja otwiera GŁOŚNOŚĆ; LINE pokazuje krótki komunikat `LINE — stały poziom`
  i zostaje na PLAYER.
  *Test:* trzy przypadki; w LINE ekran GŁOŚNOŚĆ się nie pojawia.
- **UX-PLY-006** POWER‑KLIK na PLAYER przełącza MUTE/UNMUTE, także w LINE.
  *Test:* LINE + POWER‑KLIK wycisza wyjście; ponowny klik przywraca poziom LINE.
- **UX-PLY-007** POWER‑DWUKLIK na PLAYER otwiera MENU na poziomie korzenia.
- **UX-PLY-008** VoxOneBT i HA nie mają listy. Na PLAYER obrót w trybie Nawigacja i w LINE
  oraz DŁUGO w trybie Głośność pokazują tylko krótki komunikat `Brak listy`, bez zmiany
  ekranu i dźwięku. DŁUGO w trybie Nawigacja nadal otwiera GŁOŚNOŚĆ, a w LINE pokazuje
  `LINE — stały poziom`. KLIK, DWUKLIK i POWER działają normalnie.
  *Test:* źródło BT, tryb Nawigacja, obrót: `Brak listy`, PLAYER bez zmian; tryb Głośność,
  DŁUGO: `Brak listy`; tryb Nawigacja, DŁUGO: GŁOŚNOŚĆ.

## 5. GŁOŚNOŚĆ

- **UX-VOL-001** GŁOŚNOŚĆ istnieje tylko przy wyjściu lokalnym i otwiera się tylko z PLAYER
  (UX-PLY-001, UX-PLY-005).
- **UX-VOL-002** Obrót zmienia zapamiętaną głośność 0–100 %. W MUTE zmienia tylko wartość
  pamiętaną: dźwięk pozostaje wyciszony, a ekran nadal pokazuje `MUTE`.
  *Test:* MUTE, 5 ząbków w prawo: cisza, ekran `MUTE`; po UNMUTE wartość większa o 5 %.
- **UX-VOL-003** Krok adaptacyjny: wolny obrót oraz pojedyncze A/B dają 1 punkt procentowy.
  Szybki obrót albo przytrzymanie stopniowo zwiększa krok do 2, potem do 5 punktów. Po
  zwolnieniu krok wraca do 1. Krok adaptacyjny dotyczy wyłącznie głośności, nigdy list
  ani menu. Progi czasowe: [UI_CORE.md](UI_CORE.md) §6.
  *Test:* zarejestrowana seria impulsów daje sekwencję kroków 1…2…5; po przerwie znowu 1.
  Ta sama seria na liście przesuwa o 1 pozycję na ząbek.
- **UX-VOL-004** KLIK przełącza MUTE/UNMUTE. POWER‑KLIK wraca do PLAYER bez zmiany dźwięku.
  DŁUGO i czas powrotu zamykają do PLAYER, zachowując wartość i MUTE. DWUKLIK jest
  ignorowany.
- **UX-VOL-005** Zawartość ekranu: §10 (szablon).

## 6. STACJA i PLIKI

- **UX-LST-001** STACJA i PLIKI mają jeden wspólny model wyboru i otwierają się tylko
  z PLAYER.
- **UX-LST-002** Obrót oraz A/B przesuwa tylko podświetlenie i zatrzymuje się na pierwszej
  albo ostatniej pozycji, **bez zawijania**.
  *Test:* na pozycji 1/N obrót w lewo zostawia 1/N; na pozycji N/N obrót w prawo zostawia N/N.
- **UX-LST-003** Do zatwierdzenia bieżący dźwięk trwa bez zmian.
  *Test:* przewinięcie całej listy nie przerywa audio ani nie zmienia metadanych na PLAYER.
- **UX-LST-004** KLIK zatwierdza i wraca do PLAYER:
  - inna pozycja podczas odtwarzania: przełącza i odtwarza nową;
  - dowolna pozycja w STOP: uruchamia wybraną;
  - pozycja, która właśnie gra: bez ponownego wczytywania, tylko powrót do PLAYER.

  *Test:* trzy przypadki; w trzecim strumień nie jest ponownie otwierany (brak nowego
  połączenia).
- **UX-LST-005** DŁUGO albo czas powrotu anuluje wybór i wraca do PLAYER bez zmiany dźwięku.
  DWUKLIK jest ignorowany. POWER‑KLIK wychodzi bez zatwierdzania.
- **UX-LST-006** NEXT/PREV z API, WebSocket albo innego przycisku działa dokładnie jak ruch
  podświetlenia o jedną pozycję. Nigdy nie uruchamia odtwarzania (ani w PLAY, ani w STOP),
  wymaga zatwierdzenia i nie zawija.
  Dla źródeł bez listy (VoxOneBT, HA) NEXT/PREV z API zwraca błąd
  `unsupported_for_source` i niczego nie zmienia.
  *Test:* PLAY stacji 2, `next` przez API: stacja 2 gra dalej, a wybór pokazuje 3. Na
  ostatniej pozycji `next` nic nie zmienia. Źródło BT, `next`: odpowiedź
  `unsupported_for_source`, brak zmiany.
- **UX-LST-007** Foldery w PLIKI: w każdym katalogu niebędącym korzeniem pierwsza pozycja to
  wirtualny wpis `.. — folder wyżej`. KLIK na `..` przechodzi poziom wyżej, a KLIK na
  folderze wchodzi do niego; w obu przypadkach PLIKI zostaje otwarte. KLIK na pliku działa
  jak w UX-LST-004. `x/y` liczy wszystkie wyświetlone pozycje razem z `..`. DŁUGO i czas
  powrotu zamykają bibliotekę do PLAYER. Bez nowego gestu. Zachowanie `..` w korzeniu: O-19.
  *Test:* folder z 3 plikami: lista `..`, plik 1, plik 2, plik 3, licznik `1/4` na `..`;
  KLIK na `..` daje katalog nadrzędny; DŁUGO w podfolderze daje PLAYER.

## 7. ŹRÓDŁA

- **UX-SRC-001** ŹRÓDŁA otwiera tylko DWUKLIK z PLAYER. Podświetlenie startuje na aktywnym
  źródle.
- **UX-SRC-002** Obrót tylko przesuwa podświetlenie, bez przełączania i bez zawijania.
  *Test:* przewinięcie listy nie zmienia aktywnego źródła ani dźwięku; na końcach
  podświetlenie się zatrzymuje.
- **UX-SRC-003** KLIK zatwierdza wybór i wraca do PLAYER. Wybór źródła już aktywnego to
  no-op: bez zmiany stanu, strumienia i bufora.
- **UX-SRC-004** DŁUGO albo czas powrotu anuluje i wraca do PLAYER. DWUKLIK jest ignorowany.
  POWER‑KLIK wychodzi bez zmiany.
- **UX-SRC-005** Kolejność: Radio internetowe, VoxOneBT, Home Assistant, DLNA, SD. Lista
  zawiera tylko źródła dostępne w danej konfiguracji. Nie ma AUX ani S/PDIF.
  *Test:* kolejność na ekranie i w API jest zgodna; brak pozycji niedostępnych.
- **UX-SRC-006** Połączenie telefonu z VoxOneBT nie przełącza źródła.
  *Test:* Radio gra, telefon łączy się i odtwarza: aktywne nadal Radio, słychać tylko Radio.
- **UX-SRC-007** Powrót do źródła odtwarza zapamiętaną intencję: było PLAY, to wznawia
  (radio jako nowe połączenie LIVE); było STOP, to pozostaje STOP.
  *Test:* Radio PLAY, potem DLNA, potem Radio: ta sama stacja gra od nowa. Radio STOP, potem
  BT, potem Radio: cisza.
- **UX-SRC-008** Jedynym automatycznym przełączeniem źródła jest przejęcie przez Home
  Assistant według §7a.

## 7a. Home Assistant

- **UX-HA-001** HA jest źródłem audio (UX-SRC-005). HA nie wysyła dźwięku: przekazuje adres
  HTTP(S), który VoxOne pobiera i dekoduje. Integracja jest lokalna (REST + WebSocket), bez
  MQTT.
- **UX-HA-002** Jawne polecenie odtworzenia (`play_media` / `ha_play`) z uwierzytelnionego HA
  może przejąć odtwarzanie i przełączyć aktywne źródło na HA. Przejście odbywa się
  z kontrolowanym fade, a aktywna jest zawsze tylko jedna sesja.
  *Test:* Radio gra, HA wysyła materiał: radio wycisza się płynnie, gra materiał HA, nigdy
  oba naraz.
- **UX-HA-003** Przy przejęciu VoxOne zapamiętuje stan sprzed przejęcia: źródło, stację lub
  utwór, intencję PLAY/STOP i pozycję, jeśli źródło ją wspiera. Kolejne materiały HA w
  trakcie tego samego przejęcia nie nadpisują zapamiętanego stanu.
  *Test:* Radio stacja 3 PLAY, HA materiał A, potem B: po końcu B powrót do stacji 3.
- **UX-HA-004** Po naturalnym końcu materiału HA VoxOne wraca do źródła sprzed przejęcia
  i wznawia je według zapamiętanej intencji:
  - radio łączy się ponownie z tą samą stacją;
  - DLNA i SD wznawiają poprzedni utwór od zapamiętanej pozycji, a gdy to niemożliwe, od
    początku z jawnym komunikatem;
  - VoxOneBT przywraca tor, jeśli moduł jest nadal połączony;
  - przy intencji STOP dźwięk nie startuje automatycznie.

  *Test:* cztery przypadki, plus Radio STOP, przejęcie, koniec: Radio w STOP, cisza.
- **UX-HA-005** Gdy HA było już aktywnym źródłem (np. wybranym ręcznie), po końcu materiału
  zostaje HA bezczynne, bez powrotu i bez startu innego dźwięku.
- **UX-HA-006** Błąd lub odrzucenie materiału HA po rozpoczęciu przejęcia też powoduje powrót
  do źródła sprzed przejęcia, z krótkim komunikatem o błędzie.
  *Test:* HA wysyła adres niedziałającego strumienia: komunikat, powrót do poprzedniego
  źródła według UX-HA-004.
- **UX-HA-007** Ręczne działanie użytkownika w VoxOne (wybór źródła, STOP, standby) anuluje
  zaplanowany powrót. Po STOP lub standby źródłem pozostaje HA, a po ręcznym wyborze —
  wybrane źródło. Wpływ innych działań (głośność, MUTE, PLAY/PAUSE): O-21.
  *Test:* przejęcie, STOP na VoxOne, koniec materiału: brak powrotu, HA w STOP.
- **UX-HA-008** Połączenie telefonu z VoxOneBT nigdy nie przełącza źródła (UX-SRC-006).
  Przejęcie dotyczy wyłącznie HA.
- **UX-HA-009** VoxOne raportuje przez API i WebSocket stan przejęcia (aktywne / brak), źródło
  powrotu i wynik powrotu, tak aby VoxOneHA mógł go pokazać.
- **UX-HA-010** Fizyczny test z prawdziwym Home Assistant jest obowiązkowy przed Stable.
  Testy na hoście go nie zastępują.

## 8. MENU

- **UX-MNU-001** MENU otwiera wyłącznie POWER‑DWUKLIK z PLAYER. MENU nie otwiera ekranów
  GŁOŚNOŚĆ, STACJA, PLIKI ani ŹRÓDŁA.
- **UX-MNU-002** Obrót przesuwa podświetlenie, a w edycji zmienia wartość szkicu. KLIK
  wchodzi do podmenu, przełącza wartość dwustanową albo zatwierdza edycję i zostaje w MENU.
  Moment trwałego zapisu: O-08.
- **UX-MNU-003** DŁUGO: poziom wyżej; w edycji anuluje szkic; w korzeniu wraca do PLAYER.
  DWUKLIK: poziom wyżej; w korzeniu PLAYER.
- **UX-MNU-004** Czas powrotu odrzuca niezapisany szkic i zamyka MENU do PLAYER. POWER‑KLIK
  natychmiast wraca do PLAYER, odrzucając szkic.
  *Test:* edycja jasności bez zatwierdzenia, potem timeout: jasność poprzednia.
- **UX-MNU-005** Zakres menu lokalnego Stable 1.0:
  - **AUDIO:** tryb wyjścia (lokalne/LINE), jedna nastawa „Maksymalna głośność” / „Poziom
    LINE” (etykieta zależna od trybu, UX-LVL-007), głośność po starcie, tryb enkodera;
  - **WYŚWIETLACZ:** motyw TFT, jasność, kontrast i inwersja (jeśli wspierane), prędkość
    i pauza przewijania, czas powrotu, orientacja (jeśli wspierana);
  - **INFORMACJE:** tylko odczyt, zawartość do ustalenia.

  Poza menu: konfiguracja sprzętu, Wi-Fi, OTA, factory reset i Recovery.
  *Test:* w menu brak innych pozycji; pozycje niewspierane przez daną klasę ekranu są ukryte.

## 9. POWER i SOFT_STANDBY

- **UX-PWR-001** POWER‑DŁUGO (~3 s) na dowolnym ekranie przechodzi do SOFT_STANDBY:
  zatrzymuje audio, czyści i fizycznie wygasza panel.
  *Test:* po standby brak dźwięku i brak podświetlenia (TFT) albo pikseli (OLED).
- **UX-PWR-002** Wybudzenie przyciskiem POWER rysuje PLAYER od nowa z zapamiętanym źródłem
  i stacją, bez autoodtwarzania; dźwięk czeka na PLAY. Inne źródła wybudzenia: O-05.
  *Test:* standby podczas PLAY, potem wybudzenie: PLAYER z tą samą stacją, cisza do KLIK.
- **UX-PWR-003** To samo naciśnięcie, które wprowadziło urządzenie w standby, nie może go
  wybudzić. Wymagane jest zwolnienie i nowe świadome naciśnięcie (guard).
  *Test:* przytrzymanie POWER dłużej niż 3 s i zwolnienie: urządzenie zostaje w standby.

## 10. Wspólny szablon ekranów i treść

Szablon ma trzy strefy: nagłówek, środek i dół (geometria: [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md)).

- **UX-SCR-001 GŁOŚNOŚĆ:** nagłówek `GŁOŚNOŚĆ`, środek duża wartość `0–100%`, dół
  `IP: <adres>` albo `IP: ---` bez połączenia.
  - MUTE: nagłówek `GŁOŚNOŚĆ • MUTE`, środek `MUTE` zamiast liczby, dół jak wyżej.
  - LINE: nagłówek `GŁOŚNOŚĆ • LINE`, środek `LINE` zamiast liczby, dół jak wyżej. Wariant
    jest wyłącznie informacyjny; w LINE użytkownik go nie otwiera (UX-PLY-005). Kiedy się
    pojawia: O-16.
- **UX-SCR-002 STACJA:** nagłówek `STACJA`, środek nazwa podświetlonej stacji, dół `x/y`
  (pozycja podświetlona / liczba stacji) oraz `GRA` wyłącznie przy stacji faktycznie
  odtwarzanej, nie przy samym podświetleniu.
  *Test:* stacja 2 gra, podświetlona 3: brak `GRA`; podświetlona 2: `GRA`; w STOP `GRA`
  nie występuje.
- **UX-SCR-003 PLIKI:** nagłówek źródła albo listy, środek podświetlony plik, folder albo
  wpis `.. — folder wyżej`, dół `x/y` liczony razem z `..` (UX-LST-007).
- **UX-SCR-004 MENU:** nagłówek bieżącego poziomu (`MENU` w korzeniu, w podmenu nazwa
  działu), środek podświetlona pozycja albo nastawa, dół `x/y` w bieżącym poziomie.
- **UX-SCR-005** Długi napis przewija się płynnie tylko w aktywnej środkowej pozycji, po
  pauzie początkowej, z resetem przy każdej zmianie pozycji lub treści. Nagłówki, liczniki,
  `GRA`, IP i ikony się nie ruszają. Tekst mieszczący się stoi. Prędkość i pauza to wspólne
  ustawienia (UX-MNU-005).
  *Test:* długa nazwa stacji przewija się po pauzie; zmiana podświetlenia restartuje od
  początku z pauzą; krótka nazwa się nie rusza.

## 11. Głośność i LINE

- **UX-LVL-001** Skala użytkownika to 0–100 %, względna wobec „Maksymalnej głośności”:
  100 % odpowiada limitowi, a rzeczywisty poziom wyjścia nie przekracza limitu.
  *Test:* limit 75 %, użytkownik 100 %: poziom wyjścia równy 75 % skali bezwzględnej.
- **UX-LVL-002** Wartości fabryczne: start 25 %, nastawa „Maksymalna głośność” / „Poziom LINE”
  75 % (UX-LVL-007), wyjście lokalne, enkoder w trybie Głośność. Wszystkie są konfigurowalne.
- **UX-LVL-003** Głośność po starcie: `Stała` (domyślnie 25 %) albo `Ostatnia` (poziom
  z wyłączenia). MUTE nie nadpisuje ostatniej głośności. „Ostatnia” jest zapisywana
  z debounce po regulacji oraz przy standby. W LINE to pole jest nieaktywne.
  *Test:* `Ostatnia`, ustaw 40 %, MUTE, standby, wybudzenie albo restart: 40 %.
- **UX-LVL-004** Limit obowiązuje każde źródło poleceń: lokalne, WWW, API i WebSocket.
  Obniżenie limitu natychmiast obniża rzeczywistą głośność.
  *Test:* limit z 75 % na 50 % podczas odtwarzania: wyjście spada od razu.
- **UX-LVL-005** LINE: lokalna regulacja wyłączona, a stały poziom wyjścia jest równy
  wspólnej nastawie z UX-LVL-007. Enkoder automatycznie pracuje w trybie Nawigacja.
  Lokalna głośność jest pamiętana do powrotu.
  *Test:* LINE, potem obrót: lista, bez zmiany poziomu; powrót do wyjścia lokalnego
  przywraca poprzednią głośność.
- **UX-LVL-006** Przełączenie lokalne ↔ LINE odbywa się z kontrolowanym wyciszeniem, bez
  trzasku i nigdy ponad bezpieczny limit.
  *Test:* pomiar wyjścia podczas przełączania: brak skoku powyżej docelowego poziomu.
- **UX-LVL-007** „Maksymalna głośność” i „Poziom LINE” to jedna wspólna nastawa
  kalibracyjna, domyślnie 75 %. Przy wyjściu lokalnym jest sufitem skali (UX-LVL-001) z
  etykietą „Maksymalna głośność”; w LINE jest stałym poziomem wyjścia z etykietą „Poziom
  LINE”. Nie ma dwóch niezależnych wartości.
  *Test:* ustaw „Maksymalna głośność” 60 %, przełącz na LINE: „Poziom LINE” pokazuje 60 %
  i wyjście ma ten poziom; zmiana w LINE zmienia też sufit po powrocie.

## 12. Czas powrotu

- **UX-TMO-001** Jedno ustawienie „Czas powrotu”: 0–120 s, domyślnie 10 s, 0 wyłącza
  auto-powrót. Odliczanie trwa od ostatniego zdarzenia użytkownika na danym ekranie.
- **UX-TMO-002** Dotyczy GŁOŚNOŚCI (zamyka, zachowując wartość i MUTE), STACJI i PLIKÓW
  oraz ŹRÓDEŁ (anuluje wybór) i MENU (odrzuca szkic). Zawsze wraca do PLAYER.
  *Test:* dla każdego ekranu: po 10 s bezczynności PLAYER; gest w 9. sekundzie restartuje
  odliczanie; dla 0 brak powrotu.

## 13. Wyświetlacz, VU i sekrety

- **UX-DSP-001** VU pokazuje realny poziom audio ze stabilnym opadaniem peaku. Bez audio
  (STOP, PAUSE, brak danych) VU jest neutralne. Wskazania demonstracyjne są zabronione.
- **UX-DSP-002** Spectrum (tylko `COLOR480x320`, opcja) korzysta z prawdziwego FFT audio.
  Jest dostępne tylko po przejściu budżetu CPU/FPS bez wpływu na audio; w przeciwnym razie
  jest wyłączone w Stable.
- **UX-DSP-003** Na ekranie nie ma heapbaru ani paska bufora.
- **UX-DSP-004** Domyślna orientacja ST7796S jest obrócona o 180° względem GEN1.
- **UX-SEC-001** Kod SETUP i hasło sesyjne (np. AP Recovery) mogą pojawić się wyłącznie na
  fizycznie podłączonym lokalnym ekranie Stable (`COLOR480x320`, `GRAY256x64`, `MONO128x64`)
  oraz celowo na fizycznie podłączonej natywnej konsoli USB, niezależnie od obecności ekranu.
  Nigdy w WWW, API, WebSocket, telemetrii ani plikach logów. Kody są krótkotrwałe, losowe
  i czytelne.
  *Test:* przegląd odpowiedzi API i WS, telemetrii oraz zapisanych logów: brak kodu i hasła.
  Kod widoczny na ekranie i na konsoli USB.
- **UX-SEC-002** Narzędzia testowe i HIL nie kopiują kodów ani haseł z konsoli USB do
  pakietów dowodowych.
  *Test:* skan pakietu HIL po teście setupu: brak kodu.

## 14. Wejścia

- **UX-INP-001** Tryby enkodera: Głośność (domyślny) i Nawigacja, bez trzeciego trybu.
  W LINE obowiązuje zachowanie trybu Nawigacja (UX-LVL-005).
- **UX-INP-002** Buttons3 działa jak enkoder 1:1: A = OBRÓT‑L, B = OBRÓT‑P, KEY = KLIK,
  DWUKLIK i DŁUGO. Ten sam rozpoznawacz gestów i te same testy.
  *Test:* zestaw testów gestów wykonany dla EC11 i Buttons3 daje identyczne wyniki.
- **UX-INP-003** Fizyczny kierunek obrotu koryguje deskryptor płyty, a nie zmiana znaczenia
  gestów.

## 15. Kwestie otwarte

### 15.1. Do decyzji OWNERA

| ID | Kwestia |
|---|---|
| O-02 | Wartości czasów gestów: okno dwukliku, próg DŁUGO enkodera (POWER‑DŁUGO ~3 s ustalone). |
| O-04 | PLAY/PAUSE dla źródeł bez pauzy (radio LIVE, HA): PLAY/STOP? |
| O-05 | Czy coś poza POWER wybudza (enkoder, WWW/API, HA)? |
| O-06 | Źródło i stacja po zimnym starcie (dotąd ustalone tylko po wybudzeniu z SOFT_STANDBY). |
| O-08 | Moment trwałego zapisu nastawy w MENU: przy zatwierdzeniu KLIK czy przy wyjściu z ekranem potwierdzenia. |
| O-13 | `display=NONE` z enkoderem: które gesty działają bez ekranu (np. czy obrót w trybie Głośność zmienia głośność bez widoku). |
| O-14 | Czy MUTE przetrwa SOFT_STANDBY i restart. |
| O-15 | Pozycje i zawartość ekranu INFORMACJE. |
| O-16 | Kiedy pojawia się wariant `GŁOŚNOŚĆ • LINE` (np. przy zmianie głośności z API w LINE). |
| O-17 | Polecenie odtworzenia z HA w SOFT_STANDBY: odrzucić, czy wybudzić i przejąć. |
| O-18 | Przejęcie przez HA, gdy poprzednie źródło było w PAUSE (DLNA/SD/BT): czy po powrocie pozostaje PAUSE. |
| O-19 | Wpis `..` w korzeniu biblioteki: wraca do PLAYER czy jest pomijany (UXD-033 dopuszcza oba; trzeba wybrać jedno). |
| O-20 | Polecenie HA odrzucone przed odtworzeniem (np. zły URL, brak uwierzytelnienia): czy to brak przejęcia z kodem błędu, czy UX-HA-006 (przejęcie i powrót). |
| O-21 | Czy głośność, MUTE i PLAY/PAUSE podczas przejęcia przez HA anulują zaplanowany powrót (UX-HA-007 wymienia tylko wybór źródła, STOP i standby). |

### 15.2. Wartości techniczne do ustalenia

Bez decyzji OWNERA, ale bez wartości:
- czas i krzywa fade przy przejęciu przez HA i przy powrocie (UX-HA-002);
- czas wyświetlania komunikatów krótkich (`Brak listy`, `LINE — stały poziom`, błąd HA);
- pozostałe parametry z [UI_CORE.md](UI_CORE.md) i [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md)
  oznaczone „DO USTALENIA” albo „DO ZAPROJEKTOWANIA”.

### 15.3. Rozstrzygnięte (2026-12-25)

| ID | Rozstrzygnięcie |
|---|---|
| O-01 | UXD-028, UXD-035, UXD-036 (panel WWW). |
| O-03 | UXD-034, UX-PLY-008 (`Brak listy`, `unsupported_for_source`). |
| O-07 | UXD-030, §7a (przejęcie przez HA i powrót). |
| O-09 | UXD-033, UX-LST-007 (wpis `..`). |
| O-10 | UXD-031, UX-LVL-007 (jedna nastawa). |
| O-11, O-12 | UXD-032, UX-SEC-001/002 (każdy lokalny ekran i konsola USB; obecne zachowanie firmware właściwe). |

## 16. Rozbieżności z obecnym kodem GEN2

Stan na `gen2` 87cbb59, przed implementacją UX (do wdrożenia w G2-UX):
- `POST /api/v2/playback` `next`/`previous` zawijają listę i uruchamiają odtwarzanie
  (`docs/GEN2_API.md`, „Radio”), wbrew UX-LST-006; brak `unsupported_for_source`;
- głośność API nie ma limitu, trybu LINE ani wspólnej nastawy (UX-LVL-001…007); po starcie
  25 % jest zgodne z UX-LVL-002;
- odtwarzanie przyjmuje tylko zapisane stacje: brak odsłuchu wyniku katalogu (UXD-035)
  i odtwarzania adresu od HA (UX-HA-002);
- nie ma UI Core, wyświetlaczy, wejść, standby, WebSocket, mDNS, przejęcia przez HA ani
  katalogu stacji.
