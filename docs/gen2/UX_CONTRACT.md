# GEN2 — kontrakt UX (zakres Stable)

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
- **Wyjście:** lokalne (regulowana głośność i MUTE) albo LINE (stały poziom, bez regulacji i bez
  MUTE, UX-LVL-005, UX-LVL-009).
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
| DWUKLIK | otwiera ŹRÓDŁA | otwiera ŹRÓDŁA | otwiera ŹRÓDŁA | ignorowany | ignorowany | ignorowany | poziom wyżej; w edycji odrzuca szkic i zostaje na pozycji; w korzeniu PLAYER |
| DŁUGO | lista lub biblioteka bieżącego źródła; BT/HA: komunikat `Brak listy` | otwiera GŁOŚNOŚĆ | komunikat `LINE — stały poziom`, bez zmiany ekranu | zamyka do PLAYER, zachowuje wartość i MUTE | anuluje wybór, wraca do PLAYER | anuluje wybór, wraca do PLAYER | poziom wyżej; w edycji odrzuca szkic i zostaje na pozycji; w korzeniu PLAYER |
| POWER‑KLIK | MUTE / UNMUTE | MUTE / UNMUTE | brak akcji (w LINE nie ma MUTE, UX-LVL-009) | wraca do PLAYER bez zmiany dźwięku | wraca do PLAYER bez zatwierdzania | wraca do PLAYER bez zmiany źródła | wraca do PLAYER, odrzuca szkic |
| POWER‑DWUKLIK | otwiera MENU | otwiera MENU | otwiera MENU | brak akcji | brak akcji | brak akcji | brak akcji |
| POWER‑DŁUGO (~3 s) | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY | SOFT_STANDBY |
| Czas powrotu | — | — | — | zamyka do PLAYER, zachowuje wartość i MUTE | anuluje wybór, wraca do PLAYER | anuluje wybór, wraca do PLAYER | odrzuca szkic, zamyka do PLAYER |

POWER‑DWUKLIK poza PLAYER nie ma akcji, bo MENU otwiera się wyłącznie z PLAYER (UXD-021).
Źródła bez listy (VoxOneBT, HA): UX-PLY-008. Znaczenie PLAY/PAUSE według źródła: UX-PLY-009.
W PLIKI KLIK na folderze lub na `..` zmienia poziom i zostaje w PLIKI (UX-LST-007).
Czasy gestów i rozstrzyganie KLIK/DWUKLIK: UX-INP-004…006. Przy `display=NONE` tabela nie
obowiązuje: działa tylko POWER według UX-INP-007.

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
  *Test:* KLIK w PLAY daje pauzę albo STOP zgodnie z UX-PLY-009; drugi KLIK wznawia.
- **UX-PLY-004** DWUKLIK na PLAYER otwiera ŹRÓDŁA.
- **UX-PLY-005** DŁUGO na PLAYER: tryb Głośność otwiera listę lub bibliotekę bieżącego źródła
  (dla BT i HA: UX-PLY-008); tryb Nawigacja otwiera GŁOŚNOŚĆ; LINE pokazuje krótki komunikat `LINE — stały poziom`
  i zostaje na PLAYER.
  *Test:* trzy przypadki; w LINE ekran GŁOŚNOŚĆ się nie pojawia.
- **UX-PLY-006** POWER‑KLIK na PLAYER przełącza MUTE/UNMUTE przy wyjściu lokalnym. W LINE
  POWER‑KLIK na PLAYER nie ma akcji (UX-LVL-009).
  *Test:* wyjście lokalne + POWER‑KLIK wycisza; ponowny klik przywraca poprzedni poziom; LINE +
  POWER‑KLIK: brak zmiany dźwięku i ekranu.
- **UX-PLY-007** POWER‑DWUKLIK na PLAYER otwiera MENU na poziomie korzenia.
- **UX-PLY-008** VoxOneBT i HA nie mają listy. Na PLAYER obrót w trybie Nawigacja i w LINE
  oraz DŁUGO w trybie Głośność pokazują tylko krótki komunikat `Brak listy`, bez zmiany
  ekranu i dźwięku. DŁUGO w trybie Nawigacja nadal otwiera GŁOŚNOŚĆ, a w LINE pokazuje
  `LINE — stały poziom`. KLIK, DWUKLIK i POWER działają normalnie (w LINE POWER‑KLIK bez akcji).
  *Test:* źródło BT, tryb Nawigacja, obrót: `Brak listy`, PLAYER bez zmian; tryb Głośność,
  DŁUGO: `Brak listy`; tryb Nawigacja, DŁUGO: GŁOŚNOŚĆ.
- **UX-PLY-009** Znaczenie PLAY/PAUSE (KLIK, WWW, API, HA) zależy od źródła (UXD-038):
  - radio LIVE: PAUSE zatrzymuje strumień (STOP); kolejny PLAY otwiera nowe połączenie LIVE,
    bez bufora i bez wznawiania od miejsca zatrzymania;
  - SD i DLNA: prawdziwa pauza; PLAY wznawia od zachowanej pozycji;
  - HA (*zastąpione w 2.0.12, §7a: STOP/PLAY lokalne, PLAY bez mediów → `no_media`*): polecenie transportu trafia do HA, a stan zmienia się dopiero po potwierdzeniu
    z HA (UX-HA-013); dla TTS i materiału bez pauzy HA odrzuca pauzę, VoxOne pokazuje krótki
    komunikat odmowy i niczego nie udaje; KLIK nie wykonuje ukrytego STOP (UXD-058).

  *Test:* radio PLAY, KLIK, KLIK: nowe połączenie (nowa sesja HTTP), dźwięk od bieżącego
  momentu audycji; plik SD 1:20, KLIK, KLIK: odtwarzanie od 1:20; HA TTS, PAUSE: odpowiedź
  z odmową, stan bez zmian.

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
  powrotu zamykają bibliotekę do PLAYER. Bez nowego gestu. W korzeniu wpisu `..` nie ma;
  z korzenia wychodzi się DŁUGO albo po czasie powrotu (UXD-048).
  *Test:* folder z 3 plikami: lista `..`, plik 1, plik 2, plik 3, licznik `1/4` na `..`;
  KLIK na `..` daje katalog nadrzędny; DŁUGO w podfolderze daje PLAYER; korzeń z 2 folderami:
  lista bez `..`, licznik `1/2`.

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

> **Decyzja architekta VOX-GEN2-26 (M4g, 2.0.12) — zastępuje część poniższych wymagań.**
> HA jest w firmware **zwykłym źródłem bez automatów**:
> - wybierane tylko jawnie (ŹRÓDŁA, WWW, `PUT /api/v2/sources`); wybór zatrzymuje bieżące źródło;
> - media przychodzą przez `POST /api/v2/ha/media` tylko przy aktywnym HA. W przeciwnym razie
>   `409 source_not_active`: samo otrzymanie URL-a nigdy nie przełącza źródła;
> - po końcu mediów urządzenie zostaje na HA (`finished`).
>
> Zapamiętanie stanu, przełączenie, wysłanie mediów i powrót (radio: ta sama stacja tylko, jeśli
> grało; STOP zostaje STOP; ręczna zmiana, STOP lub standby w trakcie → bez powrotu; kolejne
> media dziedziczą stan sprzed pierwszych) robi **integracja VoxOneHA ≥ 2.0.0**. Kontrakt:
> [GEN2_API.md](../GEN2_API.md) „Źródło Home Assistant”, README VoxOneHA.
>
> Status wymagań poniżej:
> - **Nadal obowiązują w firmware:** UX-HA-001 (`http://` i od 2.0.13 `https://` z weryfikacją
>   certyfikatu, UXD-063; w 2.0.12 `https://` dawało `tls_unverified`), UX-HA-005, UX-HA-008, UX-HA-010, UX-HA-011 (walidacja i autoryzacja przed
>   startem).
> - **Zastąpione — realizuje je VoxOneHA, nie firmware:** UX-HA-002 (przejęcie; bez fade),
>   UX-HA-003, UX-HA-004 (DLNA/SD/PAUSE — gdy te źródła powstaną), UX-HA-006, UX-HA-007,
>   UX-HA-009 (stan przejęcia raportuje integracja, urządzenie raportuje tylko stan źródła HA).
> - **Zastąpione / odłożone:** UX-HA-012 (wybudzenie ze standby przez media: dziś media
>   wymagają aktywnego HA; SOFT_STANDBY zatrzymuje media HA).
> - **Zastąpione:** UX-HA-013 / UX-PLY-009 dla HA. PLAY/STOP są lokalne: KLIK / STOP / PAUSE
>   zatrzymują media (jawny STOP, bez udawanej pauzy). PLAY bez grających mediów daje
>   `409 no_media`; stare media nie są odtwarzane ponownie.
>
> Pierwotna treść zostaje poniżej jako historia decyzji.

- **UX-HA-001** HA jest źródłem audio (UX-SRC-005). HA nie wysyła dźwięku: przekazuje adres
  HTTP(S), który VoxOne pobiera i dekoduje. Integracja jest lokalna (REST + WebSocket), bez
  MQTT.
- **UX-HA-002** Jawne polecenie odtworzenia (`play_media` / `ha_play`) z uwierzytelnionego HA
  może przejąć odtwarzanie i przełączyć aktywne źródło na HA. Przejście odbywa się
  z kontrolowanym fade, a aktywna jest zawsze tylko jedna sesja.
  *Test:* Radio gra, HA wysyła materiał: radio wycisza się płynnie, gra materiał HA, nigdy
  oba naraz.
- **UX-HA-011** Polecenie HA z nowym materiałem (`play_media`/`ha_play`) przechodzi walidację
  (adres, metadane) i autoryzację przed przejęciem (UXD-049). Odrzucenie przed startem zwraca błąd i nie zmienia bieżącego źródła,
  stanu ani dźwięku. Dopiero przyjęte polecenie rozpoczyna przejęcie.
  *Test:* Radio gra, HA wysyła niepoprawny URL albo polecenie bez sesji: błąd, radio gra dalej
  bez przerwy.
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
  - przy intencji STOP dźwięk nie startuje automatycznie;
  - źródło w PAUSE wraca w PAUSE na tej samej pozycji, bez automatycznego wznowienia; radio
    LIVE wraca zatrzymane (UXD-047);
  - przejęcie, które wybudziło urządzenie z SOFT_STANDBY, kończy się powrotem do SOFT_STANDBY
    (UX-HA-012).

  *Test:* cztery przypadki, plus Radio STOP, przejęcie, koniec: Radio w STOP, cisza; SD
  w PAUSE 2:05, przejęcie, koniec: SD w PAUSE na 2:05.
- **UX-HA-005** Gdy HA było już aktywnym źródłem (np. wybranym ręcznie), po końcu materiału
  zostaje HA bezczynne, bez powrotu i bez startu innego dźwięku.
- **UX-HA-006** Błąd lub odrzucenie materiału HA po przyjęciu polecenia (UX-HA-011) też powoduje powrót
  do źródła sprzed przejęcia, z krótkim komunikatem o błędzie.
  *Test:* HA wysyła adres niedziałającego strumienia: komunikat, powrót do poprzedniego
  źródła według UX-HA-004.
- **UX-HA-007** Zaplanowany powrót anulują wyłącznie: STOP użytkownika, wybór innego źródła
  i standby. Po STOP lub standby źródłem pozostaje HA, a po ręcznym wyborze — wybrane źródło.
  Głośność i MUTE nie anulują powrotu (w LINE są odrzucane, UX-LVL-009), a PLAY/PAUSE steruje
  materiałem HA (UX-HA-013) i też go nie anuluje (UXD-050).
  *Test:* przejęcie, STOP na VoxOne, koniec materiału: brak powrotu, HA w STOP; przejęcie,
  zmiana głośności i MUTE, koniec materiału: powrót do źródła sprzed przejęcia.
- **UX-HA-008** Połączenie telefonu z VoxOneBT nigdy nie przełącza źródła (UX-SRC-006).
  Przejęcie dotyczy wyłącznie HA.
- **UX-HA-009** VoxOne raportuje przez API i WebSocket stan przejęcia (aktywne / brak), źródło
  powrotu i wynik powrotu, tak aby VoxOneHA mógł go pokazać.
- **UX-HA-010** Fizyczny test z prawdziwym Home Assistant jest obowiązkowy przed Stable.
  Testy na hoście go nie zastępują.
- **UX-HA-012** W SOFT_STANDBY jawne uwierzytelnione `play_media`/`ha_play` z nowym materiałem
  może wybudzić urządzenie i przejąć odtwarzanie (UXD-042). Po końcu materiału, błędzie albo
  odrzuceniu po przyjęciu urządzenie wraca do SOFT_STANDBY. HA nie uruchamia przy tym radia
  ani innego źródła. `media_player.play` bez materiału to inny przypadek: UX-HA-014.
  *Test:* standby, HA wysyła materiał: panel się włącza, gra materiał HA; po końcu panel
  wygaszony, cisza.
- **UX-HA-013** Gdy aktywne jest źródło HA, PLAY/PAUSE z VoxOne (KLIK, WWW, API) jest
  wysyłane do HA jako polecenie transportu, a VoxOne pokazuje stan dopiero po potwierdzeniu
  z HA. Materiał bez pauzy (TTS, strumień bez pauzy): lokalny KLIK wysyła tylko próbę PAUSE,
  a po odmowie HA pokazuje krótki komunikat odmowy; nie wykonuje ukrytego STOP i nie zmienia
  znaczenia gestu zależnie od materiału (UXD-058). Jawny STOP jest w WWW, API i HA; przy
  wyjściu lokalnym ciszę daje MUTE przez POWER‑KLIK. Schemat poleceń transportu: §15.2.
  *Test:* HA odtwarza TTS, KLIK: komunikat odmowy, TTS gra dalej, stan bez zmian; STOP z WWW:
  cisza.
- **UX-HA-014** HA `media_player.play` bez nowego materiału jest jawnym zdalnym PLAY bieżącego
  albo ostatnio wybranego odtwarzania VoxOne (UXD-059), a nie przejęciem: nie zapamiętuje
  stanu powrotu i nie wraca automatycznie do standby. W SOFT_STANDBY wybudza urządzenie
  (UX-PWR-004) i wznawia radio albo utwór, po czym urządzenie pozostaje aktywne. Gdy nie ma
  stacji ani utworu do wznowienia (np. po zimnym starcie), zwraca jawny błąd `no_media`
  i urządzenie zostaje w standby. Przypadki z nowym materiałem (`play_media`/`ha_play`) to
  przejęcie według UX-HA-002…007, UX-HA-011 i UX-HA-012.
  *Test:* stacja 3, standby, `media_player.play`: PLAYER, gra stacja 3 i gra dalej po minucie;
  zimny start, standby, `media_player.play`: błąd `no_media`, panel wygaszony.

## 8. MENU

- **UX-MNU-001** MENU otwiera wyłącznie POWER‑DWUKLIK z PLAYER. MENU nie otwiera ekranów
  GŁOŚNOŚĆ, STACJA, PLIKI ani ŹRÓDŁA.
- **UX-MNU-002** Obrót przesuwa podświetlenie, a w edycji zmienia wartość szkicu. KLIK
  wchodzi do podmenu, przełącza wartość dwustanową albo zatwierdza edycję i zostaje w MENU.
  Zatwierdzenie KLIK natychmiast zapisuje wspólną wartość (UX-MNU-006).
- **UX-MNU-003** DŁUGO: poziom wyżej; w edycji anuluje szkic; w korzeniu wraca do PLAYER.
  DWUKLIK: poziom wyżej; w korzeniu PLAYER. W edycji szkicu DWUKLIK, tak jak DŁUGO, odrzuca
  szkic i zostaje na tej samej pozycji, bez cofania o poziom (UXD-057). KLIK w edycji
  zatwierdza wartość i zostaje na pozycji.
  *Test:* edycja jasności, DWUKLIK: jasność poprzednia, podświetlona nadal „Jasność”; ponowny
  DWUKLIK (poza edycją): poziom wyżej.
- **UX-MNU-004** Czas powrotu odrzuca niezapisany szkic i zamyka MENU do PLAYER. POWER‑KLIK
  natychmiast wraca do PLAYER, odrzucając szkic.
  *Test:* edycja jasności bez zatwierdzenia, potem timeout: jasność poprzednia.
- **UX-MNU-005** Zakres menu lokalnego (zakres Stable):
  - **AUDIO:** tryb wyjścia (lokalne/LINE), jedna nastawa „Maksymalna głośność” / „Poziom
    LINE” (etykieta zależna od trybu, UX-LVL-007), głośność po starcie, tryb enkodera;
  - **WYŚWIETLACZ:** motyw TFT, jasność, kontrast i inwersja (jeśli wspierane), prędkość
    i pauza przewijania, czas powrotu, orientacja (jeśli wspierana);
  - **INFORMACJE:** tylko odczyt (UXD-045): wersja firmware i build, IP, SSID i RSSI albo
    informacja o braku sieci, aktywne źródło, wolna pamięć sterty i PSRAM, czas pracy, RTC
    (jeśli dostępny). Bez MAC i numerów seryjnych.

  Poza menu: konfiguracja sprzętu, Wi-Fi, OTA, factory reset i Recovery.
  *Test:* w menu brak innych pozycji; pozycje niewspierane przez daną klasę ekranu są ukryte;
  INFORMACJE nie zawierają MAC ani numerów seryjnych.
- **UX-MNU-006** Edycja nastawy to szkic (UXD-044). KLIK zatwierdza i natychmiast zapisuje
  wspólną wartość (ta sama, którą widzi WWW, UXD-036). DŁUGO, DWUKLIK, POWER‑KLIK i czas
  powrotu odrzucają szkic i przywracają poprzedni stan, także podgląd na sprzęcie (np. jasność
  zmieniana na żywo w trakcie edycji). Nastawa wymagająca restartu mówi o tym jawnie przed
  zatwierdzeniem. WWW, API i WebSocket nie widzą niezapisanego szkicu.
  *Test:* edycja jasności z podglądem, potem DŁUGO: jasność i wartość w WWW poprzednie;
  ponowna edycja i KLIK: WWW od razu pokazuje nową wartość.

## 9. POWER i SOFT_STANDBY

- **UX-PWR-001** POWER‑DŁUGO (~3 s) na dowolnym ekranie przechodzi do SOFT_STANDBY:
  zatrzymuje audio, czyści i fizycznie wygasza panel.
  *Test:* po standby brak dźwięku i brak podświetlenia (TFT) albo pikseli (OLED).
- **UX-PWR-002** Wybudzenie przyciskiem POWER rysuje PLAYER od nowa z zapamiętanym źródłem
  i stacją, bez autoodtwarzania; dźwięk czeka na PLAY. MUTE jest wyłączone (UX-LVL-008); w LINE
  wybudzenie nie wycisza (UX-LVL-009).
  Inne źródła wybudzenia: UX-PWR-004.
  *Test:* standby podczas PLAY, potem wybudzenie: PLAYER z tą samą stacją, cisza do KLIK.
- **UX-PWR-003** To samo naciśnięcie, które wprowadziło urządzenie w standby, nie może go
  wybudzić. Wymagane jest zwolnienie i nowe świadome naciśnięcie (guard).
  *Test:* przytrzymanie POWER dłużej niż 3 s i zwolnienie: urządzenie zostaje w standby.
- **UX-PWR-004** SOFT_STANDBY wybudzają wyłącznie (UXD-037): lokalny POWER oraz uwierzytelnione
  jawne polecenie odtworzenia z WWW, API albo HA (PLAY, odtworzenie stacji, `play_media`/
  `ha_play`). Nie wybudzają: obrót i KEY enkodera, Buttons3, otwarcie WWW, logowanie,
  zapytania GET, odpytywanie stanu, zmiana ustawień ani samej głośności. Odtwarzanie
  uruchomione z WWW/API po wybudzeniu pozostaje aktywne. HA: `media_player.play` bez materiału
  wybudza i zostawia urządzenie aktywne albo zwraca `no_media` (UX-HA-014); `play_media`/
  `ha_play` z nowym materiałem kończy się powrotem do standby po materiale (UX-HA-012).
  *Test:* w standby: obrót, KEY, GET `/api/v2/system`, login, zmiana jasności z WWW — panel
  wygaszony, cisza; PLAY stacji z WWW — PLAYER, gra stacja i gra dalej.
- **UX-PWR-005** Zimny start, restart i powrót zasilania (UXD-039): PLAYER, źródło Radio, brak
  aktywnej i ładowanej stacji, brak autoodtwarzania, głośność według „Głośność po starcie”
  (UX-LVL-003), MUTE wyłączone. Dane, ustawienia i listy są zachowane. Wybudzenie
  z SOFT_STANDBY różni się od startu: przywraca zapamiętane źródło i stację (UX-PWR-002).
  *Test:* DLNA gra, odcięcie zasilania, start: PLAYER, Radio, brak stacji, cisza, listy
  i ustawienia bez zmian.

## 10. Wspólny szablon ekranów i treść

Szablon ma trzy strefy: nagłówek, środek i dół (geometria: [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md)).

- **UX-SCR-001 GŁOŚNOŚĆ:** nagłówek `GŁOŚNOŚĆ`, środek duża wartość `0–100%`, dół
  `IP: <adres>` albo `IP: ---` bez połączenia.
  - MUTE: nagłówek `GŁOŚNOŚĆ • MUTE`, środek `MUTE` zamiast liczby, dół jak wyżej.
  - Wariant `GŁOŚNOŚĆ • LINE` jest wycofany (UXD-046): w LINE ekran GŁOŚNOŚĆ jest nieosiągalny,
    poziom zmienia się tylko w MENU (`Poziom LINE`), a DŁUGO na PLAYER pokazuje komunikat
    `LINE — stały poziom` (UX-PLY-005).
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
  *Test:* `Ostatnia`, ustaw 40 %, MUTE, standby, wybudzenie albo restart: 40 %, bez MUTE.
- **UX-LVL-004** Limit obowiązuje każde źródło poleceń: lokalne, WWW, API i WebSocket.
  Obniżenie limitu natychmiast obniża rzeczywistą głośność.
  *Test:* limit z 75 % na 50 % podczas odtwarzania: wyjście spada od razu.
- **UX-LVL-005** LINE: lokalna regulacja i MUTE są wyłączone (UX-LVL-009), a stały poziom
  wyjścia jest równy wspólnej nastawie z UX-LVL-007. Enkoder automatycznie pracuje w trybie
  Nawigacja. Lokalna głośność jest pamiętana do powrotu.
  *Test:* LINE, potem obrót: lista, bez zmiany poziomu; powrót do wyjścia lokalnego
  przywraca poprzednią głośność.
- **UX-LVL-006** Przełączenie lokalne ↔ LINE odbywa się z kontrolowanym przejściowym wyciszeniem, bez
  trzasku i nigdy ponad bezpieczny limit.
  *Test:* pomiar wyjścia podczas przełączania: brak skoku powyżej docelowego poziomu.
- **UX-LVL-007** „Maksymalna głośność” i „Poziom LINE” to jedna wspólna nastawa
  kalibracyjna, domyślnie 75 %. Przy wyjściu lokalnym jest sufitem skali (UX-LVL-001) z
  etykietą „Maksymalna głośność”; w LINE jest stałym poziomem wyjścia z etykietą „Poziom
  LINE”. Nie ma dwóch niezależnych wartości.
  *Test:* ustaw „Maksymalna głośność” 60 %, przełącz na LINE: „Poziom LINE” pokazuje 60 %
  i wyjście ma ten poziom; zmiana w LINE zmienia też sufit po powrocie.
- **UX-LVL-008** MUTE istnieje tylko przy wyjściu lokalnym i jest tymczasowe (UXD-041): start,
  wybudzenie i restart zawsze bez MUTE. MUTE nigdy nie nadpisuje zapamiętanej głośności.
  *Test:* MUTE, standby, wybudzenie: bez MUTE, głośność jak przed MUTE; MUTE, restart: bez
  MUTE.
- **UX-LVL-009** W LINE MUTE jest całkowicie wyłączony (UXD-056): jest tylko stały poziom
  wyjścia, bez lokalnej regulacji głośności i bez MUTE.
  - Lokalnie: POWER‑KLIK na PLAYER bez akcji, POWER‑DŁUGO = SOFT_STANDBY, POWER‑KLIK
    w standby wybudza bez wyciszenia; przy `display=NONE` działa tylko standby i wybudzenie
    przez POWER (UX-INP-007).
  - WWW, API, WebSocket i HA: polecenia głośności i MUTE zwracają jawny błąd
    `unsupported_in_output_mode` i niczego nie zmieniają; kontrolki są wyłączone albo ukryte;
    VoxOneHA pokazuje odmowę bez udawanego stanu.
  - Wejście w LINE zawsze kończy MUTE: kontrolowane przejściowe wyciszenie (UX-LVL-006),
    potem stały poziom, bez pozostawania w wyciszeniu. Powrót do wyjścia lokalnego przywraca
    zapamiętaną głośność lokalną bez MUTE.

  *Test:* lokalnie MUTE, przełączenie na LINE: stały poziom LINE słyszalny, brak MUTE; w LINE
  `mute` i `volume` z API: `unsupported_in_output_mode`, poziom bez zmian; powrót do wyjścia
  lokalnego: poprzednia głośność, bez MUTE; LINE, POWER‑KLIK: brak zmiany.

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
- **UX-INP-004** Wartości startowe czasów (UXD-043), kalibrowalne bez zmiany semantyki:

  | Przycisk | Debounce | Okno dwukliku | Próg DŁUGO |
  |---|---|---|---|
  | KEY enkodera i KEY Buttons3 | z pomiaru (EC11 i przycisków) | 300 ms | 500 ms |
  | POWER | 50 ms | 400 ms | 3000 ms |

  *Test:* rozpoznawacz z tymi wartościami na zarejestrowanych seriach zdarzeń; zmiana
  wartości kalibracyjnej nie zmienia tabeli §3.
- **UX-INP-005** KLIK danego przycisku czeka na okno dwukliku tylko tam, gdzie DWUKLIK tego
  przycisku ma akcję na bieżącym ekranie: KEY na PLAYER i w MENU, POWER na PLAYER. Na pozostałych
  ekranach KLIK działa natychmiast, bez okna.
  *Test:* GŁOŚNOŚĆ, KEY KLIK: MUTE bez opóźnienia okna; PLAYER, KEY KLIK: PLAY/PAUSE po
  upływie 300 ms; PLAYER, dwa KLIK w 300 ms: ŹRÓDŁA, bez PLAY/PAUSE.
- **UX-INP-006** DŁUGO odpala raz, w chwili przekroczenia progu; zwolnienie po DŁUGO nie daje
  dodatkowego KLIK.
  *Test:* przytrzymanie KEY 2 s na PLAYER: jedno zdarzenie DŁUGO po 500 ms, brak KLIK po
  zwolnieniu.
- **UX-INP-007** `display=NONE` (UXD-040): gesty enkodera i KEY (także Buttons3) są wyłączone.
  Działa tylko fizyczny POWER: KLIK = MUTE/UNMUTE (tylko przy wyjściu lokalnym; w LINE bez
  akcji, UX-LVL-009) albo wybudzenie ze standby, DŁUGO = SOFT_STANDBY. POWER‑DWUKLIK i MENU są niedostępne, więc POWER‑KLIK działa bez okna dwukliku.
  Sterowanie przez WWW, HA i API.
  *Test:* `display=NONE`: obrót i KEY bez efektu; POWER‑KLIK wycisza natychmiast; POWER‑DŁUGO
  daje standby; POWER‑DWUKLIK nie otwiera MENU.

## 15. Kwestie otwarte

### 15.1. Do decyzji OWNERA

Brak otwartych kwestii produktowych (stan po VOX-UX-04, 2026-12-25). Nowa kwestia trafia tu
z kolejnym numerem O-26.

### 15.2. Wartości techniczne do ustalenia

Decyzje implementacyjne, które nie blokują tej normy (ustala je architekt i wykonawca, z
pomiarem tam, gdzie zaznaczono):
- czas i krzywa fade przy przejęciu przez HA i przy powrocie (UX-HA-002);
- czas wyświetlania komunikatów krótkich (`Brak listy`, `LINE — stały poziom`, błąd HA,
  odmowa pauzy HA);
- ostateczne nazwy i kształt kodów błędów API (`unsupported_for_source`,
  `unsupported_in_output_mode`, `no_media`) w schemacie API v2;
- debounce EC11 i przycisków Buttons3/KEY — z pomiaru na sprzęcie (UX-INP-004);
- schemat poleceń transportu VoxOne → HA i potwierdzeń (UX-HA-013), sposób rozpoznania
  materiału bez pauzy (TTS) oraz pozostałe schematy protokołu WebSocket/REST dla HA;
- pozostałe parametry z [UI_CORE.md](UI_CORE.md) i [DISPLAY_LAYOUTS.md](DISPLAY_LAYOUTS.md)
  oznaczone „DO USTALENIA” albo „DO ZAPROJEKTOWANIA”.

Ustalone w 2.0.4 (M4d, VOX-GEN2-16): weryfikacja TLS wyszukiwarki (WWW-102) — kotwice ISRG Root
X1 i X2 wbudowane w obraz, czas z SNTP po połączeniu Wi-Fi, przy braku zegara (przed
2026-12-01) wyszukiwanie zablokowane z `503 time_unavailable`, bez połączenia
([../GEN2_API.md](../GEN2_API.md), „Wyszukiwarka stacji”).

### 15.3. Rozstrzygnięte (2026-12-25)

| ID | Rozstrzygnięcie |
|---|---|
| O-01 | UXD-028, UXD-035, UXD-036 (panel WWW). |
| O-03 | UXD-034, UX-PLY-008 (`Brak listy`, `unsupported_for_source`). |
| O-07 | UXD-030, §7a (przejęcie przez HA i powrót). |
| O-09 | UXD-033, UX-LST-007 (wpis `..`). |
| O-10 | UXD-031, UX-LVL-007 (jedna nastawa). |
| O-11, O-12 | UXD-032, UX-SEC-001/002 (każdy lokalny ekran i konsola USB; obecne zachowanie firmware właściwe). |
| O-02 | UXD-043, UX-INP-004…006 (czasy startowe, kalibrowalne; rozstrzyganie KLIK/DWUKLIK). |
| O-04 | UXD-038, UX-PLY-009, UX-HA-013 (PLAY/PAUSE według źródła). |
| O-05 | UXD-037, UX-PWR-004 (źródła wybudzenia). |
| O-06 | UXD-039, UX-PWR-005 (zimny start). |
| O-08 | UXD-044, UX-MNU-006 (szkic, zapis przy KLIK). |
| O-13 | UXD-040, UX-INP-007 (`display=NONE`). |
| O-14 | UXD-041, UX-LVL-008 (MUTE tymczasowe przy wyjściu lokalnym). |
| O-15 | UXD-045, UX-MNU-005 (INFORMACJE). |
| O-16 | UXD-046, UX-SCR-001 (wariant `GŁOŚNOŚĆ • LINE` wycofany). |
| O-17 | UXD-042, UX-HA-012 (HA w SOFT_STANDBY). |
| O-18 | UXD-047, UX-HA-004 (PAUSE po powrocie). |
| O-19 | UXD-048, UX-LST-007 (`..` tylko w podfolderach). |
| O-20 | UXD-049, UX-HA-011 (walidacja przed przejęciem). |
| O-21 | UXD-050, UX-HA-007 (co anuluje powrót). |
| O-22 | UXD-056, UX-LVL-009, UX-PLY-006, UX-INP-007 (w LINE MUTE całkowicie wyłączony). |
| O-23 | UXD-057, UX-MNU-003 (DWUKLIK w edycji odrzuca szkic i zostaje na pozycji). |
| O-24 | UXD-058, UX-HA-013, UX-PLY-009 (KLIK przy TTS: tylko próba PAUSE i komunikat odmowy). |
| O-25 | UXD-059, UX-HA-014 (`media_player.play` bez materiału = zdalne PLAY, `no_media`). |

## 16. Rozbieżności z obecnym kodem GEN2

Stan na `gen2` 87cbb59 (SHA sprzed sanitizacji historii, zob. `docs/HISTORY.md`), przed
implementacją UX (do wdrożenia w G2-UX):
- `POST /api/v2/playback` `next`/`previous` zawijają listę i uruchamiają odtwarzanie
  (`docs/GEN2_API.md`, „Radio”), wbrew UX-LST-006; brak `unsupported_for_source`;
- głośność API nie ma limitu, trybu LINE ani wspólnej nastawy (UX-LVL-001…009); po starcie
  25 % jest zgodne z UX-LVL-002;
- odtwarzanie przyjmuje tylko zapisane stacje: brak odsłuchu wyniku katalogu (UXD-035)
  i odtwarzania adresu od HA (UX-HA-002);
- nie ma UI Core, wyświetlaczy, wejść, standby, WebSocket, mDNS, przejęcia przez HA ani
  katalogu stacji.
