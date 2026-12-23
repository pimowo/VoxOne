# VoxOne — bieżący stan kwalifikacji sprzętowej

Ten dokument podaje zakres potwierdzonych obserwacji i niewykonanych prób.
Nie zastępuje aktywnych [zadań](TODO.md) ani pełnych
[dowodów historycznych](HISTORY.md). Software PASS, zdalny HIL i fizyczny
HIL są odrębnymi wynikami. Status STABLE wymaga osobnych bramek wydania
opisanych w [STABLE_CONTRACT.md](STABLE_CONTRACT.md).

## D090 — R10D standardowa bramka software, 2026-12-11

**Standardowy software PASS; D090 PARTIAL / pakiet UNQUALIFIED; D088 OPEN.**
R10D zmienia wyłącznie mapowanie callbacków ID3 w `Audio.cpp` względem
R10C. RED R10B/R10C i GREEN R10D potwierdzają TT2/TP1/TAL oraz
TIT2/TPE1/TALB. Zamrożony snapshot 751 plików był identyczny po pełnym
verify. Nowy test rzeczywistego parsera pod ASan/UBSan przeszedł dla
syntetycznych ID3v2.2/2.3/2.4, MP3 bez ID3 i referencyjnych plików
index221/222/223, w tym dużej PIC/APIC i granicy pierwszego MPEG.
Standardowe 220 native, sanitizery, HIL diagnostics z zatwierdzonym
runtime, MAIN 4/4 i `tools/verify.ps1` **RESULT: PASS, exit 0**;
MAIN↔VoxOneBT PROTO2 PASS. Brak obowiązkowych prób uszkodzonych danych,
EOF, pełnych granic i zawinięcia ringu, pamięci w długiej serii, Unicode,
renderowania okładki i pełnego strumieniowania. Fizyczne PLAY/PCM R10D
jest NOT RUN. Pakiet czterech MAIN BIN pozostaje UNQUALIFIED; nie
flashowano, nie wykonano OTA. Ostatni potwierdzony stan sprzętu:
DIN0/S0/M0 R9, L0 R10B. D090 i D088 pozostają OPEN; R10D nie jest
Stable. [Raport, macierz i artefakty](../../../voxone-hil/VOXONE-R10D-ID3-UNQUALIFIED-20261211T160603Z/REPORT.md).

## D090 — testy zgodności MP3 R10C, 2026-12-11

**SOFTWARE FAIL; R10C UNQUALIFIED; D090 i D088 OPEN.** Nowy test
wykonujący produkcyjne ciała parsera, mapowania metadanych i przesuwania
bufora potwierdził przejście do MPEG dla syntetycznych ID3v2.2 z małą
PIC, ID3v2.3 z APIC i ID3v2.4 oraz dla oryginalnego poprawnego ID3v2.3.
MP3 bez ID3 zwraca oczekiwany kod parsera. Jednak album ID3v2.2 (`TAL`)
nie jest raportowany, a `TIT2` w ID3v2.3/v2.4 wysyła tytuł do callbacku
albumu. ASan/UBSan nie wykryły błędu pamięci w wykonanych przypadkach;
kod wyjścia 1 pochodzi z asercji funkcjonalnych. Pozostałe granice macierzy
ID3 i fizyczne PCM są NOT RUN. Nie zmieniano firmware, nie flashowano;
DIN0/S0/M0 pozostają na R9, L0 na R10B według ostatnich dowodów.
Wcześniejszy pełny verify PASS dotyczy niezmienionego firmware R10C,
ale istniejące BIN pozostają UNQUALIFIED. [Raport i surowe logi](../../../voxone-hil/VOXONE-R10C-D090-FINAL-20261211T-NATIVE/REPORT.md).

## D090 — R10C final software gate, 2026-12-11

**Standardowy verify PASS, pełna kwalifikacja PARTIAL / UNQUALIFIED.**
OWNER zatwierdził jawny runtime `/data/voxone/verify-runtime.Du4tnU`;
projektowa walidacja ścieżek, wersji i SHA256 PASS. Pełne
`tools/verify.ps1` w tmux zakończyło się `RESULT: PASS`, exit 0:
220 native, ASan/UBSan, HIL diagnostics, WWW/SPIFFS, MAIN 4/4 i
walidacja obrazów PASS. RED R10B/GREEN R10C na oryginalnym MP3 oraz
PROTO2 pair pozostają PASS w dotychczasowym zakresie. Zestaw 9 BIN,
manifest, SHA256SUMS 26/26, snapshot, rollback i plan HIL są zachowane
jako UNQUALIFIED, gdyż pełna macierz ID3 i fizyczne PCM R10C są NOT RUN.
Bez flashowania i OTA; DIN0/S0/M0 R9, L0 R10B. D090 i D088 OPEN;
OWNER HIL wstrzymany. [Raport i artefakty](../../../voxone-hil/VOXONE-R10C-ID3-UNQUALIFIED-20261211T135712Z/REPORT.md).

## D090 — R10C parser ID3, software gate PARTIAL, 2026-12-11

Test rzeczywistego parsera z oryginalnym MP3 dał RED/FAIL na R10B i
GREEN/PASS na R10C, także pod ASan/UBSan: początek MPEG na bajcie 65052.
Mechanizm programowy pomijania PIC 54503 B jest potwierdzony; fizyczne
odtwarzanie/PCM po poprawce pozostaje NOT RUN. 220 native, sanitizery,
MAIN DIN0/S0/M0/L0 i PROTO2 PASS. Pełne `tools/verify.ps1` ma jednak
**RESULT: FAIL, exit 1**: walidator ROM w HIL diagnostics odrzucił
symlink `/home/piotrek/.platformio`. Nie ponawiano ani nie obchodzono
zablokowanej operacji. BIN/ELF zachowano tylko jako UNQUALIFIED; brak
manifestu kandydata i SHA256SUMS wydania. Bez flashowania i OTA. Stany
sprzętu: DIN0/S0/M0 R9, L0 R10B. D090 i D088 OPEN; OWNER HIL wstrzymany.
[Raport i dowody](../../../voxone-hil/VOXONE-R10C-ID3-20261210T204742Z/REPORT-PARTIAL.md).

## D088 — diagnostyka ROOT CAUSE M0 R9/R10B, 2026-12-10

**ROOT CAUSE PARTIAL; D088 OPEN; OWNER HIL i L0 wstrzymane.** Ten sam
zasób DLNA `1$4$175`, `MediaItems/21928.mp3`, który nie dał PCM w
rozszerzonym HIL R10B, nie dał PCM także na M0 R9 w trzech bezpośrednich
PLAY/STOP, po poprawnym „Heads Will Roll” i po deterministycznym NEXT
z poprzednika (pięć prób po 40 s). Sąsiednie pliki 221 i 223 oraz
„Heads Will Roll” dały PCM po 0,9–2,3 s. `bootId` R9 był stały, bez
watchdog/panic. Żądania były przyjęte i otworzyły transport; nie było
seek/cancel. Poprzednie 40/40 PASS anulowania seek R10B zachowuje wartość
w dotychczasowym zakresie.

NAS zwrócił pełny plik 11 748 056 B, HTTP 200, zgodne zakresy HTTP 206;
niezależny dekoder uzyskał ponad 51 MB PCM. Plik ma ID3v2.2 z ramką
`PIC` 54 503 B. W obecnym kodzie parser V2.2 deklaruje przeskok całej
ramki jednorazowo, a ring może zużyć tylko bieżące bajty; to potwierdzona
warunkowa wada kodu zgodna z objawem. Wypełnienie ring w chwili `PIC`
na M0 nie było mierzone, więc dokładny mechanizm runtime pozostaje
niepotwierdzony. Nie ma podstaw do nazwania objawu regresją R10B ani
błędem samego SHUFFLE. R10 nie badano na tym pliku.

Nie flashowano, nie wykonano OTA, OWNER HIL ani testów L0. Końcowo
DIN0/S0/M0 pozostają na R9, L0 na R10B. R10B nie jest Stable.
[Raport i surowe dowody](../../../voxone-hil/VOXONE-D088-ROOT-20261210T195945Z/REPORT.md).

## R10B — rozszerzony HIL D088, 2026-12-10

**Werdykt HIL FAIL; D088 otwarte; OWNER HIL wstrzymany.** Poprzedni
kontrolowany pilot 40/40 PASS pozostaje prawidłowym dowodem anulowania seek
w jego zakresie, lecz nie kwalifikuje pełnego D088. Rozszerzony HIL M0
odczytał 231 unikalnych plików DLNA na 10 stronach. Próbę pełnego SHUFFLE
zatrzymano na żądaniu nr 93 dla „On The Floor (feat. Pitbull)”: po otwarciu
mediów nie pojawił się PCM. Oddzielny świadomy PLAY tego samego pliku
został przyjęty HTTP 202, lecz przez 35 s widoczne były STOP i 0 PCM,
przy stałym `bootId`. To potwierdzony funkcjonalny FAIL; 92 wcześniejsze
żądania miały obserwacje PCM, lecz ze względu na opóźnienie raportowania
tytułu nie zaliczono ich jako kompletnych prób tożsamości/SHUFFLE.
Sam plik odpowiada HTTP 200 `audio/mpeg`, ma 11 748 056 B, duży tag ID3v2
i kolejne poprawne nagłówki MPEG; przyczyna dekodowania wymaga dalszej
diagnozy. Podobny timeout na tym tytule odnotowano historycznie przy R9,
co samo nie dowodzi identycznej przyczyny. Nie zmieniano firmware.

Po pierwszym potwierdzonym krytycznym FAIL dalsze testy R10B zatrzymano,
nie uruchomiono rozszerzonego HIL na L0. M0 przywrócono tylko MAIN APP0 R9:
`verify_flash` i readback SHA-256
`9495c19b228cc3513ef35956c6c3f8e7b7abeb2f0fda79b401b727739aa470c1`
zgadzają się z obrazem R9. Surowy skrypt rollbacku zwrócił exit 1 przez
zbyt wczesny pojedynczy test PROTO2 po restarcie; późniejszy READY,
PROTO2 i osobny PLAY/STOP R9 dały PASS. Bez dodatkowego flashowania,
OTA, zmiany SPIFFS, VoxOneBT, konfiguracji lub kodu.

| Profil | Końcowy MAIN / aktywny slot | Rozszerzony HIL |
|---|---|---|
| DIN0 | R9, APP0 | nie uruchamiano |
| S0 | R9, APP1 | nie uruchamiano |
| M0 | R9, APP0 po rollbacku | R10B: FAIL pliku DLNA; R9: smoke PASS |
| L0 | R10B, APP0 | NOT RUN po FAIL M0 |

Pozostałe automatyczne próby STOP/PAUSE, wielokrotnego seek, szybkich
komend, spóźnionych zdarzeń, EOF/REPEAT/SHUFFLE, kolejek, standby/wake,
błędów NAS/FAT i regresji WEB/BT/SD na R10B pozostają niewykonane w tej
rundzie. Fizyczna cisza, brak fragmentów starego źródła, wyświetlacze,
metadane/VU i lokalne wejścia wymagają OWNER. Instrukcja jest przygotowana,
ale jej wykonanie czeka na ponowny PASS bramek. [Raport i dowody](../../../voxone-hil/VOXONE-R10B-HIL-EXT-20261210T192729Z/REPORT.md),
[instrukcja OWNER](../../../voxone-hil/VOXONE-R10B-HIL-EXT-20261210T192729Z/OWNER_HIL.md).

## R10B — kontrolowany HIL D088 M0/L0, 2026-12-10

**Automatyczny pilot PASS, pełny HIL PARTIAL.** Po zaakceptowanej bramce
software (220 native, ASan/UBSan, PROTO2, MAIN 4/4, `verify.ps1` RESULT:
PASS exit 0 i SHA256SUMS 15/15) zapisano tylko MAIN APP0 R10B na M0,
a po PASS M0 tylko na L0. Oba profile miały przed zapisem aktywny R9
potwierdzony przez `verify_flash`, zgodny port `/dev/serial/by-id/`,
ROM MAC, slot, manifest i obraz rollbacku. Po zapisie `verify_flash`,
readback SHA, READY/WWW/PROTO2 PASS. L0 zatrzymano kontrolowanie z WEB/PLAY
przed zapisem. Nie wykonywano OTA, zapisu SPIFFS, VoxOneBT, NVS ani
DIN0/S0.

| Profil | Końcowy MAIN / aktywny slot | Krytyczny pilot |
|---|---|---|
| DIN0 | R9 `e8785123ab909e5e565d804bbcd37a10c51aa600297bd8d2e42393f785ce8790`, APP0 | nie pilotowano |
| S0 | R9 `ebcfa986351d737005083b8a8895cfedeba94a31109fa97cdcce0b6807247e7a`, APP1 | nie pilotowano |
| M0 | R10B `849a1fa6ae632d7446ebc97fe739357dd05871d57e8dfa8a45463ac8926c9396`, APP0 | DLNA seek→STOP 10/10 i seek→BT 10/10 PASS |
| L0 | R10B `ec8880c581698447906194e4e006c0579bbba69d37833d109f4326afde0cfeac`, APP0 | SD seek→STOP 10/10 i seek→BT 10/10 PASS |

Wszystkie 40 potwierdzonych prób mają aktywny seek w UART
(`resumeTarget > resumeSkipped`), 30 s obserwacji po anulowaniu, brak
późnego PCM/EOF, stały `bootId`, brak panic/watchdog i tylko dwa
otwarcia dekodera. Początek, środek i blisko końca seek przeszły na
obu urządzeniach. M0 miał jeden surowy FAIL narzędzia **przed seek** po
zmianie PCM tuż po PAUSE; próba jest INVALID, zachowana osobno, a
dodatkowa próba nr 11 zapewniła 10/10 potwierdzonych PASS. Regresja
świadomego PLAY/STOP, powrotu z BT bez autostartu, WWW/PROTO2 i krótki
odczyt DLNA na L0 PASS. Rollback nie był potrzebny. M0/L0 kończą READY,
APP0, PROTO2, STOP.

**D088 pozostaje otwarte.** Odsłuch analogowy i trzaski, kanały L/R,
ekrany, lokalne wejścia, VU/DSP wymagają obserwacji OWNER; pełny obieg
SHUFFLE DLNA, standby/wake i rzeczywiste awarie NAS/FAT także nie zostały
zamknięte tym pilotem. R10B nie jest Stable. [Raport, macierz i surowe
dowody](../../../voxone-hil/VOXONE-R10B-HIL-20261210T180510Z/REPORT.md).

## R10 — STOP podczas seek, pilot przerwany; R10B software — 2026-12-06

Pełne `tools/verify.ps1` dla R10 miało **RESULT: PASS**: 220 testów
natywnych, sanitizery, Chromium WWW, diagnostykę HIL, SPIFFS i cztery buildy
MAIN. R10 M0 APP0 przeszedł preflight R9, zapis tylko APP, `verify_flash`,
readback SHA-256, READY/WWW i PROTO2. Jawny STOP podczas DLNA seek przy
0%, 46,97% i 71,50% pominiętych próbek dał WWW STOP po odpowiednio
0,307/0,299/0,294 s i koniec dekodera po 0,118/0,110/0,110 s,
bez PCM i resetu w żadnej próbie. Wznowienie bez STOP osiągnęło zapisane
816 768 próbek przy 44,1 kHz po 4,91 s, potem naturalny EOF i następny
utwór. Minimum heap M0 podczas tego pilota wyniosło 32 456 B; wolny heap
po wznowieniu i po EOF 57 248/57 208 B przy stałym `bootId` do 257 s.

**Pilot R10 FAIL:** przełączenie DLNA→BT w trakcie seek zmieniło widok WWW
na BT bez PCM, lecz nie zakończyło starego dekodera przez ponad 8 s. Seek
doszedł do docelowej próbki; `SOURCE-MEDIA end` wystąpił dopiero po
powrocie/cleanup. `SourceManager` wybiera BT przed wewnętrznym `PR_STOP`,
więc R10 `Player::sendCommand()` kierował ten STOP do BT i nie ustawiał
anulowania sesji DLNA. Rollout zatrzymano. M0 przywrócono do R9 APP0 po
prewrite `verify_flash` R10, `verify_flash` i readback R9 SHA-256
`9495c19b228cc3513ef35956c6c3f8e7b7abeb2f0fda79b401b727739aa470c1`.
Końcowy odczyt potwierdził READY/WWW/PROTO2; DIN0/S0/L0 pozostały R9.
Wszystkie cztery profile kończą na wspólnym R9; L0 nie miał pomiaru STOP
na R10. Nie zmieniano SPIFFS, OTA Data, NVS, bondów ani SD.

R10B rozróżnia wewnętrzny STOP przełączenia źródła od STOP użytkownika
na BT. Pełny `tools/verify.ps1` 2026-12-10 ma **RESULT: PASS**, exit 0:
220 testów natywnych, ASan/UBSan, Chromium WWW, SPIFFS, cztery MAIN,
walidacja obrazów i `git diff --check`. Test pary MAIN↔VoxOneBT PROTO2
również PASS. Dziewięć BIN ma manifest i SHA256SUMS; SPIFFS i BT są
bajtowo zgodne z R9. W chwili zamknięcia software gate R10B **nie był
jeszcze wgrany** i wymagał osobnego pilota M0 DLNA/L0 SD; późniejszy
wynik jest opisany wyżej. D088 i RC pozostają otwarte.
[Raport R10B](../../../voxone-hil/VOXONE-R10B-BT-SOURCE-CANCEL-20261206/REPORT.md),
[surowy pilot R10](../../../voxone-hil/VOXONE-R10-STOP-SEEK-20261206/REPORT.md).

## R9 — końcowy automatyczny HIL D088 — 2026-12-06

Na niezmienionym zestawie MAIN R9 potwierdzono aliasy `/dev/voxone/*`
z `by-id`, VID:PID i MAC profili oraz runtime `42b7926-dirty`, aktywne
sloty APP0/APP1/APP0/APP0, READY/WWW i VoxOneBT PROTO2. Obrazy w
bieżącym buildzie są bajtowo zgodne z manifestem R9; w tej rundzie
nie flashowano ani nie zmieniano firmware.

DIN0/M0/L0 przeszły DLNA 231 rekordów/10 stron (ostatnia ma 15),
REPEAT_ONE po dwóch naturalnych EOF, NEXT/PREV 23↔24, powroty po
PLAY/PAUSE/STOP i 26 startów SHUFFLE bez powtórzeń jednoznacznych
tytułów. L0 SD przeszło pełny obieg 15 plików SHUFFLE, historię PREV/NEXT,
granicę nowego obiegu, REPEAT_ONE po EOF oraz powroty po PLAY/PAUSE/STOP.
Próby pełnego 231-elementowego obiegu DLNA nie uzyskały rozstrzygającego
PASS: szybkie serie NEXT dały timeout PCM lub niejednoznaczność tytułu;
jeden podejrzany MP3 odtworzył PCM w próbie pojedynczej. Nie uznano
timeoutów skryptu za potwierdzoną przyczynę firmware.

Dłuższy seek MP3 po PAUSE→WEB→powrót→PLAY osiągnął na M0 dokładnie
3 409 920 próbek przy 44,1 kHz po 19,757 s, a na L0 3 378 816 próbek
po 17,522 s. Przed PCM było odpowiednio 163 i 142 odczytów statusu z
zerowym PCM. To dowód pozycji licznika dekodera i wyjścia PCM, bez
niezależnego pomiaru analogowego. **Potwierdzony nowy bloker:** STOP
wysłany 0,2 s po rozpoczęciu kolejnego seek pozostawił PAUZA przez
32,457 s na M0 i 31,763 s na L0; PCM pozostał 0, bootId stały. Po
próbie STOP/cleanup przywrócił bezpieczny stan. Zatrzymano dalszy stres
odtwarzania; poprawka kodu i ponowny HIL są wymagane przed RC.

Minimum wewnętrznego heap L0 wyniosło 14 908 B w 26-startowym DLNA
SHUFFLE (najmniejszy największy blok 19 444 B, DMA 23 252 B) oraz
25 252 B w pełnym SD SHUFFLE. R8 miało 11 004 B w innej próbie;
pełny obieg 231 pozycji R9 nie jest potwierdzony. Nie zaobserwowano
watchdogów, błędów transportu ani resetów w tych próbach. Kontrolowany
reboot każdego profilu dał WEB/STOP, brak wybranego pliku i PCM; 120 s
obserwacji idle potwierdziło stałe bootId, READY/WWW/PROTO2 i stabilny
heap. Standby/wake, awarie NAS/FAT, fizyczne wyjęcie SD, odsłuch,
kanały L/R, ekran UI-021 i AVRCP na telefonie są PENDING. Pełny D088,
RC i STABLE nie mają PASS. [Raport i surowe dowody](../../../voxone-hil/VOXONE-R9-RESUME-20261206/REPORT-FINAL-AUTO-20261206.md).

## R9 — wznowienie SD/DLNA z pozycji, pilot i wspólny MAIN — 2026-12-06

Zestaw `VOXONE-R9-RESUME-20261206` ma pełne `tools/verify.ps1`
**RESULT: PASS**: 220 testów natywnych, sanitizery, WWW, SPIFFS,
walidację obrazów i buildy DIN0/S0/M0/L0. Po potwierdzeniu aliasów,
ROM MAC i aktywnego R8 zapisano wyłącznie odpowiednie partycje APP.
`verify_flash` i odczyt zwrotny MAIN zgadzają się z manifestem:

| Profil | Aktywny slot | MAIN R9 SHA-256 | READY/WWW/WEB/PROTO2 |
|---|---|---|---|
| DIN0 | APP0 | `e8785123ab909e5e565d804bbcd37a10c51aa600297bd8d2e42393f785ce8790` | PASS |
| S0 | APP1 | `ebcfa986351d737005083b8a8895cfedeba94a31109fa97cdcce0b6807247e7a` | PASS |
| M0 | APP0 | `9495c19b228cc3513ef35956c6c3f8e7b7abeb2f0fda79b401b727739aa470c1` | PASS |
| L0 | APP0 | `f950eac8a198728f209e8e372b2134b5d8264ef72acd2dade9ffea527c927967` | PASS |

Pilot M0 DLNA MP3 i L0 SD MP3 przeszedł PAUSE→WEB→powrót→PLAY:
po powrocie PAUSED i 0 PCM, po świadomym PLAY dekoder osiągnął zapisane
odpowiednio 814 464 i 279 936 próbek przy 44,1 kHz, następnie wystąpił
naturalny EOF i następny utwór. `bootId` pozostał stały. W tej próbie
minimum heap L0 wyniosło 26 020 B, najmniejszy największy wolny blok
34 804 B; kolejne pomiary przy 60/120/180 s były stabilne. Dawnego
minimum 11 004 B z pełnego SHUFFLE R8 nie zastępuje ta krótsza próba.
SPIFFS, VoxOneBT, OTA Data, NVS, parowań ani plików SD nie zapisywano.

Dodatkowo M0 zwrócił 231 rekordów/10 stron, a błędne żądania M0/L0
zakończyły się 409/404 bez PLAY. Skrócone próby SHUFFLE i powrotu po PLAY
nie ukończyły wszystkich bramek i są **nierozstrzygnięte**; pełny D088,
odsłuch oraz wygląd ekranów nadal są PENDING. [Raport, manifest i surowe
logi](../../../voxone-hil/VOXONE-R9-RESUME-20261206/REPORT.txt).

## R8 — wspólny MAIN i rozszerzony HIL — 2026-12-05

Zestaw `VOXONE-COMMON-HIL-20261204-R8-400b37a8-34634328` jest
**jednolity na DIN0/S0/M0/L0**, ale odbiór D088 jest **BLOCKED**.
Manifest identyfikuje dirty worktree `400b37a8…`; wcześniejsze pełne
`tools/verify.ps1` ma `RESULT: PASS`, sanitizery, WWW, SPIFFS oraz cztery
buildy MAIN PASS. W tej rundzie nie zmieniano kodu ani nie przebudowywano
obrazów. M0, DIN0 i S0 otrzymały tylko odpowiednie partycje APP po
kontroli aliasu, ROM MAC, aktywnego R5 i obrazu powrotu. Dla wszystkich
czterech APP R8 `verify_flash` i odczyt obrazu dały SHA-256 manifestu;
L0 zachowuje wcześniejszy zweryfikowany APP R8. OTA Data pozostały
niezmienione; SPIFFS, VoxOneBT, NVS, parowań i plików SD nie zapisywano.

| Profil | MAIN R8 SHA-256 | Slot | DLNA: 231/10, 3 EOF→PCM | SD | WEB 180 s | BT A2DP RX/TX | READY/WWW/PROTO2 |
|---|---|---|---|---|---|---|---|
| DIN0 | `5dbbc3d9…` | APP0 | PASS | N/A | PASS | PASS | PASS |
| S0 | `f607e78b…` | APP1 | N/A, capability wyłączona | N/A | PASS | PASS | PASS |
| M0 | `a5379ad3…` | APP0 | PASS | PENDING, brak karty w stanowisku | PASS | PASS | PASS |
| L0 | `55d01c61…` | APP0 | PASS | EOF/PCM, REPEAT_ONE/FOLDER i pełny obieg SHUFFLE PASS; powrót po PAUSE FAIL | PASS | PASS | PASS |

Poprawiony pilot L0 R8, bez ponownego flashowania, ma **PASS**:
3 721 585 B pierwszego pliku, pięć dodatnich krótkich odczytów przy
zawinięciu pierścienia, dwa naturalne EOF z PCM kolejnych plików, trzy
PAUSE/RESUME po 12 s i stały `bootId`. Oryginalny surowy FAIL i jego
niezależna ocena pozostają nienaruszone. Pierwszy pilot M0 R8 użył
`m0_mcu` zamiast diagnostycznego `m0_uart` i fałszywie nie widział EOF;
zachowano go osobno. Powtórzenie na `m0_uart` potwierdziło trzy EOF/PCM.
Na M0/L0/DIN0 wszystkie 231 rekordów i 10 stron były kompletne, trzy
kolejne naturalne EOF przechodziły do PCM, NEXT/PREV oraz PAUSE/RESUME
działały. Podczas PLAY odpowiednio 283/286/279 operacji browse dało 200,
bez HTTP 503; `bootId` pozostał stały.

Na M0 REPEAT_ONE wykonał dwa EOF tego samego pliku, a NEXT/PREV przeszedł
granicę stron 23↔24 z PCM. Na każdym z trzech profili DLNA próba SHUFFLE
uruchomiła 26 utworów, w tym 23 spoza pierwszej strony, bez powtórzeń
jednoznacznych tytułów; w bibliotece są dwie pary rekordów o takim samym
tytule, a jedna wybrana pozycja była niejednoznaczna, więc sam napis nie
rozstrzyga jej tożsamości. Na L0 SD potwierdzono
REPEAT_ONE po naturalnym EOF, pełny obieg 15 plików bez powtórzeń,
granicę kolejnego obiegu, historię PREV/NEXT wewnątrz obiegu i no-op PREV
na początku nowego. Powrót po PLAY i STOP działał, nieprawidłowe żądanie
DLNA/SD zostało odrzucone 409/404 bez pozornego PLAY. Nie jest to próba
rzeczywistej utraty NAS ani błędu FAT.

**Potwierdzony bloker P1-A/SRC-002:** M0 DLNA miało przed zmianą źródła
`PAUZA/paused`; po powrocie przez co najmniej 3 s pokazywało
`STOP/stopped`, zachowując wybrany plik. L0 SD odtworzył ten sam stan.
Żadne źródło nie uruchomiło się samoczynnie; osobne świadome PLAY znów
dawało PCM, bez zmiany `bootId`. Zgodnie z normą opuszczony PAUSE ma
pozostać PAUSE, więc D088 nie zamykamy. Firmware nie poprawiano podczas HIL.

Minimum heap od boot w pilotach DLNA: DIN0 43 416 B, M0 29 524 B,
L0 14 612 B; najmniejszy zaobserwowany największy blok odpowiednio
42 996 / 29 684 / 19 444 B. Podczas 26 startów SHUFFLE minimum L0
zeszło do 11 004 B, przy końcowym wolnym heap 37 972 B i stałym
`bootId`. To ciasny margines, bez dowodu wycieku lub restartu. WEB Radio
przez 180 s miało PCM i stały `bootId` na wszystkich profilach; A2DP
dwukrotnie zestawiono i rozłączono na każdym, a UART potwierdził RX/TX
około 188–192 kB/s, GDMA OK i brak błędów odczytu. Surowy FAIL pierwszego
skryptu BT opierał się na liczniku `pcmBytes` WWW, który nie mierzy toru
BT; poprawna próba użyła liczników RX/TX UART.

Pozostają: naprawa powrotu po PAUSE w obu źródłach, rzeczywiste błędy
transportu i odzyskiwanie NAS/SD, zmiany zawartości oraz niepełne listy,
pełne obiegi dużych katalogów DLNA, licznik/GRA i odbiór lokalnego UI,
fizyczne wyjęcie karty, odsłuch analogowy i ocena ekranów. S0 DLNA jest
N/A. [Manifest, deployment, surowe i poprawione wyniki](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R8-400b37a8-34634328/REPORT-ROLLOUT-20261205.txt).

## R8 — diagnoza resetu PAUSE i pilot L0 — 2026-12-05

Zachowany ślad R7 potwierdzał zmianę `bootId` podczas osobnej próby PAUSE,
ale nie zawierał ROM reset reason ani backtrace. `bootId` powstaje raz przy
starcie `NetServer`, więc jego zmiana oznacza restart MAIN. Port UART nie był
otwierany w czasie tej próby. Test referencyjny na niezmienionym R5 odtworzył
ten sam przebieg: PCM stał przez 4,56 s PAUSE, potem `task_wdt` wskazał
`IDLE0` oraz `loopTask` na CPU0; ROM zgłosił `rst:0xc`, a następny start
`esp_reset_reason()=6` (`ESP_RST_TASK_WDT`). Początkowy reset przy **jednym**
otwarciu `/dev/voxone/l0_mcu` miał osobny kod `USB_UART_CHIP_RESET`; podczas
PAUSE portu już nie otwierano. Bezpośrednia przyczyna historycznego resetu
R7 pozostaje nieodczytana, lecz reprodukcja R5 i pilot R8 potwierdzają
przyczynę wspólnego przebiegu: `Player::serviceSourceMedia()` omija
`Audio::loop()` podczas PAUSE, a `Player::loop()` wracał bez oddania czasu
planisty, głodząc `IDLE0`. Minimalna poprawka dodaje `vTaskDelay(1)` w
`Player::loop()` tylko przy `_sourceMediaPaused`; nie zmienia SD, dekodera,
sekwencera, timeoutów ani rozmiarów stosów.

Kandydat `VOXONE-COMMON-HIL-20261204-R8-400b37a8-34634328` ma odcisk
dirty worktree w manifeście. Pełne `tools/verify.ps1`: **RESULT: PASS**;
219 testów natywnych wraz z wykonywanym testem produkcyjnego `Player::loop`,
ASan/UBSan, WWW, SPIFFS, walidacja obrazów i buildy DIN0/S0/M0/L0 PASS.
Przed pilotem potwierdzono alias, by-id, ROM MAC, 16 MB Flash, APP0 R5 i
obraz rollbacku. Na **samym L0** zapisano APP0 R8 SHA-256 `55d01c61…`,
`verify_flash` i pełny readback PASS, OTA Data bez zmian. VoxOneBT PROTO2,
SPIFFS, NVS, parowań i plików SD nie zapisywano.

L0 R8 odtworzył ten sam plik FAT 3 721 585 B: osiągnął rzeczywisty EOF,
wykonał **dwa** kolejne przejścia REPEAT_FOLDER i potwierdził PCM 44,1 kHz
następnych plików. Trzy cykle PAUSE/RESUME, jeden przed EOF i dwa po drugim
EOF, utrzymywały niezmienny `pcmBytes` przez 12,5 s każdy, po wznowieniu
licznik rósł; `bootId=20d3b647` pozostał stały. STOP i zmiana źródła
WEB→SD nie spowodowały autostartu ani resetu. W pierwszym skrypcie HIL
surowy wynik to **FAIL testu**, ponieważ wymagał identycznego offsetu
`fatPos=1572477` i odczytu `387/387 B` jak w R7. PAUSE zmienił harmonogram
odczytów; log potwierdza inne krótkie, dodatnie odczyty przy zawinięciu
oraz pełny EOF pierwszego pliku, więc przekroczenie dawnej pozycji jest
potwierdzone. Osobna ocena dowodów i test STOP/źródło dały **PASS w
zakresie pilota L0**; oryginalnego wyniku skryptu nie zmieniono.

L0: heap wewnętrzny przed próbą 55 072 B, podczas drugiego przejścia
50 476 B, minimum od boot 25 796 B; największy wolny blok w logu
31 732 B. Wolne DMA przy wejściu 45 092 B, przy drugim EOF 42 736 B,
po opuszczeniu źródła 47 136 B; PSRAM podczas PLAY 7 532 631 B.
Po opuszczeniu źródła heap 54 876 B, PSRAM 7 555 991 B. Surowe minima
stosów: `loopTask=1192`, `AudioTask=5836`, `AsyncTCP=932`; brak powtarzanych
resetów, panic i błędów transportu w pilocie. Te pomiary nie są dowodem
pełnej stabilności ani braku wycieku w dłuższym czasie.

Stan po pilocie: **DIN0/S0/M0 R5, L0 R8**, wszystkie READY/WWW 200 z
VoxOneBT 0.6.7-dev/PROTO2. Jest to ograniczony pilot, **nie** jednolite
wydanie. Nie flashowano pozostałych profili. D088 pozostaje otwarte:
brakuje bramkowanych prób DLNA na M0/DIN0/L0, dalszych błędów NAS/SD,
granic stron i SHUFFLE oraz odbioru fizycznego. Kontrolowany dalszy HIL
DLNA można rozpocząć po zaplanowaniu wspólnego rolloutu; R8 L0 nie jest
samodzielnie podstawą do RC. [Manifest, deployment, surowe logi i ocena
pilota](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R8-400b37a8-34634328/REPORT.txt).

## R7 — SD EOF PASS, pilot przerwany po resecie w próbie PAUSE — 2026-12-04

Kandydat `VOXONE-COMMON-HIL-20261204-R7-e75e97a4-34634328`
zawiera zachowane poprawki R6 i minimalną zmianę lokalnego odczytu FAT:
dodatni fragment przed zawinięciem pierścienia PSRAM może być krótszy niż
1024 B, gdy za granicą jest dalsze wolne miejsce. Zwykłe odczyty pozostają
ograniczone do 1–4 KiB; wskaźnik zapisu przesuwa się o rzeczywisty wynik
odczytu. Pełne `tools/verify.ps1`: **RESULT: PASS**, 219 testów natywnych,
ASan/UBSan, WWW, SPIFFS, cztery MAIN, L0 TX-only i walidacja obrazów.
Manifest zapisuje odcisk dirty worktree, rozmiary i SHA-256; SPIFFS i
VoxOneBT PROTO2 są bajtowo zgodne z R5 i nie były wgrywane.
Nowy test natywny obejmuje granice pierścienia, częściowy odczyt i warunek
fizycznego EOF; awarie FAT i timeout mutex nie zostały odtworzone na
fizycznej karcie w tej rundzie.

Tylko L0 otrzymał R7 APP0 przez `/dev/voxone/l0_mcu` po kontroli aliasu,
by-id, ROM MAC, R5 i obrazu powrotu. `verify_flash`, pełny readback R7
SHA `b6624ec6…` oraz niezmienione OTA Data dały PASS. Ten sam plik SD co
w R6 (3 721 585 B) przeszedł dawną granicę: przy FAT `1 572 477 B`
żądanie i wynik wyniosły `387/387 B`. Potwierdzono pełny fizyczny koniec
pliku (`transportBytes=3721585`, `reason=1`, `pcmStarted=1`) oraz **dwa**
naturalne EOF z nowymi tokenami i PCM kolejnych utworów przy 44,1 kHz.
Pierwszy pilot utrzymał `bootId`; minimum heap wewnętrznego L0 wyniosło
25 792 B, przy EOF wolne DMA 42 760 B, PSRAM 7 532 623 B. Po opuszczeniu
katalogu wolny heap wyniósł 53 984 B wobec 55 120 B przed próbą; pojedyncza
seria nie dowodzi wycieku ani jego braku.

Pierwszy test PAUSE po dwóch EOF wykrył przyrost `pcmBytes` przy statusie
`paused`, lecz bez próbek liczbowych do rozstrzygnięcia ramki w toku.
Krótka próba kontrolna wykazała stały licznik PCM przez pierwsze 4 s PAUSE,
po czym przed 8. sekundą `bootId` zmienił się z `834f445b` na `57104e29`.
**To rzeczywisty reset, którego przyczyny ten ślad nie identyfikuje.**
Pilot R7 ma status **BLOCKED**; M0/DIN0/L0 DLNA oraz S0 R7 nie uruchomiono
zgodnie z bramką. L0 przywrócono do R5 APP0: `verify_flash`, pełny readback
SHA `70f9345c…` i niezmienione OTA Data PASS. READY/VALID, WWW 200,
VoxOneBT PROTO2 oraz stały `bootId` przez 20 s po rollbacku potwierdzone.
DIN0/S0/M0 przez cały czas pozostały na R5. **Całe stanowisko kończy na
spójnym R5; R7 nie jest zaakceptowanym wspólnym wydaniem. D088 pozostaje
otwarte.** [Manifest, deployment, próby i logi](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R7-e75e97a4-34634328/REPORT.txt).

## Diagnostyka SD L0 przed R7 — przyczyna potwierdzona, R5 przywrócony — 2026-12-04

Właściciel zezwolił na jeden obraz diagnostyczny MAIN wyłącznie na L0.
`VOXONE-SD-DIAG-20261204-66eb4436-34634328` przeszedł pełne
`tools/verify.ps1` (**RESULT: PASS**: 219 testów natywnych, ASan/UBSan,
WWW, SPIFFS, cztery MAIN, L0 TX-only i walidacja obrazów). Przed zapisem
potwierdzono `/dev/voxone/l0_mcu`, by-id/VID:PID, ROM MAC
`02:00:00:00:00:07`, 16 MB Flash, APP0 R5 i SHA obrazu powrotu.
Zapisano tylko APP0; `verify_flash`, pełny readback obrazu pomiarowego
`fcc66d9a…` i niezmienione OTA Data dały PASS. Pozostałych profili nie
aktualizowano; SPIFFS, NVS, parowań ani plików SD nie zmieniano.

Ten sam plik SD co w R6 (w dowodach tylko hash ścieżki) dał PCM 44,1 kHz,
3 749 ramek i 17 275 392 B PCM, po czym powtórzył się timeout 10 s
(`reason=2`, `bodyComplete=0`, bufor 1420 B). Pomiar **wykluczył EOF FAT**:
rozmiar pliku i rozmiar z otwarcia wynosiły **3 721 585 B**, pozycja FAT
**1 572 477 B**, dostępne pozostawało **2 149 108 B**. Licznik lokalny i
limit odczytu zgadzały się z FAT. Blokada SD była uzyskiwana w 0 ms,
bez timeoutu ani remountu; `errno=0`. Wynik `read=0` dotyczył żądania
`request=0`, więc nie wykonano błędnego fizycznego odczytu karty.

**Potwierdzona przyczyna:** pierścień wejściowy PSRAM ma 524 288 B.
Przy pozycji zapisu 1 572 477 modulo 524 288 zostało 387 B ciągłego
miejsca do końca pierścienia, mimo 24 241 B wolnych łącznie w pierwszej
próbce. `localFileReadRequest()` odrzuca ten dodatni fragment, bo jest
krótszy niż 1024 B i nie jest końcem pliku. `bytesWritten(0)` nie zawija
wskaźnika. Odtwarzacz opróżnił bufor 500 046→1420 B, lecz miejsce ciągłe
pozostało 387 B, więc nie powstało kolejne żądanie FAT. Niezależny test
istniejących funkcji pierścienia odtworzył `free=24241`, `contiguous=387`,
`request=0`. Sam 10‑sekundowy timeout zadziałał dopiero po wyczerpaniu
ramek z bufora; jego zwiększenie nie usunie blokady.

Minimalna poprawka R7: przy dodatnim krótkim końcu pierścienia i wolnym
miejscu także za jego granicą dopuścić odczyt tego fragmentu, przesunąć
wskaźnik o **rzeczywiście** przeczytane bajty, po czym kontynuować od
indeksu 0. Zwykłe odczyty 1–4 KiB i osobne rozróżnienie EOF, częściowego
odczytu, błędu FAT oraz timeoutu mutex pozostają. Wymagane są testy
granic 1/2/387/1023/1024 B, częściowego odczytu, STOP/PAUSE i kolejnego
PCM po naturalnym EOF. Produkcyjnej poprawki R7 ani pilota R7 jeszcze
nie wykonano.

Po pomiarze przywrócono **R5 wyłącznie do L0 APP0**: `verify_flash`,
pełny readback SHA `70f9345c…` i niezmienione OTA Data PASS. L0 zgłasza
READY/VALID, WWW gzip HTTP 200 oraz VoxOneBT 0.6.7-dev/PROTO2 online.
DIN0/S0/M0 pozostały na R5. Tymczasową diagnostykę usunięto z lokalnego
kodu, zachowując poprawki R6. **D088 nadal otwarte; RC niezaliczone.**
[Pełny raport i dowody](../../../voxone-hil/VOXONE-SD-DIAG-20261204-66eb4436-34634328/REPORT.txt).

## R6 — pilot M0 PASS, SD L0 FAIL, powrót całego stanowiska do R5 — 2026-12-04

Kandydat `VOXONE-COMMON-HIL-20261204-R6-b5b246ce-34634328` powstał z
jednego odcisku dirty worktree `b5b246ce…`. Pełne `tools/verify.ps1` dało
**RESULT: PASS**: 219 testów natywnych, ASan/UBSan, Chromium WWW, SPIFFS,
DIN0/S0/M0/L0, L0 TX-only i walidacja obrazów. Manifest zawiera rozmiary
i SHA-256. SPIFFS oraz VoxOneBT PROTO2 pozostały zgodne z R5; nie były
wgrywane. Pierwszy kandydat R6 `1af7991c` ujawnił wyścig zadania browse
WWW z pobraniem wewnętrznym (`404 job_not_found`); po rollbacku M0 do R5
poprawiono zachowanie odpowiedzi WWW i zbudowano obecny kandydat.

W R5 na M0 każdy browse tworzył nowy task FreeRTOS ze stosem 12 KiB.
Podczas równoległego PLAY wolny heap wewnętrzny spadł do 9 036 B,
DMA do 2 848 B, a największy blok DMA do 564 B; kolejny `startBrowse`
nie miał pamięci i jego endpoint zwracał HTTP 503. R6 używa jednego
ograniczonego workera. Pilot M0 przeszedł katalog 231 rekordów/10 stron,
dwa kolejne naturalne EOF REPEAT_FOLDER (`reason=1`, tokeny 1→2→3),
PCM 44,1 kHz każdego następnego pliku i browse podczas odtwarzania bez
503/404. BootId pozostał stały. Heap M0: 73 776 B przed, 57 268 B po
katalogu, 49 752 B podczas PLAY, 57 800 B po EOF i 60 012 B po
opuszczeniu katalogu; minimum od uruchomienia 32 936 B. Log `FOLDER-MEM`
wejście→wyjście: DMA 47 380→49 800 B, największy blok 42 996→45 044 B.
To poprawia margines, lecz pojedynczy pilot nie dowodzi braku wycieku.

L0 z R6 potwierdził kartę i katalog 16 wpisów oraz realne PCM 44,1 kHz
(3 749 ramek, 17 275 392 B). Naturalny EOF **FAIL**: po 100,2 s Player
zgłosił `transport stalled` / 10 s timeout przy `bodyComplete=0`,
`buffered=1420`, `progress=1572477`; zakończył `reason=2` i WWW pokazało
Błąd. BootId się nie zmienił. W R5 ten plik zatrzymywał się po 1 048 356 B.
R6 nie potwierdził przyczyny na poziomie FAT: brak jednoczesnych odczytów
rozmiaru, pozycji, available, wyniku blokady i odczytu. Nie przypisujemy
błędu karcie ani wyciekowi bez dowodu. L0 heap przed/po wyjściu
55 096/54 880 B, minimum 29 648 B; przy timeout DMA 42 752 B,
największy blok 34 804 B. Poprawka warunku fizycznego EOF okazała się
niewystarczająca.

| Profil | MAIN na koniec | R6 DLNA | R6 SD | READY/WWW/PROTO2 | Status |
|---|---|---|---|---|---|
| DIN0 | R5, wcześniej zweryfikowany APP0 | PENDING — bez flashu R6 | N/A | PASS | R5 baseline |
| S0 | R5, wcześniej zweryfikowany APP1 | N/A — capability wyłączona | N/A | PASS | R5 baseline |
| M0 | R5 po verify_flash i readback rollbacku | PASS — 2× EOF i PCM, browse bez 503 | N/A w tej próbie | PASS | Pilot R6 PASS, rollback R5 |
| L0 | R5 po verify_flash i readback rollbacku | PENDING — test zatrzymany | **FAIL** — timeout przed EOF | PASS | Pilot R6 FAIL, rollback R5 |

Na M0 i L0 zapisywano wyłącznie APP przez sprawdzone aliasy, po kontroli
ROM MAC, profilu, obrazu i SHA-256. `verify_flash`, pełne readbacki oraz
niezmienione OTA Data dały PASS przy zapisie R6 i rollbacku R5. Po błędzie
L0 przerwano aktualizację innych profili; DIN0/S0 nie dotknięto. Wszystkie
cztery urządzenia ponownie mają spójny R5, READY/VALID, WWW gzip HTTP 200
i VoxOneBT 0.6.7-dev/PROTO2 online. Nie kasowano NVS, parowań ani plików.

**Werdykt R6: BLOCKED.** D088 pozostaje otwarte: SD L0 wymaga pomiaru
rozmiaru i pozycji FAT, `available`, limitu odczytu, licznika bajtów oraz
wyniku blokady/odczytu w chwili zatrzymania; następnie poprawki i nowego
pilota. DLNA DIN0/L0, granice stron w realnym PLAY, SHUFFLE/historia,
błędy NAS/SD i odbiór wymagający człowieka pozostają PENDING.
[Manifest i dowody R6](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R6-b5b246ce-34634328/REPORT.txt).

## R5 — wspólny MAIN na czterech profilach, pełny HIL nadal BLOCKED — 2026-12-04

Zestaw `VOXONE-COMMON-HIL-20261204-R5-4ae3ab3b-34634328` jest teraz
wgrany na DIN0, S0, M0 i L0. Wszystkie cztery obrazy MAIN pochodzą z jednego
odcisku źródeł `4ae3ab3b…`; manifest, rozmiary i SHA-256 obrazów są zgodne.
DIN0 (APP0 `9f503d35…`) i S0 (APP1 `12f4b69a…`) zapisano przez ich
zweryfikowane aliasy USB, tylko do partycji APP. `verify_flash`, pełny
readback i niezmienione OTA Data dały PASS. M0 (APP0 `0a7ec922…`) i L0
(APP0 `70f9345c…`) zachowują wcześniej zweryfikowane R5. Profilowe SPIFFS
i VoxOneBT nie wymagały ponownego wgrania; każdy MAIN zgłasza READY/VALID,
WWW HTTP 200 oraz moduł 0.6.7-dev/PROTO2 online. Nie kasowano NVS, bondów,
pliku użytkownika ani całego Flash. Nie zmieniano firmware w trakcie HIL.
Końcowy status OTA zgłasza `rollbackAvailable=false` na DIN0/M0 i `true`
na S0/L0; dostępna pozostaje zweryfikowana przewodowa procedura odzyskania.

| Profil | MAIN | DLNA | SD | WEB 180 s | BT A2DP/reconnect | Pamięć / stan |
|---|---|---|---|---|---|---|
| DIN0 | R5, readback PASS | **FAIL:** REPEAT_FOLDER po prawdziwym EOF przechodzi w Błąd; katalog 231 i REPEAT_ONE PCM/EOF PASS | N/A | **PASS**, 31,49 MB PCM | **PASS**, dwa połączenia, UART RX/TX 188/188 kB/s | DLNA min od startu 10,4 kB; WEB wolny heap 26,4–28,9 kB; bez niezamierzonego resetu |
| S0 | R5, readback PASS | N/A — capability wyłączona | N/A — brak karty w tej próbie | **PASS**, 31,48 MB PCM | **PASS**, dwa połączenia, UART RX/TX 188/188 kB/s | WEB wolny heap 77,2–77,6 kB; bez niezamierzonego resetu |
| M0 | R5, wcześniejszy readback PASS | **FAIL:** po katalogu 231, REPEAT_ONE i jednym poprawnym REPEAT_FOLDER kolejny browse zwrócił HTTP 503; dalsze granice stron PENDING | PENDING — bez karty, poza zakresem tego HIL | **PASS**, 31,48 MB PCM | **PASS**, dwa połączenia, UART RX/TX 188/188 kB/s | DLNA min od startu 6,0 kB; WEB min od startu 5,6 kB, wolny heap 21,1–23,8 kB; bez niezamierzonego resetu |
| L0 | R5, wcześniejszy readback PASS | **FAIL:** REPEAT_FOLDER po prawdziwym EOF przechodzi w Błąd; katalog 231 i REPEAT_ONE PCM/EOF PASS | **FAIL:** przy oczekiwaniu na EOF wystąpił stan błędu; PLAY/PCM, PAUSE/RESUME, NEXT/PREV PASS, sam EOF niepotwierdzony | **PASS**, 31,43 MB PCM | **PASS**, dwa połączenia, UART RX/TX 192/192 kB/s | DLNA min od startu 11,3 kB; WEB wolny heap 47,8–52,0 kB; bez niezamierzonego resetu |

DLNA na DIN0/M0/L0 pobrało **231 unikalnych ID i URL z 10 stron**
(indeksy 0…216, ostatnia strona 15 rekordów). Ten odczyt dowodzi działania
API paginacji, nie pełnego cyklu odtwarzania. Na wszystkich trzech profilach
REPEAT_ONE przeszedł naturalny EOF `reason=1 pcmStarted=1`, ponowny PCM
44,1 kHz, PAUSE/RESUME i STOP. M0 raz przeszedł naturalny EOF do następnego
utworu w REPEAT_FOLDER. DIN0/L0 po EOF nie wystartowały następnego utworu;
status WWW pokazał `transport=error`. Na M0 HTTP 503 nastąpiło po logu
`incomplete_catalog`; dokładna przyczyna 503 nie jest jeszcze potwierdzona.
Próby danego wadliwego przebiegu przerwano. SHUFFLE, granica odtwarzania
23→24, powroty DLNA, błędy NAS i licznik/GRA pozostają PENDING.

SD L0: karta i katalog 16 wpisów były dostępne; realny PCM 44,1 kHz,
WebSocket PAUSE/RESUME oraz NEXT/PREV z nowym PCM przeszły. Pierwszy test
EOF przerwała chwilowa luka odpowiedzi WebSocket skryptu; powtórzony test
wykrył rzeczywisty `transport=error` podczas oczekiwania na EOF, przy stałym
`bootId`. Ponieważ dodatkowy `/dev/voxone/l0_uart` nie dał pełnego logu
Player, nie przypisano temu błędowi fałszywie przyczyny EOF. Wyjęcie karty,
niebezpieczna symulacja błędu odczytu i odsłuch pozostały PENDING.
GET/POST trybów DLNA/SD zwróciły 200; WebSocket PAUSE zmieniał rzeczywisty
stan i zatrzymywał wzrost PCM po opróżnieniu ramki w locie.

Logi DLNA przy wejściu/wyjściu z katalogu: DIN0 heap wewnętrzny
62 348→30 952 B, DMA 54 608→23 212 B, największy blok DMA
40 948→12 276 B; M0 54 320→24 744 B, DMA 46 580→17 004 B,
blok 32 756→10 228 B; L0 35 848→33 468 B, DMA 28 108→25 728 B,
blok 14 836→14 324 B. PSRAM po opuszczeniu katalogu wynosiła odpowiednio
1,29/7,60/7,46 MB. Minimum od startu i dwie próbki nie dowodzą wycieku;
niski zapas M0 oraz nieodtworzone w tej sesji wartości wymagają wyjaśnienia.
L0 pozostawał osiągalny podczas prób SD i 180 s WEB; dawna niedostępność
sieciowa nie powtórzyła się po kontrolowanym starcie.

Zdalny `getscreen` daje konfigurację ekranu, nie obraz fizyczny. Ocena
czytelności/migotania, analogowy odsłuch, lokalne przyciski i standby/wake
pozostają PENDING. WWW nie ma bezpiecznego zdalnego polecenia wejścia w
standby (`/api/power` zapisuje wyłącznie preferencję). BlueALSA nie daje
wiarygodnego stanu telefonu dla skutku AVRCP STOP/NEXT/PREV; te próby
pozostają PENDING na rzeczywistym telefonie. Nie wykonywano utraty NAS ani
wyjęcia SD. S0 nie otrzymało DLNA tylko dlatego, że serwer jest w sieci.

**Werdykt: wspólne wdrożenie R5 MAIN PASS; odbiór D088 i gotowość RC
BLOCKED.** Dalszy etap RC wymaga poprawki potwierdzonych przepływów
DLNA/SD i ponownego HIL. [Manifest i dowody R5](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R5-4ae3ab3b-34634328/REPORT.txt).

## R5 — przyczyna DLNA no-PCM usunięta, pilot M0/L0 PASS — 2026-12-04

Kandydat `VOXONE-COMMON-HIL-20261204-R5-4ae3ab3b-34634328` ma pełne
`tools/verify.ps1` **RESULT: PASS**: 219 testów natywnych, ASan/UBSan,
Chromium WWW, SPIFFS, obrazy DIN0/S0/M0/L0 i L0 TX-only. Manifest wiąże
cztery MAIN z jednym odciskiem dirty worktree; SPIFFS i VoxOneBT PROTO2 są
identyczne z R3. Pierwszy pilot R5 (`1468e1b3`) potwierdził DLNA PCM, lecz
wykrył brak przekazania WS `pause` z listy `web_config::immediate` do
`CommandHandler`; odrzucono go i przywrócono R3 na M0. Nowy test wykonuje
produkcyjny callback i potwierdza dispatch PAUSE, a drugi pełny verify PASS
dotyczy dopiero obecnego kandydata.

Diagnostyczny pilot M0 wykazał, że ten sam URL MiniDLNA przez HA i DLNA
dekodował **209 ramek / 963 072 B PCM przy 44,1 kHz**; R4 nie utracił danych
audio. `Player::playSourceMedia()` uzbrajał powiadomienie PCM przed
`connecttohost()/connecttoFS()`, które wywołują `setDefaults()` → `stopSong()`
→ `cancelPcmOutput()` i kasują znacznik. R4 logował zerowe liczniki po
`stopSong()`, co błędnie sugerowało brak dekodowania. R5 uzbraja znacznik po
skutecznym otwarciu, przed pętlą dekodera; nie zmieniano dekodera ani I2S.

| Profil | MAIN po pilocie | Wynik tej rundy |
|---|---|---|
| DIN0 | R3 app0, READY/VALID; bez nowego odczytu SHA | DLNA R5 PENDING |
| S0 | R3 app1, READY/VALID; DLNA capability wyłączona | DLNA N/A |
| M0 | R5 app0 SHA-256 `0a7ec922c8bb7f075ba57e5397411c689e91b78fac90987e130e74ae5afa2a08`, verify_flash/readback PASS | HA i DLNA PCM 44,1 kHz PASS; PAUSE utrzymał 502 272 B, RESUME PASS, naturalny EOF `reason=1 pcmStarted=1` w trzech cyklach REPEAT_ONE, bez restartu |
| L0 | R5 app0 SHA-256 `70f9345c9a0a201ca85b78ff58308f1da1e60dd5faeea8b0d742e2912662af40`, verify_flash/readback PASS | SD mount/browse/PLAY PCM 44,1 kHz PASS; PAUSE utrzymał 520 704 B, RESUME PASS, bez restartu; SD EOF PENDING |

L0 początkowo nie odpowiadał w sieci, choć aliasy USB były obecne. Po
kontrolowanym otwarciu `/dev/voxone/l0_uart` nastąpił znany POWERON reset i
urządzenie wróciło do READY; nie zmieniono mapowania portów. Piloty pisały
wyłącznie APP0, bez SPIFFS, NVS, bondów i OTA. GET/POST trybu DLNA i SD
zwróciły 200; WS PAUSE zadziałał fizycznie. Odczyty pamięci M0 przy wejściu
i wyjściu z katalogu to 67 932 → 54 340 B wewnętrznego heap, DMA 60 192 →
46 600 B, największy blok DMA 57 332 → 27 636 B, PSRAM 7 716 923 →
7 658 899 B; dwie próbki nie dowodzą wycieku.

**To pilot, nie wspólne wdrożenie ani zamknięcie D088.** DIN0/S0 pozostają
R3. Nadal potrzebne są fizyczne próby dużych katalogów, SHUFFLE/NEXT/PREV,
powrotów między źródłami, błędów NAS/SD, naturalnego EOF SD, dłuższej
stabilności oraz obserwacji ekranów i odsłuchu. [Manifest, raport i logi
R5](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R5-4ae3ab3b-34634328/REPORT.txt).

## R4 — pilot DLNA M0 nie przeszedł, powrót do R3 — 2026-12-04

Kandydat `VOXONE-COMMON-HIL-20261204-R4-27893e2c-34634328` ma jeden
odcisk dirty worktree MAIN, cztery obrazy MAIN, profilowe SPIFFS identyczne
z R3 i niezmieniony VoxOneBT PROTO2. Pełne `tools/verify.ps1` zakończyło się
`RESULT: PASS` (219 testów natywnych, ASan/UBSan, Chromium WWW, HIL
diagnostics, SPIFFS, DIN0/S0/M0/L0 i L0 TX-only). Pierwszy przebieg dał
`RESULT: FAIL` wyłącznie dlatego, że domyślny runtime ROM prowadził przez
symlink `/home/piotrek/.platformio`; powtórzono pełny przebieg z istniejącym,
niesymlinkowym `VOXONE_TEST_RUNTIME_ROOT` i uzyskano PASS.

Na M0 sprawdzono `/dev/voxone/m0_mcu`, by-id/VID:PID/serial, ROM MAC,
16 MiB Flash, aktywny APP0 i `verify_flash` obrazu R3. Zapisano tylko APP0
R4 SHA-256 `c91aa0bf3a025e2970a69f2dbfc15c65a648036e0ba9351d83edba16528cc4e7`;
`verify_flash` i pełny readback były zgodne, OTA Data nie zmieniły się.
Pilot wykrył MiniDLNA i katalog 231 plików, lecz `POST /api/dlna/play`
zwrócił 202 bez PCM. Player otworzył plik (`connected=1`), pobrał 133 797 B,
zakończył go jako EOF (`reason=1`), ale `decodedRate=0`, `pcmStarted=0`,
`frames=0`, `bytes=0`; WWW pokazało `transport=error` i „Błąd”, bez
fałszywego PLAY. Próba M0 **FAIL**. Zmiana routingu I2S0 w R4 nie usunęła
tej usterki; późniejsza diagnostyka R5 skorygowała interpretację zerowych
liczników i wskazała utratę potwierdzenia PCM, opisaną wyżej.
Endpointy trybu i WS PAUSE mają testy software PASS, ale ich fizyczna próba
R4 nie została wykonana po nieudanym starcie audio.

Zgodnie z bramką bezpieczeństwa nie wgrywano R4 na L0, DIN0 ani S0.
Na M0 przywrócono R3 APP0 SHA-256
`a98ab3c945701587bf55ae268abd75244d1a2c2abfc9e3603d80be84c7335150`;
`verify_flash`, pełny readback i niezmienione OTA Data mają PASS. Po
rollbacku wszystkie cztery profile odpowiadały `READY`, aktywny slot był
VALID; na zakończenie R4 zestaw sprzętowy pozostawał R3. W logu R4 M0 wolny heap
wewnętrzny wynosił 70 052 B przy wejściu do katalogu i 55 648 B po
opuszczeniu, minimum od startu 30 956 B; DMA 62 312 → 47 908 B,
największy blok DMA 57 332 → 28 660 B, PSRAM 7 743 315 → 7 664 491 B.
To dwie próbki, bez dowodu trwałego wycieku. [Manifest, raport i log pilota
R4](../../../voxone-hil/VOXONE-COMMON-HIL-20261204-R4-27893e2c-34634328/REPORT.txt).
**R4 nie jest wspólnym wdrożeniem ani bazą RC; D088 pozostaje otwarte.**

## R3 — HIL DLNA/SD i stabilności — 2026-12-04

Bez nowego flashowania przetestowano zestaw
`VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328`. Stałe aliasy
`/dev/voxone/*`, ich `by-id`/VID:PID/serial oraz bieżące MAC, sloty,
MAIN 1.1.0, WWW READY/verified i VoxOneBT 0.6.7-dev/PROTO2 zgadzają się
z wdrożeniem R3. Bieżących SHA APP nie odczytywano ponownie; obowiązują
wcześniejsze `verify_flash` i niezależne readbacki R3. Kontrolowane otwarcie
portów diagnostycznych spowodowało znane restarty DIN0/L0 i dwa M0;
podczas strumieni i 180-sekundowej próby nie wystąpił dodatkowy reset.

| Profil | DLNA | SD | WEB 180 s | BT w tej rundzie |
|---|---|---|---|---|
| DIN0 | Discovery i browse PASS; PLAY/PCM **FAIL** | N/A | **PASS**, 31,49 MB PCM | PROTO2 online; świeży A2DP PENDING |
| S0 | N/A (`VOXONE_HAS_DLNA=0`) | N/A | **PASS**, 31,47 MB PCM | PROTO2 online; świeży A2DP PENDING |
| M0 | Discovery i browse PASS; PLAY/PCM **FAIL** | bez fizycznej karty w zakresie tej próby | **PASS**, 31,52 MB PCM | **PASS**: A2DP 15+10 s, reconnect, RX/TX ~192 kB/s |
| L0 | Discovery i browse PASS; PLAY/PCM **FAIL** | Mount/browse PASS; PLAY/PCM **FAIL** | **PASS**, 31,44 MB PCM | PROTO2 online; świeży A2DP PENDING |

MiniDLNA zwrócił na M0/L0 strony katalogu 231 plików od indeksów
0/24/48/96/216 z prawidłowym `TotalMatches` i `nextIndex`. To potwierdza
paginację API, lecz nie pełny cykl odtwarzania. Na DIN0/M0/L0 `/api/dlna/play`
przyjął żądania (`202`), ale `webStatus` pozostał STOP, a `pcmFrames` i
`pcmBytes` wynosiły zero. L0 tak samo dla dwóch plików SD. Logi pokazały
otwarcie/ID3 i w przypadku M0 pobranie wszystkich stron, bez potwierdzonego
PCM. Ten sam URL MiniDLNA na M0 przez HA dał PCM i naturalny EOF, a WEB
przeszedł 180 s na wszystkich profilach. Przyczyna dokładna pozostaje
do ustalenia w integracji DLNA/SD; `202` ani `CLI.PLAYING` nie są dowodem
PLAY. NEXT/PREV w STOP na DIN0 DLNA i L0 SD zmieniły wybór bez autoplay;
negatywne żądania dały 409/404 bez niezamierzonego PLAY.

Osobny bloker WWW: `GET/POST /api/dlna/mode` i `/api/sd/mode` dają 404,
ponieważ istniejące handlery nie mają wpisów w ścisłym rejestrze tras
SECURITY. Polecenie WS `pause=1` jest odrzucane kodem 1008 przez whitelistę.
Nie zaliczono REPEAT/SHUFFLE, rzeczywistego DLNA/SD EOF ani powrotu po
potwierdzonym PLAY/PAUSE. Nie wyłączano NAS, nie wyjmowano SD i nie
modyfikowano biblioteki ani prywatnych plików. Fizyczny odsłuch, ekrany,
licznik/GRA oraz standby/wake pozostają PENDING. D088 pozostaje otwarte.

W 35 próbkach podczas WEB 180 s wolny heap wewnętrzny mieścił się w
przedziałach DIN0 61,0–63,6 kB, S0 75,2–77,6 kB, M0 29,7–32,1 kB,
L0 25,1–25,9 kB. PCM rosło, PSRAM była stabilna, a `bootId` nie zmienił
się. Po próbach katalogowych minimum heap od startu wynosiło M0 12,8 kB
i L0 11,9 kB; margines wymaga kontroli po poprawce. WWW nie ujawnia
wolnego DMA ani największego bloku dla odtwarzania DLNA/SD, więc tych
wartości nie oznaczono jako zmierzone. W świeżym BT init M0 miał po
instalacji 53,7 kB DMA i blok 51,2 kB; L0 po swoim starcie 34,6 kB DMA
i blok 32,8 kB. Pełny [raport i logi](../../../voxone-hil/VOXONE-R3-DLNA-SD-STABILITY-20261204/REPORT.txt)
opisują warunki i ograniczenia. **R3 wymaga poprawki przed kwalifikacją RC.**

## R3 — naprawa wejścia BT L0 i wspólny MAIN — 2026-12-04

Zestaw `VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328` zastąpił R2
na DIN0/S0/M0/L0. MAIN pochodzi z jednego odcisku dirty worktree; VoxOneBT
PROTO2 i profilowe SPIFFS są binarnie identyczne z pakietem R2. Pełny
`tools/verify.ps1` dał `RESULT: PASS` (219 testów natywnych, sanitizery,
WWW, SPIFFS, cztery pełne obrazy MAIN, L0 TX-only). Zapisano wyłącznie
aktywny APP MAIN, po preflight aliasu, ROM MAC, slotu, obrazu R2 i SHA R3.
`verify_flash`, niezależny readback, niezmienione `otadata`, APP VALID i
WWW READY/verified przeszły na wszystkich profilach. Zachowano NVS, bondy,
SPIFFS z plikami użytkownika, VoxOneBT, bootloader i kartę SD.

Przyczyna braku PCM L0 w R2 została zmierzona: instalacja I2S1 RX z pętli
CPU0 nie otrzymała wektora przerwania GDMA RX CH0 (`source=67`,
`ESP_ERR_NOT_FOUND=261`), a ESP-IDF 4.4.7 zwrócił z `i2s_driver_install`
pozorne `ESP_OK`. Przy nieudanej próbie pozostało ponad 34 kB DMA RAM.
R3 instaluje RX z zadania przypiętego do CPU1, odczytuje faktyczny wynik
rejestracji callbacku GDMA i dopuszcza route dopiero po RX i realnym PCM.

L0: `gdma=ESP_OK`, 45 s A2DP i disconnect/reconnect z dwiema kolejnymi
sesjami dały około 192 kB/s I2S1 RX oraz I2S0 TX, bez błędów odczytu,
krótkich zapisów, dropów lub dodatkowego restartu. Po dwóch instalacjach
heap wewnętrzny i DMA były identyczne (42 956 B / 35 216 B); wolny stos
zadania RX miał co najmniej 1 712 B. M0/S0/DIN0 również mają około
192 kB/s RX/TX, `gdma=ESP_OK` i zero błędów/dropów w krótkich próbach.
Pamięć po instalacji M0: 61 408 B wewnętrznej, 53 668 B DMA; L0 w pierwszej
próbie: 42 124 B wewnętrznej, 34 384 B DMA. To potwierdza przepływ PCM do
`i2s_write`, nie odsłuch ani jakość wyjścia analogowego.

Szczegóły, SHA i logi: [manifest R3](../../../voxone-hil/VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328/manifest.json),
[wdrożenie R3](../../../voxone-hil/VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328/deployment.json)
oraz [raport R3](../../../voxone-hil/VOXONE-COMMON-HIL-20261203-R3-d2e701ab-34634328/REPORT.txt).
Fizyczny odsłuch, analogowy DAC, realny telefon/AVRCP, standby/wake,
wyświetlacze i lokalne wejścia, długi soak oraz pełny DLNA/SD HIL są nadal
otwarte. S0 nie ma capability DLNA; M0 OTA pozostaje osobnym problemem.
Wspólny MAIN R3 jest ujednolicony, lecz cały RC nie ma kwalifikacji PASS.

## Pierwszy wspólny zestaw MAIN + VoxOneBT — 2026-12-03

Zestaw `VOXONE-COMMON-HIL-20261203-R2-a17f358a-34634328` zawiera cztery
MAIN 1.1.0 z jednego odcisku dirty worktree, profilowe SPIFFS oraz jeden
produkcyjny VoxOneBT 0.6.7-dev/PROTO2. Manifest zestawu zapisuje pełne SHA-256,
rozmiary, HEAD i odcisk zawartości niezacommitowanych plików obu repozytoriów.
Poprzedni kandydat został unieważniony po odtworzonym restarcie M0 przy STOP;
poprawka ograniczyła kopiowanie stanu BT na stosie `async_tcp`. Pełny
`tools/verify.ps1` dał `RESULT: PASS` (219 testów natywnych, sanitizery,
WWW, SPIFFS, cztery buildy MAIN). Build produkcyjny VoxOneBT, 17 testów
ASan/UBSan i test obu końców PROTO2 również przeszły.

Po weryfikacji aliasów, ROM MAC, aktywnych slotów i partycji zapisano wyłącznie
aktywny APP MAIN, aktywny APP VoxOneBT i MAIN SPIFFS. Każdy zapis ma
`verify_flash` i niezależny bajtowy readback. Zachowano trzy zastane pliki
użytkownika w SPIFFS na profil; NVS, parowań, `otadata`, karty SD i innych
partycji nie kasowano. Bieżące sloty: DIN0 MAIN/BT APP0/APP0, S0 APP1/APP0,
M0 APP0/APP0, L0 APP0/APP1. Cztery profile startują READY, WWW jest
verified/compatible, a BT zgłasza PROTO2 z `AVRCP_STOP_1` i `BT_CTRL_1`.

M0: BlueALSA 48 kHz przez 30 s i UART potwierdziły I2S1 RX około 192 kB/s
oraz DAC TX około 191 kB/s. STOP nie zresetował MAIN; sekwencja wyniku to
`ACCEPTED → STACK_SUBMITTED → PAUSE_FALLBACK → UNCONFIRMED`, gdy BlueALSA
nadal wysyłało audio. Rozłączenie/reconnect nie uruchomiło muzyki. BlueZ nie
udostępniał dla tego peera obiektu MediaPlayer, więc rzeczywisty skutek AVRCP
STOP/NEXT/PREV pozostaje HIL PENDING dla telefonu. DIN0 i S0 przeszły krótki
A2DP oraz status PLAY, bez niezależnego pomiaru PCM przy DAC.

**BLOCKED w R2:** L0 po A2DP 10 s i 30 s pokazywał PLAY, a log aplikacji podczas
strumienia wykazywał `I2S1 RX=0 B/s`, `DAC TX=0 B/s` i zerową liczbę bloków.
W logu startowym są błędy instalacji przerwania RX GDMA. Przyczynę rozstrzyga
sekcja R3 powyżej; nie zaliczać BT audio L0 na historycznym R2. Pełny HIL DLNA/SD, odsłuch,
wyświetlacze i lokalny POWER/standby/wake pozostają otwarte. Samo otwarcie
`/dev/voxone/m0_uart` i `/dev/voxone/l0_uart` powodowało reset MAIN, więc
nie używać ich jako pasywnych sond. USB/ROM daje drogę serwisową każdego
modułu, ale nie potwierdzono fizycznej linii RESET/EN ani sterowania zasilaniem
VoxOneBT do automatycznego recovery.

## L0 ST7796S Spectrum — poprawka 2026-11-29

Fizyczny test wykazał duże migające obszary, nierówne napisy, szarpanie
słupków i podpis PCM zamiast częstotliwości. ST7796S jest rysowany bezpośrednio;
w zwykłej klatce nie wysyłano pełnego ekranu, lecz renderer czyścił cały obszar
słupków co 80 ms i okresowo dolny pasek oraz trzy wiersze tekstu. Nowy renderer
aktualizuje tylko zmienione fragmenty słupków i pól, a po zmianie strony/motywu robi
jednorazową pełną invalidację. Teksty ramek mają wspólną linię, 12 etykiet
wynika z faktycznych binów FFT przy danym sample rate, a ruch słupków i peak
jest zależny od czasu. STOP natychmiast zeruje wskazania; cisza wygasa do zera.

Testy natywne, osobne ASan/UBSan i pełny `tools/verify.ps1` zakończyły się
`RESULT: PASS` (212 natywnych, pełny obraz L0 i pozostałe profile).
L0 APP 1.1.0: 1 754 080 B, SHA256
`f25003dd06389e718d11655817ef066b579a0b2833a8fc25e28d8a6417e28d6e`.
Nie flashowano. Fizyczny HIL migotania, wyrównania, etykiet, RADIO/BT RX/STOP
oraz pomiary CPU/RAM/transferu LCD pozostają PENDING. Raport i BIN:
`/home/piotrek/voxone-hil/VOXONE-L0-SPECTRUM-DISPLAY-FIX-20261129/`.

## M0 SSD1322 i S0 POWER — fizyczny HIL 2026-11-29

Właściciel potwierdził przełączanie źródeł na wszystkich ekranach oraz
powitanie i pożegnanie. Zgłosił dwa błędy: M0 sporadycznie traci elementy
SSD1322; S0 po POWER OFF samoczynnie wraca do ON.

Kandydat M0 unieważnia stan renderera częściowego przy opuszczeniu PLAYER i
nie nakłada na pełnoekranowy LIVE starszych widżetów VU/stopki. Wcześniej
`Pager::setPage` czyścił bufor, ale renderer mógł uznać niezmienione obszary
za już narysowane. Wymagana fizyczna regresja przejść PLAYER/menu/źródła,
scrollu i VU bez migotania; kandydat M0 został wgrany w kontrolowanym flashu opisanym niżej.

S0 ma programowy standby, bez `esp_deep_sleep` w ścieżce POWER OFF. Kandydat
odrzuca stary gest przy wejściu w standby, czeka na stabilne zwolnienie
GPIO3 przez 300 ms i przyjmuje dopiero nowe naciśnięcie trwające 180 ms.
Log `##[POWER]# wake GPIO3 stable press` wskazuje programowy wake; istniejący
log boot podaje reset reason. Nie ma logu ani pomiaru GPIO3 z chwili
zgłoszonego zdarzenia, więc faktyczny wake/restart/stan wejścia pozostaje
nierozstrzygnięty do HIL. Wymagane porównanie `bootId`, logu POWER i poziomu
GPIO3 przy samoczynnym ON oraz potwierdzenie świadomego ON. Kandydat S0
został wgrany w kontrolowanym flashu opisanym niżej.

Software: pełny `tools/verify.ps1` z kanonicznym runtime zakończył się
`RESULT: PASS` (212 testów natywnych, sanitizery, WWW/ROM, pełne obrazy
L0/M0/S0/DIN0 i wariant L0 TX-only). Kandydaci APP, wersja 1.1.0:
M0 `b80822c3298e1e00dd904b95ff1038ad00114f6e13fd8cb524434a112bb8979f`,
S0 `404526add1011d274b9ff9e7fd94731f867f85929a845f35e94e022ac5d1d187`.
Obrazy, manifest SHA i log:
`/home/piotrek/voxone-hil/VOXONE-M0-S0-PHYSICAL-HIL-FIX-20261129/`.

Kontrolowany flash 2026-11-29: M0 APP0 i S0 APP1 mają FLASH/readback/BOOT
APP VALID/READY/WWW verified PASS. Zapisano wyłącznie APP; tablica partycji,
OTA Data i SPIFFS pozostały bajtowo identyczne. NVS po bootach jest integralny,
ale zawiera drobne zmiany runtime; flasher nie zapisywał tej partycji.
Pełne kopie sprzed zapisu i obrazy powrotu są na bridge oraz DEV-VM.
Nie wykonano testu POWER OFF S0: `/api/power` zapisuje preferencję i nie
uruchamia standby, a fizyczny przycisk nie był symulowany. Wizualny HIL M0
i obserwacja rzeczywistego POWER OFF/ON S0 pozostają PENDING. Prywatny raport:
`/home/piotrek/voxone-hil/VOXONE-M0-S0-CONTROLLED-FLASH-20261129/REPORT.txt`.

## Bluetooth RX — pilot M0 2026-11-29

**FLASH PARTIAL; NAME PASS; RX PCM PARTIAL; PHYSICAL HIL PENDING.**
Pilot objął tylko M0 i jego VoxOneBT. MAIN APP0, BT APP0 i M0 WWW/SPIFFS
zostały wdrożone z kontrolą SHA i readbacku; NVS nie kasowano. Próba MAIN OTA
zwróciła HTTP 400 `Update.end failed`, mimo bajtowo zgodnego odczytu APP1.
Dlatego MAIN zapisano przez USB do aktywnego APP0; przyczyna błędu OTA
pozostaje otwarta w [D004](TODO.md#d004). Końcowo APP0 jest VALID,
`ready=true`, WWW READY/verified, 19 stacji i pierwotny backup konfiguracji
`.vxcf` ma niezmienione SHA. Backupy pełnych Flash i obrazy powrotu są na
DEV-VM i bridge.

| Komponent M0 | SHA-256 wdrożonego obrazu |
|---|---|
| MAIN APP0 | `a20d5b48a68a8b9d24ee77e798236507e8710ae13554db7db2602f62024cb540` |
| WWW/SPIFFS | `4c5e5f8dcccff5f62ddbdd5dbddf78024aa54043f9f6a60448053f5381040d0b` |
| VoxOneBT APP0 | `ba55734fb3ac1189d636084b5b468d8929118b806fcb32d0496cc6846394b2c5` |

MAIN i VoxOneBT potwierdziły UART PROTO2 / `NAME_SET_1`. Zmiana nazwy przez
formularz WWW i jego endpoint zwróciła `202` i status `applied`; odczyt UART
oraz żywy skan BlueZ potwierdziły `VoxOneBT-M0-HIL-1129`. Po restarcie BT
nazwa przetrwała w NVS. Reset przez WWW przywrócił `VoxOneBT-00000A`,
potwierdzoną po ponownym restarcie przez UART i skan. Przy bezczynnym BT
PLAYER pokazał `Bluetooth`, potwierdzoną nazwę jako artystę i pusty utwór.

Raspberry jako BlueALSA A2DP Source przesłało L-only, R-only, stereo i ciszę
przy SBC stereo 48 kHz; każde `aplay` zakończyło się kodem 0. Pasywny log
UART MAIN potwierdził start I2S1 RX 48 kHz, 5 623 808 B PCM w pierwszej
sesji i 1 404 928 B po reconnect, bez błędów I2S, dropów i restartu w czasie
odtwarzania. WebSocket pokazał stan połączenia, `playing`, sample rate 48000,
a po rozłączeniu wyczyścił stare metadane. Oddzielne poziomy PCM/VU L/R nie
były widoczne w dostępnym odczycie, więc kanały i VU nie mają PASS. Polecenie
STOP przy połączonym peerze dało `paused`; 44,1 kHz, CPU, stosy, underflow
i soak także pozostają do sprawdzenia. Kodek i bitrate w modelu pozostały
niedostępne; bitrate nie został wyliczony z sample rate.

Jedna diagnostyczna próba odczytu CLI przez USB zresetowała MAIN; nie była
to awaria podczas odtwarzania. Po HIL backup `.vxcf` wykazał zmianę pola
`audioinfo` 1→0 o nieustalonej przyczynie. Oryginalną konfigurację przywrócono
transakcyjnym API, wykonano kontrolowany restart i końcowy backup ma
identyczne SHA jak przed testem. Raspberry odzyskało stan usług i sieci;
peer pozostał sparowany, ale rozłączony. Nie testowano TX; na obecnym
okablowaniu pozostaje BLOCKED. Pełny `tools/verify.ps1` z kanonicznym,
niesymlinkowym runtime zakończył się `RESULT: PASS` (212 testów natywnych
i cztery MAIN); testy natywne i build VoxOneBT przeszły osobno. Szczegółowy raport i dowody:
`/data/voxone/voxone-hil/VOXONE-M0-BT-RX-NAME-20261129/REPORT.txt`.

## Bluetooth RX/TX — audyt i próba zdalna 2026-11-28

Wspólny CORE ma obsługę UART PROTO2, BT RX, VU L/R, sample rate, pustego
PLAYER oraz endpoint WWW zmiany nazwy. VoxOneBT reklamuje A2DP Sink i AVRCP;
test natywny protokołu UART przeszedł. Odczyt BlueALSA na Raspberry potwierdził
skonfigurowane role A2DP Source/Sink w jego stosie, lecz sparowane moduły VoxOneBT
reklamują obecnie tylko A2DP Sink. W próbie M0 Raspberry połączyło się jako
Source i `aplay` przesłał 8 s cichego sygnału L-only, R-only, stereo i ciszy;
negocjowany transport raportował SBC stereo 48 kHz, a `aplay` zakończył się
kodem 0. Brak równoczesnego readbacku PCM z MAIN, więc jest to PASS transportu
Source→Sink, a nie PASS kanałów po stronie MAIN ani fizycznego odsłuchu.
Po próbie rozłączono peer i usunięto plik testowy z Raspberry; początkowy stan
obu sparowanych modułów był rozłączony.

Nazwa widoczna w zapisanej liście BlueZ ma format `VoxOneBT-` + trzy ostatnie
bajty MAC; nie jest to dowód bieżącej nazwy rozgłaszanej po restarcie. MAIN
oczekuje capability `NAME_SET_1`. Odtworzono ją w źródłach VoxOneBT 2026-11-29
z zachowanego worktree pakietu BT-NAME: `SET_BT_NAME`, `RESET_BT_NAME`, NVS,
walidację UTF-8 i potwierdzenie `BT_NAME` po starcie. Test UART oraz build
modułu PASS; obraz nie został wdrożony, więc realna nazwa i trwałość NVS
pozostają HIL PENDING. UART nie raportuje kodeka ani bitrate BT;
wartości pozostają Unavailable, a sample rate nie służy do szacowania bitrate.

TX na czterech bieżących stanowiskach jest **BLOCKED na preflight fizycznym**:
potwierdzona mapa prowadzi I2S tylko z VoxOneBT `18/19/23` do MAIN I2S1 RX
`1/2/17` (M0/L0) lub `11/12/13` (S0/DIN0). Nie ma toru MAIN→VoxOneBT.
Minimalny kandydat z istniejącym PCM na wyjściu DAC MAIN: dołożyć trzy przewody
z MAIN I2S0 `BCLK5/WS6/DATA4` (M0/L0) albo `BCLK5/WS4/DATA6` (S0/DIN0)
do osobnych wejść VoxOneBT, proponowanych `BCLK25/WS26/DIN27`; wspólna masa
już istnieje. Dostępność tych GPIO na konkretnym Wemos, ciągłość, poziomy,
obciążenie dwóch odbiorników i PCM stereo wymagają sprawdzenia przed uznaniem
mapy. W TX VoxOneBT musi przejść na I2S slave RX, wyłączyć obecne wyjścia
18/19/23 i nie przyjmować BT RX jako źródła, aby nie utworzyć pętli. Nie
wdrożono firmware, nie wykonano flash ani testu TX.
Build bieżącego VoxOneBT `esp32dev` z funkcją nazwy PASS: statyczne RAM
44 976/327 680 B, Flash 1 147 245/1 310 720 B; BIN 1 153 824 B, SHA-256
`ba55734fb3ac1189d636084b5b468d8929118b806fcb32d0496cc6846394b2c5`.
To artefakt niewdrożony, bez nowych funkcji TX. Wolny RAM runtime,
stosy, CPU, underflow i soak nowego kandydata nie zostały zmierzone.
Pełny `tools/verify.ps1` uruchomiony 2026-11-29 z kanonicznym niesymlinkowym
runtime `/data/voxone/voxone-hil/VOXONE-ROM-VERIFY-20261125/runtime`:
212 testów natywnych, ASan/UBSan, Chromium, diagnostyka HIL/ROM, SPIFFS,
WWW, L0/M0/S0/DIN0 i L0 TX-only PASS; końcowy **`RESULT: PASS`**.
Poprzedni przebieg bez tego runtime kończył się `RESULT: FAIL`, ponieważ
walidator ROM poprawnie odrzucał symlink `/home/piotrek/.platformio`.
Walidator i manifest toolchainu pozostały bez zmian.
SHA-256 zbudowanych MAIN L0/M0/S0/DIN0 jest identyczne z tabelą
wcześniejszego wdrożenia poniżej; SPIFFS SHA-256:
`469e5e052e7d1ad112422077490de642b5681edbdcdbd656d84850a77bd1e357`.
Żaden z tych obrazów nie został zapisany na urządzeniach w tej sesji.
Otwarte prace: [D039](TODO.md#d039), [D056](TODO.md#d056),
[D079](TODO.md#d079), [D081](TODO.md#d081).

| Stanowisko | Potwierdzone | Nadal otwarte |
|---|---|---|
| **DIN0** | Runtime default `display=none`, `input=none`; stanowisko testowe SSD1306 128×32 i `buttons3`. Bieżący BIN VU/Spectrum/Audio Info: APP0/readback, BOOT/READY/WWW i zdalne RADIO PCM/STOP PASS. Na poprzednim BIN właściciel fizycznie potwierdził 3×SW, MENU/Źródła, Micro Hi-Fi scroll, PLAYER OLED, brak migotania, POWER, SW3 PLAY/STOP, powitanie i pożegnanie. | Fizyczne VU i informacje audio nowego BIN, ponowne potwierdzenie ekranu/wejścia, FIRST BOOT/Recovery/UPDATE, wariant `input=none`, rozszerzone gesty/LINE OUT i pozostały HIL PENDING. [D002, D003, D006, D075, D080](TODO.md) |
| **S0** | SSD1306 128×64, EC11 i VoxOneBT. Bieżący BIN: APP1/readback, BOOT/READY/WWW i zdalne RADIO PCM/STOP PASS. Na poprzednim BIN właściciel fizycznie potwierdził OLED Compact, scroll z pauzami, VU L/R, brak migotania i POWER. | EC11: obrót oraz KEY w PLAYER/MENU zgłoszone jako FAIL; karuzela nieprzetestowana z powodu wejścia. `input=ec11`, GPIO9/8/7 i zewnętrzne pull-upy potwierdzone; pomiar poziomów GPIO podczas gestów PENDING. Fizyczne VU/informacje audio nowego BIN i pozostały HIL PENDING. [D002, D003, D005, D012, D080](TODO.md) |
| **M0** | SSD1322 256×64, EC11. Pilot BT 2026-11-29: MAIN APP0, BT APP0, WWW/SPIFFS readback/BOOT/READY PASS; zmiana i reset nazwy po WWW/UART/BlueZ/NVS PASS; sumaryczne PCM BT RX 48 kHz oraz reconnect potwierdzone zdalnie. | MAIN OTA, oddzielne L/R i VU, STOP przy połączonym peerze, 44,1 kHz, soak, fizyczne ekrany i odsłuch PENDING. [D002, D003, D004, D007, D012, D079, D080, D081](TODO.md) |
| **L0** | ST7796S 480×320, EC11. Bieżący BIN: APP0/readback, BOOT/READY/WWW i zdalne RADIO PCM/STOP PASS. | Fizyczne Spectrum/VU/informacje audio, ekrany systemowe, motyw, BT i lokalne wejścia PENDING. [D002, D003, D005, D012, D017, D080](TODO.md) |

Stanowiska i różnica między fizycznym DIN0 a obecnym profilem:
[DEV_ENVIRONMENT.md](DEV_ENVIRONMENT.md) i
[HARDWARE_TARGETS.md](HARDWARE_TARGETS.md). Historyczne raporty HIL pozostają
w swoich dotychczasowych lokalizacjach; ich odnośniki zachowano w
[HISTORY.md](HISTORY.md).

## VU / Spectrum / informacje audio — kontrolowany USB APP 2026-11-28

Właściciel potwierdził wolne stanowiska DIN0/S0/M0/L0. Cztery gotowe BIN
z `SHA256SUMS.txt` pakietu VU/Spectrum/Audio Info mają poprawne hashe i tokeny
profili. Dla każdego MCU sprawdzono by-id/MAC, ESP32-S3, rozmiar Flash,
aktywny slot VALID, tablicę partycji MD5, NVS/SPIFFS oraz świeży pełny backup
4/16 MiB i poprzedni APP na bridge oraz DEV-VM. Zapisano tylko aktywny APP;
`verify_flash` i niezależny bajtowy readback PASS. Nie zapisano NVS, SPIFFS,
OTA Data, drugiego APP ani VoxOneBT; nie użyto B2.2 ani erase-all.

| Profil | USB FLASH | Slot / adres | SHA-256 BIN = readback | BOOT/READY/WWW | Fizyczne VU/Spectrum/audio info |
|---|---|---|---|---|---|
| DIN0 | PASS | APP0 / `0x10000` | `f345604ea9b37bf7893b0669f13e144e7a27588cb87720dfdda7bf728387fde4` | PASS | PENDING |
| S0 | PASS | APP1 / `0x1F0000` | `bf77ef36f622c0628391d3c1b06d4a122133d9534f030f059103be85c1223fde` | PASS | PENDING |
| M0 | PASS | APP0 / `0x10000` | `2c3ebda05f788c29c6b62115763f4992fe44386d14f8307b71805a16a43a94aa` | PASS | PENDING |
| L0 | PASS | APP0 / `0x10000` | `64315994f13f00c9e4fd0de0f1f5df56d4e4c2b012a0f4bfd181f79d060ba6cf` | PASS | PENDING |

Na wszystkich czterech profilach dwa odczyty potwierdziły stabilny `bootId`,
`ready:true`, APP VALID i WWW `READY/verified`; `/voxone.html` zwraca HTTP 200.
Krótki zdalny test RADIO pokazał dekodowane PCM i parametry MP3, a po STOP
zerowe liczniki PCM, sample rate i bitrate. Wizualny zakres wskaźników,
Spectrum, koszt CPU/RAM, MUTE/LINE, inne kodeki/źródła i odsłuch wymagają HIL.
Prywatny raport, logi, backupy i readback:
`/home/piotrek/voxone-hil/VOXONE-VU-SPECTRUM-AUDIO-INFO-DEPLOY-20261128/`.

## DIN0 PHYSICAL HIL FIX — kontrolowany USB flash 2026-11-27

Wgrano wyłącznie DIN0 APP do aktywnego `app0` (`0x10000`), po sprawdzeniu
by-id/MAC, ESP32-S3 Zero 4 MiB, integralnej tablicy partycji i stanu VALID.
Świeży pełny backup oraz poprzedni APP mają identyczne SHA na bridge i DEV-VM;
NVS/SPIFFS były integralne. `verify_flash` i niezależny bajtowy readback
potwierdziły SHA nowego BIN
`926bd5db08c435e49606683817d2c5e04351933caf6292557150aaa9240ead73`.
Nie zapisano NVS, SPIFFS, OTA Data, APP1 ani VoxOneBT. BOOT/READY: PASS,
`app0 VALID`, WWW `READY/verified`, `input=buttons3`, stabilny `bootId`.
**FLASH PASS; PHYSICAL HIL trzech napraw PASS według obserwacji właściciela.**
3×SW reguluje głośność −/+ w PLAYER i nawiguje w MENU; MENU i karuzela
Źródeł mają poprawny obraz i licznik x/y; Micro Hi-Fi scroll zachowuje
pauzę początkową, przewijanie i pauzę końcową. Wcześniejsze obserwacje
PLAYER OLED, braku migotania, POWER, SW3 PLAY/STOP, powitania i pożegnania
pozostają potwierdzone. Pozostałe próby wymienione w [D075](TODO.md#d075)
i [D080](TODO.md#d080) są otwarte. Prywatny raport z samej sesji flash i dowody:
`/home/piotrek/voxone-hil/VOXONE-DIN0-PHYSICAL-HIL-FLASH-20261127/`.

## INPUT CORE CLEANUP — kontrolowany USB flash 2026-11-27

Użyto czterech uprzednio zweryfikowanych BIN APP z pakietu INPUT CORE.
Na DIN0/S0/M0/L0 potwierdzono by-id, ROM MAC, MCU, rozmiar Flash, aktywny
slot VALID, tablicę partycji z MD5, NVS/SPIFFS i poprzedni APP; świeże pełne
backupy mają identyczne SHA na bridge i DEV-VM. Zapisano wyłącznie aktywny
slot APP, wykonano `verify_flash` i niezależny readback o SHA równym BIN.
Po zapisie dwukrotny odczyt potwierdził stabilny bootId, `ready=true`,
APP VALID i WWW `verified`. Nie zapisano SPIFFS, NVS, OTA Data ani VoxOneBT.
Pierwsza sesja DIN0 została zablokowana po dwóch rozłączeniach USB przy
backupie, bez zapisu. Po zakończeniu prac przy 3×SW/POWER/OLED port DIN0
był stabilny i wolny; nowy pełny backup oraz pojedynczy zapis APP0,
`verify_flash`, readback i BOOT/READY przeszły. Zapisane `input=buttons3`
jest właściwe dla bieżącego testowego stanowiska; domyślny wariant
`input=none` pozostaje do osobnego fizycznego potwierdzenia.

| Profil | USB FLASH | Slot / adres | SHA-256 readback nowego BIN | BOOT/READY | Input | PHYSICAL HIL |
|---|---|---|---|---|---|---|
| DIN0 | PASS po osobnej sesji | APP0 / `0x10000` | `910a7f4845005d6ce6065281fc15951aa349d4b8c3f5fa70553df20ff38c310f` | PASS | `buttons3` | PENDING |
| S0 | PASS | APP1 / `0x1F0000` | `f1effd5dca2f20ab07a23bb01d873699156a1294de3e588b5f435d35984cd1ba` | PASS | `ec11` | PENDING |
| M0 | PASS | APP0 / `0x10000` | `d114412b62568c96fe8c803a13a9fb17fc61db366cbf578bd62f494bd2339080` | PASS | `ec11` | PENDING |
| L0 | PASS | APP0 / `0x10000` | `5008fb499dee45e989ca1764a7481b3bf8e39e18339851cc27ee89b792ee1f98` | PASS | `ec11` | PENDING |

DIN0 physical HIL zgłoszony przez użytkownika po tym flashu: PLAYER OLED,
POWER, SW3 PLAY/STOP, powitanie, pożegnanie i brak migotania PASS. SW1/SW2
zmieniały stacje zamiast głośności; MENU i Źródła były czarne; przewijanie
nie zachowywało cyklu z WWW. Kandydat poprawki software ma pełny
`tools/verify.ps1: RESULT: PASS` i APP SHA
`926bd5db08c435e49606683817d2c5e04351933caf6292557150aaa9240ead73`.
W chwili raportu INPUT CORE nie był jeszcze flashowany; późniejszy flash
i fizyczny PASS trzech napraw opisano w sekcji DIN0 PHYSICAL HIL FIX powyżej.

Prywatne dowody, pełne backupy, logi i raport:
`/home/piotrek/voxone-hil/VOXONE-INPUT-CORE-FLASH-20261127/` oraz
`/home/piotrek/voxone-hil/VOXONE-DIN0-INPUT-CORE-FLASH-20261127/`.
Zakres krótkiego HIL obejmował boot, READY, WWW i odczyt wejścia; lokalne
gesty, audio, VU i Spectrum pozostają do obserwacji fizycznej.

## Ekrany systemowe czterech profili — 2026-11-27

Wspólny CORE, cztery buildy i pełny `tools/verify.ps1` mają `RESULT: PASS`
(211 testów natywnych, ASan/UBSan, headless WWW, HIL diagnostics i pełne
obrazy). Kontrolowany USB flash S0 → DIN0 → M0 → L0 dotyczył wyłącznie
aktywnych partycji APP; nie użyto B2.2 ani `erase-all`. Dla każdego MCU
sprawdzono by-id/alias, ROM MAC, rozmiar Flash, SHA obrazu, świeży pełny
backup na bridge i DEV-VM, tablicę partycji, NVS/SPIFFS, stan VALID, kopie
APP/OTA Data, `verify_flash` i readback. Wszystkie cztery bootują jako READY,
APP VALID i WWW `verified`. Raport i prywatne dowody:
`/home/piotrek/voxone-hil/VOXONE-SYSTEM-SCREENS-20261127/`.

| Profil | BIN i readback SHA-256 | USB FLASH | BOOT/READY | PHYSICAL HIL |
|---|---|---|---|---|
| DIN0 | `e63f0e494b574d9f3fa83a47fac5ec5b387bacb7759d2d475f91b39792270f81` | PASS, APP0 | PASS, APP0 VALID | PENDING |
| S0 | `f1ee3b760a3ba315f0b38bd2d4446e62aa69c4ee8f4943dd03d4e4d97a722ad2` | PASS, APP1 | PASS, APP1 VALID | PENDING |
| M0 | `767757d9d60779b1ccb92973f9fc59540275dd3a372c773846afd1fcb293bdae` | PASS, APP0 | PASS, APP0 VALID | PENDING |
| L0 | `a4050f2752477d6503c6f04c944d9d027258bf81e7259f179dfbd2697f79fe38` | PASS, APP0 | PASS, APP0 VALID | PENDING |

Zdalny odczyt READY/WWW nie potwierdza wyglądu ekranów, lokalnych wejść
ani odsłuchu. Wymagane próby są w [D078](TODO.md#d078).

## Poprzedni wspólny cykl — 2026-11-26

Kandydat `VOXONE-1.1.0-4P-42b7926b-b3172ebb4c04` pochodzi z jednego
checkpointu `42b7926b5fc76b419a5b23d04583db77d3250c98` **dirty**,
obejmującego także niezatwierdzone zmiany robocze. Cztery buildy oraz pełny
`tools/verify.ps1` mają `RESULT: PASS`. Manifest, BIN-y i raport są w prywatnym
`/home/piotrek/voxone-hil/VOXONE-FOUR-PROFILE-20261126/`. Wszystkie cztery
obrazy MAIN wgrano kolejno S0 → DIN0 → M0 → L0 przez USB 2026-11-26,
wyłącznie do aktywnej partycji aplikacji. Dowody preflight, backupów,
`verify_flash`, readbacku i zdalnego HIL są w prywatnym
`/home/piotrek/voxone-hil/VOXONE-FOUR-PROFILE-DEPLOY-20261126/`.

| Profil | SHA-256 BIN wtedy działającego — readback 2026-11-26 | Slot / bootId | Poprzedni potwierdzony obraz | HIL tego BIN |
|---|---|---|---|---|
| DIN0 | `c4efd32e308f4cdf9d5fdd69e06bc3cea3f42d7efc29ced8687635a456c10997` | APP0 VALID / `29fc61ae` | 2026-11-18: historyczny odczyt całych 4 MiB po zapisie; bez ustalonego SHA samego BIN. | Zdalny boot/WWW/BT/źródła PASS; RADIO PCM BLOCKED przez 0 stacji; fizyczny PENDING. |
| S0 | `a7caaf496311805980ac50ffdf3b562fdf943c16b8721d592a004a38bcb79b82` | APP1 VALID / `d35fde4a` | 2026-11-26: `b7ef56f07386f579885f8789c687c5b97c943ffcc2c6ff01fe7b0b2eff964001`. | Zdalny boot/WWW/RADIO PCM/STOP/BT/źródła PASS; fizyczny scroll/VU PENDING. |
| M0 | `c45b3b177737d8e59d8cabeae40ec3cd09b3453ce07ab550d6622dbae7c60f57` | APP0 VALID / `db621d86` | 2026-11-26: `cff5dc66a4ae02d382d6c35ca3687292cece6d992f630a28ff596d5ed94b8621`. | Zdalny boot/WWW/RADIO PCM/STOP/BT/źródła PASS; fizyczny nowego BIN PENDING. |
| L0 | `a3265b5dc4e501be517ddf032b6930afe795bcaa80c96082446f5cd95a618da6` | APP0 VALID / `dcbcd74c` | Data i SHA poprzedniego działającego BIN nieustalone z wcześniejszych dowodów; świeży backup obecnego stanu wykonano przed zapisem. | Zdalny boot/WWW/RADIO PCM/STOP/BT/źródła PASS; fizyczny nowego BIN PENDING. |

Readback potwierdził dokładny SHA tamtego BIN w aktywnym slocie każdego MCU;
`/api/ready` potwierdziło jego uruchomienie i stan VALID. Testy zdalne nie
potwierdzają wyglądu ani odsłuchu. Nie użyto adaptera B2.2 ani automatycznego
retry lub rollbacku. Każda kolejna zmiana CORE rozpoczyna nowy cykl czterech
buildów i HIL; tamten kandydat nie został wspólnie zatwierdzony fizycznie.
[Otwarte zadanie D078](TODO.md#d078).
