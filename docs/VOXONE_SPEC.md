# VoxOne — specyfikacja kanoniczna

**Status:** kanoniczna specyfikacja bieżącego wydania; HIL pozostaje osobną kwalifikacją implementacji na konkretnym obrazie i profilu.  
**Zakres:** DIN0, S0, M0, L0, wspólny CORE i zewnętrzny VoxOneBT.  
**Zasada:** katalog w sekcji 14 definiuje docelowe zachowanie. Kod opisuje wyłącznie stan implementacji; HIL wymaga testu konkretnego obrazu i profilu.

**Granica bieżącego wydania:** W5500 Ethernet, pilot IR oraz DSPmini/ADAU1701 są wycofane z celów rozwojowych i kryteriów odbioru tego wydania. Nie deklaruje to ich usunięcia z istniejącego firmware ani zmian w sprzęcie. Zachowane historyczne ID wymagań/testów IR nie są aktywnymi kryteriami wydania; negatywne testy niewystawiania wycofanych capability pozostają aktywne. Działające tory audio i ich zatwierdzone zasady pozostają w zakresie.

## 1. Reguły nadrzędne i rozstrzygnięcia właściciela

W danej chwili aktywne jest jedno `SourceId` i jeden tor audio. Sam wybór źródła, rozruch i wybudzenie nie oznaczają PLAY. Ustawienia zatwierdzone pozostają trwałe; draft lokalnej edycji, bieżące metadane, timery i kolejki są stanem runtime. Szczegółowe reguły źródła mają pierwszeństwo przed uogólnieniem transportu, a bezpieczeństwo OTA i zapisu trwałego przed zwykłą nawigacją UI.

| Decyzja | Docelowe zachowanie | Wymagania |
|---|---|---|
| O1-A | MAIN, podmenu, edytory, SAVE_CONFIRM, SOURCE, DLNA i SD używają `menuSeconds` (0–120 s, domyślnie 10 s; 0 wyłącza timeout). Lista stacji i transport BT mają własne timery. Timeout wraca do PLAYER bez PLAY i bez utraty zatwierdzonych ustawień. | UI-003/004/020 |
| O2-A | W standby dozwolone są odczyt statusu i autoryzowane WAKE. Inne polecenia sterujące są odrzucane i nigdy nie trafiają do kolejki po WAKE. | PWR-003/007 |
| O3-A | POWER podczas krytycznej fazy OTA jest odrzucane z informacją „Trwa aktualizacja”, bez kolejki. Po OTA nie następuje samoczynne standby. | PWR-008 |
| O4-A | DLNA bez wybranego utworu: PLAY/NEXT/PREV nie uruchamiają audio; komunikat „Wybierz utwór”. | DLNA-002/010/013/016 |
| O5-A | Nieprawidłowa konfiguracja lub źródło bez capability profilu: WEB/STOP i błąd konfiguracji. Poprawne źródło tylko chwilowo niedostępne pozostaje wybrane, bez PLAY. | SRC-005/005-A/005-B/007 |
| O6 | WEB bez stacji: NEXT/PREV są no-op; PREV na pierwszej pozycji nie zawija. | WEB-017/019 |
| O7-A | Błąd przełączenia NORMAL/LINE: bezpieczna próba przywrócenia poprzedniego trybu; gdy nie można potwierdzić poprawnego działania, wyjście pozostaje wyciszone i zgłaszany jest błąd. Bez trzasku, skoku głośności i samoczynnego PLAY. | LINE-002 |
| O8-A | W DLNA `REPEAT_ONE` NEXT z ostatniego pliku wybiera pierwszy, a PREV z pierwszego wybiera ostatni; po wyborze nowy plik powtarza się po naturalnym EOF. Na niepełnej liście obowiązuje zakaz zawijania z `DLNA-040`. | DLNA-013/017/040 |
| O9-A | W DLNA STOP z wybranym plikiem NEXT/PREV przesuwają wybór bez PLAY i zawijają na końcach kompletnej, wiarygodnej listy. Bez wybranego pliku obowiązuje O4-A. Na niepełnej liście obowiązuje `DLNA-040`. | DLNA-016/040 |
| LINE-A | Istniejący parametr WWW „Max głośność” jest jednym trwałym ustawieniem: w NORMAL ogranicza regulowaną głośność, a w LINE OUT wyznacza stały poziom wyjścia. Bez osobnego ustawienia i rekordu NVS dla LINE OUT. | VOL-003, LINE-001/002 |
| RESET-A | Pełny factory reset VoxOne czyści również bondy w VoxOneBT. Sukces kasowania parowań wymaga potwierdzenia modułu; brak potwierdzenia oznacza błąd lub stan niepotwierdzony, nie sukces. | BTRX-028/031/034 |
| BOOT-A | Zdalne PLAY przed READY oraz w Recovery jest odrzucane, bez kolejki i bez wykonania po starcie. Nowe PLAY po READY podlega zwykłym regułom źródła i autoryzacji. | SRC-006, PWR-003/007 |
| PERSIST-A | Po pełnym restarcie nie przywracać ostatnio wybranego utworu ani jego pozycji. Trwała konfiguracja, playlisty i skonfigurowane źródło startowe pozostają zachowane; bez automatycznego PLAY. | CORE-001, SRC-002/005/006, PWR-002, WEB-001, DLNA-001/002/039, SD-001 |
| NAS-A | Po przerwaniu odtwarzania wskutek utraty NAS i ponownym wykryciu serwera nie uruchamiać muzyki samoczynnie. Nowe świadome PLAY wybranego pliku zaczyna go od początku; zwykły powrót do DLNA po zmianie źródła bez awarii nadal podlega `DLNA-006`. | CORE-001, DLNA-003/006/012/033 |
| META-A | Końcowy błąd odtwarzania aktywnego źródła czyści pola bieżących metadanych i parametrów audio, zachowuje osobną informację o wybranym materiale i pokazuje błąd. Przejściowy retry tej samej stacji WEB zachowuje ostatnie wiarygodne metadane według P6-A/`WEB-027`. | CORE-001, WEB-027/034, DLNA-003/012/036, SD-005 |
| P1-A | Źródło opuszczone w rzeczywistym, potwierdzonym PAUSE pozostaje w PAUSE po powrocie w tej samej sesji i czeka na świadome PLAY. Powrót ze źródła opuszczonego w PLAY oraz pełny restart zachowują dotychczasowe zasady. | CORE-001, SRC-002, DLNA-006/011, SD-005, PWR-002 |
| P2-A | Wybór stacji WEB podczas aktywności innego źródła aktualizuje wybór bieżącej sesji WEB; nie przełącza `SourceId`, nie wysyła PLAY i nie przerywa bieżącego audio. Późniejszy świadomy powrót do WEB podlega dotychczasowej intencji z `SRC-002`. | CORE-001, SRC-001/002, WEB-001/003/005 |
| P3-A | Nierozpoznany błąd odtwarzania WEB początkowo podlega kontrolowanemu retry 2/5/10/30/60 s, potem co 60 s; STOP albo rozpoznanie błędu trwałego kończy ten tryb. | WEB-008/008-A/009/011/014/015/016 |
| P4-A | Pełna nazwa kodeka jest prezentowana, jeśli mieści się w polu; w przeciwnym razie użyć istniejącego przewijania albo skrócenia odpowiedniego do geometrii wyświetlacza. Nie tworzyć nowego silnika przewijania; pełna wartość pozostaje w modelu danych. | CORE-001, WEB-029/032, UI-016/017 |
| P5-A | Świadome PLAY podczas oczekiwania na retry WEB wyzwala natychmiastową pojedynczą próbę, bez resetu aktualnego etapu harmonogramu 2/5/10/30/60 s; historia resetuje się dopiero po 30 s stabilnego audio. Obowiązują wcześniejsze ograniczenia `Retry-After` i izolacja prób. | WEB-008-A/011/014/015/016 |
| P6-A | Podczas przejściowego retry tej samej stacji WEB zachować ostatnie wiarygodne metadane; po trwałym błędzie wyczyścić pola bieżącego audio, zachowując wybór stacji i komunikat błędu. Zmiana stacji oraz STOP stosują wcześniejsze reguły czyszczenia. | META-A, CORE-001, WEB-009/023/025/027/034 |
| P7-A | NEXT/PREV podczas łączenia lub buforowania WEB anulują poprzednią próbę i wybierają sąsiednią stację; przy zachowanej intencji PLAY nowa stacja rozpoczyna łączenie. Nie dopuszczać do równoległych strumieni ani zmieniać polityki końców listy. | CORE-001, WEB-005/006/017/023/025, WEB-008-A |
| P8-A | Ponowny wybór już zaznaczonej stacji WEB w STOP nie uruchamia audio. Gdy stacja rzeczywiście gra, jej ponowne zatwierdzenie na ekranie wyboru wyłącznie zamyka ten ekran i wraca do PLAYER, bez restartu strumienia, HTTP, buforów, metadanych lub przerwania audio. | WEB-003/020 |
| P9-A | Usunięcie ostatniej grającej stacji WEB zatrzymuje audio, czyści aktywny wybór i pola bieżącego audio, pokazuje „Brak stacji” i pozostawia `SourceId=WEB`. | CORE-001, SRC-002, WEB-001/004/018/019 |
| P10-A | Na granicy obiegów `SHUFFLE_FOLDER_REPEAT` pierwszy utwór nowego obiegu różni się od ostatniego poprzedniego, jeśli nowy, wiarygodny obieg ma co najmniej dwa utwory. Przy jednym utworze ponowne odtworzenie jest dozwolone. | DLNA-004-C/008/014/027 |
| P11-A | Zmiana zawartości katalogu NAS nie resetuje bieżącego obiegu shuffle: zachować jego stan dla nadal istniejących plików, nowo dodane dopuścić od następnego obiegu, a pliki wiarygodnie potwierdzone jako usunięte pominąć. Sama zmiana zawartości nie uruchamia nowego obiegu. | DLNA-008/014/015/019/021/024/026/027 |
| P12-A | Plik wybrany w shuffle, którego odtwarzanie nie wystartowało, nie jest zaliczany jako odtworzony. Pokazać błąd i czekać na świadome działanie użytkownika, bez automatycznego pominięcia pliku lub retry. | DLNA-005/008/012/014/021 |
| P13-A | Po błędzie odczytu pliku lub karty SD i odzyskaniu dostępności świadome PLAY ponawia nadal wybrany, wiarygodnie rozpoznany plik od początku. Bez samoczynnego PLAY i bez pomijania plików; gdy plik nadal jest niedostępny, pokazać błąd. | SD-001/002/005/006/007/008, PWR-001/002 |
| P14-A | Gdy zapisana wartość startowa LAST lub FIXED przekracza bieżące „Max głośność”, ograniczyć tylko poziom faktycznie zastosowany na wyjściu, bez nadpisywania zapisanej nastawy. Jeden parametr „Max głośność” nadal ogranicza NORMAL i wyznacza stały poziom LINE OUT. | VOL-001/002/003, LINE-001, MUTE-001/002 |
| P15-A | Nieprawidłowa zapisana wartość startowa głośności daje bezpieczne 0%, błąd konfiguracji i brak automatycznego odtwarzania. Nie przyjmować poprawności całej konfiguracji NVS bez potwierdzenia jej integralności. | VOL-002/003, SRC-006, PWR-001/002, MUTE-003/004 |
| P16-A | Podczas aktywnej aktualizacji lub krytycznego zapisu ekran postępu nie podlega zwykłemu timeoutowi MENU; pokazuje rzeczywisty stan operacji do jej zakończenia albo przejścia do właściwego stanu wyniku/błędu. Timeout nie przerywa operacji ani nie deklaruje sukcesu. | UI-003/004/020-B, PWR-008, OTA, backup/restore |
| P17-A | Samo otwarcie ekranu aktualizacji, bez aktywnego uploadu i zapisu, nie blokuje POWER: zwykłe żądanie może przełączyć VoxOne w standby. Po rozpoczęciu operacji obowiązują wcześniejsze blokady OTA właściwe dla jej fazy; nie osłabiać autoryzacji. | PWR-001/002/003/007/008, O3-A, SECURITY |
| P18-A | Podczas prawidłowego, nieprzerwanego odtwarzania WEB zachować ostatnie wiarygodne metadane do nadejścia nowych danych, STOP, zmiany stacji lub błędu końcowego. Nie wprowadzać dodatkowego timera wygaszania. | META-A, CORE-001, WEB-021/022/023/027/034 |
| P19-A | NEXT/PREV w RETRYING anulują retry starej stacji i przechodzą do sąsiedniej według istniejących granic listy; przy intencji PLAY nowa stacja rozpoczyna łączenie. Po błędzie trwałym NEXT/PREV zmieniają tylko wybór i czekają na świadome PLAY. Bez równoległych strumieni i spóźnionych callbacków starej stacji. | CORE-001, WEB-005/006/008/008-A/009/010/017/023/025 |
| P20-A | Ponowne zatwierdzenie tej samej stacji w ERROR/RETRYING zamyka ekran wyboru i wraca do PLAYER; nie wysyła PLAY, nie resetuje retry ani nie restartuje strumienia. Ręczne PLAY jest odrębną akcją według P5-A. | WEB-014/020/027, P5-A/P8-A |
| P21-A | Zwykłe opuszczenie DLNA zachowuje niedokończony cykl SHUFFLE w RAM; powrót w tej samej sesji kontynuuje go bez automatycznego powtórzenia wykorzystanych utworów. Świadomy wybór innego katalogu odtwarzania rozpoczyna nowy cykl. Restart MCU nie przywraca historii SHUFFLE. | SRC-002, DLNA-005/006/008/021/024/027/042, P1-A/P11-A/P12-A |
| P22-A | Ręczny wybór innego utworu w tym samym katalogu DLNA SHUFFLE zachowuje bieżący obieg i historię. Wybrany utwór liczy się jako wykorzystany dopiero po skutecznym starcie; pozostałe nie powtarzają się automatycznie w tym obiegu. Zachować reguły NEXT/PREV, błędu startu, zmiany katalogu i granicy obiegów. | DLNA-005/008/012/014/015/019/021/027, P10-A/P11-A/P12-A/P21-A |
| P23-A | Po błędzie odtwarzania DLNA świadome PLAY ponawia nadal wybrany plik od początku. Ponowny błąd oznacza komunikat i oczekiwanie na działanie użytkownika, bez automatycznego retry lub pominięcia pliku. | DLNA-003/012/029/033, CORE-001, META-A |
| P24-A | Zmiana zawartości katalogu SD nie rozpoczyna nowego obiegu SHUFFLE: usunięte pliki pominąć, nowe dopuścić od następnego obiegu. Wyjęcie karty zatrzymuje odtwarzanie, a ponowne włożenie nie uruchamia muzyki. | SD-002/003/006/007/008, SRC-006, PWR-001 |
| NAV-UI-A | Ekrany nawigacyjne używają wspólnego układu: mały wyśrodkowany nagłówek u góry, duża główna informacja pośrodku, małe wyśrodkowane informacje pomocnicze na dole i opcjonalny wskaźnik po prawej. Szczegóły VOL, WEB, BT, SD, DLNA i MENU określa `UI-021`; PLAYER i SSD1322 LIVE v5 pozostają bez zmian. | UI-017/019/020/021, WEB-020, CTRL-015, META-A |
| SCOPE-A | W5500 Ethernet, pilot IR i DSPmini/ADAU1701 nie należą do bieżącego zakresu wydania; nie planować ich wdrożenia ani kwalifikacji jako funkcji użytkowych w tej wersji. Ich ślady w obecnym kodzie i konfiguracji wymagają osobnego audytu, a ich przyszły powrót nowej decyzji właściciela. | CAP-001, CTRL-012/014 (historyczne), CORE-001 |

Jedno istniejące ustawienie „Max głośność” ma znaczenie zależne od trybu: limit w NORMAL, stały poziom wyjścia w LINE OUT. Regulacja użytkowa w LINE OUT pozostaje zablokowana. MUTE, ochrona anti-pop, AVRCP oraz obecna konfiguracja WWW zachowują dotychczasowe zasady.

Powyższe decyzje rozstrzygają wcześniejsze oznaczenia otwartości w tych zakresach. Pozostałe oznaczenia `Q-*` dotyczą szczegółów technicznych lub odrębnych decyzji i nie stanowią alternatywnej polityki wobec tabeli.

## 2. Stan implementacji i granica dowodu

UI-019 i UI-020-B: **IMPLEMENTED / SOFTWARE PASS według raportu implementacji z 2026-12-01 / HIL PENDING**. Wspólny `UnifiedCarouselRenderer` prezentuje menu i stacje; `menuSeconds` jest zapisany w NVS v2 i kopii VXCF v3, z migracją starszych formatów. Raport `VOXONE_UI019_UI020_IMPLEMENTATION_REPORT.md` podaje 212/212 native i `verify.ps1: RESULT: PASS`. To status zakresu software, bez przenoszenia PASS na wszystkie katalogowe testy `T-UI-019-A…H` i `T-UI-020-A…H`, które mają miejscami inne znaczenie w raporcie. D084 w `docs/TODO.md` zachowuje HIL PENDING. Nowe scenariusze P16-A/P17-A nie mają w tym raporcie potwierdzonego wykonania.

## 3. Audyt zgodności bieżącego kodu z normą

Weryfikacja statyczna dotyczy lokalnego checkoutu wraz z niezacommitowanymi i nieśledzonymi plikami. Poniższe pozycje są **rozbieżnościami kodu lub brakami dowodu**, a nie sprzecznymi wymaganiami produktu. Nie wolno zamykać ich samą redakcją specyfikacji.

| Grupa | Stan względem normy | Podstawa w bieżącym kodzie i kryterium domknięcia |
|---|---|---|
| C04 | Rozbieżność kodu: żądanie HA może przejąć źródło. | `commandhandler.cpp` przekazuje `ha_play`, `player.cpp` i `source_manager_state.h` aktywują HA; wymaga blokady poza aktywnym HA i odrzucenia starego żądania po zmianie źródła. |
| C05 | Rozbieżność kodu: legacy `return_to_previous` może przywrócić poprzednie źródło. | `source_media_request.h` przyjmuje flagę, `player.cpp` ją zachowuje po EOF; dla HA musi mieć zerowy efekt wyboru źródła. D028 w TODO opisuje starsze zachowanie i pozostaje rozbieżnością rejestru prac. |
| C06 | Rozbieżność kodu: po zwykłym restarcie WEB może odzyskać `lastStation` jako aktywny wybór. | `config.cpp` odtwarza i może wymusić stację 1, `ui_state.cpp` używa tego wyboru; trzeba oddzielić historię od bieżącego wyboru sesji. |
| C07 | Rozbieżność kodu: LONG zamyka SOURCE/DLNA/SD. | `ui_input.cpp` zachowuje tę ścieżkę; `CTRL-010` wymaga no-op. D026 w TODO zawiera starsze oczekiwanie HIL. Dedykowany POWER jest odrębny. |
| C08 | Decyzja O1-A zamyka dawną niejednoznaczność zakresu; implementacja timera wymaga odbioru dla wszystkich widoków. | `ui_state.cpp` mapuje MENU na `menuSeconds`; SOURCE/DLNA/SD działają jako MENU. `T-UI-020-I/J` sprawdzają zakres i dirty draft. HIL nadal PENDING. |
| C09 | Rozbieżność kodu: wycofane z tego wydania W5500/IR mogą być oferowane przez flagi capability. | `source_manager.cpp`, `netserver.cpp`, `runtime_hardware_web.cpp`; `CAP-001` wymaga ukrycia i odmowy aktywacji W5500/IR w bieżącym zakresie. Ten opis nie twierdzi, że funkcje usunięto z firmware. |
| C10 | Rozbieżność kodu: brak jawnego BT STOP w dispatcherze. | `bt_transport.h` ma Previous/Next/Toggle, `source_manager.cpp` wysyła Play/Pause; `BTRX-002` wymaga AVRCP STOP i udokumentowanego fallback PAUSE. Wymaga zgodnego firmware VoxOneBT i HIL telefonu. |
| C11 | Rozbieżność kodu i niepełny dowód sprzętowy: wake może wznowić WEB, zamiast wrócić do startowego źródła w STOP. | `power_manager.cpp` wywołuje wake, `player.cpp::resumeAfterShutdown()` może wysłać `PR_RADIO_RESUME`; trzeba usunąć odziedziczoną intencję PLAY i potwierdzić wyłączenie DAC/AMP/BT na sprzęcie. |
| C12 | Rozbieżność kodu: lokalny draft może nadpisać nowszą zmianę WWW tego samego pola. | `ui_menu.cpp` przechowuje pełny draft, a ścieżki `config.cpp`/`commandhandler.cpp` nie pokazują unieważnienia per pole; wymaga atomowej reguły konfliktu i testu równoczesnej edycji. |

C01–C03 były sprzecznościami opisów/statusów oraz mylącego mapowania ID testów. Definicje katalogowe są jedynymi definicjami ID, a status UI-019/UI-020-B jest spójny. C08 jest rozstrzygnięte normatywnie przez O1-A; pełny odbiór działania kodu pozostaje otwarty. C04–C07 i C09–C12 nadal wymagają pracy w kodzie, testów lub HIL. Stan implementacji decyzji właściciela, w tym P1-A–P24-A, NAV-UI-A i SCOPE-A, wymaga osobnej weryfikacji; samo ujednolicenie normy nie jest dowodem działania kodu. Zakres wykonawczy wcześniejszych decyzji zapisano w D085 `docs/TODO.md`; ten dokument nie zmienia rejestru prac.

## 4. Zadania weryfikacyjne po zamknięciu decyzji właściciela

Decyzje O8-A i O9-A zamykają granice `REPEAT_ONE` oraz STOP na kompletnej liście DLNA. LINE-A rozstrzyga wspólne ustawienie i usuwa pytanie o osobny zakres poziomu LINE; fizyczne odwzorowanie istniejącej skali na tor LINE wymaga pomiaru, bez tworzenia nowej nastawy. RESET-A i BOOT-A zamykają odpowiednio zakres kasowania bondów przy pełnym factory reset oraz los zdalnego PLAY przed READY i w Recovery. PERSIST-A, NAS-A i META-A zamykają utrwalanie bieżącego utworu po pełnym restarcie, nowy start po awarii NAS i prezentację końcowego błędu odtwarzania. P1-A, P2-A i P3-A zamykają odpowiednio powrót ze źródła opuszczonego w PAUSE, wybór stacji nieaktywnego WEB i wstępną politykę retry nierozpoznanego błędu WEB. P4-A rozstrzyga prezentację kodeka, P5-A zachowanie etapu retry po ręcznym PLAY, a P6-A zachowanie metadanych podczas przejściowego retry tej samej stacji WEB i czyszczenie po błędzie trwałym. P7-A rozstrzyga NEXT/PREV w CONNECTING/BUFFERING, P8-A ponowny wybór stacji w STOP i zatwierdzenie grającej stacji na ekranie wyboru, a P9-A usunięcie ostatniej grającej stacji. P10-A rozstrzyga granicę dwóch obiegów shuffle, P11-A zmiany zawartości katalogu podczas obiegu, a P12-A rozliczenie pliku, którego odtwarzanie nie wystartowało. P13-A zamyka ręczne wznowienie SD po odzyskaniu dostępności, P14-A zachowanie wartości LAST/FIXED ponad „Max głośność”, a P15-A bezpieczny poziom po wykryciu nieprawidłowej wartości startowej. P16-A chroni ekran postępu aktywnej aktualizacji lub krytycznego zapisu przed timeoutem MENU, a P17-A pozwala na zwykły POWER przy samym otwartym ekranie aktualizacji bez aktywnego uploadu i zapisu. P18-A zachowuje ostatnie wiarygodne metadane podczas nieprzerwanego WEB PLAY bez timera wygaszania, P19-A rozstrzyga NEXT/PREV w RETRYING i po błędzie trwałym, a P20-A ponowne zatwierdzenie tej samej stacji w ERROR/RETRYING. P21-A zachowuje niedokończony obieg DLNA SHUFFLE po zwykłym opuszczeniu źródła, rozpoczyna nowy przy świadomym wyborze innego katalogu odtwarzania i nie przywraca historii po restarcie MCU. P22-A zachowuje bieżący obieg przy ręcznym wyborze utworu w tym samym katalogu, P23-A ustala świadome PLAY po błędzie pliku DLNA, a P24-A zachowuje obieg SD przy zmianie zawartości katalogu oraz zabrania autoplay po ponownym włożeniu karty. Pozostałe oznaczenia `Q-*` są zadaniami weryfikacyjnymi lub opisem funkcji poza bieżącym zakresem; nie zastępują zatwierdzonych reguł zachowania ani nie oznaczają alternatywnej decyzji produktu.

Po zamknięciu UI-021 oznaczenia `OTWARTE` i `Q-*` w bieżącym zakresie oznaczają zadania techniczne, implementacyjne, projekt prezentacji lub pomiary HIL. Opcje nowych funkcji nie należą do zatwierdzonego wydania. P21-A zamyka pytanie o niedokończony obieg SHUFFLE po zwykłym opuszczeniu DLNA i po świadomym wyborze innego katalogu odtwarzania. Samo przeglądanie innego katalogu nie zmienia katalogu pętli (`DLNA-032/042`). WEB nie udostępnia rzeczywistego PAUSE: wspólne zdarzenie PLAY/PAUSE działa tam jako PLAY/STOP (`CTRL-006`), a jawne PAUSE nie może tworzyć fikcyjnego stanu (`CORE-001`). Dlatego dawne pytanie o NEXT/PREV w potwierdzonym WEB PAUSE jest nieaktualne. W CONNECTING/BUFFERING bezpośredni wybór innej stacji przy intencji PLAY stosuje zmianę stacji z `WEB-002` i anulowanie starej próby z P7-A/`WEB-005`; ponowne zatwierdzenie tej samej stacji tylko zamyka wybór i wraca do PLAYER, bez nowego PLAY/HTTP ani restartu. STOP, ERROR i RETRYING nadal stosują P8-A, P19-A i P20-A.

**Decyzje właściciela w bieżącym zakresie: 0 otwartych.** Ostatnią niejednoznaczność UI-021 właściciel rozstrzygnął: główny poziom DLNA ma nagłówek „DLNA”, główny poziom SD — „KARTA SD”, a po wejściu w katalog nagłówkiem jest wyśrodkowana nazwa bieżącego katalogu.

P22-A, P23-A i P24-A zamykają trzy wcześniejsze pytania produktowe: wybór pliku w tym samym katalogu DLNA SHUFFLE, świadome PLAY po błędzie pliku DLNA i zmiany zawartości katalogu SD. Nadal otwarte szczegóły timeoutów, klasyfikacji błędów, tożsamości plików po ponownym montowaniu, granic niepełnych list, pamięci i pomiarów HIL są pracą techniczną, implementacyjną lub weryfikacyjną; nie zmieniają zatwierdzonego zachowania.

Pozostałe znaczniki `Q-*` odnoszą się do zadań weryfikacyjnych: szczegółów technicznych/protokołowych, implementacji i audytu kodu, projektu UI, pomiarów HIL lub funkcji poza obecnym zakresem. Przykładowo: timeout wykrywania błędu (`Q-DLNA-LOSS-DETECTION`) wymaga pomiaru, tożsamość folderu (`Q-DLNA-PLAYBACK-FOLDER-IDENTITY`) audytu implementacji, czytelność małych ekranów (`Q-CORE-PRESENTATION-SMALL-DISPLAY`) projektu i HIL, a osobna komenda wyboru katalogu jako kolejki (`Q-DLNA-BROWSE-VS-SELECT-FOLDER`) nie jest obecnie zadeklarowaną funkcją. Nie ustanawiają innych decyzji właściciela. Zatwierdzone zasady STOP/standby, awarii NAS, niepełnej listy i błędu pliku nadal zakazują samoczynnego PLAY (`DLNA-003/011/012/031`, `SRC-006`, `PWR-001`).

SCOPE-A wycofuje W5500 Ethernet, pilot IR i DSPmini/ADAU1701 z bieżącego wydania. Dawne pytania o mapowanie kodów oraz repetycję IR nie wymagają decyzji dla tego wydania i nie są liczone jako otwarte; powrót pilota wymagałby odrębnej decyzji o zakresie. Pytania o działające źródła, POWER, wyświetlacze i audio pozostają bez zmian. Ogólne słowo „DSP” w opisie fizycznych ograniczeń głośności nie oznacza celu wdrożenia DSPmini/ADAU1701.

## 5. Warunek uznania specyfikacji za spójną

Spójność logiczną ocenia się według wymagań katalogu i zatwierdzonych decyzji, niezależnie od zgodności obecnego kodu. Rozbieżności C04–C07 i C09–C12 opisują stan implementacji i nie są sprzecznościami między wymaganiami. Zatwierdzone decyzje właściciela i testy granic pozwalają ocenić normę jako zamkniętą; HIL pozostaje osobną kwalifikacją konkretnego obrazu i profilu. Rejestr wykonawczy pozostaje `docs/TODO.md`.

## 14. Katalog pełnych wymagań i testów

Katalog definiuje 216 ID wymagań w jednej wersji referencyjnej. `CTRL-012/014` są historyczne i nie obowiązują w bieżącym wydaniu, a `AUX-001…006` są wycofane (sekcja 14.12); 208 pozostałych ID tworzy aktywny kontrakt. Zachowano **warunki zachowania, semantykę, wyjątki, trwałość i ID scenariuszy** dla identyfikowalności. Gdy punkt wymaga dopracowania technicznego lub pomiaru, tekst oznacza zadanie weryfikacyjne bez tworzenia alternatywnej polityki produktu.

**Identyfikatory:** nagłówek `UI-020` to jedno wymaganie w zatwierdzonym wariancie `UI-020-B`; `UI-004-B`, `UI-014-B` i `CTRL-016-A` są nazwami wariantów decyzji. `T-*` oznacza wyłącznie scenariusz testowy, a jego litera nie tworzy nowego wymagania. Znaczenie ID testu określa pełny opis w tym katalogu. Wiersze o tych samych nazwach w raporcie UI-019/UI-020-B opisują obszary pokrycia i nie dowodzą wykonania katalogowego scenariusza bez zgodnej asercji.

**Zasada czytania katalogu:** `HA-004/005/011/012` odzwierciedlają jedną zasadę: HA dostarcza dźwięk, VoxOne odtwarza go tylko przy wybranym źródle HA, bez pilota do HA; nowe świadome odtworzenie tego samego materiału po stronie HA daje nową sesję. Nie ma osobnej decyzji o PAUSE w VoxOne dla HA. Wszystkie inne ID mają zatwierdzoną podstawową decyzję zachowania, ale nie każdy techniczny szczegół jest uzgodniony ani zaimplementowany. W razie kolizji obowiązują szczegółowe wymagania źródła i decyzje O1–O9, LINE-A, RESET-A, BOOT-A, PERSIST-A, NAS-A, META-A, P1-A–P24-A, NAV-UI-A oraz SCOPE-A z sekcji 1; kod i opis stanu wdrożenia nie zmieniają normy.

### 14.1. CORE i dostępność funkcji — 2 wymagania

#### CORE-001 — Jednolity model zachowania wszystkich dostępnych źródeł

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki działania:** każdy profil DIN0/S0/M0/L0 i każdy dostępny w bieżącym wydaniu interfejs sterujący WWW, przyciski 3×SW, enkoder, POWER oraz autoryzowany adapter HA przekazuje zdarzenia do tej samej logiki CORE. Wyświetlacze OLED/TFT/LCD i WWW prezentują ten sam rzeczywisty stan logiczny, o ile fizyczny layout ma miejsce na dane pole. Pilot IR nie jest adapterem bieżącego wydania (SCOPE-A).

**Cel:** wszystkie dostępne źródła `WEB`, `BT RX`, `HA`, `DLNA`, `SD/Local` są obsługiwane przez **jeden wspólny model stanów CORE**, z tym samym znaczeniem zdarzeń i polami prezentacji. Jedynymi uzasadnionymi różnicami są capabilities, protokoły fizyczne oraz **jawnie zatwierdzone** zachowania źródłowe. `BT TX` pozostaje planowane, bez zatwierdzonego toru I2S i bez udawania gotowej obsługi.



**Wspólne znaczenie poleceń, gdy dane źródło ma odpowiednią capability:** `PLAY` rozpoczyna/wznawia świadomie wybrany materiał; `PAUSE` wstrzymuje, lecz **tylko gdy transport faktycznie to umożliwia**; `STOP` kończy bieżącą sesję audio, zatrzymuje oczekujące automatyczne działania i czyści pola *bieżącego* wykonawcy/tytułu/parametrów odtwarzania; `NEXT/PREV` nawigują po pozycjach właściwych dla aktywnego źródła; ponowne wybranie tego samego aktywnego **źródła** jest bezskutkowe (`SRC-003`). WEB ma PLAY/STOP bez rzeczywistego PAUSE (`CTRL-006`), więc nie może wejść w potwierdzony stan PAUSE. Podczas CONNECTING/BUFFERING WEB NEXT/PREV stosują P7-A, w RETRYING i po błędzie trwałym P19-A; bezpośredni wybór innej stacji przy łączeniu/buforowaniu stosuje `WEB-002`, a ponowne zatwierdzenie tej samej stacji w każdym stanie `WEB-020`. Usunięcie ostatniej grającej stacji stosuje P9-A, bez zmiany `SourceId`. Niemożliwa komenda nie może być pozornie potwierdzana jako wykonana (np. fałszywy PAUSE albo STOP).

**Wspólny cykl życia:** w danej chwili jeden aktywny `SourceId` i jeden tor audio (`SRC-001`); nieaktywne tory nie dekodują w tle bez upoważnienia, zasoby są zwalniane przy zmianie źródła (`SRC-002`); nieprzewidziane zdarzenia ze starej sesji nie mogą nadpisać nowej. W tej samej sesji powrót do źródła opuszczonego w potwierdzonym PAUSE pozostawia PAUSE do świadomego PLAY (P1-A), a wybór stacji nieaktywnego WEB nie zmienia aktywnego toru (P2-A). Po boot/restart/standby urządzenie **nie uruchamia samoczynnie audio** (`SRC-006`, `PWR-001`), a źródło startowe wynika z konfiguracji (`SRC-005`). Niedostępne capability ukryte (`SRC-004-C`); chwilowo niegotowe źródło może pozostawać logicznie wybrane według istniejących reguł.

**Wspólna prezentacja:** rozdzielać nazwę źródła, nazwę stacji/telefonu/wybranego pliku, wykonawcę, tytuł, wiarygodne parametry audio, `PLAY/PAUSE/STOP/Łączenie/Buforowanie/Błąd` oraz stan połączenia/gotowości. Nieznane dane są puste, bez sztucznych myślników; stale wybrane źródło nie oznacza, że ono gra. W statusie STOP, potwierdzonym PAUSE i po **końcowym błędzie odtwarzania aktywnego źródła** nie pokazywać starych pól *bieżącego odtwarzania* jako aktualnych: wyczyścić wykonawcę, tytuł, kodek, bitrate i częstotliwość próbkowania, zachowując osobne wiarygodne pole wyboru pliku/telefonu/stacji oraz widoczny błąd (META-A). Nie czyścić danych nadal grającego źródła z powodu niezależnego alarmu nieaktywnego modułu. Wyjątki szczegółowe metadanych i ich przywracania regulują `WEB-*`, `BTRX-*`, `HA-*`, `DLNA-*`; przejściowy retry tej samej stacji WEB zachowuje ostatnie wiarygodne metadane i parametry według P6-A/`WEB-027`, bez oznaczania ich jako aktualnie grających. Prawidłowo, nieprzerwanie grający WEB zachowuje ostatnie wiarygodne metadane bez dodatkowego timera wygaszania (P18-A). Pełna wartość kodeka pozostaje w modelu, nawet gdy renderer dostosowuje napis do pola (P4-A).

**Wspólna obsługa błędów:** błąd jednego źródła nie restartuje MAIN, nie przełącza bez polecenia innego źródła i nie uruchamia drugiego toru; błędy są raportowane, a transport bezpiecznie czyszczony. Po końcowym błędzie odtwarzania wyczyścić bieżące pola audio, bez usuwania osobnej informacji o wybranym materiale (META-A). **Polityka retry NIE jest wspólna bez wyjątków**: WEB ma zatwierdzone automatyczne retry, HA czeka na decyzję HA, DLNA czeka na nowe PLAY po awarii NAS, a Bluetooth ma własną politykę recovery modułu i połączenia telefonu.

**Wyjątki jawnie zachowane (bez zmiany zatwierdzeń):** w WEB wybór stacji podczas STOP nie gra, a podczas PLAY przełącza i gra (`WEB-002/003`); w DLNA świadomy wybór pliku od razu gra (`DLNA-002`), istnieją tryby pętli i shuffle; BT może grać na aktywnym źródle od razu po rozpoczęciu A2DP na telefonie (`BTRX-001`) oraz steruje transportem telefonu przez AVRCP, a brak wsparcia STOP może skutkować PAUSE; HA wymaga jawnego wyboru źródła, a potem tylko odtwarza materiał dostarczany przez HA (`HA-001/003/011`). Dla HA przyciski transportu nie sterują muzyką w HA (`HA-011`); SD ma własne reguły źródłowe.

**Wyjątki i trwałość:** zasada spójności jest stała, ale jej stosowanie **nie zmienia** istniejących reguł RAM/Flash. Stany sesji/metadane/pozycje i oczekujące komendy pozostają w RAM zgodnie z kontraktem źródeł. Po pełnym restarcie nie przywracać ostatnio wybranego utworu ani pozycji (PERSIST-A). Trwałe ustawienia i playlisty (np. źródło startowe, tryb DLNA, wybrany serwer) zapisuje się tylko według ich zatwierdzonych wymagań, bez zapisu per klatka, utwór, retry lub odrys. Nie zmieniać zatwierdzonej geometrii ekranów.



**Wyjątki:** HA nie ma lokalnego pilota (`HA-004/006/011`), a SD stosuje `SD-005/006`. Reguły ukrywania danych na bardzo małych ekranach bez utraty wspólnego znaczenia pozostają `Q-CORE-PRESENTATION-SMALL-DISPLAY`. Szczegółowe, zatwierdzone zachowanie źródła ma pierwszeństwo przed uogólnieniem CORE.

**Testy akceptacyjne:**

- **T-CORE-001-A:** ten sam typ zdarzenia z WWW, 3×SW i enkodera daje równoważny stan CORE dla profili posiadających dany adapter; wycofany IR nie jest kryterium tego scenariusza.
  - **T-CORE-001-B:** podczas przełączenia `WEB→BT→HA→DLNA` słychać co najwyżej jedno źródło i nie zostaje stary dekoder przekazujący audio.
  - **T-CORE-001-C:** PLAYER oraz WWW prezentują ten sam rzeczywisty `SourceId` i stan transportu; różnice layoutu nie zmieniają znaczenia.
  - **T-CORE-001-D:** STOP aktywnego, obsługiwanego źródła czyści bieżące pola utworu i parametry, ale zachowuje dozwolony kontekst źródła/wybranego materiału.
  - **T-CORE-001-E:** potwierdzony PAUSE nie pokazuje nieaktualnych danych odtwarzania jako aktualnie grających; reguły metadanych przy wznowieniu zgodne ze źródłem.
  - **T-CORE-001-F:** niewspierany transport nie zgłasza fałszywego PAUSE/STOP i nie wykonuje nieuzgodnionego fallbacku; oczekiwana reakcja UI tam, gdzie OTWARTE, nie jest uznawana za PASS bez zatwierdzenia.
  - **T-CORE-001-G:** restart i standby wyłączają autoplay niezależnie od poprzedniego aktywnego źródła oraz informacji o wcześniejszym PLAY.
  - **T-CORE-001-H:** błędy i opóźnione zdarzenia sesji źródła A nie przełączają źródła B ani nie wznawiają A.
  - **T-CORE-001-I:** profil bez capability SD/BT nie pokazuje nieobsługiwanego źródła w selektorach ani nie przyjmuje próby uruchomienia jako sukcesu.
  - **T-CORE-001-J:** wyjątki źródłowe nie są wygładzane: WEB STOP→wybór stacji bez PLAY, DLNA STOP→wybór pliku uruchamia, HA media request nie przejmuje źródła, aktywne BT odbiera A2DP.
  - **T-CORE-001-K:** WEB zachowuje zatwierdzone retry po awarii, HA i DLNA nie uruchamiają niedozwolonego automatycznego wznowienia; błąd BT nie restartuje MAIN.
  - **T-CORE-001-L:** zdarzenia sesji i UI nie generują nadmiernych zapisów Flash/NVS; trwałe ustawienia zachowują polityki specyficzne dla źródła.
  - **T-CORE-001-M:** końcowy błąd odtwarzania aktywnego WEB, DLNA albo SD (gdy profil je obsługuje) → widoczny błąd, puste bieżące artist/title/codec/bitrate/sample rate, zachowany osobny wybór materiału; spóźnione dane poprzedniej sesji nie wypełniają pól.
  - **T-CORE-001-N:** przejściowy retry tej samej stacji WEB zachowuje ostatnie wiarygodne parametry zgodnie z `WEB-027`; nie jest błędnie klasyfikowany jako końcowy błąd wymagający czyszczenia.
  - **T-CORE-001-O:** awaria nieaktywnego modułu BT podczas prawidłowego PLAY WEB nie czyści metadanych WEB ani nie zmienia jego transportu; META-A dotyczy błędnej sesji aktywnego źródła.
  - **T-CORE-001-P:** po powrocie do źródła opuszczonego w potwierdzonym PAUSE nie ma samoczynnego audio, a wybór stacji nieaktywnego WEB i jej retry nie przejmują aktywnego toru; odczyty WWW i PLAYER pokazują ten sam rzeczywisty `SourceId`.

#### Macierz wspólnych znaczeń (nie zastępuje wymagań źródłowych)

| Obszar | Wspólna zasada | Zatwierdzona różnica / status |
|---|---|---|
| `PLAY`, `PAUSE`, `STOP` | Jeden typ intencji i jeden stan CORE; nie fałszować niedostępnych poleceń | BT: AVRCP; DLNA: seek/pause; HA: brak sterowania muzyką HA z VoxOne; SD: wg reguł źródłowych |
| Wybór materiału | Wybór i polecenie odtwarzania to oddzielne zdarzenia logiczne | WEB STOP→wybór bez audio; DLNA wybór pliku→natychmiast PLAY; BT A2DP przy aktywnym BT |
| `NEXT/PREV` | Znaczenie kontekstowe na aktywnym źródle | WEB granice listy bez zawijania; DLNA kontekst pętli/shuffle; BT AVRCP; HA bez pilota; SD według `SD-005/006` |
| Metadane | Wspólne pola, brak zmyślonych danych, czyszczenie starych zdarzeń | Różne źródła danych i zatwierdzone metody przywracania po PAUSE |
| Błąd/recovery | Brak samowolnej zmiany `SourceId` i miksowania audio | WEB auto-retry; HA bez auto-retry; DLNA po awarii NAS do PLAY; BT recovery modułu |
| Restart/standby | Bez auto-PLAY po wybudzeniu / restarcie | Brak niezatwierdzonych wyjątków |

#### CAP-001 — Ukrywanie funkcji bez gotowego sterownika (decyzja D6-A)

**Status normy:** ZATWIERDZONE. **Stan kodu w audycie z 2026-12-01:** PARTIAL / DO DOSTOSOWANIA, TEST_PENDING.

**Warunki:** funkcja jest wspomniana w capability, konfiguracji lub layoucie, ale nie ma kompletnej ścieżki wykonawczej albo została wycofana z bieżącego zakresu. W audycie istniejących śladów kodu: W5500 L0 nie ma aktywnego backendu Ethernet; IR S0/M0/L0 nie ma odbiornika/dekodera komend. W5500 i IR są teraz także poza zakresem niezależnie od przyszłej kompletności sterownika. DSPmini/ADAU1701 również nie jest capability bieżącego wydania; brak jego opisu w katalogu nie oznacza zlecenia nowego toru DSP. Trzeba oceniać rzeczywistą implementację konkretnego profilu, nie samą nazwę rodziny.

**Wymaganie:** nie pokazywać niedostępnych ani wycofanych pozycji jako możliwości do wybrania w normalnym WWW, menu, konfiguracji urządzenia ani karuzeli. API/WS/CORE musi odrzucać próby aktywacji z czytelnym statusem, bez fałszywego `SUCCESS`, bez zmiany aktywnego źródła lub uszkodzenia konfiguracji. W5500, IR i DSPmini/ADAU1701 nie mogą być przywrócone samą zmianą flagi capability lub przejściem HIL; wymagałoby to osobnej decyzji o zakresie. Ten kontrakt nie poleca usuwać ich śladów z firmware ani nie zmienia zatwierdzonych torów audio.

**Wyjątek obowiązkowy:** źródło *zaimplementowane i pozostające w zakresie*, ale chwilowo niegotowe (np. DLNA bez serwera, SD bez karty), pozostaje widoczne i daje się świadomie wybrać z oznaczeniem niedostępności zgodnie z `SRC-004` i `UI-015`. Sam brak HIL nie jest dowodem braku sterownika; dla funkcji w zakresie widoczność ma wynikać z kompletności ścieżki wykonawczej, a status HIL jest odrębnym kryterium kwalifikacji. Funkcja wycofana pozostaje poza ofertą także po uzyskaniu backendu. Źródło aktywne wcześniej, ale pozbawione działającego backendu po zmianie firmware, wymaga bezpiecznej obsługi konfiguracji startowej, bez restartu w pętli i bez automatycznego uruchomienia innego źródła.

**Trwałość:** nie kasować zapisanej konfiguracji tylko dlatego, że funkcja jest ukryta w aktualnej wersji; walidacja przy aktywacji i migracji musi zabezpieczać NVS. Samo ukrywanie nie wykonuje zapisu do Flash.

**Testy akceptacyjne:**

- **T-CAP-001-A:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
- **T-CAP-001-B:** L0 nie proponuje W5500 Ethernetu jako aktywnego interfejsu bieżącego wydania i odrzuca próbę jego aktywacji nawet wtedy, gdy pozostały ślady konfiguracji.
- **T-CAP-001-C:** S0/M0/L0 nie prezentują pilota IR jako funkcji bieżącego wydania, nie fałszują przyjęcia komend i nie aktywują go samą flagą capability.
- **T-CAP-001-D:** DLNA bez wykrytego serwera pozostaje na liście jako chwilowo niedostępne źródło, jeśli backend DLNA istnieje.
- **T-CAP-001-E:** SD na wspieranym profilu z wyjętą kartą pozostaje widoczne, a próba wyboru respektuje `SRC-004` bez udawanego PLAY.
- **T-CAP-001-F:** bezpośrednia komenda API wywołująca ukryte źródło nie zmienia `SourceId`, nie zatrzymuje aktualnie grającego materiału i zwraca jednoznaczne odrzucenie.
- **T-CAP-001-G:** aktualizacja firmware bez danej funkcji nie kasuje innych ustawień ani nie powoduje pętli restartów przy historycznie zapisanym niedostępnym źródle startowym.
- **T-CAP-001-H:** po dodaniu kompletnego sterownika i testów profil może udostępnić funkcję pozostającą w zakresie wydania bez zmiany wspólnej semanty CORE; wynik HIL pozostaje osobno udokumentowany. Nie odblokowuje to W5500, IR ani DSPmini/ADAU1701 (SCOPE-A).
- **T-CAP-001-I:** na profilach DIN0/S0/M0/L0 konfiguracja i status nie oferują DSPmini/ADAU1701 jako aktywnego toru bieżącego wydania; próba aktywacji przez zachowany interfejs jest odrzucona bez zmiany działających torów audio, a istniejący zapis konfiguracji nie jest samoczynnie kasowany.

### 14.2. SRC — 11 wymagań

#### SRC-001 — Wyłącznie jedno aktywne źródło

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** wszystkich profili i źródeł `WEB`, `BT`, `HA`, `DLNA`, `SD/Local`, jeśli mają capability.

**Warunek:** normalne działanie urządzenia, w tym połączenia i rozłączenia urządzeń zewnętrznych.

**Zachowanie:** w dowolnym momencie istnieje nie więcej niż jeden aktywny `SourceId`; tylko ten `SourceId` może kierować audio do wspólnego wyjścia. Połączenie fizyczne (np. A2DP) nie powoduje samo w sobie zmiany aktywnego `SourceId`.

**Wyjątki:** brak zatwierdzonych. Niejawne przejęcie audio przez żądanie mediów HA jest zabronione przez `HA-001`. POWER w krytycznej fazie OTA podlega `PWR-008`; pozostałe wyjątki źródłowe są opisane przy swoich wymaganiach.

**Trwałość:** inwariant zawsze obowiązuje. Wybrane przy uruchomieniu źródło określa trwała konfiguracja (`SRC-005`); zapamiętywanie ostatniego źródła niezależnie od konfiguracji startowej nie należy do zatwierdzonego zakresu bieżącego wydania.

**Testy akceptacyjne:**

(T-SRC-001-A) aktywne WEB przełączone ręcznie na BT — nigdy nie słychać jednocześnie WEB i BT; (T-SRC-001-B) połączenie telefonu podczas WEB nie zmienia `SourceId`; (T-SRC-001-C) brak podwójnego źródła audio podczas szybkich kolejnych przełączeń.

#### SRC-002 — Opuszczenie źródła i powrót

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** ręcznej zmiany obsługiwanych źródeł A → B → A we wspólnym CORE na wszystkich profilach, w granicach ich capabilities.

**Warunek wejścia:** użytkownik wybiera inne źródło niż bieżące. Nie jest to zdarzenie fizycznego podłączenia BT ani ponowny wybór bieżącego źródła (`SRC-003`).

**Zachowanie przy opuszczaniu A:** zakończyć aktywną sesję audio A i zwolnić zasoby wykonawcze, które nie są potrzebne do utrzymania niezależnego połączenia lub konfiguracji (np. dekoder, streaming, jego bufory). A nie może w tle odtwarzać/dekodować dla przyszłego szybkiego powrotu. Zachować jedynie mały opis logiczny A: identyfikator ostatniej treści oraz ostatnią **intencję** PLAY/STOP albo potwierdzony PAUSE źródła, które rzeczywiście obsługuje PAUSE, rozróżnione od chwilowego błędu transportu. Pozycję potrzebną do wznowienia obsługiwanego PAUSE zachować w RAM zgodnie z kontraktem źródła. Nie nakazujemy zrywania niezależnego połączenia Bluetooth tylko dlatego, że BT nie jest aktywnym źródłem.

**Zachowanie przy powrocie do A:** odtworzyć zapamiętany wybór; jeśli ostatnią intencją było **PLAY**, wznowić tylko źródło z zatwierdzoną zdolnością lokalnego wznowienia (WEB jako LIVE, DLNA według `DLNA-006`); przy **STOP** pozostać bez odtwarzania. Jeśli A opuszczono w rzeczywistym, potwierdzonym **PAUSE**, wrócić do PAUSE bez uruchamiania transportu ani audio; dopiero nowe świadome PLAY może wznowić wybrany materiał według reguły źródła (P1-A). Nie udawać PAUSE, gdy źródło lub transport go nie obsługuje. BT korzysta z bieżącego, potwierdzonego stanu telefonu: przy nadal wstrzymanym telefonie powrót nie wysyła AVRCP PLAY (`BTRX-025`), a niezależne przejście telefonu do PLAY podlega `BTRX-005`. HA czeka na nowy materiał HA. Nie utrzymywać równocześnie dwóch torów audio (`SRC-001`).

**WEB Radio:** powrót do stacji przy zapamiętanej intencji PLAY oznacza **nowe połączenie z aktualnym przekazem LIVE**, a nie przechowywanie i odtwarzanie starego bufora. Nie omija to nadrzędnej dla danego stanu zasady czekania na świadome PLAY po błędzie trwałym: samo opuszczenie WEB i powrót nie uruchamia stacji wybranej nawigacyjnym NEXT/PREV po takim błędzie (P19-A, `WEB-009`). Wybór stacji WEB podczas aktywności innego źródła zmienia wyłącznie wybór bieżącej sesji WEB w RAM; nie przełącza `SourceId`, nie wysyła PLAY, nie przerywa bieżącego audio i nie zmienia zapamiętanej intencji WEB. Dopiero późniejszy świadomy powrót do WEB stosuje powyższą regułę PLAY/STOP (P2-A, `WEB-001/003`) z powyższym wyjątkiem błędu trwałego. Jeżeli w bieżącej sesji usunięto ostatnią grającą stację, P9-A/`WEB-018` czyści wybór; późniejszy powrót do WEB nie może odtworzyć usuniętej stacji z lekkiego stanu ani uruchomić jej bez nowego wyboru.

**Wyjątki / luki do osobnej decyzji:** dokładność pozycji i obsługa seek w SD/DLNA oraz BT TX, szczegóły transportowego PAUSE i sytuacji, gdy materiał już nie istnieje, wymagają odrębnego kontraktu źródła; nie zmienia to zatwierdzonego pozostania w PAUSE po powrocie. HA nie przywraca poprzedniego źródła po EOF ani przez `return_to_previous` (`HA-009`); standby i restart nie przenoszą stanu PAUSE ani intencji PLAY (`PWR-001/002`, `SRC-006`). Gdy podczas nieaktywności DLNA zostanie stwierdzona utrata i ponowne wykrycie jego serwera, NAS-A i `DLNA-003` blokują automatyczny powrót z pozycji: nowe świadome PLAY wybranego pliku zaczyna od początku. Nie wynika z tej reguły automatyczne odtwarzanie każdego źródła zewnętrznego po jego aktywacji.

**Trwałość:** lekki stan służący do powrotu jest utrzymywany **w RAM** na czas bieżącej pracy urządzenia. Po pełnym restarcie nie przywracać ostatnio wybranego utworu ani jego pozycji (PERSIST-A), nie przenosić dawnej intencji PLAY (`SRC-006`) i wybrać skonfigurowane źródło startowe (`SRC-005`). Playlista WEB, wybór serwera DLNA i inne zatwierdzone ustawienia pozostają trwałe; `WEB-001` określa brak aktywnie wybranej stacji po restarcie. Nie wprowadza zapisu Flash przy każdym przełączeniu.

**Testy akceptacyjne:**

- **T-SRC-002-A:** WEB stacja A, intencja PLAY → wybór BT → powrót do WEB → ponowny start A jako LIVE, bez dekodowania WEB w tle.
  - **T-SRC-002-B:** WEB stacja A, jawne STOP → wybór BT → powrót do WEB → nadal STOP, bez automatycznego PLAY.
  - **T-SRC-002-C:** po wyjściu z WEB nie pozostają aktywny stream i dekoder WEB; po wielokrotnym A ↔ B nie narasta zajętość pamięci z powodu niezakończonych sesji (konkretne progi pomiaru: do ustalenia w HIL).
  - **T-SRC-002-D:** fizyczne połączenie BT może pozostać ustanowione, lecz nie powoduje samodzielnej zmiany aktywnego źródła ani miksowania audio.
  - **T-SRC-002-E:** DLNA A w pozycji 02:15 → zwykłe przejście na WEB i powrót bez awarii oraz restartu stosuje `DLNA-006`; ten sam stan przerwany pełnym restartem nie przywraca wyboru A ani pozycji 02:15 (PERSIST-A).
  - **T-SRC-002-F:** potwierdzony DLNA PAUSE A w 02:15 → WEB → DLNA w tej samej sesji → DLNA pozostaje w PAUSE, bez streamu i audio; dopiero świadome PLAY wznawia A według `DLNA-011`.
  - **T-SRC-002-G:** potwierdzony SD PAUSE A → WEB → SD w tej samej sesji → SD pozostaje w PAUSE; świadome PLAY wznawia A według `SD-005`, bez zapisu pozycji do NVS.
  - **T-SRC-002-H:** WEB A w STOP → DLNA PLAY → podczas aktywnego DLNA wybór stacji WEB B → nadal `SourceId=DLNA` i nieprzerwane audio DLNA; po świadomym powrocie do WEB wybrana B pozostaje w STOP, bez PLAY.
  - **T-SRC-002-I:** WEB A w PLAY → przejście na DLNA → wybór WEB B podczas aktywnego DLNA nie uruchamia WEB i nie przerywa DLNA; dopiero świadomy powrót do WEB stosuje zachowaną intencję PLAY i uruchamia B jako LIVE (`SRC-002`), bez powrotu do A.
  - **T-SRC-002-J:** BT z potwierdzonym PAUSE → WEB → BT, gdy telefon nadal zgłasza PAUSED → pozostaje PAUSE bez automatycznego AVRCP PLAY; jeśli telefon niezależnie zaczął grać przed powrotem, pokazać jego rzeczywisty stan według `BTRX-005/025`.
  - **T-SRC-002-K:** jedyna stacja WEB A gra → usuń A → przełącz na BT i świadomie wróć do WEB → `SourceId=WEB`, brak wyboru, „Brak stacji”, brak odtworzenia A z zapamiętanej intencji lub historii.
  - **T-SRC-002-L:** DLNA w nieukończonym obiegu SHUFFLE → zwykłe przejście na WEB i powrót bez restartu/awarii NAS → wybrany plik zachowuje regułę PLAY albo PAUSE z `DLNA-006/011`, a kolejny automatyczny wybór korzysta z zachowanej w RAM historii obiegu bez powtarzania wykorzystanych utworów (P21-A).

#### SRC-003 — Ponowny wybór bieżącego źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** komenda wyboru źródła z identyfikatorem identycznym jak aktywny `SourceId`.

**Zachowanie:** operacja `no-op`: nie zmienia aktywnego `SourceId`, stanu PLAY/STOP, materiału, pozycji, połączenia, dekodera ani zawartości bieżących buforów; nie wywołuje inicjalizacji/restartu strumienia.

**Wyjątki:** wyraźne polecenia PLAY, STOP, PAUSE lub RETRY są osobnymi zdarzeniami, nie ponownym wyborem źródła.

**Trwałość:** brak zmian ustawień.

**Testy akceptacyjne:**

(T-SRC-003-A) w czasie gry WEB wielokrotny wybór WEB nie resetuje strumienia ani stacji; (T-SRC-003-B) na STOP wybór tego samego źródła nie uruchamia PLAY; (T-SRC-003-C) nie ma kolejnego uruchomienia inicjalizacji po takim wyborze.

#### SRC-004 — Wybór źródła chwilowo niedostępnego

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** użytkownik świadomie wybiera obsługiwane przez profil źródło, które w danym momencie nie może rozpocząć odtwarzania (np. brak serwera DLNA).

**Zachowanie:** zmienić aktywny `SourceId` na żądany, wyciszyć/zakończyć poprzedni tor; nie odtwarzać poprzedniego źródła w tle; udostępnić jednoznaczny stan niedostępności wybranego źródła.

**Wyjątki:** źródło bez capability jest **ukryte** zgodnie z `SRC-004-C`; awaria runtime VoxOneBT, zachowanie po odzyskaniu dostępności źródła wybranego *już jako niegotowe* oraz precyzyjny komunikat UI — **OTWARTE**. Samo odzyskiwanie WEB po przerwaniu wcześniej trwającego PLAY reguluje `SRC-004-B`.

**Trwałość:** obowiązuje przy każdym świadomym wyborze; po restarcie źródło startowe jest wybierane według `SRC-005`, bez auto-PLAY według `SRC-006`.

**Testy akceptacyjne:**

(T-SRC-004-A) WEB gra → wybór DLNA bez serwera → aktywne DLNA, cisza, czytelny brak gotowości; (T-SRC-004-B) nie ma samoczynnego przejścia z powrotem do WEB tylko dlatego, że DLNA nie jest gotowe; (T-SRC-004-C) wszystkie adaptery wywołują identyczny rezultat dla tej samej komendy.

#### SRC-004-B — Automatyczne odzyskanie WEB po przerwaniu połączenia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** aktywnym źródłem jest WEB, intencją użytkownika pozostaje PLAY, a odtwarzanie zostało przerwane w wyniku awarii/utraty Wi-Fi lub transportu sieciowego; następnie sieć/stream ponownie stają się dostępne.

**Zachowanie:** zachować WEB jako aktywne źródło i jego intencję PLAY; podejmować próbę odzyskania dostępności i automatycznie wznowić tę samą stację LIVE, bez wymogu ponownego PLAY użytkownika. Nie uruchamiać równolegle starego i nowego dekodera ani nie przełączać źródła na inne.

**Warunki anulowania:** jawny STOP, zmiana źródła albo przejście do stanu, w którym odtwarzanie jest zabronione, kończą prawo *tej konkretnej próby odzyskania* do samoczynnego uruchomienia WEB. Późniejsze zdarzenie Wi-Fi nie może nadpisać nowszej decyzji użytkownika. Po powrocie do WEB przez świadomy wybór stosuje się odrębnie `SRC-002`.

**Wyjątki i szczegóły OTWARTE:** harmonogram i klasyfikację błędów WEB doprecyzowują `WEB-007`–`WEB-009`. Dokładne odstępy retry ustala `WEB-008-A`, a klasyfikację błędów `WEB-011`. OTWARTE pozostają komunikaty UI i tolerancje harmonogramu; WEB nie ma potwierdzonego PAUSE (`CTRL-006`), a pierwszy nieudany PLAY z błędem przejściowym rozstrzyga `WEB-015`. Odtwarzanie DLNA/HA/BT/SD i pierwsze wybranie źródła, które **nigdy nie było gotowe**, pozostaje poza zakresem automatycznego wznowienia WEB. Retry jest ograniczone i bezpieczne zasobowo.

**Trwałość:** intencja ponowienia jest **runtime/RAM** dla aktualnego uruchomienia. Restart kończy oczekującą próbę, a `SRC-006` zakazuje automatycznego PLAY przy następnym uruchomieniu.

**Testy akceptacyjne:**

- **T-SRC-004-B1:** WEB A gra → utrata Wi-Fi → odzyskanie Wi-Fi → automatycznie ponownie gra A (LIVE), aktywnym źródłem pozostaje WEB.
  - **T-SRC-004-B2:** WEB A gra → utrata Wi-Fi → STOP → Wi-Fi wraca → nie ma samoczynnego PLAY.
  - **T-SRC-004-B3:** WEB A gra → utrata Wi-Fi → ręczny wybór BT → Wi-Fi wraca → źródło pozostaje BT, brak nieproszonego WEB PLAY.
  - **T-SRC-004-B4:** podczas serii zanikania i powrotów sieci brak jednoczesnych sesji WEB i wycieków zasobów; próby nie blokują sterowania.

#### SRC-004-C — Ukrywanie źródeł bez capability profilu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** profil nie deklaruje obsługi konkretnego źródła (np. brak sprzętowej obsługi SD na S0).

**Zachowanie:** źródło **nie pojawia się** w dostępnych opcjach wyboru w WWW, lokalnym menu, karuzeli ani w jakiejkolwiek liście źródeł dla tego profilu. Adaptery nie mogą go aktywować nawet przez bezpośrednio przysłaną komendę. `SourceId` i aktywny tor audio nie zmieniają się w wyniku takiej nieobsługiwanej próby.

**Rozgraniczenie:** brak capability oznacza *ukrycie*. Źródło, które profil obsługuje, ale chwilowo jest niedostępne (np. karta SD wyjęta lub serwer DLNA offline), **nie jest ukrywane** tylko z tego powodu; jego wybór podlega `SRC-004`.

**Wyjątki / szczegóły OTWARTE:** sposób wyświetlania informacji diagnostycznej o brakującym capability **poza selektorem źródeł** oraz odpowiedź API na niedozwoloną komendę. Nie oznacza to zgody na pokazanie nieobsługiwanego źródła jako opcji wyboru.

**Trwałość:** capabilities są własnością konfiguracji profilu / sprzętu i obowiązują przy każdym uruchomieniu. Ta reguła nie wymaga dodatkowego zapisu w NVS.

**Testy akceptacyjne:**

- **T-SRC-004-C1:** S0 bez capability SD → SD nie występuje w WWW, menu i karuzeli źródeł.
  - **T-SRC-004-C2:** bezpośrednie polecenie wyboru nieobsługiwanej SD jest odrzucone/bez zmiany `SourceId` i bez uruchomienia audio; szczegółowy komunikat pozostaje do ustalenia.
  - **T-SRC-004-C3:** profil z capability SD, ale bez karty → opcja SD pozostaje widoczna, a jej świadomy wybór daje stan niedostępności zgodnie z `SRC-004`.

#### SRC-005 — Źródło startowe z konfiguracji użytkownika

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** uruchomienia normalnego trybu pracy na `DIN0`, `S0`, `M0`, `L0`; lista opcji konfiguracji podlega capabilities (`SRC-004-C`).

**Warunek:** normalne uruchomienie urządzenia i dostępna, poprawna zapisana konfiguracja źródła startowego.

**Zachowanie:** po uruchomieniu aktywnym `SourceId` ma być **skonfigurowane źródło startowe**, niezależnie od źródła wybranego bezpośrednio przed restartem. Sam wybór źródła nie uruchamia odtwarzania (`SRC-006`). Wybór źródła podczas normalnej pracy nie zmienia automatycznie konfiguracji źródła startowego.

**Wyjątki / OTWARTE:** fabryczną wartość startową WEB określa `SRC-005-A`; start z zapisanym, ale nieosiągalnym serwerem DLNA określa `SRC-005-B`. Nieprawidłowa konfiguracja lub źródło nieobsługiwane przez bieżący profil daje bezpieczny fallback: WEB w stanie STOP oraz jawny błąd konfiguracji; nie zapisywać cicho tej zamiany jako nowej preferencji. Poprawnie skonfigurowane źródło tylko chwilowo niedostępne pozostaje wybrane w STOP, z informacją o niedostępności. Szczegóły ustawiania przez interfejsy (`Q-START-004`) wymagają sprawdzenia.

**Trwałość:** wybór źródła startowego jest **ustawieniem trwałym**; po zatwierdzonej zmianie konfiguracji musi przetrwać normalny restart i odłączenie zasilania (mechanizm zapisu należy dobrać bez zbędnych operacji Flash). Ostatnio aktywne źródło nie zastępuje źródła startowego ani nie przywraca po pełnym restarcie ostatnio wybranego utworu lub pozycji (PERSIST-A).

**Testy akceptacyjne:**

- **T-SRC-005-A:** ustaw źródło startowe na WEB, przełącz na BT i uruchom ponownie urządzenie → aktywne WEB, bez PLAY.
  - **T-SRC-005-B:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-SRC-005-C:** zmiana bieżącego źródła nie nadpisuje wybranego źródła startowego; wartość przeżywa ponowne uruchomienia.
  - **T-SRC-005-D:** lista możliwych źródeł startowych nie pokazuje źródeł bez capability danego profilu.
- **T-SRC-005-E:** uszkodzona konfiguracja lub startowe źródło bez capability profilu → WEB/STOP, błąd konfiguracji, brak autoplay i brak cichego nadpisania preferencji.
- **T-SRC-005-F:** prawidłowe źródło startowe tylko chwilowo offline → to źródło pozostaje wybrane w STOP; po powrocie gotowości nadal brak autoplay.

#### SRC-006 — Brak automatycznego PLAY po uruchomieniu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** uruchomienia normalnej pracy po przywróceniu zasilania, po reboocie programowym i po innych restartach (w tym awaryjnym), niezależnie od źródła skonfigurowanego w `SRC-005` i stanu PLAY przed restartem.

**Warunek:** świeży start firmware / wejście do normalnego trybu po restarcie. Zakaz dotyczy automatycznego odtworzenia *starej* intencji PLAY.

**Zachowanie:** system wybiera źródło startowe (`SRC-005`) w stanie nieodtwarzającym; nie rozpoczyna streamu, dekodowania ani emisji dźwięku bez nowego PLAY. Wybranie source samo w sobie nie jest PLAY. Po pełnym restarcie nie przywraca się ostatnio wybranego utworu ani jego pozycji (PERSIST-A); nowe PLAY bez bieżącego wyboru podlega regułom źródła. Poprzedni stan PLAY nie może wznowić odtwarzania po restarcie.

**Rozgraniczenie:** `SRC-002` pozwala wznowić źródło po **ręcznym powrocie do niego podczas tej samej sesji pracy**; `SRC-004-B` pozwala wznowić **przerwane WEB PLAY bez restartu**. Żadna z tych reguł nie wywołuje PLAY po uruchomieniu. Wybudzenie ze standby jest odrębnym przypadkiem, ale również **bez autoplay**, zgodnie z `PWR-001`.

**Wyjątki i pierwszeństwo (BOOT-A):** zdalne PLAY z każdego dostępnego adaptera (w tym WWW/WS, HA i AVRCP) otrzymane przed READY albo w Recovery odrzucić jednoznacznie, bez kolejki, bez zapamiętania intencji i bez wykonania po starcie lub wyjściu z Recovery. Nowe, jawne PLAY dopiero po READY i poza Recovery podlega normalnej autoryzacji, capability i regułom aktywnego źródła (w tym HA). Nie wolno interpretować samego przywrócenia połączenia jako PLAY.

**Trwałość:** jest to reguła obowiązująca przy każdym uruchomieniu; stan autoodtwarzania, ostatnio wybrany utwór i jego pozycja sprzed pełnego restartu nie są przywracane. Trwałe ustawienie źródła startowego, playlisty i inne zatwierdzone ustawienia pozostają niezależne (`SRC-005`, PERSIST-A).

**Testy akceptacyjne:**

- **T-SRC-006-A:** WEB gra → reset software → po READY aktywne źródło zgodne z konfiguracją, cisza aż do jawnego PLAY.
  - **T-SRC-006-B:** WEB gra → zanik/odzyskanie zasilania → brak PLAY bez nowej akcji.
  - **T-SRC-006-C:** urządzenie restartuje się w trakcie oczekiwania na retry WEB → po restarcie nie wznawia się samoczynnie pomimo powrotu Wi-Fi.
  - **T-SRC-006-D:** wybrane źródło startowe już gotowe (np. WEB z Wi-Fi) → gotowość nie uruchamia automatycznie odtwarzania.
  - **T-SRC-006-E:** zdalne PLAY z dostępnych adapterów WWW/WS, HA i BT AVRCP przed READY zostaje jawnie odrzucone; po READY brak audio i brak opóźnionego wykonania, dopiero nowe poprawne PLAY może uruchomić źródło.
  - **T-SRC-006-F:** zdalne PLAY z dostępnych adapterów w Recovery zostaje odrzucone; po wyjściu z Recovery lub restarcie nie ma zaległego PLAY ani audio.
  - **T-SRC-006-G:** po READY, poza Recovery, nowe autoryzowane PLAY dla aktywnego, obsługiwanego źródła podlega zwykłej obsłudze; wcześniejsze odrzucone żądania nie są odtwarzane.
  - **T-SRC-006-H:** DLNA lub SD gra wybrany plik A w pozycji >0 → pełny restart → po READY brak bieżącego wyboru A i pozycji, brak audio; zachowane źródło startowe, playlisty, wybrany serwer i pozostała zatwierdzona konfiguracja.
  - **T-SRC-006-I:** po pełnym restarcie z DLNA jako źródłem startowym nowe PLAY bez ponownego wyboru pliku nie uruchamia historycznego A i pokazuje „Wybierz utwór” (`DLNA-002`); jawny wybór dostępnego A jest nową sesją od początku.

#### SRC-007 — Gotowość DLNA odzyskana po pierwszym nieudanym wyborze

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** wspólnego CORE na profilach z capability DLNA, z uwzględnieniem `SRC-004`.

**Warunek:** użytkownik świadomie wybiera DLNA, gdy wymagany serwer nie jest dostępny; aktywnym źródłem zostaje DLNA w stanie niegotowym. Następnie dostępność serwera zostaje przywrócona bez nowego polecenia PLAY.

**Zachowanie:** aktywnym źródłem **nadal pozostaje DLNA**; poprawić prezentowany stan gotowości, lecz **nie uruchamiać muzyki samoczynnie**. Odtwarzanie rozpoczyna się dopiero po nowym, jawnym PLAY użytkownika, jeśli materiał jest odtwarzalny. Samo wykrycie serwera/udana próba sieciowa nie jest komendą PLAY.

**Wyjątki:** zachowanie **już odtwarzanego** DLNA przy zniknięciu serwera i jego późniejszym powrocie określa `DLNA-003` (brak auto-wznowienia); PLAY bez wybranego materiału nie uruchamia niczego i pokazuje „Wybierz utwór” (`DLNA-002`). Ustalenie nie unieważnia `SRC-004-B` dla WEB PLAY.

**Trwałość:** gotowość serwera i oczekiwanie na ręczne PLAY to stan runtime; po reboocie obowiązują `SRC-005` i `SRC-006`. Nie wymaga zapisu do NVS przy odzyskaniu serwera.

**Testy akceptacyjne:**

- **T-SRC-007-A:** WEB gra → wybór DLNA bez serwera → WEB zatrzymane, DLNA wybrane i widocznie niegotowe.
  - **T-SRC-007-B:** bez dodatkowych komend uruchom serwer DLNA → DLNA wciąż wybrane; status gotowości aktualizuje się, bez PLAY/audio.
  - **T-SRC-007-C:** gdy serwer jest gotowy i istnieje poprawnie wybrany materiał, jawne PLAY rozpoczyna odtwarzanie DLNA (zasady wyboru materiału osobno do ustalenia).
  - **T-SRC-007-D:** przy powrocie serwera DLNA nie następuje powrót do WEB ani przejęcie audio przez inne źródło.

#### SRC-005-A — Domyślne źródło na pierwszym uruchomieniu i po factory reset

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** profili `DIN0`, `S0`, `M0`, `L0` z capability WEB Radio; normalnej pracy po wstępnej konfiguracji albo po factory reset.

**Warunek:** brak wcześniejszego świadomego, ważnego wyboru źródła startowego (fabryczna konfiguracja lub odtworzony stan fabryczny). Ekran provisioningu/Recovery może poprzedzać normalny tryb i nie jest przez to samym odtwarzaczem.

**Zachowanie:** ustawieniem domyślnym źródła startowego jest **WEB Radio**. Po osiągnięciu normalnego trybu pracy `SourceId=WEB`, odtwarzanie **nie startuje**; urządzenie czeka na nowe, jawne PLAY (`SRC-006`). Nie odtwarza samoczynnie ostatnio zapamiętanej stacji po przywróceniu stanu fabrycznego.

**Wyjątki / OTWARTE:** uszkodzona konfiguracja albo źródło bez capability profilu podlegają fallbackowi WEB/STOP i błędowi konfiguracji (`SRC-005`); szczegóły ekranów pierwszej konfiguracji pozostają `Q-FIRSTBOOT-UI`. Po zwykłym restarcie WEB nie ma wybranej stacji (`WEB-001`); PLAY bez wyboru nie odtwarza i wymaga wskazania stacji (`WEB-004`).

**Trwałość:** WEB to domyślna wartość konfiguracji źródła startowego. Po świadomej zmianie ustawienia przez użytkownika nowa wartość jest trwała według `SRC-005`; factory reset przywraca domyślną wartość WEB. Sam start nie zapisuje intencji PLAY.

**Testy akceptacyjne:**

- **T-SRC-005-A1:** nowe/fabryczne urządzenie po konfiguracji wchodzi w normalny stan z aktywnym WEB i bez dźwięku.
  - **T-SRC-005-A2:** po factory reset urządzenie ponownie ma startowe WEB i nie odtwarza, mimo że przed resetem wybrano inne źródło i odtwarzano materiał.
  - **T-SRC-005-A3:** użytkownik świadomie ustawia inne dozwolone źródło startowe; po restarcie nie zostaje ono zastąpione fabrycznym WEB i nadal nie ma auto-PLAY.
  - **T-SRC-005-A4:** brak wcześniejszej intencji PLAY nie jest traktowany jako błąd źródła WEB; samo wyświetlenie PLAYER nie rozpoczyna transmisji.

#### SRC-005-B — Start z DLNA, którego serwer jest niedostępny

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** profilów z capability DLNA i trwałą konfiguracją `startupSource=DLNA`.

**Warunek:** normalne uruchomienie z poprawnie zapisanym DLNA jako źródłem startowym, gdy wymagany serwer DLNA jest nieosiągalny lub niegotowy.

**Zachowanie:** `SourceId` po starcie jest **DLNA**. PLAYER jednoznacznie pokazuje, że źródło nie jest gotowe; nie następuje automatyczne przejście na WEB lub inne źródło, a wyjście audio pozostaje nieaktywne. Po pojawieniu się serwera można odświeżyć status gotowości, lecz **bez samoczynnego PLAY**, zgodnie z `SRC-006` i `SRC-007`.

**Wyjątki / OTWARTE:** rodzaj i dokładne brzmienie komunikatu, bez wybranego materiału DLNA PLAY/NEXT/PREV niczego nie uruchamiają i pokazują „Wybierz utwór”; serwer bez plików pozostaje niegotowy. Źródło bez capability podlega fallbackowi WEB/STOP z błędem konfiguracji (`SRC-005`); inne poprawnie skonfigurowane źródło tylko chwilowo offline pozostaje wybrane w STOP.

**Trwałość:** wybór `startupSource=DLNA` pozostaje zapisany pomimo awarii/nieobecności serwera; stan gotowości jest runtime i nie powoduje zapisów NVS/Flash. Po restarcie wracamy do DLNA, nadal bez auto-PLAY.

**Testy akceptacyjne:**

- **T-SRC-005-B1:** DLNA ustawione jako startowe → serwer wyłączony → restart → DLNA aktywne, niegotowe, bez dźwięku i bez fallbacku WEB.
  - **T-SRC-005-B2:** po starcie serwer DLNA wraca → status może przejść na gotowe, ale nie występuje audio ani niejawne PLAY.
  - **T-SRC-005-B3:** po kolejnym restarcie przy wyłączonym serwerze nadal aktywne DLNA, a zapisana konfiguracja startowa pozostała niezmieniona.
  - **T-SRC-005-B4:** przy gotowym DLNA jawne PLAY może uruchomić wybrany materiał; brak materiału podlega osobnemu kontraktowi DLNA.

### 14.3. PWR — 8 wymagań

#### PWR-001 — Wyjście ze standby bez samoczynnego odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Dotyczy:** przejścia normalny tryb → standby po POWER → wybudzenie POWER na wszystkich profilach, które udostępniają tę funkcję, bez względu na adapter wejściowy. Jeżeli hardware/tryb wykonuje pełny restart zamiast zachowania RAM, dodatkowo obowiązuje `SRC-006`.

**Warunek:** urządzenie wchodzi w standby po poleceniu POWER, a następnie otrzymuje polecenie wybudzenia.

**Zachowanie:** wejście w standby kończy słyszalne odtwarzanie i anuluje oczekujące automatyczne próby wznawiania, które mogłyby uruchomić audio po wybudzeniu. Po wybudzeniu urządzenie przechodzi do normalnej pracy **bez PLAY**, oczekując na nowe, jawne polecenie PLAY; zachowana wcześniej intencja PLAY nie może być automatycznie zrealizowana wskutek powrotu Wi-Fi, BT lub gotowości serwera. Wejście do standby i samo wybudzenie nie są komendami PLAY.

**Relacje z innymi regułami:** `PWR-001` ma pierwszeństwo względem automatycznego wznowienia `SRC-002` i retry `SRC-004-B` **na granicy standby/wybudzenie**; te mechanizmy nie mogą uruchomić audio bez nowego PLAY. Stan źródła, startowej głośności, użytkowego MUTE i informacji o odtwarzaniu po standby został **świadomie rozstrzygnięty w `PWR-002`**; semantykę wybudzenia, timeoutów, wyświetlacza i przekaźnika określają `PWR-002/005/006/007` oraz `UI-020`; szczegóły sprzętowe wymagają HIL.

**Wyjątki:** nowe jawne PLAY po pełnym wybudzeniu jest osobnym zdarzeniem. W standby dozwolone są wyłącznie status i autoryzowane WAKE; pozostałe polecenia są odrzucane bez kolejki (`PWR-003/007`). Wygląd ekranu i technika wybudzania wymagają HIL.

**Trwałość:** brak auto-PLAY jest regułą obowiązującą zawsze. Wszelkie oczekujące intencje retry sprzed standby nie mogą przenosić automatycznego startu przez granicę wybudzenia. Późniejsze `PWR-002` określa stan źródła i danych odtwarzania po wybudzeniu jak po pełnym startowym READY; trwałe konfiguracje nie są kasowane. Nie wymaga zapisu odtwarzania do Flash.

**Testy akceptacyjne:**

- **T-PWR-001-A:** WEB gra → POWER standby → POWER wybudzenie → brak dźwięku i brak autoodtwarzania, dopiero jawne PLAY uruchamia odtwarzanie.
  - **T-PWR-001-B:** podczas trwającej próby retry WEB → POWER standby → Wi-Fi wraca → POWER wybudzenie → brak samoczynnego WEB PLAY.
  - **T-PWR-001-C:** źródło BT fizycznie się łączy/rozłącza na granicy standby → po wybudzeniu nie zmienia się samoczynnie tryb odtwarzania ani nie rozpoczyna audio.
  - **T-PWR-001-D:** wielokrotne cykle POWER standby/wybudzenie pozostawiają audio nieaktywne do nowej komendy PLAY i nie powodują narastania zajętości RAM.
  - **T-PWR-001-E:** jeśli przejście standby wywołuje faktyczny restart, po uruchomieniu brak auto-PLAY zgodnie z `SRC-006`.

#### PWR-002 — Wybudzenie funkcjonalnie identyczne z pełnym uruchomieniem

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik lub uprawnione sterowanie wybudza VoxOne ze standby; dostępna ważna konfiguracja; stosowny profil obsługuje standby. Wymóg działa zarówno po rzeczywistym reboocie, jak i po uśpieniu bez utraty RAM.

**Zachowanie po przejściu do READY:** 1. `SourceId` przyjmuje **źródło startowe z konfiguracji** (`SRC-005`), nie ostatnio słuchane źródło sprzed standby; przy braku ustawienia stosować zatwierdzone fabryczne WEB (`SRC-005-A`) i filtr capabilities. Poprawnie skonfigurowane źródło tylko chwilowo niedostępne zachowuje swoją nazwę i pokazuje brak gotowości; nieprawidłowa konfiguracja lub źródło bez capability profilu daje WEB/STOP i błąd konfiguracji (`SRC-005`).
  2. Żadna dawna sesja PLAY, metadata lub oczekujące retry nie jest automatycznie wznawiane (`SRC-006`, `PWR-001`). Na WEB po takim wybudzeniu nie ma automatycznie wybranej stacji, tak jak przy zwykłym boot (`WEB-001`); DLNA/SD nie przywracają ostatnio wybranego utworu ani pozycji. Ten sam widoczny stan obowiązuje także wtedy, gdy implementacja standby zachowała RAM (PERSIST-A w połączeniu z wymogiem identycznego wybudzenia).
  3. Stosować **tę samą politykę głośności startowej `LAST/FIXED` co po pełnym uruchomieniu**, z tym samym maximum (`VOL-002/003`): poprawna zapisana wartość powyżej maksimum ogranicza tylko efektywne wyjście (P14-A), a nieprawidłowa wartość daje bezpieczne 0% i błąd konfiguracji (P15-A). Zachować trwały tryb LINE OUT i wspólne „Max głośność” (`LINE-001`, `VOL-003`). Bez specjalnej, niezatwierdzonej wartości głośności tylko dla standby.
  4. Użytkowy `MUTE=OFF` (`MUTE-003`, `MUTE-004`). Fizyczny tor może pozostać bezpiecznie odcięty podczas rozruchu/READY, aby uniknąć trzasków; brak automatycznego odtwarzania jest niezależny od MUTE.
  5. Ekrany PLAYER/WWW pokazują **świeży, prawdziwy stan wybranego źródła**, bez starych tytułów, pozornego PLAY, wiszących komunikatów retry i opóźnionych akcji. Trwała konfiguracja użytkownika nie jest czyszczona przez standby.

**Wyjątki i pierwszeństwo:** połączenie telefonu BT czy dostępność sieci może fizycznie istnieć lub zmienić się w tle — **pokazywać rzeczywisty stan połączenia, nie fałszować go**; nie uznawać dawnego A2DP za pozwolenie na autoplay (`BTRX-024`, `PWR-001`). Jeżeli integralności NVS nie potwierdzono, nie traktować całej konfiguracji jako poprawnej tylko dlatego, że część pól daje się odczytać (P15-A). Odrębne Recovery/OTA i reakcje na błędy boot mają wyższy priorytet ochrony danych i sprzętu. Podczas standby dostępne są tylko status i autoryzowane WAKE; inne polecenia są odrzucane i nie wracają po wybudzeniu (`PWR-003/007`). Samo wybudzenie nie jest PLAY.

**Trwałość:** standby **nie kasuje trwałych ustawień**: wybranego źródła startowego, normalnej wartości LAST/FIXED, wspólnego „Max głośność” i trybu LINE OUT, trybów SD/DLNA, zapisanych sieci czy parowań BT. Wybudzenie ma zastosować te same ustawienia co pełny boot. Stan PLAY/PAUSE, ostatnio wybrany utwór i pozycja, oczekujące retry, metadane aktualnego materiału i tymczasowe pola transportu pozostają nietrwałe i **nie mogą wrócić jako aktywna sesja lub bieżący wybór utworu**; nie generować nowych zapisów do NVS przy każdym wybudzeniu. To nie kasuje playlisty ani trwałego wyboru serwera DLNA.

**Testy akceptacyjne:**

- **T-PWR-002-A:** startowe WEB, przed standby gra DLNA → standby → wybudzenie → aktywne WEB, bez stacji i bez PLAY, MUTE OFF.
  - **T-PWR-002-B:** startowe DLNA (serwer offline), przed standby gra WEB → wybudzenie → DLNA wybrane z komunikatem niedostępności, bez przejścia na WEB i bez PLAY.
  - **T-PWR-002-C:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-PWR-002-D:** FIXED=30%, MAX=40%, przed standby 20% → wybudzenie → efektywna głośność 30%, MUTE OFF, bez dźwięku; zgodność z pełnym boot.
  - **T-PWR-002-E:** LAST=70%, MAX=50% → wybudzenie → efektywny poziom max 50%, tak samo jak cold boot; bez samoczynnego zapisu zmian MUTE.
  - **T-PWR-002-F:** WEB PLAY czeka na retry, następuje standby/wybudzenie i powrót Wi-Fi → brak automatycznego wznowienia starej sesji; UI nie pokazuje dawnych metadanych.
  - **T-PWR-002-G:** BT fizycznie połączony w momencie wybudzenia → ikonę i nazwę linku ustalić ze stanu rzeczywistego; brak automatycznego odtworzenia starego A2DP, zachowanie zgodne z BTRX-024.
  - **T-PWR-002-H:** dwa profile o różnej implementacji standby (z resetem / bez resetu) pokazują ten sam użytkowy stan logiki po READY; brak zwiększania użycia pamięci po wielu cyklach.
  - **T-PWR-002-I:** przed standby DLNA/SD gra A w pozycji 02:15 → po wybudzeniu z resetem albo bez resetu brak wybranego utworu/pozycji i autoplay; źródło startowe, playlista i trwała konfiguracja pozostają zachowane.
  - **T-PWR-002-J:** DLNA/SD w potwierdzonym PAUSE albo WEB B wybrana podczas aktywności innego źródła → standby → WAKE → stan jak po pełnym starcie, bez odtworzenia PAUSE, wyboru B jako aktywnej stacji ani zaległego PLAY/retry.
  - **T-PWR-002-K:** zapisane LAST/FIXED ponad prawidłowym maksimum oraz osobno nieprawidłowa wartość startowa → po WAKE te same wyniki co po pełnym boot: odpowiednio tylko limit efektywnego wyjścia bez nadpisania nastawy albo 0% z błędem konfiguracji; w obu przypadkach bez auto-PLAY.
  - **T-PWR-002-L:** samo otwarcie ekranu aktualizacji bez uploadu/zapisu → normalne POWER i późniejsze WAKE przywracają stan jak po pełnym uruchomieniu, bez dawnego widoku OTA, zaległego zapisu, PLAY i utraty zatwierdzonych ustawień.

#### PWR-003 — W standby sieć i minimalne sterowanie WWW/HA pozostają aktywne

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** prawidłowe wejście w standby przy dostępnym i skonfigurowanym Wi-Fi, o ile profil ma odpowiednie capabilities. Uprawniony klient WWW/HA może wydać **jawne polecenie POWER/WAKE**, które urządzenie obsłuży tym samym modelem CORE.

**Zachowanie:** podczas standby utrzymywać połączenie sieciowe oraz odbiór i autoryzację dopuszczonych poleceń wybudzenia. Żądanie odtworzenia mediów, nadejście metadanych, połączenie telefonu albo samo odtworzenie utraconego Wi-Fi **nie wybudza** VoxOne i **nie uruchamia** audio. Stan źródła i PLAY sprzed standby nie ma prawa ponownie uruchomić strumienia. Po **jawnym** WAKE wejść w normalny READY według `PWR-002`, dopiero osobne jawne sterowanie może uruchomić właściwy materiał.

**Wyjątki:** przy utracie Wi-Fi nie wolno udawać, że zdalne wybudzenie działa; lokalny POWER i zabezpieczenia urządzenia pozostają osobną ścieżką. Przy braku capability sieciowej zdalne wybudzenie nie jest deklarowane. `SECURITY` oraz istniejące wymagania autoryzacji WWW/WS obowiązują również w standby; brak automatycznego otwierania dostępu, factory reset, OTA ani przejścia w Recovery wskutek samoistnego żądania. W standby dozwolone są odczyt statusu i autoryzowane wybudzenie. Wszystkie pozostałe polecenia sterujące należy odrzucić z jednoznaczną odpowiedzią, bez wykonania i bez kolejki do wykonania po wybudzeniu. Szczegóły zachowania Wi-Fi/AP przy utracie sieci oraz koszt energetyczny pozostają techniczne (`Q-POWER-STANDBY-NETWORK`). Sesje bezpieczeństwa mogą mieć własną politykę cyklu życia i nie należy samowolnie uznawać ich za zachowane albo skasowane.

**Trwałość:** poświadczenia Wi-Fi i skonfigurowane ustawienia nie zmieniają się. Sam stan standby, transport i ograniczenie sterowania to RAM/runtime; nie zapisywać NVS/Flash przy każdym przejściu, reconnect lub żądaniu odświeżenia. Po WAKE obowiązują trwałe ustawienia startowe zgodnie z `SRC-005`, `VOL-002/003`.

**Testy akceptacyjne:**

- **T-PWR-003-A:** WEB gra → standby → dźwięk ustaje, Wi-Fi pozostaje połączone, możliwe autoryzowane żądanie zdalnego WAKE z WWW.
  - **T-PWR-003-B:** standby → autoryzowana sekwencja `WAKE` z HA → normalny READY jak po pełnym boot, bez audio i MUTE OFF.
  - **T-PWR-003-C:** standby → HA wysyła tylko `media request` bez WAKE → brak wybudzenia i brak zaległego autoplay po późniejszym WAKE.
  - **T-PWR-003-D:** standby → odłączenie i powrót Wi-Fi → żaden zaległy WEB retry nie uruchamia odtwarzania ani nie wybudza urządzenia.
  - **T-PWR-003-E:** próba WAKE przez nieautoryzowanego klienta WWW/HA → brak wybudzenia i brak obejścia `SECURITY`.
  - **T-PWR-003-F:** standby → lokalny POWER wybudza urządzenie również przy niedostępnej sieci, jeśli profil obsługuje lokalny POWER; brak autoaudio.
  - **T-PWR-003-G:** wybudzenie przez WWW i HA oraz lokalny POWER daje zgodny stan źródła, głośności LAST/FIXED i MUTE względem cold boot (`PWR-002`).
  - **T-PWR-003-H:** wiele cykli standby/WAKE i reconnection Wi-Fi nie powoduje narastania zajętości RAM ani cyklicznych zapisów ustawień do NVS.
- **T-PWR-003-I:** w standby odczyt statusu działa; polecenia PLAY/NEXT/zmiany źródła i ustawień są odrzucane i nie wykonują się po późniejszym WAKE.

#### PWR-004 — W standby Bluetooth rozłącza telefon i wyłącza tor audio

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil wyposażony w VoxOneBT i obsługę BT RX; BT może być źródłem aktywnym albo połączonym tylko w tle. Dotyczy wszystkich połączonych telefonów (maks. jeden aktywny zgodnie z `BTRX-023`).

**Zachowanie:** przed potwierdzeniem wejścia w standby rozłączyć A2DP/AVRCP i zwolnić połączenie telefonu, zatrzymać przyjmowanie/wyprowadzanie PCM i nie utrzymywać niepotrzebnego lokalnego toru BT. Nie interpretować automatycznej próby telefonu podczas standby jako pozwolenia na powrót dźwięku; nie prowadzić w standby aktywnego audio ani samoczynnego wznowienia. Po świadomym WAKE przywrócić gotowość VoxOneBT i jego zatwierdzoną nazwę/tryb wykrywania; **telefon inicjuje połączenie**, MAIN nie inicjuje wychodzącego reconnectu (`BTRX-008`). Samo połączenie po wybudzeniu nie zmienia `SourceId` ani nie uruchamia dawnych mediów (`BTRX-024`, `PWR-002`).

**Wyjątki:** standby nie oznacza factory reset ani kasowania sparowanych telefonów; zachować bonds i trwałą nazwę. Przy awarii albo niedostępnym module BT nie blokować standby całego CORE w nieskończoność; wyjście audio pozostaje bezpiecznie nieaktywne, a status diagnostyczny prawdziwy. **OTWARTE technicznie:** czy moduł może być usypiany sprzętowo i jak zapewnić brak ponownego połączenia w standby przy zachowaniu możliwości wykrywania po WAKE (`Q-POWER-BT-LOWPOWER`); nie przesądzać konkretnych linii RESET/EN. `BTRX-027` dotyczy BT podczas **normalnej pracy**, a nie wymuszenia widoczności i aktywnego połączenia w standby. Nie wymuszać pełnego rebootu MAIN.

**Trwałość:** rozłączenie i wyłączenie audio to stan runtime. Trwałe parowania, nazwa modułu i konfiguracja pozostają nienaruszone; bez zbędnych zapisów do NVS/Flash przy standby/WAKE.

**Testy akceptacyjne:**

- **T-PWR-004-A:** aktywne BT, telefon gra → standby → dźwięk ustaje, link A2DP/AVRCP jest rozłączony, żadne PCM nie trafia na wyjście.
  - **T-PWR-004-B:** aktywne WEB, telefon połączony w tle → standby → telefon również zostaje rozłączony; WEB nie gra, a po WAKE nie ma autoplay.
  - **T-PWR-004-C:** podczas standby telefon próbuje ponownie się połączyć / strumieniować → brak aktywnego PCM, brak automatycznego wybudzenia.
  - **T-PWR-004-D:** standby → WAKE → VoxOneBT gotowy i wykrywalny zgodnie z bieżącą konfiguracją, bez wychodzącego połączenia inicjowanego przez MAIN.
  - **T-PWR-004-E:** po WAKE telefon inicjuje nowe połączenie → brak automatycznego wyboru źródła i odtworzenia poprzedniej sesji.
  - **T-PWR-004-F:** wiele cykli standby/WAKE zachowuje sparowane telefony oraz trwałą nazwę VoxOneBT bez kasowania bondów.
  - **T-PWR-004-G:** moduł BT offline/uszkodzony → standby pozostaje bezpieczny, bez samoczynnego restartu MAIN i bez nieograniczonego oczekiwania na odpowiedź BT.
  - **T-PWR-004-H:** brak capability BT na profilu → operacja standby nie tworzy fikcyjnego modułu ani błędnego stanu połączenia.

#### PWR-005 — W standby wyświetlacz całkowicie wyłączony

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil z fizycznym wyświetlaczem OLED/TFT; aktywny standby, niezależnie od ostatniej strony PLAYER, MENU lub przyczyny zdalnego/lokalnego przejścia do standby.

**Zachowanie:** po rozpoczęciu standby wyłączyć emisję obrazu i utrzymać panel w trybie efektywnego wyłączenia wyświetlania, odpowiednim dla sterownika. Nie używać screensavera z czarną grafiką jako równoważnika, jeśli panel nadal widocznie świeci. Zmiany Wi-Fi, BT, metadata, zegara, VU lub błędy działających w tle usług nie mogą wznawiać odświeżania ani rozświetlać panelu. Po jawnym WAKE przywrócić panel i wyświetlić świeży, prawdziwy stan zgodny z `PWR-002`; nie błyskać starym PLAY/tytułem z poprzedniej sesji.

**Wyjątki:** awaria wyświetlacza nie może blokować sieciowego ani lokalnego wybudzania; odrębne tryby Recovery/OTA mogą mieć własną zatwierdzoną prezentację (nie utożsamiać ich z normalnym standby). **OTWARTE technicznie:** konkretne komendy `display off` / zasilanie / podświetlenie, bezpieczeństwo i kolejność dla różnych sterowników OLED/TFT oraz dopuszczalny ekran podczas inicjalizacji po WAKE (`Q-POWER-DISPLAY-HW`). Wymaganie nie zatwierdza odcinania zasilania od całej szyny I²C/SPI współdzielonej z innym sprzętem.

**Trwałość:** stan wygaszenia jest przejściowym stanem runtime; nie nadpisuje zapisanych ustawień jasności/kontrastu ani layoutu; bez zapisów NVS/Flash przy każdej zmianie standby/WAKE.

**Testy akceptacyjne:**

- **T-PWR-005-A:** OLED SSD1306/SSD1322 (wg profilu) → standby → panel całkowicie ciemny, bez zegara i ikon.
  - **T-PWR-005-B:** TFT ST7796S (wg capability) → standby → brak obrazu i aktywnego podświetlenia; fizycznie sprawdzić wymagany stan pinu BL/sterownika.
  - **T-PWR-005-C:** standby + zmiana stanu Wi-Fi/BT i nowe callbacki metadanych → ekran pozostaje całkowicie wygaszony.
  - **T-PWR-005-D:** standby → jawne WAKE → ekran ponownie działa i pokazuje źródło startowe, STOP/brak autoplay, MUTE OFF, bez historycznych metadanych.
  - **T-PWR-005-E:** po wejściu w standby żaden renderer nie wysyła ciągłych pełnych klatek, które mogłyby obciążyć RAM/CPU i utrudnić POWER/WWW/HA.
  - **T-PWR-005-F:** konfiguracja jasności/kontrastu sprzed standby zostaje zachowana po WAKE, bez niepotrzebnego zapisu NVS.
  - **T-PWR-005-G:** błąd/uszkodzenie panelu nie blokuje zdalnego ani lokalnego WAKE i nie przerywa normalnej obsługi sieciowej.
  - **T-PWR-005-H:** tryb Recovery/OTA nie jest automatycznie wymuszany przez standby, a minimalny panel sterowania sieciowego nadal pozwala na WAKE przy zgaszonym ekranie.

#### PWR-006 — W standby wyjście audio jest fizycznie nieaktywne, a przekaźnik audio rozłączony

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wejście w normalne standby, niezależnie od źródła WEB/BT/HA/DLNA/SD i stanu PLAY/PAUSE/STOP, przy sprzęcie rzeczywiście obsługiwanym przez profil. Dotyczy też toru LINE OUT w zakresie lokalnego wyjścia audio.

**Zachowanie:** najpierw bezpiecznie wyciszyć/odciąć sygnał wyjściowy, zakończyć i zwolnić aktywny tor audio, a następnie wykonać dopuszczalne sprzętowo odłączenie lub dezaktywację DAC/wzmacniacza i **przekaźnika audio**. Dopóki trwa standby, nie generować sygnału na lokalne wyjście, nie podawać PCM/I²S, nie włączać wzmacniacza przez spóźnione zdarzenie PLAY, nie wzbudzać wyjścia z powodu zdarzeń sieci/BT. Na WAKE odbudować stan gotowości bez samoczynnego audio (`PWR-002`), ze sprzętową ochroną anti-pop przy ponownej aktywacji; fizyczne odblokowanie wyjścia dopiero w bezpiecznym, właściwym stanie toru, bez fikcyjnego PLAY.

**Wyjątki i ograniczenia:** przekaźnika **nie wolno przełączać tylko na podstawie obecności pinu**, jeśli obsługuje inną funkcję niż zasilanie lokalnego wyjścia audio; capability i przypisanie muszą być zweryfikowane. Nie odcinać wspólnych szyn I²C/SPI, zasilania MCU, Wi-Fi ani elementów niepowiązanych z audio. Profile bez dedykowanego sterowania DAC/AMP lub przekaźnika muszą zapewnić najlepsze bezpieczne wyciszenie dostępne na danym sprzęcie i zgłosić ograniczenie, a nie deklarować nieistniejące odłączenie. Szczegóły pinów, polaryzacji, opóźnień i kolejności `MUTE → DAC/AMP → relay` oraz `WAKE → relay/DAC/AMP` pozostają **OTWARTE TECHNICZNIE — `Q-POWER-OUTPUT-HW`** i wymagają HIL; nie założyć, że otwarcie przekaźnika zawsze jest bezpieczne bez anti-pop. Sterowanie POWER nie może wyłączyć zasilania wspólnego MAIN.

**Trwałość:** stan przekaźnika, zabezpieczeń DAC/AMP i blokady audio w standby jest **RAM/runtime**, nie nową konfiguracją w NVS. Istniejące „Max głośność”, normalna nastawa, tryb LINE OUT, źródło startowe, sieć i ustawienia hardware pozostają niezmienione; bez cyklicznych zapisów do Flash na wejściu/wyjściu ze standby.

**Testy akceptacyjne:**

- **T-PWR-006-A:** WEB gra → standby → dźwięk ustaje, wyjście DAC/AMP nieaktywne, a dedykowany przekaźnik audio rozłączony (jeżeli capability), bez trzasków.
  - **T-PWR-006-B:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-PWR-006-C:** BT podłączony lub HA/SD/DLNA gra → standby → brak PCM na lokalnym wyjściu, bez restartu MAIN; BT rozłączony według `PWR-004`.
  - **T-PWR-006-D:** standby + Wi-Fi / WWW / HA → minimalny kanał zdalnego WAKE nadal działa, mimo wyłączenia wyjściowego toru audio.
  - **T-PWR-006-E:** profil bez przekaźnika audio → standby działa, nie steruje żadnym nieistniejącym GPIO i zapewnia wykonalne wyciszenie.
  - **T-PWR-006-F:** profil z przekaźnikiem skonfigurowanym do innej funkcji → wejście w standby nie wyłącza go arbitralnie jako „przekaźnika audio”.
  - **T-PWR-006-G:** standby → WAKE → stan logiczny jak boot (`PWR-002`), bez autoplay; anti-pop i właściwy bezpieczny stan sprzętu podczas ponownego włączenia.
  - **T-PWR-006-H:** wielokrotne standby/WAKE → brak niekontrolowanego skoku poziomu w NORMAL/LINE i brak nowych zapisów do NVS.

#### PWR-007 — Dozwolone wybudzenie wyłącznie przez POWER lub autoryzowany WAKE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** urządzenie w zwykłym standby (nie w trybie OTA/Recovery), gotowy lokalny POWER lub minimalny interfejs zdalnego sterowania z `PWR-003`; dotyczy wszystkich źródeł i profili, z filtracją capabilities.

**Zachowanie:** zdarzenia niebędące świadomym POWER/WAKE w standby **nie zmieniają trybu zasilania**, nie rozpoczynają audio, nie są kolejkowane do późniejszego PLAY i nie wykonują zaległej normalnej akcji po późniejszym WAKE. Autoryzowany POWER/WAKE przeprowadza pojedyncze wybudzenie i stosuje `PWR-002`: skonfigurowane źródło startowe, LAST/FIXED, MUTE OFF, brak dawnego PLAY oraz brak starych metadanych. Samo WAKE nie jest PLAY.

**Wyjątki:** typ zdarzenia musi być rozpoznany przez adapter: **przycisk POWER** jest dozwolony, ale ogólny enkoder/przycisk SW przypisany do NEXT/PLAY nie zyskuje prawa WAKE. Nie tworzyć obejścia autoryzacji przez WS/WWW/HA. Fizyczne wejście Recovery podczas boot jest innym trybem, a procedura OTA ma własny priorytet ochronny (`PWR-008`). **OTWARTE TECHNICZNIE — `Q-POWER-WAKE-ADAPTERS`:** fizyczne mapowanie POWER, obsługa bounce/debounce, duplikatów i timeoutów; zakaz przypadkowego WAKE jest zatwierdzony.

**Trwałość:** zdarzenia standby i stany blokady sterowania — RAM/runtime; nie przechowywać niezrealizowanych klawiszy i odłożonych komend do odtworzenia po WAKE w NVS. Zapisane mapowania przycisków oraz profile hardware nie są modyfikowane.

**Testy akceptacyjne:**

- **T-PWR-007-A:** standby → PLAY lokalny → brak WAKE i brak zaległego odtwarzania po późniejszym POWER.
  - **T-PWR-007-B:** standby → obrót i naciśnięcie enkodera, NEXT/PREV, 3×SW → brak WAKE i brak kolejkowanych zmian źródła/transportu.
  - **T-PWR-007-C:** standby → dedykowany lokalny POWER → WAKE do stanu jak pełny start bez PLAY.
  - **T-PWR-007-D:** standby → autoryzowane WWW/HA POWER/WAKE → WAKE i brak autoaudio, a nieautoryzowane polecenie nie działa.
  - **T-PWR-007-E:** standby → zdalny media request HA/WS bez osobnego WAKE → nie budzi i nie tworzy kolejki mediów.
  - **T-PWR-007-F:** HISTORYCZNY / poza bieżącym wydaniem: test wybudzania pilotem IR zachowany tylko dla identyfikowalności; nie zaliczać go jako kryterium odbioru SCOPE-A.
  - **T-PWR-007-G:** seria zdarzeń PLAY+NEXT+POWER w standby → pojedyncze WAKE bez wykonania wcześniejszych PLAY/NEXT.
  - **T-PWR-007-H:** po WAKE MUTE OFF, źródło startowe oraz LAST/FIXED zgodne z boot, bez niezamierzonego restartu MAIN.

#### PWR-008 — Krytyczna operacja OTA ma pierwszeństwo przed żądaniem standby

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** żądanie POWER/standby następuje w dowolnej fazie aktualizacji MAIN, SPIFFS albo VoxOneBT, w której przerwanie zagrażałoby integralności danych lub dalszemu uruchomieniu. O dokładnych granicach faz krytycznych rozstrzyga osobna specyfikacja OTA i realne capability.

**Zachowanie:** nadać priorytet bezpieczeństwu transakcji aktualizacji; nie wyłączać wymaganych zasobów, nie odcinać zasilania BT/Flash i nie wymuszać stanu standby w trakcie zapisu/finalizacji. Zabezpieczyć spójność plików, partycji, slotów, sum kontrolnych i procedury zdrowia obrazu/rollback. Podczas krytycznej fazy żądanie POWER należy odrzucić z informacją „Trwa aktualizacja”; nie wolno go kolejkować. Po zakończeniu OTA urządzenie nie przechodzi samoczynnie w standby. Nowe, jawne żądanie POWER po bezpiecznej fazie podlega zwykłej obsłudze. Jeśli update planuje kontrolowany reboot albo rollback, nie wolno ich anulować przez POWER.

**Wyjątki i granice:** POWER w fazie krytycznej jest odrzucane bez kolejkowania (O3-A). Jeśli użytkownik **tylko otworzył ekran aktualizacji**, a upload ani zapis nie są aktywne i żadna operacja aktualizacji nie została rozpoczęta, zwykłe POWER działa normalnie i może przełączyć VoxOne w standby (P17-A). Sam widok nie ustanawia blokady OTA; po rozpoczęciu operacji obowiązują wcześniej zatwierdzone blokady właściwe dla jej fazy. Granice faz krytycznych, sposób raportowania statusu i interakcja standby z aktualizacją VoxOneBT w profilach bez MAIN→BT update wymagają odrębnego kontraktu OTA. Ten zapis **nie autoryzuje** resetowania MAIN ani automatycznego standby po aktualizacji; aktualny firmware może mieć własne, osobno zweryfikowane restart/rollback, które trzeba respektować. Autoryzacja `SECURITY` obowiązuje również na otwartym ekranie aktualizacji; nieuprawnione żądanie zdalne nie staje się poprawnym POWER.

**Trwałość:** stan OTA, walidacji i mechanizmów rollback według technicznego kontraktu aktualizacji; **nie nadpisywać ani nie osłabiać ich trwałości**. Samo odebrane żądanie POWER jest zdarzeniem runtime, i nie jest utrwalane ani odtwarzane po OTA. Nie zapisywać powtarzanych naciśnięć POWER do NVS/Flash.

**Testy akceptacyjne:**

- **T-PWR-008-A:** w trakcie krytycznego zapisu MAIN OTA → POWER/standby → urządzenie nie przechodzi w standby, zapis i finalizacja pozostają spójne.
  - **T-PWR-008-B:** w trakcie aktualizacji SPIFFS → żądanie POWER → brak odcięcia filesystemu lub zasilania w środku operacji.
  - **T-PWR-008-C:** aktualizacja VoxOneBT (jeśli profil wspiera) → standby request → brak przerwania krytycznej transmisji/flashowania modułu.
  - **T-PWR-008-D:** udana krytyczna aktualizacja planująca reboot → standby request nie blokuje walidacji obrazu, restartu ani wymaganego health check.
  - **T-PWR-008-E:** nieudana aktualizacja wymagająca cleanup/rollback → standby request nie powoduje utraty sprawnego obrazu ani danych użytkownika.
  - **T-PWR-008-F:** nieautoryzowane zdalne żądanie POWER podczas OTA nie zmienia trybu zasilania i nie omija SECURITY.
  - **T-PWR-008-G:** seria powtarzanych POWER w trakcie OTA nie przerywa lub nie restartuje procesu ani nie wprowadza nieograniczonej kolejki zdarzeń.
  - **T-PWR-008-H:** po bezpiecznym ukończeniu/fazie niekrytycznej POWER działa wyłącznie po nowym, jawnym żądaniu; brak nieuzgodnionego samoczynnego standby lub PLAY.

- **T-PWR-008-I:** POWER w krytycznej fazie MAIN/SPIFFS/VoxOneBT OTA zwraca „Trwa aktualizacja”, nie trafia do kolejki; po zakończeniu OTA pozostaje normalny tryb bez samoczynnego standby.
  - **T-PWR-008-J:** otwórz ekran aktualizacji bez rozpoczęcia uploadu ani zapisu → lokalne POWER przełącza w standby zwykłą ścieżką, bez komunikatu „Trwa aktualizacja” i bez uruchomienia OTA.
  - **T-PWR-008-K:** z samego otwartego ekranu przejdź do aktywnej fazy krytycznego zapisu OTA i wydaj POWER → obowiązuje odrzucenie bez kolejki według O3-A; spóźnione zdarzenie z dawnego widoku nie przełącza w standby podczas zapisu.
  - **T-PWR-008-L:** nieautoryzowane zdalne żądanie POWER przy samym otwartym ekranie aktualizacji nie przełącza w standby ani nie omija `SECURITY`; prawidłowe lokalne POWER nadal działa zgodnie z P17-A.

### 14.4. VOL — 3 wymagań

#### VOL-001 — Jedna wspólna nastawa użytkownika dla wszystkich źródeł

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** normalny tryb regulowanej głośności i źródło dopuszczone przez capability profilu; regulacja przez dowolny obsługiwany adapter (WWW, enkoder, przyciski, HA) lub zweryfikowane zdarzenie Absolute Volume połączonego telefonu w aktywnym BT.

**Zachowanie:** CORE utrzymuje **jedną logiczną nastawę użytkownika**. Świadoma zmiana tej nastawy na jednym źródle obowiązuje także po przełączeniu na inne; sama zmiana `SourceId` nie resetuje ani nie ładuje „ostatniej głośności źródła”. PLAYER/WWW zgłaszają tę samą logiczną wartość. Jeżeli źródło ma własną skalę lub fizycznie inne wyjście, adapter ma odwzorować nastawę zgodnie z prawdziwymi możliwościami, **bez udawania zmiany** niedostępnego parametru.

**Trwałość:** zapamiętywanie **wspólnej** normalnej nastawy odbywa się zgodnie z istniejącą, zatwierdzoną polityką wyboru trybu głośności startowej (`VOL-002`); nie wprowadzać zapisu do Flash/NVS przy samym przełączaniu źródeł ani na każde zdarzenie odrysowania. Dokładna strategia oszczędnego zapisu zmian głośności i zapisania *ostatniej wartości* jest **OTWARTA — `Q-VOL-PERSIST-WRITES`**, jeśli nie wynika z audytu rzeczywistej implementacji. Parametry bieżącej sesji AVRCP są RAM. Stały poziom LINE OUT korzysta z tego samego zapisanego parametru „Max głośność” co limit NORMAL (`VOL-003`, `LINE-001`), bez drugiej nastawy poziomu.

**Testy akceptacyjne:**

- **T-VOL-001-A:** ustaw 37% na WEB, przełącz na DLNA lub SD (na profilu z capability) → normalna nastawa nadal 37%, bez przywrócenia osobnego poziomu źródła.
  - **T-VOL-001-B:** ustaw 65% na SD, przełącz na WEB i BT → wspólny `volume100` i prezentacja UI są zgodne z nową nastawą przy uwzględnieniu polityki AVRCP.
  - **T-VOL-001-C:** zmień głośność na aktywnym BT przez telefon z prawidłowym Absolute Volume → wspólna nastawa VoxOne aktualizuje się; po przejściu na WEB nie wraca poprzednia wartość WEB.
  - **T-VOL-001-D:** odłącz telefon i dostarcz spóźnione AVRCP → nie zmienia wspólnej nastawy ani MUTE (`BTRX-010`).
  - **T-VOL-001-E:** nieaktywny BT i telefon bez wsparcia Absolute Volume nie nadpisują głównej nastawy WEB; regulacja lokalna pozostaje możliwa (`BTRX-003/011`).
  - **T-VOL-001-F:** w LINE OUT ustawienie AVRCP 100% na telefonie nie nadpisuje normalnej nastawy VoxOne ani zapisanego „Max głośność” wyznaczającego analogowy poziom LINE.
  - **T-VOL-001-G:** zmiana `SourceId` bez zmiany nastawy nie wywołuje zbędnego zapisu NVS/Flash ani resetu głośności; adaptery i WWW raportują jednolity stan CORE.
  - **T-VOL-001-H:** profil bez capability danego źródła nie dopuszcza jego aktywacji; wspólna głośność pozostałych źródeł zachowuje poprawność.

#### VOL-002 — Trwały wybór trybu głośności startowej: LAST lub FIXED

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** konfiguracja zawiera wybór LAST/FIXED i ewentualną zadaną wartość FIXED; urządzenie przechodzi normalny rozruch (także po zasilaniu/pełnym restarcie), z zachowaniem zatwierdzonych limitów oraz ustawień sprzętu.

**Zachowanie:** `LAST` przywraca ostatnią **prawidłowo zachowaną wspólną normalną głośność**; `FIXED` ustawia skonfigurowaną wartość startową. Jeżeli poprawna zapisana wartość LAST/FIXED przekracza bieżące „Max głośność”, ograniczyć tylko poziom faktycznie zastosowany na wyjściu do tego maksimum, bez nadpisywania zapisanej nastawy (P14-A, `VOL-003`). Wybór źródła startowego jest odrębny (`SRC-005`) i **nie uruchamia** odtwarzania (`SRC-006`). Nie dodawać nowych trybów, zmian domyślnych wartości ani osobnej głośności startowej per źródło. Reguła LAST/FIXED nie nadpisuje istniejącego „Max głośność”, które w LINE OUT wyznacza stały poziom wyjścia; nie znosi MUTE ani polityki Absolute Volume BT.

**Wyjątki:** jeżeli zapisana wartość startowa nie przejdzie walidacji, zastosować **bezpieczne 0%**, zgłosić błąd konfiguracji i nie uruchamiać automatycznie odtwarzania (P15-A). Nie traktować takiej wartości jak poprawnej wartości LAST/FIXED ani nie zakładać, że pozostałe pola NVS są poprawne bez potwierdzenia integralności całej konfiguracji; odrębne reguły błędów konfiguracji i źródła startowego pozostają w `SRC-005/006`. Parametry techniczne walidacji rekordu, migracji starszych formatów i raportowania szczegółów błędu wymagają audytu implementacji, bez zmiany zatwierdzonego bezpiecznego wyniku. `MUTE=OFF` po poprawnym boot/wybudzeniu (`MUTE-003/004`) nie jest zgodą na PLAY ani na pominięcie bezpiecznego poziomu. W LINE OUT normalna nastawa LAST/FIXED pozostaje odrębna od stałego poziomu wyznaczonego przez „Max głośność”; przy nieprawidłowej konfiguracji startowej pierwszeństwo ma bezpieczne 0% wyjścia, bez zmiany zapisanego maksimum. Po włączeniu BT nie dopuszczać do niekontrolowanego skoku dźwięku wbrew politykom sesji.

**Trwałość:** wybór LAST/FIXED i liczba FIXED są **trwałymi ustawieniami konfiguracji**, a LAST odwołuje się do ostatniej **poprawnie zachowanej** normalnej nastawy; nie dodajemy osobnej konfiguracji per źródło. Ograniczenie poziomu zastosowanego przy starcie nie nadpisuje poprawnej zapisanej wartości LAST/FIXED; po późniejszej świadomej zmianie „Max głośność” ta wartość pozostaje dostępna do ponownego zastosowania według aktualnego limitu. Zapis nowych wartości konfiguracyjnych tylko przy świadomej zmianie konfiguracji; dokładny mechanizm zapisu ostatniej nastawy wymaga weryfikacji w implementacji.

**Testy akceptacyjne:**

- **T-VOL-002-A:** ustaw LAST, wspólna głośność 42%, prawidłowo zapisz, uruchom ponownie → wybrana normalna nastawa 42%, brak auto-PLAY.
  - **T-VOL-002-B:** ustaw FIXED 25%, przy końcu pracy ustaw lokalnie 70%, zrestartuj → normalna nastawa startowa 25%, bez audio do jawnego działania.
  - **T-VOL-002-C:** zmieniaj źródła przy LAST/FIXED bez restartu → regulacja pozostaje wspólna, a sam wybór źródła nie uruchamia mechanizmu startowego FIXED/LAST.
  - **T-VOL-002-D:** zmiana LAST↔FIXED i FIXED w WWW utrzymuje się po restarcie; ponowne zapisanie identycznych wartości nie powinno powodować zbędnych operacji Flash, jeśli obecny backend już to obsługuje.
  - **T-VOL-002-E:** po starcie z LINE OUT stały poziom wyznacza zapisane „Max głośność”, a nie liczba FIXED lub ostatnia normalna nastawa; start nie uruchamia audio.
  - **T-VOL-002-F:** z podłączonym telefonem nowy boot nie uruchamia muzyki ani zaległej sesji A2DP, a synchronizacja BT po świadomym aktywowaniu odbywa się według wcześniejszych zasad.
  - **T-VOL-002-G:** bez zmiany wartości konfiguracji nie następuje przepisywanie ustawień podczas każdego bootu lub przełączania źródła; różnice z historycznym API do audytu.
  - **T-VOL-002-H:** WWW/PLAYER prezentują aktualną logiczną nastawę NORMAL, a nie fikcyjnie stałą wartość LINE w trybie regulowanym; stan MUTE niezależny.
  - **T-VOL-002-I:** poprawnie zapisane LAST 85% i „Max głośność” 60% → po boot efektywny poziom NORMAL i jego prezentacja wynoszą najwyżej 60%, a zapisane LAST pozostaje 85%; brak auto-PLAY.
  - **T-VOL-002-J:** poprawnie zapisane FIXED 85% i „Max głośność” 60% → po boot efektywny poziom NORMAL wynosi najwyżej 60%, a zapisane FIXED nadal 85%; po późniejszym świadomym zwiększeniu maksimum wartość FIXED nie została wcześniej skasowana.
  - **T-VOL-002-K:** zapisane LAST lub FIXED poza dopuszczalnym zakresem albo z niepoprawnym formatem → przy boot efektywne wyjście 0%, widoczny błąd konfiguracji, bez automatycznego audio i bez uznania uszkodzonej wartości za poprawną.
  - **T-VOL-002-L:** rekord NVS z niepotwierdzoną integralnością, nawet gdy część pól wygląda poprawnie → brak deklaracji, że cała konfiguracja jest poprawna; nieprawidłowa wartość startowa daje 0%, błąd i brak auto-PLAY, a inne pola podlegają własnej walidacji.

#### VOL-003 — Skonfigurowany limit głośności obejmuje wszystkie normalne ścieżki i start

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik skonfigurował maksymalną głośność; do CORE dociera regulacja z enkodera, WWW, HA, przycisku lub dozwolone AVRCP z bieżącego telefonu; występuje restart z `LAST`/`FIXED`, zmiana źródła lub świadoma zmiana limitu.

**Zachowanie:** **żadna normalna, efektywna nastawa ani sygnał wyjściowy podlegający normalnej regulacji nie może przekroczyć ustawionego maksimum**. Dotyczy również pierwszego zastosowania wartości startowej LAST/FIXED, regulacji przez telefon w aktywnym BT, powrotu do źródła, zdjęcia MUTE i zmiany wartości maksymalnej przy wyższej wcześniejszej nastawie. Gdy poprawna zapisana wartość LAST/FIXED jest wyższa od maksimum, ograniczyć jedynie poziom zastosowany; nie korygować trwale zapisanej wartości (P14-A). Każdy adapter korzysta ze wspólnej walidacji CORE, a PLAYER/WWW prezentują faktycznie zastosowaną dozwoloną nastawę odrębnie od wartości zapisanej w konfiguracji. Nie traktować `FIXED` jako furtki do przekroczenia maksimum. Nieprawidłowa wartość startowa podlega P15-A: bezpieczne 0% i błąd zamiast zastosowania przypadkowych danych.

**Znaczenie w LINE OUT (LINE-A):** ten sam istniejący parametr „Max głośność” wyznacza stały poziom analogowego wyjścia LINE. Nie ma osobnej wartości LINE, osobnego zakresu konfiguracji ani osobnego rekordu NVS. Świadoma zmiana „Max głośność” zmienia limit NORMAL i docelowy stały poziom LINE; podczas aktywnego LINE jej zastosowanie musi zachować MUTE i ochronę anti-pop (`LINE-002`). Zwykła regulacja VOL nie zmienia tego parametru. Fizyczne mapowanie istniejącej skali na wyjście wymaga sprawdzenia dla profilu, bez zgadywania poziomów. W `LINE OUT` wymuszenie **100% AVRCP na telefonie** jest regułą normalizacji sygnału *źródła* (`BTRX-012/014/015`), a nie poleceniem ustawienia normalnej głośności VoxOne na 100%; `VOL-003` go nie zakazuje. Fizyczne ograniczenia gain, DSP, per-station trim/ovol i mapowania na różne sprzętowe wyjścia wymagają późniejszego audytu, bez niejawnego przekroczenia limitu regulowanego toru. MUTE pozostaje niezależne i nie zmienia maksimum.

**Trwałość:** skonfigurowany limit maksimum to trwałe ustawienie, zapisane przy jego świadomej zmianie; obowiązuje po restarcie i dla ostatniej/stałej głośności. Samo odświeżanie limitu dla odtwarzania, przełączanie źródeł, nieprawidłowa próba ustawienia czy zdarzenia AVRCP nie mogą powodować zapisu NVS na każdą aktualizację. Poprawna zapisana wartość LAST lub FIXED powyżej aktualnego maksimum pozostaje bez zmian; ograniczenie dotyczy tylko efektywnego wyjścia, także po restarcie i wybudzeniu (P14-A, `PWR-002`). Parametry trwale zmieniają się tylko przez właściwą świadomą zmianę ustawienia, nie przez automatyczną korektę przy zastosowaniu.

**Testy akceptacyjne:**

- **T-VOL-003-A:** maksimum 60%, użytkownik z WWW, enkodera i HA próbuje ustawić 80% → efektywna normalna nastawa nigdy nie przekracza 60%, UI pokazuje faktyczny dozwolony poziom.
  - **T-VOL-003-B:** maksimum 60%, źródła WEB→BT→SD→DLNA (jeśli capability) → brak źródła mającego osobne obejście limitu.
  - **T-VOL-003-C:** maksimum 60%, start `LAST` zapisane 85% → po boot dozwolona normalna wartość maks. 60%, bez auto-PLAY.
  - **T-VOL-003-D:** maksimum 60%, start `FIXED` ustawione 85% → po boot dozwolona normalna wartość maks. 60%, bez auto-PLAY.
  - **T-VOL-003-E:** maksimum 60%, aktywny BT NORMAL, telefon przez prawidłowe Absolute Volume żąda 95% → VoxOne nie stosuje normalnego wyjścia ponad 60%, bez fałszywego potwierdzenia wyższego poziomu.
  - **T-VOL-003-F:** maksimum zmieniono z 90% na 40% podczas normalnego odtwarzania, poprzedni poziom 70% → efektywny poziom zostaje bezpiecznie obniżony do maks. 40%, bez skoku na wyższy poziom.
  - **T-VOL-003-G:** „Max głośność” 60%, LINE OUT aktywne, telefon AVC 100% → AVRCP telefonu podlega regule 100%, a stały poziom LINE wynika z zapisanych 60%; po powrocie do NORMAL efektywna nastawa nie przekracza 60%.
  - **T-VOL-003-H:** maksimum 40%, MUTE ON, użytkownik wybiera 90%, po UNMUTE lokalne wyjście nie przekracza 40%; brak samoczynnego uruchomienia muzyki.
  - **T-VOL-003-I:** zmiana istniejącego „Max głośność” w WWW z 60% na 40% pozostaje jednym trwałym zapisem ustawienia; po ponownym wejściu w LINE OUT stały poziom odpowiada 40%, a w NORMAL limit także wynosi 40%; brak osobnego pola i rekordu LINE w konfiguracji/NVS.
  - **T-VOL-003-J:** zapisane LAST 85% i FIXED 80% przy maksimum 60% (osobne uruchomienia) → w obu przypadkach wyjście i PLAYER/WWW pokazują dozwolony poziom, ale odczyt konfiguracji nadal zwraca odpowiednio 85% i 80%, bez zapisu korekty przy boot.
  - **T-VOL-003-K:** maksimum zmniejszono świadomie z 90% do 40% przy zapisanym FIXED 70% → efektywne wyjście spada do 40%, MUTE/UNMUTE nie omija limitu, a zapisane FIXED 70% pozostaje bez zmian po kolejnym starcie.
  - **T-VOL-003-L:** niepoprawna wartość startowa nie jest traktowana jak wartość jedynie przekraczająca maksimum: P15-A daje 0% i błąd, również gdy prawidłowe maksimum jest wyższe od zera.

### 14.5. MUTE — 4 wymagań

#### MUTE-001 — MUTE pozostaje aktywne przy zmianie źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik lub uprawniony adapter włączył MUTE, a następnie następuje świadoma lub dozwolona kontraktem zmiana źródła (np. WEB→BT→SD), ponowne połączenie telefonu, załadowanie nowego materiału albo recovery podsystemu audio.

**Zachowanie:** zmiana `SourceId`, wejście na niegotowe źródło ani sam fakt dostępnego sygnału nie wyłącza MUTE i nie przywraca słyszalnego wyjścia. Wyświetlacz i WWW pokazują prawdziwy stan wyciszenia. Dopiero **jawne polecenie UNMUTE/MUTE OFF** przywraca lokalny dźwięk zgodnie z aktualną wspólną nastawą i trybem NORMAL/LINE OUT. `MUTE` nie jest `STOP`: nie zmienia intencji odtwarzania i nie wywołuje transportowych STOP/PAUSE dla źródła, zwłaszcza dla telefonu.

**Wyjątki:** niezależnie od MUTE nie wolno odtwarzać po boot/standby bez nowego PLAY (`SRC-006`, `PWR-001`). Brak capability wyjścia audio i stan awarii urządzenia nie mogą być symulowane jako zwykłe MUTE. Odblokowanie głośności telefonu w LINE OUT (`BTRX-012`) **nie jest UNMUTE**. **Zasada według `MUTE-003/004`:** po boot/standby użytkowy MUTE jest OFF; zmiana normalnej nastawy podczas MUTE nie wyłącza wyciszenia (`MUTE-002`).

**Trwałość:** przełączenie źródła nie zmienia stanu MUTE w bieżącym uruchomieniu (RAM). Nie dodawać zapisu NVS/Flash przy każdej zmianie źródła; stan MUTE po restarcie/standby jest zdefiniowany w `MUTE-003/004` jako OFF, bez potrzeby dodatkowych zapisów.

**Testy akceptacyjne:**

- **T-MUTE-001-A:** WEB gra → MUTE ON → BT wybrane → stan MUTE=ON, nie słychać BT mimo połączonego telefonu.
  - **T-MUTE-001-B:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-MUTE-001-C:** MUTE ON → DLNA/SD (jeśli capability) → nowe pliki mogą być logicznie odtwarzane, ale lokalne wyjście pozostaje wyciszone.
  - **T-MUTE-001-D:** BT A2DP reconnect, WEB retry lub dostępność serwera wracają podczas MUTE → żadna ścieżka odzyskiwania nie wyłącza MUTE.
  - **T-MUTE-001-E:** świadome MUTE OFF przy nadal wybranym źródle przywraca dźwięk bez wymuszania zmiany źródła i bez nadpisywania poziomu głośności.
  - **T-MUTE-001-F:** MUTE ON i zmiana źródła nie wysyła do telefonu nieautoryzowanego transportowego AVRCP STOP/PAUSE, nie uruchamia drugiego toru i nie resetuje MCU.
  - **T-MUTE-001-G:** stan MUTE w WWW, na PLAYER i na wyjściu fizycznym jest spójny dla profili z daną capability.
  - **T-MUTE-001-H:** MUTE pozostaje skuteczne w LINE OUT mimo AVRCP telefonu na 100%; zmiana źródła nie modyfikuje zapisanego „Max głośność” ani bieżącej normalnej nastawy.

#### MUTE-002 — Zmiana normalnej nastawy w trakcie MUTE nie wyłącza wyciszenia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `MUTE=ON` i normalny regulowany tryb audio, wybrana obsługiwana ścieżka; polecenie zmiany normalnej nastawy przychodzi z WWW, enkodera, innego uprawnionego adaptera lub aktualnej, wiarygodnej sesji BT Absolute Volume w NORMAL.

**Zachowanie:** CORE przyjmuje poprawną nastawę użytkownika, ogranicza ją do dopuszczalnego zakresu i `VOL-003`, aktualizuje jeden wspólny model `VOL-001`, **nie wyłącza MUTE i nie odblokowuje fizycznego audio**. Dopiero jawna komenda MUTE OFF przywraca słyszalność z aktualną, dozwoloną nastawą i bez wznowienia zatrzymanego transportu. WWW i PLAYER pokazują MUTE zgodnie z fizycznym wyciszeniem; normalna liczba może się zmieniać w modelu bez fałszywego UNMUTE.

**Wyjątki:** przy `LINE OUT` normalna regulacja jest nadal zablokowana przez `LINE-001`, także podczas MUTE; świadoma zmiana istniejącego „Max głośność” w konfiguracji jest odrębną czynnością od zwykłego VOL i wyznacza także stały poziom LINE. Spóźnione zdarzenia AVRCP z poprzedniego połączenia są ignorowane (`BTRX-010`); wymuszanie 100% telefonu w LINE OUT nie wyłącza MUTE (`BTRX-012`). `MUTE=ON` nie zmienia intencji PLAY/PAUSE/STOP, a zmiana źródła zachowuje MUTE (`MUTE-001`).

**Trwałość:** w bieżącym uruchomieniu nowa normalna nastawa zachowana w RAM oraz zgodnie z **istniejącym** sposobem zapisu LAST/FIXED (`VOL-002`), bez nowych cyklicznych zapisów Flash na każde kliknięcie. Stan MUTE po boot i standby jest **rozstrzygnięty** przez `MUTE-003/004` jako OFF. Zasada oszczędnego zapisu normalnej ostatniej wartości pozostaje `Q-VOL-PERSIST-WRITES` do audytu.

**Testy akceptacyjne:**

- **T-MUTE-002-A:** normalna głośność 35%, MUTE ON, ustaw 60% → lokalne wyjście nadal cisza, `MUTE=ON`, logiczna normalna nastawa 60%.
  - **T-MUTE-002-B:** po powyższym MUTE OFF → słychać aktualny materiał przy dozwolonej nastawie 60%, bez dodatkowego PLAY i bez zmiany źródła, o ile strumień nadal gra.
  - **T-MUTE-002-C:** podczas MUTE zmień nastawę na WEB, przejdź na DLNA i BT → nowa wspólna nastawa obowiązuje, MUTE nadal ON.
  - **T-MUTE-002-D:** aktywne BT NORMAL + MUTE + bieżąca potwierdzona zmiana AVRCP → normalna nastawa może się zmienić, ale MUTE nie zostaje zniesione.
  - **T-MUTE-002-E:** MUTE ON + żądana wartość ponad maksimum → przyjęty stan nie przekracza `VOL-003`; lokalne wyjście nadal wyciszone.
  - **T-MUTE-002-F:** MUTE ON + LINE OUT + próba zwykłego VOL → „Max głośność” i normalna nastawa nie zmieniają się, MUTE nadal ON; osobne pole poziomu LINE nie istnieje.
  - **T-MUTE-002-G:** MUTE ON + STOP lub niedostępne źródło → zmiana głośności nie uruchamia audio i nie modyfikuje transportowej intencji STOP.
  - **T-MUTE-002-H:** powtarzana regulacja podczas MUTE nie restartuje MCU, nie powoduje wycieku RAM/nieograniczonych zapisów NVS ani fałszywego statusu UNMUTE.

#### MUTE-003 — Pełny start zawsze z wyłączonym MUTE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** poprawne przejście do normalnego trybu pracy po restarcie firmware, utracie/przywróceniu zasilania, kontrolowanym reboocie lub poprzednim standby realizowanym sprzętowo przez reset; profil posiada tor wyjściowy i logiczną funkcję MUTE.

**Zachowanie:** po zakończeniu bezpiecznej inicjalizacji publikować `muted=false` w wspólnym stanie CORE/PLAYER/WWW. Nie przywracać starego `MUTE=ON` z poprzedniego uruchomienia. **Brak MUTE nie oznacza PLAY**: zgodnie z `SRC-006` i `PWR-001` tor audio pozostaje bez odtwarzania aż do nowego świadomego polecenia. Przygotowanie DAC, anti-pop, sprzętowe XSMT/AMP_ENABLE i chwilowe wyciszenie podczas boot to **odrębna ochrona techniczna**, nie użytkowy MUTE.

**Wyjątki:** przy awarii toru audio nie zgłaszać fałszywej gotowości ani nie wymuszać niebezpiecznego odblokowania wyjścia; zabezpieczenia sprzętowe i Recovery mają pierwszeństwo. LINE OUT zachowuje stały poziom wynikający z istniejącego „Max głośność” i zapisany tryb, ale jego użytkowy MUTE także jest OFF po normalnym starcie. Stan wczesnego boot, gdy interfejs nie jest jeszcze gotowy, nie oznacza prawa do emisji dźwięku.

**Trwałość:** MUTE jest stanem użytkowym **RAM**, nie wymaga zapisu do NVS/Flash przy każdym przełączeniu. Nawet przy istnieniu starszego zapisanego stanu MUTE nie używać go do przywrócenia `ON` po pełnym starcie. Trwałość źródła startowego i trybu głośności LAST/FIXED jest niezależna (`SRC-005`, `VOL-002`).

**Testy akceptacyjne:**

- **T-MUTE-003-A:** WEB gra → MUTE ON → pełny restart → normalny READY, `MUTE=OFF`, brak automatycznego dźwięku.
  - **T-MUTE-003-B:** NORMAL, MUTE ON → odcięcie zasilania → powrót zasilania → MUTE OFF, odtwarzanie STOP/bez PLAY.
  - **T-MUTE-003-C:** MUTE ON podczas LINE OUT → restart → tryb LINE nadal wybrany (jeśli zapisany), użytkowy MUTE OFF, zero autoaudio.
  - **T-MUTE-003-D:** `LAST` i `FIXED` po restarcie przywracają poprawną nastawę zgodnie z konfiguracją/limitem; MUTE pozostaje OFF.
  - **T-MUTE-003-E:** PLAYER i WWW po READY zgodnie pokazują MUTE OFF; brak spóźnionych eventów z poprzedniej sesji mogących ustawić ON.
  - **T-MUTE-003-F:** mechanizm anti-pop może bezpiecznie trzymać fizyczny DAC wyciszony podczas startu, ale nie powoduje fałszywego użytkowego `MUTE=ON` po READY.
  - **T-MUTE-003-G:** brak nowego cyklicznego zapisu MUTE do Flash/NVS przy starcie i przy odświeżaniu UI.
  - **T-MUTE-003-H:** profil bez czynnego lokalnego audio nie emituje sygnału wskutek wyzerowania logicznego MUTE.
  - **T-MUTE-003-I:** po boot z nieprawidłową zapisaną głośnością startową użytkowy MUTE może być OFF zgodnie z normą, ale efektywne wyjście pozostaje na bezpiecznym 0%, pokazany jest błąd konfiguracji i nie ma auto-PLAY; techniczne zabezpieczenie audio nie jest fałszywym MUTE.

#### MUTE-004 — Po wybudzeniu MUTE jest wyłączone (świadomy wybór B)

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** dowolne poprawne przejście standby → normalna praca (realizowane bez restartu lub z resetem), niezależnie od tego, jakie źródło było aktywne przed standby.

**Zachowanie:** po osiągnięciu normalnego stanu gotowości `MUTE=OFF` i spójna prezentacja na OLED/LCD/WWW. Podczas wejścia w standby i do osiągnięcia bezpiecznego READY wyjście może być fizycznie wyciszone/odłączone antytrzaskowo. **Nie odtwarzać** dawnych materiałów ani nie przywracać starej intencji PLAY tylko dlatego, że użytkowy MUTE został wyłączony (`PWR-001`, `PWR-002`).

**Wyjątki:** standby nie jest normalną zmianą źródła: w zwykłych przełączeniach WEB→BT MUTE nadal utrzymuje się według `MUTE-001`. Nie utożsamiać stanu zabezpieczenia DAC z użytkowym MUTE. Przy błędzie wybudzania zostawić tor bezpiecznie nieaktywny, z prawdziwym statusem awarii.

**Trwałość:** po wybudzeniu `OFF` jako stan runtime; bez konieczności zapisu MUTE do NVS/Flash. Konfiguracje trwałe nie są resetowane przez standby.

**Testy akceptacyjne:**

- **T-MUTE-004-A:** WEB PLAY → MUTE ON → standby → wybudzenie → MUTE OFF, bez auto-PLAY.
  - **T-MUTE-004-B:** BT połączony, MUTE ON → standby → wybudzenie → MUTE OFF, brak dawnego A2DP na wyjściu bez nowej jawnej akcji.
  - **T-MUTE-004-C:** LINE OUT, MUTE ON → standby → wybudzenie → LINE nadal skonfigurowane, użytkowy MUTE OFF, brak autoaudio.
  - **T-MUTE-004-D:** bez standby: MUTE ON → zmiana WEB→DLNA → MUTE nadal ON (`MUTE-001`), czyli brak regresji.
  - **T-MUTE-004-E:** przy fizycznym i programowym standby uzyskujemy ten sam wynik użytkowy `MUTE=OFF` po READY.
  - **T-MUTE-004-F:** podczas włączania wyjścia nie występuje niekontrolowany impuls ani fałszywy dźwięk mimo nowego MUTE OFF.
  - **T-MUTE-004-G:** zmiana stanu MUTE przy wybudzeniu nie zmienia zapisanej głośności, maksimum ani konfiguracji LINE OUT.
  - **T-MUTE-004-H:** brak nowych zapisów MUTE do Flash/NVS wskutek każdego cyklu standby/wybudzenie.

### 14.6. LINE — 2 wymagań

#### LINE-001 — LINE OUT: stały poziom z „Max głośność”, oznaczenie LINE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** konfiguracja profilu i toru audio pozwala na funkcję LINE OUT, użytkownik ją świadomie włączył; urządzenie może mieć dowolne aktywne dostępne źródło (`WEB`, `BT`, `HA`, `DLNA`, `SD`).

**Zachowanie (LINE-A):** lokalny sygnał analogowego LINE OUT ma **stały poziom wyznaczony przez istniejący parametr „Max głośność”**. W NORMAL ten sam parametr jest maksymalnym limitem regulowanej głośności (`VOL-003`). Zwykłe sterowanie VOL+/VOL−/VOL= (enkoder, przyciski, WWW, HA) w LINE OUT nie zmienia stałego poziomu, zapisanego maksimum ani zapamiętanej normalnej nastawy. Poprawna zapisana wartość LAST/FIXED ponad maksimum jest zachowana, lecz po powrocie do NORMAL stosuje się tylko efektywny limit (P14-A). PLAYER pokazuje `LINE`, a WWW prawdziwy tryb LINE OUT i dotychczasowe ustawienie „Max głośność”. Zmiana stałego poziomu następuje wyłącznie przez świadomą zmianę tego istniejącego parametru w konfiguracji WWW, bez osobnego pola LINE. Po wyłączeniu LINE OUT normalna wspólna głośność powraca zgodnie z zachowaną nastawą (`VOL-001/002`) i aktualnym limitem (`VOL-003`).

**Wyjątki i pierwszeństwo:** `MUTE-001/002` pozostaje skuteczne na lokalnym wyjściu, także w LINE OUT. Przy nieprawidłowej zapisanej wartości startowej głośności bezpieczne 0% i błąd konfiguracji z P15-A mają pierwszeństwo podczas startu; nie nadpisuje to wspólnego „Max głośność” ani nie tworzy drugiej nastawy LINE. Zatwierdzony BT LINE OUT wymaga **100% AVRCP po stronie telefonu** przy zestawieniu połączenia, a później kontrolowanego egzekwowania tylko przy aktywnym BT, najwyżej 3 próby (`BTRX-011/012/014/015`). **100% telefonu to nie jest lokalna normalna głośność VoxOne, nie jest też wartością poziomu analogowego LINE i nie jest objęte zwykłym limitem `VOL-003`.** Brak obsługi Absolute Volume przez telefon nie blokuje słuchania; komunikat wg `BTRX-011`. Jeżeli profil nie wspiera LINE OUT, nie oferować działającego przełącznika ani fałszywego stanu. Wymóg stałości nie oznacza zatwierdzenia nieznanej wartości analogowej ani nowego, niesprawdzonego algorytmu gain.

**Trwałość:** tryb LINE OUT i istniejące „Max głośność” są trwałe po świadomym zapisie przez dotychczasową konfigurację WWW; normalna bieżąca/ostatnia głośność jest odrębna od maksimum. Nie tworzyć osobnego ustawienia ani rekordu NVS dla poziomu LINE OUT. Sam wybór źródła, AVRCP, odświeżanie ekranu lub obrót zablokowaną regulacją nie zapisują Flash/NVS. Walidacja wartości „Max głośność” korzysta z istniejącej konfiguracji; fizyczne odwzorowanie na dany tor wymaga HIL.

**Testy akceptacyjne:**

  - **T-LINE-001-A:** ustaw istniejące „Max głośność” na 60%, włącz LINE OUT, zmieniaj WEB→DLNA→BT, gdzie dostępne → stały poziom LINE odpowiada 60% i nie zmienia się od przełączenia źródła.
  - **T-LINE-001-B:** podczas LINE OUT obracaj enkoderem VOL+/VOL− oraz użyj WWW zwykłej regulacji → brak zmiany analogowego LINE i zachowanej normalnej wartości.
  - **T-LINE-001-C:** PLAYER w LINE OUT pokazuje `LINE` w polu głośności, WWW poprawnie raportuje tryb; aktywne źródło i metadane pozostają zgodne z CORE.
  - **T-LINE-001-D:** normalna nastawa = 35%, „Max głośność” = 60% → LINE OUT ma stały poziom wyznaczony przez 60%; zmień „Max głośność” na 40% → poziom LINE odpowiada 40%, a po wyłączeniu LINE OUT normalna nastawa 35% pozostaje pod limitem 40%, bez kopiowania poziomu LINE do bieżącej nastawy.
  - **T-LINE-001-E:** LINE OUT + MUTE ON + źródło WEB/BT → lokalne wyjście wyciszone mimo poziomu LINE i ewentualnego AVRCP telefonu 100%; UNMUTE działa jawnie.
  - **T-LINE-001-F:** LINE OUT + aktywny BT z AVRCP Absolute Volume → telefon podlega `BTRX-011/012/014/015`, a zapisane „Max głośność” i wspólna normalna nastawa nie są nadpisywane przez AVRCP.
  - **T-LINE-001-G:** restart przy wybranym LINE OUT przywraca tryb i stały poziom z zapisanego „Max głośność”, ale nie wykonuje auto-PLAY (`SRC-006`); standby → wake również nie uruchamia audio (`PWR-001`).
  - **T-LINE-001-H:** profil bez capability LINE OUT nie udaje obsługi tej funkcji; próby zwykłego VOL podczas LINE OUT nie wywołują zbędnych zapisów NVS/Flash ani restartu urządzenia.
  - **T-LINE-001-I:** konfiguracja WWW pokazuje jedno istniejące „Max głośność” i dotychczasowy wybór trybu LINE OUT; eksport/restore/NVS nie zawierają nowego pola ani rekordu poziomu LINE.
  - **T-LINE-001-J:** zmiana „Max głośność” podczas aktywnego LINE OUT zmienia docelowy stały poziom bez trzasku i bez zniesienia MUTE; ponowny odczyt i restart potwierdzają tę samą jedną zapisaną wartość.
  - **T-LINE-001-K:** poprawnie zapisane FIXED 85% przy „Max głośność” 60% → LINE OUT nadal korzysta z istniejącego maksimum, zapisane FIXED pozostaje 85%, a po świadomym powrocie do NORMAL wyjście jest ograniczone do 60%; bez nowego pola LINE lub korekty NVS.
  - **T-LINE-001-L:** start z wybranym LINE OUT i nieprawidłową zapisaną wartością startową → bezpieczne 0% wyjścia, błąd konfiguracji i brak auto-PLAY; zapisane „Max głośność” nie jest nadpisywane przez ścieżkę błędu.

#### LINE-002 — Bezpieczne przełączenie NORMAL ↔ LINE OUT podczas PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wyjście i profil mają capability takiego trybu; użytkownik/świadomy uprawniony adapter wydaje zmianę NORMAL↔LINE; aktualne źródło może być w PLAY albo bez odtwarzania.

**Zachowanie:** zastosować bezpieczną transakcję: (1) kontrolowane wyciszenie/odcięcie **fizycznego wyjścia**, bez wysyłania PAUSE/STOP do źródła, (2) przełączenie właściwego toru/poziomu/trybu z poszanowaniem `LINE-001` i ustawień BT AVRCP, (3) kontrolowane odblokowanie fizycznego wyjścia przy bezpiecznej gotowości. Pozostawić `SourceId`, aktualny materiał i stan transportu bez zmian; **nie restartować MCU, nie odtwarzać na nowo strumienia wyłącznie z powodu zmiany trybu**. Po sukcesie `NORMAL` ma wspólną normalną głośność ograniczoną `VOL-003`, a `LINE OUT` — stały poziom z tego samego „Max głośność” i oznaczenie `LINE`; normalne pokrętło nadal zablokowane w LINE. Użytkowe MUTE ON musi pozostać ON po przełączeniu; techniczne anti-pop nie jest poleceniem UNMUTE.

**Wyjątki:** błędna/nieobsługiwana konfiguracja nie może prowadzić do niekontrolowanego wzmocnienia. Jeśli brak bezpiecznej gotowości nowego toru, **nie raportować udanego przełączenia**; zgłosić błąd i rozpocząć bezpieczną próbę przywrócenia poprzedniego trybu. Wyjście pozostaje wyciszone, dopóki poprawne działanie poprzedniego trybu nie zostanie potwierdzone. Przy błędzie bezpiecznie spróbować przywrócić poprzedni tryb. Odblokować wyjście tylko po potwierdzeniu poprawnego, bezpiecznego działania; gdy nie można go potwierdzić, pozostawić wyjście wyciszone i zgłosić błąd. Nie powodować trzasku, skoku głośności ani samoczynnego PLAY. Mapowanie gain, czasy rampy i użycie przekaźnika pozostają szczegółami technicznymi do pomiaru. Zmiana trybu nie może wyłączyć globalnego MUTE, ominąć ograniczeń NORMAL ani wykonać niezgodnego ze stanem BT wielokrotnego wymuszania AVRCP.

**Trwałość:** zatwierdzona świadomie zmiana trybu jest trwała jak `LINE-001`, ale **zapis wyłącznie po poprawnym przyjęciu i walidacji konfiguracji**, nie podczas każdej fazy anti-pop ani przy samym odświeżeniu ekranu. Istniejące „Max głośność” pozostaje jednym parametrem dla obu trybów, a bieżąca normalna nastawa nie jest nadpisywana stałym poziomem LINE. Samo tymczasowe wyciszenie i timery przełączenia to RAM/stan sprzętowy.

**Testy akceptacyjne:**

- **T-LINE-002-A:** WEB gra w NORMAL → wybór LINE OUT → brak trzasku/skoku, źródło WEB i odtwarzanie nadal trwają, PLAYER pokazuje `LINE`.
  - **T-LINE-002-B:** LINE OUT gra → wybór NORMAL → bezpieczny powrót do zapamiętanej normalnej nastawy ograniczonej tym samym „Max głośność”, bez restartu strumienia.
  - **T-LINE-002-C:** podczas MUTE ON zmiana NORMAL↔LINE → MUTE nadal ON; brak chwilowego impulsu przy wyjściu z ochrony anti-pop.
  - **T-LINE-002-D:** aktywne BT RX z telefonem → NORMAL↔LINE → brak kolizji z zatwierdzonymi regułami AVRCP 100% w LINE i wspólną normalną głośnością po wyjściu z LINE.
  - **T-LINE-002-E:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-LINE-002-F:** żądanie LINE na profilu bez capability → brak przełączenia, brak fikcyjnego `LINE` i bez niebezpiecznej zmiany wyjścia.
  - **T-LINE-002-G:** symulowany błąd inicjalizacji nowego trybu → brak fałszywego sukcesu i prawidłowy status błędu; bezpieczna próba przywrócenia poprzedniego trybu, odblokowanie wyjścia tylko po potwierdzeniu jego działania, w przeciwnym razie trwałe wyciszenie.
  - **T-LINE-002-H:** świadoma poprawna zmiana trybu powoduje wymagany pojedynczy zapis trybu, bez tworzenia lub zapisu osobnego poziomu LINE; niezapisane transjenty anti-pop nie trafiają do NVS.

- **T-LINE-002-I:** błąd przełączenia uruchamia bezpieczną próbę przywrócenia poprzedniego trybu; brak potwierdzenia poprawnego działania pozostawia wyjście wyciszone, sygnalizuje błąd, bez trzasku/skoku/PLAY.

### 14.7. WEB — 35 wymagań

#### WEB-001 — Brak wstępnie wybranej stacji po zwykłym restarcie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** nastąpiło zwykłe uruchomienie/restart urządzenia, a zgodnie z `SRC-005` aktywnym źródłem startowym jest WEB; odtwarzanie pozostaje zatrzymane na podstawie `SRC-006`.

**Zachowanie:** po starcie **żadna konkretna stacja nie jest wybrana** w aktywnym stanie WEB. PLAYER i interfejsy sterowania nie mogą prezentować historycznej stacji jako aktualnie wybranej ani sugerować, że gra. Użytkownik może jawnie wybrać stację z listy. Nie wolno niejawnie przechodzić na pierwszą lub ostatnią pozycję listy tylko dlatego, że nastąpił restart.

**Trwałość:** po zwykłym restarcie stan „wybrana stacja” jest logicznie **pusty** nawet wtedy, gdy przechowywana jest lista stacji; nie wymaga to fizycznego kasowania zapisanej historii. Podczas jednej sesji działania wybór może być utrzymywany w RAM do powrotu do WEB zgodnie z `SRC-002`. Polityka ewentualnego zapisywania historii stacji poza aktywnym wyborem jest **OTWARTA**.

**Testy akceptacyjne:**

- **T-WEB-001-A:** WEB stacja A jest wybrana → zwykły restart z WEB jako źródłem startowym → aktywnym źródłem jest WEB, stan STOP, **brak wybranej stacji**, brak rozpoczętego strumienia.
  - **T-WEB-001-B:** poprzednio wybraną stacją była pozycja 1 albo ostatnia pozycja playlisty → restart → żadna z nich nie jest automatycznie zaznaczona jako aktualny wybór.
  - **T-WEB-001-C:** WEB stacja A gra → zmiana na BT → powrót do WEB bez restartu → nadal ten sam wybór A i wznowienie LIVE zgodnie z `SRC-002`; nie stosować resetu wyboru z `WEB-001` w trakcie tej samej sesji.
  - **T-WEB-001-D:** odczyt stanu przez WWW i wyświetlacz po starcie nie pokazuje fikcyjnego aktywnego numeru/nazwy stacji; szczegółowa forma pustego pola jest zadaniem weryfikacji UI; nie zmienia zatwierdzonego braku aktywnej stacji.
  - **T-WEB-001-E:** podczas aktywnego DLNA wybrano stację WEB B dla bieżącej sesji → pełny restart ze startowym WEB → brak wybranej stacji i autoplay; trwała playlista pozostaje zachowana.

#### WEB-002 — Zmiana stacji podczas PLAY lub łączenia/buforowania WEB

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** aktywnym źródłem jest WEB, stacja A **faktycznie gra** albo łączy się/buforuje przy aktywnej intencji PLAY, a użytkownik świadomie wybiera **inną** stację B z listy w WWW lub na urządzeniu.

**Zachowanie:** przerwać odtwarzanie albo próbę A; zmienić aktywnie wybraną stację na B; **bez dodatkowego naciśnięcia PLAY** rozpocząć połączenie/odtwarzanie B. Nie łączyć, dekodować ani odtwarzać A i B jednocześnie (`SRC-001`). Nie należy traktować tego zdarzenia jak przełączenia źródła (`SRC-003`), bo `SourceId` nadal jest WEB, lecz identyfikator stacji jest inny.

**Wybór innej stacji w CONNECTING/BUFFERING:** bezpośrednie zatwierdzenie konkretnej B przy trwającym łączeniu/buforowaniu A i aktywnej intencji PLAY ma ten sam skutek zmiany wyboru i uruchomienia B co podczas PLAY; przed nową próbą anulować próbę A oraz jej timer i callbacki według mechaniki P7-A/`WEB-005`. Nie dopuszczać do równoległych strumieni ani opóźnionego powrotu A. Bez intencji PLAY wybór B nie otwiera transportu (`WEB-003`).

**Wyjątki:** przy błędzie A bezpośredni wybór innej stacji reguluje `WEB-010`, a NEXT/PREV w RETRYING lub po błędzie trwałym reguluje P19-A. Ponowne zatwierdzenie **tej samej** stacji A w STOP/PLAY określa P8-A, w ERROR/RETRYING P20-A, a w CONNECTING/BUFFERING `WEB-020`. Zachowanie po błędnej/niedostępnej B, zasady retry i prezentacji błędu oraz interakcja ze zmianami kolejności/edycją playlisty stosują odpowiednie szczegółowe wymagania. **Żaden z tych przypadków nie autoryzuje automatycznego powrotu do A.**

**Trwałość:** wybór B i stan sesji służą bieżącej pracy i powrotowi do WEB (`SRC-002`). Nie powoduje to automatycznego wyboru B po zwykłym restarcie (`WEB-001`). Zachowanie zapisanej playlisty jest niezależne od tej komendy.

**Testy akceptacyjne:**

- **T-WEB-002-A:** A gra → wybór B z WWW → A zostaje zatrzymana, B jest wybierana i uruchamiana bez osobnego PLAY; brak jednoczesnego dźwięku obu stacji.
  - **T-WEB-002-B:** A gra → wybór B na wyświetlaczu/enkoderem zgodnie z obsługą urządzenia → identyczny rezultat jak w WWW.
  - **T-WEB-002-C:** szybkie wybory A → B → C podczas PLAY → docelowo C; nie pozostają aktywne równoległe sesje A/B ani osierocone bufory (pomiar RAM w HIL).
  - **T-WEB-002-D:** po zmianie na B i przełączeniu WEB → inne źródło → WEB bez restartu obowiązuje zapamiętany wybór B (`SRC-002`), o ile nie został nadpisany nowszą komendą.
  - **T-WEB-002-E:** A jest w CONNECTING z intencją PLAY → bezpośredni wybór innej B na liście → próba/timer A są anulowane, B jest wybrana i rozpoczyna jedną próbę łączenia bez osobnego PLAY; spóźniony callback A niczego nie nadpisuje.
  - **T-WEB-002-F:** A jest w BUFFERING z intencją PLAY → bezpośredni wybór B z WWW lub urządzenia → wyłącznie B może grać, bez nakładania się buforów/dekoderów A i B; po STOP przed wyborem B pozostaje STOP bez HTTP.

#### WEB-003 — Wybór stacji przy WEB STOP nie uruchamia odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** aktywnym źródłem jest WEB i pozostaje ono w logicznym stanie **STOP**; użytkownik wybiera z listy stację B.

**Zachowanie:** ustawić B jako aktualnie wybraną stację i pokazać wybór, ale **nie** otwierać sesji strumieniowej, nie inicjalizować dekodowania i nie generować audio. Zachować STOP aż do osobnego, jawnego PLAY. Dotyczy również ponownego zatwierdzenia stacji B już wybranej w STOP (P8-A): wybór nie jest poleceniem odtwarzania.

**Wybór przy nieaktywnym WEB (P2-A):** podczas normalnej pracy, gdy inne źródło jest aktywne, wskazanie stacji B zapamiętuje B jako wybór bieżącej sesji WEB. Nie przełącza `SourceId`, nie wysyła PLAY, nie przerywa bieżącego audio i nie zmienia wcześniejszej intencji WEB. Po późniejszym świadomym powrocie do WEB obowiązuje zachowana intencja PLAY/STOP z `SRC-002`; wybór stacji w tle nie jest sam w sobie powrotem do źródła. W standby polecenia sterujące pozostają odrzucane (`PWR-003/007`).

**Wyjątki / OTWARTE:** po błędzie strumienia bezpośredni wybór **innej** stacji z listy przy zachowanej intencji PLAY podlega `WEB-010`, NEXT/PREV podlegają P19-A/`WEB-005`, a ponowne zatwierdzenie tej samej stacji w ERROR/RETRYING podlega P20-A/`WEB-020`; dokładny wygląd wyboru pozostaje kwestią UI. Nie utożsamiać stanu „brak dźwięku z powodu błędu” ze świadomym STOP.

**Trwałość:** B jest zapamiętana na czas bieżącej sesji i przy powrocie do WEB bez restartu na zasadach `SRC-002`. Zwykły restart z WEB jako startowym wraca do **braku** wybranej stacji (`WEB-001`); STOP po starcie reguluje `SRC-006`.

**Testy akceptacyjne:**

- **T-WEB-003-A:** WEB STOP → wybór B z listy WWW → B wybrana, stan STOP, brak połączenia strumieniowego i brak audio przez co najmniej okres obserwacji testowej.
  - **T-WEB-003-B:** WEB STOP → wybór B z interfejsu urządzenia → jak wyżej; jawny PLAY dopiero wtedy rozpoczyna B.
  - **T-WEB-003-C:** WEB STOP → wybór B → przejście BT → powrót WEB bez restartu → B nadal wybrana, brak PLAY (`SRC-002`).
  - **T-WEB-003-D:** WEB STOP → kilkukrotny wybór różnych stacji → nadal STOP, odtwarzana może być dopiero stacja aktualnie wskazana po nowym PLAY.
  - **T-WEB-003-E:** podczas DLNA PLAY wybór WEB B przez WWW aktualizuje wybór sesji WEB, lecz `SourceId=DLNA`, dźwięk DLNA i jego transport pozostają bez zmian; brak żądania PLAY i połączenia WEB.
  - **T-WEB-003-F:** WEB A w STOP → inne źródło aktywne → wybór WEB B → świadomy powrót do WEB daje B w STOP, bez automatycznego odtwarzania.

#### WEB-004 — PLAY, gdy nie wybrano stacji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywnym źródłem jest WEB, stan aktywnego wyboru stacji jest pusty (np. po normalnym starcie zgodnym z `WEB-001`) i użytkownik wysyła PLAY z dowolnego adaptera sterowania.

**Zachowanie:** nie otwierać sesji HTTP/streamingu i nie uruchamiać dekodera; pozostać bez audio i wystawić do wspólnego modelu UI czytelną informację, że trzeba najpierw wybrać stację. Nie wstawiać automatycznie pierwszej ani historycznej stacji. Po świadomym wskazaniu stacji odrębne PLAY będzie możliwe (`WEB-003`).

**Wyjątki / OTWARTE:** dokładny tekst, czas ekspozycji i forma komunikatu dla różnych wyświetlaczy oraz WWW (`Q-WEB-UI-EMPTY`); dla pustej playlisty obowiązuje komunikat i brak odtwarzania z `WEB-018`, a dodanie pierwszej stacji nadal wymaga jej jawnego wyboru (`WEB-019`). Szczegółowy skrót lub droga w menu do istniejącej konfiguracji WWW jest kwestią UI; precyzyjny sygnał zwrotny API i wygląd komunikatu przy wielokrotnym PLAY wymagają weryfikacji UI/adaptera; każda próba nadal nie uruchamia audio bez wyboru stacji. Nie są to wyjątki zezwalające na niejawne odtwarzanie.

**Trwałość:** brak wybranej stacji po restarcie wynika z `WEB-001`; wyświetlana prośba o wybór jest stanem nietrwałym UI. Sama nieudana komenda PLAY nie zapisuje stacji ani stanu do NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-004-A:** po starcie `SourceId=WEB`, bez stacji → PLAY z WWW → brak streamu, brak audio i informacja o konieczności wyboru.
  - **T-WEB-004-B:** analogiczny PLAY z dostępnego sprzętowego adaptera → identyczny logiczny rezultat; żaden adapter nie wybiera pierwszej stacji.
  - **T-WEB-004-C:** po nieudanym PLAY bez wyboru → wybierz B na STOP → nadal cisza → jawny PLAY uruchamia B (`WEB-003`).
  - **T-WEB-004-D:** dwukrotny PLAY bez wyboru nie uruchamia ostatnio słuchanej stacji z poprzedniego bootu ani nie zmienia źródła.

#### WEB-005 — NEXT/PREV zależy od stanu transportu WEB

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywnym źródłem jest WEB, lista zawiera odpowiednio sąsiednią stację, a bieżąca stacja jest wybrana. Zdarzenie NEXT/PREV może nadejść z dowolnego obsługiwanego adaptera.

**Zachowanie w PLAY i CONNECTING/BUFFERING:** NEXT wybiera kolejną, a PREV poprzednią stację względem aktualnego porządku playlisty; podczas rzeczywistego PLAY zatrzymuje poprzedni stream i rozpoczyna nową stację bez osobnego PLAY, tak jak `WEB-002`. Podczas CONNECTING lub BUFFERING anulować poprzednią próbę, unieważnić jej opóźnione wyniki i timer oraz wybrać sąsiednią stację; przy zachowanej intencji PLAY rozpocząć jej łączenie (P7-A). Bez intencji PLAY wybór nie uruchamia połączenia. Nigdy nie dopuszczać do równoległego połączenia, dekodowania lub odtwarzania dwóch stacji. Metadane i parametry poprzedniej stacji czyścić według `WEB-023/025`; retry nowej stacji podlega zwykłym `WEB-008/011/015`.

**Zachowanie w RETRYING i po błędzie trwałym (P19-A):** podczas RETRYING NEXT/PREV z istniejącym sąsiadem unieważniają timer, próbę i callbacki starej stacji, zmieniają wybór na sąsiednią i przy nadal aktywnej intencji PLAY rozpoczynają **jedną** próbę łączenia nowej stacji. Jej ewentualny retry podlega własnej generacji i zwykłym `WEB-008/008-A/011/015`; starego etapu retry nie przenosić na nową stację. Po rozpoznanym błędzie trwałym NEXT/PREV zmieniają **tylko wybór** i czekają na osobne świadome PLAY, także gdy sprzed błędu pozostała intencja PLAY; nie otwierać HTTP ani nie wznawiać starego retry, również po samym opuszczeniu WEB i powrocie w tej sesji (`SRC-002`). W obu przypadkach nowa stacja nie dziedziczy błędu ani metadanych/parametrów starej (`WEB-023/025`) i nie może zostać nadpisana jej spóźnionym wynikiem. Jawne wskazanie konkretnej innej stacji na liście po błędzie to odrębna akcja `WEB-010`.

**Zachowanie w STOP:** NEXT/PREV zmienia jedynie aktywny wybór sąsiedniej stacji; zachowuje STOP, nie otwiera streamu i nie odtwarza (`WEB-003`).

**Wyjątki / OTWARTE:** stan bez wybranej stacji daje no-op (`WEB-019`); P7-A rozstrzyga CONNECTING/BUFFERING, P19-A rozstrzyga RETRYING oraz NEXT/PREV po błędzie trwałym. WEB ma PLAY/STOP bez rzeczywistego PAUSE (`CTRL-006`), więc nie istnieje osobna nawigacja w potwierdzonym WEB PAUSE; jawna komenda PAUSE nie może tworzyć fikcyjnego stanu (`CORE-001`). Filtrowanie niepoprawnych pozycji i zmiany listy w trakcie nawigacji pozostają do ustalenia. Granicę NEXT na końcu listy rozstrzyga `WEB-006`, a PREV na pierwszej pozycji `WEB-017`: oba są no-op również podczas CONNECTING/BUFFERING, RETRYING i ERROR, bez anulowania bieżącej próby/timera ani uruchamiania nowej. Nie definiuje to roli NEXT/PREV przy aktywnym innym źródle; wybór konkretnej stacji przy nieaktywnym WEB reguluje P2-A i `WEB-003`.

**Trwałość:** nawigacja zmienia tylko wybór w bieżącym uruchomieniu (RAM). Nie zmienia kolejności ani zawartości trwałej playlisty i nie zastępuje `WEB-001` po reboocie. Brak zapisu NVS przy każdym naciśnięciu.

**Testy akceptacyjne:**

- **T-WEB-005-A:** wybrana B gra, ma następną C → NEXT → B zatrzymana, C wybrana i gra bez kolejnego PLAY.
  - **T-WEB-005-B:** wybrana B gra, ma poprzednią A → PREV → A zaczyna grać, bez nakładania się na B.
  - **T-WEB-005-C:** wybrana B na STOP → NEXT → wskazana C, nadal STOP, brak HTTP streamu/dekodera.
  - **T-WEB-005-D:** wybrana B na STOP → PREV → wskazana A, nadal STOP; PLAY po tym wyborze uruchamia A.
  - **T-WEB-005-E:** te same polecenia logiczne z WWW/enkodera/przycisków (tam, gdzie adapter jest dostępny) mają identyczne skutki, bez wycieków po szybkim NEXT/PREV.
  - **T-WEB-005-F:** A jest w CONNECTING z intencją PLAY, istnieje sąsiednia B → NEXT wybiera B, anuluje A i rozpoczyna łączenie B bez osobnego PLAY; spóźniony callback A nie uruchamia A ani nie nadpisuje B.
  - **T-WEB-005-G:** B jest w BUFFERING z intencją PLAY, istnieje poprzednia A → PREV wybiera A, anuluje B i rozpoczyna łączenie A; dane B nie przechodzą do A, a połączenia i dekodery nie nakładają się.
  - **T-WEB-005-H:** ostatnia stacja w CONNECTING → NEXT oraz pierwsza w BUFFERING → PREV: brak sąsiada oznacza no-op bez anulowania bieżącej próby, restartu, zawinięcia listy lub zmiany timerów (`WEB-006/017`).
  - **T-WEB-005-I:** szybkie NEXT/PREV podczas CONNECTING/BUFFERING z WWW i dostępnych adapterów prowadzą do jednej końcowej stacji i najwyżej jednej aktywnej próby; timery retry i opóźnione wyniki opuszczonych stacji nie tworzą drugiego strumienia.
  - **T-WEB-005-J:** B czeka w RETRYING z intencją PLAY, istnieje sąsiednia C → NEXT anuluje retry B i rozpoczyna łączenie C bez osobnego PLAY; dawny timer i callback B nie uruchamiają B ani nie nadpisują wyboru C.
  - **T-WEB-005-K:** B ma rozpoznany błąd trwały, zachowała się wcześniejsza intencja PLAY, istnieje poprzednia A → PREV wybiera A i czeka na świadome PLAY, bez HTTP, automatycznego retry, powrotu do B i równoległych dekoderów.
  - **T-WEB-005-L:** szybka sekwencja NEXT/PREV z RETRYING przez kilka stacji kończy się jedną wybraną stacją i najwyżej jedną aktualną próbą; każda opuszczona generacja ma anulowany timer i nie publikuje spóźnionych metadanych.
  - **T-WEB-005-M:** po trwałym błędzie B nawigacyjne NEXT wybiera C bez audio, następnie użytkownik opuszcza WEB i wraca w tej samej sesji → C nadal czeka na świadome PLAY, mimo wcześniejszej intencji PLAY; nie odżywa callback B ani retry.
  - **T-WEB-005-N:** WEB PLAY/STOP i wspólny przycisk PLAY/PAUSE stosują `CTRL-006`; jawne PAUSE nie tworzy stanu potwierdzonego PAUSE, a NEXT/PREV działają według rzeczywistego stanu PLAY, STOP, CONNECTING/BUFFERING, RETRYING lub ERROR.

#### WEB-006 — NEXT na ostatniej stacji nie zawija listy

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne WEB, aktualnie wybrana ostatnia pozycja istniejącej listy, polecenie NEXT. Dotyczy wyboru ostatniej stacji w PLAY, świadomym STOP, CONNECTING/BUFFERING (P7-A), RETRYING i po błędzie trwałym (P19-A); przypadek bez wybranej stacji pozostaje osobny.

**Zachowanie:** nie zmieniać bieżącego wyboru, nie przewijać do pierwszej stacji i nie inicjować ponownego połączenia, restartu ani dodatkowego PLAY. Jeśli ostatnia stacja gra, gra bez niepotrzebnej przerwy; jeśli jest na STOP, pozostaje na STOP; podczas CONNECTING/BUFFERING próba trwa bez anulowania i restartu, a podczas RETRYING zachowany zostaje jej dotychczasowy timer. Po błędzie trwałym NEXT nie inicjuje PLAY ani nie usuwa potrzeby świadomej akcji.

**Wyjątki / OTWARTE:** PREV na *pierwszej* stacji reguluje zatwierdzony `WEB-017` — brak zawijania oraz brak restartu. Ruch NEXT po dynamicznej zmianie playlisty zależy od tego, która pozycja jest wówczas rzeczywiście ostatnia; spójność indeksowania w trakcie edycji listy do weryfikacji.

**Trwałość:** brak modyfikacji playlisty, wybranej stacji i ustawień przez NEXT na końcu listy; nie generować zapisu NVS/Flash. Po restarcie obowiązuje `WEB-001`.

**Testy akceptacyjne:**

- **T-WEB-006-A:** lista 20 stacji, ostatnia nr 20 gra → NEXT → nadal nr 20, brak przejścia do nr 1, bez restartu strumienia.
  - **T-WEB-006-B:** ostatnia stacja nr 20 wybrana na STOP → NEXT → nadal nr 20 i STOP, brak streamu.
  - **T-WEB-006-C:** szybkie wielokrotne NEXT na ostatniej pozycji nie powodują prób połączenia z początkiem listy, nie zmieniają głośności ani źródła i nie zużywają zasobów na restart sesji.
  - **T-WEB-006-D:** po przejściu PREV z nr 20 na nr 19 (gdy istnieje) NEXT wraca do nr 20 zgodnie z `WEB-005`, bez rozpoczęcia nr 1.
  - **T-WEB-006-E:** ostatnia stacja czeka w RETRYING → NEXT jest no-op, nie zawija listy, nie anuluje retry i nie zmienia etapu/timera; po błędzie trwałym NEXT nadal nie uruchamia odtwarzania.

#### WEB-007 — Nowo wybrana stacja z błędem nie powoduje powrotu do poprzedniej

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest aktywnym źródłem; A była słyszalna; użytkownik świadomie wybiera B zgodnie z `WEB-002`; B kończy się błędem podczas próby zestawienia streamu lub rozpoczęcia dekodowania (np. brak odpowiedzi serwera).

**Zachowanie:** zakończyć strumień A przy zmianie wyboru; zachować B jako wybraną stację; nie odtwarzać A w tle i nie cofać wyboru do A; przekazać do wspólnego modelu stanu odtwarzania komunikat **B niedostępna / błąd odtwarzania**. Klasa błędu wynika z `WEB-011`: błędy trwałe → `WEB-009`, przejściowe → `WEB-008` tylko wtedy, gdy spełniono jego warunki (pierwsza przejściowo nieudana próba przy intencji PLAY podlega `WEB-015`), a nieznana klasyfikacja → początkowo kontrolowane retry P3-A. Jedynie świadoma akcja użytkownika może wybrać inne źródło lub stację.

**Wyjątki / OTWARTE:** szczegółowa treść i czas komunikatu UI; szczegółowa nazwa stanu transportu (`ERROR` / `RETRYING`) pozostaje OTWARTA, ale **intencja PLAY nie zmienia się w STOP** wskutek błędu, a bezpośredni wybór konkretnej C z listy podczas utrzymanej intencji PLAY uruchamia C (`WEB-010`). Nawigacyjne NEXT/PREV po błędzie trwałym tylko zmieniają wybór (P19-A). Nie domniemywać przywrócenia A.

**Trwałość:** wybór B i błąd dotyczą bieżącego uruchomienia (RAM). Zwykły restart czyści bieżący wybór WEB zgodnie z `WEB-001`, nie inicjuje PLAY (`SRC-006`). Nie zapisywać błędów ani prób retry do NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-007-A:** A gra → wybór B z nieodpowiadającym serwerem → A zatrzymana; wybrana B, odpowiedni stan błędu; brak powrotu A.
  - **T-WEB-007-B:** A gra → wybór B z błędem trwałym HTTP 404 → B pozostaje wybrana; brak fallbacku i dalszych prób bez nowej akcji (`WEB-009`).
  - **T-WEB-007-C:** wybór B z WWW i z lokalnego adaptera daje ten sam `SourceId=WEB`, stację B i brak automatycznego powrotu A.
  - **T-WEB-007-D:** szybkie A → B → C, podczas gdy wynik B dociera z opóźnieniem → stary błąd B nie zmienia wyboru C, nie przywraca A i nie zatrzymuje nowej sesji C.
  - **T-WEB-007-E:** przy błędzie B nie działają w tle równoległe dekodery/streamy A i B, a zasoby starej stacji są zwolnione.

#### WEB-008 — Ponawianie po przejściowej utracie połączenia z odstępami rosnącymi

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB ma ważną wybraną stację, która już grała w tym uruchomieniu, intencja PLAY nadal obowiązuje, połączenie zostało przerwane błędem uznanym za **przejściowy**. Przykład potwierdzony wcześniejszym `SRC-004-B`: utrata Wi-Fi podczas WEB PLAY.

**Zachowanie:** zachować WEB i stację, udostępnić stan odzyskiwania, ponawiać **tylko jedną** próbę połączenia naraz z narastającym interwałem, po odzyskaniu łączyć się ze **współczesnym LIVE**, bez odtwarzania zaległego bufora. Gdy nie ma sensu otwierać TCP (np. Wi-Fi nadal offline), nie prowadzić agresywnej pętli; nie blokować WWW, wejść fizycznych i Watchdoga. Każda próba dotyczy wyłącznie wciąż aktualnego źródła, stacji i intencji użytkownika.

**Wyjątki:** błąd sklasyfikowany jako trwały (`WEB-009`, `WEB-011`) nie jest retry'owany; WEB nie ma potwierdzonego PAUSE (`CTRL-006`). Błąd o nieznanej klasyfikacji początkowo wchodzi w kontrolowane retry według P3-A i `WEB-011`, dopóki obowiązuje intencja PLAY. `WEB-011` definiuje katalog podstawowych odpowiedzi HTTP i awarii sieciowych. Jeśli WEB zostało wybrane po raz pierwszy już niedostępne i nigdy nie odtwarzało, automatyczne ponawianie błędu **przejściowego przy intencji PLAY** określa `WEB-015`.

**Trwałość:** stan retry, liczniki i timery tylko w **RAM**; zerowane przez restart i bez automatycznego PLAY po uruchomieniu (`SRC-006`). Bez cyklicznych zapisów do Flash/NVS.

**Testy akceptacyjne:**

- **T-WEB-008-A:** grająca A traci Wi-Fi → kolejne próby nie występują w ciasnej pętli; zachowują kolejność odstępów `WEB-008-A`. Tolerancję schedulerową raportować oddzielnie i nie maskować prób wykonanych przed terminem.
  - **T-WEB-008-B:** Wi-Fi wraca, A jest osiągalna → A automatycznie wraca na LIVE bez ponownego PLAY, źródło i wybór bez zmian.
  - **T-WEB-008-C:** w trakcie oczekiwania na retry naciśnięto STOP → po powrocie sieci A nie uruchamia się.
  - **T-WEB-008-D:** w trakcie oczekiwania zmieniono źródło lub stację → spóźnione zdarzenie nie uruchamia dawnej A i nie zmienia wyboru.
  - **T-WEB-008-E:** podczas wielokrotnych awarii i wznowień działają WWW/przyciski oraz watchdog, bez narastania heap, przecieków gniazd i równoległych decoderów (pomiar HIL).
  - **T-WEB-008-F:** restart/standby w czasie retry → po wybudzeniu/startcie nie ma zaległego autoplay (`SRC-006`, `PWR-001`).

#### WEB-009 — Trwały błąd streamu wstrzymuje automatyczne próby

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** przy próbie odtwarzania WEB występuje **rozpoznany błąd trwały** (co najmniej dwa wskazane wyżej przykłady). Urządzenie zachowuje aktywne źródło WEB oraz stację, której dotyczył błąd.

**Zachowanie:** zakończyć nieskuteczną sesję, zwolnić gniazda/bufory/dekoder, pokazać czytelny błąd i utrzymać brak dźwięku. Zgodnie z META-A/P6-A wyczyścić pola bieżącego utworu i parametrów audio, lecz zachować w osobnym polu wybór/nazwę stacji i widoczny komunikat błędu; wcześniejsze zachowanie metadanych podczas przejściowego retry nie przedłuża się na ten stan. Nie stosować automatycznego `WEB-008` dla tej próby. Świadome PLAY może ponowić próbę tej samej stacji. Bezpośredni, świadomy wybór **konkretnej innej** stacji przy nadal aktywnej intencji PLAY uruchamia ją według `WEB-010`, a po wcześniejszym STOP zmienia tylko wybór (`WEB-003`). Nawigacyjne NEXT/PREV po błędzie trwałym **zawsze zmieniają tylko wybór i czekają na osobne PLAY** (P19-A), bez automatycznego zastosowania reguły `WEB-010`.

**Wyjątki / OTWARTE:** klasy błędów HTTP, TLS i podstawowych błędów danych określa `WEB-011`; błąd o nieznanej klasyfikacji początkowo podlega P3-A, natomiast szczegółowy komunikat UI pozostaje do dopracowania. WEB nie ma potwierdzonego PAUSE (`CTRL-006`). Bezpośredni wybór innej stacji po błędzie reguluje `WEB-010`, a NEXT/PREV P19-A/`WEB-005`. Samo odzyskanie Wi-Fi nie może uruchomić wcześniej trwale błędnej stacji bez nowej decyzji użytkownika.

**Trwałość:** `ERROR` i blokada automatycznego retry są stanem **runtime/RAM**; po restarcie i tak nie ma wybranej stacji WEB (`WEB-001`) ani autoplay (`SRC-006`). Trwała playlista nie jest usuwana ani modyfikowana przez awarię.

**Testy akceptacyjne:**

- **T-WEB-009-A:** serwer zwraca `HTTP 404` → WEB bez dźwięku, błąd widoczny, brak kolejnych prób połączenia bez nowej akcji użytkownika.
  - **T-WEB-009-B:** serwer zwraca poprawne HTTP, ale dane nieodtwarzalne → zatrzymanie dekodera, błąd i brak pętli retry.
  - **T-WEB-009-C:** po takim błędzie jawny PLAY ponawia próbę tej samej, nadal wybranej stacji; po kolejnej odpowiedzi 404 znów zatrzymuje próby.
  - **T-WEB-009-D:** po bezpośrednim wyborze innej stacji stary błąd i spóźnione wyniki starego URL nie zmieniają nowego wyboru; start przy intencji PLAY/STOP określa `WEB-010`, a nawigacyjne NEXT/PREV po błędzie trwałym czekają na osobne PLAY (P19-A).
  - **T-WEB-009-E:** ponowny dostęp do Wi-Fi sam w sobie nie uruchamia strumienia, który miał już rozpoznany błąd trwały.
  - **T-WEB-009-F:** URL i lista stacji pozostają zapisane; błąd nie powoduje niezamierzonych zapisów i usunięć danych.
  - **T-WEB-009-G:** WEB gra z potwierdzonymi danymi utworu i kodeka → rozpoznany końcowy błąd bez STOP → pola bieżącego audio są puste, osobna nazwa wybranej stacji i błąd pozostają widoczne; spóźnione metadata nie przywracają starego utworu.

#### WEB-010 — Bezpośredni wybór innej stacji po błędzie przy zachowanej intencji PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest aktywne; istnieje bieżący, ważny wybór B z błędem transportu/dekodowania; użytkownik **bezpośrednio wskazuje konkretną inną stację C na liście**. Błąd B nie jest równoważny jawnemu STOP. Nawigacyjne NEXT/PREV podczas RETRYING i po błędzie trwałym mają osobną semantykę P19-A/`WEB-005`.

**Zachowanie:** zakończyć/wyczyścić sesję B, anulować jej retry, zapamiętać C jako bieżący wybór i — jeżeli intencja użytkownika to PLAY — **od razu** zestawić sesję C, bez osobnego PLAY. Nowy wybór otrzymuje nowy identyfikator/generację zdarzenia; spóźniony callback B nie może zmienić stanu C. Ani A, ani B nie mogą pozostać aktywnym audio w tle (`SRC-001`, `SRC-002`, `WEB-007`).

**Wyjątki:** jeżeli użytkownik nacisnął STOP przed wyborem C, C zostaje wybrana, ale nie odtwarza (`WEB-003`). Jeżeli C również zgłasza błąd, obowiązują `WEB-007`, `WEB-009`, `WEB-011`. NEXT/PREV po błędzie trwałym zmieniają tylko wybór i wymagają osobnego PLAY (P19-A); podczas RETRYING anulują starą próbę i przy intencji PLAY rozpoczynają łączenie sąsiada. Brak sąsiedniej stacji zachowuje bieżący stan (`WEB-006/017`). Ponowne zatwierdzenie tej samej stacji w ERROR/RETRYING nie jest wyborem C i podlega P20-A/`WEB-020`; w PLAY/STOP działa P8-A. WEB nie ma potwierdzonego PAUSE (`CTRL-006`).

**Trwałość:** wybór B/C, błąd i intencja PLAY/STOP są stanem **RAM** dla tej sesji; nie zapisuje się ich do NVS na skutek błędu. Po restarcie nie ma wybranej stacji i autoplay (`WEB-001`, `SRC-006`). Playlisty i ustawienia pozostają niezmienione.

**Testy akceptacyjne:**

- **T-WEB-010-A:** A PLAY → B HTTP 404 → bezpośredni wybór sprawnej C z listy przy zachowanej intencji PLAY → C jest wybrana i zaczyna grać bez osobnego PLAY; brak powrotu do A.
  - **T-WEB-010-B:** A PLAY → B HTTP 404 → jawny STOP → wybór C → brak odtwarzania; dopiero PLAY uruchamia C.
  - **T-WEB-010-C:** A PLAY → B timeout/retry → bezpośredni wybór C z listy → retry B zostaje anulowany, C startuje, nie pojawia się spóźniony B.
  - **T-WEB-010-D:** te same efekty przy bezpośrednim wskazaniu C przez WWW i lokalny adapter; tylko jeden aktywny stream i dekoder.
  - **T-WEB-010-E:** po błędzie B stan/wybór są widoczne na PLAYER, ale sama awaria B nie nadpisuje intencji PLAY na STOP; dopiero jawny STOP ją zmienia.
  - **T-WEB-010-F:** po trwałym błędzie B bezpośredni wybór C z listy przy intencji PLAY uruchamia C, lecz NEXT/PREV do tej samej sąsiedniej C tylko ją zaznacza i czeka na świadome PLAY; oba warianty izolują callbacki B.

#### WEB-008-A — Dokładny odstęp pomiędzy kolejnymi próbami retry

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** występuje sytuacja spełniająca `WEB-008` (przerwana sesja WEB wcześniej rzeczywiście grała, a użytkownik wciąż chce PLAY), `WEB-015` (pierwszy nieudany start) albo P3-A (błąd WEB o jeszcze nieznanej klasyfikacji przy intencji PLAY), na aktualnym źródle i stacji.

**Zachowanie:** pierwszy timer uruchomić od wykrycia awarii; następne od zakończenia poprzedniej **nieudanej** próby. N-ty odstęp to kolejno: 2, 5, 10, 30, 60, 60, ... sekund. Nie otwierać dwóch jednoczesnych połączeń; nie wykonywać próby przed zaplanowanym czasem. Oczekiwanie nie blokuje pętli głównej, transportu innych źródeł, WWW/klawiszy ani watchdoga. Każda próba dotyczy aktualnej generacji stacji. Gdy Wi-Fi nie działa, wolno odroczyć TCP i zachować harmonogram zamiast próbować agresywnie.

**Wyjątki:** świadome PLAY w oczekiwaniu na retry wyzwala pojedynczą natychmiastową próbę według P5-A/`WEB-014`, bez zerowania aktualnego etapu harmonogramu; po jej niepowodzeniu następny automatyczny termin wynika z tego samego postępu sekwencji. `Retry-After` dla odpowiedzi `429` lub `503` może nakazać **dłuższe** oczekiwanie (`WEB-011`) i nie jest omijane przez PLAY. STOP, zmiana źródła lub stacji, standby i restart natychmiast anulują timery. Błąd trwały wyłącza retry. Opóźnienia wynikające z niedostępności CPU/sieci mogą wydłużyć realny termin, nie mogą go skrócić. Dokładna tolerancja schedulerowa pozostaje OTWARTA (`Q-WEB-RETRY-EDGE`). Pierwszy przejściowo nieudany start przy intencji PLAY określa `WEB-015`, a reset backoff po krótkim wznowieniu `WEB-016`.

**Trwałość:** liczniki, termin następnej próby i generacja sesji wyłącznie w **RAM**; restart zeruje je bez PLAY (`SRC-006`). Bez zapisu Flash/NVS przy kolejnych próbach.

**Testy akceptacyjne:**

- **T-WEB-008-A1:** nieustannie niedostępny stream, uprzednio grający → w logach czasu brak prób przed 2, 5, 10, 30, 60, 60 sekund od odpowiedniego zakończenia próby.
  - **T-WEB-008-A2:** po sześciu i kolejnych nieudanych próbach odstęp nie spada poniżej 60 s.
  - **T-WEB-008-A3:** HTTP 429 `Retry-After: 120` → następna próba nie wcześniej niż po 120 s i nie wcześniej niż reguła bazowa; następny timer bez zaległego szturmu żądań.
  - **T-WEB-008-A4:** STOP/standby/zmiana stacji tuż przed terminem retry → brak żądania w starym URL.
  - **T-WEB-008-A5:** co najmniej dwie pełne serie awarii i powrotu — brak nakładania sesji, przywieszenia wejść, przyrostu liczby gniazd czy zapisów NVS na każdy retry.

#### WEB-011 — Klasyfikacja błędów i polityka ponawiania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktualna próba odtwarzania WEB kończy się błędem rozpoznanym albo o nieznanej jeszcze klasyfikacji; klasyfikacja powinna bazować na faktycznej odpowiedzi, a nie samym braku dźwięku przed zapełnieniem bufora.

**Przejściowe — kwalifikują się do `WEB-008` przy spełnionych warunkach:** chwilowy brak Wi-Fi / DNS timeout / brak odpowiedzi DNS, timeout TCP/HTTP, reset połączenia, przerwa odczytu danych, serwer niedostępny; HTTP `408`, `429`, `500`–`599` (w tym `500`, `502`, `503`, `504`). Przejściowy brak kompletnych danych HLS/playlisty albo chwilowe niedopełnienie bufora nie są automatycznie błędem trwałym. Ponawiać wyłącznie zgodnie z `WEB-008-A` i przy zachowanej intencji PLAY.

**Trwałe — bez samoczynnego retry (`WEB-009`):** HTTP `400`–`499` **oprócz `408` i `429`** (w szczególności `401`, `403`, `404`, `410`); niepoprawny / niedozwolony URL lub protokół, błędna docelowa lokalizacja przekierowania, cykl / zbyt wiele przekierowań; pewny błąd weryfikacji certyfikatu TLS lub polityki bezpieczeństwa, jednoznacznie nieobsługiwany kodek/kontener, poprawnie pobrany, lecz nierozpoznawalny materiał lub playlista. Nie kwalifikować formatu wyłącznie na podstawie pojedynczego nagłówka `Content-Type`, jeśli realny strumień da się poprawnie rozpoznać.

**Specjalne statusy:** HTTP `429` i `503` z prawidłowym `Retry-After` muszą poczekać **co najmniej maksimum** z podstawowego odstępu `WEB-008-A` oraz opóźnienia wskazanego przez serwer (liczba sekund lub data HTTP, jeśli zegar jest wiarygodny). Niepoprawny lub niemożliwy do wiarygodnej interpretacji `Retry-After` ignorujemy i stosujemy normalny backoff. Brak danych mediów przy prawidłowej odpowiedzi (np. `204`) nie może uruchomić gorącej pętli; jeśli po weryfikacji kontekstu błąd pozostaje nierozpoznany, początkowo stosuje się kontrolowane retry P3-A, a rozpoznanie błędu trwałego kończy ten tryb.

**Zachowanie UI:** aktualna stacja pozostaje wybrana (`WEB-007`); model PLAYER odróżnia „ponawiam” od „błąd trwały / czekam na PLAY”. Dokładne napisy, timeouty widoku i ikony pozostają OTWARTE, bez wymogu długich logów na OLED.

**Nieznana klasyfikacja (P3-A):** jeśli przyczyny błędu WEB nie rozpoznano, początkowo traktować ją jak przejściową przy zachowanej intencji PLAY. Pierwszą próbę zaplanować po 2 s od wykrycia błędu, następne po 5, 10, 30, 60 s od zakończenia poprzedniej nieudanej próby, potem co 60 s (`WEB-008-A`). Jedna próba naraz, bez gorącej pętli. Jawny STOP i późniejsze rozpoznanie błędu trwałego kończą ten tryb i anulują oczekujące próby; zmiana źródła/stacji, standby i restart zachowują reguły anulowania z `WEB-008-A`. Reguły ręcznego PLAY podczas oczekiwania (`WEB-014`), pierwszej nieudanej próby (`WEB-015`), 30 s stabilnego odtwarzania (`WEB-016`) i timeoutu zastoju (`WEB-013`) pozostają obowiązujące, łącznie z ich otwartymi szczegółami.

**Wyjątki i bezpieczeństwo:** brak pamięci, błąd wewnętrzny/flash lub uszkodzony stan nie jest traktowany jak zwykły timeout sieci; przerwać bieżącą sesję, zwolnić zasoby i zgłosić problem bez agresywnego retry. Nie oznaczać nieznanej przyczyny jako trwałej wyłącznie z powodu jednego chwilowego braku danych. Przy pierwszym PLAY stacji, która jeszcze nigdy nie grała, automatyczny retry błędów przejściowych został **ZATWIERDZONY** w `WEB-015`; nie rozszerza to retry na błędy trwałe.

**Trwałość:** klasyfikacja pojedynczej awarii, termin próby, komunikat i blokada retry są **RAM**, nie zapisują się do NVS/Flash; wybór stacji pozostaje w RAM bieżącej sesji, a trwała playlista bez zmian; restart nie przywraca aktywnego wyboru ani PLAY (`WEB-001`, `SRC-006`).

**Testy akceptacyjne:**

- **T-WEB-011-A:** odtwarzana WEB traci Wi-Fi, po czym je odzyskuje → backoff i odzyskanie LIVE, bez ręcznego PLAY.
  - **T-WEB-011-B:** HTTP 500/502/503/504 w czasie odtwarzania → przejściowy, timer `WEB-008-A`, brak pętli połączeń.
  - **T-WEB-011-C:** HTTP 404/410/401/403 → trwały, brak automatycznych prób po błędzie, pozostaje wybrana stacja.
  - **T-WEB-011-D:** HTTP 408/429, w tym 429 z `Retry-After`, → tylko dozwolony retry po poprawnym odstępie; kontrola brakujących lub błędnych nagłówków.
  - **T-WEB-011-E:** pewny błąd certyfikatu, nieobsługiwany kodek i redirect loop → brak retry; komunikat oraz zwolnienie zasobów.
  - **T-WEB-011-F:** częściowo dostarczona playlista HLS i chwilowy underrun bufora → nie są automatycznie kwalifikowane jako trwałe; nie blokują źródła fałszywym ERROR.
  - **T-WEB-011-G:** wywołanie STOP w trakcie dozwolonego retry → brak kolejnego połączenia i brak audio; zachowuje playlistę.
  - **T-WEB-011-H:** uszkodzenie/awaria wewnętrzna → brak agresywnego retry i kontrolowane zwolnienie zasobów; wymagany raport w HIL, bez symulowania stanu tylko na podstawie HTTP.
  - **T-WEB-011-I:** WEB PLAY zgłasza błąd o nieznanej klasyfikacji → wybrana stacja pozostaje, wstępnie RETRYING; próby nie wcześniej niż po 2/5/10/30/60 s, potem co 60 s, zawsze pojedynczo.
  - **T-WEB-011-J:** przy nierozpoznanym błędzie WEB oczekuje na retry → STOP przed terminem → timer zostaje anulowany; brak kolejnego połączenia i dźwięku.
  - **T-WEB-011-K:** po początkowym retry nieznanego błędu nowa wiarygodna diagnoza wykazuje błąd trwały → anulować dalsze próby i pokazać błąd według `WEB-009`; wybrana stacja pozostaje, pola bieżącego audio zgodne z META-A.
  - **T-WEB-011-L:** pierwsze PLAY wcześniej niesłuchanej stacji kończy się błędem nieznanej klasyfikacji, także przy odpowiedzi bez danych mediów → kontrolowany harmonogram P3-A bez gorącej pętli; po 30 s stabilnego audio kolejna awaria zaczyna od 2 s (`WEB-015/016`).

#### WEB-012 — PLAYER rozróżnia „Łączenie…” i „Buforowanie…” przed rozpoczęciem dźwięku

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=WEB`, poprawnie wybrana stacja i bieżąca próba uruchomienia PLAY; tor audio nie rozpoczął jeszcze odtwarzania. „Łączenie…” odpowiada zestawianiu transportu/źródła, „Buforowanie…” — oczekiwaniu na wystarczające poprawne dane do uruchomienia audio. Obie nazwy są wartościami **wspólnego modelu stanu**, a nie niezależnymi stanami poszczególnych wyświetlaczy.

**Zachowanie:** aktualizować PLAYER i odpowiedni stan udostępniany przez WWW na podstawie rzeczywistej fazy bieżącej sesji. Samo otrzymanie odpowiedzi HTTP, metadanych lub pierwszych bajtów nie wystarcza do pokazania „gra”, jeśli dźwięk jeszcze się nie rozpoczął. Po rozpoczęciu rzeczywistego odtwarzania usunąć komunikat przejściowy; wyświetlać normalną zawartość PLAYER.

**Wyjątki i OTWARTE:** po STOP/zmianie źródła/anulowaniu próby stary komunikat nie może pozostać. Trwały błąd przechodzi do prezentacji błędu (`WEB-009`), odzyskiwanie do właściwego stanu retry (`WEB-008`); dokładny napis w fazie retry, animacja, zachowanie przy braku wyświetlacza i skróty dla małych OLED — **OTWARTE**, ale znaczenie stanu pozostaje wspólne. WEB nie udostępnia potwierdzonego PAUSE (`CTRL-006`). Nie utożsamiać buforowania ze stanem błędu i nie zamieniać go w nieuzasadnione automatyczne STOP.

**Trwałość:** stan `CONNECTING`/`BUFFERING` wyłącznie w **RAM** dla bieżącej sesji. Bez zapisu do NVS/Flash; po restarcie i standby nie przywracać starego komunikatu ani PLAY (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-WEB-012-A:** po PLAY na wolno odpowiadającej stacji, przed TCP/HTTP READY PLAYER pokazuje znaczeniowo „Łączenie…”, nie fałszywe „gra”.
  - **T-WEB-012-B:** po połączeniu, gdy prawidłowe dane jeszcze nie wystarczają do audio, PLAYER pokazuje „Buforowanie…”, następnie po realnym starcie audio przechodzi do normalnego PLAY.
  - **T-WEB-012-C:** po STOP w trakcie buforowania brak audio, komunikat znika; spóźniona odpowiedź ze starej sesji go nie przywraca.
  - **T-WEB-012-D:** przy zmianie WEB A → B w trakcie łączenia ani nazwa A, ani stan A nie nadpisują bieżącego PLAYER B; identyczna semantyka przez WWW i fizyczne adaptery.
  - **T-WEB-012-E:** 404/nieobsługiwany kodek podczas próby zmienia stan na błąd zgodnie z `WEB-009`, bez bezterminowego „Buforowanie…”.

#### WEB-013 — Wykrywanie zawieszenia strumienia: 10 s bez postępu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** stacja już weszła w fazę odtwarzania / pobierania danych mediów; `SourceId=WEB`, intencja PLAY i bieżący transport jest ustanowiony. Mierzyć czas monotoniczny od ostatniego rzeczywistego postępu danych mediów, a nie od zdarzeń keep-alive lub samej obecności gniazda.

**Zachowanie:** gdy minie **10 s bez istotnego postępu mediów**, uznać transmisję za zawieszoną i przejść do kontrolowanego odzyskania zgodnego z `WEB-008`, `WEB-008-A`, `WEB-011`, bez blokowania CORE. Zakończyć starą generację połączenia i zwolnić jej zasoby przed nową próbą; nie utrzymywać dwóch dekoderów/streamów. Jeśli w istniejącym buforze są jeszcze kompletne, poprawne ramki dające się odtworzyć, **nie ucinać ich wyłącznie dlatego, że sieć chwilowo milczy**; opróżnianie takiego bufora i dokładny punkt cleanup muszą chronić przed fałszywym restartem. Sam brak słyszalnego dźwięku (np. cisza w materiale) nie jest dowodem braku postępu transmisji.

**Wyjątki i OTWARTE:** ten próg dotyczy **zastoju po ustanowieniu transmisji**, a nie automatycznie całkowitego czasu pierwszego DNS/TCP/TLS połączenia; początkowe timeouty transportu mogą mieć osobne limity (**OTWARTE**). Nie uznawać za postęp samych pingów, metadanych bez mediów ani pozornej aktywności TCP. Złożone HLS/playlisty, pauzy w pobieraniu segmentów i precyzyjny warunek `buffer-drained` dla zamknięcia starej sesji wymagają HIL; nie można arbitralnie zakładać, że wszystkie strumienie mają takie same buforowanie. STOP, zmiana źródła lub standby ma pierwszeństwo i anuluje retry.

**Trwałość:** licznik czasu i informacja o zastoju wyłącznie w **RAM**; każda nowa sesja mediów ma własny punkt odniesienia, bez zapisu NVS/Flash. Po restarcie brak auto-PLAY (`SRC-006`).

**Testy akceptacyjne:**

- **T-WEB-013-A:** po rozpoczęciu odtwarzania symulować otwarte TCP bez dalszych bajtów mediów i z opróżnionym buforem → po **10 s** bez postępu uruchamia się ścieżka odzyskiwania.
  - **T-WEB-013-B:** ciągły poprawny dopływ danych co krócej niż 10 s → brak fałszywego wykrycia zastoju; licznik bezczynności resetuje rzeczywisty postęp mediów.
  - **T-WEB-013-C:** otwarte TCP przesyła wyłącznie keep-alive / nieistotne bajty → nie przedłuża nieskończenie czasu bez danych mediów.
  - **T-WEB-013-D:** brak nowych bajtów, ale odtwarzacz posiada kompletne ramki w buforze → brak przedwczesnego ucięcia poprawnego dźwięku; po opróżnieniu bufora obsługa zastoju nie prowadzi do pętli ani ponownego użycia starej sesji.
  - **T-WEB-013-E:** w czasie 10-sekundowego oczekiwania STOP/zmiana źródła/restart → brak spóźnionego retry; wejścia, WWW i watchdog pozostają responsywne.
  - **T-WEB-013-F:** przy zastoju i klasyfikacji błędu przejściowego następne podejście respektuje `WEB-008-A` (nie odbywa się natychmiast w agresywnej pętli).

#### WEB-014 — Jawne PLAY natychmiast rozpoczyna próbę podczas oczekiwania na retry

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wybrana stacja WEB, zachowana intencja PLAY, aktywny stan oczekiwania na retry; przyczyna przejściowa i **brak obowiązującego dłuższego ograniczenia `Retry-After`**. Zdarzenie pochodzi z któregokolwiek wspólnego adaptera sterowania.

**Zachowanie:** unieważnić oczekujący timer dla starej próby, uruchomić **jedną** nieblokującą próbę możliwie natychmiast po komendzie PLAY; nie utrzymywać jednocześnie dwóch sesji. Jeśli połączenie właśnie jest w trakcie próby, PLAY nie może utworzyć kolejnej równoległej próby. Ręczne PLAY **nie zeruje aktualnego etapu** sekwencji 2/5/10/30/60 s. Jeśli ta ręczna próba się nie powiedzie, zalicza się jako nieudaną próbę bieżącej sekwencji: kolejny automatyczny odstęp jest następnym etapem, liczonym od zakończenia ręcznej próby, a nie od anulowanego terminu; nigdy nie uruchamia się zaległa próba starego timera. Jeśli próba powiedzie się tylko na krótko, dalszy postęp reguluje `WEB-016`; dopiero 30 s stabilnego audio resetuje historię.

**Wyjątki:** aktywne serwerowe `Retry-After` z `WEB-011` **nie może zostać ominięte przez PLAY**; wtedy pokazać oczekiwanie/limit, bez zapętlenia prób. Ponowne zatwierdzenie tej samej stacji na ekranie wyboru w RETRYING nie jest komendą PLAY i nie zmienia timera ani etapu (P20-A, `WEB-020`). Przy fizycznym braku połączenia Wi-Fi wolno natychmiast zażądać nieblokującego odzyskania łączności; nie wolno sztucznie twierdzić, że TCP połączył się z niedostępną siecią. Błędy trwałe obsługuje `WEB-009`: jawne PLAY pozwala na świadomą ponowną próbę, lecz nie uruchamia samoczynnego zapętlenia retry. STOP, zmiana źródła, standby i restart wygrywają z opóźnionymi callbackami.

**Trwałość:** ręczne wymuszenie, timery i generacja próby wyłącznie w **RAM**; bez dodatkowych zapisów do NVS/Flash. Po restarcie nie kontynuować retry (`SRC-006`), po standby nie wznawiać bez nowego PLAY (`PWR-001`).

**Testy akceptacyjne:**

- **T-WEB-014-A:** po awarii WEB trwa odliczanie 30 s → jawne PLAY przed terminem wywołuje nową próbę bez odczekania reszty 30 s.
  - **T-WEB-014-B:** w wyniku ręcznego PLAY poprzedni timer nie uruchamia **drugiego** równoległego połączenia w dawnym terminie.
  - **T-WEB-014-C:** PLAY w trakcie już wykonywanej próby nie tworzy dwóch połączeń i nie powoduje wycieku gniazd/buforów.
  - **T-WEB-014-D:** HTTP 429 `Retry-After: 120` → ręczne PLAY nie otwiera nowego połączenia przed dopuszczonym terminem; UI wskazuje ograniczenie.
  - **T-WEB-014-E:** PLAY przy odłączonym Wi-Fi nie blokuje przycisków/WWW/Watchdoga, a próby TCP nie przechodzą w ciasną pętlę.
  - **T-WEB-014-F:** STOP/standby/restart tuż po ręcznym PLAY nie uruchamia zaległego dźwięku ze starego callbacku.
  - **T-WEB-014-G:** przy oczekiwaniu na odstęp 30 s ręczne PLAY uruchamia jedną próbę od razu; po jej niepowodzeniu kolejny automatyczny odstęp wynosi 60 s od zakończenia próby, a nie 2 s ani resztę anulowanych 30 s.
  - **T-WEB-014-H:** kilka ręcznych PLAY w tym samym oknie oczekiwania lub podczas już trwającej próby nie tworzy prób równoległych, duplikatów timerów ani serii przyspieszonych połączeń; historia backoff pozostaje na osiągniętym etapie.
  - **T-WEB-014-I:** ręczne PLAY w oczekiwaniu na retry pod ograniczeniem `Retry-After` nie otwiera połączenia przed dozwolonym terminem i nie resetuje etapu; po ustaniu ograniczenia działa pojedyncza próba zgodna z harmonogramem.
  - **T-WEB-014-J:** podczas RETRYING ponowne zatwierdzenie tej samej stacji na ekranie wyboru nie działa jak ręczne PLAY; dopiero osobna komenda PLAY wywołuje pojedynczą próbę zgodną z P5-A, bez obejścia `Retry-After` lub resetu etapu.

#### WEB-015 — Automatyczne ponawianie przejściowego błędu także przed pierwszym dźwiękiem

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest aktywne; istnieje wybrana stacja i bieżąca **intencja PLAY** (jawne PLAY lub wybór nowej stacji przy utrzymanej intencji PLAY zgodnie z `WEB-002`/`WEB-010`); pierwsza próba kończy się błędem sklasyfikowanym jako **przejściowy** według `WEB-011`. Nie wymaga się, by aktualny URL kiedykolwiek wcześniej zagrał.

**Zachowanie:** pozostawić stację wybraną i intencję PLAY; po każdej nieudanej próbie dokonać jednego kontrolowanego cleanupu i zaplanować kolejną: **2, 5, 10, 30, 60, potem co 60 sekund**, z uwzględnieniem dłuższego poprawnego `Retry-After` (`WEB-011`). Działanie nieblokujące i bez równoległych połączeń; fazę łączenia/buforowania pokazać przez wspólny model (`WEB-012`), a oczekiwanie na retry nie może udawać odtwarzania.

**Wyjątki:** dla HTTP 404/410, pewnego nieobsługiwanego formatu, błędnego URL i innych błędów **trwałych** obowiązuje `WEB-009` — bez automatycznych prób. Brak wybranej stacji oznacza `WEB-004` — komunikat o wyborze, bez retry. Gdy stan jest STOP, wybór stacji nie uruchamia próby (`WEB-003`). Jawne STOP, zmiana źródła, standby/restart lub wybór innej stacji unieważniają retry poprzedniej generacji; nowa stacja podlega własnej intencji PLAY i klasyfikacji. Nie określa to automatycznego startu innego źródła, np. DLNA (`SRC-007`). Ręczne PLAY w oczekiwaniu na retry reguluje `WEB-014`.

**Trwałość:** wybrana stacja, intencja PLAY, generacja sesji, licznik i czas retry są stanem **RAM** w obecnej sesji; retry nie zapisuje NVS/Flash. Po restarcie nie ma wybranej stacji ani autoplay (`WEB-001`, `SRC-006`). Nie modyfikować trwałej playlisty wskutek błędu.

**Testy akceptacyjne:**

- **T-WEB-015-A:** po starcie WEB wybierz A na STOP, następnie PLAY; A zwraca timeout na pierwszej próbie → A zostaje wybrana, następuje retry po 2 s, 5 s, 10 s itd. bez ponownego PLAY.
  - **T-WEB-015-B:** A jeszcze nie grała, pierwsza próba zwraca 404 → informacja o błędzie i **zero** automatycznych kolejnych prób.
  - **T-WEB-015-C:** A jest na STOP, wybór B z błędnym/nieosiągalnym URL → brak próby i brak retry aż do PLAY.
  - **T-WEB-015-D:** A gra → wybór B → B na pierwszej próbie zwraca 503 → B pozostaje wybrana, A nie wraca, retry B respektuje harmonogram i ewentualne `Retry-After`.
  - **T-WEB-015-E:** podczas pierwszego retry B naciśnij STOP albo przełącz źródło → brak spóźnionego uruchomienia B i brak podwójnych sesji.
  - **T-WEB-015-F:** nowa stacja w końcu zaczyna odtwarzanie po kilku błędach → prawidłowe przejście `RETRYING` → `CONNECTING`/`BUFFERING` → rzeczywisty PLAY, bez narastania heap, gniazd ani zapisów NVS per próba.

#### WEB-016 — Reset sekwencji retry po 30 sekundach stabilnego odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** podczas aktualnej intencji PLAY WEB co najmniej jedna próba ponowienia/odzyskania poprzedziła wznowienie prawidłowego audio. Mierzyć monotoniczny czas ciągłego, rzeczywistego odtwarzania, a nie od samego TCP connect, odpowiedzi HTTP, metadanych czy wejścia w BUFFERING.

**Zachowanie:** po **30 s** ciągłego sukcesu zresetować licznik retry do początkowego stopnia; przy **następnej** przejściowej awarii pierwszy termin wynosi 2 s. Gdy audio ponownie zaniknie **przed upływem 30 s**, nie resetować backoff do 2 s; zachować jego dotychczasowy postęp i dalej używać rosnącej sekwencji, bez agresywnego cyklu 2-sekundowego. Pomiar stabilności rozpoczyna się od nowa po kolejnym rzeczywistym wznowieniu.

**Wyjątki:** świadome STOP, zmiana stacji/źródła, standby lub restart kończą dotychczasową generację i jej runtime licznik (`WEB-008`, `SRC-006`, `PWR-001`); nowa, świadomie rozpoczęta sesja ma własny licznik. Błąd trwały wyłącza automatyczny retry (`WEB-009`). Ręczne PLAY przy trwającym backoff nie może tworzyć równoległych sesji i nie resetuje osiągniętego etapu (`WEB-014`, P5-A). Czas w BUFFERING, w którym realne odtwarzanie nie trwa, nie jest zaliczany do 30 s.

**Trwałość:** licznik retry, próg stabilności i timery wyłącznie w **RAM**; bez dodatkowych zapisów do NVS/Flash. Restart nie zapamiętuje fazy backoff ani nie wznawia PLAY.

**Testy akceptacyjne:**

- **T-WEB-016-A:** po kilku nieudanych próbach zaczyna grać A, po 2 s odtwarzanie znów zanika → następny odstęp nie wraca bezwarunkowo do początkowych 2 s.
  - **T-WEB-016-B:** po wznowieniu A gra nieprzerwanie przez pełne 30 s → licznik jest resetowany; następna awaria ma pierwszą próbę po 2 s.
  - **T-WEB-016-C:** HTTP odpowiedziało, lecz 30 s mija w „Buforowanie…” bez dźwięku → brak resetu licznika.
  - **T-WEB-016-D:** 29 s ciągłego audio, chwilowy zanik, potem wznowienie → nie sumować odcinków 29 s + 1 s; wymaga nowego pełnego stabilnego okna.
  - **T-WEB-016-E:** STOP/standby/restart w trakcie okna 30 s → nie ma zaległego wznowienia ani zapisów retry w Flash; nowa sesja używa własnego stanu.
  - **T-WEB-016-F:** po ręcznym PLAY na etapie 30 s uzyskano 29 s ciągłego audio, po czym nastąpiła awaria → historia nie wraca do 2 s; kolejny odstęp wynika z zachowanego postępu.
  - **T-WEB-016-G:** po ręcznym PLAY na zaawansowanym etapie retry audio gra stabilnie pełne 30 s → dopiero wtedy następna awaria zaczyna od 2 s, niezależnie od liczby wcześniejszych ręcznych prób.

#### WEB-017 — PREV na pierwszej stacji nie zawija listy

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne źródło WEB, niepusta lista i istnieje bieżący wybór wskazujący pierwszą pozycję; polecenie PREV pochodzi z dowolnego adaptera (WWW, enkoder, SW), który obsługuje tę komendę.

**Zachowanie:** pozostawić tę samą pierwszą stację, jej intencję PLAY/STOP, sesję audio, URL, bufory, retry i metadane. **Nie** przechodzić na ostatnią stację, nie restartować bieżącego odtwarzania ani nie wymuszać ponownej próby po błędzie. To nawigacyjne `no-op`, nie osobne PLAY.

**Wyjątki:** brak wybranej stacji oznacza no-op dla NEXT/PREV (`WEB-019`), a pusta lista nie uruchamia odtwarzania (`WEB-018`). Ponowny wybór bieżącej stacji reguluje `WEB-020`.

**Trwałość:** naciśnięcie PREV w tej sytuacji niczego nie zapisuje do NVS/Flash; po zwykłym restarcie nie ma aktywnego wyboru stacji (`WEB-001`).

**Testy akceptacyjne:**

- **T-WEB-017-A:** pierwsza stacja gra → PREV → nadal ta sama stacja, bez reconnectu, przerwy czy restartu dekodera.
  - **T-WEB-017-B:** pierwsza stacja na STOP → PREV → nadal pierwsza i STOP.
  - **T-WEB-017-C:** pierwsza stacja w fazie retry → PREV → bez nowego połączenia i bez resetowania timera.
  - **T-WEB-017-D:** WWW, fizyczne SW i enkoder (gdy dostępne) dają ten sam wynik; numeracja playlisty nie zawija się ani nie modyfikuje zapisanych rekordów.
- **T-WEB-017-E:** PREV na pierwszej stacji w PLAY i STOP nie zawija listy i nie uruchamia ponownie strumienia; brak wyboru stosuje `WEB-019`.
  - **T-WEB-017-F:** pierwsza stacja po rozpoznanym błędzie trwałym → PREV pozostaje no-op, bez zawijania, HTTP, ponowienia błędnej stacji i zmiany wyboru.

#### WEB-018 — Pusta lista stacji: komunikat i brak odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżąca, dostępna dla użytkownika playlista WEB zawiera **zero** stacji, niezależnie od tego, czy WEB jest źródłem startowym, czy zostało wybrane ręcznie; obejmuje to usunięcie ostatniej stacji w czasie jej rzeczywistego odtwarzania (P9-A). Użytkownik może nacisnąć PLAY z dowolnego adaptera.

**Zachowanie:** wspólny model prezentacji przekazuje stan pustej listy. PLAYER pokazuje dosłownie **„Brak stacji”** i wskazówkę, że stacje należy dodać **przez WWW**. Gdy usunięto ostatnią grającą stację, natychmiast zatrzymać jej stream i dekoder, anulować jej oczekujące działania, wyczyścić aktywny wybór oraz pola bieżącego audio, ustawić transport na STOP, a `SourceId` zachować jako WEB (P9-A). PLAY w tym stanie **nie wybiera żadnej stacji, nie otwiera strumienia i nie uruchamia audio**. Nie następuje automatyczny wybór zastępczego źródła ani pobieranie przykładowego URL.

**Rozgraniczenie:** `WEB-004` dotyczy PLAY **bez wyboru**, także gdy istnieją stacje; `WEB-018` doprecyzowuje komunikat dla **pustej listy**. `WEB-019` osobno rozstrzyga NEXT/PREV bez aktywnego wyboru.

**Wyjątki / OTWARTE:** szczegółowe rozmieszczenie i skróty tekstu na małych wyświetlaczach, sposób i czas ekspozycji informacji w WWW oraz stan błędu/uszkodzenia pliku playlisty (nie utożsamiać automatycznie z pustą listą). Import/dodanie pierwszej stacji nie wybiera jej automatycznie i nie uruchamia PLAY: bieżący wybór wymaga jawnego wskazania z listy (`WEB-019`). Szczegóły skrótu lub drogi w menu do istniejącej konfiguracji WWW pozostają zagadnieniem UI, bez zmiany zatwierdzonego wyniku PLAY przy pustej liście.

**Trwałość:** liczba stacji wynika z istniejącej trwałej playlisty, której to wymaganie **nie zmienia ani nie resetuje**. Pusty stan odtwarzacza i komunikat są odtwarzane z modelu w RAM. Samo PLAY przy pustej liście nie wykonuje zapisu do NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-018-A:** playlista 0 rekordów, WEB aktywne → PLAYER pokazuje „Brak stacji” i informację o dodaniu przez WWW; nie pokazuje fikcyjnej stacji.
  - **T-WEB-018-B:** playlista 0 rekordów → PLAY z WWW → brak TCP/HTTP streamingu, dekodowania, dźwięku i wyboru stacji.
  - **T-WEB-018-C:** playlista 0 rekordów → PLAY z dostępnych adapterów SW, enkodera → ten sam rezultat logiczny; żaden adapter nie uruchamia domyślnej stacji.
  - **T-WEB-018-D:** po restarcie z pustą playlistą nadal WEB STOP i stan „Brak stacji”; nie powstaje nowy rekord playlisty, brak dodatkowych zapisów do Flash.
  - **T-WEB-018-E:** brak playlisty z powodu kontrolowanego błędu storage nie jest bez dowodu zgłaszany jako poprawnie pusta lista (dokładny komunikat błędu nadal OTWARTY).
  - **T-WEB-018-F:** pusta lista → import lub dodanie pierwszej stacji A przez WWW → A istnieje na liście, ale nie staje się bieżącym wyborem i nie gra; użytkownik musi jawnie wskazać A przed PLAY (`WEB-019/004`).
  - **T-WEB-018-G:** jedyna stacja A rzeczywiście gra z metadanymi → usuń A → stream i dekoder zatrzymane, transport STOP, wybór oraz artist/title/codec/bitrate/sample rate puste, `SourceId=WEB`, PLAYER pokazuje „Brak stacji”.
  - **T-WEB-018-H:** po usunięciu ostatniej grającej A spóźnione HTTP, metadane i timer retry A nie przywracają wyboru ani audio; PLAY i NEXT/PREV na pustej liście nie tworzą połączenia (`WEB-004/019`).
  - **T-WEB-018-I:** po usunięciu ostatniej grającej A dodanie nowej B nie wybiera ani nie uruchamia B; dopiero świadomy wybór B i osobne PLAY w STOP rozpoczynają audio (`WEB-001/003/004`).

#### WEB-019 — NEXT/PREV bez aktywnego wyboru stacji: no-op

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** źródło WEB jest aktywne, nie ma **aktualnie wybranej** stacji (np. po restarcie zgodnie z `WEB-001`), a użytkownik wysyła NEXT lub PREV; dotyczy to zarówno niepustej listy, jak i pustej.

**Zachowanie:** obie komendy są **no-op**: nie wybierają pierwszej, ostatniej ani historycznej stacji, nie uruchamiają odtwarzania, nie zmieniają źródła, nie inicjalizują strumienia ani nie resetują sesji. Aby uzyskać bieżący wybór, użytkownik musi jawnie wskazać stację z listy. Dotyczy każdego adaptera obsługującego NEXT/PREV.

**Wyjątki:** komunikat UI i format odpowiedzi WWW mogą być dopracowane bez zmiany skutku no-op. `WEB-005` definiuje działanie NEXT/PREV **dopiero po dokonaniu wyboru**. `WEB-006` i `WEB-017` ograniczają przejście na granicach niepustej listy.

**Trwałość:** no-op nie zmienia stanu w RAM ani nie zapisuje NVS/Flash. Po restarcie nadal obowiązuje brak stacji z `WEB-001`; istniejąca playlista jest zachowana.

**Testy akceptacyjne:**

- **T-WEB-019-A:** WEB STOP, playlista 20 pozycji, aktywny wybór pusty → NEXT → nadal brak wybranej stacji, brak audio.
  - **T-WEB-019-B:** jak wyżej → PREV → nadal brak wybranej stacji, nie zostaje wybrana stacja ostatnia.
  - **T-WEB-019-C:** szybka seria NEXT/PREV z WWW i adapterów fizycznych bez aktywnego wyboru → brak zmiany wyboru, połączeń, stanu PLAY/STOP i zapisów Flash.
  - **T-WEB-019-D:** pusta lista 0 rekordów → NEXT/PREV → nadal „Brak stacji” (`WEB-018`), bez odtwarzania.
  - **T-WEB-019-E:** po jawnej selekcji stacji 5 na STOP NEXT/PREV zmienia wybór zgodnie z `WEB-005`, z uwzględnieniem granic `WEB-006`/`WEB-017`; nie blokować poprawnej nawigacji po dokonaniu wyboru.

#### WEB-020 — Ponowne zatwierdzenie tej samej stacji w PLAY, STOP, CONNECTING, BUFFERING, ERROR i RETRYING

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywnym źródłem jest WEB, konkretna stacja A jest obecnie wybrana i **rzeczywiście odtwarza dźwięk**, jest świadomie zatrzymana w STOP, łączy się/buforuje przy intencji PLAY, czeka w RETRYING albo ma stan ERROR po błędzie trwałym, a użytkownik ponownie zatwierdza **tę samą stację A** na ekranie wyboru stacji (WWW lub interfejs urządzenia).

**Zachowanie:** ponowne zatwierdzenie A jest **no-op dla transportu i wyboru**, a ekran wyboru zamyka się do PLAYER. W STOP pozostaje STOP bez połączenia i bez audio (`WEB-003`, P8-A). Gdy A rzeczywiście gra, istniejące połączenie HTTP/TCP, bufor audio, dekoder i metadane pozostają bez zmian, bez przerwania audio (P8-A). W CONNECTING/BUFFERING trwająca próba A i jej buforowanie biegną dalej bez nowego PLAY, HTTP, resetu buforów, zmiany timerów lub restartu; nie przekształcać zatwierdzenia w wybór nowej stacji (`WEB-002/005`). W ERROR/RETRYING zatwierdzenie nie wysyła nowego PLAY, nie otwiera HTTP, nie kasuje błędu, nie zeruje ani nie przesuwa harmonogramu retry, nie restartuje streamu i nie czyści danych bieżącej stacji (P20-A). Ręczne PLAY jest odrębną świadomą komendą według P5-A/`WEB-014` lub `WEB-009` po błędzie trwałym.

**Wyjątki / OTWARTE techniczne:** rozróżnianie tożsamości po edycji/zmianie kolejności (pozycja kontra stabilny identyfikator) wymaga audytu technicznego; nie wolno potraktować innej stacji jako tej samej. Jawne PLAY/RETRY jest osobną akcją, nie efektem zatwierdzenia na liście (P5-A). Wybór **innej** stacji B podczas PLAY lub CONNECTING/BUFFERING reguluje `WEB-002`, podczas RETRYING i ERROR P19-A/`WEB-005` lub `WEB-010` zależnie od rodzaju akcji, a NEXT/PREV w CONNECTING/BUFFERING P7-A.

**Trwałość:** ponowny wybór nie zmienia stanu transportu, wybranej stacji, playlisty, RAM sesji audio ani NVS/Flash; zamknięcie ekranu wyboru i powrót do PLAYER zmienia tylko ulotny widok UI. Po zwykłym restarcie nadal nie ma aktywnie wybranej stacji (`WEB-001`).

**Testy akceptacyjne:**

- **T-WEB-020-A:** WEB A gra → kliknięcie A na liście WWW → brak drugiego połączenia, cleanupu, restartu audio i zmiany wybranej stacji.
  - **T-WEB-020-B:** WEB A gra → ponowny wybór A z dostępnej karuzeli/menu → identyczny rezultat jak w WWW, bez słyszalnego przerwania.
  - **T-WEB-020-C:** WEB A gra z aktualnymi metadanymi → ponowny wybór A → metadane nie są zerowane, bufor i sesja pozostają aktywne.
  - **T-WEB-020-D:** WEB A gra → świadomy wybór **innej** B → A zostaje zatrzymana, a B uruchomiona zgodnie z `WEB-002`; no-op nie może blokować prawidłowej zmiany stacji.
  - **T-WEB-020-E:** wiele ponownych wyborów A podczas PLAY → brak wycieków heap, dodatkowych socketów i zapisów konfiguracji; UI i WWW podają ten sam stan.
  - **T-WEB-020-F:** WEB A już wybrana w STOP → ponownie zatwierdź A na liście WWW i urządzenia → A pozostaje wybrana, STOP trwa, brak HTTP, dekodera, audio i automatycznego PLAY.
  - **T-WEB-020-G:** A rzeczywiście gra → otwórz ekran wyboru stacji i ponownie zatwierdź A → ekran zamyka się do PLAYER, bez nowego HTTP, resetu bufora/dekodera, czyszczenia metadanych lub przerwania audio.
  - **T-WEB-020-H:** wielokrotne otwarcie i zatwierdzenie grającej A na ekranie wyboru nie mnoży połączeń ani zapisów, a jawny wybór innej B nadal działa według `WEB-002`.
  - **T-WEB-020-I:** A ma końcowy ERROR po HTTP 404 → ponowne zatwierdzenie A na ekranie wyboru wraca do PLAYER, zachowuje błąd i wybór A, nie wysyła HTTP ani PLAY; świadome PLAY pozostaje osobną akcją.
  - **T-WEB-020-J:** A czeka w RETRYING na termin 30 s → ponowne zatwierdzenie A wraca do PLAYER, nie uruchamia próby, nie resetuje etapu/timera ani nie czyści zachowanych wiarygodnych metadanych; planowany retry wykonuje się najwyżej raz.
  - **T-WEB-020-K:** wielokrotne zatwierdzenie tej samej A w ERROR/RETRYING z WWW i dostępnych adapterów nie tworzy dodatkowych połączeń, callbacków, zapisów ani opóźnionego PLAY; osobna komenda PLAY nadal podlega P5-A/`WEB-014` i `WEB-009`.
  - **T-WEB-020-L:** A jest w CONNECTING → zatwierdzenie tej samej A na ekranie wyboru zamyka go do PLAYER, istniejąca próba trwa bez nowego HTTP/PLAY, restartu, resetu timera lub czyszczenia danych; dopiero jawny wybór innej B stosuje `WEB-002`.
  - **T-WEB-020-M:** A jest w BUFFERING → wielokrotne zatwierdzenie tej samej A z WWW/urządzenia nie resetuje bufora, dekodera ani metadanych i nie przerywa późniejszego prawidłowego startu A; ekran wraca do PLAYER i istnieje najwyżej jeden stream.

#### WEB-021 — Brak metadanych: widoczna nazwa stacji, puste wykonawca i utwór

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest bieżącym źródłem, wybrano stację, a dla **bieżącej stacji i bieżącej generacji sesji** nie otrzymano informacji o wykonawcy i tytule (w tym po rozpoczęciu strumienia bez obsługi metadanych).

**Zachowanie:** PLAYER i wspólny model danych prezentują **nazwę wybranej stacji**; pola **wykonawca** i **utwór** pozostają rzeczywiście **puste**. Nie zastępować ich tekstem „Brak metadanych”, myślnikami, nazwą stacji, sztucznym tytułem ani danymi poprzedniego źródła/stacji. Brak metadanych nie oznacza awarii odtwarzania i nie wywołuje retry ani restartu dekodera. Ta sama semantyka pól obowiązuje w interfejsie WWW i na każdym dostępnym wyświetlaczu (układ zależy od rozdzielczości).

**Wyjątki:** jeśli serwer **wcześniej** przekazał wiarygodne metadane wykonawcy/utworu, a potem nie przesyła nowych, podczas prawidłowego, nieprzerwanego odtwarzania tej samej stacji zachować ostatnią wiarygodną wartość **bez dodatkowego timera wygaszania** (P18-A). Nowe wiarygodne dane zastępują stare (`WEB-022/026`); STOP (`WEB-034`), zmiana stacji (`WEB-023/025`) i końcowy błąd (`WEB-009`, META-A) kończą jej prezentację. Przejściowe retry tej samej stacji podlega odrębnej zasadzie P6-A/`WEB-027`. Jeśli brak aktywnie wybranej stacji po restarcie (`WEB-001`) albo lista jest pusta (`WEB-018`), obowiązują tamte osobne ekrany — nie wolno wyświetlać fikcyjnej nazwy stacji. Pierwszeństwo własnej nazwy stacji z playlisty przed ICY określa `WEB-033`. Nie rozszerzać tej decyzji na nietypowe błędy parsera.

**Trwałość:** nazwa wynika z istniejącego rekordu trwałej playlisty; pola wykonawca/utwór są ulotnym stanem sesji w RAM. Zmiana/pustka metadanych **nie zapisuje nic do NVS/Flash**. Po zwykłym restarcie nie przywraca się aktywnie wybranej stacji (`WEB-001`) ani poprzednich metadanych.

**Testy akceptacyjne:**

- **T-WEB-021-A:** stacja „Radio X” gra bez metadanych → na PLAYER widoczna „Radio X”, wykonawca i utwór to pusty tekst; brak zastępczych myślników/komunikatów.
  - **T-WEB-021-B:** stacja bez metadanych gra przez dłuższy czas → brak wywołanego tym błędu, reconnectu czy degradacji audio.
  - **T-WEB-021-C:** po włączeniu wyświetlacza OLED/TFT i WWW otrzymujemy semantycznie te same trzy pola; układ nie może sam wymyślać wartości.
  - **T-WEB-021-D:** po zmianie A z metadanymi → B bez metadanych B nie dziedziczy tekstu A (`WEB-023`).
  - **T-WEB-021-E:** po zwykłym restarcie aktywny wybór WEB jest pusty zgodnie z `WEB-001`; nie wyświetla się starego utworu ani fikcyjnej nazwy.
  - **T-WEB-021-F:** aktualizacje pustych pól w czasie odtwarzania nie powodują zapisów NVS/Flash.
  - **T-WEB-021-G:** A prawidłowo gra i podała wiarygodny wykonawca/tytuł, potem przez długi czas nie wysyła nowych metadanych przy ciągłym audio → PLAYER/WWW zachowują ostatnie wiarygodne wartości bez dodatkowego timera wygaszania, retry lub restartu.
  - **T-WEB-021-H:** po długiej ciszy metadanych A podaje nowe wiarygodne dane → nowe zastępują stare; STOP, wybór innej stacji oraz osobno rozpoznany końcowy błąd czyszczą pola bieżącego utworu według istniejących reguł, bez przywrócenia ich ze spóźnionego callbacku.

#### WEB-022 — Rozdzielanie jednoznacznych metadanych „Wykonawca - Utwór”

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący serwer WEB dostarcza w jednym polu nazwę wykonawcy i tytuł utworu. Przykład wejścia: `Pink Floyd - Time`.

**Zachowanie:** dla **wiarygodnie rozpoznanego** podziału prezentować osobno wykonawcę `Pink Floyd` i utwór `Time`. Gdy podział jest niejednoznaczny lub nie da się go wiarygodnie wykonać, **nie zgadywać wykonawcy**: całe otrzymane pole wyświetlić jako **tytuł utworu**, a pole wykonawcy pozostawić puste. Reguła dotyczy wspólnego modelu metadanych i wszystkich adapterów prezentacji, a nie osobnego parsera per ekran.

**Wyjątki:** wartości puste lub nieprzydatne semantycznie nie mogą generować wymyślonego wykonawcy; przy braku jakichkolwiek metadanych obowiązuje `WEB-021`. Spóźnione dane poprzedniej stacji podlegają `WEB-023`.

**Trwałość:** surowe i rozdzielone metadane aktualnego utworu są ulotne (RAM); **brak zapisu do NVS/Flash podczas każdej aktualizacji**. Ewentualna istniejąca konfiguracja interpretacji metadanych per-stacja pozostaje trwałym ustawieniem playlisty; ten kontrakt jej nie modyfikuje.

**Testy akceptacyjne:**

- **T-WEB-022-A:** wejście `Pink Floyd - Time` → `artist=Pink Floyd`, `title=Time` na PLAYER i WWW.
  - **T-WEB-022-B:** wejście `Instrumental` bez wiarygodnego podziału → `artist` pusty, `title=Instrumental`.
  - **T-WEB-022-C:** niejednoznaczny ciąg metadanych nie skutkuje przypadkowym przypisaniem wykonawcy; zostaje pokazany jako tytuł, bez utraty oryginalnego tekstu (z uwzględnieniem ograniczeń prezentacji na małym ekranie).
  - **T-WEB-022-D:** aktualizacja metadanych w czasie audio nie powoduje resetu streamu/dekodera ani zapisu do NVS/Flash.
  - **T-WEB-022-E:** puste metadane → zachowanie `WEB-021`, bez ` - ` lub innych atrap tekstowych.
  - **T-WEB-022-F:** zmiana stacji A→B w czasie przetwarzania ICY nie powoduje zapisania metadanych A do modelu B (`WEB-023`).

#### WEB-023 — Natychmiastowe czyszczenie danych utworu po zmianie stacji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** podczas odtwarzania WEB stacja A ma wyświetlone metadane, a użytkownik **wybiera inną stację B**; B ma dopiero rozpocząć połączenie zgodnie z `WEB-002`.

**Zachowanie:** w chwili zaakceptowania wyboru B wspólny model natychmiast zastępuje nazwę A nazwą **B** i zeruje pola wykonawca/utwór. Podczas ustanawiania połączenia PLAYER pokazuje **„Łączenie…”**, a następnie, jeśli trwa oczekiwanie na dane audio, **„Buforowanie…”** zgodnie z `WEB-012`. Stare metadane A **nie mogą wrócić**, również wskutek opóźnionego callbacku HTTP/ICY/WebSocket starej sesji. Zmianę audio/wyboru stacji nadal reguluje `WEB-002`/`WEB-007`; UI nie twierdzi, że B już gra, zanim pojawi się rzeczywisty dźwięk.

**Wyjątki / OTWARTE:** wybór B przy intencji **STOP** nadal nie uruchamia połączenia (`WEB-003`), więc nie wolno pokazać fałszywego „Łączenie…”; jeśli gdzieś zachowały się dane utworu A, nie mogą być wyświetlone jako dane B. Również w ERROR/retry obowiązuje izolacja metadanych, natomiast szczegółowe napisy UI w tych stanach pozostają **OTWARTE**. Ponowne zatwierdzenie **tej samej stacji A** w rzeczywistym PLAY albo ERROR/RETRYING jest no-op dla transportu (`WEB-020`) i **nie czyści** jej aktualnie dozwolonych danych; po błędzie końcowym pola audio pozostają puste według META-A. Format, priorytet i czas wygaszania komunikatów względem małych ekranów nadal OTWARTE (`Q-WEB-META-UI`).

**Trwałość:** nazwa B wynika z wybranej pozycji zapisanej playlisty, a nowe bieżące pola/metadane są stanem RAM. Wybór stacji i czyszczenie pól nie zapisują niepotrzebnie zmian do NVS/Flash. Po restarcie nie odtwarza się poprzednich metadanych i nie ma wybranej stacji (`WEB-001`).

**Testy akceptacyjne:**

- **T-WEB-023-A:** A gra z `Pink Floyd/Time` → wybór B → w najbliższej aktualizacji modelu B widoczna natychmiast, wykonawca/utwór puste, „Łączenie…” do zestawienia połączenia.
  - **T-WEB-023-B:** B nawiązuje HTTP, ale audio nie ruszyło → „Buforowanie…” przy zachowaniu nazwy B, bez starych pól A (`WEB-012`).
  - **T-WEB-023-C:** opóźniona ramka ICY/metadane A po wyborze B → ignorowana, nigdy nie nadpisuje nowego modelu B.
  - **T-WEB-023-D:** WEB A na STOP, jawny wybór B → B wybrana bez połączenia, bez „Łączenie…” i bez pozostałości metadanych A (`WEB-003`).
  - **T-WEB-023-E:** A gra → ponowny wybór A → brak czyszczenia i bez restartu audio (`WEB-020`).
  - **T-WEB-023-F:** A→B z WWW i z interfejsu urządzenia → identyczne pola wspólnego modelu; brak podwójnego audio i wycieku buforów podczas szybkich zmian.

#### WEB-024 — Nieznany kodek lub bitrate pozostaje pusty

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest bieżącym źródłem; dla **bieżącej generacji sesji** brak wiarygodnego rozpoznania kodeka i/lub bitrate. Dotyczy również faz CONNECTING, BUFFERING i braku tych informacji w transmisji, niezależnie od stanu metadanych wykonawcy/utworu.

**Zachowanie:** każde z pól `codec` i `bitrate` jest prezentowane na podstawie **własnej, aktualnie potwierdzonej wartości**. Wartość nieznana = **puste pole**, bez `0`, `N/A`, myślników, domyślnego `MP3`, zgadywania na podstawie rozszerzenia URL lub parametrów poprzedniej stacji. Jeżeli wiarygodnie znamy tylko jeden parametr, wolno wyświetlić ten znany — nie należy wymyślać drugiego ani ukrywać obu z powodu braku jednego. Rozmiar/rysunek ramki wokół pól pozostaje kwestią layoutu, nie wartością danych.

**Wyjątki / OTWARTE:** prezentację `sampleRate` i zdarzenia regulują `WEB-026`/`WEB-028`, natomiast `bitsPerSample` oraz konflikt źródeł prawdy (dekoder kontra ICY/HLS) pozostają OTWARTE (`Q-WEB-QUALITY-SOURCE`); znaczenie sample rate doprecyzuje `WEB-031`. Format znakowy kodeków i jednostki bitrate pozostają OTWARTE (`Q-WEB-QUALITY-UNITS`), bez naruszania uzgodnionych już layoutów. Brak danych nie jest błędem streamu i sam nie wyzwala retry.

**Trwałość:** rozpoznane wartości kodeka/bitrate i flagi ich ważności są **ulotne, RAM**, przypisane do aktualnej sesji. Ich odświeżanie nie zapisuje NVS/Flash. Po restarcie i przy braku wybranej stacji pola nie mogą odzyskiwać starych wartości (`WEB-001`).

**Testy akceptacyjne:**

- **T-WEB-024-A:** stacja gra, brak wiarygodnego kodeka i bitrate → oba pola puste na OLED, TFT i WWW (bez `0`, `N/A`, fikcyjnego `MP3`).
  - **T-WEB-024-B:** znany kodek AAC, bitrate nieznany → AAC może być widoczne, bitrate puste; brak zależności „oba albo nic”.
  - **T-WEB-024-C:** znany bitrate 192 kb/s, kodek nieznany → bitrate widoczny, kodek puste; brak domyślnego przypisania MP3.
  - **T-WEB-024-D:** poprawne audio bez rozpoznanych parametrów → brak dodatkowych reconnectów, przerw lub błędów wynikających wyłącznie z pustych pól.
  - **T-WEB-024-E:** po restarcie i przy braku aktywnie wybranej stacji nie są prezentowane kodek/bitrate z poprzedniej sesji.
  - **T-WEB-024-F:** wielokrotne zdarzenia „parametr nadal nieznany” nie powodują zapisów NVS/Flash ani resetu dekodera.

#### WEB-025 — Natychmiast wyczyść kodek i bitrate po zmianie stacji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** zmiana aktywnie wybranej stacji z A na **inną** B przy aktywnym `SourceId=WEB`, niezależnie od tego, czy A była w PLAY, czy na STOP. Przykład A = MP3 320 kb/s, B = CONNECTING. Wybór stacji podczas aktywności innego źródła podlega P2-A i `WEB-003`.

**Zachowanie:** zaakceptowanie wyboru B **atomowo unieważnia** wartości `codec` i `bitrate` z A w **jednym wspólnym modelu** wraz z czyszczeniem metadanych wykonawca/tytuł (`WEB-023`). Do czasu wiarygodnego rozpoznania nowych danych pola pozostają puste (`WEB-024`). Nowe wartości muszą pochodzić wyłącznie z aktualnej sesji B. Spóźnione callbacki i wskaźniki poprzedniej sesji nie mogą przywracać informacji A; wymagana izolacja generacji/identyfikatora odtwarzania. Dotyczy jednakowo WWW, wyświetlaczy i sterowników.

**Wyjątki:** ponowne zatwierdzenie **tej samej** stacji A w rzeczywistym PLAY albo ERROR/RETRYING pozostaje no-op dla transportu (`WEB-020`) i **nie czyści** jej aktualnie dozwolonych parametrów; po błędzie końcowym pola audio pozostają puste według META-A. Wybór B z WEB STOP nie uruchamia połączenia i nie wyświetla „Łączenie…” (`WEB-003`). Przy wyborze B dla nieaktywnego WEB nie wolno wyczyścić pól bieżącego audio aktywnego innego źródła ani opublikować B jako aktywnie grającej stacji (P2-A, `SRC-001`). Tymczasowe buforowanie bez zmiany stacji nie jest automatycznie nową generacją sesji — utrzymywanie parametrów podczas retry tej samej stacji reguluje `WEB-027`. Zmianę częstotliwości próbkowania w ramach jednego strumienia reguluje zatwierdzony `WEB-026`; jej znaczenie prezentacyjne doprecyzuje `WEB-031`.

**Trwałość:** wartości parametrów i ich ważność to **stan sesji w RAM**, bez zapisów NVS/Flash. Trwała playlista nie jest modyfikowana. Po restarcie pola pozostają puste do nowego rozpoznania.

**Testy akceptacyjne:**

- **T-WEB-025-A:** A gra MP3/320 → wybór B → w najbliższym snapshotcie modelu `codec=""`, `bitrate=""`, aktywna nazwa B, stan „Łączenie…”; brak starego MP3/320.
  - **T-WEB-025-B:** B rozpoznaje AAC/128 → wyświetlane tylko nowe AAC/128; pola są puste przed rozpoznaniem nowych danych.
  - **T-WEB-025-C:** spóźniony callback codec/bitrate z A po wyborze B → ignorowany; nigdy nie aktualizuje B.
  - **T-WEB-025-D:** A na STOP → wybór B → wyczyszczone parametry, brak startu połączenia i brak pozornego „Łączenie…”.
  - **T-WEB-025-E:** A gra → ponowny wybór A → brak czyszczenia, ponownego połączenia, ponownego rysowania wymagającego zmiany danych ani przerwy audio (`WEB-020`).
  - **T-WEB-025-F:** szybkie A↔B z kilku adapterów → brak przenikania parametrów, brak jednoczesnych sesji i brak zapisów NVS/Flash.
  - **T-WEB-025-G:** DLNA gra A z potwierdzonymi metadanymi → wybór stacji WEB B podczas aktywnego DLNA → pola bieżącego audio DLNA pozostają bez zmian, `SourceId=DLNA`, brak „Łączenie…” i dekodowania WEB; po późniejszym powrocie do WEB nie są pokazywane dawne parametry innej stacji WEB.

#### WEB-026 — Zdarzeniowa aktualizacja parametrów bieżącego strumienia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** WEB jest aktywnym źródłem, obowiązuje bieżąca generacja sesji audio; dekoder lub inny wiarygodny element toru potwierdza zmianę `codec`, `bitrate` lub **częstotliwości próbkowania źródła**. Prezentacja podlega `WEB-024`, `WEB-025`, `WEB-027`–`WEB-031`.

**Zachowanie:** CORE odbiera wiarygodną zmianę jako zdarzenie, atomowo aktualizuje tylko rzeczywiście zmienione pola i ich flagi ważności we wspólnym modelu, a adaptery WWW/ekranów otrzymują zaktualizowany stan. Nie uruchamia się restartu streamu, dekodera ani wyjścia audio **wyłącznie po to**, by zmienić napis. Powtarzające się identyczne zdarzenia są semantycznym `no-op`. Wyświetlacz odrysowuje obszar danych, które rzeczywiście się zmieniły, zgodnie ze sterownikiem i zatwierdzoną geometrią; nie nakazujemy pełnego odświeżenia ekranu.

**Wyjątki / OTWARTE:** wiarygodność źródła danych przy konflikcie manifestu HLS, ICY, nagłówków i dekodera oraz możliwość dynamicznej rekonfiguracji I²S wymagają weryfikacji technicznej (`Q-WEB-QUALITY-SOURCE`); kontrakt UI nie wymusza rekonfiguracji hardware ani pokazywania niepotwierdzonej wartości. Częstotliwość prezentacji **bitrate** określa `WEB-030` (dodane w), a nie osobna, dowolna decyzja implementatora.

**Trwałość:** parametry, flagi ważności i generacja sesji tylko **RAM**; bez zapisów NVS/Flash od zdarzeń audio.

**Testy akceptacyjne:**

- **T-WEB-026-A:** potwierdzona zmiana kodeka aktywnego WEB → wspólny model i odbiorcy UI dostają nową wartość; nie następuje restart strumienia z powodu prezentacji.
  - **T-WEB-026-B:** potwierdzona zmiana bitrate → aktualizacja modelu bez zerwania audio; sposób prezentacji przestrzega `WEB-030`.
  - **T-WEB-026-C:** potwierdzona zmiana sample rate źródła → model pokazuje nowe dane i nie myli ich z I²S (`WEB-031`).
  - **T-WEB-026-D:** 1000 identycznych zdarzeń nie wywołuje 1000 zbędnych odrysowań ani zapisów Flash.
  - **T-WEB-026-E:** callback po zmianie A→B zostaje odrzucony; parametry B nie ulegają zmianie.
  - **T-WEB-026-F:** na M0/L0 aktualizacja napisu nie powoduje niepotrzebnego pełnego transferu LCD/OLED; faktyczna ścieżka weryfikowana w HIL.

#### WEB-027 — Zachowanie ostatnich wiarygodnych metadanych i parametrów podczas retry tej samej stacji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** istnieją ostatnio wiarygodne metadane i/lub potwierdzone `codec`/`bitrate`/`sampleRate` dla wybranej stacji; nadal aktywna jest **ta sama** stacja, intencja PLAY i retry/CONNECTING/BUFFERING nie są zmianą na inny materiał. Podczas prawidłowego, nieprzerwanego odtwarzania brak nowych metadanych także nie jest zmianą materiału (P18-A).

**Zachowanie:** przez chwilowe buforowanie, utratę transportu i retry tej samej stacji prezentacja zachowuje ostatnie wiarygodne metadane wykonawcy i tytułu oraz potwierdzone `codec`/`bitrate`/`sampleRate`; równocześnie wyraźnie komunikuje, że dźwięk jest buforowany lub odzyskiwany. Po odzyskaniu streamu nowo potwierdzone dane je zastępują. Zachowanie danych nie jest stwierdzeniem, że strumień już gra (P6-A).

**Wyjątki:** przy **zmianie stacji** zawsze niezwłocznie unieważnić stare dane utworu i parametrów (`WEB-023/025`); gdy nigdy nie rozpoznano parametru, pole pozostaje puste (`WEB-024`). Jawny STOP stosuje `WEB-034`, standby i restart stosują `PWR-002/SRC-006`, a **końcowy błąd odtwarzania** czyści bieżące pola audio zgodnie z META-A i `WEB-009`. Samo przejściowe buforowanie lub retry tej samej stacji nie jest błędem końcowym i zachowuje ostatnie wiarygodne metadane oraz parametry. Podczas nieprzerwanego PLAY tej samej stacji brak kolejnych metadanych też nie wygasza ostatnich wiarygodnych pól (P18-A); nie tworzyć dla nich timera. Nie przenosić ich na inną stację; przy błędzie trwałym wyczyścić pola bieżącego audio, zachowując wybór stacji i komunikat błędu (P6-A). Nie zezwalać na przywrócenie danych z nieaktualnej generacji.

**Trwałość:** wartości i stan retry wyłącznie w **RAM**; brak NVS/Flash. Po restarcie nie przechodzi żadna poprzednia wartość.

**Testy akceptacyjne:**

- **T-WEB-027-A:** MP3/320 gra → czasowe BUFFERING tej samej stacji → pokazuje nadal MP3/320 oraz poprawny status buforowania.
  - **T-WEB-027-B:** MP3/320 → zerwane połączenie → RETRYING → brak wyzerowania tylko z powodu retry.
  - **T-WEB-027-C:** MP3/320 → odzyskanie streamu z potwierdzonym AAC/256 → ekran i WWW aktualizują dane według WEB-026/030.
  - **T-WEB-027-D:** MP3/320 stacja A → wybór B podczas retry → pola natychmiast puste; spóźnione callbacki A ignorowane.
  - **T-WEB-027-E:** stacja bez potwierdzonych parametrów → retry → pola nadal puste; żadnych fikcyjnych danych.
  - **T-WEB-027-F:** ta sama stacja z potwierdzonymi metadanymi → przejściowe retry zachowuje ostatnie wiarygodne metadane i parametry oraz status odzyskiwania; dopiero rozpoznany końcowy błąd bez dalszego retry czyści pola bieżącego audio, zachowuje nazwę wybranej stacji i pokazuje błąd.
  - **T-WEB-027-G:** A ma potwierdzone artist/title/codec/bitrate/sample rate → chwilowa utrata połączenia i kilka retry tej samej A → PLAYER i WWW zachowują te dane z wyraźnym statusem RETRYING, bez fałszywego PLAY; nowe wiarygodne dane po odzyskaniu zastępują stare.
  - **T-WEB-027-H:** po zachowaniu danych A podczas retry rozpoznany trwały błąd → artist/title/codec/bitrate/sample rate są puste, A pozostaje wybrana i błąd widoczny; spóźniony callback nie przywraca pól.
  - **T-WEB-027-I:** A z metadanymi jest w retry → wybór B i osobno STOP A → oba przypadki stosują własne wcześniejsze reguły natychmiastowego czyszczenia; żaden callback A nie nadpisuje B ani stanu STOP.
  - **T-WEB-027-J:** po wiarygodnych metadanych A dalsze poprawne audio bez nowych informacji nie wygasza ich timerem; późniejsze przejściowe retry tej samej A nadal je zachowuje, a końcowy błąd czyści je według META-A/P6-A.

#### WEB-028 — Częstotliwość próbkowania na PLAYER i w WWW, gdy jest na nią miejsce

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywna stacja WEB ma wiarygodny sample rate źródła; bieżący layout PLAYER zawiera zatwierdzone miejsce dla częstotliwości, a WWW posiada odpowiednie pole.

**Zachowanie:** udostępnić sample rate we wspólnym modelu; pokazywać na PLAYER oraz w WWW **jeżeli jest przewidziane miejsce w layoucie**. Wartość nieznana = puste pole (nie podawać fikcyjnych 44,1/48 kHz). Aktualizacja zdarzeniowa (`WEB-026`) bez zmiany zatwierdzonej geometrii. Znaczenie wartości precyzuje `WEB-031` (próbkowanie **źródła**, nie DAC).

**Wyjątki:** nie tworzyć nowej ramki kosztem zatwierdzonego układu małego OLED; brak miejsca oznacza brak elementu w danym layoucie, nie usunięcie danych z modelu. Dokładna lokalizacja, długość i zaokrąglenia napisów są elementami kontraktu layoutu i pozostają **OTWARTE**.

**Trwałość:** wartość sample rate bieżącej sesji tylko **RAM**; brak zapisów NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-028-A:** przy dostępnej pozycji PLAYER pokazuje prawidłowe `44,1 kHz`, a WWW pokazuje tę samą częstotliwość źródła.
  - **T-WEB-028-B:** brak dedykowanego miejsca na mniejszym wyświetlaczu nie psuje innych ramek ani ich geometrii.
  - **T-WEB-028-C:** brak rozpoznania sample rate → dane nieznane / pole puste; bez wartości domyślnej 48 kHz.
  - **T-WEB-028-D:** zmiana potwierdzonej wartości 44,1→48 kHz odświeża właściwe pole i model, nie wymusza odrysowania całego panelu.
  - **T-WEB-028-E:** zmiana stacji usuwa sample rate poprzedniej stacji; po restarcie nie pojawia się historyczna wartość.

#### WEB-029 — Nazwa kodeka pełna, jeśli mieści się w zatwierdzonym layoucie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** rzeczywisty kodek bieżącej sesji WEB jest wiarygodnie rozpoznany i możliwy do pokazania w odpowiednim polu określonej rozdzielczości.

**Zachowanie:** w miejscach przeznaczonych na nazwę kodeka pokazywać `MP3`, `AAC`, `FLAC` **w pełnym brzmieniu**, gdy napis mieści się w już zatwierdzonej ramce i kroju/rozmiarze czcionki. Wspólny model przechowuje pełną nazwę bez skracania; rendering jest zależny od istniejącego layoutu, nie od osobnej logiki źródła. Nie zmieniać geometrii ramek, pozostałych napisów ani zachowań innych profili przy tej zmianie.

**Wyjątki:** jeżeli pełna nazwa nie mieści się w istniejącym polu konkretnego wyświetlacza, zastosować już dostępny dla tego pola scroll albo skrócenie właściwe jego geometrii (P4-A), bez nowego silnika przewijania, poszerzania ramki, zmiany fontu czy przesuwania sąsiednich pól. Skrócenie dotyczy tylko prezentacji; pełna wartość pozostaje w CORE/WWW. Brak rozpoznania kodeka = puste pole (`WEB-024`). Pozostałe formaty (np. OPUS/WAV) i ich napisy nie zostały tą decyzją zatwierdzone.

**Trwałość:** kod i nazwa kodeka to chwilowy stan sesji w **RAM**, bez zapisów NVS/Flash. Reguła wyświetlania jest częścią kontraktu, nie osobnym ustawieniem.

**Testy akceptacyjne:**

- **T-WEB-029-A:** gdy pole mieści 4 znaki, rozpoznany FLAC pokazuje `FLAC`, a nie `FLC`.
  - **T-WEB-029-B:** MP3 oraz AAC są pokazane dosłownie w ich polach, jeśli jest miejsce.
  - **T-WEB-029-C:** w polu, w którym `FLAC` rzeczywiście się nie mieści, renderer używa dostępnego scrollu albo odpowiedniego skrócenia; nie rozciąga ramki, nie zasłania sąsiadów i nie zmienia pełnego `FLAC` w modelu.
  - **T-WEB-029-D:** brak rozpoznanego kodeka → pole puste, bez automatycznego `MP3`.
  - **T-WEB-029-E:** A=FLAC → B=CONNECTING → stare `FLAC` natychmiast znika (`WEB-025`).
  - **T-WEB-029-F:** pola i znaczenie kodeka w modelu są spójne między WWW, OLED i TFT, przy zachowaniu niezależnej prezentacji dla każdej rozdzielczości.
  - **T-WEB-029-G:** dla kodeka dłuższego od pola na każdym faktycznie obsługiwanym rozmiarze ekranu odczyt renderera wykazuje istniejący scroll albo skrócenie dopasowane do geometrii, bez nowego silnika i bez kolizji z sąsiadami.
  - **T-WEB-029-H:** ta sama pełna nazwa kodeka pozostaje w modelu CORE i WWW mimo krótszego napisu na małym OLED; zmiana renderera, STOP i zmiana stacji nie zapisują skrótu do danych źródłowych.

#### WEB-030 — Prezentacja zmiennego bitrate najwyżej co 2 sekundy

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** w **jednej sesji** WEB pojawiają się wiarygodne, powtarzające się zmiany bitrate (VBR, HLS, adaptacyjny stream). Dotyczy prezentacji (PLAYER, WWW), nie przesyłania/odbioru danych dekodera.

**Zachowanie:** model może odnotowywać nowe potwierdzone wartości w chwili nadejścia zdarzeń (`WEB-026`), ale publikacja/rysowanie **zmieniającej się liczby bitrate** odbywa się **nie częściej niż jeden raz na 2 sekundy na bieżącą sesję**, a w chwili aktualizacji wykorzystuje **ostatnią wiarygodną wartość** (coalescing); wartości pośrednie nie wyzwalają kolejnego odrysowania. Pierwszą wiarygodną wartość w nowej sesji wolno pokazać bez sztucznego opóźnienia, a dalsze zmiany podlegają okresowi minimum 2 s. Identyczna wartość jest `no-op` i nie uruchamia licznika sztucznych odrysowań. Aktualizacja UI nie restartuje strumienia ani nie wpływa na odtwarzanie.

**Wyjątki:** bezwzględne **natychmiastowe wyczyszczenie starych danych przy zmianie stacji** (`WEB-025`) ma pierwszeństwo i nie czeka 2 sekund; puste wartości pozostają puste (`WEB-024`), podczas retry tej samej stacji zachowujemy ostatnie potwierdzone dane (`WEB-027`). Nie wolno wykorzystywać opóźnienia UI do zwlekania z faktyczną zmianą dekodera lub stanu ERROR. Wartość bitrate oznacza rozpoznany parametr audio — nie liczony z liczby bajtów transferu, o ile osobno nie uzgodniono metody (`Q-WEB-QUALITY-SOURCE`).

**Trwałość:** ostatnia wiarygodna wartość, oczekująca do prezentacji wartość i znacznik ostatniej publikacji są w **RAM**, resetowane dla nowej generacji stacji; brak zapisu NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-030-A:** przy pierwszej wiarygodnej wartości 192 kb/s nowej sesji PLAYER/WWW pokazuje 192 bez czekania 2 s.
  - **T-WEB-030-B:** 0,0 s = 192 → 0,5 s = 256 → 1,5 s = 320; brak dodatkowych publikacji do 2,0 s, wtedy ostatnia wiarygodna wartość 320.
  - **T-WEB-030-C:** 100 zmian bitrate w 2 s nie generuje 100 odrysowań/publikacji; nie rośnie bez ograniczenia kolejka zdarzeń.
  - **T-WEB-030-D:** dwie identyczne wartości nie uruchamiają dodatkowej aktualizacji.
  - **T-WEB-030-E:** A=320 → wybór B przed upływem okresu → pole bitrate A czyszczone natychmiast; żaden timer A nie publikuje 320 na B.
  - **T-WEB-030-F:** MP3/320 → retry tej samej stacji → ostatnia wartość pozostaje (`WEB-027`); brak wpływu ograniczenia aktualizacji na STOP, PLAY i dekoder.

#### WEB-031 — PLAYER pokazuje oryginalne próbkowanie źródła, nie wyjścia DAC

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżąca stacja WEB ma wiarygodnie określoną częstotliwość próbkowania oryginalnego strumienia audio; layout ma pole `sampleRate` (`WEB-028`). Jeśli źródło ma 44 100 Hz, a sprzętowy DAC/I²S wysyła 48 000 Hz po resamplingu, te wartości są odrębne.

**Zachowanie:** PLAYER prezentuje `44,1 kHz` jako sample rate **źródła**, nie `48 kHz` z DAC/I²S. WWW prezentuje to samo znaczenie pola. Wspólny model powinien zachować wyraźnie rozdzielone znaczenia `sourceSampleRate` i ewentualnego `outputSampleRate`, by sterowniki ekranów nie mogły ich pomylić. Etykieta `sampleRate` w publicznym kontrakcie UI oznacza próbkowanie źródłowe; ewentualna osobna diagnostyka wyjścia pozostaje OTWARTA.

**Wyjątki:** nie potwierdzono częstotliwości źródła → pole puste; nie podstawiać aktualnej częstotliwości I²S jako domyślnej. Gdy wyświetlacz nie ma przewidzianego miejsca, zachować zatwierdzony layout i nie dodawać nowego pola. Sposób rozstrzygania niezgodnych deklaracji próbkowania w kontenerze/manifeście/dekoderze pozostaje OTWARTY (`Q-WEB-QUALITY-SOURCE`). Aktualizacja danych nie może sama wymuszać przełączania I²S (`WEB-026`).

**Trwałość:** source sample rate oraz opcjonalne dane diagnostyczne wyjścia są **ulotne, RAM**; bez NVS/Flash.

**Testy akceptacyjne:**

- **T-WEB-031-A:** wejście 44 100 Hz, DAC/I²S 48 000 Hz → PLAYER pokazuje `44,1 kHz`, nie `48 kHz`.
  - **T-WEB-031-B:** gdy WWW wyświetla ten parametr, jest on oznaczony jako częstotliwość źródła i zgadza się z PLAYER.
  - **T-WEB-031-C:** wejście 48 000 Hz, wyjście 44 100 Hz → PLAYER pokazuje `48 kHz`.
  - **T-WEB-031-D:** nieznane wejściowe próbkowanie i znane wyjściowe 48 kHz → PLAYER ma puste pole; nie zastępuje wartości.
  - **T-WEB-031-E:** potwierdzona zmiana próbkowania źródła aktualizuje model bez restartu audio **z powodu samej prezentacji**; faktyczna zmiana toru sprzętowego wymaga niezależnej poprawnej obsługi.
  - **T-WEB-031-F:** OLED bez wolnego pola nie zmienia geometrii innych ramek, a model nadal zawiera poprawną częstotliwość źródła.

#### WEB-032 — Pełny napis FLAC mieści się w zatwierdzonych ramkach

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący, wiarygodnie wykryty kodek to FLAC; zatwierdzony ekran PLAYER ma przewidziane pole kodeka (OLED/TFT w danej rozdzielczości).

**Zachowanie:** jeżeli `FLAC` mieści się w dotychczasowym polu, wyświetlać dosłownie `FLAC` z dotychczasową geometrią i fontem; nie używać `FLC` „na zapas”, nie zmniejszać fontu, nie poszerzać ramki ani nie przesuwać sąsiednich pól. Gdy pełny napis rzeczywiście nie mieści się w konkretnym polu, działa fallback P4-A. `MP3` i `AAC` pozostają bez zmian (`WEB-029`). Renderer korzysta z pełnej wspólnej wartości `codec`; ewentualny skrót istnieje tylko w prezentacji.

**Wyjątki / granice:** brak wiarygodnego kodeka = pole puste (`WEB-024`); zmiana stacji natychmiast czyści kodek (`WEB-025`), retry tej samej stacji zachowuje ostatni potwierdzony (`WEB-027`), STOP czyści (`WEB-034`). Właściciel potwierdza **obecne zatwierdzone ramki**; jeśli w konkretnym polu pełny napis rzeczywiście się nie mieści, obowiązuje P4-A: istniejący scroll albo skrócenie odpowiednie do geometrii, bez zmiany pełnej wartości w modelu i bez redesignu.

**Trwałość:** rozpoznany kodek to stan sesji w **RAM**; zakaz zapisu do NVS/Flash. Kontrakt wyglądu jest stałą regułą, nie nowym ustawieniem użytkownika.

**Testy akceptacyjne:**

- **T-WEB-032-A:** na każdym wspieranym, zatwierdzonym layoucie z polem mieszczącym cztery litery odtwarzanie FLAC pokazuje `FLAC`, a nie `FLC`; rzeczywisty brak miejsca podlega P4-A.
  - **T-WEB-032-B:** porównanie obrazów przed/po: ramka, font, szerokość i położenie pozostałych elementów pozostają niezmienione; ewentualne skrócenie lub istniejący scroll nie powodują kolizji.
  - **T-WEB-032-C:** nieznany kodek daje puste pole; przejście A=FLAC → B=CONNECTING natychmiast usuwa `FLAC`.
  - **T-WEB-032-D:** retry tej samej stacji z zachowanym rozpoznanym FLAC nie zmienia etykiety, zaś STOP usuwa ją.
  - **T-WEB-032-E:** wynik testów renderera i test fizyczny OLED/TFT nie są zastępowane samym oświadczeniem, że tekst się mieści; raport musi osobno wykazać testowane rozdzielczości.

#### WEB-033 — Nazwa stacji z playlisty ma pierwszeństwo przed ICY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wybrano stację WEB z listy, dla której dostępna może być własna nazwa zapisana w playliście i/lub otrzymane w bieżącej sesji pole `icy-name`.

**Zachowanie:** pole `stationName` na PLAYER i w WWW przyjmuje **własną, niepustą nazwę z playlisty**. Dopiero gdy własna nazwa jest pusta lub nieobecna, można wyświetlić **wiarygodną nazwę ICY z bieżącej stacji**. Nazwa ICY nie nadpisuje własnej nazwy w playliście ani nie zmienia konfiguracji zapisanej przez użytkownika. Przy przełączeniu stacji wyświetlić natychmiast właściwą nazwę nowej pozycji i odrzucić spóźnione ICY poprzedniej sesji.

**Wyjątki / granice:** jeżeli nie ma ani własnej nazwy, ani wiarygodnego ICY, nie podstawiać nazwy poprzedniej stacji; pole pozostaje puste, a sposób dodatkowego komunikatu UI jest **OTWARTY**. Przychodzące `StreamTitle` jest metadanymi utworu, nie zamiennikiem `icy-name`; nie pomylić z podziałem wykonawca/tytuł (`WEB-021`–`WEB-023`). Ewentualna walidacja/normalizacja pustej nazwy podczas zapisu playlisty jest osobnym zagadnieniem.

**Trwałość:** własna nazwa playlisty pozostaje **trwale zapisana** według istniejącego mechanizmu playlisty; wyświetlana nazwa ICY i przełączenie źródła nazwy są **ulotne, RAM**, bez zapisu ICY do NVS/Flash ani modyfikacji playlisty. Semantyka po restarcie nie wybiera automatycznie stacji (`WEB-001`).

**Testy akceptacyjne:**

- **T-WEB-033-A:** nazwa playlisty `Moje Radio`, ICY `Radio Polska` → PLAYER i WWW pokazują `Moje Radio`.
  - **T-WEB-033-B:** pusta własna nazwa, ICY `Radio Polska` → PLAYER i WWW pokazują `Radio Polska`.
  - **T-WEB-033-C:** obie nazwy puste/niedostępne → brak pozorowanej nazwy; nigdy nie wyświetlać nazwy poprzedniej stacji.
  - **T-WEB-033-D:** kilka zmian ICY przy niepustej własnej nazwie nie nadpisuje jej na ekranie ani w playliście.
  - **T-WEB-033-E:** callback ICY stacji A dostarczony po przełączeniu na B nie zmienia nazwy B (ochrona generacji sesji).
  - **T-WEB-033-F:** restart/ponowne połączenie z ICY nie modyfikuje zapisanej nazwy playlisty, a brak wybranej stacji po restarcie pozostaje zgodny z `WEB-001`.
  - **T-WEB-033-G:** `StreamTitle=Pink Floyd - Time` jest przetwarzany jako utwór (`WEB-022`), a nie nazwa stacji.

#### WEB-034 — STOP zachowuje nazwę wybranej stacji i czyści dane odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** źródło WEB jest aktywne, istnieje wybrana stacja, użytkownik wydaje STOP podczas PLAY/CONNECTING/BUFFERING/RETRYING lub po zakończeniu odtwarzania; ta sama reguła dotyczy wspólnej prezentacji stanu PLAYER/WWW.

**Zachowanie:** STOP zatrzymuje odtwarzanie, unieważnia oczekujące retry (`WEB-008`, `WEB-014`), zachowuje wybór i **nazwę wybranej stacji** według `WEB-033`, za to natychmiast czyści pola `artist`, `title`, `codec`, `bitrate`, `sourceSampleRate` (oraz odpowiadające im dane w modelu prezentacyjnym). Stan transportu ma pokazywać STOP, a nie PLAY/BUFFERING/RETRYING; nie odtwarzać starych danych po spóźnionych callbackach.

**Wyjątki / granice:** gdy **żadnej stacji nie wybrano**, nie tworzyć fikcyjnej nazwy (`WEB-001`, `WEB-004`). `WEB-027` zachowuje parametry podczas przejściowego retry **bez STOP** i nie ma pierwszeństwa przed jawnym STOP ani końcowym błędem. Powrót do WEB po opuszczeniu źródła, które wcześniej świadomie zatrzymano, nie uruchamia odtwarzania (`SRC-002`). Automatyczna **awaria trwała bez STOP** stosuje META-A: wyczyścić pola bieżących metadanych i parametrów audio, zachować nazwę wybranej stacji osobno i pokazać błąd (`WEB-009`). Nie usuwać playlisty ani innych ustawień audio.

**Trwałość:** wybór stacji i dane transportu są **RAM**, zgodnie z `WEB-001` nie są przywracane jako aktywny wybór po zwykłym restarcie; STOP nie zapisuje metadanych ani parametrów audio do NVS/Flash. Sama playlista, w tym własna nazwa, pozostaje trwała. Nie wykonywać zbędnego zapisu na Flash wskutek STOP.

**Testy akceptacyjne:**

- **T-WEB-034-A:** podczas PLAY `Radio Rock / Pink Floyd / Time / FLAC / 320 / 44,1 kHz` → STOP → `Radio Rock`, puste artist/title/codec/bitrate/sourceSampleRate, stan STOP.
  - **T-WEB-034-B:** STOP podczas CONNECTING lub BUFFERING usuwa bieżące pola utworu/jakości, nie zostawia pozornego PLAY i nie uruchamia tła.
  - **T-WEB-034-C:** STOP podczas oczekiwania na retry anuluje wszystkie jego terminy; nawet po powrocie Wi-Fi brak automatycznego odtwarzania.
  - **T-WEB-034-D:** opóźniony event kodeka/metadanych z poprzedniej generacji po STOP nie przywraca wyczyszczonych pól.
  - **T-WEB-034-E:** WWW, OLED i TFT korzystające z tego samego modelu prezentują tę samą wybraną stację i puste dane audio bez fałszywych zastępczych wartości.
  - **T-WEB-034-F:** STOP nie zmienia rekordów playlisty, nie wprowadza zapisu metadanych do NVS/Flash i nie usuwa aktywnego wyboru w bieżącym RAM.
  - **T-WEB-034-G:** STOP → wybór innej stacji B zmienia tylko wybór (`WEB-003`), a ponowne PLAY uruchamia świeżą sesję B bez starych danych A.
  - **T-WEB-034-H:** WEB A gra z artist/title/codec/bitrate/sample rate → trwały błąd streamu bez STOP → status błędu i nazwa wybranej A pozostają, a wszystkie pola bieżącego audio są puste na PLAYER i WWW; brak automatycznego retry.

### 14.8. BTRX — 43 wymagań

#### BTRX-001 — Aktywny Bluetooth RX odtwarza dźwięk uruchomiony na telefonie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** ręcznie wybrane i nadal aktywne źródło BT RX; telefon fizycznie połączony; moduł RX i tor audio dostępne; telefon **rozpoczyna** przesyłanie odtwarzanego dźwięku A2DP. Nie wymaga się uprzedniego PLAY na panelu VoxOne, w WWW ani z enkodera.

**Zachowanie:** rozpocząć odbiór i podawanie bieżącego PCM telefonu na lokalny tor wyjściowy VoxOne bez dodatkowego PLAY. Zmiana stanu telefonu jest zdarzeniem wejściowym wspólnego modelu odtwarzania, a nie komendą automatycznego wyboru `SourceId`. Nie inicjować WEB/SD/DLNA w odpowiedzi na zdarzenia BT.

**Wyjątki / priorytety:** gdy źródłem aktywnym nie jest BT, obowiązuje `BTRX-003`; przy braku połączenia lub gotowego toru audio nie wolno udawać, że dźwięk gra. Wyraźne STOP od użytkownika nie może samo generować nowego PLAY; osobne, późniejsze rozpoczęcie odtwarzania przez telefon jest nowym zdarzeniem. Po boocie/wybudzeniu nie odtwarzać niczego tylko dlatego, że telefon pozostał połączony albo raportuje historyczny stan PLAY (`SRC-006`, `PWR-001`); szczegółowe zachowanie ręcznego wyboru BT przy już trwającej transmisji rozstrzyga późniejsze **zatwierdzone** `BTRX-005`; zgodność transportu i wykrywania pozostaje **DO WERYFIKACJI W KODZIE/HIL**.

**Trwałość:** połączenie, A2DP audio state, aktualne PCM oraz intencja transportu są stanami runtime w RAM; nie przechowywać ich okresowo we Flash. Stałe ustawienia BT z wcześniejszego kontraktu (np. nazwa lokalna) zachowują własną trwałość. Brak autoodtwarzania przy restarcie i standby jest nadrzędny.

**Testy akceptacyjne:**

- **T-BTRX-001-A:** wybrać BT, połączyć telefon, uruchomić muzykę w telefonie; słychać ją na VoxOne bez dotknięcia PLAY VoxOne.
  - **T-BTRX-001-B:** podczas grania WEB połączenie telefonu i start muzyki nie zmienia `SourceId` ani nie wycisza WEB (zob. `BTRX-003`).
  - **T-BTRX-001-C:** bez fizycznego połączenia telefon–VoxOne nie publikuje fałszywego BT PLAYING i nie wychodzi audio BT.
  - **T-BTRX-001-D:** wyłączenie/zatrzymanie transmisji telefonu w aktywnym BT nie utrzymuje starego PCM w lokalnym wyjściu ani nie uruchamia audio WEB.
  - **T-BTRX-001-E:** po starcie lub wybudzeniu z zachowanym łączem BT nie pojawia się samoczynny dźwięk bez nowego polecenia startu; sprawdzić w HIL także spóźnione zdarzenia A2DP.

#### BTRX-002 — STOP w VoxOne steruje telefonem: AVRCP STOP, fallback PAUSE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** BT RX jest aktywne i dostępne jest połączenie z telefonem obsługujące zdalne sterowanie AVRCP; użytkownik wydaje jawne STOP z dowolnego adaptera (urządzenie, WWW, enkoder, 3×SW — tylko jeżeli adapter posiada tę funkcję).

**Zachowanie:** w pierwszej kolejności wysłać do telefonu polecenie **AVRCP STOP**. Jeśli peer zgłosi brak obsługi STOP albo istnieje jednoznaczne, wiarygodne potwierdzenie nieskuteczności/nieobsługi tej komendy, zastosować **AVRCP PAUSE** jako fallback. Nie wysyłać bezwarunkowo STOP+PAUSE w ciemno; nie generować serii powtórzeń ani wywołać kolejnego PLAY. Lokalny model ma odzwierciedlać rzeczywisty wynik odtwarzania, a na wyjściu nie może pozostać stary PCM po zakończeniu bieżącego odtwarzania.

**Wyjątki:** telefon bez AVRCP, zerwane połączenie, opóźniony/niejednoznaczny ACK oraz obsługa statusu STOP przez konkretne platformy wymagają osobnego rozstrzygnięcia technicznego; nie wolno deklarować STOP telefonu jako wykonanego, jeśli nie ma potwierdzenia. Sposób i timeout wiarygodnego stwierdzenia nieobsługi STOP pozostaje **OTWARTE** (`Q-BTRX-STOP-FALLBACK`). STOP **nie przełącza** aktywnego źródła na WEB i nie oznacza odłączenia telefonu. Jawne STOP jest poleceniem transportu, nie zmianą źródła. Nie zmienia ono zatwierdzonych zasad LINE OUT i głośności.

**Trwałość:** komenda AVRCP, wyniki/ACK oraz stan oczekiwania na fallback wyłącznie w RAM; bez zapisów NVS/Flash. Wznowienie transportu po restarcie/standby nie wynika z poprzedniego STOP.

**Testy akceptacyjne:**

- **T-BTRX-002-A:** z aktywnym BT i telefonem obsługującym AVRCP STOP przycisk STOP wywołuje dokładnie STOP, telefon przestaje grać, BT pozostaje wybranym źródłem.
  - **T-BTRX-002-B:** z telefonem jasno sygnalizującym brak obsługi STOP wykonywany jest fallback PAUSE; brak wysyłania drugiej komendy przy skutecznym STOP.
  - **T-BTRX-002-C:** ten sam STOP z WWW i przycisku/enkodera (jeśli obsługiwane) ma jednakową semantykę CORE i nie zmienia źródła.
  - **T-BTRX-002-D:** gdy telefon rozłączy się w trakcie STOP/fallback, nie dochodzi do ponownego PLAY, resetu ani zapętlenia komend; wynik odzwierciedla brak potwierdzenia tam, gdzie jest niejednoznaczny.
  - **T-BTRX-002-E:** STOP nie zmienia zapamiętanej głośności ani trybu LINE OUT; po opóźnionych odpowiedziach AVRCP nie odtwarza starego stanu sesji.

#### BTRX-003 — Nieaktywne Bluetooth nie steruje telefonem ani nie dostarcza dźwięku

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** telefon jest fizycznie połączony z VoxOneBT, ale aktywne `SourceId` jest inne niż BT (np. WEB); telefon może niezależnie rozpocząć lub kontynuować własne odtwarzanie.

**Zachowanie:** połączenie może pozostać ustanowione, lecz VoxOne **nie wysyła automatycznie PAUSE/STOP/PLAY** do telefonu z powodu tego, że BT nie jest aktywne, nie wybiera automatycznie BT, nie dekoduje nieaktywnego toru dla lokalnego audio i nie podaje jego PCM do lokalnego wyjścia. Audio aktywnego WEB/SD/HA/DLNA nie jest zagłuszane, miksowane ani przerywane przez zdarzenia A2DP nieaktywnego BT. Status połączenia i metadane mogą być przechowywane tylko w małym modelu runtime wymaganym przez wcześniej zatwierdzone UI.

**Wyjątki / granica techniczna:** minimalna obsługa protokołu BT niezbędna do utrzymania fizycznego połączenia nie jest „odtwarzaniem na wyjściu”. Sformułowanie „nie dekoduje” obejmuje zakaz uruchamiania nieaktywnej ścieżki dekodowania/audio w MAIN, buforowania do późniejszego odsłuchu i zajmowania jej I²S/DAC. Faktyczna możliwość zatrzymania **wewnętrznego** dekodowania w osobnym firmware VoxOneBT bez sterowania telefonem jest **DO WERYFIKACJI / OTWARTE** (`Q-BTRX-INACTIVE-DECODE`): nie deklarować takiego oszczędzania zasobów jako już wykonanego. Jawna komenda użytkownika do telefonu, jeśli w przyszłości osobno zatwierdzona, to inne zdarzenie niż automatyczna reakcja na nieaktywność źródła.

**Trwałość:** aktywny `SourceId`, połączenie, ostatni peer i stan PCM w RAM; brak zapisów NVS/Flash przy każdym zdarzeniu BT. Źródło startowe nadal wynika z `SRC-005`; nie nadpisywać go zdarzeniami połączenia.

**Testy akceptacyjne:**

- **T-BTRX-003-A:** WEB gra → telefon łączy się i rozpoczyna muzykę → WEB gra nieprzerwanie, źródłem jest WEB, brak audio BT na lokalnym wyjściu.
  - **T-BTRX-003-B:** przejście BT → WEB nie powoduje AVRCP PAUSE/STOP do telefonu tylko z powodu nieaktywności BT; tor dekodowania i przekazywania PCM w MAIN jest wyłączony, bez narastania buforów.
  - **T-BTRX-003-C:** gdy telefon wysyła metadane / A2DP state przy aktywnym WEB, nie dochodzi do zmiany źródła ani restartu dekodera WEB.
  - **T-BTRX-003-D:** wielokrotne BT ↔ WEB oraz reconnect telefonu nie powodują równoczesnej własności I²S przez dwa źródła ani wycieków RAM.
  - **T-BTRX-003-E:** HIL na VoxOneBT ustala, czy wewnętrzny dekoder może zostać wstrzymany bez PAUSE/STOP; wynik odnotować jako PASS/PARTIAL/BLOCKED bez zmiany wymogu zakazu audio na wyjściu.

#### BTRX-004 — Jawne PLAY/PAUSE AVRCP; wspólny przycisk zależny od potwierdzonego stanu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** ręcznie wybrane aktywne BT RX; peer fizycznie połączony i zdolny do obsługi AVRCP. Użytkownik wysyła *jawne* PLAY, *jawne* PAUSE lub polecenie wspólnego przycisku PLAY/PAUSE. Model musi rozróżniać zgłoszony i potwierdzony stan telefonu od wysłanego, ale jeszcze niepotwierdzonego zamiaru.

**Zachowanie:** jawne PLAY wysyła **AVRCP PLAY**, jawne PAUSE wysyła **AVRCP PAUSE**, bez zamiany na TOGGLE. Wspólny przycisk przy **potwierdzonym PLAYING** wysyła PAUSE, a przy **potwierdzonym PAUSED/STOPPED** wysyła PLAY. Samo wysłanie komendy nie jest potwierdzeniem faktycznej zmiany stanu telefonu; PLAYER i WWW odzwierciedlają zdarzenia/status bieżącej sesji, nie życzeniowe PLAYING/PAUSED.

**Wyjątki:** jeżeli nie ma aktualnego, wiarygodnego stanu telefonu lub AVRCP jest niedostępne, **nie wolno zgadywać kierunku TOGGLE na podstawie starego stanu**. Dla *połączonego telefonu z potwierdzoną bieżącą sesją*, lecz nieznanym stanem PLAY/PAUSE, `BTRX-013` zatwierdza **jedno** AVRCP PLAY przy pojedynczym naciśnięciu. Brak telefonu podlega `BTRX-006`; nienależące do bieżącej sesji zdarzenia nie mogą decydować o kierunku. Nieznany wynik wysłanej komendy lub sprzeczne callbacki pozostają **OTWARTE technicznie** (`Q-BTRX-TOGGLE-UNKNOWN`). Przy rozłączeniu anulować oczekujące potwierdzenia i ignorować spóźnione zdarzenia z poprzedniego połączenia. Jawny STOP nadal podlega `BTRX-002` (STOP, ewentualnie fallback PAUSE), a nie tej regule. Bez telefonu obowiązuje `BTRX-006`.

**Trwałość:** stany AVRCP/PLAYING/PAUSED/UNKNOWN, sekwencje komend, ich potwierdzenia i generacja połączenia tylko w **RAM**; bez zapisu NVS/Flash. Po restarcie i standby nie odzyskiwać potwierdzonego stanu PLAY z poprzedniej sesji ani nie wysyłać automatycznie PLAY (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-BTRX-004-A:** aktywne BT, potwierdzony PAUSED → jawne PLAY z WWW: dokładnie AVRCP PLAY; po potwierdzeniu telefon gra, bez zmiany `SourceId`.
  - **T-BTRX-004-B:** aktywne BT, potwierdzony PLAYING → jawne PAUSE z urządzenia: dokładnie AVRCP PAUSE; bez przełączenia źródła.
  - **T-BTRX-004-C:** wspólny przycisk przy potwierdzonym PLAYING wysyła PAUSE, przy potwierdzonym PAUSED/STOPPED wysyła PLAY; testować też powrót z PAUSE do PLAY.
  - **T-BTRX-004-D:** sterowanie WWW/3×SW/enkoderem, jeśli adapter je udostępnia, wywołuje tę samą komendę CORE; brak drugiego polecenia z równoległej ścieżki UI.
  - **T-BTRX-004-E:** przy `UNKNOWN`, spóźnionym AVRCP ACK lub świeżo odłączonym peerze wspólny przycisk nie może korzystać ze starego potwierdzenia innej sesji; dla *połączonej bieżącej sesji* kierunek określa `BTRX-013` (pojedyncze PLAY), a brak telefonu nadal `BTRX-006`. Sprzeczne callbacki wymagają HIL; nie deklarować PASS bez dowodu.
  - **T-BTRX-004-F:** wysłanie PLAY/PAUSE bez odpowiedzi peer nie może fałszywie ustawić potwierdzonego stanu ani zapisać go we Flash; zachować możliwość diagnostyki wyniku.

#### BTRX-005 — Ręczny wybór BT udostępnia już trwającą transmisję telefonu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** inne źródło (np. WEB) jest aktywne; telefon jest fizycznie połączony z VoxOneBT i *już odtwarza*; użytkownik świadomie wybiera BT RX. Bieżące PCM/A2DP jest faktycznie dostępne albo stanie się dostępne w wyniku normalnego udostępnienia toru po wyborze BT.

**Zachowanie:** zatrzymać poprzedni lokalny tor audio i zwolnić jego zasoby według `SRC-002`, przekazać prawo do wyjścia jedynemu aktywnemu `SourceId=BT`, rozpocząć podawanie **już trwającej** transmisji telefonu od razu, gdy jest dostępna — **bez dodatkowego PLAY** w VoxOne, bez sztucznego resetu źródła i bez automatycznego wysyłania AVRCP PLAY/PAUSE/STOP do telefonu tylko z powodu zmiany `SourceId`. Telefon nie jest samoczynnie wznawiany lub zatrzymywany.

**Wyjątki / priorytety:** gdy fizyczne połączenie istnieje, lecz nie napływa PCM, nie fabrykować stanu PLAYING ani ciszy udającej odtwarzanie; prezentować prawdziwy stan oczekiwania/braku danych. Nie uruchamiać jednocześnie dwóch torów I²S ani nie buforować nieaktywnego WEB/BT w tle. Dla tej samej już aktywnej pozycji BT ponowny wybór jest no-op (`SRC-003`). **Automatyczne audio po boot/standby jest zabronione** nawet wtedy, gdy konfiguracja źródła startowego wskazuje BT i telefon raportuje historyczny PLAY (`SRC-006`, `PWR-001`). Dopiero nowy świadomy wybór *innego → BT*, jawne PLAY albo nowe zdarzenie startu telefonu, zgodnie z kontraktem, może uruchomić audio po rozruchu. Gdy nie ma telefonu obowiązuje `BTRX-006`.

**Trwałość:** bieżąca dostępność A2DP/PCM, aktywacja toru i czasowe dane przełączania tylko w **RAM**. Zachowana intencja poprzedniego źródła jest lekkim stanem runtime zgodnie z `SRC-002`; nie zapisywać bieżącego stanu telefonu do NVS. Ustawienie źródła startowego (`SRC-005`) nie zmienia się od przełączenia WEB → BT.

**Testy akceptacyjne:**

- **T-BTRX-005-A:** WEB odtwarza; telefon połączony już odtwarza w tle; ręczne WEB → BT daje słyszalny aktualny dźwięk telefonu bez dodatkowego PLAY i bez AVRCP PLAY wysłanego przez VoxOne.
  - **T-BTRX-005-B:** zmiana WEB → BT w tym scenariuszu nie wysyła AVRCP PAUSE/STOP ani nie uruchamia ponownie tracku telefonu; WEB zostaje zwolniony, brak mieszania audio.
  - **T-BTRX-005-C:** jeśli telefon jest połączony, ale bieżący strumień A2DP/PCM nie jest dostępny, VoxOne nie zgłasza fałszywego PLAYING i nie generuje wymuszonego PLAY; po nadejściu poprawnego PCM z aktywnego BT dźwięk staje się słyszalny.
  - **T-BTRX-005-D:** wielokrotne WEB ↔ BT bez wycieków RAM, równoczesnej własności I²S, wyjścia starego PCM ani samoczynnego przełączenia źródła przez BT.
  - **T-BTRX-005-E:** po zwykłym boot z BT ustawionym jako źródło startowe i już grającym telefonem brak automatycznego dźwięku; osobny świadomy wybór WEB → BT po starcie może uruchomić dostępne audio; sam wybór BT → BT nie obchodzi `SRC-003`.
  - **T-BTRX-005-F:** po przełączeniu na WEB i ponownym powrocie zachować wcześniej zatwierdzoną intencję WEB/STOP zgodnie z `SRC-002`; nie zmienić trwałego źródła startowego.

#### BTRX-006 — PLAY przy aktywnym BT bez połączonego telefonu nie inicjuje łączenia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil obsługuje BT RX, użytkownik wybrał aktywne `SourceId=BT`, ale nie ma fizycznie połączonego telefonu; pada jawne PLAY z dowolnego obsługiwanego adaptera.

**Zachowanie:** zachować wybrane BT; PLAYER i WWW prezentują stan **oczekiwania na połączenie telefonu**, bez udawania PLAYING i bez lokalnego audio. Jawne PLAY **nie uruchamia procedury nawiązywania połączenia** z ostatnim telefonem, nie wysyła kolejki AVRCP PLAY do przyszłego peer i nie przełącza na WEB. Używać nazwy lokalnej VoxOneBT oraz pustego tytułu zgodnie ze starszym zatwierdzonym opisem BT bez połączenia; **normalna stała ikona** jest widoczna wyłącznie przy rzeczywistym połączeniu. **Od** przy potwierdzonej awarii modułu obowiązuje jawny wyjątek migania **tej samej ikony**, także bez połączonego telefonu (`BTRX-039/A/B/C`).

**Wyjątki:** zgodność mechanizmów reklamy BT, parowania i reconnect modułu z `BTRX-008/028/032` wymaga weryfikacji w firmware VoxOneBT i HIL (`Q-BTRX-CONNECT-LIFECYCLE`); zakaz dotyczy **inicjowania połączenia przez naciśnięcie PLAY**, a osobny jawny tryb łączenia nie jest funkcją zatwierdzoną w bieżącym wydaniu. Po pojawieniu się połączenia nie wykonywać zaległego PLAY; odtwarzanie wymaga rzeczywistego nowego startu telefonu lub świadomego polecenia zgodnego z `BTRX-001`/`BTRX-004`. Przy module BT offline zamiast fałszywego „telefon połączony” pokazać stan niedostępności toru, bez automatycznej zmiany `SourceId` (`SRC-004`).

**Trwałość:** `waitingForPeer`, stan połączenia i historia jawnych PLAY bez peer wyłącznie w **RAM**. Bez zapisów Flash/NVS i bez kolejki komend po boocie, standby, ponownym połączeniu albo po zmianie źródła. Trwała konfiguracja nazwy VoxOneBT pozostaje nienaruszona.

**Testy akceptacyjne:**

- **T-BTRX-006-A:** aktywne BT bez telefonu → PLAY z urządzenia; `SourceId` nadal BT, informacja o oczekiwaniu, cisza, brak komendy zestawienia połączenia.
  - **T-BTRX-006-B:** BT bez telefonu → PLAY przez WWW; ta sama semantyka co fizyczny adapter, brak aktywacji WEB i brak fałszywego AVRCP PLAY.
  - **T-BTRX-006-C:** po kilkukrotnym PLAY bez peer i późniejszym połączeniu telefonu nie są odtwarzane żadne zaległe komendy AVRCP; samo połączenie nie rozpoczyna audio.
  - **T-BTRX-006-D:** przy braku telefonu **i sprawnym module** wyświetlane są lokalna nazwa i puste metadane; ikona BT połączonego nie jest pokazywana; po połączeniu normalnie świeci od faktycznego stanu linku. Wyjątek awarii modułu reguluje zatwierdzone `BTRX-039` (miganie nawet bez połączenia).
  - **T-BTRX-006-E:** odłączenie modułu VoxOneBT podczas aktywnego BT nie powoduje przełączenia na WEB, automatycznego PLAY ani wiszących kolejek; stan braku gotowości jest widoczny.
  - **T-BTRX-006-F:** powtarzanie PLAY bez telefonu nie powoduje nowych trwałych zapisów, narastania kolejki ani wycieków RAM; źródło startowe nie jest zmieniane.

#### BTRX-007 — Odtwarzanie po ponownym połączeniu telefonu na aktywnym BT

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** przed utratą połączenia aktywnym źródłem było BT RX; użytkownik nie zmienił źródła ani nie przeszedł do standby; telefon ponownie zestawia prawdziwy link i **zaczyna dostarczać rzeczywisty dźwięk A2DP**. Przerwa 10 s z pytania jest przykładem, **nie stałym timeoutem**.

**Zachowanie:** przy niezmienionym `SourceId=BT` skierować nowo napływający dźwięk z aktualnego połączenia na lokalne wyjście niezwłocznie, bez wymagania PLAY na VoxOne i bez wysyłania dodatkowego AVRCP PLAY tylko z powodu reconnectu. Jeśli link został odnowiony, ale audio nie płynie, pozostawić BT bez dźwięku — nie zgłaszać fałszywego PLAYING. Po rozłączeniu przerwać dostęp do starego PCM i unieważnić generację starych zdarzeń.

**Wyjątki i pierwszeństwo:** gdy w międzyczasie wybrano WEB/SD/HA/DLNA, nowy link/PCM nie przełącza na BT ani nie trafia na wyjście (`BTRX-003`). Po pełnym restarcie i po wybudzeniu ze standby obowiązuje brak auto-PLAY (`SRC-006`, `PWR-001`): historyczne statusy ze starej sesji nie są nowym startem audio. Nie wznawiać ani nie emitować wcześniej odłożonych komend AVRCP przy reconnect. Przypadek świadomego ręcznego wyboru BT przy już grającym telefonie nadal reguluje `BTRX-005`. Brak dostępnego toru I²S/PCM sygnalizować prawdziwym stanem, nie symulowanym sukcesem. Dodatkowe priorytety przy ręcznym STOP telefonu przed reconnect wymagają osobnego sprawdzenia; nie wolno odtwarzać starej sesji bez aktualnego PCM.

**Trwałość:** link, sesja/generacja, A2DP, PCM i aktualny stan transportu — **RAM**, tylko dla bieżącego uruchomienia. Nie wprowadzać zapisu do NVS/Flash dla reconnectu. Trwałe ustawienia BT (np. nazwa lokalna) i źródło startowe nie zmieniają się.

**Testy akceptacyjne:**

- **T-BTRX-007-A:** BT aktywne, telefon gra → rozłączenie na 10 s → ponowne połączenie z rzeczywistym A2DP/PCM; na VoxOne audio wraca bez naciśnięcia PLAY i bez AVRCP PLAY wysłanego z MAIN.
  - **T-BTRX-007-B:** BT aktywne → rozłączenie → sam link wraca, ale brak nowego A2DP; brak dźwięku i fałszywego PLAYING, bez wznowienia starego PCM.
  - **T-BTRX-007-C:** podczas przerwy użytkownik zmienia źródło na WEB; reconnect telefonu nie zmienia źródła, nie wycisza WEB i nie dostarcza dźwięku BT na wyjście.
  - **T-BTRX-007-D:** spóźnione A2DP/AVRCP ze starej sesji po nowym połączeniu są ignorowane; tylko bieżąca generacja może zmieniać status i PCM.
  - **T-BTRX-007-E:** po standby/pełnym restarcie stary status PLAYING nie uruchamia lokalnego audio bez nowego dozwolonego zdarzenia, zgodnie z `PWR-001`/`SRC-006`.
  - **T-BTRX-007-F:** seria co najmniej kilku rozłączeń i ponownych połączeń nie powoduje wycieku RAM, podwójnego właściciela I²S ani zapisu bieżących stanów połączenia do Flash; dokładne progi HIL osobno do zdefiniowania.

#### BTRX-008 — VoxOne nie inicjuje automatycznego reconnectu telefonu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** telefon traci lub kończy połączenie z VoxOneBT, niezależnie od tego, czy aktywnym źródłem jest BT, czy inne źródło; zjawisko nie jest jawnym żądaniem ręcznego parowania z osobnej funkcji.

**Zachowanie:** MAIN i VoxOneBT **nie rozpoczynają samodzielnie wychodzących prób połączenia** z ostatnim telefonem tylko dlatego, że link zniknął. Czekają na próbę połączenia rozpoczętą przez telefon. Dopuszczone pozostają pasywna dostępność/reklamowanie usługi BT i przyjęcie połączenia z telefonu; samo wznowienie przez system telefonu jest inicjatywą telefonu, nie automatycznym dial-out VoxOne. Nie zmieniać aktywnego źródła i nie wysyłać AVRCP PLAY podczas utraty lub nawiązania linku.

**Wyjątki i granice:** dedykowany, **jawnie wywołany** tryb łączenia nie należy do zatwierdzonej funkcjonalności tego wydania; nie wywodzić go z parowania standardowego `BTRX-032`. Nie usuwać zapamiętanych sparowań ani nie blokować połączeń przychodzących. Zastane wewnętrzne auto-reconnect w firmware modułu VoxOneBT należy wykryć w audycie i oznaczyć jako **rozbieżność** z celem; nie nazywać go zgodnym bez zmiany kontraktu za zgodą właściciela. `BTRX-006` zakazuje łączenia po PLAY przy braku telefonu; niniejsze wymaganie rozszerza zakaz na automatyczny reconnect w ogóle.

**Trwałość:** stan linku, liczniki disconnect i bieżąca próba połączenia tylko w **RAM**; brak zapisu Flash/NVS przy utracie/odzyskaniu linku. Nie zmieniać trwałej nazwy urządzenia ani istniejących danych sparowania bez odrębnej decyzji.

**Testy akceptacyjne:**

- **T-BTRX-008-A:** telefon połączony → wyłącz Bluetooth w telefonie; w logach MAIN/VoxOneBT nie ma wychodzących prób połączenia do ostatniego telefonu nawet po upływie zwykłego okresu obserwacji HIL.
  - **T-BTRX-008-B:** włącz Bluetooth w telefonie i zainicjuj połączenie z telefonu; VoxOne akceptuje je bez potrzeby przycisku PLAY i bez samoczynnej zmiany `SourceId`.
  - **T-BTRX-008-C:** powtórz rozłączenie przy aktywnym WEB; nie ma outbound reconnect, AVRCP PLAY ani przerwania WEB.
  - **T-BTRX-008-D:** po PLAY przy aktywnym BT bez telefonu nie następuje próba nawiązania linku, brak zaległych komend do późniejszego peer (`BTRX-006`).
  - **T-BTRX-008-E:** po reconnect inicjowanym z telefonu zachowane są trwała lokalna nazwa BT oraz parowanie; brak nadpisania źródła startowego lub ustawień głośności z powodu samego linku (synchronizacja głośności jest osobnym kontraktem).
  - **T-BTRX-008-F:** przetestować realne zachowanie modułu VoxOneBT po nieoczekiwanym zerwaniu RF i po ponownym starcie; jeżeli moduł sam wybiera i wybiera numer ostatniego peer, oznaczyć HIL jako FAIL / rozbieżność, nie „PASS”.

#### BTRX-009 — Ekran po rozłączeniu: bez zmian względem dotychczasowego widoku BT offline

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywnym źródłem pozostaje `SourceId=BT`; dotychczas połączony telefon się rozłącza; fizyczny panel/PLAYER przechodzi do tego samego stanu, który pokazuje obecnie dla **BT wybranego, ale bez telefonu**. Połączenie lub rozłączenie **nie** zmienia źródła.

**Zachowanie:** odtworzyć bez zmian **aktualny referencyjny widok BT bez połączenia** tego samego profilu i rozdzielczości. Zachować wcześniej zatwierdzoną semantykę pól: identyfikacja źródła `Bluetooth`, **lokalna, skonfigurowana nazwa VoxOneBT**, puste pola wykonawcy i tytułu, bez `—` i bez resztek danych telefonu; przy **sprawnym module** ikona fizycznego połączenia BT znika po rzeczywistym rozłączeniu. **Wyjątek świadomie zatwierdzony w:** jeśli to **sam moduł** uległ potwierdzonej awarii, **ta sama ikona miga**, także bez połączonego telefonu (`BTRX-039/A/B/C`). Nie dodawać specjalnego ekranu, nowego paska statusu, wymuszonej ikony STOP/PAUSE ani nowego tekstu tylko dlatego, że telefon się rozłączył. Stan wewnętrzny może oznaczać „brak peer/oczekiwanie”, jak wymaga `BTRX-006`, ale nie jest to nakaz nowego napisu na ekranie. Interfejs WWW korzysta ze spójnych danych, a nie z przestarzałych metadanych; geometria WWW pozostaje zgodna z osobnym kontraktem UI.

**Wyjątki i dowody:** dokładne umiejscowienie pól, typografia i wygląd symbolu transportu w *obecnym* wariancie BT offline muszą zostać utrwalone przez zrzut ekranu/fotografię HIL lub aktualny renderer jako punkt odniesienia; bez tego **nie zgadywać**, czy istniejący symbol oznacza STOP, PAUSE czy jest niewidoczny. Usterka lub brak modułu VoxOneBT (a nie tylko rozłączenie telefonu) może wymagać odrębnego stanu błędu (`Q-SRC-004-E`) i nie jest równoważny zwykłemu BT offline. Gdy aktywne jest WEB, zachować jego widok — nie przełączać PLAYER na ekran BT na skutek rozłączenia (`SRC-001`, `BTRX-003`).

**Trwałość:** stan połączenia, prezentacja pól i metadane peer istnieją tylko w **RAM**; po restarcie nie odtwarzać ostatniej nazwy telefonu jako bieżącej. Trwała konfiguracja **nazwy lokalnej VoxOneBT** jest zachowana. Żadne zdarzenie rozłączenia nie zapisuje nowego layoutu, preferencji ani stanu do Flash/NVS.

**Testy akceptacyjne:**

- **T-BTRX-009-A:** na aktywnym BT bez telefonu zapisać wzorzec widoku (zdjęcie/zrzut) dla danego wyświetlacza; po połączeniu i ponownym rozłączeniu widok wraca do tego wzorca bez nowych elementów i bez zmiany geometrii.
  - **T-BTRX-009-B:** przy **sprawnym module** po rozłączeniu znika ikona fizycznego linku BT i nazwa telefonu, wraca `Bluetooth` i aktualna lokalna nazwa VoxOneBT; artist/title puste, bez myślników. Przy **potwierdzonej awarii modułu** obowiązuje świadomy wyjątek migania tej samej ikony `BTRX-039` od.
  - **T-BTRX-009-C:** po rozłączeniu w czasie PLAYING zatrzymuje się lokalny PCM BT, ale wyświetlacz nie przyjmuje nowego, wymyślonego stanu STOP/PAUSE ani nie pokazuje starego PLAYING jako dowodu połączenia.
  - **T-BTRX-009-D:** po rozłączeniu podczas aktywnego WEB PLAYER nie przechodzi na BT, nie traci metadanych WEB i nie resetuje strumienia WEB.
  - **T-BTRX-009-E:** WWW i lokalny model danych po disconnect nie pokazują poprzedniego telefonu, artist/title ani `connected=true`; nie ma spóźnionych aktualizacji ze starej generacji linku.
  - **T-BTRX-009-F:** na obsługiwanych OLED/TFT powrót do stanu BT offline po disconnect jest zgodny z referencją dla **tego wariantu**; brak nieuzgodnionych zmian pikseli, czcionek i napisów.

#### BTRX-010 — Ignorowanie opóźnionych zdarzeń głośności z poprzedniego połączenia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** telefon odłączył się od VoxOneBT lub nastąpił reconnect, a do MAIN/VoxOneBT dociera zdarzenie AVRCP volume/volumeRevision, ACK albo podobne potwierdzenie należące do poprzedniego połączenia. Dotyczy także przypadku, gdy nowe połączenie jest już aktywne, lecz stare zdarzenie przychodzi później.

**Zachowanie:** przy utracie linku unieważnić prawo *poprzedniej generacji połączenia* do zmiany lokalnej nastawy głośności i stanu LINE OUT. Odrzucić stare zdarzenia (również pozornie poprawne wartości, np. 20%) bez zmiany nastawy, MUTE, informacji publikowanej w PLAYER/WWW i bez synchronizacji wstecz do nowego telefonu. Zmieniana może być tylko wartość wynikająca z autorytatywnego zdarzenia **bieżącej** sesji, zgodnie z jej trybem głośności. Odrzucenie zdarzenia nie przełącza źródła i nie uruchamia audio.

**Wyjątki / priorytety:** sama obecność wartości AVRCP nie dowodzi przynależności do aktualnego połączenia. Konkretny mechanizm identyfikowania generacji, kolejności zdarzeń i timeoutu ACK jest implementacyjny i **DO WERYFIKACJI**; bez możliwości wiarygodnej korelacji nie wolno uznać spóźnionej zmiany za nową. Prawidłowa, świeża zmiana głośności z bieżącego połączenia w normalnym trybie nadal może sterować VoxOne (ustalenie BT); w LINE OUT pierwszeństwo ma `BTRX-012`. Jawna zmiana lokalnej głośności przez użytkownika nie może zostać cofnięta przez stary callback. Odrzucenie starych zdarzeń nie oznacza odrzucania wszystkich zdarzeń po reconnect.

**Trwałość:** identyfikator/generacja linku, oczekujące AVRCP ACK, kolejki i filtr starej sesji — **RAM**, zerowane/unieważniane po rozłączeniu, restarcie i odtworzeniu sesji. Zdarzenie odrzucone nie powoduje **żadnego** zapisu Flash/NVS. Ostatnia ważna głośność VoxOne pozostaje zachowana według już istniejącej polityki trwałości głośności, której sposobu zapisu ten wymóg nie zmienia.

**Testy akceptacyjne:**

- **T-BTRX-010-A:** BT aktywne, głośność 65%, disconnect, opóźnione AVRCP 20% ze starego linku → nadal 65%, brak niespodziewanego MUTE i brak zapisu starej wartości.
  - **T-BTRX-010-B:** disconnect → nowe połączenie → callback głośności ze *starego* linku po nowym handshake → brak zmiany aktualnej głośności.
  - **T-BTRX-010-C:** nowe połączenie i wiarygodne zdarzenie głośności z *nowej* sesji w trybie normalnym → regulacja działa, nie została zablokowana przez filtr starej sesji.
  - **T-BTRX-010-D:** po disconnect użytkownik lokalnie zmienia głośność; opóźniony ACK z poprzedniej sesji nie cofa ręcznej zmiany.
  - **T-BTRX-010-E:** przy nieaktywnym BT i grającym WEB stale volume events nie zmieniają źródła WEB, audio ani jego metadanych.
  - **T-BTRX-010-F:** po kilkukrotnym reconnect, również przy LINE OUT i MUTE, nie występują zmiany z poprzedniej generacji, zbędne zapisy NVS ani wycieki kolejek AVRCP.

#### BTRX-011 — Telefon bez AVRCP Absolute Volume: audio i lokalna regulacja pozostają dostępne

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** telefon jest połączony i może dostarczać A2DP, ale jego faktyczne wsparcie AVRCP Absolute Volume jest nieobecne, odmówione lub nie zostało wiarygodnie potwierdzone. Dotyczy także nieskutecznej próby synchronizacji, której rezultatu nie da się potwierdzić.

**Zachowanie w trybie normalnym:** pozwalać na odtwarzanie przez aktualnie aktywne BT zgodnie z `BTRX-001`/`BTRX-005`; głośność lokalną VoxOne można regulować wszystkimi obsługiwanymi adapterami, bez konieczności synchronizacji telefonu. Nie prezentować lub raportować fikcyjnego „AVRCP synchronized”, nie pokazywać przyjęcia 100% jako faktu bez wiarygodnego potwierdzenia. Nastawa po stronie telefonu pozostaje odpowiedzialnością telefonu.

**Zachowanie w LINE OUT:** lokalny poziom LINE OUT pozostaje **stały** i lokalna regulacja głośności nie przejmuje nad nim kontroli. Jeżeli nie da się ustawić/potwierdzić maksymalnego Absolute Volume, pozwalać na odtwarzanie, a użytkownikowi przekazać zrozumiałą informację, że poziom telefonu może wymagać ręcznej regulacji. Nie udawać, że VoxOne wymusił 100%. Zachowanie lokalnego MUTE pozostaje niezależne.

**Wyjątki / granice:** brak AVRCP Absolute Volume **nie jest** automatycznie brakiem A2DP, a brak potwierdzenia nie może spowodować pętli komend lub zablokowania zwykłego audio. Lokalizacja i treść informacji w WWW/PLAYER oraz sposób rozróżnienia „unsupported” od chwilowego błędu protokołu pozostają **OTWARTE**, bez prawa do zmiany zatwierdzonego layoutu. Żaden fallback nie może zmienić trybu LINE OUT na NORMAL ani usunąć MUTE. Jeżeli peer później wiarygodnie potwierdzi Absolute Volume, można stosować politykę właściwą dla aktualnego trybu (`BTRX-012`); brak samodzielnego przełączenia źródła.

**Trwałość:** zdolności konkretnej sesji, wynik negocjacji i alert „brak synchronizacji” — **RAM**, bez zapisów NVS/Flash przy każdym zdarzeniu. Trwały tryb LINE OUT i istniejące „Max głośność” zachowują dotychczasowe zasady zapisu; normalna nastawa głośności jest od nich odrębna. Nie powstaje osobny zapis poziomu LINE. Brak wsparcia telefonu nie zostaje zapisany jako trwały zakaz synchronizacji dla przyszłych sesji.

**Testy akceptacyjne:**

- **T-BTRX-011-A:** telefon bez Absolute Volume odtwarza A2DP na aktywnym BT; audio nie jest blokowane przez brak synchronizacji.
  - **T-BTRX-011-B:** w normalnym trybie enkoder/WWW (jeżeli adapter obsługuje głośność) zmienia lokalną głośność; UI nie deklaruje wykonanej synchronizacji telefonu.
  - **T-BTRX-011-C:** w LINE OUT przy nieobsługiwanym Absolute Volume audio gra, lokalny poziom LINE pozostaje stały, a użytkownik otrzymuje jasną informację o potrzebie ręcznej regulacji telefonu.
  - **T-BTRX-011-D:** brak wsparcia AVC nie wyłącza MUTE, nie zmienia aktywnego `SourceId` ani nie przełącza trybu LINE OUT.
  - **T-BTRX-011-E:** brak potwierdzenia AVRCP nie wyzwala nieograniczonych żądań sync; diagnostyka/stan UI nie twierdzi, że telefon osiągnął 100%.
  - **T-BTRX-011-F:** po reconnect z telefonem obsługującym AVC polityka sprawdzana jest na nowo; zapamiętany brak wsparcia z poprzedniej sesji nie blokuje aktualnej synchronizacji.

#### BTRX-012 — LINE OUT przywraca 100% AVRCP bez zapętlenia komend

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik włączył LINE OUT; z połączonym, aktualnym telefonem wynegocjowano/wiarygodnie potwierdzono obsługę AVRCP Absolute Volume; sesja podlega zatwierdzonej polityce maksymalnej głośności telefonu. W tej sesji telefon raportuje nowy, prawidłowy poziom poniżej 100%, np. 40%.

**Zachowanie:** bez zmiany stałego lokalnego poziomu LINE OUT przywrócić **maksymalną** głośność AVRCP telefonu (logiczne 100% / maksimum właściwe dla obsługiwanego protokołu). Wysyłać tylko niezbędne, idempotentne polecenia sterujące; nie wysyłać kolejnego SET 100% na samo echo potwierdzonego 100%, nie generować nakładających się żądań i nie blokować pracy CORE. Odpowiedź/ACK pochodząca ze starego połączenia nie może nadpisać bieżącego stanu (`BTRX-010`). Lokalny MUTE pozostaje skuteczny także przy AVRCP telefonu 100%.

**Wyjątki / ochrona przed pętlą:** przy braku AVRCP Absolute Volume lub braku wiarygodnego potwierdzenia stosować `BTRX-011`, bez nieskończonych prób. Przy zmianie połączenia, standby, pełnym restarcie lub odłączeniu telefonu usunąć oczekujące żądania poprzedniej sesji i nie odtwarzać ich na nowym peer. Jeśli telefon uporczywie odrzuca 100%, VoxOne nie może bez końca „walczyć” z telefonem — po **ograniczonych** próbach kończy automatyczne wymuszanie dla bieżącego epizodu, zachowuje LINE OUT i sygnalizuje brak skutecznej synchronizacji. **Reguły powiązane:** `BTRX-014` ogranicza ciągłe egzekwowanie 100% do aktywnego źródła BT (przy połączeniu nadal wysłać początkowe 100% także przy nieaktywnym BT), natomiast `BTRX-015` ustala maksymalnie **3 próby łącznie** w jednej serii niepowodzeń oraz wstrzymanie do nowej sesji telefonu lub rzeczywistej zmiany trybu głośności. Odstępy, timeout potwierdzenia, odporność na spóźnione ACK oraz granica rozróżnienia odmowy od braku wsparcia pozostają OTWARTE technicznie, bez prawa do bezterminowych retry. Nie uznawać zmiany źródła BT↔WEB za nową sesję lub zmianę trybu LINE OUT.

**Trwałość:** oczekujące komendy, ACK, limiter, potwierdzony poziom telefonu i bieżący status wymuszania — **RAM** w danym połączeniu, nie NVS. Trwały tryb LINE OUT i istniejące „Max głośność” nie są modyfikowane przez AVRCP, a ustawiona normalna głośność VoxOne nie jest nadpisywana przez przywracanie 100% telefonu. Powrót do normalnego trybu przywraca oddzielną politykę głośności VoxOne; dokładna kolejność synchronizacji na przełączeniu trybów pozostaje OTWARTA.

**Testy akceptacyjne:**

- **T-BTRX-012-A:** LINE OUT + wspierany AVC + telefon 100% → telefon ustawia 40% → VoxOne wysyła żądanie powrotu do 100% i potwierdzony poziom wraca do maksimum.
  - **T-BTRX-012-B:** echo ACK 100% nie powoduje kolejnego SET 100%; po stabilizacji nie ma serii redundantnych komend.
  - **T-BTRX-012-C:** wielokrotne 40% → 100% nie powoduje wycieku buforów, blokowania audio CORE ani resetu urządzenia; ruch sterujący jest ograniczony.
  - **T-BTRX-012-D:** celowy peer stale odrzucający SET 100% wywołuje skończoną liczbę prób i prawdziwy status braku synchronizacji; LINE OUT i audio pozostają dostępne.
  - **T-BTRX-012-E:** włączenie MUTE przy wymuszonym 100% daje ciszę na lokalnym wyjściu; ani ACK, ani poprawka głośności telefonu nie wyłączają MUTE.
  - **T-BTRX-012-F:** reconnect/zmiana telefonu podczas SET 100% → brak wykonania starego żądania na nowym peer; nowa sesja używa własnej synchronizacji po link-up.
  - **T-BTRX-012-G:** zmiana głośności AVRCP telefonu przy LINE OUT nie zmienia zapisanego „Max głośność” wyznaczającego analogowy poziom LINE ani zapamiętanej normalnej głośności VoxOne; brak dodatkowych zapisów Flash.

#### BTRX-013 — Wspólny PLAY/PAUSE przy nieznanym stanie telefonu wysyła pojedyncze AVRCP PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=BT`, telefon jest fizycznie połączony w *bieżącej generacji sesji* i akceptuje transport AVRCP, lecz jego wiarygodny stan PLAY/PAUSE jest `UNKNOWN` (albo nie dostarczono jeszcze potwierdzonego statusu). Użytkownik uruchamia **wspólny** przycisk PLAY/PAUSE przez dowolny adapter urządzenia.

**Zachowanie:** jedno naciśnięcie skutkuje **dokładnie jednym** żądaniem AVRCP PLAY. Nie obliczać TOGGLE z domniemanego stanu, nie wysyłać równocześnie PAUSE/STOP, nie ustawiać z góry potwierdzonego `PLAYING`, dopóki rzeczywisty stan A2DP/AVRCP go nie potwierdzi. Kolejne naciśnięcie z potwierdzonym stanem podlega `BTRX-004`; samo niepotwierdzone ACK/timeout nie stanowi dowodu, że telefon gra.

**Wyjątki / priorytety:** bez połączonego telefonu obowiązuje `BTRX-006` (oczekiwanie, zero komend i bez wychodzącego reconnectu); po zmianie źródła, disconnect, standby, restarcie i przy starych callbackach nie wolno wykonać odłożonego PLAY. Jeżeli AVRCP jest niedostępne/odmówione, nie twierdzić, że PLAY dotarł. Zachowanie przy *kolejnym* naciśnięciu bez otrzymania statusu (blokada lub nowe pojedyncze PLAY), limity czasu ACK i konflikt A2DP/AVRCP są **OTWARTE**; brak prawa do samodzielnego automatycznego powtarzania komendy.

**Trwałość:** stan `UNKNOWN`, generacja linku, oczekująca komenda i potwierdzenia wyłącznie **RAM**; restart/disconnect unieważnia je. Brak nowego trwałego ustawienia; brak zapisu Flash/NVS przy kliknięciu i zdarzeniu AVRCP.

**Testy akceptacyjne:**

- **T-BTRX-013-A:** aktywne BT + peer połączony + stan UNKNOWN + jedno kliknięcie PLAY/PAUSE → dokładnie jeden AVRCP PLAY, zero PAUSE/STOP.
  - **T-BTRX-013-B:** po komendzie brak ACK → nie raportować fałszywie PLAYING i nie generować automatycznego ciągu PLAY.
  - **T-BTRX-013-C:** potwierdzony PLAYING → kolejne wspólne naciśnięcie wysyła PAUSE według `BTRX-004`.
  - **T-BTRX-013-D:** brak telefonu + kliknięcie → brak AVRCP PLAY, brak wychodzącego łączenia, dotychczasowy ekran BT offline.
  - **T-BTRX-013-E:** spóźniony PLAYING poprzedniej sesji nie służy do kierowania toggle w nowej sesji UNKNOWN.
  - **T-BTRX-013-F:** standby lub zmiana na WEB pomiędzy kliknięciem a wysłaniem → nie realizować starego żądania PLAY i nie przerywać WEB.

#### BTRX-014 — LINE OUT: inicjalne 100% przy połączeniu, później egzekwowanie tylko na aktywnym BT

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** włączony LINE OUT, bieżący połączony telefon z wiarygodnie obsługiwanym AVRCP Absolute Volume. Rozróżnić *pierwszą synchronizację w momencie połączenia* od *późniejszych zmian głośności raportowanych przez telefon*.

**Zachowanie przy połączeniu:** pojedyncza kontrolowana inicjalizacja maksimum (logiczne 100%) **niezależnie od aktywnego SourceId** — zgodnie z uprzednio zatwierdzonym zachowaniem LINE OUT, bez przerwania WEB, zmiany źródła lub rozpoczęcia BT audio. Potwierdzenie wartości nadal wymaga prawdziwego ACK; brak wsparcia AVC → `BTRX-011`.

**Zachowanie po inicjalizacji:** przy `SourceId=BT` zmniejszenie potwierdzonej głośności telefonu poniżej 100% uruchamia ograniczone przywrócenie (`BTRX-012`, `BTRX-015`). Przy `SourceId≠BT` (np. WEB) dalsze zmiany głośności telefonu **nie** wywołują wymuszania 100%; nie sterujemy nieaktywnym telefonem. Przejście WEB→BT nie jest nowym zestawieniem linku i **nie resetuje** limitu nieudanych prób; szczegółowy moment ponownej synchronizacji po zmianie źródła bez świeżego zdarzenia AVRCP pozostaje **OTWARTE**, a każda ewentualna próba nadal podlega limitowi `BTRX-015`.

**Wyjątki / priorytety:** nie powtarzać inicjalnego SET 100% w pętli na echo/ACK. Link-up, link-down i zmiana źródła podczas oczekującej komendy wymagają sprawdzenia aktualnej sesji i aktywnego SourceId *w chwili wysłania*; wysłane wcześniej pojedyncze żądanie z fazy link-up nie może być odtwarzane bezterminowo. Nie zmieniać lokalnego poziomu LINE, MUTE ani nastawy normalnej; brak AVRCP Absolute Volume nie blokuje A2DP. Nie wymuszać 100% przy innym źródle tylko z powodu zdarzenia głośności po fazie link-up.

**Trwałość:** połączenie, potwierdzony poziom telefonu, flaga fazy initial-sync, source i limiter — **RAM**. Tryb LINE OUT i istniejące „Max głośność” zachowują dotychczasową trwałość; brak nowego pola LINE i zapisów Flash/NVS od każdej zmiany peer-volume.

**Testy akceptacyjne:**

- **T-BTRX-014-A:** aktywne WEB + LINE OUT + nowe połączenie telefonu z AVC → jedno kontrolowane ustawienie 100% przy link-up; WEB nadal gra, aktywne źródło pozostaje WEB.
  - **T-BTRX-014-B:** po udanym initial-sync telefon zmienia 100%→40%, a WEB nadal jest aktywne → brak kolejnego SET 100%, brak zmiany lokalnej głośności/LINE.
  - **T-BTRX-014-C:** przy aktywnym BT, wiarygodne 100%→40% → uruchamia się ograniczona próba przywrócenia 100%.
  - **T-BTRX-014-D:** telefon bez Absolute Volume + WEB aktywne → brak fikcyjnego 100% i brak zalewu komend; WEB nieprzerwane.
  - **T-BTRX-014-E:** przełączenie BT→WEB przed wysłaniem wymuszenia poprzestawieniowego → nie kierować spóźnionego wymuszenia do nieaktywnego BT; stara sesja nie zmienia MUTE ani SourceId.
  - **T-BTRX-014-F:** przełączenie WEB→BT nie odświeża bezwarunkowo budżetu `BTRX-015`; brak niekontrolowanego SET 100% na samo przełączenie.

#### BTRX-015 — Maksymalnie trzy próby wymuszenia maksimum AVRCP w LINE OUT

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywna próba synchronizacji maksymalnej głośności telefonu w LINE OUT nie przyniosła wiarygodnego potwierdzenia 100%, telefon odrzuca polecenia lub konsekwentnie raportuje niższą wartość. Dotyczy początkowej synchronizacji przy link-up oraz późniejszego wymuszania przy aktywnym BT (`BTRX-014`).

**Zachowanie:** w pojedynczej **serii niepowodzeń** wolno wysłać maksymalnie **3 żądania SET 100% łącznie (pierwsze + najwyżej dwa ponowienia)**. Każde następne wysyłane dopiero po ocenie wyniku poprzedniego, bez równoległych ACK i bez spin-loop. Po trzeciej nieskutecznej próbie przejść do `SYNC_FAILED/SUSPENDED` dla bieżącej sesji/trybu i **wstrzymać automatyczne wymuszanie**. Pokazać komunikat o nieskutecznej synchronizacji (w LINE OUT poziom telefonu może wymagać regulacji ręcznej); nie przedstawiać 100% jako osiągniętej wartości bez potwierdzenia. Utrzymać odtwarzanie A2DP, lokalny LINE i MUTE.

**Wyjątki / szczegóły otwarte:** odstępy i timeouty ACK, rozróżnienie `unsupported`, `timeout` i `rejected`, zachowanie przy braku linku w środku sekwencji, antyspam w przypadku powtarzalnej odmowy, miejsce i sformułowanie komunikatu w istniejącym layoucie — **OTWARTE** do audytu i decyzji. Żaden wynik nie może powodować niekontrolowanego łączenia, autoplay po restarcie/standby lub obejścia MUTE. Nie wprowadzać zapisu licznika prób do NVS.

**Trwałość:** licznik prób, sesja, rezultat, blokada `SUSPENDED` i komunikat — **RAM** na czas sesji; disconnect usuwa/uniemożliwia użycie starych oczekujących żądań. Trwały tryb LINE OUT, istniejące „Max głośność” i normalna nastawa nie są modyfikowane przez retry/odmowę. Stan nieweryfikowalny nie staje się trwałym „100%”.

**Testy akceptacyjne:**

- **T-BTRX-015-A:** telefon stale odrzuca: dokładnie 3 żądania maksimum (pierwsze + 2 retry), czwarte i dalsze nie są wysyłane; widoczna informacja o błędzie.
  - **T-BTRX-015-B:** brak ACK: co najwyżej 3 żądania w jednej serii, żadne dwa równoczesne, brak blokady CORE i audio.
  - **T-BTRX-015-C:** po trzech niepowodzeniach niższa głośność raportowana ponownie → bez nowego wymuszenia w tej samej sesji/trybie.
  - **T-BTRX-015-D:** nowa rzeczywista sesja telefonu po disconnect → nowy budżet do 3 prób; stary ACK nie może go zużyć ani zresetować.
  - **T-BTRX-015-E:** przełączenie LINE→NORMAL→LINE → nowa dozwolona seria, bez wpływu na zapamiętaną lokalną głośność normalną.
  - **T-BTRX-015-F:** przełączanie źródeł WEB↔BT, ponowne wybranie BT i retry timer nie odblokowują zawieszonego limitu.
  - **T-BTRX-015-G:** peer bez AVC: brak udawania udanej synchronizacji, jasne ostrzeżenie, A2DP możliwe (`BTRX-011`).
  - **T-BTRX-015-H:** LINE OUT + MUTE + peer uporczywie odrzuca → wyjście pozostaje wyciszone, nie występuje restart ani nadmierne alokacje.

#### BTRX-016 — Kolejne PLAY/PAUSE nie duplikuje oczekującej komendy AVRCP

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=BT`, bieżący telefon jest połączony, stan odtwarzania nie został wiarygodnie potwierdzony; po pierwszym naciśnięciu wspólnego PLAY/PAUSE wysłano pojedynczą komendę AVRCP PLAY zgodnie z `BTRX-013` i trwa oczekiwanie na wynik. Użytkownik ponownie naciska ten sam wspólny przycisk przez dowolny adapter.

**Zachowanie:** w czasie jednej **oczekującej** próby nie wysyłać kolejnego PLAY, PAUSE ani TOGGLE; nie budować kolejki opóźnionych kliknięć i nie uznawać pierwszego PLAY za wykonany bez wiarygodnego stanu bieżącego telefonu/A2DP. Dopiero rzeczywiste potwierdzenie albo **zakończenie próby** (wiarygodny błąd lub timeout) pozwala rozpatrzyć *nowe, późniejsze* naciśnięcie zgodnie z aktualnym stanem. Jeśli po timeout nadal `UNKNOWN`, nowa świadoma akcja podlega `BTRX-013` (pojedyncze PLAY); nie jest automatycznym retry.

**Wyjątki i priorytety:** jawne STOP, zmiana źródła, disconnect, standby, restart i zmiana generacji sesji anulują oczekującą operację i jej zaległe żądania. Nie blokować nadrzędnego STOP ani krytycznych akcji tylko dlatego, że czekamy na PLAY ACK. `NEXT/PREV` stanowią odrębne jawne polecenia (`BTRX-017`), ale także nie mogą używać starej sesji; szczegóły współbieżności wielu jawnych komend transportu są **OTWARTE technicznie**. Timeout ACK, rozróżnienie ACK transportowego od rzeczywistego PLAYING oraz sprzeczne raporty A2DP/AVRCP pozostają **OTWARTE**; nie wymyślać wartości czasu ani automatycznego ponawiania.

**Trwałość:** flaga `pending`, generacja linku, identyfikator żądania, deadline i rezultat wyłącznie **RAM**; brak NVS/Flash dla kliknięć lub ACK. Po restarcie i reconnect stare komendy nie mogą wrócić.

**Testy akceptacyjne:**

- **T-BTRX-016-A:** przy BT aktywnym i `UNKNOWN` pierwsze wspólne kliknięcie wysyła dokładnie jeden AVRCP PLAY (`BTRX-013`).
  - **T-BTRX-016-B:** pięć kolejnych kliknięć podczas niepotwierdzonego PLAY → liczba wysłanych PLAY nadal wynosi 1; zero PAUSE/TOGGLE i zero odłożonych komend.
  - **T-BTRX-016-C:** bieżąca sesja potwierdza PLAYING → kolejne *nowe* naciśnięcie wysyła PAUSE zgodnie z `BTRX-004`, bez automatycznego odtworzenia ignorowanych kliknięć.
  - **T-BTRX-016-D:** próba kończy się timeoutem, stan nadal UNKNOWN → **nowe** świadome kliknięcie może wysłać jeden PLAY; samo upłynięcie czasu nie wysyła niczego.
  - **T-BTRX-016-E:** disconnect/reconnect w trakcie `pending` → odpowiedź starej generacji ignorowana, nowy telefon nie otrzymuje opóźnionego PLAY.
  - **T-BTRX-016-F:** STOP lub wybór WEB podczas `pending` → brak opóźnionego PLAY i brak zakłócenia audio WEB; STOP nie jest blokowany.
  - **T-BTRX-016-G:** wstrzymanie/potwierdzenie AVRCP nie blokuje UI, WebSocket, AudioTask ani MUTE; brak wycieku/zwiększającej się kolejki po wielu naciśnięciach.

#### BTRX-017 — NEXT/PREV sterują utworami telefonu przez AVRCP, bez zmiany źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik wysyła jawne NEXT albo PREV przy aktywnym `SourceId=BT` i telefonie połączonym w aktualnej sesji; zdarzenie może pochodzić z WWW, przycisku fizycznego lub enkodera, jeśli adapter udostępnia tę akcję.

**Zachowanie:** NEXT generuje pojedyncze polecenie **AVRCP NEXT**, a PREV pojedyncze **AVRCP PREV** do bieżącego telefonu, bez zmiany `SourceId`, bez wyboru stacji WEB, bez restartu lokalnej sesji BT i bez dokonywania niepotwierdzonej zmiany tytułu. Ewentualna zmiana utworu/metadata następuje dopiero po wiarygodnym zgłoszeniu przez bieżącą sesję. Zachować jednego właściciela lokalnego audio (`SRC-001`).

**Wyjątki:** bez połączonego telefonu nie wysyłać komend ani nie kolejować ich na przyszłość, nie inicjować połączenia (`BTRX-006`, `BTRX-008`). Przy innym aktywnym źródle NEXT/PREV realizują **jego** kontrakt, nigdy AVRCP telefonu nieaktywnego (`BTRX-003`). Gdy telefon odrzuca/ignoruje NEXT lub PREV, pozostawić BT aktywne, nie udawać zmiany utworu ani nie robić automatycznych serii powtórzeń; dokładna polityka komunikatu przy braku AVRCP — **OTWARTE**. STOP/standby/disconnect unieważniają komendy oczekujące, a nie odtwarzają ich w nowej sesji.

**Trwałość:** komendy AVRCP, ewentualne potwierdzenia i wynik przełączenia są tylko **RAM**; brak NVS/Flash i brak modyfikacji playlist WEB lub ustawień źródła startowego.

**Testy akceptacyjne:**

- **T-BTRX-017-A:** BT aktywne i peer połączony → NEXT wysyła jeden AVRCP NEXT; nadal aktywne BT, żadnej zmiany zapisanej stacji WEB.
  - **T-BTRX-017-B:** analogiczny PREV → jeden AVRCP PREV, brak zmiany `SourceId`.
  - **T-BTRX-017-C:** przy aktywnym WEB, telefon nadal podłączony → NEXT/PREV sterują wyłącznie radiem według `WEB-005`–`WEB-006` i `WEB-017`, bez komend AVRCP.
  - **T-BTRX-017-D:** BT bez telefonu → NEXT/PREV nie wysyłają AVRCP, nie powodują wychodzącego łączenia ani nie tworzą kolejki przyszłych komend.
  - **T-BTRX-017-E:** telefon ignoruje/odrzuca AVRCP NEXT → nie pojawia się fałszywy nowy utwór, nie następuje przejście na WEB ani seria automatycznych ponowień.
  - **T-BTRX-017-F:** disconnect między kliknięciem a wysłaniem → komenda nie trafia do kolejnego telefonu; brak starych metadanych i zmian głośności.
  - **T-BTRX-017-G:** ta sama semantyka NEXT/PREV z dostępnych adapterów WWW, 3×SW i enkodera (z uwzględnieniem capabilities); brak rozbieżności lokalny/WWW.

#### BTRX-018 — PAUSE Bluetooth używa wspólnej zasady prezentacji nieodtwarzanego audio

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący telefon pozostaje fizycznie połączony, źródłem aktywnym jest BT RX, a odtwarzanie telefonu przechodzi w **wiarygodnie potwierdzony PAUSE** (np. przez Spotify), przy zachowaniu tego samego linku i sesji. Nie traktować samego wysłania AVRCP PAUSE bez potwierdzenia jako dowodu stanu.

**Zachowanie:** zachować w PLAYER nazwę telefonu jako nazwę bieżącego źródła/„stacji”, pokazać potwierdzony stan **PAUSE** istniejącą prezentacją transportu; **wyczyścić pola prezentacyjne wykonawcy, tytułu, kodeka, bitrate i źródłowej częstotliwości próbkowania**, żeby nie sugerowały aktywnego odtwarzania — analogicznie do czyszczenia danych na WEB STOP (`WEB-034`). Zachować rzeczywiste połączenie BT, odpowiednią ikonę połączenia oraz trwałą lokalną nazwę VoxOneBT (niewyświetlaną jako nazwa telefonu, póki peer jest połączony). WWW ma prezentować te same wartości wspólnego modelu; nie dodawać nowego ekranu ani zmieniać geometrii OLED/TFT.

**Wyjątki i granice:** PAUSE **nie jest STOP**: nie wysyłać AVRCP STOP tylko po to, by wyczyścić UI; nie rozłączać telefonu, nie usuwać parowania i nie zmieniać aktywnego źródła. `BTRX-009` określa osobno wygląd po fizycznym rozłączeniu i nie wolno zastępować go widokiem PAUSE. Sam chwilowy niedobór PCM przy nadal zgłoszonym PLAYING nie jest automatycznie potwierdzonym PAUSE. Po wznowieniu PLAY dane artist/title/codec/bitrate/sample rate wolno pokazać **dopiero po wiarygodnym przypisaniu ich do bieżącej sesji i utworu**, bez odtwarzania niezweryfikowanych informacji poprzedniego utworu/telefonu. Kwestię przywracania metadanych z RAM po PLAY oraz zachowania nowych danych w PAUSE **rozstrzygają późniejsze `BTRX-019` i `BTRX-021`: nie publikować bez nowego wiarygodnego zdarzenia**. Zachowanie STOP dla połączonego BT rozstrzyga `BTRX-020`; końcowy błąd odtwarzania aktywnego BT czyści pola bieżącego audio zgodnie z META-A i pokazuje błąd, lecz informację o telefonie wolno zachować tylko przy nadal potwierdzonym linku. Fizyczne rozłączenie stosuje `BTRX-009` i usuwa dawną nazwę telefonu. Inne niepotwierdzone stany nie są przez to uznane za końcowy błąd. Wspólny kierunek UI **nie** zatwierdza tu automatycznie niewymienionych szczegółów HA/DLNA/SD.

**Trwałość:** potwierdzony stan PAUSE, metadane widoczne w UI, sesja/link i ewentualny bufor logiczny na potrzeby sprawdzenia aktualności — tylko **RAM**. Po disconnect obowiązuje czyszczenie `BTRX-009`; po restart/standby brak autonomicznego PLAY `SRC-006`/`PWR-001`. Nie zapisywać nazw utworów, zdarzeń PAUSE ani parametrów audio do Flash/NVS; nie zmieniać trwałej nazwy rozgłaszanej BT.

**Testy akceptacyjne:**

- **T-BTRX-018-A:** BT gra z potwierdzonym `artist=Pink Floyd`, `title=Time` → telefon wysyła potwierdzony PAUSE → PLAYER pokazuje PAUSE i nazwę telefonu, pola wykonawca/tytuł/codec/bitrate/sourceSampleRate są puste.
  - **T-BTRX-018-B:** to samo w WWW i na lokalnym OLED/TFT: zgodne puste pola i rzeczywisty stan PAUSE, bez zmiany zatwierdzonej geometrii.
  - **T-BTRX-018-C:** po PAUSE link pozostaje podłączony, ikona połączenia widoczna, bez samoczynnego AVRCP STOP/disconnect; lokalny tor audio nie gra.
  - **T-BTRX-018-D:** samo wysłanie AVRCP PAUSE, bez potwierdzenia stanu → nie zgłaszać fałszywie potwierdzonego PAUSE; brak przypisywania starych danych do nowej sesji.
  - **T-BTRX-018-E:** po fizycznym disconnect ekran wraca do istniejącego BT offline zgodnie z `BTRX-009`, nie pozostaje na widoku PAUSE z nazwą starego telefonu.
  - **T-BTRX-018-F:** po ponownym PLAY metadata są prezentowane tylko gdy pochodzą z bieżącego, wiarygodnie potwierdzonego utworu; stary callback innej sesji nie może ich ponownie wstawić.
  - **T-BTRX-018-G:** WEB STOP nadal zachowuje nazwę stacji i czyści dane zgodnie z `WEB-034`; przy aktywnym WEB telefoniczne PAUSE nie może wyczyścić metadanych WEB ani zmienić jego odtwarzania.

#### BTRX-019 — Ponowne PLAY nie przywraca starych metadanych z RAM

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący telefon pozostaje połączony; stan odtwarzania był potwierdzony jako PAUSE i pola dynamiczne zostały wyczyszczone według `BTRX-018`; użytkownik lub telefon ponownie uruchamia odtwarzanie. To samo kryterium świeżości obowiązuje po potwierdzonym STOP i następnym PLAY (`BTRX-020`).

**Zachowanie:** po wznowieniu odtwarzania **nie przywracać automatycznie** ostatniego wykonawcy, tytułu ani parametrów z cache/RAM, nawet jeśli oprogramowanie przypuszcza, że to ten sam utwór. Zachować nazwę aktualnie podłączonego telefonu i prawdziwy stan transportu. Pola dynamiczne pozostają **puste**, dopóki bieżący telefon nie przekaże **nowych, wiarygodnych** danych możliwych do przypisania do bieżącej sesji i wznowionego odtwarzania; każde pole uzupełnia się wyłącznie, gdy jego wartość jest dostępna. Prawdziwy dźwięk A2DP może rozpocząć się przed przyjściem metadanych — nie blokować audio, nie wysyłać dodatkowego PLAY tylko dla danych.

**Wyjątki / granice:** dane dostarczone **wyłącznie podczas poprzedniego PAUSE/STOP** nie mogą być publikowane po PLAY jako nowe. Spóźnione zdarzenia poprzedniego telefonu, utworu lub generacji połączenia ignorować (`BTRX-010`, `BTRX-018`, `BTRX-021`). Nie uznawać samego polecenia PLAY bez potwierdzenia za dowód nowego odtwarzania. Techniczne kryterium identyfikowania „nowego” eventu na granicy równoczesnych zdarzeń metadata/A2DP/AVRCP pozostaje **OTWARTE DO WERYFIKACJI**; nie wymyślać wartości timeout ani nie uzupełniać danych na podstawie zgadywanego ID utworu. Gdy po wznowieniu telefon nie wysyła metadanych, pola pozostają puste bez limitu czasu narzucającego fikcyjną wartość.

**Trwałość:** widoczne metadane, znaczniki świeżości, stany transportu i ewentualne bufory diagnostyczne wyłącznie **RAM** w aktualnej sesji. Nie zapisywać nazw utworów ani stanu wznowienia w NVS/Flash. Dotychczasowe trwałe ustawienia, nazwa rozgłaszana BT i wybór źródła startowego bez zmian.

**Testy akceptacyjne:**

- **T-BTRX-019-A:** BT gra z metadanymi → potwierdzony PAUSE → wznowienie PLAY bez nowego zdarzenia metadanych: wykonawca i tytuł nadal puste na OLED/TFT i WWW; dźwięk może grać.
  - **T-BTRX-019-B:** po wznowieniu bieżący telefon wysyła nowy wiarygodny `artist/title`: wspólny model i wyświetlacze pokazują je bez restartu audio.
  - **T-BTRX-019-C:** po wznowieniu nadchodzi tylko tytuł: pokazany jest tytuł, wykonawca pozostaje pusty; nie wstawiać poprzedniego wykonawcy.
  - **T-BTRX-019-D:** metadane odebrane wyłącznie podczas PAUSE nie są automatycznie ujawniane po PLAY bez nowego zdarzenia aktualnej transmisji.
  - **T-BTRX-019-E:** po disconnect/reconnect przychodzi spóźniony callback starego telefonu: nie uzupełnia pól nowej sesji; aktywne BT pozostaje jedynym lokalnym źródłem audio.
  - **T-BTRX-019-F:** PLAY bez potwierdzenia stanu nie wymusza publikacji metadanych ani nie tworzy drugiej komendy w pending (`BTRX-016`).
  - **T-BTRX-019-G:** brak nowych metadanych przez dłuższy czas nie generuje zastępczych tekstów, dodatkowych reconnectów, zapisów Flash ani skoków zużycia RAM.

#### BTRX-020 — Potwierdzony STOP Bluetooth czyści bieżące metadane

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=BT`, telefon jest fizycznie połączony, VoxOne otrzymuje wiarygodne potwierdzenie stanu **STOPPED** telefonu (np. po poleceniu STOP z `BTRX-002`); nie wystarcza samo nadanie AVRCP STOP bez zmiany potwierdzonego stanu.

**Zachowanie:** pozostawić nazwę telefonu jako nazwę bieżącego źródła, fizyczne połączenie i ikonę BT; pokazywać istniejącą prezentację **STOP**. Natychmiast wyczyścić w modelu wspólnym `artist`, `title`, `codec`, `bitrate`, `sourceSampleRate` oraz odpowiadające im pola PLAYER/WWW. Nie zrywać połączenia, nie zmieniać `SourceId`, nie kasować parowania ani zapisanych ustawień. Samo STOP nie jest rozkazem zmiany źródła.

**Wyjątki / granice:** jeśli telefon **nie obsługuje AVRCP STOP** i po fallback z `BTRX-002` wiarygodnie potwierdzi **PAUSED**, pokazywać **PAUSE** zgodnie z `BTRX-018`, a nie fałszywy STOP. Jeśli transport jest `UNKNOWN` lub polecenie STOP oczekuje, nie udawać potwierdzonego STOP; wciąż nie prezentować starych danych jako nowych. Fizyczny disconnect ma pierwszeństwo w prezentacji według `BTRX-009`: nie pokazywać nazwy dawnego telefonu ani nowego ekranu STOP po rozłączeniu. Nie aktualizować dynamicznych pól z opóźnionych zdarzeń poprzedniej sesji.

**Trwałość:** STOP i widoczność metadanych są stanem **RAM** bieżącej sesji; nic nie zapisuje się do NVS/Flash. Trwała konfiguracja BT/LINE OUT/źródła startowego bez zmian. Po restarcie i standby nie wykonywać autoplay (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-BTRX-020-A:** podczas grania BT z potwierdzonymi metadanymi AVRCP STOP → potwierdzony STOPPED: nadal nazwa telefonu + STOP, puste artist/title/codec/bitrate/sample rate i niezmieniony `SourceId=BT`.
  - **T-BTRX-020-B:** to samo w WWW i na wszystkich wyświetlaczach obsługiwanych przez profil, bez rozbieżności lub zmiany layoutu.
  - **T-BTRX-020-C:** wysłano STOP, ale brak potwierdzenia STOPPED: nie raportować fałszywego sukcesu STOP; zachować prawdziwy stan transportu.
  - **T-BTRX-020-D:** fallback AVRCP STOP→PAUSE z potwierdzonym PAUSED: UI pokazuje PAUSE, nie STOP; pola dynamiczne puste.
  - **T-BTRX-020-E:** po STOP peer nadal podłączony, ikona BT obecna, brak autoprzestawienia na WEB i brak utraty parowania.
  - **T-BTRX-020-F:** disconnect po STOP: wraca istniejący widok BT offline (`BTRX-009`) bez pozostawionej nazwy starego telefonu.
  - **T-BTRX-020-G:** STOP → ponowny PLAY bez nowych metadata: pola pozostają puste zgodnie z `BTRX-019`.

#### BTRX-021 — Zdarzenia metadanych podczas PAUSE nie są wyświetlane

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=BT`, telefon jest nadal połączony, transport ma **wiarygodnie potwierdzony PAUSED**; telefon przesyła nowy tytuł lub wykonawcę (np. zmiana utworu w Spotify, bez rozpoczęcia odtwarzania).

**Zachowanie:** **nie pokazywać** na PLAYER i WWW nowych metadanych utworu otrzymanych podczas PAUSE; pola wykonawcy, tytułu i parametrów bieżącego odtwarzania pozostają puste w modelu prezentacyjnym. Nie wysyłać z tego powodu AVRCP PLAY, nie wzbudzać toru audio, nie przełączać źródła. Po faktycznym wznowieniu obowiązuje `BTRX-019`: wymagane **nowe metadane**, nie automatyczne odtworzenie cache z PAUSE.

**Wyjątki / granice:** pole nazwy telefonu i ikona fizycznego linku pozostają widoczne (`BTRX-018`). Jeżeli telefon zacznie realnie odtwarzać w trakcie zmiany utworu, przejść zgodnie z potwierdzonym stanem; żadnych danych z poprzedniej generacji lub telefonu. Metadata dla BT połączonego, lecz **nieaktywnego** źródła nie mogą nadpisać PLAYER aktualnego WEB/DLNA (`SRC-001`, `BTRX-003`). Ochrona spóźnionych i nieuporządkowanych zdarzeń musi zostać sprawdzona, bez domyślnych opóźnień i nowych timeoutów.

**Trwałość:** dynamiczne zdarzenia metadanych i ewentualne cache diagnostyczne wyłącznie **RAM**, bez Flash/NVS. Nie zmieniać trwałej listy WEB, nazwy BT ani ustawień użytkownika.

**Testy akceptacyjne:**

- **T-BTRX-021-A:** potwierdzony PAUSE → telefon wysyła nowy `title`: PLAYER/WWW nadal mają pusty tytuł i wykonawcę.
  - **T-BTRX-021-B:** w stanie PAUSE telefon wysyła `artist`, `title`, `album` i parametry audio: pola dynamiczne nadal puste, bez nowych napisów lub fikcyjnego PLAY.
  - **T-BTRX-021-C:** PAUSE + nowy utwór → PLAY bez nowego metadata event: pola pozostają puste; nowe dane po PLAY uzupełniają tylko dostępne pola.
  - **T-BTRX-021-D:** zmiana utworu podczas PAUSE nie zmienia SourceId, nie inicjuje A2DP audio, nie zrywa połączenia i nie wysyła AVRCP PLAY.
  - **T-BTRX-021-E:** callback z PAUSE starego telefonu po reconnect nie zmienia UI nowego telefonu.
  - **T-BTRX-021-F:** gdy aktywnym źródłem jest WEB, telefon na PAUSE wysyła metadata: WEB dalej gra i zachowuje własne pola, brak audio BT i błędnego przełączenia źródła.
  - **T-BTRX-021-G:** OLED/TFT i WWW korzystają z identycznego modelu prezentacyjnego, nie przywracają tekstów po cyklicznym odświeżeniu i nie zwiększają liczby zapisów NVS.

#### BTRX-022 — Brak potwierdzenia AVRCP PLAY po timeoutcie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący `SourceId=BT`, jeden telefon fizycznie połączony; pojedyncza komenda AVRCP PLAY została wysłana na świadome żądanie użytkownika, w tym przy `UNKNOWN` (`BTRX-013`). Oczekiwanie obejmuje odpowiedź transportową potwierdzającą stan, jak również rzeczywisty początek nowego A2DP w bieżącej generacji sesji. Przed końcem `BTRX-022-A` działa blokada zdublowanych komend (`BTRX-016`).

**Zachowanie:** po upływie **5 sekund** bez wiarygodnego potwierdzenia i bez rozpoczęcia rzeczywistego A2DP zakończyć próbę, zwolnić `pending`, pozostawić aktywne BT, zachować ostatni **wiarygodny** stan odtwarzania (gdy brak potwierdzenia: `UNKNOWN`), **nie** nadawać automatycznie kolejnego AVRCP PLAY, PAUSE ani TOGGLE. Nowe świadome PLAY użytkownika po zakończeniu próby może wysłać jedno AVRCP PLAY; nie jest to automatyczny retry. Bez telefonu nie wysyłać niczego (`BTRX-006`). Nie utożsamiać wysłania komendy z potwierdzeniem PLAYING.

**Wyjątki i pierwszeństwo:** jeżeli realny A2DP zacznie płynąć przed zakończeniem oczekiwania, obsłużyć dźwięk aktywnego BT zgodnie z `BTRX-001` nawet bez ACK AVRCP; jeżeli po timeoutcie nadejdzie **nowa wiarygodna transmisja** z obecnego telefonu, nie blokować dźwięku tylko dlatego, że poprzednie AVRCP się nie powiodło. Spóźnione ACK poprzedniej próby nie może ponownie otworzyć `pending`, wysłać PLAY ani nadpisać nowszego stanu. STOP, zmiana źródła, disconnect, standby, restart lub zmiana generacji sesji anulują operację i jej deadline natychmiast. STOP, POWER, MUTE, UI i aktualny tor audio nie mogą być blokowane oczekiwaniem. Nie ustanawiać automatycznego łączenia ani wyjątku od `PWR-001`/`BTRX-024`.

**Trwałość:** `pending`, deadline, numer próby, znacznik generacji peera oraz status odpowiedzi wyłącznie w **RAM**; reset po restarcie i unieważnienie po disconnect/standby. Brak trwałego retry, trwałych kolejek poleceń, zapisów Flash/NVS. Nazwa BT, źródło startowe, MUTE, LINE OUT i nastawy głośności nie ulegają zmianie.

**Testy akceptacyjne:**

- **T-BTRX-022-A:** brak ACK i A2DP przez 5 s → `pending=false`, stan nie jest fikcyjnie PLAYING, brak automatycznego PLAY/TOGGLE, nadal `SourceId=BT`.
  - **T-BTRX-022-B:** dodatkowe PLAY/PAUSE w trakcie `pending` nie wysyła kolejnego polecenia; osobne, nowe PLAY **po** timeoutcie może wysłać dokładnie jedno AVRCP PLAY.
  - **T-BTRX-022-C:** spóźnione ACK wygasłej próby lub starego połączenia nie zmienia modelu i nie inicjuje PLAY ani innego polecenia.
  - **T-BTRX-022-D:** STOP/standby/zmiana źródła/disconnect przed timeoutem anuluje oczekiwanie; nie ma późniejszego retry, zablokowanego UI ani samoczynnego audio.
  - **T-BTRX-022-E:** realne A2DP bieżącego telefonu bez ACK AVRCP podczas oczekiwania jest słyszalne przy aktywnym BT; również nowy, poprawny A2DP po timeoutcie nie jest blokowany.
  - **T-BTRX-022-F:** timeout nie powoduje wyjścia z BT, resetu modułu VoxOneBT, zmiany MUTE/LINE OUT lub zapisów NVS.
  - **T-BTRX-022-G:** brak telefonu + PLAY oraz przełączenie WEB→BT na PAUSE nie generują automatycznych komend (`BTRX-006`, `BTRX-025`).

#### BTRX-023 — Jeden fizycznie połączony telefon Bluetooth RX

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT oferuje BT RX i telefon A posiada aktywne połączenie. Telefon B inicjuje drugie połączenie lub próbuje przejąć sesję. Aktywny `SourceId` VoxOne może być BT albo inne źródło.

**Zachowanie:** w jednej chwili **maksymalnie jeden połączony telefon** jest bieżącym peerem BT RX. Dopóki istnieje połączenie A, próba B nie może rozłączyć A, zmienić peer na B, przejąć PCM, metadanych, AVRCP, głośności ani wymusić przełączenia `SourceId`. Nie inicjować automatycznego przełączania ani rozłączania telefonu A w celu obsługi B. Po rzeczywistym rozłączeniu A telefon B **może sam zainicjować** nowe połączenie; nie oznacza to automatycznego wychodzącego łączenia z B (`BTRX-008`).

**Wyjątki / granice:** wcześniejsze parowanie/bondowanie wielu urządzeń może pozostać możliwe, o ile nie tworzy dwóch równoczesnych połączeń; trwałe parowania, politykę przepełnienia i brak ręcznego usuwania określają `BTRX-028/031/033/034`. Jeśli A utraci link podczas próby B, akceptacja B wymaga zakończenia starej generacji sesji; callbacki A nie mogą sterować B (`BTRX-010`). Ograniczenia konkretnego firmware modułu do sprawdzenia; nie wolno uznać samego A2DP „single sink” za dowód kompletnej izolacji AVRCP.

**Trwałość:** informacja o aktywnym peerze, generacja linku, pending transportu i bieżące metadane tylko **RAM**. Istnienie trwałych bondów nie stanowi zgody na równoczesne aktywne połączenia ani na automatyczny reconnect. Nie modyfikować hasła, głośności, nazwy BT ani źródła startowego.

**Testy akceptacyjne:**

- **T-BTRX-023-A:** A połączony, B inicjuje połączenie → jednocześnie najwyżej jeden peer, A pozostaje połączony, nie otrzymujemy PCM ani metadanych B.
  - **T-BTRX-023-B:** A połączony i aktywne BT PLAYING, B próbuje → bez przerwania dźwięku A, bez skoku głośności i zmiany `SourceId`.
  - **T-BTRX-023-C:** A połączony przy aktywnym WEB, B próbuje → nadal WEB, brak audio BT i bez przejęcia AVRCP/metadanych przez B.
  - **T-BTRX-023-D:** A rozłącza się; B z własnej inicjatywy łączy się → B staje się jedynym peerem, zerowane stare metadane i ACK A; nie występuje wychodzące łączenie VoxOne.
  - **T-BTRX-023-E:** callback A dociera po połączeniu B → ignorowany według generacji sesji, bez zanieczyszczenia danych lub głośności B.
  - **T-BTRX-023-F:** szybkie naprzemienne próby A/B, także podczas STOP/PAUSE i MUTE → bez dual-link, podwójnego audio, restartu CORE, wycieku RAM i pętli reconnectu.
  - **T-BTRX-023-G:** ta sama semantyka na każdym profilu deklarującym BT RX; profil bez BT RX nie wystawia źródła (`SRC-004-C`).

#### BTRX-024 — Wybudzenie BT ze standby bez wznowienia starego odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** VoxOne przeszedł do standby, gdy BT było aktywne lub telefon odtwarzał; po wybudzeniu z POWER może zachować fizyczne połączenie BT albo otrzymać ponownie strumień A2DP, którego rozpoczęcie nie jest nową, świadomą akcją PLAY.

**Zachowanie:** po wybudzeniu **nie otwierać lokalnego toru na pozostały z poprzedniej sesji strumień** i nie wysyłać automatycznego AVRCP PLAY. Stan intencji odtwarzania sprzed standby jest anulowany dla autowznawiania. Odtwarzanie BT jest dopuszczalne dopiero po **nowej świadomej akcji PLAY** z telefonu lub obsługi VoxOne, dla aktywnego BT, i po wiarygodnym zgłoszeniu aktualnego dźwięku A2DP. Sam fakt link-up lub sam napływ resztkowych/starych PCM po wybudzeniu nie jest nowym PLAY. Bez nowej akcji stan pozostaje bez odtwarzania i bez fałszywych metadanych.

**Wyjątki / pierwszeństwo:** `BTRX-001`/`BTRX-005`/`BTRX-007` dopuszczają odtwarzanie aktualnego A2DP w normalnej pracy, **ale nie uchylają** świadomie zatwierdzonego zakazu po standby (`PWR-001`). Jeżeli telefon samoczynnie przysyła nowy strumień bez rozróżnialnej intencji użytkownika, nie interpretować go jako pozwolenia na autoplay; mechanizm wykrywania nowego PLAY vs. automatyczne wznowienie przez telefon wymaga osobnego audytu/HIL i pozostaje **OTWARTY technicznie**. W standby link BT jest rozłączony (`PWR-004`), a po wybudzeniu obowiązuje źródło startowe i świeży ekran bez audio (`PWR-002/005`).

**Trwałość:** ograniczenie autoplay obowiązuje po każdym wybudzeniu. Ewentualna generacja wznowienia i flaga `await_fresh_play` tylko **RAM**, kasowana wyłącznie przez wiarygodne nowe zdarzenie PLAY bieżącej sesji; nie utrwalać automatycznie intencji PLAY w NVS. Ustawienie wybranego źródła startowego, normalna głośność, LINE OUT i bondy BT pozostają nienaruszone.

**Testy akceptacyjne:**

- **T-BTRX-024-A:** BT gra → standby → wybudzenie przy nadal połączonym telefonie → brak audio i automatycznego AVRCP PLAY aż do nowego świadomego PLAY.
  - **T-BTRX-024-B:** BT gra → standby → telefon zrywa/odnawia połączenie i automatycznie wysyła PCM → bez autoodtwarzania tylko od reconnect (`PWR-001`).
  - **T-BTRX-024-C:** po wybudzeniu i nowym PLAY w telefonie, aktywne BT → audio zaczyna grać bez dodatkowego PLAY w VoxOne, gdy faktyczny A2DP jest dostępny.
  - **T-BTRX-024-D:** po wybudzeniu i jawnej komendzie PLAY VoxOne → jedna komenda AVRCP do bieżącego peer; bez starych ACK i duplikacji (`BTRX-016`).
  - **T-BTRX-024-E:** po wybudzeniu przy aktywnym WEB — samo połączenie i PLAY telefonu nie zmienia `SourceId` ani nie kieruje dźwięku BT na wyjście.
  - **T-BTRX-024-F:** spóźnione eventy A2DP/metadata sprzed standby nie powodują odtwarzania, odświeżenia starych metadanych lub utraty MUTE.
  - **T-BTRX-024-G:** wielokrotne standby/wake z MUTE/LINE OUT/odłączonym telefonem → brak samoczynnego audio, błędnej regulacji i zapisu intencji PLAY do Flash.

#### BTRX-022-A — Pięciosekundowy timeout pojedynczej próby AVRCP PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne BT, połączony peer; od chwili **faktycznego wysłania** pojedynczego żądania AVRCP PLAY startuje monotoniczny deadline **5 000 ms** dla bieżącej generacji sesji i komendy. Nie odliczać od kliknięcia, jeżeli komenda nie została jeszcze wysłana; czas nie jest globalnym timeoutem A2DP, Wi-Fi ani buforowania WEB.

**Zachowanie:** do deadline `pending` blokuje powtórną komendę wspólnego PLAY/PAUSE (`BTRX-016`). Wiarygodne potwierdzenie transportu albo nowy rzeczywisty A2DP bieżącej sesji kończą oczekiwanie wcześniej; przy braku obu po upływie 5 s oznaczyć próbę jako zakończoną i stosować `BTRX-022`. Odtwarzanie i późniejsze zdarzenia telefonu są obsługiwane niezależnie od tego deadline, bez zablokowania GUI lub audio.

**Wyjątki:** STOP, zmiana źródła, standby, restart, disconnect oraz nowe połączenie unieważniają deadline. Zdarzenie starej próby nie może anulować nowej, a opóźnione ACK nie może odtworzyć starego `pending`. Przypadki niejednoznacznych/sprzecznych raportów AVRCP/A2DP wymagają ustalenia wiarygodności zdarzeń w kodzie i HIL; nie stanowią zgody na inny timeout albo ukryte auto-retry.

**Trwałość:** deadline, timestamp wysłania i identyfikator próby tylko **RAM**; żadnego zapisu do Flash/NVS. Upływ czasu nie zmienia konfiguracji, trwałych bondów ani źródła startowego.

**Testy akceptacyjne:**

- **T-BTRX-022-A-1:** od chwili rzeczywistego dispatch do 4 999 ms bez ACK/A2DP `pending` nadal obowiązuje; po 5 000 ms kończy się (z tolerancją harmonogramu wykonania, bez wcześniejszego timeoutu).
  - **T-BTRX-022-A-2:** naciśnięcie PLAY/PAUSE w 1 s i 4 s nie tworzy duplikatów AVRCP; nowe, świadome PLAY po zamknięciu próby rozpoczyna nową operację z nowym 5-sekundowym terminem.
  - **T-BTRX-022-A-3:** wiarygodny ACK albo A2DP w 3 s kończy `pending` przed upływem 5 s; brak niepotrzebnego oczekiwania do deadline.
  - **T-BTRX-022-A-4:** STOP/standby/disconnect/wybór WEB w 4 s unieważnia timer; po 5 s brak opóźnionego PLAY i zmiany SourceId.
  - **T-BTRX-022-A-5:** spóźnione ACK przy 6 s po wygasłej próbie nie usuwa aktywnego nowszego stanu; żaden timeout nie dotyka NVS.
  - **T-BTRX-022-A-6:** wielokrotne próby po ręcznym PLAY nie blokują głównej pętli, interfejsu WWW, MUTE ani strumienia audio; brak niekontrolowanego wzrostu RAM.

#### BTRX-025 — Ręczny wybór Bluetooth przy wstrzymanym telefonie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** VoxOne odtwarza inne źródło, np. WEB; telefon pozostaje fizycznie połączony z VoxOneBT i jego odtwarzanie jest wiarygodnie `PAUSED`. Użytkownik **ręcznie** wybiera źródło BT przez dowolny adapter sterowania.

**Zachowanie:** `SourceId` przechodzi na BT, poprzedni tor audio jest zatrzymany/zwolniony zgodnie z `SRC-001`/`SRC-002`, BT pozostaje połączony i nie emituje automatycznie AVRCP PLAY. PLAYER i WWW pokazują stan PAUSE i bieżący peer, bez dynamicznych danych utworu (`BTRX-018`, `BTRX-021`). Odtwarzanie może rozpocząć tylko **nowa świadoma komenda PLAY** z telefonu lub VoxOne; wtedy obowiązują `BTRX-001`, `BTRX-004`, `BTRX-019`.

**Wyjątki i pierwszeństwo:** jeżeli telefon **już rzeczywiście gra**, ręczny wybór BT udostępnia bieżący dźwięk natychmiast według `BTRX-005`; nie zamieniać tego w wymóg kolejnego PLAY. Jeśli telefon jest rozłączony — zachowanie `BTRX-006` i `BTRX-009`; nie inicjować łączenia. Jeśli telefon bez wyraźnego nowego PLAY zaczyna nadawać PCM wyłącznie jako stary strumień po wybudzeniu ze standby, obowiązuje zakaz `BTRX-024`/`PWR-001`. Nieprzekonujący/nieznany stan transportu nie jest tu automatycznie klasyfikowany jako PAUSE; logika `UNKNOWN` nadal wynika z `BTRX-013`/`BTRX-022` i wymaga HIL.

**Trwałość:** bieżący transport, peer, `SourceId` i ostatnia intencja w RAM; wybór BT nie nadpisuje skonfigurowanego trwałego źródła startowego (`SRC-005`), ani nie zapisuje metadanych do Flash/NVS. Po pełnym restarcie obowiązuje brak auto-PLAY (`SRC-006`).

**Testy akceptacyjne:**

- **T-BTRX-025-A:** WEB gra, BT peer PAUSED → ręcznie wybierz BT: WEB stop, BT aktywne, brak AVRCP PLAY, cisza.
  - **T-BTRX-025-B:** po wejściu na BT przy PAUSED PLAYER/WWW pokazują bieżący peer i PAUSE, artysta/tytuł/parametry audio puste; brak zmian layoutu.
  - **T-BTRX-025-C:** następne świadome PLAY na telefonie → A2DP gra przy aktywnym BT; nowe metadane mogą zostać pokazane dopiero zgodnie z `BTRX-019`.
  - **T-BTRX-025-D:** następne świadome PLAY z VoxOne → jedna komenda AVRCP PLAY; brak dubli i zgodność z timeoutem `BTRX-022-A`.
  - **T-BTRX-025-E:** analogiczny wybór BT, lecz telefon już PLAYING: audio słyszalne od razu bez dodatkowego PLAY (`BTRX-005`).
  - **T-BTRX-025-F:** brak telefonu oraz wybór BT: bez autołączenia, dotychczasowy ekran bez peer (`BTRX-006`, `BTRX-009`).
  - **T-BTRX-025-G:** wielokrotne wybieranie już aktywnego BT w PAUSED pozostaje no-op (`SRC-003`), bez zmian source, AVRCP i NVS.
  - **T-BTRX-025-H:** standby/wake z poprzednim BT PLAYING: nie obejść `PWR-001`/`BTRX-024` przez wybór BT.

#### BTRX-026 — Automatyczne odzyskiwanie niesprawnego modułu VoxOneBT bez zmiany źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT przestaje odpowiadać, traci komunikację MAIN↔BT, zawiesza się lub sygnalizuje niezdatność; profil posiada BT RX i sprzętowo/programowo dostępną niedestrukcyjną ścieżkę odzyskania modułu. Awaria może wystąpić przy aktywnym BT albo gdy BT jest nieaktywnym, ale nadal istniejącym połączeniem.

**Zachowanie:** zachować niezmieniony bieżący `SourceId`; oznaczyć moduł jako niedostępny/odzyskiwany i bezpiecznie odłączyć lokalną nieaktualną ścieżkę audio. Podjąć **kontrolowaną automatyczną próbę przywrócenia funkcjonalności modułu** przy użyciu potwierdzonej capability (np. dostępnego bezpiecznego mechanizmu resetu/reinicjalizacji BT, jeżeli istnieje). Po powrocie modułu odświeżyć status i umożliwić normalne połączenie inicjowane przez telefon; nie uruchamiać muzyki na podstawie starego PCM. Jeśli recovery nie jest sprzętowo dostępne albo próba nie powiedzie się, pozostać na wybranym źródle (jeśli było BT), zasygnalizować niedostępność w istniejącym modelu UI/API i umożliwić normalne sterowanie innymi funkcjami.

**Granice i wyjątki:** **nie** przełączać samoczynnie BT→WEB ani innego źródła; **nie** inicjować wychodzącego połączenia do telefonu (`BTRX-008`); nie usuwać parowań ani zapisanej nazwy; nie wykonywać factory reset, aktualizacji firmware BT ani restartu całego MAIN w ramach tej decyzji; nie zakładać, że każdy profil ma pin resetu. Liczba prób jest ograniczona do **maksymalnie trzech łącznie** zgodnie z `BTRX-029`; po ich niepowodzeniu obowiązuje `BTRX-030`. Odstępy kolejnych prób i timeout jednej próby zostały następnie **ZATWIERDZONE** w `BTRX-035`/`BTRX-036` (5 s, 15 s i maksymalnie 10 s). Warunek rozpoznania awarii, wiarygodne kryterium zdrowia modułu, komunikat UI i mechanizm power/reset pozostają **OTWARTE technicznie**. STOP, standby, zmiana źródła i nowsze zdarzenia użytkownika mają pierwszeństwo nad opóźnionymi callbackami recovery. Jeśli moduł i telefon ponownie nawiążą sesję, stosować `BTRX-007`, `BTRX-010`, `BTRX-023` i `BTRX-024` zależnie od kontekstu.

**Trwałość:** stan awarii, licznik prób, generacja sesji, oczekujące callbacki i timery tylko w **RAM**; żadnego zapisu Flash/NVS przy samych próbach. Zapisane bondy, nazwa rozgłaszana, źródło startowe, LINE OUT i ustawienia użytkownika pozostają nienaruszone; polityka przechowywania jest zgodna z `BTRX-027/028`.

**Testy akceptacyjne:**

- **T-BTRX-026-A:** aktywne BT, zasymulowana/wykryta awaria osobnego modułu → `SourceId` nadal BT, bez przejścia WEB i bez nieaktualnego PCM na wyjściu.
  - **T-BTRX-026-B:** dostępny, potwierdzony mechanizm recovery → pierwsza kontrolowana próba po awarii bez zatrzymania pracy UI/sterowania; dla kolejnych prób i limitu obowiązuje `BTRX-029` (maks. trzy łącznie), a po wyczerpaniu `BTRX-030`.
  - **T-BTRX-026-C:** profil/moduł bez wspieranej ścieżki recovery → brak wywołania niezdefiniowanego GPIO/resetu, brak restartu MAIN; status niedostępności i pełna obsługa innych źródeł.
  - **T-BTRX-026-D:** po odzyskaniu statusu modułu bez zainicjowanego przez telefon połączenia → nie ma wychodzącego automatycznego reconnectu ani automatycznego AVRCP PLAY.
  - **T-BTRX-026-E:** awaria przy aktywnym WEB i fizycznie obecnym BT → WEB nadal gra, bez samoczynnego przejścia na BT, bez miksowania audio.
  - **T-BTRX-026-F:** wielokrotna awaria/odtworzenie i spóźnione zdarzenia starej sesji → nie zmieniają `SourceId`, MUTE, głośności, metadanych ani uprawnień toru audio; brak narastania zasobów po zakończeniu prób.
  - **T-BTRX-026-G:** po recovery wcześniej sparowany telefon może sam ponownie zainicjować połączenie; bondy, nazwa BT oraz ustawienia przeżywają naprawę bez factory reset/NVS zapisów retry.

#### BTRX-027 — Stała odkrywalność i parowanie podczas pracy Bluetooth; trwała nazwa z WWW

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT działa prawidłowo, Bluetooth jest włączony i umożliwia reklamowanie/odkrywanie oraz parowanie. Obowiązuje także wtedy, gdy aktywnym źródłem MAIN jest WEB, a nie BT; brak automatycznego wyboru BT po znalezieniu/połączeniu telefonu. W standby połączenie telefonu jest rozłączane (`PWR-004`); Recovery i awaria modułu podlegają własnej polityce (`BTRX-026`).

**Zachowanie:** przy działającym BT nazwa VoxOneBT jest widoczna podczas wyszukiwania urządzeń i dostępna dla inicjowanego przez telefon parowania; nie wymaga dodatkowego ręcznego uruchomienia okresowego „okna parowania”. Nazwa rozgłaszana jest konfigurowana przez WWW i utrzymuje się po restarcie/reinicjalizacji modułu. Na zmianę nazwy nie reagować zmianą aktywnego źródła ani uruchomieniem audio. Utrzymać `BTRX-023`: jeśli połączony jest już telefon A, drugi telefon B nie może przejąć sesji — sama widoczność nie uprawnia do równoległego połączenia.

**Wyjątki i bezpieczeństwo:** kiedy BT jest celowo wyłączony, w standby bez BT lub w trakcie awarii/Recovery, nie wymagać odkrywalności niemożliwej sprzętowo; czas niedostępności ma odpowiadać rzeczywistemu stanowi. Standardowe parowanie bez dodatkowego kroku VoxOne określa zatwierdzony `BTRX-032`; brak listy WWW i ręcznego kasowania określają `BTRX-033/034`. Rzeczywista odporność parowania na nieautoryzowany dostęp oraz konflikt równoległych prób pozostają **DO WERYFIKACJI / OTWARTE TECHNICZNIE**; nie dopisywać niezatwierdzonego trybu otwartego dostępu do sterowania WWW. Nie nadpisywać firmware BT ani hasła WWW zmianą nazwy.

**Trwałość:** nazwa rozgłaszana musi być trwała (pamięć nieulotna zgodnie z implementacją modułu/MAIN); odkrywalność jest stanem runtime, bez cyklicznych zapisów Flash. Sama lista odkryć ani skanów nie jest zapisywana; bondy wg `BTRX-028`.

**Testy akceptacyjne:**

- **T-BTRX-027-A:** BT aktywne, brak telefonu → z nowego telefonu można wykryć moduł pod skonfigurowaną nazwą i rozpocząć parowanie bez włączania specjalnego trybu.
  - **T-BTRX-027-B:** WEB gra, BT działa → widoczność/parowanie nadal dostępne, a aktywne źródło i dźwięk WEB nie zmieniają się od samego wyszukania/parowania.
  - **T-BTRX-027-C:** zmiana nazwy w WWW → po rzeczywistym zastosowaniu konfiguracji urządzenia zewnętrzne widzą nową nazwę, bez resetu ustawień audio ani zmiany `SourceId`.
  - **T-BTRX-027-D:** po pełnym restarcie lub kontrolowanej reinicjalizacji BT nowa nazwa nadal obowiązuje; brak powrotu do niezamówionej nazwy domyślnej.
  - **T-BTRX-027-E:** połączony A, telefon B wykrywa nazwę → B nie uzyskuje drugiego równoległego połączenia i nie wypiera A (`BTRX-023`).
  - **T-BTRX-027-F:** moduł jest niedostępny/BT wyłączony → UI nie udaje dostępnej odkrywalności; po przywróceniu działania zgodnie z `BTRX-026` urządzenie ponownie staje się widoczne.
  - **T-BTRX-027-G:** wielokrotne wyszukiwanie i zmiana aktywnego źródła nie generują zapisów NVS od samej odkrywalności; aktualizacja nazwy jest zapisywana wyłącznie jako świadoma zmiana konfiguracji.

#### BTRX-028 — Wiele trwale sparowanych telefonów, lecz jeden aktywny peer

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł BT obsługuje bondy/pamięć urządzeń, które inicjowały parowanie; użytkownik posiada co najmniej dwa telefony. Dotyczy BT RX w profilach wyposażonych w VoxOneBT.

**Zachowanie:** pamiętać **więcej niż jeden** zatwierdzony telefon (co najmniej dwa bondy), aby wcześniejsze parowanie nie musiało być powtarzane po każdym przełączeniu telefonu. Jednocześnie utrzymywać **maksymalnie jedno fizyczne połączenie A2DP/AVRCP**, zgodnie z `BTRX-023`. Po rozłączeniu A telefon B, już sparowany, może sam zainicjować nowe połączenie bez wymazywania A. Lista bondów nie określa priorytetu, nie inicjuje wychodzącego reconnectu (`BTRX-008`) ani nie pozwala zastąpić aktywnego A przez B.

**Wyjątki / otwarte:** rzeczywista maksymalna pojemność pamięci — **DO WERYFIKACJI**; politykę przepełnienia określa `BTRX-031`: usunąć najstarszy bond przy skutecznym dodaniu nowego parowania. Przy zwykłym dodawaniu telefonu nie usuwać wszystkich parowań ani aktywnego połączenia; warunki bezpiecznego wykonania opisuje `BTRX-031`. Pełny factory reset podlega `RESET-A`. Brak listy parowań w WWW i brak ręcznego kasowania rozstrzygają zatwierdzone `BTRX-033/034`. Techniczny mechanizm selektywnego usuwania najstarszego wpisu, poziom ochrony, ewentualny eksport diagnostyczny pozostają **OTWARTE / DO WERYFIKACJI**. Pełny factory reset usuwa wszystkie bondy zgodnie z RESET-A; sposób potwierdzenia przez moduł wymaga implementacji i HIL. Nie utożsamiać zapamiętanego peera z połączonym.

**Trwałość:** bondy są przechowywane w pamięci nieulotnej odpowiedniej warstwy MAIN/VoxOneBT i trwają przez zwykły restart/power-cycle oraz niedestrukcyjne recovery (`BTRX-026`). Pełny factory reset usuwa je także w VoxOneBT (`RESET-A`). Bieżący peer, sesje audio/AVRCP i pending są tylko **RAM**. Nie wykonywać ciągłych zapisów bondów przy każdej ramce, odtwarzaniu lub reconnect.

**Testy akceptacyjne:**

- **T-BTRX-028-A:** sparować telefony A i B jeden po drugim → po odłączeniu B ponownie połączyć A bez ponownego parowania.
  - **T-BTRX-028-B:** A połączony, B wcześniej sparowany próbuje połączyć się → A nie traci połączenia, nie ma dwóch aktywnych peerów.
  - **T-BTRX-028-C:** rozłączyć A, B sam inicjuje połączenie → BT używa B, z danymi i głośnością nowej sesji, bez spóźnionych zdarzeń A.
  - **T-BTRX-028-D:** po pełnym restarcie MAIN/modułu oba telefony pozostają sparowane, ale nie są automatycznie łączone wychodzącym żądaniem VoxOne.
  - **T-BTRX-028-E:** niedestrukcyjne recovery modułu BT nie usuwa bondów A/B, a nowa sesja nadal dopuszcza tylko jeden telefon.
  - **T-BTRX-028-F:** wybranie WEB przy połączonym telefonie nie kasuje bondów ani nie rozpoczyna audio z telefonu; późniejszy powrót BT zachowuje zasady `BTRX-005`/`BTRX-025`.
  - **T-BTRX-028-G:** gdy lista jest pełna, dołączenie nowego telefonu przestrzega jawnie zatwierdzonego `BTRX-031`: ewentualne usunięcie **wyłącznie najstarszego** bondu w związku z nowym parowaniem, bez kasowania innych, bez naruszenia aktywnego połączenia; przed polityka była OTWARTA.

#### BTRX-029 — Maksymalnie trzy próby automatycznego odzyskania VoxOneBT

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT uległ wykrytej awarii; dla danego profilu i modułu istnieje **potwierdzona, bezpieczna możliwość** odzyskania (`BTRX-026`), bez restartu MAIN ani destrukcyjnego resetu NVS. Dotyczy jednej epizodycznej awarii; próba to pojedyncze rzeczywiste rozpoczęcie procedury recovery modułu, nie każdy okres oczekiwania ani pojedynczy ping diagnostyczny.

**Zachowanie:** rozpocząć co najwyżej **trzy próby łącznie (pierwsza + maksymalnie dwie kolejne)**. Między kolejnymi nieudanymi próbami stosować **rosnące odstępy** (druga po dłuższym oczekiwaniu niż pierwszy start, trzecia po dłuższym niż druga); dokładne wartości odtąd regulują zatwierdzone `BTRX-035` i `BTRX-036` (kolejno 5 s, 15 s; timeout 10 s). W jednym momencie może działać tylko jedna próba; bez nakładania resetów, z ograniczoną pracą CPU i nadal responsywnym UI. Po potwierdzonym przywróceniu zdrowia modułu zakończyć bieżącą sekwencję; nie uruchamiać zaległych prób.

**Wyjątki:** przy braku możliwości sprzętowego odzyskania **zero prób ryzykownego resetu** — stan błędu według `BTRX-026/030`; bez fałszywego liczenia prób jako wykonanych. Awaria przy aktywnym WEB nie przełącza na BT ani nie zatrzymuje WEB. Nowy świadomy wybór użytkownika (w tym STOP, źródło, standby) nie może być cofnięty przez spóźnione zdarzenia. Wykrywanie początku/końca epizodu awarii i sposób resetowania budżetu przy krótkiej poprawie pozostają **OTWARTE**; nie wolno przez krótkie fluktuacje przekroczyć trzech prób dla pojedynczej awarii.

**Trwałość:** licznik prób, timeouty, generacja i status recovery wyłącznie **RAM**; bez zapisów NVS/Flash podczas retry. Nazwa VoxOneBT, bondy, konfiguracja urządzenia i ustawienia audio pozostają zachowane; restart sprzętowy MAIN nie jest częścią automatycznej polityki.

**Testy akceptacyjne:**

- **T-BTRX-029-A:** indukowana awaria przy aktywnym BT i potwierdzonym recovery → nie więcej niż trzy rzeczywiste uruchomienia naprawy; `SourceId` cały czas BT.
  - **T-BTRX-029-B:** pierwsze dwie próby zakończone niepowodzeniem → trzecia jest poprzedzona dłuższym odstępem niż druga; konkretne czasy mierzyć według `BTRX-035` (5 s i 15 s od zakończenia poprzedniej nieudanej próby), timeout każdej próby według `BTRX-036`.
  - **T-BTRX-029-C:** recovery odnosi sukces przy pierwszej lub drugiej próbie → zaplanowane pozostałe próby są anulowane i nie wykonują się.
  - **T-BTRX-029-D:** brak capability bezpiecznego recovery → brak wywołań nieistniejącego GPIO/resetu, brak restartu MAIN, czytelna niedostępność modułu.
  - **T-BTRX-029-E:** wielokrotne błędy/późne potwierdzenia nie uruchamiają nakładających się procedur ani więcej niż trzech prób w tym samym epizodzie.
  - **T-BTRX-029-F:** awaria podczas WEB PLAY → WEB i jego audio działają dalej, recovery BT nie zmienia źródła ani nie wprowadza PCM BT.
  - **T-BTRX-029-G:** UI, WWW, inne źródła, MUTE oraz POWER pozostają responsywne, a retry nie powoduje wzrostu zapisów NVS ani wycieku zasobów.

#### BTRX-030 — Wyczerpanie prób recovery: zatrzymanie automatyki i sygnalizacja błędu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wykorzystano wszystkie trzy dozwolone próby z `BTRX-029` bez potwierdzonego sukcesu; jeżeli mechanizm naprawy nie istnieje, automatyka nie jest uruchamiana (`BTRX-026/029`).

**Zachowanie:** zakończyć sekwencję recovery, anulować jej timery i przejść do stanu **niedostępny / wymaga interwencji użytkownika**. W istniejącym modelu statusu pokazać jednoznaczny błąd BT na PLAYER, o ile layout to umożliwia, i w WWW; szczegółowy komunikat oraz sposób jego wywołania w UI są **OTWARTE**. Pozostać przy dotychczasowym `SourceId`, bez automatycznego BT→WEB, bez wznawiania starego PCM, bez automatycznego łączenia telefonu i bez restartu MAIN. Czekać na **nową, świadomą akcję użytkownika** przed kolejnym cyklem recovery — nie zapętlać prób co kilka minut.

**Wyjątki:** STOP, zmiana źródła i POWER mają nadal normalne znaczenie; nie interpretować ich samoczynnie jako resetu błędu lub autoryzacji nowego recovery. Konkretna akcja pozwalająca ręcznie ponowić recovery (np. dostępna w UI lub protokole), jej potwierdzenie i sposób przywrócenia statusu są **OTWARTE** i nie tworzą nowego przycisku/endpointu bez decyzji. Jeśli BT wróci samoistnie, status musi odzwierciedlać rzeczywiste zdrowie modułu, lecz nie wolno retroaktywnie uruchamiać starej sekwencji prób lub odtwarzania.

**Trwałość:** błąd i blokada automatycznego retry w bieżącym runtime są w **RAM**; nie zapisywać powtarzanych błędów do NVS. Trwałość informacji o ostatniej awarii po twardym restarcie i mechanika resetu blokady pozostają **OTWARTE**. Bondy, nazwa, ustawienia LINE/MUTE i dane użytkownika nie są czyszczone.

**Testy akceptacyjne:**

- **T-BTRX-030-A:** trzy nieudane próby → dokładnie stan błędu i brak czwartej próby automatycznej, nawet po długim oczekiwaniu.
  - **T-BTRX-030-B:** przy aktywnym BT po wyczerpaniu prób nadal BT jako źródło, brak dźwięku oraz czytelny błąd, bez przejścia WEB.
  - **T-BTRX-030-C:** przy aktywnym WEB awaria BT nie przerywa radia, a po trzech porażkach dostępna jest diagnostyka błędu.
  - **T-BTRX-030-D:** STOP/POWER/zmiana źródła nie uruchamiają automatycznie nowego cyklu naprawy, nie wznawiają starego audio ani nie zmieniają zapisanych ustawień.
  - **T-BTRX-030-E:** brak wsparcia recovery → błąd bez ryzykownego resetu, bez sztucznie wykazanych trzech wykonanych prób.
  - **T-BTRX-030-F:** po długim okresie błędu nie narastają timery/uchwyty, nie ma cyklicznych zapisów Flash/NVS, system i inne źródła pozostają sterowalne.
  - **T-BTRX-030-G:** samoistny powrót modułu bez nowej świadomej akcji nie wywołuje starego PLAY ani automatycznego reconnectu telefonu; status zdrowia odzwierciedla faktyczną dostępność.

#### BTRX-031 — Automatyczne zastąpienie najstarszego sparowania przy pełnej pamięci

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** urządzenie przyjmuje **nowe, dopuszczone parowanie** z telefonu, a pojemność trwałego magazynu bondów została osiągnięta. Musi istnieć wspierany mechanizm odróżnienia najstarszego zapamiętanego bondu i usunięcia tylko tego wpisu. Jeśli telefon jest już sparowany, ponowna sesja nie powoduje wymiany wpisów wyłącznie dlatego, że pamięć jest pełna.

**Zachowanie:** aby zrobić miejsce dla nowego, zatwierdzonego parowania, **automatycznie usunąć dokładnie najstarszy bond**, pozostawić pozostałe wpisy i zapisać nowe parowanie. Nie usuwać całej listy. „Najstarszy” oznacza najwcześniej utworzone, nadal zapisane parowanie; dokładne odwzorowanie trwałej kolejności we właściwym module wymaga weryfikacji. Nie mieszać kolejności wpisów z bieżącym aktywnym źródłem, nazwą telefonu lub siłą RSSI.

**Wyjątki i bezpieczeństwo:** `BTRX-023` ma pierwszeństwo: jeśli telefon A jest aktualnie połączony, B nie może wypierać A ani wymuszać usunięcia jego aktywnego sparowania. Wymiana bondu może nastąpić dopiero, gdy próba nowego parowania jest dopuszczalna bez naruszenia sesji A. Przy braku bezpiecznego mechanizmu selektywnego usuwania/pamięci kolejności albo błędzie zapisu **nie kasować przypadkowych bondów, nie wykonywać factory reset**; zgłosić niepowodzenie parowania, pozostawić istniejące dane. `BTRX-032` zatwierdza standardowe bezpieczne parowanie BT bez dodatkowych kroków w VoxOne; realna metoda uwierzytelnienia i jej odporność pozostają **DO WERYFIKACJI** (`Q-BTRX-BOND-AUTH`). Ta reguła nie zezwala na usuwanie bondów przed pomyślnie dopuszczonym nowym parowaniem. Przy ograniczonym poziomie ochrony stosu należy zgłosić ryzyko, a nie deklarować fikcyjną autoryzację. Kolejność usunięcia i zatwierdzenia zapisu powinna być odporna na zanik zasilania; transakcyjność sprzętowa — DO WERYFIKACJI.

**Trwałość:** usunięcie najstarszego bondu i zapis nowego są **trwałymi zmianami** wyłącznie przy skutecznym nowym parowaniu; przetrwają restart MAIN/VoxOneBT i niedestrukcyjne recovery. Stan wybranego peera i przebieg próby w RAM. Nie pisać Flash przy zwykłym skanowaniu, odkrywaniu, rozpoczęciu streamingu ani odrzuconych próbach połączenia drugiego peera. Pełny factory reset usuwa wszystkie bondy także w VoxOneBT według RESET-A i jest odrębną operacją od selektywnej wymiany przy przepełnieniu.

**Testy akceptacyjne:**

- **T-BTRX-031-A:** przy niepełnej pamięci dodanie nowego telefonu nie usuwa żadnego istniejącego bondu.
  - **T-BTRX-031-B:** przy pełnym magazynie i poprawnie dopuszczonym nowym telefonie C usunięty zostaje dokładnie najstarszy bond A, zachowany jest nowszy B, dodany C.
  - **T-BTRX-031-C:** po restarcie MAIN/modułu B i C mogą ponownie połączyć się bez ponownego parowania, A wymaga nowego parowania.
  - **T-BTRX-031-D:** podczas aktywnego połączenia A próba B nie wypiera A i nie usuwa jego bondu; reguła jednego peera pozostaje zachowana.
  - **T-BTRX-031-E:** ponowne połączenie już sparowanego telefonu przy pełnym magazynie nie usuwa innego bondu i nie zmienia kolejności utworzenia.
  - **T-BTRX-031-F:** brak mechanizmu ustalenia najstarszego wpisu lub bezpiecznego usuwania pojedynczego bondu → zgłoszony błąd nowego parowania, bez losowego/zbiorowego kasowania.
  - **T-BTRX-031-G:** odrzucenie / nieukończenie nowego parowania nie powoduje utraty starej listy; przerwanie zasilania w trakcie wymiany nie prowadzi do uszkodzenia całego magazynu (szczegółowa atomiczność wymaga HIL).
  - **T-BTRX-031-H:** wielokrotne skanowanie, odtwarzanie i reconnect nie modyfikują trwałej pamięci bondów; pojedyncza zaakceptowana wymiana wykonuje tylko wymagane zapisy.
  - **T-BTRX-031-I:** nieudana lub niedopuszczona przez standardowy stos BT próba parowania nie usuwa starszego sparowania; sposób rzeczywistego zabezpieczenia standardowego parowania weryfikować zgodnie z `BTRX-032`.

#### BTRX-032 — Standardowe, bezpieczne parowanie Bluetooth bez dodatkowej akceptacji w VoxOne

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT jest włączony i sprawny; telefon inicjuje nowe parowanie przez standardowy stos/protokół Bluetooth. Wcześniejsze rozstrzygnięcia przewidują stałą odkrywalność przy sprawnym BT (`BTRX-027`) i jeden równocześnie połączony telefon (`BTRX-023`). Wymagania protokołu Bluetooth, w tym ewentualne potwierdzenie lub kod **na telefonie**, nie stanowią dodatkowej operacji w interfejsie VoxOne.

**Zachowanie:** wykorzystać standardową procedurę parowania i uwierzytelniania udostępnianą przez moduł/stos Bluetooth, bez autorskiego etapu zatwierdzania na OLED, LCD, WWW lub przyciskach VoxOne. Odkrycie urządzenia albo samo rozpoczęcie procedury nie oznacza jeszcze utworzenia trwałego bondu ani prawa do A2DP. Dopiero pomyślnie zakończone, dopuszczone parowanie może prowadzić do zapamiętania telefonu i, w razie pełnego magazynu, do zasad bezpiecznej wymiany z `BTRX-031`. Odmowa lub błąd parowania nie zmienia źródła, listy stacji, metadanych aktualnego źródła ani aktywnego połączenia innego telefonu.

**Wyjątki i bezpieczeństwo:** określenie „bezpieczne” **nie jest dowodem**, że obecny moduł realizuje ochronę MITM, Secure Simple Pairing w określonym wariancie, Secure Connections lub konkretną politykę kluczy; rzeczywisty tryb bezpieczeństwa i dopuszczone metody asocjacji są **DO WERYFIKACJI**, nie wolno deklarować niezweryfikowanej odporności. Nie wymuszać stałego domyślnego PIN-u, nie osłabiać zabezpieczeń ani nie dodawać obejścia parowania. Aktywne połączenie A pozostaje chronione przed przejęciem przez B (`BTRX-023`). Dla telefonu, który nie przeszedł standardowego parowania, nie wolno wykonywać **nieautoryzowanego** wyrzucenia bondu; wymiana wyłącznie zgodna z `BTRX-031`. WWW SECURITY jest osobnym mechanizmem i nie zastępuje bezpieczeństwa Bluetooth.

**Trwałość:** po pomyślnym nowym parowaniu powstaje trwały bond zgodnie z `BTRX-028`/`BTRX-031`; nieudane próby, skanowanie, widoczność i komunikaty są tylko stanem RAM, bez zapisów parowań. Nazwa rozgłaszana pozostaje trwała zgodnie z `BTRX-027`.

**Testy akceptacyjne:**

- **T-BTRX-032-A:** sprawny, odkrywalny VoxOneBT bez telefonu: nowy telefon może rozpocząć i dokończyć standardowe parowanie bez dodatkowej akceptacji w WWW/OLED/LCD.
  - **T-BTRX-032-B:** wymagany przez stos telefoniczny krok standardowego potwierdzenia/kodu przebiega w kanale Bluetooth telefonu; nie pojawia się wymóg własnego kodu/akceptacji w VoxOne.
  - **T-BTRX-032-C:** nieudana/odrzucona/niedokończona procedura nie tworzy trwałego bondu, nie kasuje innych wpisów i nie przełącza `SourceId`.
  - **T-BTRX-032-D:** telefon B próbuje parować lub połączyć się, gdy A jest aktywny: B nie przejmuje sesji i nie wymusza usunięcia bondu A.
  - **T-BTRX-032-E:** pełny magazyn i próba nowego parowania: ewentualna wymiana następuje wyłącznie zgodnie z `BTRX-031`, bez losowego/zbiorowego usuwania i bez skutków przy nieudanym parowaniu.
  - **T-BTRX-032-F:** audyt MAIN/VoxOneBT i HIL dokumentuje faktyczną metodę asocjacji, poziom ochrony oraz ewentualne ograniczenia; brak dowodów nie jest raportowany jako „bezpieczne SSP/MITM PASS”.
  - **T-BTRX-032-G:** parowanie podczas aktywnego WEB nie uruchamia BT audio, nie zmienia głośności WEB i nie omija polityki dostępu WWW.

#### BTRX-033 — Nie udostępniać listy sparowanych telefonów w WWW

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** normalny panel WWW, profil z obsługą BT RX, pamięć jednego lub wielu zapamiętanych telefonów. Dotyczy również sytuacji braku połączonego telefonu; widoczna nazwa **aktualnie połączonego** peera nie jest listą historycznych parowań.

**Zachowanie:** nie tworzyć strony, tabeli, karuzeli ani panelu WWW prezentującego wykaz dotychczas sparowanych telefonów. Nie wymagać takiej listy do wykonania parowania lub automatycznego zastąpienia najstarszego bondu. Zachować istniejące informacje o bieżącym połączeniu, nazwie telefonu oraz statusie BT w PLAYER/WWW (`BTRX-009`, `BTRX-020`, `BTRX-027`). Nie dodawać funkcji tylko dlatego, że pamięć modułu może przechowywać wiele bondów.

**Wyjątki / granice:** decyzja dotyczy **widocznego WWW użytkownika**; nie ustanawia zakazu wewnętrznych danych bondingu niezbędnych do działania protokołu i diagnostyki serwisowej, których ekspozycja i polityka dostępu pozostają **OTWARTE**. Nie przyjmować milcząco alternatywnej opcji „pokaż samą liczbę telefonów” — nie została wybrana. Nie zmieniać sposobu prezentacji bieżącego połączenia ani nie dodawać nowego układu UI.

**Trwałość:** brak ustawienia listy WWW do zapisywania; informacja o aktywnym telefonie jest stanem sesji RAM, a zapisane bondy zachowują trwałość zgodnie z `BTRX-028`/`BTRX-031`. Wyłączenie prezentacji historycznej listy nie usuwa parowań.

**Testy akceptacyjne:**

- **T-BTRX-033-A:** panel WWW przy braku telefonów: brak widoku listy/historycznych parowań i brak niepotrzebnego formularza zarządzania bondami.
  - **T-BTRX-033-B:** po sparowaniu A, B i ponownym uruchomieniu WWW nadal nie wyświetla tabeli/nazw zapisanych dawniej telefonów.
  - **T-BTRX-033-C:** aktywny telefon A nadal jest widoczny jako nazwa bieżącego peera w PLAYER/WWW, zgodnie z wcześniejszym kontraktem; nie mylić tego z historią bondów.
  - **T-BTRX-033-D:** po rozłączeniu A widok wraca do istniejącego BT offline; nie pokazuje A jako „ostatnio sparowany” w nowej liście.
  - **T-BTRX-033-E:** przepełnienie magazynu i wymiana najstarszego parowania zachodzą bez interakcji z listą w WWW i bez nowego UI.
  - **T-BTRX-033-F:** brak migracji/config write do NVS wymuszonych ukryciem listy WWW; zachowana trwałość i działanie zapisanych bondów.

#### BTRX-034 — Brak ręcznego usuwania parowań; tylko automatyczna wymiana najstarszego

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** urządzenie przechowuje jeden lub wiele bondów BT (`BTRX-028`); pamięć może się zapełnić. Użytkownik nie uruchamia oddzielnej operacji usunięcia pojedynczego lub wszystkich sparowań w zwykłym interfejsie VoxOne.

**Zachowanie:** nie udostępniać w WWW, na wyświetlaczach, przez pilot, enkoder ani 3×SW komend kasowania pojedynczego bondu lub całej listy. Zwykła rotacja pamięci następuje **wyłącznie automatycznie**, kiedy nowe, dopuszczone parowanie wymaga miejsca; wtedy usunąć dokładnie najstarszy zapis zgodnie z `BTRX-031`. Samo skanowanie, połączenie zapamiętanego telefonu, utrata łączności czy recovery BT nie kasują bondów. Brak ręcznego kasowania nie zmienia prawa telefonu do usunięcia parowania po jego własnej stronie.

**Wyjątki i granice:** nadal obowiązuje bezpieczeństwo `BTRX-031`: nie usuwać aktywnego bondu, nie kasować losowego wpisu i nie stosować factory reset w miejsce selektywnego usunięcia. Jeśli brak bezpiecznego mechanizmu wymiany, nowy bond nie powstaje; dotychczasowe pozostają. **Pełny factory reset VoxOne** jest odrębną, świadomie wywołaną operacją i usuwa także wszystkie bondy VoxOneBT (`RESET-A`). Sukces usunięcia parowań wolno zgłosić dopiero po potwierdzeniu modułu; przy błędzie, timeout lub braku łączności zgłosić błąd albo stan niepotwierdzony, bez fałszywego sukcesu parowań ani całego pełnego resetu. Zakaz ręcznego kasowania w zwykłym UI nie blokuje tej zatwierdzonej operacji. Niskopoziomowe mechanizmy modułu nie stanowią automatycznie zatwierdzonego publicznego API do kasowania bondów; nie otwierać nieautoryzowanych endpointów.

**Trwałość:** bondy są trwałe po restarcie i niedestrukcyjnym recovery. Jedyna zatwierdzona automatyczna modyfikacja istniejących zapisów w normalnej pracy to selektywne zastąpienie najstarszego przy pełnej pamięci i skutecznym nowym parowaniu (`BTRX-031`); świadomy pełny factory reset usuwa wszystkie bondy także w module. Nie wykonywać zapisów Flash/NVS przy samym korzystaniu z urządzenia lub odrzuconych próbach.

**Testy akceptacyjne:**

- **T-BTRX-034-A:** WWW i lokalny interfejs nie pokazują przycisków „Usuń telefon”, „Usuń wszystkie” ani ekranów edycji historii parowań.
  - **T-BTRX-034-B:** zwykłe PLAY/STOP/NEXT/PREV, wybór źródła, MUTE, standby lub restart nie usuwają sparowanych telefonów.
  - **T-BTRX-034-C:** po zapełnieniu pamięci pomyślne dopuszczone parowanie C usuwa wyłącznie najstarszy bond zgodnie z `BTRX-031`; starsze, ale nie najstarsze, pozostają.
  - **T-BTRX-034-D:** błąd nowego parowania albo brak selektywnego usuwania → bez wymazania istniejących bondów i bez resetu konfiguracji.
  - **T-BTRX-034-E:** istniejące dane bondingu przeżywają power-cycle/recovery modułu, dopóki nie nastąpi dopuszczone zastąpienie.
  - **T-BTRX-034-F:** nie pojawia się nowe publiczne API/komenda WWW do usuwania bondów; inne kanały sterowania nie omijają zakazu ręcznego kasowania.
  - **T-BTRX-034-G:** w pełnym magazynie parowanie już znanego telefonu nie jest traktowane jako nowy bond i nie wywołuje automatycznego usunięcia.
  - **T-BTRX-034-H:** pełny factory reset z połączonym VoxOneBT usuwa bondy A/B w module; po restarcie telefony wymagają ponownego parowania, a zwykły restart/standby/recovery nadal je zachowują.
  - **T-BTRX-034-I:** moduł potwierdza wyczyszczenie bondów → dopiero wtedy wynik usunięcia parowań może być sukcesem; brak ACK, timeout lub offline → status błędu/niepotwierdzony i brak deklaracji, że bondy zniknęły.
  - **T-BTRX-034-J:** niepowodzenie kasowania w VoxOneBT nie zostaje zamaskowane przez reset ustawień MAIN; po odzyskaniu łączności rzeczywisty stan parowań jest sprawdzony i raportowany zgodnie z wynikiem.

#### BTRX-035 — Druga próba po 5 s, trzecia po 15 s

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** moduł VoxOneBT ma wykrytą awarię, a bezpieczna capability recovery jest potwierdzona; wcześniejsza próba została **jednoznacznie zakończona niepowodzeniem lub timeoutem** (`BTRX-036`). Maksymalnie trzy próby w jednym epizodzie awarii.

**Zachowanie:** rozpocząć pierwszą próbę bez sztucznego opóźnienia; **drugą najwcześniej 5 s po zakończeniu nieudanej pierwszej**, a **trzecią najwcześniej 15 s po zakończeniu nieudanej drugiej**. Jest to interpretacja odstępów *między zakończeniem poprzedniej porażki a rozpoczęciem następnej próby*, nie 5/15 s od początku całego epizodu. Timery są nieblokujące; nie wolno nakładać dwóch procedur recovery. Dokładna tolerancja pomiaru czasu przy pracy schedulerów pozostaje technicznie OTWARTA, ale nie może prowadzić do rozpoczęcia próby przed zatwierdzonym odstępem. Gdy recovery powiedzie się wcześniej, anulować wszystkie zaplanowane próby.

**Wyjątki:** bez potwierdzonej capability nie wolno wykonywać prób „na ślepo”, więc harmonogram nie uruchamia się. Wyjście ze standby, nowsza decyzja użytkownika, zmiana źródła lub spóźniony callback nie mogą wznowić starej sekwencji ani wymusić odtwarzania. Po trzeciej porażce `BTRX-030`: błąd i **brak czwartej próby automatycznej**. Szczegóły rozpoczęcia nowego epizodu po krótkim odzyskaniu są OTWARTE i wymagają osobnego zatwierdzenia, bez omijania limitu trzech.

**Trwałość:** numery prób, znaczniki czasu, generacja sekwencji i zaplanowane timery wyłącznie **RAM**; bez dodatkowych zapisów Flash/NVS. Nazwa BT, parowania i konfiguracja pozostają trwałe i nienaruszone.

**Testy akceptacyjne:**

- **T-BTRX-035-A:** wykryta awaria i wspierane recovery → próba 1 uruchamia się bez narzuconego backoff, `SourceId` bez zmiany.
  - **T-BTRX-035-B:** próba 1 nie powiodła się → próba 2 nie startuje przed upływem 5 s od zakończenia porażki; start po wymaganym odstępie (z mierzoną tolerancją harmonogramu).
  - **T-BTRX-035-C:** próba 2 nie powiodła się → próba 3 nie startuje przed upływem 15 s od zakończenia porażki.
  - **T-BTRX-035-D:** sukces przy próbie 1 lub 2 → brak kolejnych uruchomień mimo upływu 5/15 s.
  - **T-BTRX-035-E:** trzecia porażka → stan błędu według `BTRX-030`, brak czwartej próby nawet po 60 s i dłużej.
  - **T-BTRX-035-F:** próby i oczekiwanie nie blokują WWW, ekranu, przycisków, MUTE ani pracy innego aktywnego źródła; bez nowych zapisów NVS z powodu retry.
  - **T-BTRX-035-G:** spóźniony callback lub równoległe wykrycie tej samej awarii nie tworzy podwójnych prób ani nie obchodzi limitu.

#### BTRX-036 — Timeout pojedynczej próby recovery: 10 sekund

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** rzeczywista próba niedestrukcyjnego recovery osobnego VoxOneBT została rozpoczęta (ma własną generację/ID); weryfikowane jest przywrócenie komunikacji i gotowości modułu, a nie sam fakt połączenia telefonu.

**Zachowanie:** pojedyncza próba ma **maksymalnie 10 000 ms** od fizycznego/logicznego rozpoczęcia procedury do wiarygodnego stwierdzenia sukcesu. Jeżeli moduł wcześniej zgłosi jednoznaczną porażkę, można ją zakończyć wcześniej; nie należy sztucznie czekać do 10 s. Jeśli przed upływem limitu nie ma wiarygodnego potwierdzenia gotowości, zamknąć próbę wynikiem timeout, zwolnić oczekujące zasoby i zastosować opóźnienie następnej próby według `BTRX-035`, o ile budżet `BTRX-029` nie został wyczerpany. Po trzeciej porażce zastosować `BTRX-030`.

**Wyjątki:** potwierdzenie sprzed bieżącej generacji sesji, sam stary status A2DP lub telefon, który jeszcze się nie połączył, **nie są** wiarygodnym dowodem sukcesu. Dokładny protokół health-check, kryterium trwałego zdrowia i sprzętowa metoda resetu pozostają **OTWARTE technicznie**; bez nich nie deklarować HIL PASS. STOP, standby, zmiana źródła i inne nowsze akcje nie mogą być cofnięte przez późny wynik próby. Limit nie uprawnia do `delay(10000)` blokującego CORE.

**Trwałość:** timer pojedynczej próby i jego wynik w **RAM**; bez zapisu NVS/Flash dla samych timeoutów. Trwałe dane użytkownika i bondy bez zmian.

**Testy akceptacyjne:**

- **T-BTRX-036-A:** nieodpowiadający moduł → próba kończy się timeoutem po granicy 10 s, bez zawieszenia UI lub MAIN.
  - **T-BTRX-036-B:** gotowość potwierdzona po 4 s → próba kończy się sukcesem, bez czekania pozostałych 6 s i bez dalszych retry.
  - **T-BTRX-036-C:** jawna porażka po 2 s → próba kończy się po 2 s, kolejne 5/15 s liczy się od tej porażki.
  - **T-BTRX-036-D:** spóźniony status starej próby po timeout → nie wznawia audio, nie kończy nowej próby i nie resetuje budżetu automatyki.
  - **T-BTRX-036-E:** timeout trzeciej próby → błąd, brak automatycznego czwartego recovery, brak restartu MAIN.
  - **T-BTRX-036-F:** podczas odmierzania 10 s działają przyciski, WWW, inne źródła, POWER i MUTE, a pamięć oraz uchwyty są prawidłowo zwalniane.
  - **T-BTRX-036-G:** prawidłowa gotowość modułu bez podłączonego telefonu uznaje recovery za zakończone; nie wymaga połączenia A2DP i nie inicjuje go samodzielnie.

#### BTRX-037 — Ręczne ponowienie recovery z WWW

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bezpieczny, niedestrukcyjny mechanizm resetu/reinicjalizacji osobnego VoxOneBT został zweryfikowany dla aktywnego profilu, a automat wyczerpał limit trzech prób (`BTRX-029/030`). Dostępny jest działający panel WWW i uprawniony użytkownik. Nie utożsamiać samego wykrywania modułu przez UART z potwierdzoną zdolnością bezpiecznego recovery.

**Zachowanie:** w sekcji SYSTEM/BT udostępnić jawny przycisk **„Ponów Bluetooth”**. Jedno świadome użycie rozpoczyna **jedną nową sekwencję**, maksymalnie trzy próby według `BTRX-029/035/036` (próba 1 bez zwłoki, kolejne po 5 s i 15 s od poprzedniego niepowodzenia, timeout każdej 10 s). Pokazać stan naprawy, jej sukces albo błąd. Wielokrotne kliknięcia podczas tej samej sekwencji nie uruchamiają równoległych operacji ani nie zwiększają limitu.

**Wyjątki:** przy braku potwierdzonej capability bezpiecznego recovery nie udostępniać przycisku/akcji i jednoznacznie poinformować, że automatyczna/ręczna naprawa modułu jest niedostępna. Jeśli WWW jest niedostępne, nie stosować innego, domyślnego kanału „na skróty”. Alternatywna fizyczna metoda naprawy samego modułu pozostaje **OTWARTE** i nie jest obowiązkiem kontraktu. Aktualne API/ścieżka implementacji — **DO WERYFIKACJI W KODZIE**.

**Trwałość:** flaga zablokowanego automatu, żądanie ręczne, generacja i liczniki prób wyłącznie w **RAM** aktualnej pracy MAIN; nie zapisywać przebiegu retry do Flash/NVS. Trwałe dane parowań i nazwa urządzenia nie mogą być naruszone.

**Testy akceptacyjne:**

- **T-BTRX-037-A:** po trzech nieudanych próbach i przy potwierdzonej capability panel pokazuje jeden przycisk „Ponów Bluetooth”; przycisk nie uruchamia się sam.
  - **T-BTRX-037-B:** użytkownik świadomie klika przycisk z uprawnionej sesji; rozpoczyna się dokładnie jedna nowa sekwencja, bez restartu MAIN, zmiany źródła i PLAY.
  - **T-BTRX-037-C:** profil bez potwierdzonej capability nie udostępnia akcji ani w WWW, ani przez obejście API; brak destrukcyjnej próby recovery.
  - **T-BTRX-037-D:** nowa sekwencja respektuje maks. 3 próby, odstępy 5/15 s i timeout 10 s; po porażce ponownie czeka na świadomą akcję.
  - **T-BTRX-037-E:** odrzucić żądanie nieuprawnione, sprzeczne z aktywnym SECURITY, oraz powtórne kliknięcie podczas trwania tej samej naprawy.
  - **T-BTRX-037-F:** PLAY/STOP/POWER, odświeżenie WWW i wybór źródła nie uruchamiają nowej sekwencji recovery.
  - **T-BTRX-037-G:** parowania, nazwa, ustawienia, aktywne inne źródło, MUTE oraz normalne sterowanie nie ulegają zmianie wskutek ręcznego recovery.

#### BTRX-038 — Nowy pełny budżet recovery dopiero po 30 sekundach stabilności

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wcześniej niepowodzenie uruchomiło automatyczną sekwencję `BTRX-029`, po czym moduł zgłosił rzeczywistą gotowość; może ponownie ulec awarii zanim minie 30 s. Stabilność rozumiemy jako 30 s ciągłej, wiarygodnie potwierdzonej gotowości samego **VoxOneBT**, a nie 30 s połączenia telefonu lub odtwarzania A2DP.

**Zachowanie:** potwierdzenie krótkiego sukcesu kończy aktywną próbę, ale **nie resetuje natychmiast wykorzystanego budżetu automatycznego recovery**. Licznik pełnego budżetu zeruje się dopiero po 30 kolejnych sekundach stabilnej gotowości modułu. Jeśli moduł ulegnie kolejnej awarii po 10 s lub 29 s, można wykorzystać tylko **niewykorzystane** próby z aktualnego budżetu; po 3 wykorzystanych próbach nie wolno rozpoczynać następnej automatycznie. Przed osiągnięciem 30 s kolejne awarie nie tworzą „nowego epizodu” z nowymi trzema próbami. Po osiągnięciu 30 s nowa, późniejsza awaria może uruchomić nowy budżet zgodnie z `BTRX-026/029/035/036`.

**Wyjątki:** prawidłowe rozłączenie telefonu lub brak A2DP nie stanowi samo w sobie awarii modułu i nie zeruje 30-sekundowego okresu zdrowia. Jeśli health-check nie jest wiarygodny, nie uznawać upływu 30 s za potwierdzone ozdrowienie; dokładny sygnał health, tolerancja timera i bezpieczna możliwość resetu modułu pozostają **DO WERYFIKACJI TECHNICZNEJ**. Po wyczerpaniu budżetu użytkownik może świadomie ponowić recovery zgodnie z `BTRX-037` — to oddzielna, ręczna sekwencja. Bez auto-PLAY, bez zmiany źródła, bez resetu MAIN i bez utraty bondów.

**Trwałość:** wykorzystane próby, licznik stabilności, ostatni health-check i generacje zdarzeń **tylko RAM**; bez dodatkowych zapisów do Flash/NVS. Parowania i nazwa pozostają trwałe.

**Testy akceptacyjne:**

- **T-BTRX-038-A:** po jednej próbie następuje sukces, lecz po 10 s ponowna awaria → automatycznie dostępne najwyżej dwie pozostałe próby; nie tworzy się budżet 3+.
  - **T-BTRX-038-B:** sukces i awaria po 29 s → licznik nie jest wyzerowany, brak nowego pełnego budżetu.
  - **T-BTRX-038-C:** 30 s nieprzerwanej potwierdzonej gotowości modułu → dopiero wtedy budżet na późniejszą awarię może wynosić ponownie trzy próby.
  - **T-BTRX-038-D:** sukces po trzeciej zużytej próbie, awaria po 10 s → zero dalszych automatycznych prób; ewentualnie jawne „Ponów Bluetooth” według `BTRX-037`.
  - **T-BTRX-038-E:** zwykłe rozłączenie telefonu przy sprawnym module nie powoduje fałszywego recovery ani przerwania okna stabilności.
  - **T-BTRX-038-F:** spóźnione zdarzenia starej generacji nie skracają czasu stabilności, nie resetują budżetu i nie powodują podwójnego recovery.
  - **T-BTRX-038-G:** pomiar 30 s i oczekiwanie nie blokują CORE, innych źródeł, WWW, MUTE ani obsługi przycisków; bez zapisu NVS od retry.

#### BTRX-039 — Sygnalizacja awarii modułu Bluetooth (norma nadrzędna)

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunek:** health-check/protokół MAIN↔VoxOneBT wiarygodnie wykrył **awarię samego modułu** (brak odpowiedzi/niegotowość), nie zaś zwykły disconnect telefonu, PAUSE lub brak audio.

**Zachowanie:** istniejąca ikona BT ma trzy stany: **brak ikony** = brak fizycznego linku i brak potwierdzonej awarii; **stała ikona** = fizyczny link telefonu i sprawny moduł; **migająca TA SAMA ikona** = potwierdzona awaria modułu **niezależnie od linku i aktywnego źródła**. Miganie ma pierwszeństwo prezentacyjne nad stałym wskaźnikiem połączenia, lecz nie stanowi potwierdzenia połączenia telefonu. Stan połączenia musi pozostać niezależny w danych CORE/WWW; nie wyprowadzać go z widoczności ikony.

**Wyjątki:** odrzucać spóźnione zdarzenia zdrowia ze starej generacji. Typowe rozłączenie telefonu nie uruchamia migania. W standby, Recovery, przy nieaktywnym panelu i podczas OTA osobna polityka widoczności pozostaje **OTWARTE**; nie przerywać już zatwierdzonych trybów specjalnych, aby wymusić ikonę. Nie wprowadzać drugiego symbolu, całego ekranu awarii ani zmiany geometrii bez osobnej decyzji.

**Trwałość:** health/fault, faza migania i timeouty wyłącznie **RAM**; bez zapisów NVS/Flash ani modyfikacji danych parowania. Po restarcie nie odtwarzać starej flagi bez nowego sprawdzenia zdrowia modułu.

**Testy akceptacyjne:**

- **T-BTRX-039-A:** potwierdzona awaria VoxOneBT przy grającym WEB: WEB nie przerywa, nie przełącza `SourceId`, a **ta sama** ikona BT dyskretnie miga na PLAYER.
  - **T-BTRX-039-B:** zwykłe rozłączenie telefonu ze sprawnego VoxOneBT: ikona znika, nie ma migania ani błędu modułu.
  - **T-BTRX-039-C:** bez fizycznego telefonu, lecz z potwierdzoną awarią VoxOneBT: istniejąca ikona BT **miga**; pole `connected=false` w modelu/WWW pozostaje poprawne.
  - **T-BTRX-039-D:** po wiarygodnym odzyskaniu modułu miganie ustaje; bez telefonu ikona znika, z telefonem może świecić stale tylko przy rzeczywistym połączeniu; bez zmian audio i NVS.
  - **T-BTRX-039-E:** BTRX wykrywa PAUSE i brak A2DP przy zdrowym module: nie uruchamia migania; nie utożsamia niedostępnego telefonu z awarią modułu.

#### BTRX-039-A — Jeden symbol BT; miganie oznacza awarię

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wspólny model CORE otrzymuje wiarygodne `btModuleFault=true` dla bieżącej generacji modułu. Rzeczywista łączność telefonu (`peerConnected`) jest niezależna.

**Zachowanie:** używać **tej samej dotychczasowej ikony BT**; nie tworzyć nowego glyphu ani ramki. `fault=true` → ikona miga także wtedy, gdy `peerConnected=false`; `fault=false && peerConnected=true` → ikona świeci stale; `fault=false && peerConnected=false` → ikona niewidoczna. Renderery muszą opierać się na tych samych polach modelu, nie na własnych domysłach. Samo miganie nie może zmieniać statusu linku w WWW.

**Wyjątki:** typowy brak peera, PAUSE lub STREAM_STOP przy zdrowym module ≠ awaria. Nie używać migania do sygnalizacji parowania, braku utworu czy źródła BT offline, jeśli sam moduł jest sprawny. Dokładna częstotliwość i współczynnik wypełnienia migania: **OTWARTE**; agent nie może arbitralnie uczynić z tego zatwierdzonej wartości kontraktu.

**Trwałość:** flaga awarii, faza blink i identyfikator generacji wyłącznie RAM; brak zapisów NVS/Flash.

**Testy akceptacyjne:**

- **T-BTRX-039-A1:** telefon rozłączony, moduł zdrowy → ikona niewidoczna.
  - **T-BTRX-039-A2:** telefon połączony, moduł zdrowy → ikona świeci stale.
  - **T-BTRX-039-A3:** moduł uszkodzony, telefon niepołączony → istniejąca ikona BT miga, a status linku pozostaje `disconnected`.
  - **T-BTRX-039-A4:** awaria podczas połączonej sesji → ikona przełącza się ze stałej na migającą, bez dodatkowego symbolu ani fałszywego A2DP PLAYING.
  - **T-BTRX-039-A5:** zwykły disconnect, PAUSE i brak PCM na zdrowym module nie uruchamiają migania.

#### BTRX-039-B — Dyskretna sygnalizacja na PLAYER niezależnie od źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** normalna praca VoxOne i aktualnie widoczny ekran PLAYER na profilu z obsługą BT oraz wskaźnikiem BT w jego zatwierdzonym layoucie. Moduł ma potwierdzoną awarię, niezależnie od `SourceId`.

**Zachowanie:** na **każdym PLAYER** (WEB, BT, DLNA, HA, SD, jeśli źródło jest obsługiwane) miga ten sam dotychczasowy wskaźnik BT. Nie przełączać ekranu na BT, nie wyświetlać pełnoekranowego błędu i nie przesłaniać nazwy stacji, metadanych, VU, głośności ani przycisków. W panelu WWW prezentować szczegóły awarii, status recovery i informację o ewentualnym dostępnym „Ponów Bluetooth” (`BTRX-037`). Nie pokazywać ostrzeżenia na profilach bez capability BT.

**Wyjątki:** brak miejsca/ikony na określonym wariancie istniejącego PLAYER jest kwestią **DO WERYFIKACJI HIL**, a nie licencją na zmianę geometrii; nie dodawać nowego obszaru bez zgody. Zachowanie na ekranach innych niż PLAYER (menu, standby, Recovery, update) pozostaje **OTWARTE**. Awarie modułu nie blokują działającego innego źródła.

**Trwałość:** tylko bieżący stan diagnostyczny w RAM; żadne przełączanie layoutu ani zapisy ustawień użytkownika.

**Testy akceptacyjne:**

- **T-BTRX-039-B1:** gra WEB Radio, awaria nieaktywnego BT → WEB nie przerywa, ikona miga, pozostają wszystkie dane WEB.
  - **T-BTRX-039-B2:** aktywne BT, błąd modułu → PLAYER sygnalizuje ikoną i poprawnie pokazuje niedostępność, bez fałszywego audio.
  - **T-BTRX-039-B3:** zmiana aktywnego źródła WEB↔DLNA podczas awarii → stan alarmu jest nadal wyświetlany na PLAYER; nie resetuje audio innych źródeł.
  - **T-BTRX-039-B4:** WWW pokazuje przyczynę/stan recovery niezależnie od otwartego PLAYER; nie odsłania sekretów ani nie udostępnia nieautoryzowanego resetu.
  - **T-BTRX-039-B5:** profile bez BT nie mają ikony diagnostycznej, a renderery BT nie naruszają zatwierdzonej geometrii OLED/LCD ani nie przerysowują niezmienionych obszarów.

#### BTRX-039-C — Miganie od wykrycia awarii do potwierdzonego odzyskania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** health-check dla bieżącej generacji modułu potwierdza awarię VoxOneBT; procedura `BTRX-029/030/035/036/038` może trwać lub zostać zakończona niepowodzeniem.

**Zachowanie:** rozpocząć miganie **po wiarygodnym wykryciu awarii**, kontynuować przez wszystkie próby i odstępy recovery, a także po trzech nieudanych próbach do czasu rzeczywistego odzyskania modułu. Potwierdzony sukces kończy miganie **bez oczekiwania 30 s**; trzydziestosekundowa stabilność z `BTRX-038` dotyczy tylko odnowienia budżetu retry, nie warunkuje końca ostrzeżenia. Po odzyskaniu, gdy telefon jest połączony, ikona świeci stale; bez telefonu znika. Po skutecznym ręcznym odzyskaniu z `BTRX-037` obowiązuje ta sama reguła.

**Wyjątki:** nie usuwać błędu na podstawie przeterminowanego heartbeat lub pakietu poprzedniej generacji. Po reboocie nie wznawiać dawnej animacji bez ponownego potwierdzenia awarii. Fizyczna niezdolność do recovery nie gasi ostrzeżenia, o ile normalny PLAYER działa i moduł pozostaje błędny. Zachowanie w standby/OTA/Recovery pozostaje **OTWARTE**.

**Trwałość:** diagnostyka i timer blink wyłącznie w RAM; nie przechowywać migania ani licznika prób jako trwałego ustawienia; brak zbędnych zapisów Flash/NVS.

**Testy akceptacyjne:**

- **T-BTRX-039-C1:** wykrycie awarii → natychmiast po detekcji zaczyna migać ta sama ikona, bez zmiany źródła.
  - **T-BTRX-039-C2:** ikona miga pomiędzy próbami 1/2/3 (5 s, 15 s) i podczas 10-sekundowych timeoutów.
  - **T-BTRX-039-C3:** po trzecim niepowodzeniu ikona nadal miga; żadna czwarta próba automatyczna nie startuje.
  - **T-BTRX-039-C4:** udane recovery → miganie ustaje bez czekania 30 s; budżet retry nadal nie resetuje się przed 30 s stabilności.
  - **T-BTRX-039-C5:** przestarzałe zdarzenie „gotowe” po awarii nie wyłącza alarmu; poprawny health-check dla bieżącej generacji wyłącza.
  - **T-BTRX-039-C6:** naprawa z WWW działa zgodnie z BTRX-037 i po sukcesie kończy miganie, niezależnie od obecności telefonu.

### 14.9. HA — 12 wymagań

**Zasada nadrzędna:** HA jest pasywnym źródłem audio. Użytkownik wybiera `HA` w VoxOne; całą muzyką zarządza w Home Assistant. VoxOne odbiera i odtwarza materiał, bez dodatkowego transportowego sterowania HA. **Pasywność oznacza rolę źródła, nie konkretny interfejs elektryczny lub protokół.** Aktualny kod przyjmuje media HA przez komendy/URL i lokalny dekoder; należy ocenić jego zgodność z normą, a nie usuwać działającego dekodera.

#### HA-001 — HA nigdy samo nie przełącza źródła
**Norma:** materiał HA jest odtwarzany wyłącznie wtedy, gdy aktywny `SourceId=HA`. Sama transmisja HA nie zmienia źródła, MUTE ani POWER.

#### HA-002 — Po zakończeniu materiału pozostaje HA
**Norma:** koniec materiału lub przerwanie jego dostarczania nie powoduje powrotu do poprzedniego źródła ani samodzielnego wybrania kolejnego utworu.

#### HA-003 — Brak autostartu i wybudzania strumieniem
**Norma:** po pełnym starcie i po wybudzeniu z standby nie zaczyna się samoczynnie audio. Same dane/żądania mediów HA nie wybudzają; jawne autoryzowane sterowanie POWER i wyborem źródła to funkcje systemowe, nie pilot muzyki w HA.

#### HA-004 — Wybór utworów tylko po stronie HA
**Norma:** utwór, kolejność i przejście A→B określa HA. VoxOne nie ma własnej listy utworów ani funkcji NEXT/PREV dla HA. Gdy przy aktywnym źródle HA nadchodzi nowy prawidłowy materiał B, wyjście audio odtwarza B, nie wymagając osobnego STOP na VoxOne.

#### HA-005 — Ignorowanie HA przy innym źródle
**Norma:** przy aktywnym WEB, BT, SD, DLNA albo w standby wiadomości mediów HA nie ingerują w dźwięk, źródło, ekran ani kolejkę do późniejszego PLAY. Poprzednie źródło gra normalnie.

#### HA-006 — Nie ma lokalnego pilota PLAY/PAUSE/STOP do muzyki HA
**Norma:** VoxOne nie steruje muzyką w HA. Jeśli HA zakończy lub zatrzyma dostarczanie materiału, VoxOne odzwierciedla rzeczywisty stan audio; lokalne MUTE/POWER i świadoma zmiana źródła działają normalnie. Nie prezentować PAUSED, gdy strumień faktycznie nie jest wstrzymany; nie zastępować niedostępnego PAUSE komendą STOP do HA.

#### HA-007 — Błąd odbioru/dźwięku
**Norma:** rzeczywisty końcowy błąd transportu lub dekodowania powoduje bezpieczne zatrzymanie wadliwej sesji, wyczyszczenie pól bieżących metadanych i parametrów audio oraz informację o błędzie (META-A). Osobna, wiarygodna informacja o wybranym materiale może pozostać bez sugerowania PLAY. Nie następuje automatyczne przejście na WEB ani autonomiczne ponawianie źródła HA; kolejne media dostarcza HA. Sama utrata sterowania przy nadal działającym audio (`HA-010`) nie jest końcowym błędem odtwarzania.

#### HA-008 — Metadane, jeśli są dostępne
**Norma:** VoxOne może wyświetlać tytuł, wykonawcę i parametry bieżącego dźwięku, o ile dostarcza je HA lub aktualny strumień. Brak danych oznacza puste pola. Dane poprzedniego utworu nie mogą pozostać jako aktualne. Prezentacja nie oznacza sterowania odtwarzaczem HA.

#### HA-009 — Brak powrotu do poprzedniego źródła
**Norma:** EOF, błąd lub zatrzymanie dostarczania dźwięku nigdy nie wywołuje automatycznego powrotu do WEB/BT itd., również przy starszym parametrze API `return_to_previous=true`. Parametr `return_to_previous` może zostać przyjęty składniowo dla zgodności z klientami legacy, ale nie powoduje zmiany `SourceId` po EOF, błędzie ani zakończeniu dostarczania.

#### HA-010 — Utrata sterowania nie musi kończyć dźwięku
**Norma:** jeśli połączenie kontrolne HA zostanie zerwane, ale bieżący transport audio nadal poprawnie dostarcza dane, VoxOne dalej odtwarza. Jeśli transmisja dźwięku rzeczywiście zaniknie, obsługuje jej koniec/błąd.

#### HA-011 — Bez opcjonalnego zdalnego pilota HA
**Norma:** VoxOne nie wysyła PLAY/PAUSE/STOP/NEXT/PREV do HA. HA dostarcza dźwięk; lokalny pilot transportowy HA nie istnieje.

#### HA-012 — Nowy materiał tego samego utworu
**Norma:** jeśli HA świadomie rozpoczyna nową sesję tego samego materiału od początku, VoxOne odtwarza nową sesję; nie uruchamia sam ponownie utworu na podstawie powtórzonych metadanych/statusu. Przy nieaktywnym źródle HA taki materiał nie zostaje odtworzony ani odłożony do kolejki.

**Trwałość:** bieżący strumień, metadane i zdarzenia mediów — wyłącznie RAM. Stan źródła startowego jest odrębnym ustawieniem VoxOne. Włączenie urządzenia nigdy nie odtwarza automatycznie materiału HA.

**Testy akceptacyjne (minimalne):**

- **T-HA-001-B:** media HA zakolejkowane przy aktywnym HA, następnie zmiana na WEB przed wykonaniem → żądanie jest odrzucone jako stare, WEB pozostaje bez zakłócenia.

- **T-HA-009-B:** `return_to_previous=true` po błędzie odbioru i po zatrzymaniu dostarczania zachowuje HA; parser może przyjąć flagę, lecz nie uruchamia innego źródła.

- **T-HA-001-A:** aktywne WEB, przychodzi materiał HA — WEB nadal gra, brak zmiany źródła.
- **T-HA-002-A:** koniec materiału HA — pozostaje HA, brak automatycznego powrotu.
- **T-HA-003-A:** standby + media HA — brak wybudzenia, brak odłożonego PLAY.
- **T-HA-004-A:** aktywne HA, A gra; HA dostarcza B — odtwarzany jest B, bez wyboru utworu w VoxOne.
- **T-HA-005-A:** wybrano BT, przychodzi materiał HA — telefon gra bez zakłócenia; po ponownym wyborze HA nie ma zaległego B.
- **T-HA-006-A:** klik NEXT/PREV/PLAY na PLAYER HA nie wysyła sterowania muzyką do HA; MUTE i zmiana źródła działają.
- **T-HA-007-A:** błąd audio HA — brak automatycznego retry i skoku na WEB.
- **T-HA-007-B:** HA gra z potwierdzonymi metadanymi → końcowy błąd audio → widoczny błąd, puste pola bieżącego utworu i parametrów na PLAYER/WWW, osobny wiarygodny kontekst wybranego materiału bez pozornego PLAY; sama utrata sterowania przy nadal grającym audio nie czyści danych.
- **T-HA-008-A:** dane metadanych A nie pozostają przy materiale B; brak metadanych oznacza puste pola.
- **T-HA-009-A:** EOF z legacy `return_to_previous=true` — źródło HA nadal aktywne.
- **T-HA-010-A:** rozłączenie samego kanału kontrolnego przy sprawnym strumieniu — bez zbędnego STOP.
- **T-HA-011-A:** UI nie udostępnia fikcyjnych komend transportowych do HA; nie istnieje osobny pilot HA.
- **T-HA-012-A:** nowe świadome odtworzenie A od początku w HA — nowe audio A; powtórzenie statusu A nie restartuje odtwarzania.

**Stan implementacji:** kod HA-URL/Player istnieje, lecz C04/C05 wskazują niezgodność z pasywnym modelem HA; korekta software i testy HIL pozostają otwarte. Nie utożsamiać istniejącego kodu z bezpośrednim wejściem PCM/analogowym bez dowodu.

### 14.10. DLNA — 45 wymagań

#### DLNA-001 — Trwale zapamiętany serwer i automatyczne odnalezienie po restarcie, bez PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil obsługuje DLNA; użytkownik wybrał serwer S z listy SSDP/UPnP, a następnie nastąpił normalny restart urządzenia, ponowne wejście do DLNA lub powrót sieci. Odtwarzanie nie jest uruchamiane przez samo odnalezienie serwera.

**Zachowanie:** zapisać tożsamość **świadomie wybranego** serwera S jako trwałą preferencję. Po ponownym uruchomieniu, gdy działa sieć, asynchronicznie wykrywać serwery i identyfikować S po stabilnej tożsamości (np. UDN/USN, jeśli jest dostępny), nie wyłącznie po zmiennym adresie IP, kolejności skanowania albo samej przyjaznej nazwie. Po znalezieniu S przywrócić **wybór serwera** i umożliwić przeglądanie biblioteki, ale **nie wydawać PLAY**, nie otwierać strumienia audio i nie przywracać poprzednio grającego materiału automatycznie. Jeśli S jest niedostępny, zachować jego trwały wybór, pokazać brak gotowości i nie zastępować innym znalezionym serwerem bez świadomego wyboru użytkownika. Samo działanie discovery nie może zatrzymywać innych aktywnych źródeł.

**Wyjątki / OTWARTE:** serwer nie podaje stabilnego identyfikatora (UDN/USN) lub pojawiają się duplikaty → niezawodna polityka jednoznacznego dopasowania **`Q-DLNA-SERVER-IDENTITY` OTWARTE**; nie dobierać arbitralnie pierwszego wyniku. Nie gwarantować dostępności serwera ani plików po udanym discovery. Zachowanie po factory reset/restore konfiguracji i możliwość zarządzania zapamiętaną preferencją zostaną ustalone w sekcji konfiguracji; nie zgadywać migracji. Jeśli zmiana źródła startowego prowadzi do DLNA, samo znalezienie S nie omija `SRC-006`.

**Trwałość:** identyfikator wybranego serwera ma przetrwać **zwykły restart i odłączenie zasilania** (trwała konfiguracja NVS/Flash), zapisywany przy świadomej zmianie wyboru, nie przy każdym SSDP/keepalive/reconnect. Dynamiczny adres IP, aktualna lista SSDP, gotowość i obiekty/uchwyty browse — **RAM**. Nie zapisywać okresowo do Flash obecnego czasu, metadanych czy pozycji audio.

**Testy akceptacyjne:**

- **T-DLNA-001-A:** wybierz serwer S → zrestartuj VoxOne → po discovery S pozostaje wybrany; brak automatycznego PLAY.
  - **T-DLNA-001-B:** S zmienia IP, ale zachowuje stabilną tożsamość → przy ponownym discovery VoxOne nadal identyfikuje S, a nie inny serwer.
  - **T-DLNA-001-C:** po restarcie S jest wyłączony, serwer T dostępny → zachowaj preferencję S i stan niedostępności, nie wybieraj T.
  - **T-DLNA-001-D:** uruchom S później → VoxOne odnajduje S i umożliwia przeglądanie; nie rozpoczyna muzyki.
  - **T-DLNA-001-E:** odtwarzaj WEB, trwa wykrywanie zapamiętanego S → WEB nie jest przerywane ani zmieniane na DLNA.
  - **T-DLNA-001-F:** 100 kolejnych aktualizacji SSDP dla tego samego S nie powoduje zapisów NVS/Flash; zapis tylko przy świadomej zmianie serwera.
  - **T-DLNA-001-G:** zmień ręcznie S na T → po zwykłym restarcie preferowany jest T; tylko świadoma zmiana modyfikuje zapis.
  - **T-DLNA-001-H:** uruchom VoxOne z DLNA jako skonfigurowanym źródłem startowym → nawet po odnalezieniu S brak audio do nowej świadomej komendy zgodnie z `SRC-006`.
  - **T-DLNA-001-I:** S i playlista/biblioteka pozostają dostępne po pełnym restarcie, lecz poprzednio wybrany plik A i jego pozycja nie są przywrócone jako bieżący wybór (PERSIST-A); samo discovery nie wydaje PLAY.

#### DLNA-002 — Świadomy wybór pliku natychmiast rozpoczyna odtwarzanie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, serwer i przeglądana biblioteka są dostępne, a użytkownik świadomie wybiera odtwarzalny **plik/media item** z katalogu (WWW, enkoder, przyciski lub inny uprawniony adapter, jeśli dany profil i UI go udostępniają). Wybranie folderu oznacza nawigację, a nie żądanie audio.

**Zachowanie:** pojedyncza akcja wyboru pliku jest **jawnym PLAY tego pliku**. Rozpocząć transport i audio, jeśli format i serwer są dostępne, bez konieczności drugiego przycisku PLAY. Nie uruchamiać sąsiadujących utworów tylko dlatego, że zmieniła się zaznaczona pozycja kursora. Jedynym źródłem wyjściowego dźwięku pozostaje DLNA; nie tworzyć ukrytej kolejki ani drugiego równoległego dekodera.

**Wyjątki:** bez wybranego utworu PLAY/NEXT/PREV niczego nie uruchamiają i pokazują „Wybierz utwór”. Wybór samego folderu (wejście/wyjście) nie gra. Jeśli plik jest niedostępny, nieobsługiwany lub serwer odmawia dostępu → nie raportować fałszywego PLAY; wykazać błąd/niegotowość bez automatycznego przełączania na inne źródło. **Zmiana pliku podczas PLAY:** `DLNA-005` określa natychmiastowe zastąpienie A przez B, a `DLNA-004` określa kolejne utwory po naturalnym EOF w trzech trybach pętli. Bez ukrytej kolejki. Sam ruch kursora nie jest wyborem; wymagane jest jawne potwierdzenie pliku (`CTRL-007`, `DLNA-032`). Zasada `SRC-006` po restarcie nadal obowiązuje; użytkownik wybierający plik dopiero po uruchomieniu wykonuje nową świadomą akcję PLAY.

**Trwałość:** bieżący materiał, wybrane foldery, postęp i stan PLAY — **RAM**, a nie zapis przy każdym kliknięciu do NVS/Flash. Trwałość zapamiętanego serwera reguluje `DLNA-001`. Po pełnym restarcie nie przywracać ostatnio wybranego pliku ani jego pozycji i nie odtwarzać go automatycznie (PERSIST-A, `SRC-006`); trwałe ustawienia i playlista/biblioteka pozostają dostępne według swoich reguł.

**Testy akceptacyjne:**

- **T-DLNA-002-A:** DLNA aktywne i STOP, serwer dostępny → wybór odtwarzalnego FLAC powoduje start audio bez dodatkowego PLAY.
  - **T-DLNA-002-B:** analogiczny wybór obsługiwanego MP3 → start pojedynczego strumienia bez dodatkowego PLAY.
  - **T-DLNA-002-C:** samo otwarcie/przeglądanie folderów nie uruchamia odtwarzania.
  - **T-DLNA-002-D:** świadomy wybór pliku w WWW i z lokalnego adaptera (jeśli obsługiwany) daje tę samą komendę semantyczną CORE, a nie dwa odrębne mechanizmy transportu.
  - **T-DLNA-002-E:** po wyborze jednego pliku istnieje tylko jeden aktywny tor i nie jest słyszalny WEB/BT równolegle.
  - **T-DLNA-002-F:** gdy URL pliku jest nieosiągalny, brak dźwięku i brak pozornego PLAY; źródło pozostaje DLNA.
  - **T-DLNA-002-G:** pełny restart po odtwarzaniu pliku A w pozycji >0 → brak bieżącego wyboru A, brak pozycji i autoplay zgodnie z PERSIST-A oraz `SRC-006`; późniejszy jawny wybór A rozpoczyna nową sesję od początku.
  - **T-DLNA-002-H:** świadomy wybór pliku nie zapisuje co sekundę jego stanu/pozycji w Flash/NVS i nie zmienia konfiguracji źródła startowego.
- **T-DLNA-002-I:** bez wybranego utworu PLAY/NEXT/PREV z każdego dostępnego adaptera nie otwierają strumienia i pokazują „Wybierz utwór”; świadome potwierdzenie pliku uruchamia go bez dodatkowego PLAY.

#### DLNA-003 — Utrata serwera w trakcie odtwarzania: zostań na DLNA, czekaj na nowe PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** DLNA jest aktywnym źródłem i trwa rzeczywiste odtwarzanie pliku, gdy serwer NAS staje się niedostępny, a sesja audio jest przerwana; reguła dotyczy także wykrytej utraty i ponownego wykrycia serwera, gdy po świadomym przejściu na inne źródło pozostał lekki stan DLNA do powrotu (`SRC-002`). Późniejsze odzyskanie sieci/discovery jest zdarzeniem dostępności, **nie nową komendą PLAY**.

**Zachowanie:** po stwierdzeniu przerwania transportu zakończyć wadliwą sesję, zwolnić jej zasoby i zachować w RAM osobny wybór przerwanego pliku. Jeśli DLNA jest aktywne, zachować `SourceId=DLNA`, informować o niegotowości/błędzie oraz wyczyścić pola bieżącego audio (META-A). Jeśli użytkownik wcześniej wybrał inne źródło, nie przełączać go ani nie czyścić jego bieżących danych z powodu zdarzenia DLNA; zapamiętać, że po powrocie do DLNA pozycja sprzed awarii nie nadaje się do automatycznego wznowienia. Po powrocie tego samego serwera pozwolić znowu przeglądać bibliotekę, ale **nie uruchamiać automatycznie przerwanego pliku ani nowego pliku**, nawet gdy przed awarią trwał PLAY. Nowe świadome PLAY użytkownika lub uprawnionego adaptera uruchamia **wybrany plik od początku**; świadomy wybór pliku według `DLNA-002` także stanowi nowe PLAY od początku. Jeżeli plik przestał być dostępny, zgłosić błąd bez zgadywania zamiennika. Nie wracać do WEB ani nie przełączać źródła automatycznie. Ta szczególna reguła dla awarii ma pierwszeństwo przed zwykłym powrotem do źródła `SRC-002` i wznowieniem z pozycji `DLNA-006`.

**Wyjątki / OTWARTE:** nie utożsamiać chwilowego braku odpowiedzi SSDP z utratą działającego strumienia: jeśli audio nadal działa, samo discovery nie powinno go zrywać. Nie określono jeszcze długości timeoutu stwierdzenia utraty serwera (`Q-DLNA-LOSS-DETECTION`), treści błędu i zachowania przełączania serwerów; nie zmienia to ustalonego początku pliku po nowym PLAY (NAS-A). Zwykła zmiana źródła bez awarii serwera nadal podlega `DLNA-006` i może wznowić z wiarygodnej pozycji. Nie przenosić automatycznego retry WEB (`WEB-008/015`) do DLNA. Jawny STOP/zmiana źródła anuluje oczekujące operacje przerwanej sesji; spóźnione zdarzenia nie mogą restartować odtwarzania.

**Trwałość:** stan błędu, transport i blokada automatycznego wznowienia — **RAM** bieżącej pracy. Zapamiętany serwer jest trwały na zasadach `DLNA-001`, ale ostatni plik nie uzyskuje automatycznej intencji PLAY po restarcie i nie powstaje trwała kolejka ponowień. Brak zapisu NVS/Flash na zdarzeniach utraty/odzyskania łącza.

**Testy akceptacyjne:**

- **T-DLNA-003-A:** DLNA gra utwór A → NAS wyłączony i transport urwany → `SourceId=DLNA`, audio ustaje, widoczny stan błędu/niegotowości.
  - **T-DLNA-003-B:** NAS wraca po 20 s → audio nadal nie gra, brak automatycznych prób wznowienia A.
  - **T-DLNA-003-C:** NAS wraca po dłuższym czasie → brak autoplay; obowiązuje identyczna reguła niezależnie od długości przerwy.
  - **T-DLNA-003-D:** po powrocie NAS świadome PLAY wybranego A lub świadomy wybór A (`DLNA-002`) → jedna nowa sesja A zaczyna od 00:00, bez seek do pozycji sprzed awarii.
  - **T-DLNA-003-E:** przy utracie NAS podczas aktywnego DLNA pozostaje `SourceId=DLNA`, brak samoczynnego przejścia do WEB/BT i brak dźwięku dwóch źródeł.
  - **T-DLNA-003-F:** podczas wciąż działającego transportu audio chwilowo nie ma odpowiedzi na SSDP → nie zrywać prawidłowego audio wyłącznie z powodu discovery.
  - **T-DLNA-003-G:** spóźniony callback dawnej sesji po błędzie, STOP lub nowym PLAY nie przywraca dawnego A i nie nadpisuje nowszej decyzji.
  - **T-DLNA-003-H:** po awarii/ponownym discovery brak nowych zapisów w NVS/Flash; trwała preferencja S jest zachowana.
  - **T-DLNA-003-I:** po reboot/standby po awarii nadal brak autoplay (`SRC-006`, `PWR-001`).
  - **T-DLNA-003-J:** A gra w 02:15 → NAS znika, transport zostaje przerwany → po powrocie NAS bez nowego PLAY cisza; osobno widoczny wybór A i błąd, puste artist/title/codec/bitrate/sample rate, bez starej pozycji jako punktu wznowienia.
  - **T-DLNA-003-K:** po scenariuszu J nowe świadome PLAY → A od 00:00; jeżeli A jest niedostępny, błąd bez automatycznego wyboru innego pliku i bez podwójnego audio.
  - **T-DLNA-003-L:** A gra w 02:15 → użytkownik przełącza na WEB i świadomie uruchamia stację B → NAS znika i zostaje ponownie wykryty podczas WEB → WEB pozostaje aktywne i zachowuje własne audio/metadane; powrót do DLNA nie wznawia A; dopiero nowe świadome PLAY uruchamia A od 00:00, bez użycia dawnej pozycji.

#### DLNA-004 — Kontynuacja po naturalnym końcu utworu i trzy tryby odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, istnieje aktywna świadomie uruchomiona sesja PLAY, plik kończy się **naturalnym EOF**, a katalog i wymagane pliki są nadal dostępne. Zmiana odtwarzanego elementu po naturalnym EOF **nie jest nowym auto-PLAY po boot**, lecz kontynuacją trwającej sesji użytkownika.

**Zachowanie:** według trybu wybrać następny plik (lub ten sam), zamknąć poprzedni transport, uruchomić nowy bez mieszania dwóch torów audio. Nie wymagać oddzielnego PLAY po każdym poprawnym EOF. Przy pojedynczym odtwarzalnym pliku katalogu tryb katalogowy powtarza ten jeden plik, jeśli nie ma innych pozycji.

**Trwałość:** tryb **domyślny na nowej konfiguracji** to `DLNA-004-B`. Wybór trybu użytkownika jest trwale zapisywany wyłącznie przy rzeczywistej zmianie (`DLNA-009`). Bieżące indeksy, kolejność i postęp w RAM; bez zapisów na końcu każdego utworu.

**Testy akceptacyjne:**

- **T-DLNA-004-A:** aktywne DLNA PLAY, naturalne EOF pliku z katalogu → automatyczny następny plik zgodnie z bieżącym trybem; brak dodatkowego PLAY.
  - **T-DLNA-004-B:** pomiędzy EOF A a uruchomieniem kolejnego utworu użytkownik naciska STOP → nie odtwarza się żaden kolejny plik.
  - **T-DLNA-004-C:** podczas pętli użytkownik zmienia źródło/POWER standby → nie ma kontynuacji DLNA w tle.
  - **T-DLNA-004-D:** bezpośrednio po restarcie i wyborze DLNA jako źródła startowego żaden utwór nie startuje bez nowej świadomej akcji.
  - **T-DLNA-004-E:** zerwanie transportu lub niedostępność NAS w trakcie utworu nie jest rozpoznawane jako naturalny EOF i nie rozpoczyna kolejnego utworu; wymagane nowe PLAY.
  - **T-DLNA-004-F:** automatyczna zmiana na kolejny plik ma jeden dekoder/transport; spóźnione zdarzenia poprzedniej sesji nie mogą wpłynąć na nową.
  - **T-DLNA-004-G:** 100 kolejnych naturalnych przejść między plikami nie generuje 100 zapisów do NVS/Flash.

#### DLNA-004-A — Powtarzanie wybranego utworu bez końca

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywna sesja PLAY i świadomie wybrany plik A.

**Zachowanie:** po każdym **naturalnym** końcu A rozpocząć ponownie A od początku, bez końcowego STOP i bez przechodzenia do innych pozycji katalogu. Zmiana wybranego pliku na B w tym trybie zastępuje A i odtąd powtarzany jest B (`DLNA-005`).

**Wyjątki:** STOP, błąd transportu, utrata NAS, standby i brak dostępu do pliku kończą działanie pętli bez agresywnego automatycznego retry. NEXT/PREV w `REPEAT_ONE` stosują `DLNA-013`, z zawijaniem kompletnej listy; ograniczenie listy niepełnej określa `DLNA-040`.

**Trwałość:** wybór i identyfikator bieżącego pliku w RAM; trwałość preferencji trybu **ZATWIERDZONA** w `DLNA-009`: zapis tylko przy zmianie.

**Testy akceptacyjne:**

- **T-DLNA-004-A-A:** A zakończony naturalnie 3 razy → kolejno A, A, A, A, bez przejścia do B.
  - **T-DLNA-004-A-B:** w `REPEAT_ONE` świadomy wybór B podczas A → natychmiast B, a po EOF B startuje znów B.
  - **T-DLNA-004-A-C:** A odtwarzany w pętli → STOP lub fizyczna utrata NAS → brak kolejnego startu A bez nowej akcji.

#### DLNA-004-B — Powtarzanie wybranego katalogu w kolejności bez końca (DOMYŚLNY)

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wybrano odtwarzalny plik z katalogu K i uruchomiono PLAY; źródło DLNA aktywne, katalog K zawiera odtwarzalne pliki.

**Zachowanie:** po naturalnym EOF przechodzić do następnego pliku w uporządkowanej liście **tego samego K**; po ostatnim wracać do pierwszego, powtarzać katalog bez końca. Jeśli start nastąpił od pliku w środku katalogu, po nim przechodzić do kolejnych pozycji i po końcu zawijać na początek. Nie wchodzić samoczynnie do podfolderów.

**Wyjątki:** **dokładna kolejność** jest rozstrzygnięta przez `DLNA-007`: zachować porządek otrzymany od serwera; nie sortować samodzielnie. Pusty katalog lub brak odtwarzalnych plików nie może powodować niekontrolowanej pętli. Błąd/utrata serwera nie są EOF (`DLNA-003`).

**Trwałość:** `REPEAT_FOLDER` jako domyślny przy braku wcześniejszego ustawienia; aktualny katalog/pozycja w RAM; ostatnio wybrany tryb jest trwale zapamiętywany (`DLNA-009`), bez autoplay po restarcie.

**Testy akceptacyjne:**

- **T-DLNA-004-B-A:** katalog K z A/B/C, start od A → A, B, C, A, B… bez samoczynnego STOP po C.
  - **T-DLNA-004-B-B:** katalog K z A/B/C, start od B → B, C, A, B…
  - **T-DLNA-004-B-C:** jeden dostępny plik w K → ponowienie tego pliku przy każdym naturalnym EOF.
  - **T-DLNA-004-B-D:** katalog K ma podkatalog P → pętla K nie wchodzi automatycznie do P.
  - **T-DLNA-004-B-E:** nowa/wyzerowana konfiguracja wybiera jako tryb domyślny `REPEAT_FOLDER`; boot nie uruchamia audio.

#### DLNA-004-C — Losowe odtwarzanie w obrębie katalogu, w pętli bez końca

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywna sesja PLAY; katalog K zawiera odtwarzalne pozycje, użytkownik wybrał tryb losowy.

**Zachowanie:** po każdym naturalnym końcu pliku losowo wybierać kolejny **z katalogu K**, kontynuując bez określonej z góry liczby utworów i bez przejścia do katalogu nadrzędnego ani podkatalogów. Nie robić pełnego resetu źródła i nie odtwarzać dwóch plików równolegle.

**Wyjątki:** **unikamy powtórek w obrębie jednego obiegu** według `DLNA-008`; po wyczerpaniu wszystkich plików rozpoczynamy nowy losowy obieg. Gdy nowy obieg obejmuje co najmniej dwa utwory, jego pierwszy utwór nie jest ostatnim utworem poprzedniego obiegu (P10-A). Konkretna implementacja generatora nie jest narzucona. Katalog z jednym plikiem powtarza ten jeden plik. Pusty katalog i rzeczywista awaria nie mogą powodować szybkiego, nieskończonego wykonywania poleceń.

**Trwałość:** stan losowania/zbiór już odtworzonych w RAM (o ile okaże się potrzebny po decyzji o powtórkach), bez cyklicznych zapisów do Flash. Preferencja trybu jest trwała wg `DLNA-009`, losowanie i bieżąca kolejność w RAM.

**Testy akceptacyjne:**

- **T-DLNA-004-C-A:** K z co najmniej trzema utworami → po kolejnych naturalnych EOF tylko pliki z K, aktywna ciągła sesja bez samoczynnego STOP.
  - **T-DLNA-004-C-B:** K zawiera podfolder i inne zasoby → losowanie nie uruchamia pozycji spoza K.
  - **T-DLNA-004-C-C:** K zawiera tylko A → po EOF kontynuuje A w pętli.
  - **T-DLNA-004-C-D:** w trybie losowym użytkownik naciska STOP → kolejny wylosowany utwór nie startuje.

#### DLNA-005 — Wybór B podczas odtwarzania A natychmiast zastępuje A

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, odtwarzanie A albo buforowanie A; użytkownik **świadomie** wybiera nowy plik B (zgodnie z `DLNA-002`); nie chodzi o samo przesunięcie zaznaczenia na liście.

**Zachowanie:** anulować/zwolnić A, unieważnić jego metadane i zdarzenia, uruchomić B niezwłocznie, gdy transport B jest gotowy. Nie kolejkuj B za A i nie wymagaj osobnego PLAY. Nowy plik B stanowi bieżący wybrany materiał; gdy jest w innym katalogu, źródłem następnych utworów dla trybów katalogowych jest katalog wybranego B. W SHUFFLE ręczny wybór B z tego samego katalogu zachowuje bieżący obieg i historię; B jest zaliczony jako wykorzystany dopiero po skutecznym rozpoczęciu odtwarzania (P22-A, `DLNA-008/021`).

**Wyjątki:** gdy B jest niedostępny, nieobsługiwany lub serwer odmawia, pokazujemy błąd/niegotowość bez automatycznego wracania do A lub przełączania na WEB. Jeżeli B w shuffle nie wystartował, nie zaliczać go jako odtworzonego; `DLNA-012/021` wymagają błędu i oczekiwania na świadome działanie, bez auto-skip/retry (P12-A). Techniczna klasyfikacja innych błędów pozostaje otwarta w `DLNA-012`. Szybkie kolejne wybory muszą unieważniać spóźnione callbacki i nie tworzyć dwóch aktywnych dekoderów. Niewyjaśnione znaczenie NEXT/PREV w odrębnych stanach pozostaje otwarte.

**Trwałość:** ID/URL pliku, wybór katalogu, zmiany playlisty odtwarzania i generacja transportu w RAM; nie przechowywać w Flash każdej zmiany pliku; trwała preferencja serwera z `DLNA-001` pozostaje bez zmian.

**Testy akceptacyjne:**

- **T-DLNA-005-A:** PLAY A → świadomy wybór B w tym samym katalogu → tylko B gra, bez dodatkowego PLAY i bez powrotu do A.
  - **T-DLNA-005-B:** PLAY A → wybór B z innego katalogu → B gra; późniejsze naturalne EOF przestrzega aktualnego trybu dla katalogu B.
  - **T-DLNA-005-C:** PLAY A → szybkie wybory B/C → gra tylko najnowszy wybrany C, bez odbicia spóźnionego A lub B.
  - **T-DLNA-005-D:** PLAY A → wybór niedostępnego B → brak równoległego A, brak fallbacku do WEB/BT, widoczny stan problemu.
  - **T-DLNA-005-E:** UI WWW, enkoder/klawisze (tam, gdzie wspierają wybór) dają tę samą semantykę CORE; samo przewijanie katalogu bez potwierdzenia nie rozpoczyna każdego pliku.
  - **T-DLNA-005-F:** wielokrotna świadoma zmiana pliku nie zapisuje każdego nowego czasu/ID utworu w NVS.
  - **T-DLNA-005-G:** A gra w shuffle, użytkownik wybiera B, ale B nie rozpoczyna audio → A nie wraca, B pozostaje wskazany jako problematyczny, błąd jest widoczny, B nie jest zaliczony jako odtworzony i nie następuje automatyczne PLAY kolejnego pliku.

#### DLNA-006 — Wznowienie po powrocie na DLNA od zapamiętanej pozycji, jeśli seek jest dostępny

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** DLNA aktywnie odtwarzało materiał A; użytkownik świadomie przełączył się na inne źródło podczas zwykłej pracy, potem wrócił do DLNA **bez restartu MAIN, bez standby i bez awarii serwera**; zgodnie z `SRC-002` przed wyjściem źródło miało intencję PLAY.

**Zachowanie:** przed opuszczeniem DLNA zapamiętać w lekkim stanie RAM tożsamość serwera, plik A, katalog i wiarygodną aktualną pozycję. Zwolnić dekoder, transport i bufory A; nie odtwarzać A w tle. Po świadomym powrocie do DLNA ponownie otworzyć A i rozpocząć z zapamiętanej pozycji, jeśli transport/serwer pozwala wykonać poprawny seek. Gdy seek jest nieobsługiwany albo odmówiony, uruchomić A **od początku**; nie udawać, że seek się udał, i nie blokować powrotu tylko dlatego, że go nie ma. Pętla odtwarzania po kontynuacji stosuje bieżący zatwierdzony tryb.

**Wyjątki:** jeżeli DLNA było na STOP przed wyjściem, sam powrót nie uruchamia dźwięku (`SRC-002`). Jeśli DLNA opuszczono w potwierdzonym PAUSE, po powrocie pozostaje w PAUSE i czeka na świadome PLAY (P1-A, `DLNA-011`); powyższy automatyczny powrót z pozycji dotyczy wyłącznie opuszczenia w PLAY. **Po wykrytej awarii NAS i powrocie serwera, także gdy awaria nastąpiła podczas nieaktywności DLNA**, działa NAS-A i `DLNA-003`: **nie wznawiać samoczynnie**, a po nowym świadomym PLAY rozpocząć wybrany plik od początku, bez seek do pozycji sprzed awarii. Po pełnym restarcie nie przywracać wyboru ani pozycji (PERSIST-A, `SRC-006`); po standby obowiązuje `PWR-001/002`. Gdy przy zwykłym powrocie bez awarii zapamiętanej pozycji nie da się wiarygodnie określić, odtwarzanie od początku stanowi bezpieczny fallback; brak dostępności pliku oznacza normalny błąd. Weryfikacja rzeczywistego seek w HTTP/UPnP/FLAC wymaga testów sprzętowych.

**SHUFFLE przy zwykłym powrocie (P21-A):** obok położenia bieżącego pliku zachować w RAM niedokończony obieg, wykorzystane pozycje i historię. Powrót w tej samej sesji nie losuje nowego obiegu ani nie zalicza ponownie tego samego pliku tylko dlatego, że transport został ponownie otwarty. PLAY/PAUSE, awaria NAS, błędy pliku i niepełny katalog nadal podlegają swoim regułom; zachowana historia nie upoważnia do samoczynnego audio po błędzie, STOP ani standby.

**Trwałość:** pozycja, plik i intencja odtwarzania zachowane **w RAM podczas bieżącego uruchomienia**; brak zapisu co sekundę do NVS/Flash. Po restarcie zapamiętywana jest preferencja serwera z `DLNA-001`, nie zaś samoczynnie odtwarzany plik.

**Testy akceptacyjne:**

- **T-DLNA-006-A:** DLNA PLAY A → pozycja 02:15 → WEB → DLNA, serwer obsługuje seek → start A od około 02:15, nie od 00:00 (tolerancja i dokładność zależna od formatu/serwera, do ustalenia w HIL).
  - **T-DLNA-006-B:** jak wyżej, serwer nie obsługuje seek → A startuje od 00:00, bez fałszywego raportowania pozycji 02:15.
  - **T-DLNA-006-C:** DLNA A na STOP → WEB → DLNA → cisza, brak auto-PLAY.
  - **T-DLNA-006-D:** DLNA A gra → WEB → restart MAIN → wybrane źródło startowe, brak odtwarzania A.
  - **T-DLNA-006-E:** DLNA gra → NAS znika, transport nie działa → NAS wraca → brak automatycznego restartu; nowe świadome PLAY wybranego pliku zaczyna od 00:00 (`DLNA-003`, NAS-A), nie od pozycji sprzed awarii.
  - **T-DLNA-006-F:** przy przejściu DLNA→WEB bufory/transport/decoder DLNA zostają zwolnione; brak podwójnego audio i zbędnego zużycia zasobów ESP32.
  - **T-DLNA-006-G:** 50 normalnych zmian DLNA↔WEB nie generuje zapisów pozycji do NVS/Flash ani nie przywraca spóźnionych zdarzeń starej sesji.
  - **T-DLNA-006-H:** A w 02:15 → DLNA→WEB→DLNA bez awarii NAS stosuje seek do 02:15, jeśli wspierany; A w 02:15 → awaria NAS i powrót → nowy PLAY od 00:00, bez pomylenia tych dwóch przyczyn przerwania.
  - **T-DLNA-006-I:** A w 02:15 z potwierdzonym PAUSE → DLNA→WEB→DLNA bez awarii NAS → nadal PAUSE i cisza; nie stosować automatycznego wznowienia z `DLNA-006`, dopiero świadome PLAY uruchamia A.
  - **T-DLNA-006-J:** w SHUFFLE A i bieżący C wykorzystane, B jeszcze nie → DLNA PLAY C → WEB → DLNA bez awarii i restartu → wznowienie C zgodnie z pozycją i capability seek; następny wybór shuffle wskazuje niewykorzystane B, bez nowej permutacji i powtórnego zaliczenia C.

#### DLNA-007 — Kolejność utworów otrzymana z serwera DLNA

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne źródło DLNA, wybrany katalog K, poprawny wynik przeglądania biblioteki (UPnP ContentDirectory lub równoważny interfejs serwera); tryb `REPEAT_FOLDER` lub inna funkcja wymagająca kolejności elementów.

**Zachowanie:** CORE zachowuje **względną kolejność odtwarzalnych plików audio taką, jaką zwrócił serwer dla K**; nie stosuje własnego sortowania po nazwie pliku, albumie, numerze ścieżki, dacie ani ID. W trybie `REPEAT_FOLDER` po naturalnym EOF przechodzi do następnego odtwarzalnego pliku w tej kolejności; po ostatnim wraca do pierwszego (`DLNA-004-B`). Świadome rozpoczęcie od pliku w środku katalogu nie zmienia kolejności; pętla rozpoczyna obieg od wybranego pliku i przechodzi do kolejnych pozycji.

**Wyjątki:** pominięcie wpisów będących folderami lub nieodtwarzalnym typem zasobu nie oznacza sortowania; błąd pliku podlega `DLNA-012`, a całkowity brak odtwarzalnych zasobów `DLNA-028`. Zmiany biblioteki i odświeżanie na granicy obiegu podlegają `DLNA-024/026`; nie sortować ponownie ani nie restartować bieżącego materiału przez samą zmianę katalogu. **OTWARTE — `Q-DLNA-PAGINATION`:** gdy serwer nie podaje jednoznacznego, stabilnego porządku podczas stronicowania albo zwraca duplikaty, szczegóły deduplikacji i snapshotu wymagają weryfikacji. Nie przechodzić do podkatalogów bez decyzji.

**Trwałość:** bieżący katalog, lista/indeksy i porządek zwrócony w trakcie sesji w **RAM**; nie zapisywać kolejności i przejść między utworami do NVS/Flash. Po restarcie katalog może być przeglądany na nowo; serwer nadal pamiętany wg `DLNA-001`, bez auto-PLAY.

**Testy akceptacyjne:**

- **T-DLNA-007-A:** NAS zwraca kolejność `[03.flac, 01.flac, 02.flac]` → odtwarzanie katalogu przebiega `03 → 01 → 02 → 03`, bez alfabetycznego sortowania.
  - **T-DLNA-007-B:** wybrano `01.flac` w katalogu zwracanym jako `[03, 01, 02]` → kolejność `01 → 02 → 03 → 01`.
  - **T-DLNA-007-C:** katalog zawiera podfolder i zasoby nieaudio pośród utworów → utrzymana względna kolejność odtwarzalnych plików z bieżącego katalogu, bez wejścia do podfolderu.
  - **T-DLNA-007-D:** WEB i lokalne sterowanie bazują na jednym modelu katalogu/porządku, bez odrębnego sortowania w adapterach.
  - **T-DLNA-007-E:** 50 naturalnych przejść w katalogu nie powoduje zapisów katalogu i indeksu do Flash/NVS.
  - **T-DLNA-007-F:** brak poprawnej listy katalogu nie uruchamia szybkiej pętli żądań ani nie zgaduje kolejnego utworu.
  - **T-DLNA-007-G:** test na MiniDLNA/OMV sprawdza realnie zwracaną kolejność i zachowanie `REPEAT_FOLDER`; wynik offline nie zastępuje HIL.

#### DLNA-008 — Losowy katalog bez powtarzania plików przed końcem obiegu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne `SourceId=DLNA`, wybrany katalog K i świadomie rozpoczęty PLAY w trybie `SHUFFLE_FOLDER_REPEAT`. Dla danego obiegu bierzemy zbiór odtwarzalnych plików przypisanych do K, bez podkatalogów.

**Zachowanie:** każdy prawidłowo uruchomiony plik z K może zostać wykorzystany **dokładnie raz w ramach jednego pełnego obiegu**; ręczne NEXT po uruchomieniu liczy się jako wykorzystanie (`DLNA-021`). Jeżeli sesję rozpoczęto przez świadomy wybór konkretnego pliku A i A wystartował, A jest pierwszym odtworzonym elementem tego obiegu; pozostałe są odtwarzane losowo, bez automatycznego powtórzenia A do jego zakończenia. Po wykorzystaniu wszystkich nadal istniejących pozycji generowany jest **nowy losowy porządek**, a odtwarzanie trwa bez końca podczas aktywnego PLAY. Pierwszy utwór nowego obiegu nie może być ostatnim poprzedniego, jeśli nowy obieg zawiera co najmniej dwa utwory (P10-A). Nie trzeba gromadzić danych audio, tylko minimalny stan identyfikatorów/wykorzystanych pozycji i aktualny katalog.

**Wyjątki:** katalog z jednym utworem powtarza go na kolejnych obiegach; brak odtwarzalnych elementów nie tworzy gorącej pętli. Błąd utworu nie jest naturalnym EOF i podlega `DLNA-012`, bez automatycznego pomijania; plik, który nie wystartował, nie jest wykorzystany (P12-A). Zmiana zawartości katalogu zachowuje bieżący obieg dla istniejących plików; nowe wchodzą dopiero do następnego obiegu, a wiarygodnie usunięte są pomijane (`DLNA-024`, P11-A). Nie utożsamiać nieudanej próby otwarcia pliku z potwierdzonym usunięciem. Zwykłe opuszczenie DLNA zachowuje niedokończony obieg w RAM; powrót w tej samej sesji kontynuuje go bez powtarzania wykorzystanych pozycji (P21-A, `SRC-002`, `DLNA-006/011`). Świadomy wybór **innego katalogu odtwarzania** rozpoczyna nowy obieg; samo przeglądanie innego katalogu nie zmienia obiegu (`DLNA-032/042`). STOP, standby, restart i utrata NAS przerywają automatyczne przejścia (`DLNA-003`, `PWR-001`); nie wynika z nich zaległy PLAY. **OTWARTE technicznie — `Q-DLNA-SHUFFLE-HUGE`:** bezpieczne limity pamięci i zachowanie dla katalogów z liczbą pozycji przekraczającą dostępny budżet RAM, z wymogiem braku niestabilności CORE. Ręczny wybór innego pliku w **tym samym** katalogu zachowuje wykorzystane pozycje i historię bieżącego obiegu; nowo wybrany plik liczy się dopiero po skutecznym starcie (P22-A, `DLNA-005/021`).

**Trwałość:** skład obiegu, kolejność i zbiór odwiedzonych elementów w **RAM** także podczas zwykłego opuszczenia DLNA; bez zapisów po każdym utworze lub zmianie źródła. **Tylko wybór trybu** utrwalany jest według `DLNA-009`, nie wylosowana sekwencja ani bieżący utwór. Restart MCU nie przywraca historii SHUFFLE ani nie uruchamia auto-PLAY niezależnie od trybu (P21-A).

**Testy akceptacyjne:**

- **T-DLNA-008-A:** katalog z A/B/C/D; w każdym pełnym obiegu dokładnie cztery różne pliki, bez duplikatów.
  - **T-DLNA-008-B:** użytkownik świadomie wybiera C → startuje C, a w tym samym obiegu C nie pojawia się ponownie przed odtworzeniem A/B/D.
  - **T-DLNA-008-C:** po kompletnym obiegu następuje następny obieg ze wszystkimi plikami, bez trwałego końca odtwarzania.
  - **T-DLNA-008-D:** katalog z jednym utworem A → po każdym naturalnym EOF w następnych obiegach gra A.
  - **T-DLNA-008-E:** katalog z podfolderem i danymi nieaudio → do losowania trafiają wyłącznie odtwarzalne pliki tego samego katalogu.
  - **T-DLNA-008-F:** STOP przed końcem obiegu → nie odtwarza się żaden kolejny wylosowany plik; brak ukrytego audio.
  - **T-DLNA-008-G:** realna utrata NAS w trakcie obiegu → brak automatycznego wznowienia po jego powrocie (`DLNA-003`).
  - **T-DLNA-008-H:** wiele obiegów nie generuje zapisu do NVS/Flash per przejście; brak podwójnego audio i wycieku zasobów.
  - **T-DLNA-008-I:** przy co najmniej dwóch utworach i wiarygodnym odświeżeniu po końcu obiegu pierwszy utwór następnego obiegu różni się od ostatniego poprzedniego; każdy utwór następnego obiegu występuje w nim tylko raz.
  - **T-DLNA-008-J:** przy dokładnie jednym nadal odtwarzalnym utworze granica obiegów może ponownie wybrać ten utwór, bez blokady, gorącej pętli i fikcyjnego drugiego elementu.
  - **T-DLNA-008-K:** w obiegu `[C,A,D,B]` wykorzystano C i A → zwykłe opuszczenie DLNA na WEB i powrót bez restartu → obieg nadal ma C/A wykorzystane, następny automatyczny wybór korzysta z D/B, bez nowej permutacji.
  - **T-DLNA-008-L:** po powrocie do DLNA w potwierdzonym PAUSE niedokończony obieg pozostaje w RAM, ale audio nie rusza bez świadomego PLAY; po PLAY kontynuacja nie powtarza automatycznie wykorzystanych pozycji.
  - **T-DLNA-008-M:** po wykorzystaniu C/A świadomy wybór pliku z innego kompletnego katalogu Jazz rozpoczyna nowy obieg tylko dla Jazz; Rock/C/A nie wchodzą do jego historii, a samo przeglądanie Jazz nie resetuje Rock.
  - **T-DLNA-008-N:** restart MCU po niedokończonym obiegu zachowuje preferencję trybu, ale nie odtwarza historii, permutacji ani bieżącego utworu i nie uruchamia audio.
  - **T-DLNA-008-O:** w katalogu `[A,B,C,D]` po wykorzystaniu A/C ręczny wybór B i skuteczny start zachowuje ten sam obieg oraz historię; automatyczny następnik korzysta z D bez ponownego A/B/C, a PREV/NEXT zachowują reguły historii.
  - **T-DLNA-008-P:** w tym samym obiegu ręcznie wybrany B nie startuje → B pozostaje niewykorzystany, komunikat błędu i brak auto-skip/retry; po świadomym skutecznym uruchomieniu B zostaje wykorzystany dokładnie raz.
  - **T-DLNA-008-Q:** ręczny powrót do już wykorzystanego A w tym samym katalogu nie resetuje obiegu; po skutecznym starcie A historia pozostaje spójna, a automatyczny NEXT/EOF nie traktuje A jako nowej niewykorzystanej pozycji.
  - **T-DLNA-008-R:** po ręcznym wyborze B w tym samym katalogu koniec obiegu tworzy następny dopiero według P10-A; wybór innego katalogu rozpoczyna nowy według P21-A, bez odziedziczenia historii starego.

#### DLNA-009 — Trwała preferencja trybu DLNA, zapis tylko przy zmianie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik lub uprawniony adapter wybiera jeden z istniejących trybów `REPEAT_ONE`, `REPEAT_FOLDER`, `SHUFFLE_FOLDER_REPEAT`. Pierwszy start/konfiguracja bez zapisanej preferencji przyjmuje `REPEAT_FOLDER` (`DLNA-004-B`).

**Zachowanie:** aktywny wybór trybu jest odzwierciedlany we wspólnym stanie CORE/WWW/PLAYER (jeżeli dany ekran ma takie pole). Po **rzeczywistej zmianie** trybu zapisać nowy wybór trwale, zgodnie ze wspólną polityką bezpiecznego zapisu konfiguracji. Wybór tego samego trybu ponownie, przejście do następnego pliku, nowe losowanie, zmiana źródła czy kolejne odświeżenia WWW **nie wywołują kolejnego zapisu**. Po zwykłym restarcie odczytać ostatnio ustawiony tryb; niezależnie od tego nie rozpoczynać audio bez nowego PLAY (`SRC-006`).

**Wyjątki:** uszkodzona lub nieznana wartość zapisu — bezpieczny fallback do `REPEAT_FOLDER` z diagnostyką (bez samoczynnego odtwarzania), sposób raportowania i recovery NVS wymaga odrębnego doprecyzowania kontraktu konfiguracji. Zmiana trybu podczas grania nie przerywa bieżącego utworu i stosuje nowy tryb do następnego przejścia (`DLNA-018`). Factory reset przywraca wartości domyślne; pozostałe szczegóły resetu tej konfiguracji są OTWARTE, a usunięcie parowań VoxOneBT określa RESET-A. Nie wnioskować, że utrwalenie trybu oznacza zapis bieżącego utworu, pozycji albo losowej kolejności.

**Trwałość:** enum trybu w **nieulotnej konfiguracji** (Flash/NVS) przy rzeczywistej zmianie; obowiązuje po zwykłym reboocie/zaniku zasilania. Bieżące indeksy, losowanie, wybrany utwór i pozycja podczas pracy — RAM, zgodnie z `DLNA-006`; brak zapisów co odtworzenie i co odświeżenie ekranu.

**Testy akceptacyjne:**

- **T-DLNA-009-A:** nowa/nieustawiona konfiguracja → `REPEAT_FOLDER`, bez auto-PLAY.
  - **T-DLNA-009-B:** użytkownik zmienia `REPEAT_FOLDER → SHUFFLE_FOLDER_REPEAT` → dokładnie jedna logiczna zmiana trwałej preferencji; odczyt stanu podaje nowy tryb.
  - **T-DLNA-009-C:** po restarcie (i bez dodatkowego PLAY) nadal ustawiony `SHUFFLE_FOLDER_REPEAT`; brak odtwarzania.
  - **T-DLNA-009-D:** ponowny wybór aktualnego trybu → brak dodatkowego zapisu do NVS/Flash.
  - **T-DLNA-009-E:** 100 przejść między plikami/losowań i 100 odświeżeń UI → brak dodatkowych zapisów preferencji.
  - **T-DLNA-009-F:** zmiana `SHUFFLE_FOLDER_REPEAT → REPEAT_ONE → REPEAT_FOLDER` → po zwykłym restarcie zachowana ostatnia świadoma nastawa `REPEAT_FOLDER`.
  - **T-DLNA-009-G:** WEB/local UI przekazują identyczny tryb do wspólnego CORE; żaden adapter nie używa osobnej nieulotnej kopii ustawienia.
  - **T-DLNA-009-H:** nieznana/uszkodzona wartość preferencji nie powoduje crasha ani autoplay; stosowany bezpieczny tryb domyślny.

#### DLNA-010 — NEXT/PREV podczas odtwarzania katalogu: natychmiastowe przejście z zawijaniem

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, istnieje poprawnie wybrany katalog K z uporządkowaną listą odtwarzalnych plików, trwa aktywna sesja PLAY w trybie **`REPEAT_FOLDER`**. Zdarzenie NEXT/PREV pochodzi z któregokolwiek obsługiwanego adaptera i ma znaczenie komendy transportu (nie zwykłego przesunięcia kursora w przeglądarce).

**Zachowanie:** NEXT wybiera następny plik w **kolejności serwera** (`DLNA-007`), PREV wybiera poprzedni. Po ostatnim NEXT przechodzi do pierwszego, po pierwszym PREV do ostatniego. Zamknąć dotychczasową sesję transportu/dekodera, otworzyć wskazany plik i **natychmiast rozpocząć jego odtwarzanie**, bez dodatkowego PLAY i bez miksowania dwóch plików. Zachować aktywne źródło DLNA. Pojedynczy plik w katalogu jest zarazem pierwszym i ostatnim; NEXT/PREV może jawnie uruchomić go od początku jako nowy wybór materiału (inaczej niż ponowny wybór aktywnego źródła `SRC-003`).

**Wyjątki:** **W innych trybach obowiązują `DLNA-013/014/015`:** w `REPEAT_ONE` wybór sąsiedniego z zachowaniem repeat-one, w shuffle NEXT według permutacji, PREV według historii; granice `REPEAT_ONE` zawijają na kompletnej liście według `DLNA-013`; na niepełnej liście nie zawijają według `DLNA-040`, a historię po cofnięciu reguluje `DLNA-019`. W STOP/PAUSE przy wybranym pliku obowiązują `DLNA-016/017`; bez wybranego pliku PLAY/NEXT/PREV nie uruchamiają odtwarzania i pokazują „Wybierz utwór” (`DLNA-002`). Brak katalogu/plików, błąd pozycji lub brak serwera nie uruchamia niekontrolowanego PLAY. Jeśli wskazany plik jest niedostępny, działa `DLNA-012`, nie auto-skip. Stare callbacki i EOF poprzedniego pliku nie mogą uruchomić utworu drugiego obok bieżącego.

**Trwałość:** indeks katalogu, historia przejść i generacja transportu tylko **RAM**; NEXT/PREV nie zapisuje każdego indeksu ani pozycji do Flash/NVS. Utrwalony tryb odtwarzania `DLNA-009` pozostaje bez zmian. Po boot/standby bez auto-PLAY.

**Testy akceptacyjne:**

- **T-DLNA-010-A:** K zwraca `[A,B,C]` → A gra, NEXT → tylko B gra bez dodatkowego PLAY.
  - **T-DLNA-010-B:** K zwraca `[A,B,C]` → B gra, PREV → tylko A gra.
  - **T-DLNA-010-C:** C gra, NEXT → A gra; po końcu listy nie następuje STOP.
  - **T-DLNA-010-D:** A gra, PREV → C gra; brak przeskoku do innego katalogu.
  - **T-DLNA-010-E:** kolejność serwera `[03,01,02]` → z `02` NEXT uruchamia `03`, bez alfabetycznego sortowania.
  - **T-DLNA-010-F:** szybkie NEXT → NEXT → PREV nie pozostawiają starszego strumienia/dekodera ani spóźnionego EOF wpływającego na aktualny plik.
  - **T-DLNA-010-G:** przejścia przez NEXT/PREV, WWW i lokalne przyciski mają jednolitą semantykę CORE (jeżeli capability adaptera obsługuje daną akcję); brak zapisu per utwór do NVS.
  - **T-DLNA-010-H:** nawigacja w `REPEAT_ONE` stosuje `DLNA-013` (zawijanie kompletnej listy), a shuffle `DLNA-014/015`; ograniczenia niepełnego katalogu z `DLNA-040` mają pierwszeństwo.

#### DLNA-011 — PAUSE zachowuje pozycję; PLAY wznawia; STOP kończy i czyści metadane

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne `SourceId=DLNA`, materiał A został świadomie rozpoczęty; otrzymano autoryzowaną komendę PAUSE, PLAY lub STOP.

**Zachowanie:** PAUSE **wstrzymuje postęp odtwarzania** A i zachowuje jego identyfikator oraz pozycję. Potwierdzony stan to PAUSE (bez odtwarzania audio). Następne PLAY wznawia **ten sam materiał od zapamiętanej pozycji**, nie rozpoczyna automatycznie kolejnego pliku; nie mieszać starej i nowej generacji streamu. STOP kończy aktualną sesję, zatrzymuje odtwarzanie i automatyczne przejścia katalogowe, zwalnia niepotrzebne zasoby, **czyści pola aktualnych metadanych i parametrów audio**, pokazuje STOP i **pozostaje na źródle DLNA**, bez powrotu do innego źródła.

**Wyjątki:** jeśli konkretny serwer/protokół/media nie obsługuje prawdziwego PAUSE lub seek potrzebnego do dokładnego wznowienia, nie wolno **udawać potwierdzonej pauzy ani pozycji**. Przy braku rzeczywistego PAUSE odtwarzanie pozostaje w PLAY z komunikatem „PAUSE niedostępne” (`DLNA-037`); nie zamieniać po cichu PAUSE w STOP. Mechanizm rozpoznania capability wymaga testów MiniDLNA/OMV. Dokładna polityka zachowania nazwy aktualnego pliku podczas STOP/PAUSE jest otwarta w granicach wspólnego modelu (metadane odtwarzanego utworu są puste po STOP). Po awarii NAS obowiązuje `DLNA-003`: nie wznowić samoczynnie. Po zwykłym opuszczeniu DLNA w potwierdzonym PAUSE powrót w tej samej sesji pozostawia PAUSE do świadomego PLAY (P1-A, `SRC-002`); automatyczne wznowienie z `DLNA-006` dotyczy opuszczenia w PLAY. Po restarcie i standby obowiązują `SRC-006/PWR-001/002`.

**Trwałość:** stan PAUSE, identyfikator pliku, zapamiętana pozycja i metadata tylko **RAM**; bez zapisów pozycji co sekundę do NVS/Flash. Po pełnym restarcie nie przywracać wyboru pliku ani jego pozycji i nie uruchamiać PLAY (PERSIST-A, `SRC-006`). Tryb DLNA pozostaje trwały według `DLNA-009`.

**Testy akceptacyjne:**

- **T-DLNA-011-A:** odtwarzany A w 02:15 → PAUSE → cisza i brak postępu; po PLAY kontynuacja z około 02:15, jeśli wspierany transport.
  - **T-DLNA-011-B:** PAUSE → PLAY nie przeskakuje na kolejny plik mimo aktywnego `REPEAT_FOLDER`.
  - **T-DLNA-011-C:** STOP podczas A → dźwięk ustaje, `SourceId=DLNA`, stan STOP, pola wykonawca/tytuł/parametry bieżącego audio puste.
  - **T-DLNA-011-D:** STOP podczas buforowania pliku → spóźniony callback nie uruchamia dźwięku ani następnego utworu.
  - **T-DLNA-011-E:** STOP podczas `SHUFFLE_FOLDER_REPEAT` → nie startuje żadna kolejna losowa pozycja.
  - **T-DLNA-011-F:** WWW, lokalny przycisk (tam, gdzie wspierane) otrzymują zgodny snapshot PAUSE/STOP i tę samą semantykę.
  - **T-DLNA-011-G:** 100 cykli PAUSE/PLAY i STOP nie generuje zapisów do Flash/NVS per zdarzenie/pozycję, nie zostawia równoległych decoderów ani callbacków starej generacji.
  - **T-DLNA-011-H:** na serwerze bez realnego PAUSE/seek nie jest publikowana fikcyjna pauza ani fikcyjna pozycja; fallback utrzymuje PLAY i zgłasza „PAUSE niedostępne” (`DLNA-037`).
  - **T-DLNA-011-I:** potwierdzony PAUSE A → inne źródło → DLNA bez restartu i awarii NAS → widoczny PAUSE, brak audio i postępu; po świadomym PLAY wznowienie A z wiarygodnej pozycji zgodnie z capability transportu.

#### DLNA-012 — Uszkodzony/niedostępny plik zatrzymuje automatyczną sekwencję

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, wybór pliku lub kolejny plik wynikający z naturalnego EOF w `REPEAT_ONE`, `REPEAT_FOLDER` lub `SHUFFLE_FOLDER_REPEAT`; plik jest uszkodzony, format nieodtwarzalny albo aktualnego zasobu nie można pobrać i sesja nie może prawidłowo wystartować/kontynuować.

**Zachowanie:** przerwać bieżącą nieudaną próbę, zwolnić zasoby audio i anulować oczekujące automatyczne przejścia w pętli. Pozostać na `SourceId=DLNA`, zachować osobną informację o problematycznym wybranym pliku, wyczyścić pola bieżącego utworu i parametrów audio (META-A), pokazać **stan błędu bez pozornego PLAY** i czekać na **nowe świadome działanie użytkownika**. Świadome PLAY ponawia pojedynczą próbę nadal wybranego pliku od początku; gdy błąd utrzymuje się, ponownie pokazać go i czekać bez automatycznego retry lub pominięcia pliku (P23-A). W shuffle plik, którego odtwarzanie nie wystartowało, nie jest oznaczany jako odtworzony ani wykorzystany w obiegu (P12-A, `DLNA-021`). **Nie pomijać automatycznie** uszkodzonego utworu, nie przeskakiwać do następnego i nie restartować go w nieskończoność. Nie wybierać zastępczo WEB ani innego źródła.

**Wyjątki:** naturalny EOF sprawnego pliku nadal uruchamia kolejną pozycję według `DLNA-004`, gdy sesja ma intencję PLAY. Nie uznawać krótkiego underflow/prawidłowego buforowania za trwałe uszkodzenie pliku bez sprawdzenia postępu. Fizyczna utrata NAS podlega `DLNA-003` i NAS-A: brak auto-PLAY po powrocie serwera, a po nowym PLAY wybrany plik zaczyna od początku. **OTWARTE — `Q-DLNA-ERROR-CLASSIFICATION`:** dokładne timeouty, rozróżnienie przejściowego problemu sieci od definitywnie uszkodzonego pliku, nazwa komunikatu i rozpoznawanie przyczyny; wynik świadomego PLAY jest ustalony przez P23-A, z zachowaniem `DLNA-033` dla REPEAT_ONE. Nie implementować automatycznego skip/retry tylko dlatego, że tryb jest „bez końca”. Całkiem pusty katalog podlega `DLNA-028`.

**Trwałość:** stan błędu, identyfikator pliku, numer indeksu i generacja transportu wyłącznie **RAM**; bez nadpisywania trwałego serwera `DLNA-001` i trybu `DLNA-009`, bez automatycznych zapisów błędu do NVS/Flash. Po restarcie obowiązuje brak auto-PLAY.

**Testy akceptacyjne:**

- **T-DLNA-012-A:** katalog `[A,B,C]` → A kończy się prawidłowo, B jest uszkodzony → błąd B, brak odtwarzania C bez decyzji użytkownika.
  - **T-DLNA-012-B:** `REPEAT_ONE`, plik A uszkodzony → dokładnie jedna zakończona niepowodzeniem próba sesji, bez gorącej pętli ponawiania A.
  - **T-DLNA-012-C:** `SHUFFLE_FOLDER_REPEAT`, wybrany plik niedostępny → brak losowania następnego po błędzie, dopóki użytkownik nie zadecyduje.
  - **T-DLNA-012-D:** użytkownik świadomie wybiera poprawny plik C po błędzie B → C rozpoczyna odtwarzanie zgodnie z `DLNA-002/005`; nie wznawia starego B.
  - **T-DLNA-012-E:** po błędzie B pojawia się spóźniony EOF z A lub callback B → nie uruchamia następnego utworu, nie kasuje prawidłowego błędu nowszej sesji.
  - **T-DLNA-012-F:** awaria NAS w trakcie sesji → błąd/stan niedostępności i pozostanie na DLNA; powrót serwera bez nowego PLAY nie uruchamia dźwięku (`DLNA-003`).
  - **T-DLNA-012-G:** niemożność pobrania zasobu nie powoduje nieograniczonego ruchu HTTP ani restartów CORE, a błędy są widoczne na PLAYER/WWW.
  - **T-DLNA-012-H:** błąd pliku nie zapisuje do NVS/Flash i nie zmienia zapamiętanego serwera ani trybu; po reboocie nadal brak auto-PLAY.
  - **T-DLNA-012-I:** DLNA A gra z potwierdzonymi metadanymi → końcowy błąd pliku bez STOP → status błędu i osobny wybór A pozostają, a artist/title/codec/bitrate/sample rate są puste na PLAYER i WWW; spóźnione zdarzenia A nie przywracają pól.
  - **T-DLNA-012-J:** wybrany w shuffle plik B nie rozpoczyna audio z powodu błędu pliku lub NAS → jeden widoczny stan błędu, B nie jest zaliczony jako odtworzony, brak auto-skip/retry i brak audio po samym powrocie NAS; dopiero świadome działanie użytkownika może rozpocząć nową próbę.
  - **T-DLNA-012-K:** po błędzie pliku B w `REPEAT_FOLDER` świadome PLAY ponawia dokładnie B od początku; brak automatycznego startu C i brak równoległego transportu.
  - **T-DLNA-012-L:** ponowna próba B po świadomym PLAY także kończy się błędem → widoczny komunikat, wybrany nadal B, brak automatycznego retry, pominięcia do C i fałszywego PLAY.
  - **T-DLNA-012-M:** w SHUFFLE po nieudanym starcie B świadome PLAY ponawia B od początku; dopiero skuteczny start zalicza B do obiegu, a kolejny błąd nie zalicza go ani nie uruchamia automatycznego NEXT.
  - **T-DLNA-012-N:** po błędzie B spóźnione callbacki i sam powrót NAS nie uruchamiają audio; świadome PLAY w `REPEAT_ONE` respektuje pojedynczą próbę `DLNA-033`, a błąd odświeżenia granicy obiegu nadal stosuje `DLNA-029`.

#### DLNA-013 — NEXT/PREV w REPEAT_ONE wybiera nowy utwór do zapętlenia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, istnieje wybrany katalog K, trwa PLAY utworu B, a aktywny tryb to `REPEAT_ONE`; pozycje w K są znane w kolejności dostarczonej przez serwer (`DLNA-007`). Użytkownik świadomie wybiera NEXT albo PREV.

**Zachowanie:** NEXT wybiera **następny**, a PREV **poprzedni** utwór z katalogu według kolejności serwera. Na ostatnim pliku kompletnej listy NEXT wybiera pierwszy, a na pierwszym PREV wybiera ostatni. Zatrzymuje poprzednią sesję i natychmiast odtwarza wskazany plik. Tryb pozostaje `REPEAT_ONE`, dlatego po naturalnym EOF **nowy wybrany utwór** jest powtarzany bez końca do STOP, zmiany trybu/źródła lub błędu. Polecenia nie dodają kolejki i nie tworzą drugiego aktywnego toru.

**Wyjątki:** na niepełnej liście `DLNA-040` zabrania zawijania poza wiarygodnie odczytany zakres; naturalny EOF wybranego pliku nadal powtarza ten sam plik według `DLNA-041`. Nawigacja podczas STOP/PAUSE przy wybranym pliku podlega `DLNA-016/017`; brak wyboru podlega regule „Wybierz utwór” (`DLNA-002`). Katalog jednoelementowy nie może generować podwójnego audio ani gorącej pętli. Jeśli sąsiedni plik jest uszkodzony/niedostępny, obowiązuje `DLNA-012`: błąd i oczekiwanie, bez automatycznego pominięcia. Zdarzenia starej sesji nie mogą wznowić B po świadomym uruchomieniu C.

**Trwałość:** aktywny tryb utrwalany jest wyłącznie przy rzeczywistej zmianie trybu (`DLNA-009`); wybrany utwór, indeks, bieżące pętle i transport w **RAM**. NEXT/PREV nie wywołują zapisu do Flash/NVS. Po boot/standby nie ma autoplay (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-DLNA-013-A:** katalog serwera `[A,B,C]`, `REPEAT_ONE`, gra B → NEXT → tylko C gra, bez dodatkowego PLAY.
  - **T-DLNA-013-B:** po `T-DLNA-013-A` naturalny EOF C → C odtwarzany ponownie, bez powrotu do B.
  - **T-DLNA-013-C:** katalog `[A,B,C]`, gra B → PREV → A od razu gra, a po EOF zapętla się A.
  - **T-DLNA-013-D:** kolejność serwera `[C,A,B]` → NEXT z C uruchamia A; żadne samodzielne sortowanie katalogu.
  - **T-DLNA-013-E:** podczas NEXT z B na C spóźniony EOF/metadane z B nie restartują B, nie zatrzymują C i nie nadpisują bieżącego PLAYER.
  - **T-DLNA-013-F:** uszkodzony C po NEXT z B → `DLNA-012`, błąd i oczekiwanie; nie powtarzać B ani nie wybierać kolejnego pliku samoczynnie.
  - **T-DLNA-013-G:** NEXT/PREV wykonane z WWW oraz dostępnych adapterów lokalnych prowadzą do identycznego stanu `SourceId`, wybranego pliku i `REPEAT_ONE`; brak zapisu NVS od samej nawigacji.
  - **T-DLNA-013-H:** STOP po przejściu na C kończy pętlę; po reboocie nie ma samoczynnego wznowienia.
  - **T-DLNA-013-I:** kompletna lista `[A,B,C]`, gra C w `REPEAT_ONE` → NEXT uruchamia A od początku, a naturalny EOF powtarza A; tryb pozostaje `REPEAT_ONE`.
  - **T-DLNA-013-J:** kompletna lista `[A,B,C]`, gra A w `REPEAT_ONE` → PREV uruchamia C od początku, a naturalny EOF powtarza C; bez przejścia do innego katalogu.

#### DLNA-014 — NEXT w shuffle wykorzystuje istniejący losowy obieg

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, aktywny PLAY w `SHUFFLE_FOLDER_REPEAT`, istnieje bieżący obieg/permutacja katalogu K zaplanowana zgodnie z `DLNA-008`.

**Zachowanie:** NEXT przechodzi do następnego **jeszcze niewykorzystanego w aktualnym obiegu** utworu w tej samej losowej kolejności i natychmiast rozpoczyna jego odtwarzanie. NEXT nie losuje na nowo katalogu i nie wybiera wcześniej odtworzonego pliku jako „nowego”. Po wyczerpaniu wszystkich elementów przez normalny przebieg pętli rozpoczyna się następny losowy obieg (`DLNA-008`); nie kończymy odtwarzania tylko dlatego, że bieżący obieg dobiegł końca.

**Wyjątki:** ręcznie pominięty **po prawidłowym starcie** utwór liczy się jako wykorzystany (`DLNA-021`), a NEXT po PREV podąża po odwiedzonej historii (`DLNA-019`). Na granicy obiegów obowiązuje P10-A: nowy pierwszy utwór różni się od ostatniego poprzedniego, jeśli w nowym obiegu są co najmniej dwa. Wiarygodnie usunięte pliki pominąć bez resetu bieżącego obiegu (P11-A, `DLNA-024`); błędu startu pliku nie wolno tak klasyfikować bez potwierdzenia usunięcia. Nie wprowadzać duplikatów przez automatyczny wybór; świadome PREV stanowi wyjątek `DLNA-015`. Uszkodzony plik przerywa automatyczne przejścia (`DLNA-012`), a plik niewystartowany nie liczy się jako wykorzystany (P12-A). STOP, standby, boot i awaria NAS nie uruchamiają audio (`DLNA-003`, `SRC-006`, `PWR-001`).

**Trwałość:** aktualna permutacja/indeksy i historia odtwarzania **tylko RAM** (w zakresie rozsądnego budżetu; limity dużych katalogów `Q-DLNA-SHUFFLE-HUGE` pozostają otwarte). W Flash/NVS pozostaje tylko wybrany tryb (`DLNA-009`), zapisywany po zmianie preferencji, nigdy po NEXT.

**Testy akceptacyjne:**

- **T-DLNA-014-A:** ustalona dla testu kolejność `[C,A,D,B]` → C gra, NEXT → A, NEXT → D; po każdym użyciu NEXT nie przeprowadzamy ponownego losowania.
  - **T-DLNA-014-B:** w danym obiegu automatyczny wybór kolejnego pliku nie może wrócić do wcześniej wykorzystanego utworu tylko dlatego, że NEXT został naciśnięty kilka razy.
  - **T-DLNA-014-C:** przy pełnym obiegu katalogu czteroelementowego odtworzone są cztery różne elementy przed rozpoczęciem nowego losowania, zgodnie z `DLNA-008`.
  - **T-DLNA-014-D:** wybrano świadomie plik D podczas gry A → nie pozostają dwa aktywne audio/transporty; reguła świadomej zmiany pliku `DLNA-005` nadal obowiązuje.
  - **T-DLNA-014-E:** uszkodzony plik wybrany przez NEXT → widoczny błąd, bez auto-skip do kolejnego i bez zapętlenia żądań.
  - **T-DLNA-014-F:** STOP podczas losowego obiegu anuluje oczekujące przejścia, a późniejszy callback EOF nie uruchamia nowego pliku.
  - **T-DLNA-014-G:** wiele NEXT na dużym katalogu nie wywołuje zapisów NVS/Flash ani buforowania samych plików muzycznych; przeglądanie nie blokuje sterowania CORE.
  - **T-DLNA-014-H:** dla katalogu jednoelementowego NEXT nie tworzy dwóch równoległych strumieni ani nie pozostawia osieroconych zasobów; dokładna semantyka nawigacji przy jednym elemencie do weryfikacji.
  - **T-DLNA-014-I:** NEXT wykorzystuje ostatni utwór starego obiegu i rozpoczyna nowy przy co najmniej dwóch dostępnych plikach → pierwszy nowego obiegu jest inny; PREV na jego pierwszej pozycji nie wraca do starej historii (`DLNA-027`).

#### DLNA-015 — PREV w shuffle cofa po rzeczywistej historii odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, aktywny PLAY w `SHUFFLE_FOLDER_REPEAT`, w RAM istnieje historia odtwarzanych elementów bieżącego losowego obiegu.

**Zachowanie:** PREV świadomie wraca do **rzeczywiście poprzednio odtwarzanego utworu** w historii shuffle i uruchamia go natychmiast, nie zmieniając trybu ani nie generując nowej permutacji. Historia obejmuje kolejność odtwarzania, a nie kolejność zwykłego katalogu. Świadome cofnięcie do wcześniejszego utworu **jest wyjątkiem użytkownika** od zakazu *automatycznego* powtarzania tego samego utworu przed końcem obiegu (`DLNA-008`); nie należy interpretować go jako nowego losowania.

**Wyjątki:** PREV bez wcześniejszego elementu jest no-op (`DLNA-020`), NEXT po PREV idzie po odwiedzonej historii (`DLNA-019`), a historia jest ograniczona do bieżącego obiegu (`DLNA-027`). Po wiarygodnym potwierdzeniu usunięcia pozycji historycznej pominąć ją i korzystać z nadal istniejącej historii bieżącego obiegu (P11-A); jeśli wcześniejszej istniejącej pozycji już nie ma, PREV jest no-op. Nie wymyślać przejścia do innego utworu. PREV przy STOP/PAUSE i istniejącym wyborze podlega `DLNA-016/017`; granice historii bieżącego obiegu podlegają `DLNA-027`. Jeśli utwór z historii jest tylko niedostępny/uszkodzony bez potwierdzenia usunięcia, `DLNA-012`: błąd i oczekiwanie, nie automatyczny skip.

**Trwałość:** historia utworów i indeks cofania w RAM, nie w Flash/NVS. Preferencja shuffle zgodnie z `DLNA-009` zachowywana trwale tylko po jej zmianie. Restart/standby nie wznawia odtwarzania ani historii jako automatycznego PLAY.

**Testy akceptacyjne:**

- **T-DLNA-015-A:** kolejność rzeczywistego odtwarzania C → A → D; podczas D PREV → A gra natychmiast.
  - **T-DLNA-015-B:** serwer zwraca katalog `[A,B,C,D]`, shuffle historia C → A → D; PREV podczas D → A, a nie C wynikające z kolejności katalogowej.
  - **T-DLNA-015-C:** PREV w shuffle nie generuje nowej losowej kolejności; po powrocie do A istniejąca historia zostaje zachowana dla dalszych rozstrzygnięć.
  - **T-DLNA-015-D:** świadomy PREV → ponownie grał wcześniej odwiedzony A; nie traktować tego jako naruszenia `DLNA-008`, które dotyczy samoczynnego wyboru pliku.
  - **T-DLNA-015-E:** wielokrotne zdarzenia PREV nie powodują równoległych streamów ani przejęcia PLAYER przez spóźnione zdarzenia D.
  - **T-DLNA-015-F:** utwór A z historii jest niedostępny → błąd zgodnie z `DLNA-012`, bez automatycznego wyboru następnego.
  - **T-DLNA-015-G:** historia po PREV nie jest zapisywana w NVS/Flash; zmiana trybu odtwarzania zachowuje jedynie trwałą preferencję.
  - **T-DLNA-015-H:** PREV z WWW i lokalnych przycisków (jeżeli capability je udostępnia) powoduje ten sam wynik w CORE i ten sam stan w PLAYER/WWW.
  - **T-DLNA-015-I:** historia shuffle C→A→D, po wiarygodnym potwierdzeniu usunięcia A PREV z D wybiera nadal istniejący C; przy tylko D w historii PREV jest no-op, bez restartu audio ani nowego obiegu.

#### DLNA-016 — NEXT/PREV w STOP tylko zmienia wybór pliku

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, istnieje wybrany katalog K i aktualnie wskazany plik B, transport ma potwierdzony stan **STOP**; użytkownik wysyła NEXT albo PREV z obsługiwanego adaptera.

**Zachowanie:** NEXT/PREV zmienia **zaznaczony plik** zgodnie z odpowiednią kolejnością danego trybu, ale **nie wydaje PLAY**, nie otwiera transportu audio, nie inicjalizuje dekodera i pozostawia stan STOP. W `REPEAT_FOLDER` i `REPEAT_ONE` stosować kolejność plików podaną przez serwer (`DLNA-007`), a w shuffle istniejącą, wiarygodną kolejność bieżącego obiegu. Na krańcach kompletnej, wiarygodnej listy w danym trybie zawijać: NEXT z ostatniego wybiera pierwszy, PREV z pierwszego ostatni. Zapisany tryb nie zmienia się. W `REPEAT_ONE` wybór sąsiedniego pliku nie może niejawnie uruchomić pętli. Napis identyfikujący **wybrany plik** może się zmienić, lecz pola metadanych i parametrów bieżącego audio pozostają puste po STOP (`DLNA-011`).

**Wyjątki / OTWARTE:** bez wybranego pliku NEXT/PREV nie wybierają ani nie odtwarzają materiału i pokazują „Wybierz utwór” (`DLNA-002`). Przy wybranym pliku, lecz niedostępnym serwerze lub utraconej permutacji shuffle, odtworzenie kolejności i odtwarzalnych pozycji wymaga doprecyzowania (`Q-DLNA-NAV-STOP-SHUFFLE`); nie wolno zgadywać nieznanego sąsiada. Na niepełnej liście obowiązuje brak zawijania z `DLNA-040`. Nie utożsamiać wyboru przez NEXT/PREV w STOP ze **świadomym otwarciem konkretnego pliku w bibliotece**, które według `DLNA-002` **uruchamia odtwarzanie**. Nie ma autostartu po powrocie serwera (`DLNA-003`). Stary callback nie może przywrócić PLAY.

**Trwałość:** zaznaczony indeks i stan STOP — **RAM**; NEXT/PREV nie zapisuje Flash/NVS. Tryb odtwarzania jest trwale zachowany wyłącznie zgodnie z `DLNA-009`; po restarcie i standby nie ma autoplay.

**Testy akceptacyjne:**

- **T-DLNA-016-A:** serwer zwraca `[A,B,C]`, `REPEAT_FOLDER`, wybrane B i STOP → NEXT → wybrane C, nadal STOP, bez dźwięku.
  - **T-DLNA-016-B:** te same warunki → PREV → wybrane A, nadal STOP, bez uruchomienia HTTP/audio.
  - **T-DLNA-016-C:** katalog `[A,B,C,D]`, wybrane A i STOP → NEXT wybiera B, ponownie NEXT wybiera C, bez PLAY i bez dostępu do plików audio.
  - **T-DLNA-016-D:** katalog `[A,B,C,D]`, wybrane D i STOP → PREV wybiera C, ponownie PREV wybiera B, bez PLAY.
  - **T-DLNA-016-E:** `REPEAT_ONE`, B wybrane i STOP → NEXT wybiera C, ale nie uruchamia C ani nie restartuje B.
  - **T-DLNA-016-F:** po NEXT na STOP pola wykonawca/tytuł/kodek/bitrate/sample rate odtwarzanego utworu są puste; ewentualny opis *wybranego* pliku jest oddzielony od metadanych PLAY.
  - **T-DLNA-016-G:** WWW i lokalne adaptery dają identyczny wynik STOP i wyboru, bez zapisów NVS/Flash per nawigacja.
  - **T-DLNA-016-H:** spóźniony EOF/metadane poprzedniego pliku po NEXT na STOP nie uruchamiają odtwarzania.
  - **T-DLNA-016-I:** kompletna lista `[A,B,C]`, C wybrane w STOP → NEXT wybiera A, pozostaje STOP, bez otwarcia transportu i bez zmiany trybu; w shuffle identyczna reguła dotyczy ostatniego elementu pełnej wiarygodnej permutacji.
  - **T-DLNA-016-J:** kompletna lista `[A,B,C]`, A wybrane w STOP → PREV wybiera C, pozostaje STOP, bez otwarcia transportu i bez zmiany trybu; w shuffle identyczna reguła dotyczy pierwszego elementu pełnej wiarygodnej permutacji.

#### DLNA-017 — NEXT/PREV w PAUSE wybiera inny utwór i natychmiast go odtwarza

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`; utwór B prawidłowo znajduje się w potwierdzonym stanie **PAUSE** (w rozumieniu `DLNA-011`), a użytkownik wysyła NEXT albo PREV.

**Zachowanie:** wybrać sąsiedni utwór według **aktywnego trybu** i jego wcześniej zatwierdzonej semantyki (`DLNA-010` dla katalogu, `DLNA-013` dla repeat-one, `DLNA-014/015` dla shuffle); zakończyć/zabezpieczyć poprzedni transport B, a wskazany utwór C uruchomić **od początku jako nowy PLAY**, bez dodatkowego naciśnięcia. Wyjść z PAUSE dopiero wtedy, kiedy właściwy transport C potwierdzi rozpoczęcie odtwarzania; podczas łączenia/buforowania pokazać faktyczny stan, nie fikcyjne PLAY. Nie zmieniać `SourceId` ani wybranego trybu pętli.

**Wyjątki:** jeżeli transport nie wspiera PAUSE, stan pozostaje PLAY z informacją „PAUSE niedostępne” (`DLNA-037`); ta reguła dotyczy tylko potwierdzonego PAUSE. Granice `REPEAT_ONE` zawijają kompletną listę (`DLNA-013`), ale nie niepełną (`DLNA-040`); PREV bez historii, NEXT po PREV i pusty katalog podlegają `DLNA-020/019/028`. Jeśli wybrany C jest uszkodzony/niedostępny, obowiązuje `DLNA-012`: błąd i oczekiwanie bez automatycznego skip/retry. Po utracie NAS obowiązuje `DLNA-003`.

**Trwałość:** bieżący stan PAUSE/PLAY, wybrany indeks, pozycja B i generacje strumieni — **RAM**, bez zapisów NVS/Flash per zdarzenie; tylko zmiana trybu może uruchomić zapis wg `DLNA-009`.

**Testy akceptacyjne:**

- **T-DLNA-017-A:** `REPEAT_FOLDER`, B gra → PAUSE w 02:15 → NEXT → nowy C startuje od początku bez osobnego PLAY.
  - **T-DLNA-017-B:** B gra → PAUSE → PREV → natychmiast odtwórz A, bez wznowienia B z 02:15.
  - **T-DLNA-017-C:** `REPEAT_ONE`, B w PAUSE → NEXT → C gra i pozostaje powtarzanym utworem po EOF; przy PAUSE C na końcu kompletnej listy NEXT uruchamia A, którego naturalny EOF powtarza A.
  - **T-DLNA-017-D:** `SHUFFLE_FOLDER_REPEAT`, bieżąca historia `[C,A,D]`, D w PAUSE → PREV → A od razu gra zgodnie z historią, bez losowania nowej permutacji.
  - **T-DLNA-017-E:** podczas przenoszenia z PAUSE B do C spóźniony callback B nie restartuje B i nie nadpisuje metadanych C.
  - **T-DLNA-017-F:** PAUSE B → NEXT na plik niedostępny C → wyświetl błąd, nie pomijaj C automatycznie, nie wracaj na B.
  - **T-DLNA-017-G:** w trakcie nowego CONNECTING/BUFFERING nie pokazuj fikcyjnego PLAY zanim C rzeczywiście zacznie grać; po starcie publikuj PLAY i nowy materiał.
  - **T-DLNA-017-H:** komendy WWW, 3×SW, enkoder (jeśli obsługiwane) mają wspólną semantykę CORE; brak dodatkowych zapisów do NVS.

#### DLNA-018 — Zmiana trybu odtwarzania nie przerywa bieżącego utworu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, plik B **rzeczywiście gra**, a użytkownik podczas PLAY przełącza `REPEAT_FOLDER`, `REPEAT_ONE` lub `SHUFFLE_FOLDER_REPEAT` na inny wspierany tryb.

**Zachowanie:** od razu aktualizujemy **wybraną preferencję trybu** (widoczną w modelu/WWW/PLAYER tam, gdzie jest odpowiednia kontrolka), ale **nie zatrzymujemy, nie przewijamy, nie restartujemy i nie przerywamy audio B**. Nowy tryb decyduje o **następnym automatycznym przejściu po naturalnym EOF B**. Przykład: B gra w `REPEAT_FOLDER` → wybierz `REPEAT_ONE` → B gra nadal → po EOF ponownie gra B. Zmiana trybu nie zmienia ręcznie wybranego źródła, pliku ani intencji PLAY.

**Wyjątki / OTWARTE:** kiedy podczas B wybierzesz `SHUFFLE_FOLDER_REPEAT`, pozostają **`Q-DLNA-MODE-CHANGE-SHUFFLE-SEED` — OTWARTE** szczegóły tego, jak zainicjalizować losową kolejność przy bieżącym B, tak by nie naruszyć `DLNA-008` (bez automatycznych powtórek w jednym obiegu). Wymaganie ustala **brak restartu B i moment działania nowej polityki**, nie ustala wyjściowego indeksu następnego losowanego utworu. Poza PLAY nowy tryb staje się aktywną i trwałą preferencją zgodnie z `DLNA-009`, bez automatycznego PLAY: STOP nadal stosuje `DLNA-016`, PAUSE zachowuje materiał i pozycję według `DLNA-011`, a późniejsze NEXT/PREV stosują aktywny tryb (`DLNA-017`). Zmiana trybu w błędzie nie zastępuje nowej świadomej akcji wymaganej przez `DLNA-012`. Wcześniejsze tryby pętli nadal obowiązują.

**Trwałość:** **nowy tryb zapisujemy trwale wyłącznie w chwili jego rzeczywistej zmiany** (`DLNA-009`), bez zapisywania postępu B, pozycji, kolejki lub indeksów przy EOF. Zmiana na ten sam tryb nie wykonuje żadnego zapisu.

**Testy akceptacyjne:**

- **T-DLNA-018-A:** B gra w `REPEAT_FOLDER`, zmiana na `REPEAT_ONE` → nie ma przerwy ani restartu B; EOF B rozpoczyna ponownie B.
  - **T-DLNA-018-B:** B gra w `REPEAT_ONE`, zmiana na `REPEAT_FOLDER` → B bez przerwy; EOF uruchamia następny wg kolejności serwera.
  - **T-DLNA-018-C:** B gra w `REPEAT_FOLDER`, wybór `SHUFFLE_FOLDER_REPEAT` → nie ma restartu ani przerwy B, po EOF stosowany tryb shuffle; konkretna sekwencja losowania pozostaje `Q-DLNA-MODE-CHANGE-SHUFFLE-SEED`.
  - **T-DLNA-018-D:** zmiana trybu nie powoduje utraty pozycji i błędnego przełączenia źródła, nie tworzy drugiego dekodera i nie pozostawia podwójnego audio.
  - **T-DLNA-018-E:** ustawienie nowego trybu wykonuje **jeden trwały zapis zmiany preferencji**, a utrzymujący się PLAY/EOF i zwykła nawigacja nie generują zapisów per plik.
  - **T-DLNA-018-F:** wybór tego samego trybu nie powoduje restartu B ani nowego zapisu Flash/NVS.
  - **T-DLNA-018-G:** źródło / WWW / ekran pokazują jednolitą nową preferencję trybu bez restartu audio, we wszystkich obsługiwanych profilach.
  - **T-DLNA-018-H:** STOP/standby/awaria NAS przed EOF B przerywają automatyczne przejście na kolejny plik mimo zmiany trybu; brak niejawnego PLAY (`DLNA-003/011`, `SRC-006`, `PWR-001`).
  - **T-DLNA-018-I:** zmiana trybu w STOP, PAUSE lub po błędzie aktualizuje jedną trwałą preferencję, lecz nie uruchamia audio; wybór pliku i pozycja w PAUSE pozostają do późniejszej jawnej akcji, a NEXT/PREV stosują nowy aktywny tryb zgodnie z `DLNA-016/017`.

#### DLNA-019 — NEXT po PREV przechodzi naprzód po już odwiedzonej historii

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, `SHUFFLE_FOLDER_REPEAT`, poprawna bieżąca losowa kolejność i historia faktycznie odwiedzonych utworów; podczas aktywnego PLAY użytkownik cofnął się przez PREV do wcześniejszej pozycji, a następnie wydaje NEXT.

**Zachowanie:** NEXT przesuwa kursor **o jedną pozycję naprzód w istniejącej historii**, odtwarza wskazany już wcześniej utwór od początku (jako świadoma nawigacja), nie losuje nowej permutacji i nie przechodzi od razu do jeszcze nieodtworzonego elementu. Przykład: losowa kolejność `C → A → D → B`, aktualnie gra D; PREV → gra A; NEXT → gra D. Podczas dalszego NEXT, dopóki istnieje następna pozycja historii, podążamy nią; dopiero na końcu odwiedzonej historii stosujemy `DLNA-014` do kolejnego niewykorzystanego elementu aktualnego obiegu.

**Wyjątki:** ręczne odwiedzanie historycznego utworu nie oznacza nowego automatycznego losowania ani restartu całego katalogu; `DLNA-008` zabrania powtórzeń **automatycznych** w obiegu, nie jawnych powrotów PREV/NEXT po historii. Wiarygodnie potwierdzone usunięcie pozycji historycznej pomija ją przy nawigacji po nadal istniejącej historii (P11-A); wybrany historyczny plik tylko niedostępny/uszkodzony bez potwierdzenia usunięcia → `DLNA-012`: błąd i czekanie, bez automatycznego przeskoku. Brak podwójnego audio i ochrona przed spóźnionymi callbackami poprzedniej sesji. Historia nie przechodzi przez granicę poprzedniego obiegu (`DLNA-027`).

**Trwałość:** kursor historii, indeks permutacji i odwiedzone pozycje wyłącznie w **RAM** bieżącej sesji. Bez zapisu do Flash/NVS przy PREV/NEXT. Preferowany tryb shuffle jest trwały jedynie na podstawie `DLNA-009`; restart nie przywraca automatycznie muzyki (`SRC-006`).

**Testy akceptacyjne:**

- **T-DLNA-019-A:** kontrolowana permutacja `[C,A,D,B]`: C → A → D; z D naciśnij PREV → A, potem NEXT → D, oba przejścia natychmiast odtwarzają właściwy utwór.
  - **T-DLNA-019-B:** po dwóch PREV w historii `[C,A,D]` z D do C, kolejne NEXT prowadzą C → A → D; nie pojawia się B przed dojściem do końca historii.
  - **T-DLNA-019-C:** powrót NEXT na D nie zmienia istniejącej permutacji ani nie generuje nowej; B pozostaje następnym niewykorzystanym po osiągnięciu końca historii.
  - **T-DLNA-019-D:** po przejściu przez istniejącą historię do D kolejne NEXT → B, zgodnie z `DLNA-014`, bez ponownego odtwarzania już wykorzystanego utworu przez automat.
  - **T-DLNA-019-E:** źródło/historyczny utwór niedostępny podczas NEXT → błąd i czekanie, bez automatycznego skip (`DLNA-012`).
  - **T-DLNA-019-F:** szybkie PREV/NEXT nie tworzą dwóch dekoderów/transportów i nie pozwalają spóźnionym metadanym A nadpisać D.
  - **T-DLNA-019-G:** identyczne polecenie NEXT wysłane przez WWW oraz dostępne adaptery lokalne daje zgodny kursor i PLAY; brak zapisów NVS od nawigacji.
  - **T-DLNA-019-H:** po reboocie nie startuje automatycznie historia ani bieżący materiał mimo trwałego wyboru trybu shuffle.
  - **T-DLNA-019-I:** po PREV w historii shuffle usunięto i wiarygodnie potwierdzono brak jednej dalszej pozycji historycznej → NEXT przechodzi do następnej nadal istniejącej pozycji tej samej historii, bez nowej permutacji; sama niedostępność bez potwierdzenia nadal daje `DLNA-012`.

#### DLNA-020 — PREV bez wcześniejszego elementu historii jest operacją bez działania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA w shuffle; pierwszy odtwarzany element bieżącej historii, dla którego **rzeczywiście nie istnieje wcześniejsza pozycja**; użytkownik naciska PREV podczas PLAY.

**Zachowanie:** zachować aktualny utwór, pozycję, dźwięk i stan PLAY. Nie zmieniać kursora, nie wykonywać nowego losowania, nie powtarzać żądania HTTP/seek i nie restartować dekodera ani wyświetlania danych.

**Wyjątki:** dotyczy braku rzeczywistej poprzedniej pozycji, a nie arbitralnego limitu przewijania. Historia jest ograniczona do bieżącego obiegu (`DLNA-027`); na jego pierwszej pozycji PREV jest no-op. Przy STOP/PAUSE obowiązuje także `DLNA-016/017`, bez domyślania nowych wyjątków. Błędy lub STOP nie mogą zostać anulowane przez sam PREV.

**Trwałość:** brak zmian ustawień. Historia i kursor w RAM; brak zapisów do Flash/NVS.

**Testy akceptacyjne:**

- **T-DLNA-020-A:** pierwszy wylosowany C gra, brak wcześniejszej pozycji → PREV niczego nie zmienia, C gra dalej bez przerwy.
  - **T-DLNA-020-B:** po PREV bez historii nie zmienia się czas odtwarzania ani identyfikator i generacja strumienia C.
  - **T-DLNA-020-C:** wielokrotne PREV na początku historii nie tworzą nowych requestów, permutacji ani sesji audio.
  - **T-DLNA-020-D:** NEXT po bezskutecznym PREV prowadzi do kolejnego nieodtworzonego elementu istniejącej permutacji (nie wraca do początku).
  - **T-DLNA-020-E:** brak historycznej pozycji nie powoduje komunikatu błędu ani nie zmienia poprawnie grającego materiału na STOP.
  - **T-DLNA-020-F:** WWW, enkoder, SW (dla dostępnych capabilities) respektują identyczne zachowanie PREV bez restartu ani zapisów Flash/NVS.
  - **T-DLNA-020-G:** brak automatycznego odtwarzania po boot/standby; rozstrzygnięcie tego przypadku nie jest zgodą na autoplay.

#### DLNA-021 — Utwór ręcznie pominięty przez NEXT liczy się jako wykorzystany w shuffle

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`, tryb `SHUFFLE_FOLDER_REPEAT`; utwór A został faktycznie uruchomiony, ale użytkownik naciska NEXT przed jego naturalnym EOF (np. po 5 s odtwarzania).

**Zachowanie:** A jest traktowany jako **wykorzystana pozycja bieżącego losowego obiegu**, nawet jeśli nie został dosłuchany do końca. NEXT przechodzi do następnego dotąd niewykorzystanego elementu z istniejącej permutacji (`DLNA-014`), chyba że użytkownik cofnął się w historii i obowiązuje `DLNA-019`. A nie może automatycznie pojawić się ponownie w tym samym obiegu. Świadome PREV/NEXT po historii (`DLNA-015/019`) może ponownie odtworzyć A bez naruszania tej zasady.

**Wyjątki:** samo buforowanie, nieskuteczne rozpoczęcie odtwarzania lub uszkodzony plik nie są równoznaczne ze świadomym pominięciem **już uruchomionego** A; niewystartowany plik pozostaje niewykorzystany w obiegu, `DLNA-012` kończy sekwencję błędem i wymaga świadomej akcji, bez auto-skip/retry (P12-A). Świadomy wybór pliku z **innego** katalogu odtwarzania rozpoczyna nowy obieg P21-A/`DLNA-042`. Wybór **innego pliku w tym samym katalogu** zachowuje wykorzystane pozycje i historię obiegu (P22-A); po skutecznym starcie plik jest wykorzystany, a po nieudanym starcie pozostaje niewykorzystany (P12-A). Ręczny powrót do już wykorzystanego utworu nie upoważnia do jego automatycznego powtórzenia w tym obiegu. Zmiana samej zawartości katalogu zachowuje obieg dla nadal istniejących plików. Powtarzanie katalogu bez końca i nowa permutacja po zamknięciu pełnego obiegu pozostają `DLNA-004-C/008`.

**Trwałość:** wykorzystane pozycje/kursor obiegu w RAM. Zmiana licznika nie zapisuje NVS/Flash; po reboocie brak auto-PLAY, preferencja trybu odtwarzania pozostaje trwała na mocy `DLNA-009`.

**Testy akceptacyjne:**

- **T-DLNA-021-A:** shuffle `[A,C,B]`, A gra 5 s → NEXT → C; po C automatycznie B; A nie zostaje wybrany automatycznie przed ukończeniem obiegu.
  - **T-DLNA-021-B:** A gra 1 s → NEXT → C; A również uznany za wykorzystany — brak progu minimalnego czasu wysłuchania.
  - **T-DLNA-021-C:** A odtwarzany przez 95% długości → NEXT; nadal pojedyncza pozycja wykorzystana, bez powrotu A w tym obiegu.
  - **T-DLNA-021-D:** A świadomie pominięty → PREV z C → A; ręczny powrót do A jest dopuszczalny, ale nie powoduje automatycznego dodania A jako nowego niewykorzystanego elementu.
  - **T-DLNA-021-E:** po A NEXT C, PREV A, NEXT C, kolejny NEXT → B; wykorzystywane pozycje i historia pozostają spójne i nie generują drugiego losowania.
  - **T-DLNA-021-F:** A nie uruchomił się z powodu błędu → `DLNA-012` stopuje sekwencję; nie przechodzimy samoczynnie do C, a A nie zostaje automatycznie oznaczony jako świadomie pominięty.
  - **T-DLNA-021-G:** STOP/standby przerywa sekwencję, nie powstaje zaległe PLAY wskutek historii albo timera shuffle.
  - **T-DLNA-021-L:** ręczne potwierdzenie B w tym samym katalogu po wykorzystaniu A zachowuje historię i obieg; B zostaje wykorzystany wyłącznie po skutecznym starcie, a następne automatyczne wybory omijają A i B.
  - **T-DLNA-021-H:** NEXT w shuffle oraz aktualizacje użytych pozycji nie wywołują zapisów NVS/Flash ani buforowania plików audio; brak OOM i poprawna odpowiedź CORE.
  - **T-DLNA-021-I:** WWW i adaptery fizyczne mają ten sam efekt NEXT, stan wybranego pliku i licznik wykorzystanych pozycji.
  - **T-DLNA-021-J:** B zostaje wybrany przez shuffle, lecz nie rozpoczyna audio z powodu błędu startu → licznik wykorzystanych pozycji i historia odtworzeń nie obejmują B; błąd czeka na świadomą akcję, bez automatycznego NEXT lub retry.
  - **T-DLNA-021-K:** A rozpoczął odtwarzanie i został ręcznie pominięty, B wybrany potem nie wystartował → A pozostaje wykorzystany, B pozostaje niewykorzystany, a późny callback A nie dopisuje B do historii ani nie uruchamia C.

#### DLNA-022 — Cały katalog przez stronicowanie i doczytywanie, bez całej listy w RAM

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** serwer DLNA udostępnia duży katalog (np. 5000 utworów); użytkownik przegląda go w menu, PLAYER lub WWW poprzez wspólny model danych. Serwer może wspierać częściowe wyniki `Browse` (`StartingIndex`, `RequestedCount`, `TotalMatches`) albo inne równoważne mechanizmy stronicowania.

**Zachowanie:** udostępnić nawigację po **całym** katalogu w jego kolejności serwerowej, pobierając i przetrzymując tylko niezbędną stronę/okno oraz lekkie indeksy. Kolejne strony doczytywać na żądanie; nie tworzyć w RAM tablicy z pełnymi nazwami, adresami URL, metadanymi ani zawartością wszystkich plików. Odtwarzanie wybranego pliku z dowolnej strony używa tej samej logiki `DLNA-002/005`. Samo przesunięcie listy nie uruchamia kolejnych utworów. Zapytania sieciowe oraz rendering nie mogą blokować obsługi POWER/STOP ani tasków audio.

**Wyjątki i bezpieczeństwo:** brak paginacji, nieprawidłowe `TotalMatches`, powtarzające się strony, duplikaty lub zmienna kolejność wyników **nie upoważniają do cichego ucięcia listy, zgubienia/zdublowania utworów ani nieograniczonej alokacji pamięci**. Trzeba zwrócić czytelny błąd/stan częściowych danych lub bezpieczne ograniczenie zdolności przeglądania, a nie deklarować, że cały katalog został odczytany. **OTWARTE — `Q-DLNA-PAGINATION-TECH`:** rozmiar strony, deduplikacja, niespójny snapshot serwera, protokół bez rzeczywistej paginacji oraz maksymalna liczba lekkich indeksów i timeoutów. Te szczegóły muszą być wybrane na podstawie pomiarów sprzętowych. Nie nadawać arbitralnie limitu np. 100/500/1000 elementów jako zatwierdzonego limitu funkcjonalnego.

**Trwałość:** strony, cache, kursor i przejściowe wyniki `Browse` — **RAM**, wymieniane/zwalniane w miarę potrzeb. Nie zapisujemy stron ani listy tysięcy utworów do Flash/NVS. Trwałość preferencji serwera/trybu pozostaje określona odpowiednio przez `DLNA-001/009`.

**Testy akceptacyjne:**

- **T-DLNA-022-A:** na NAS katalog z co najmniej 5000 utworów: możliwe przeglądanie pierwszych, środkowych i końcowych elementów przez kolejne strony bez milczącego obcięcia listy.
  - **T-DLNA-022-B:** podczas przewijania i powrotu między stronami kolejność odtwarzalnych plików jest kolejnością odpowiedzi serwera (`DLNA-007`), bez sortowania w CORE.
  - **T-DLNA-022-C:** monitor RAM/heap podczas pełnego przeglądania wykazuje **ograniczony bufor stron**, bez alokacji pełnych metadanych 5000 plików; urządzenie pozostaje responsywne.
  - **T-DLNA-022-D:** wybranie utworu z końcowej strony rozpoczyna tylko ten utwór, a samo doczytywanie stron nie powoduje PLAY.
  - **T-DLNA-022-E:** pod dużym obciążeniem biblioteki STOP, POWER i zmiana źródła działają i anulują przestarzałe odpowiedzi sieciowe, bez zawieszenia tasków.
  - **T-DLNA-022-F:** brak paginacji lub celowo niespójne odpowiedzi serwera: brak OOM/wycieku, brak nieprawdziwej deklaracji pełnej listy; błąd/ograniczenie jest jawne.
  - **T-DLNA-022-G:** przejście katalogów i doczytywanie stron nie generuje zapisu do NVS/Flash ani nie modyfikuje zapisanych preferencji.
  - **T-DLNA-022-H:** weryfikacja na każdym profilu z DLNA (`DIN0/M0/L0` zgodnie z rzeczywistymi capabilities) nie zakłada takiej samej ilości RAM i nie powoduje regresji CORE.

#### DLNA-023 — Shuffle gwarantowane albo bezpieczna odmowa, bez cichej zmiany trybu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik świadomie wybiera lub już ma ustawiony `SHUFFLE_FOLDER_REPEAT`, a liczba pozycji w aktualnym katalogu może przekroczyć bezpieczny budżet pamięci wymagany do gwarancji `DLNA-008/014/015/019/020/021`.

**Zachowanie:** zastosować algorytm pamięciooszczędny, np. indeksowanie identyfikatorów/pozycji zamiast kopiowania URL-i i pełnych metadanych. **Przed rozpoczęciem sesji losowej** upewnić się, że nie będą powtarzane pozycje w tym samym obiegu oraz że historia NEXT/PREV będzie zgodna z zatwierdzonymi regułami. Jeżeli nie da się tego gwarantować przy dostępnej pamięci i spójnych danych serwera, **zgłosić ograniczenie, nie uruchamiać losowania i nie przełączać trybu automatycznie** na `REPEAT_FOLDER`, nie zgłaszać pozornego PLAY. Nie wywoływać nieskończonych prób alokacji ani ciągłego restartowania odtwarzania.

**Wyjątki:** przy działającej sesji, gdy dalsze zachowanie nie może być zagwarantowane (np. utrata spójnego indeksu), zamiast cichego przejścia w zwykłą kolejność zakończyć bezpiecznie operację z komunikatem/stanem wymagającym działania użytkownika. Nie używać algorytmu dopuszczającego losowe powtórzenia jako „oszczędnego fallbacku”, gdyż narusza `DLNA-008`. **OTWARTE — `Q-DLNA-SHUFFLE-BUDGET`:** limity RAM, maksymalna liczba utworów, budżet historii między obiegami i techniczne metody zewnętrznego indeksowania/czasu. Nie wolno obiecywać liczby bez benchmarku. W chwili zmiany trybu podczas trwającego PLAY obowiązuje `DLNA-018`: nie przerywać bieżącego utworu tylko z powodu wybrania trybu; jeśli przygotowanie shuffle po jego EOF nie powiedzie się, zgłosić ograniczenie bez ukrytego fallbacku.

**Trwałość:** preferowany tryb nadal jest zapisany **tylko przy rzeczywistej zmianie** (`DLNA-009`), nawet jeśli jego wykonanie jest aktualnie niedostępne. Permutacja/indeksy, bity odwiedzin, kursor i historia — **RAM**, bez trwałego zapisu na każdy utwór.

**Testy akceptacyjne:**

- **T-DLNA-023-A:** dla katalogu mieszczącego się w budżecie shuffle każdy utwór występuje jeden raz w obiegu, następnie nowa kolejność, z poprawną historią PREV/NEXT.
  - **T-DLNA-023-B:** wymuszony niewystarczający RAM/budżet przed startem shuffle → jawny komunikat, brak uruchomienia losowego audio i brak awarii MCU.
  - **T-DLNA-023-C:** odmowa shuffle nie przestawia trybu na `REPEAT_FOLDER`, nie modyfikuje zapisanej preferencji i nie wywołuje automatycznego PLAY.
  - **T-DLNA-023-D:** pełny katalog z tysiącami tytułów nie wymaga przechowywania wszystkich URL/tytułów w RAM tylko po to, aby przygotować permutację.
  - **T-DLNA-023-E:** utrata spójnego indeksu w trakcie sesji → kontrolowana reakcja bez auto-fallback, auto-skip ani zapętlenia ponowień.
  - **T-DLNA-023-F:** po świadomym wyborze mniejszego katalogu, przy wystarczających zasobach, shuffle znowu można uruchomić normalnie.
  - **T-DLNA-023-G:** zmiana trybu podczas grania (`DLNA-018`) nie powoduje restartu bieżącego utworu; niemożliwa inicjalizacja po EOF nie uruchamia fałszywego shuffle.
  - **T-DLNA-023-H:** wielokrotne wejście/wyjście z dużego katalogu nie wycieka RAM i nie generuje cyklicznych zapisów Flash/NVS.

#### DLNA-024 — Zmiany biblioteki NAS w bieżącym i następnym obiegu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wybrany katalog ma aktywną sesję PLAY w `REPEAT_FOLDER` lub `SHUFFLE_FOLDER_REPEAT`, a NAS dodaje, usuwa lub przestawia utwory podczas bieżącego obiegu.

**Zachowanie:** w `REPEAT_FOLDER` bieżący obieg korzysta ze spójnej logicznej listy/kolejności z chwili jego rozpoczęcia; nową listę i kolejność serwera stosuje po odświeżeniu na granicy następnego pełnego obiegu (`DLNA-007`). W `SHUFFLE_FOLDER_REPEAT` zachować bieżący obieg, wykorzystane pozycje i historię dla nadal istniejących plików. Pliki dodane do katalogu dopuścić dopiero od następnego obiegu; pliki wiarygodnie potwierdzone jako usunięte pominąć w bieżącym obiegu, bez uznawania ich za odtworzone. Sama zmiana zawartości katalogu nie uruchamia nowego obiegu ani ponownego losowania, także gdy po usunięciu brak pozycji pozwalającej kontynuować; nie uruchamiać wtedy samoczynnie audio z nowo dodanych plików. Na normalnej granicy obiegu odświeżyć katalog, przygotować poprawną permutację (`DLNA-008/023`) i zastosować P10-A. W trakcie bieżącego utworu nie restartować audio jedynie w celu aktualizacji listy.

**Wyjątki:** w shuffle wolno pominąć plik jako usunięty tylko przy wiarygodnym potwierdzeniu jego braku; niespójny lub częściowy `Browse` nie wystarcza (`DLNA-025/030`). Jeżeli plik jest tylko nieosiągalny albo jego odtwarzanie nie wystartowało bez takiego potwierdzenia, działa `DLNA-012` i P12-A: błąd, brak automatycznego skip/retry, bez zaliczenia jako odtworzony. W `REPEAT_FOLDER` nieosiągalny plik nadal podlega `DLNA-012`. Nie zakładać, że serwer gwarantuje transakcyjny snapshot. W razie niestabilnych wyników `Browse` lub niemożności odświeżenia na granicy obiegu nie stosować częściowo odświeżonej listy jako kompletnej ani nie rozpoczynać niekontrolowanego autoplay; `DLNA-026/029` określają zatrzymanie i świadome ponowienie, a **OTWARTE — `Q-DLNA-REFRESH-FAILURE`** dotyczy pozostałych szczegółów technicznych. Świadomy wybór innego katalogu odtwarzania rozpoczyna nowy obieg SHUFFLE (P21-A, `DLNA-042`); samo przeglądanie innego katalogu nie zmienia bieżącego obiegu (`DLNA-032`). Dla `REPEAT_ONE` brak następnego *obiegu katalogu*: samo dodanie lub usunięcie innych plików nie zmienia wybranego utworu (`DLNA-004-A/041`), a niedostępność tego utworu kończy próbę błędem bez auto-skip/retry (`DLNA-012/033`). Wykrywanie zmian i wiarygodność identyfikatora pozostają zadaniem technicznym `Q-DLNA-REPEATONE-CATALOG-EDIT`.

**Trwałość:** per-obiegowy snapshot/index, generacja przeglądania i losowa permutacja — **RAM**; przy rozpoczęciu nowego obiegu stare dane są wymieniane/zwalniane. Żadne zmiany NAS nie nadpisują zapamiętanego trybu (`DLNA-009`) ani preferowanego serwera (`DLNA-001`), brak zapisów listy do Flash/NVS.

**Testy akceptacyjne:**

- **T-DLNA-024-A:** katalog `[A,B,C]` w `REPEAT_FOLDER`; w trakcie B dodano D → końcówka bieżącego obiegu to C, a D pojawia się dopiero w następnym obiegu.
  - **T-DLNA-024-B:** katalog `[A,B,C]` w pętli; serwer zmienia kolejność → do końca obiegu utrzymana stara kolejność, następny obieg przyjmuje nową kolejność serwera.
  - **T-DLNA-024-C:** w shuffle dodano nowy plik w trakcie obiegu → nie zaburza bieżącej permutacji ani licznika „wykorzystanych”; następny obieg obejmuje nowy plik raz.
  - **T-DLNA-024-D:** plik oczekujący w bieżącym obiegu jest tylko nieosiągalny, bez wiarygodnego potwierdzenia usunięcia → nieudana próba odtworzenia kończy się błędem `DLNA-012`, bez auto-skip i bez zaliczenia w shuffle.
  - **T-DLNA-024-E:** odświeżenie na granicy obiegu nie zrywa bieżącego poprawnego audio, nie uruchamia dwóch dekoderów i nie zgłasza zduplikowanych PLAY.
  - **T-DLNA-024-F:** niespójne paginowane wyniki przy odświeżaniu → bez OOM, bez deklarowania niekompletnej listy jako kompletnej i bez automatycznego obejścia trybu.
  - **T-DLNA-024-G:** przy STOP/standby/restart w trakcie aktualizacji biblioteki nie następuje opóźnione auto-PLAY ani samoczynny powrót źródła.
  - **T-DLNA-024-H:** po wielokrotnym dodaniu/usunięciu plików cache starego obiegu jest zwalniany, a zmiana zawartości NAS nie powoduje zapisów NVS/Flash.
  - **T-DLNA-024-I:** podczas shuffle `[A,B,C]` po uruchomieniu A dodano D → pozostałe B/C są odtwarzane według istniejącego obiegu, D nie pojawia się w nim; po naturalnym końcu obiegu nowa kompletna lista zawiera D dokładnie raz.
  - **T-DLNA-024-J:** podczas shuffle po wykorzystaniu A wiarygodnie potwierdzono usunięcie jeszcze niewykorzystanego B → B jest pominięty, pozostały istniejący C zachowuje miejsce w bieżącym obiegu i nie rozpoczyna się automatycznie nowy cykl z powodu usunięcia.
  - **T-DLNA-024-K:** podczas shuffle potwierdzono usunięcie utworu już wykorzystanego → historia/kursor nadal istniejących utworów pozostają spójne, usunięty plik nie zostaje automatycznie odtworzony ponownie, bez resetu pozostałej części obiegu.
  - **T-DLNA-024-L:** częściowy lub sprzeczny wynik `Browse` tylko sugeruje usunięcie pliku → brak automatycznego pominięcia; nieudany start pliku daje błąd `DLNA-012`, plik nie jest zaliczony jako odtworzony i nie ma auto-retry.
  - **T-DLNA-024-M:** modyfikacja zawartości katalogu podczas shuffle nie restartuje już grającego audio, nie tworzy drugiego transportu, nie resetuje stanu wykorzystania i nie wywołuje nowego obiegu bez naturalnego domknięcia bieżącego.
  - **T-DLNA-024-N:** po wiarygodnym usunięciu wszystkich pozostałych pozycji bieżącego obiegu shuffle, przy nowo dodanym pliku D, sama zmiana zawartości nie uruchamia D ani nowego obiegu; stan nie udaje zakończenia pełnego odtwarzania i nie tworzy pustej gorącej pętli.

#### DLNA-025 — Bezpieczna próba alternatywnego przeglądania, jawne ograniczenie bez kompletnej listy

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA` lub dostępne przeglądanie biblioteki DLNA; wybrany serwer zwraca niespójne/niekompletne strony, ignoruje `StartingIndex`/`RequestedCount`, niepoprawnie raportuje `TotalMatches` albo nie wspiera bezpiecznego stronicowania przy dużym katalogu.

**Zachowanie:** spróbować **ograniczonego pamięciowo** alternatywnego pobierania fragmentów/listy tylko wtedy, gdy odpowiedzi serwera umożliwiają wykazanie poprawności, kompletności i stabilnej kolejności. Wariant awaryjny nie może buforować w RAM wszystkich 5000 pełnych rekordów, URL-i i metadanych. Jeżeli nie da się bezpiecznie udostępnić całego katalogu, pokazać stan **„Nie można wyświetlić całego katalogu” / ograniczenie przeglądania**, nie deklarować listy częściowej jako kompletnej. Nie zmieniać źródła, nie wybierać za użytkownika innego serwera ani nie uruchamiać muzyki na skutek samej próby przeglądania.

**Wyjątki:** nie obsługiwać nieskończonego `Browse`, nie zapętlać identycznych stron, nie dublować pozycji i nie uruchamiać automatycznie odtwarzania z niedowierzonych indeksów. Dostępny i już poprawnie odtwarzany materiał nie powinien być przerywany samym błędem dodatkowego przeglądania, o ile nie jest potrzebny jego transportowi. Zatrzymanie/powrót użytkownika anuluje oczekujące pobieranie; spóźniona odpowiedź nie nadpisuje nowszego folderu. **OTWARTE — `Q-DLNA-PAGINATION-FALLBACK-TECH`:** dokładny alternatywny mechanizm, liczba elementów w oknie, liczba prób i próg czasu — do weryfikacji możliwości NAS i budżetu RAM per profil. Nie obiecywać kompletności, gdy jej nie można potwierdzić.

**Trwałość:** strony, retry, kursor, stan ostrzeżenia i tymczasowe indeksy — tylko **RAM**; bez zapisów pobranych katalogów do Flash/NVS. Ustawienia serwera/trybu pozostają według `DLNA-001/009`.

**Testy akceptacyjne:**

- **T-DLNA-025-A:** serwer z poprawną paginacją pokazuje początek, środek i koniec dużego katalogu (`DLNA-022`) bez zmiany zachowania.
  - **T-DLNA-025-B:** serwer ignoruje indeks stron i zawsze zwraca pierwsze N pozycji → brak nieskończonego pobierania, duplikacji i fałszywego stanu „całość wczytana”.
  - **T-DLNA-025-C:** serwer zwraca niestabilne `TotalMatches`/duplikaty → bezpieczne przerwanie pełnej enumeracji lub jawne ograniczenie; nie powstaje niepoprawna kolejność shuffle.
  - **T-DLNA-025-D:** alternatywne małe porcje dają jednoznaczną, kompletną listę → przeglądanie i wybór odtwarzalnych plików działają bez buforowania całych metadanych.
  - **T-DLNA-025-E:** alternatywne małe porcje nie potrafią udowodnić kompletności → komunikat ograniczenia, bez udawania pełnej listy i bez automatycznego PLAY.
  - **T-DLNA-025-F:** podczas próby przeglądania działa STOP, POWER i zmiana źródła; stare odpowiedzi nie aktualizują nowszego widoku.
  - **T-DLNA-025-G:** śledzenie heap/PSRAM na obsługiwanych profilach nie pokazuje nieograniczonego przyrostu RAM, OOM, watchdog ani zapisów Flash/NVS przy browse.
  - **T-DLNA-025-H:** katalog z błędem browse nie przerywa już prawidłowo grającego materiału, jeśli jego transport nadal działa.

#### DLNA-026 — Nieudane odświeżenie na granicy obiegu kończy automatyczną pętlę

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** kończy się pełny obieg `REPEAT_FOLDER` lub `SHUFFLE_FOLDER_REPEAT`; VoxOne musi odświeżyć katalog przed kolejnym obiegiem (`DLNA-024`), lecz NAS nie odpowiada albo odpowiedź jest niekompletna, błędna lub niespójna.

**Zachowanie:** nie rozpoczynać następnego obiegu na niewiarygodnej, częściowo odświeżonej lub starej liście. Zatrzymać **automatyczną kontynuację**, pozostawić `SourceId=DLNA`, wyświetlić stan błędu odświeżenia biblioteki, zwolnić operacje i czekać na **nowe świadome działanie użytkownika**. Nie przełączać źródła na WEB, nie uruchamiać samodzielnych retry/pętli ani nie zmieniać wybranego trybu odtwarzania.

**Wyjątki:** błąd odświeżenia **nie oznacza błędu wcześniej poprawnie zakończonego utworu**. Wybór nowego katalogu lub ponowne PLAY przez użytkownika jest osobną, jawną operacją; ręczne PLAY przy jednoznacznym katalogu uruchamia jedną kontrolowaną próbę odświeżenia według `DLNA-029`, a wybór innego katalogu stosuje `DLNA-042`/P21-A. Zwykła chwilowa zwłoka transmisji w czasie dopuszczonego timeoutu nie stanowi jeszcze błędu; dokładne progi do pomiarów. `DLNA-003` nadal wymaga nowego PLAY po utracie NAS podczas odtwarzania; `DLNA-012` zabrania automatycznego przeskakiwania nieosiągalnego utworu. Zmiana trybu podczas grania (`DLNA-018`) nie powoduje restartu już grającego pliku.

**Trwałość:** status błędu, wskaźnik końca obiegu, czas timeoutu i lista z poprzedniego obiegu — **RAM**; nie wykonujemy zapisu katalogu ani błędu do NVS/Flash. Trwały tryb (`DLNA-009`) i serwer (`DLNA-001`) bez zmian; restart nie odtwarza muzyki (`SRC-006`).

**Testy akceptacyjne:**

- **T-DLNA-026-A:** po ostatnim utworze katalogu NAS nie odpowiada na odświeżenie → brak startu pierwszego utworu nowego obiegu, `SourceId=DLNA`, wyraźny błąd.
  - **T-DLNA-026-B:** NAS zwraca tylko część nowej listy → odmowa rozpoczęcia następnego obiegu; brak użycia mieszanki starych i nowych wpisów.
  - **T-DLNA-026-C:** serwer powraca online bez interwencji → VoxOne nie uruchamia pętli ani auto-retry.
  - **T-DLNA-026-D:** błąd odświeżenia w `SHUFFLE_FOLDER_REPEAT` → nie generować losowej permutacji z niekompletnych danych, nie przełączać automatycznie trybu na `REPEAT_FOLDER`.
  - **T-DLNA-026-E:** po błędzie STOP, POWER i świadoma zmiana źródła działają bez deadlocków, nie ma aktywnego równoległego dekodera.
  - **T-DLNA-026-F:** błąd nie zmienia trwałego trybu DLNA ani wyboru serwera; brak zbędnych zapisów Flash/NVS.
  - **T-DLNA-026-G:** stara, ostatnio poprawna lista nie uruchamia sama kolejnego obiegu po porażce odświeżenia.
  - **T-DLNA-026-H:** po jawnym PLAY/wyborze katalogu można podjąć nową kontrolowaną próbę, bez automatycznej akcji z poprzedniej sesji (dokładny UX obsługi błędu nadal OTWARTY).

#### DLNA-027 — Historia PREV ograniczona do bieżącego obiegu shuffle

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SHUFFLE_FOLDER_REPEAT`, bieżący pełny losowy obieg i ewentualne przejście na następną losową permutację po zakończeniu bieżącego obiegu.

**Zachowanie:** funkcje PREV/NEXT historii (`DLNA-015/019/020`) odnoszą się wyłącznie do **aktualnego obiegu losowania**. Po zatwierdzonym początku nowego obiegu zwolnić referencje/kursor historii poprzedniego obiegu i rozpocząć nową historię. PREV na pierwszej pozycji nowego obiegu **nic nie robi** i nie restartuje utworu; nie cofa do poprzedniego obiegu. NEXT po wcześniejszym PREV nadal porusza się po istniejącej historii w ramach bieżącego obiegu; potem kontynuuje niewykorzystane pozycje. `DLNA-008` dalej zabrania automatycznego powtarzania pozycji wewnątrz jednego obiegu, lecz jawny PREV może odtworzyć znany utwór.

**Wyjątki:** nie wolno zwolnić historii przed skutecznym, spójnym utworzeniem nowego obiegu; jeśli odświeżenie NAS zawiedzie, obowiązuje `DLNA-026` i brak startu kolejnego obiegu. Jeżeli brakuje RAM na reprezentację wymaganej historii/permutacji aktualnego obiegu, `DLNA-023`: jawny błąd zamiast ograniczania historii po cichu i naruszania gwarancji. Świadomy wybór innego katalogu odtwarzania rozpoczyna nowy obieg i nową historię (P21-A, `DLNA-042`); samo przeglądanie innego katalogu nie zmienia bieżącej historii (`DLNA-032`).

**Trwałość:** historia/kursor/indeksy wykorzystania **tylko RAM**, zachowane przy zwykłym opuszczeniu DLNA w niedokończonym obiegu, bez zapisu po każdym NEXT/PREV i bez przenoszenia historii między restartami (P21-A). Trwały jest wyłącznie tryb odtwarzania (`DLNA-009`) i wybór serwera (`DLNA-001`).

**Testy akceptacyjne:**

- **T-DLNA-027-A:** pierwszy obieg shuffle C→A→D, na D PREV→A i NEXT→D; historia zachowana w bieżącym obiegu.
  - **T-DLNA-027-B:** drugi obieg rozpoczyna się od B, PREV na B nie cofa do ostatniego utworu obiegu pierwszego; B gra dalej bez restartu.
  - **T-DLNA-027-C:** po rozpoczęciu drugiego obiegu pamięć i liczba referencji nie rośnie o historię pierwszego; brak wycieku pomiędzy wieloma obiegami.
  - **T-DLNA-027-D:** manualny PREV w aktualnym obiegu może zagrać znany utwór bez niepożądanego przetasowania i bez złamania `DLNA-008`.
  - **T-DLNA-027-E:** po PREV w bieżącym obiegu, NEXT odwiedza dalszą istniejącą historię zamiast nowego losowania (`DLNA-019`).
  - **T-DLNA-027-F:** nieudane odświeżenie na końcu obiegu zatrzymuje automatykę; nie powstaje półnowy obieg i nie ma cofania do starej historii (`DLNA-026`).
  - **T-DLNA-027-G:** po restarcie nie ma historii RAM ani auto-PLAY, zachowany jest tylko ustawiony tryb.
  - **T-DLNA-027-H:** próba prowadząca do OOM kończy się bezpiecznym ograniczeniem (`DLNA-023`), bez cichego obcinania historii nowego obiegu.
  - **T-DLNA-027-I:** historia C→A→D, zwykłe opuszczenie DLNA i powrót w tej samej sesji → PREV/NEXT nadal korzystają z historii bieżącego obiegu, bez cofnięcia do wcześniejszego obiegu i bez nowego losowania.
  - **T-DLNA-027-J:** świadomy wybór innego katalogu odtwarzania podczas niedokończonego obiegu tworzy nową historię tego katalogu; PREV na jej pierwszej pozycji nie wraca do historii starego katalogu.

#### DLNA-028 — Pusty katalog: brak plików audio, bez automatycznego odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** poprawnie otwarty katalog DLNA; wyszukiwanie/przeglądanie zakończone wiarygodnym wynikiem z **zerową liczbą odtwarzalnych plików**. Katalog może zawierać podkatalogi lub pliki nieobsługiwane, lecz nie dostarcza odtwarzalnych pozycji muzycznych.

**Zachowanie:** pozostawić bieżący katalog w nawigacji, pokazać komunikat **„Brak plików audio”**; nie wybierać w ukryty sposób innego katalogu/serwera, nie wywoływać PLAY ani kolejnego utworu. PLAY bez wybranego odtwarzalnego pliku z pustego katalogu nie uruchamia audio. Nie uruchamiać pustej pętli `REPEAT_FOLDER` ani `SHUFFLE_FOLDER_REPEAT` i nie tworzyć pustej permutacji shuffle jako aktywnej sesji.

**Wyjątki:** **nie mylić pustego, kompletnego wyniku** z błędem stronicowania lub tylko częściową listą (`DLNA-025/030`); w takim przypadku nie wolno ogłaszać „Brak plików audio” jako faktu bez wiarygodnego dowodu. Sama nawigacja do pustego katalogu podczas odtwarzania innego materiału nie jest zatwierdzonym poleceniem STOP; sama nawigacja, także do pustego katalogu, nie steruje już grającym audio (`DLNA-032`). Można wrócić ręcznie do katalogu nadrzędnego; bez automatycznego cofania.

**Trwałość:** widok katalogu, wynik przeglądania, komunikat i brak odtwarzania — tylko RAM; bez zapisów do Flash/NVS. Dotychczasowy wybór serwera (`DLNA-001`) i tryb odtwarzania (`DLNA-009`) nie zmieniają się. Restart nie uruchamia audio (`SRC-006`).

**Testy akceptacyjne:**

- **T-DLNA-028-A:** wejście do rzeczywiście pustego katalogu → komunikat „Brak plików audio”, katalog nadal otwarty.
  - **T-DLNA-028-B:** pusty katalog z samymi podfolderami → brak plików audio, bez automatycznego cofnięcia lub PLAY.
  - **T-DLNA-028-C:** pusty katalog zawierający wyłącznie nieodtwarzalne pliki → brak audio i poprawny komunikat.
  - **T-DLNA-028-D:** PLAY bez odtwarzalnego wyboru w pustym katalogu nie rozpoczyna transportu ani nie wybiera losowego serwera/plików.
  - **T-DLNA-028-E:** tryb `REPEAT_FOLDER` z pustym katalogiem nie wykonuje pętli o zerowym czasie i nie blokuje CORE.
  - **T-DLNA-028-F:** `SHUFFLE_FOLDER_REPEAT` z pustym katalogiem nie uruchamia odtwarzania ani nie oznacza fikcyjnie pomyślnego losowania.
  - **T-DLNA-028-G:** niekompletna/błędna odpowiedź Browse nie jest błędnie interpretowana jako wiarygodnie pusty katalog; odpowiedni stan błędu/ograniczenia.
  - **T-DLNA-028-H:** widok pustego katalogu nie zapisuje NVS/Flash ani nie zmienia zapisanego serwera, trybu i polityki startowej; brak autoplay po restarcie.

#### DLNA-029 — Ręczne PLAY po błędzie odświeżenia: nowy pełny obieg po skutecznym odświeżeniu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA; automatyczna pętla katalogu została zatrzymana z błędem odświeżenia na granicy obiegu (`DLNA-026`); użytkownik/świadomy adapter wysyła **nowe PLAY**, a wybrany katalog i serwer są jednoznaczne.

**Zachowanie:** PLAY rozpoczyna **jedną kontrolowaną próbę odświeżenia katalogu**. Po potwierdzeniu kompletnej, poprawnej i odtwarzalnej listy rozpoczyna **nowy obieg** zgodnie z zachowanym trybem: w `REPEAT_FOLDER` od początku kolejności zwróconej przez serwer (`DLNA-007`), w `SHUFFLE_FOLDER_REPEAT` z nową poprawną permutacją bez powtórzeń (`DLNA-008/023`) i bez bezpośredniego powtórzenia ostatniego utworu poprzedniego obiegu, jeśli nowa lista ma co najmniej dwa utwory (P10-A). Nie kontynuować na starym cache, nie wznawiać samoczynnie bez PLAY. Start z nowej listy nie jest powrotem do przerwanego strumienia z połowy utworu.

**Wyjątki:** ponowne odświeżenie nadal nie działa, katalog jest niepełny, pusty lub nie starcza zasobów do shuffle → bez startu nowego obiegu; czytelny błąd/ograniczenie wg `DLNA-025/028/030/023`, pozostanie na DLNA i oczekiwanie na kolejny świadomy wybór/PLAY, bez zapętlonego retry. Jeśli STOP/zmiana źródła/standby nastąpią podczas odświeżania, nie uruchomić zaległego PLAY. `REPEAT_ONE` nie wymaga odświeżenia katalogu dla powtórzenia tego samego poprawnego pliku (`DLNA-041`); po błędzie pliku działa pojedyncza świadoma próba `DLNA-033`, bez automatycznej pętli retry. Gdy nie ma wybranego pliku/katalogu, nie uruchamiać audio i pokazać „Wybierz utwór” (`DLNA-002`).

**Trwałość:** próba odświeżenia, status błędu, lista/indeksy i nowy obieg tylko RAM. Nie zapisywać odświeżonej listy, liczników PLAY ani błędów do Flash/NVS. Trwałe ustawienia serwera/trybu pozostają bez zmian (`DLNA-001/009`).

**Testy akceptacyjne:**

- **T-DLNA-029-A:** na końcu obiegu błąd refresh → brak kolejnego utworu, stan błędu (`DLNA-026`).
  - **T-DLNA-029-B:** NAS znów odpowiada, ale brak nowego PLAY → nadal brak audio.
  - **T-DLNA-029-C:** po błędzie jawne PLAY → jedna nowa próba odświeżenia i dopiero po jej sukcesie start nowego obiegu `REPEAT_FOLDER` od pierwszej pozycji kolejności NAS.
  - **T-DLNA-029-D:** po błędzie jawne PLAY przy `SHUFFLE_FOLDER_REPEAT` → kompletne odświeżenie, bezpieczna nowa permutacja i start nowego obiegu, bez duplikatów wewnątrz.
  - **T-DLNA-029-E:** ponowny błąd odświeżenia → nie ma startu, auto-retry ani automatycznego odtwarzania ze starej listy.
  - **T-DLNA-029-F:** odświeżenie zwraca pusty katalog lub tylko niepełną listę → nie rozpoczyna obiegu; komunikat zgodny z `DLNA-028/030`.
  - **T-DLNA-029-G:** STOP/standby/wybór innego źródła podczas oczekiwania na refresh blokuje spóźniony callback uruchamiający audio.
  - **T-DLNA-029-H:** ręczne PLAY i ponowne odświeżenie nie zapisują preferencji NVS/Flash i nie resetują całego MCU ani działających adapterów.
  - **T-DLNA-029-I:** po błędzie odświeżenia na granicy shuffle świadome PLAY i udane odświeżenie listy co najmniej dwóch utworów rozpoczyna nowy obieg od pliku innego niż ostatni poprzedniego obiegu; brak auto-PLAY przed świadomą akcją.

#### DLNA-030 — Wyświetlanie poprawnej części katalogu z jednoznacznym ostrzeżeniem

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** serwer nie umożliwił potwierdzenia kompletności katalogu mimo bezpiecznej próby małych porcji (`DLNA-025`), ale dostępna jest **zweryfikowana, skończona i jednoznaczna** część pozycji możliwych do pokazania bez przepełniania pamięci.

**Zachowanie:** pokazać wyłącznie poprawnie odczytane pozycje i **wyraźne oznaczenie „Lista niepełna”** (lub równoważny jednoznaczny komunikat dopasowany do zatwierdzonego layoutu). Nie przedstawiać tych pozycji jako całego katalogu, nie udawać poprawnego całkowitego licznika i nie pobierać reszty bez kontroli budżetu RAM. Informacja o niekompletności powinna być dostępna w widoku przeglądania na WWW i stosownych ekranach urządzenia, jeżeli obsługują przeglądanie DLNA.

**Wyjątki:** jeśli nie da się wiarygodnie odczytać nawet części pozycji, pokaż błąd/ograniczenie bez fikcyjnej listy. Wyświetlenie części listy **nie jest dowodem możliwości bezpiecznego pełnego obiegu**: nie uruchamiać automatycznie pętli losowej bez gwarancji `DLNA-008/023`, nie uruchamiać pętli katalogowej na podstawie domniemanej kompletności. Świadomy wybór poprawnego pliku podlega `DLNA-002/031`; powtarzanie jednego poprawnego pliku `DLNA-041`, a NEXT/PREV na wiarygodnym zakresie `DLNA-040`. Błędne/duplikujące się odpowiedzi bez jednoznacznego identyfikatora pozycji nie są „poprawną częścią listy”.

**Trwałość:** aktualny częściowy widok, flaga niekompletności i metadane przeglądania w RAM; nie przechowywać ich automatycznie w Flash/NVS. Trwałe: wybrany serwer i tryb wg wcześniejszych reguł.

**Testy akceptacyjne:**

- **T-DLNA-030-A:** Browse zwraca poprawne pierwsze pozycje, późniejsza strona zawodzi → pozycje pozostają widoczne z „Lista niepełna”.
  - **T-DLNA-030-B:** WWW nie podaje częściowego wyniku jako pełnej listy, nie pokazuje fikcyjnej sumy utworów.
  - **T-DLNA-030-C:** widok DLNA na wyświetlaczu z obsługą biblioteki prezentuje czytelny wskaźnik niekompletności bez przebudowania geometrii PLAYER.
  - **T-DLNA-030-D:** poprawne zweryfikowane wpisy są pokazane, a niepoprawne/duplikaty bez jednoznacznej tożsamości nie pojawiają się jako prawidłowe utwory.
  - **T-DLNA-030-E:** zero wiarygodnych pozycji przy błędzie Browse nie jest przedstawiane jako wiarygodnie pusty katalog; komunikat błędu/ograniczenia zamiast fałszywego „Brak plików audio”.
  - **T-DLNA-030-F:** niepełna lista nie rozpoczyna automatycznie odtwarzania wszystkich plików ani nie udaje poprawnej pełnej permutacji shuffle.
  - **T-DLNA-030-G:** celowe wybranie poprawnie dostępnego pliku z częściowej listy używa normalnej ścieżki `DLNA-002` i nie zmienia aktywnego źródła bez polecenia użytkownika.
  - **T-DLNA-030-H:** wiele prób częściowego Browse nie powoduje nieograniczonego wzrostu pamięci, zapisów do Flash/NVS ani zablokowania wspólnego CORE.

#### DLNA-031 — Ręczny wybór z częściowo odczytanego katalogu, bez automatycznego zapętlania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** przeglądanie biblioteki DLNA zwróciło **wiarygodny, lecz niekompletny** zbiór plików (np. 200 z 1000), a użytkownik wybrał jeden z poprawnie zidentyfikowanych, dostępnych utworów.

**Zachowanie:** zachować ostrzeżenie **„Lista niepełna”** (`DLNA-030`) i umożliwić świadomy wybór poprawnego pliku zgodnie z `DLNA-002`; odtwarzać go jak pojedynczy materiał, z zachowaniem normalnego sterowania transportem. **Nie uruchamiać automatycznej pętli katalogu** (ani `REPEAT_FOLDER`, ani `SHUFFLE_FOLDER_REPEAT`) na podstawie niepełnej listy; nie deklarować, że znane jest całe drzewo katalogu. Zapisany tryb użytkownika pozostaje bez zmian (`DLNA-009`), ale jego funkcja pełnego katalogu nie jest realizowana, dopóki nie uzyskamy kompletnej listy. Nie przełączać trybu samoczynnie i nie usuwać ostrzeżenia.

**Wyjątki:** jeżeli nie ma ani jednego wiarygodnego pliku, brak możliwości ręcznego PLAY; komunikat o ograniczeniu, nie fikcyjne utwory. Pojedynczy plik, który mimo obecności na częściowej liście nie otwiera się, podlega `DLNA-012`, nie auto-skip ani ponowieniom w tle. Świadomy wybór poprawnego pliku w `REPEAT_ONE` pozwala powtarzać ten jeden plik według `DLNA-041`, ale nie cały katalog. NEXT/PREV na wiarygodnie odczytanym zakresie stosują `DLNA-040`, bez zawijania; odzyskanie kompletności wymaga wiarygodnego pełnego katalogu. Nie blokować już grającego materiału tylko dlatego, że sama przeglądarka odkryła niepełność innego katalogu (`DLNA-032`).

**Trwałość:** bieżąca częściowa lista, ostrzeżenie, `isComplete=false`, wybrany plik i bufor stron — **RAM**, bez Flash/NVS. Użytkownikowa preferencja trybu odtwarzania pozostaje trwała zgodnie z `DLNA-009` (zapis tylko po zmianie). Restart nie uruchamia niczego (`SRC-006`).

**Testy akceptacyjne:**

- **T-DLNA-031-A:** serwer zgłasza 1000 elementów, poprawnie dostępnych 200 → widoczne tylko 200 i ostrzeżenie „Lista niepełna”, nigdy fałszywa kompletność.
  - **T-DLNA-031-B:** ręczny wybór poprawnego pliku spośród tych 200 → rozpoczyna audio po jednej świadomej akcji, bez dodatkowego PLAY (`DLNA-002`).
  - **T-DLNA-031-C:** przy niepełnym spisie i wybranym `REPEAT_FOLDER`, EOF ręcznie wybranego pliku nie może automatycznie rozpocząć zapętlonego katalogu.
  - **T-DLNA-031-D:** przy niepełnym spisie i `SHUFFLE_FOLDER_REPEAT` nie uruchamiać losowania opartego na tylko 200 pozycjach; brak fałszywego obiegu.
  - **T-DLNA-031-E:** ograniczenie nie zmienia zapisanej preferencji REPEAT/SHUFFLE ani nie zapisuje do NVS żadnej nowej wartości.
  - **T-DLNA-031-F:** błędny/niedostępny ręcznie wskazany plik → błąd i oczekiwanie zgodnie z `DLNA-012`, bez auto-skip.
  - **T-DLNA-031-G:** kolejny prawidłowy pełny odczyt tego katalogu przywraca możliwość pełnego obiegu tylko dla nowej, wiarygodnie kompletnej listy; bez samoczynnego uruchomienia audio po błędzie.
  - **T-DLNA-031-H:** wszystkie stany niepełnej listy i selekcji pozostają w RAM; restart bez automatycznego PLAY i bez przecieku pamięci.

#### DLNA-032 — Przeglądanie folderów nie steruje już grającym audio

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** DLNA odtwarza utwór A z folderu Rock; użytkownik na dowolnym adapterze otwiera lub przegląda inny folder (np. pusty Jazz), bez polecenia PLAY nowego pliku, STOP lub zmiany źródła.

**Zachowanie:** **nie zmieniać** aktualnie grającego materiału, transportu PLAY, wskaźnika pozycji ani `SourceId`; nawigacja i `Browse` są niezależne od sesji audio. Pusty folder pokazuje „Brak plików audio” w przeglądarce (`DLNA-028`), lecz nie działa jak STOP. Utrzymać rozróżnienie między katalogiem **przeglądanym** i katalogiem będącym **źródłem bieżącego odtwarzania**; kolejny utwór i pętla trwającej sesji podlegają temu drugiemu, o ile nie ma świadomej zmiany sesji.

**Wyjątki:** wybranie konkretnego pliku B świadomie uruchamia B według `DLNA-002/005`; jawne STOP, zmiana źródła, standby lub awaria audio nadal mają własną zatwierdzoną semantykę. W czasie długiego Browse nie wolno blokować audio ani wykonywać kosztownych pełnych odczytów biblioteki w torze odtwarzania. Zachowanie przy świadomym **wyborze katalogu jako nowej kolejki**, nie tylko przejściu do niego, pozostaje **OTWARTE — `Q-DLNA-BROWSE-VS-SELECT-FOLDER`** i wymaga oddzielnej komendy/rozpoznawalnej intencji.

**Trwałość:** historia folderów przeglądarki, bieżący katalog przeglądania i dane bieżącej sesji są w **RAM**; samo przeglądanie nie zapisuje ustawień do Flash/NVS i nie zmienia trwałego wyboru serwera (`DLNA-001`) ani trybu (`DLNA-009`).

**Testy akceptacyjne:**

- **T-DLNA-032-A:** gra A z Rock → otwarcie pustego Jazz → A gra dalej bez restartu, a przeglądarka pokazuje „Brak plików audio”.
  - **T-DLNA-032-B:** podczas A wielokrotnie przeglądać foldery nadrzędne i podrzędne → brak STOP, zmiany `SourceId`, zerowania pozycji A lub przerwania dekodera.
  - **T-DLNA-032-C:** A gra, `Browse` pobiera kolejną stronę lub zwraca timeout → nie przerwać audio A, nie potraktować błędu Browse jak awarii transportu audio.
  - **T-DLNA-032-D:** A gra, wybór konkretnego utworu B → świadomie zatrzymuje A i rozpoczyna B zgodnie z `DLNA-005`.
  - **T-DLNA-032-E:** A gra w `REPEAT_FOLDER`, nawigacja do Jazz → po naturalnym EOF A planowanie kolejnego utworu nadal dotyczy Rock, nie Jazz.
  - **T-DLNA-032-F:** nawigacja do pustego folderu podczas A nie wymazuje metadanych A ani nie zgłasza fałszywego STOP na PLAYER/WWW.
  - **T-DLNA-032-G:** przeglądanie bez akcji odtwarzania nie powoduje zapisów do NVS/Flash ani dodatkowych dekoderów/strumieni audio.
  - **T-DLNA-032-H:** równoległa komenda jawnego STOP kończy A także podczas aktywnego Browse; wyniki i callbacki przeglądarki nie wznawiają dźwięku.

#### DLNA-033 — Jedna próba ręcznego PLAY po błędzie REPEAT ONE, bez skanowania katalogu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA w trybie `REPEAT_ONE`; materiał A uległ błędowi transportu/dekodowania, wcześniejsza sesja jest zatrzymana zgodnie z `DLNA-012`, a użytkownik wydaje **nowe świadome PLAY**.

**Zachowanie:** wykonać **jedną nową próbę uruchomienia A od początku** z zapamiętanego poprawnego identyfikatora/URI (o ile nadal aktualny). Nie odświeżać niepotrzebnie całego katalogu i nie powielać żądań w tle. Jeśli próba rozpocznie poprawne odtwarzanie, zachować wcześniej wybrany tryb `REPEAT_ONE` i jego normalną semantykę; jeśli ponownie wystąpi błąd, pokazać błąd, zwolnić zasoby i czekać na **kolejne** świadome PLAY — nigdy nie uruchamiać gorącej pętli retry.

**Wyjątki:** jeżeli URI stało się nieważne lub serwer nie odpowiada, zgłosić nowy błąd zamiast skanować i wybierać inny plik. Jeśli awaria dotyczy całego NAS, obowiązuje `DLNA-003`: brak samoczynnego wznowienia po jego powrocie. `DLNA-029` reguluje **inny przypadek** — ręczne PLAY po błędzie odświeżenia katalogu na początku obiegu; nie stosować odświeżenia tam, gdzie błędny był jedynie A w `REPEAT_ONE`. Ponowne wybranie pliku z przeglądarki według `DLNA-002` jest osobnym świadomym działaniem. **OTWARTE — `Q-DLNA-RETRY-A-IDENTITY`:** szczegóły weryfikacji ważności identyfikatora przy zmianie biblioteki i format błędu; nie zmienia to limitu **jedna próba na jedno PLAY**.

**Trwałość:** identyfikator A, stan błędu i licznik próby żyją wyłącznie w **RAM**. Wybrany tryb REPEAT_ONE pozostaje trwale zapisany wg `DLNA-009`, bez nowych zapisów podczas prób. Restart/standby nie uruchamiają A (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-DLNA-033-A:** A w REPEAT_ONE → błąd → jedno nowe PLAY → dokładnie jedna próba ponownego uruchomienia A od początku.
  - **T-DLNA-033-B:** podczas tej próby brak pełnego ponownego `Browse`/skanowania katalogu, jeżeli URI A jest znane i nie wykazano konieczności odświeżenia.
  - **T-DLNA-033-C:** ponowione A nadal uszkodzone → błąd, brak automatycznych kolejnych prób po jednym PLAY, stan oczekiwania.
  - **T-DLNA-033-D:** po niepowodzeniu świadome drugie PLAY może wykonać **kolejną pojedynczą** próbę, bez dodatkowych automatycznych prób.
  - **T-DLNA-033-E:** po skutecznym wznowieniu A w REPEAT_ONE naturalny EOF powtarza A zgodnie z wybranym trybem, o ile nie wystąpi nowy błąd.
  - **T-DLNA-033-F:** brak serwera NAS lub nieaktualny URI → zgłoszony błąd, brak automatycznego przełączenia źródła albo wyboru innego pliku.
  - **T-DLNA-033-G:** STOP/standby/zmiana źródła w trakcie ręcznej próby anulują oczekujący transport; spóźniony callback nie wznawia A.
  - **T-DLNA-033-H:** retry nie powoduje zapisów do NVS/Flash, nie zostawia dublowanych streamów ani uszkodzonego stanu RAM.

#### DLNA-034 — Najpierw metadane serwera DLNA, uzupełnienie z tagów pliku

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący, rzeczywiście odtwarzany plik DLNA; serwer dostarcza metadane `artist`/`title` lub ich nie dostarcza; odczyt tagów pliku jest technicznie możliwy.

**Zachowanie:** wiarygodny tytuł i wykonawca podane przez serwer DLNA mają pierwszeństwo. **Każde brakujące pole** można uzupełnić wiarygodnymi tagami aktualnego pliku (np. Vorbis comments FLAC/ID3), bez zastępowania poprawnych pól serwera. Brakujące dane pozostają puste, z wyjątkiem zastępczego tytułu z `DLNA-035`. Prezentacja i transport korzystają ze wspólnego modelu CORE, bez odrębnej implementacji reguł w każdym sterowniku ekranu.

**Wyjątki:** brak obsługiwanych tagów nie jest błędem odtwarzania; nie pobierać całego dużego pliku wyłącznie w celu wyświetlenia tagów. Spóźnione zdarzenia metadanych poprzedniej sesji nie mogą nadpisać bieżącego utworu ani wypełnić pól w STOP/PAUSE (`DLNA-011/036`). **DO WERYFIKACJI — `Q-DLNA-META-EMPTY`:** techniczne rozpoznanie jawnie pustej wartości i jej wiarygodności przed zastosowaniem zatwierdzonego pierwszeństwa metadanych; nie wolno pokazywać starej wartości z innej sesji. **OTWARTE — `Q-DLNA-META-TAG-SUPPORT`:** dokładny zestaw obsługiwanych formatów tagów i limity parsowania; nie uzasadnia to pomijania znanych pól serwera.

**Trwałość:** metadane, ich źródło i znaczniki ważności żyją wyłącznie w **RAM** aktualnej sesji; nie są cyklicznie zapisywane do NVS/Flash. Po restarcie nie uruchamiamy audio (`SRC-006`).

**Testy akceptacyjne:**

- **T-DLNA-034-A:** serwer podaje `artist=X`, `title=Y`, a tagi pliku inne → PLAYER/WWW pokazuje X/Y, bez nadpisania tagami.
  - **T-DLNA-034-B:** serwer podaje tytuł, nie podaje wykonawcy; tag daje wykonawcę → uzupełnić wykonawcę bez zmiany tytułu.
  - **T-DLNA-034-C:** serwer podaje wykonawcę, brak tytułu; plik ma tytuł → uzupełnić tylko tytuł.
  - **T-DLNA-034-D:** serwer nie podaje obu pól, plik posiada oba → odczytać je z bieżącego pliku, jeśli parser obsługuje format.
  - **T-DLNA-034-E:** serwer i plik nie podają danych → zastosować `DLNA-035` wyłącznie do tytułu, bez fikcyjnego wykonawcy.
  - **T-DLNA-034-F:** uszkodzone/niedostępne tagi → odtwarzanie nadal może działać; brak błędu tylko z powodu tagów.
  - **T-DLNA-034-G:** szybkie A→B i spóźniony tag A → nie nadpisać B; brak podwójnego audio i wycieku danych między sesjami.
  - **T-DLNA-034-H:** samo odświeżanie metadanych nie zapisuje Flash/NVS, nie restartuje dekodera ani nie blokuje obsługi STOP/POWER.

#### DLNA-035 — Nazwa pliku bez rozszerzenia jako tytuł zastępczy

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA odtwarza wybrany plik; zarówno serwer DLNA, jak i dostępne tagi pliku nie dostarczyły wiarygodnego **tytułu utworu**.

**Zachowanie:** jako tytuł pokazać **nazwę bieżącego pliku bez rozszerzenia formatu**; na przykład `Pink Floyd - Time.flac` → `Pink Floyd - Time`. Pole wykonawcy pozostaje puste, jeśli nie ma wiarygodnego wykonawcy. Nie dopowiadać wykonawcy przez rozdzielenie nazwy `Artysta - Utwór`, bo właściciel wybrał wariant A, a nie B. Nie używać pełnej ścieżki NAS, URL ani przypadkowej nazwy innego pliku. Zastępczy tytuł musi pochodzić z bieżącego, poprawnie zidentyfikowanego materiału.

**Wyjątki:** jeśli wiarygodny tytuł jest dostępny z DLNA/tagów, zastępcza nazwa pliku nie może go nadpisać. Jeśli brak również bezpiecznej nazwy pliku, pole tytułu pozostaje puste; nie generować sztucznego `N/A` ani myślników. **OTWARTE — `Q-DLNA-FILENAME-NORMALIZATION`:** nietypowe nazwy wielokropkowe, brak rozszerzenia i encodowanie znaków — bez domyślnego usuwania innych części nazwy. W STOP/PAUSE nie pokazywać fallbacku jako *aktualnie odtwarzanego* tytułu (`DLNA-011/036`).

**Trwałość:** fallback jest wyliczany wyłącznie dla aktualnego materiału w RAM, nie zapisuje się do NVS/Flash, nie przetrwa restartu jako aktualny utwór.

**Testy akceptacyjne:**

- **T-DLNA-035-A:** `Pink Floyd - Time.flac` bez metadanych → tytuł `Pink Floyd - Time`, wykonawca pusty.
  - **T-DLNA-035-B:** nazwa `01 - Intro.mp3` bez tagów → pełny stem `01 - Intro`, bez automatycznego rozdzielania artysty.
  - **T-DLNA-035-C:** jeśli serwer poda tytuł, mimo innej nazwy pliku → wyświetlić tytuł serwera, nie stem pliku.
  - **T-DLNA-035-D:** serwer bez tytułu, tag pliku poprawny → użyć tytułu z tagu, nie nazwy pliku.
  - **T-DLNA-035-E:** serwer poda tylko wykonawcę, brak tytułu w tagach → zachować wykonawcę serwera i uzupełnić tytuł samą nazwą pliku.
  - **T-DLNA-035-F:** zmiana pliku A→B czyści poprzedni fallback i pokazuje wyłącznie nazwę bieżącego B, bez przecieków starej ścieżki.
  - **T-DLNA-035-G:** przy niedostępnej nazwie pliku i braku metadanych tytuł pozostaje pusty, bez `—`, `N/A` lub URL.
  - **T-DLNA-035-H:** STOP/PAUSE nie eksponują fallbacku jako granego utworu; brak zapisu nazwy do Flash/NVS podczas pracy.

#### DLNA-036 — Jednolita prezentacja PAUSE z pustymi polami bieżącego audio

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA gra utwór, po czym faktycznie zostaje potwierdzony stan PAUSE; transport obsługuje wstrzymanie.

**Zachowanie:** PLAYER i WWW pokazują **PAUSE**, zachowują aktywne źródło DLNA, wybrany plik i pozycję potrzebną do wznowienia. Pola **wykonawcy, tytułu oraz bieżących parametrów audio: kodeka, bitrate i częstotliwości próbkowania** mają być puste w stanie PAUSE. Wstrzymanie nie jest STOP, nie zmienia trybu pętli ani katalogu. Po nowym świadomym PLAY odtwarzanie podejmowane jest z zachowanej pozycji zgodnie z `DLNA-011`; wyświetlane dane mogą zostać ponownie pokazane dopiero jako wiarygodne informacje aktualnej sesji, zgodnie z `DLNA-034/035` i stanem PLAY.

**Wyjątki:** jeśli źródło nie wspiera prawdziwego PAUSE, nie raportować fałszywego PAUSE; odtwarzanie pozostaje w PLAY z informacją „PAUSE niedostępne” (`DLNA-037`). Przy STOP obowiązuje `DLNA-011`, przy awarii `DLNA-003/012`; samo czyszczenie widoku nie może wymusić przeskanowania katalogu ani ponownego początku pliku. Zdarzenia metadanych przy PAUSE nie mogą samoczynnie wypełniać pól aktualnie odtwarzanego utworu. Po PLAY z PAUSE przywrócić potwierdzone dane tego samego pliku z RAM (`DLNA-038`); podczas PAUSE pola aktualnego audio pozostają puste.

**Trwałość:** pozycja, metadane i PAUSE — RAM; nie powodują zapisu do Flash/NVS. Po restarcie/standby brak autoplay (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-DLNA-036-A:** DLNA PLAY → PAUSE → widoczny PAUSE, puste artist/title i codec/bitrate/sample rate, bez dźwięku.
  - **T-DLNA-036-B:** PAUSE nie zmienia wybranego pliku, trybu powtarzania, katalogu ani `SourceId`.
  - **T-DLNA-036-C:** PAUSE przy zapamiętanej pozycji → PLAY wznawia ten sam materiał z tej pozycji, a nie nowy utwór/od początku.
  - **T-DLNA-036-D:** przy PAUSE spóźnione metadane lub callbacki audio nie wypełniają pól utworu ani parametrów na PLAYER/WWW.
  - **T-DLNA-036-E:** STOP podczas PAUSE kończy sesję, anulując oczekujące wznowienie; puste pola i status STOP zgodnie z `DLNA-011`.
  - **T-DLNA-036-F:** NEXT/PREV podczas PAUSE działają według `DLNA-017`, uruchamiając nowy utwór i unieważniając stare dane.
  - **T-DLNA-036-G:** gdy transport nie wspiera PAUSE, CORE nie deklaruje PAUSE bez potwierdzenia; odtwarzanie pozostaje w PLAY z komunikatem według `DLNA-037`.
  - **T-DLNA-036-H:** zmiany PAUSE/PLAY i wyczyszczenie UI nie zapisują stanu do NVS/Flash i nie restartują MAIN.

#### DLNA-037 — Gdy transport DLNA nie obsługuje PAUSE, odtwarzanie pozostaje w PLAY

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** DLNA jest aktywnym `SourceId`, materiał rzeczywiście gra (`PLAY`), użytkownik/HA/WWW/adapter fizyczny wysyła `PAUSE`, a ten konkretny strumień lub transport **nie potrafi bezpiecznie wstrzymać odtwarzania i zachować poprawnej pozycji**. Jeśli możliwość PAUSE jest nieznana, CORE nie może deklarować PAUSE na podstawie samego wysłania komendy.

**Zachowanie:** nie zamieniać żądania PAUSE na STOP, nie przerywać poprawnego strumienia, pozostawić **faktyczne PLAY i nieprzerwany dźwięk**, opublikować informację „PAUSE niedostępne” (albo równoważny jednoznaczny komunikat zgodny z UI) bez fałszywego statusu PAUSE. Metadane i parametry bieżącego granego utworu pozostają prawidłowo widoczne: czyszczenie według `DLNA-036` obowiązuje **dopiero po potwierdzonym PAUSE**.

**Wyjątki:** jeśli PAUSE jest rzeczywiście obsługiwane i potwierdzone, obowiązuje `DLNA-011/036`: stan PAUSE, cisza, puste pola aktualnego utworu. Jeśli w czasie próby wystąpi **osobny błąd transportu** albo użytkownik wyśle STOP, stosuje się `DLNA-012/003` albo `DLNA-011`, nie przywraca wymuszonego PLAY. Nie wolno blokować CORE, restartować MAIN ani automatycznie podmieniać materiału. **OTWARTE — `Q-DLNA-PAUSE-CAPABILITY-DETECTION`:** dokładny mechanizm wykrywania i potwierdzenia wsparcia PAUSE, timeout oraz formalny kod błędu; nie domniemywać tych szczegółów.

**Trwałość:** wynik polecenia i status dostępności PAUSE dotyczą bieżącej sesji i są przechowywane w RAM; nie zapisywać do Flash/NVS przy naciśnięciu. Trwałe ustawienia źródła i trybu pętli pozostają niezmienione.

**Testy akceptacyjne:**

- **T-DLNA-037-A:** odtwarzany materiał bez PAUSE → żądanie PAUSE nie zatrzymuje ani nie restartuje dźwięku.
  - **T-DLNA-037-B:** po odmowie PAUSE na PLAYER i WWW nadal widoczny stan PLAY, a nie fałszywy PAUSE/STOP.
  - **T-DLNA-037-C:** po odmowie PAUSE użytkownik otrzymuje czytelną informację o braku wsparcia; `SourceId` i aktualny utwór nie zmieniają się.
  - **T-DLNA-037-D:** po odmowie PAUSE prawidłowe bieżące metadane i parametry pozostają widoczne, bez czyszczenia właściwego potwierdzonemu PAUSE.
  - **T-DLNA-037-E:** materiał wspierający PAUSE → potwierdzony PAUSE działa według `DLNA-036`, z ciszą i pustymi polami audio.
  - **T-DLNA-037-F:** STOP po odrzuconym PAUSE zawsze zatrzymuje audio, czyści metadane i zapobiega samoczynnemu wznowieniu.
  - **T-DLNA-037-G:** awaria/utrata NAS podczas nieudanego PAUSE obsługiwana jest jako błąd DLNA; brak sztucznego powrotu do PLAY i brak auto-retry.
  - **T-DLNA-037-H:** odmowa PAUSE nie zapisuje NVS/Flash, nie uruchamia drugiego toru i nie zakłóca sterowania WWW/CORE.

#### DLNA-038 — Po PLAY z PAUSE przywróć z RAM potwierdzone metadane tego samego pliku

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** wystąpiło prawidłowe PAUSE wybranego pliku DLNA i jego rzeczywiste, potwierdzone metadane bieżącej sesji zostały ukryte z widoku (`DLNA-036`); następuje świadome PLAY **tego samego pliku**, w ramach tej samej ważnej sesji odtwarzania, przy poprawnym wznowieniu z zachowanej pozycji.

**Zachowanie:** w czasie PAUSE zachować lekką, zweryfikowaną kopię danych w RAM i **nie wyświetlać** jej. Po skutecznym wznowieniu PLAY udostępnić te same dane wykonawcy/tytułu/formatu z RAM **bez obowiązkowego ponownego odczytywania tagów** lub przeskanowania katalogu. Zasada pierwszeństwa metadanych serwera i fallbacku tagów/nazwy pliku pozostaje `DLNA-034/035`. Odtwarzanie wznawia się od pozycji według `DLNA-011`, a nie od początku tylko po to, by odzyskać opis.

**Wyjątki:** jeśli plik, URI/identyfikator, generacja sesji lub zawartość zostały zmienione, dane nie zostały potwierdzone, pamięć RAM nie przechowała ważnej kopii, pojawił się STOP, NEXT/PREV, wybór innego utworu, awaria/utrata NAS albo restart — **nie przywracamy starych metadanych**. Pozostawiamy pola puste do otrzymania nowych wiarygodnych danych. Sama komenda PLAY bez udanego wznowienia nie uprawnia do prezentowania utworu jako aktualnie granego. **OTWARTE — `Q-DLNA-RESUME-IDENTITY-TECH`:** techniczne potwierdzenie „tego samego pliku” przy zmieniającym się URI/ETag/UDN oraz moment potwierdzenia PLAY, bez zgadywania. Ta decyzja dotyczy **wyłącznie DLNA**; nie uchyla `BTRX-019` (BT czeka na nowe metadane po PAUSE).

**Trwałość:** cache metadanych, identyfikator sesji i pozycja w RAM; wyczyścić/unieważnić po końcu sesji. Bez zapisów do Flash/NVS dla PAUSE/PLAY i metadanych.

**Testy akceptacyjne:**

- **T-DLNA-038-A:** DLNA A gra z potwierdzonym artist/title → PAUSE → pola puste → PLAY A, potwierdzone wznowienie → natychmiast pokazane prawidłowe dane A z RAM.
  - **T-DLNA-038-B:** wznowienie A po PAUSE odbywa się od poprzedniej pozycji; odczyt tagów nie jest wymagany do ponownego pokazania danych.
  - **T-DLNA-038-C:** podczas PAUSE dane mogą pozostać w RAM, ale PLAYER i WWW nadal pokazują puste pola utworu i parametrów audio.
  - **T-DLNA-038-D:** PAUSE A → NEXT/wybór B → spóźnione PLAY/callback A nie pokazuje metadanych A na B.
  - **T-DLNA-038-E:** PAUSE A → STOP → PLAY innego pliku: brak starych metadanych A; obowiązuje nowe rozpoznawanie B.
  - **T-DLNA-038-F:** PAUSE A → zmiana pliku/URI lub awaria NAS → brak przywrócenia danych A jako aktualnych, gdy tożsamość sesji nie jest potwierdzona.
  - **T-DLNA-038-G:** cache niedostępny albo wartości niesprawdzone → pozostawić puste pola, aż wpłyną aktualne dane z serwera/tagów; bez fałszywej informacji.
  - **T-DLNA-038-H:** PAUSE/PLAY A z cache nie zapisuje Flash/NVS, nie restartuje MAIN ani nie uruchamia ponownego skanowania katalogu wyłącznie po metadane.

#### DLNA-039 — Podczas STOP pokaż nazwę wybranego pliku jako osobną informację

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywnym źródłem jest DLNA, istnieje prawidłowo wybrany plik i odtwarzanie przeszło do STOP lub pozostaje na STOP.

**Zachowanie:** zachować nazwę **wybranego pliku** w dedykowanym polu/kontekście wyboru na PLAYER i WWW, odróżnionym od pól aktualnie odtwarzanego utworu. Jednocześnie pokazywać STOP i pozostawić **puste pola wykonawcy, tytułu oraz bieżących parametrów audio** (kodek, bitrate, sample rate), zgodnie z `DLNA-011/036`. Nazwa w polu wyboru nie jest dowodem aktywnego odtwarzania. Nie tworzyć zastępczego `artist/title` przez przepisanie nazwy pliku do pól utworu podczas STOP.

**Wyjątki:** gdy brak wybranego pliku, pole nazwy wybranego pliku pozostaje puste; nie wyświetlać poprzedniego pliku ani URL jako nazwy. Przy błędach katalogu i niepełnym browse (`DLNA-025/030/031`) pokazywać jedynie wiarygodnie wybraną pozycję, bez domyślania brakujących danych. Po restart/standby nie uruchamiać muzyki (`SRC-006`, `PWR-001`). **OTWARTE — `Q-DLNA-SELECTED-FILENAME-LAYOUT`:** dokładna pozycja i krój tekstu na poszczególnych ekranach oraz zachowanie layoutów bez miejsca na osobne pole; nie wolno przebudować zatwierdzonego OLED/LCD bez odrębnej decyzji. Przy naciśnięciu PLAY wybrany plik może być odtwarzany zgodnie z jego obsługą, a aktualne metadane muszą pochodzić z wiarygodnego stanu PLAY.

**Trwałość:** bieżący wybór pliku i jego nazwa w RAM, bez częstych zapisów do Flash/NVS. Po pełnym restarcie nie przywracać wyboru ani pozycji pliku (PERSIST-A); źródło startowe pozostaje trwałą konfiguracją `SRC-005`. Samo pokazanie nazwy nie zapisuje konfiguracji.

**Testy akceptacyjne:**

- **T-DLNA-039-A:** DLNA A gra → STOP → PLAYER/WWW pokazuje STOP i **nazwę wybranego pliku A w osobnym kontekście**; puste artist/title i codec/bitrate/sample rate.
  - **T-DLNA-039-B:** po STOP nazwa pliku nie pojawia się w polu wykonawcy ani tytułu aktualnie granego utworu.
  - **T-DLNA-039-C:** wybór innego pliku B przy zatrzymanym DLNA aktualizuje informację o wybranym pliku bez prezentowania A.
  - **T-DLNA-039-D:** przy STOP bez wybranego pliku nazwa jest pusta, bez zastępczego URL/myślnika.
  - **T-DLNA-039-E:** poprawna nazwa wybranego pliku pozostaje widoczna przy zmianach stanu sieci niezwiązanych z samym wyborem, bez pozorowanego PLAY.
  - **T-DLNA-039-F:** PLAY po STOP nie dziedziczy metadanych wcześniej granego utworu, jeśli uruchamia nową sesję lub inny plik.
  - **T-DLNA-039-G:** na profilach z mniejszym wyświetlaczem nie dochodzi do niezatwierdzonego przesunięcia czy nakładania ramek; jeśli brak miejsca, szczegóły layoutu są OTWARTE i wymagają osobnego zatwierdzenia.
  - **T-DLNA-039-H:** zmiany STOP/wyboru i wyświetlanie nazwy nie powodują zapisu do Flash/NVS ani restartu MCU.
  - **T-DLNA-039-I:** po STOP nazwa A jest widoczna jako wybór w bieżącym uruchomieniu, lecz po pełnym restarcie nie jest bieżącym wyborem i nie zajmuje pól audio; zapamiętany serwer oraz źródło startowe pozostają zachowane.

#### DLNA-040 — NEXT/PREV na niepełnej liście wyłącznie po wiarygodnych pozycjach, bez zawijania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** bieżący katalog ma jawny status `incomplete` z `DLNA-030`, ale posiada rozpoznane i wiarygodne pozycje, z jednoznacznym porządkiem pozwalającym określić sąsiedztwo. Dotyczy akcji NEXT/PREV wywołanej przez każdy autoryzowany adapter CORE.

**Zachowanie:** nawigacja do znanej następnej/poprzedniej pozycji jest dozwolona. Na początku lub końcu **wiarygodnie odczytanego zakresu** polecenie nie zmienia wyboru i nie inicjuje ponownego odtwarzania; nie zawija do drugiego końca niepełnej listy i nie przeskakuje do nieznanych pozycji. Jeśli NEXT/PREV świadomie wybrał poprawnie odczytany inny plik podczas PLAY, obowiązuje odpowiednie sterowanie odtwarzaniem (`DLNA-010/013`); podczas STOP tylko wybór (`DLNA-016`), podczas PAUSE odtwarzanie nowego pliku (`DLNA-017`). Zasada nie zezwala na samoczynną pełną pętlę niekompletnego katalogu (`DLNA-031`).

**Wyjątki:** jeśli odpowiedź serwera ma luki/duplikaty i nie da się wiarygodnie wskazać sąsiedniego utworu, nie wolno zgadywać następnej pozycji; zwrócić ograniczenie i zachować obecny wybór. Weryfikacja poprawności obszaru/paginacji oraz limitów doczytywania jest **OTWARTA technicznie** (`Q-DLNA-PARTIAL-NAV-TECH`); nie ustanawiać sztucznej liczby elementów. W pełnym, wiarygodnym katalogu zawijanie działa według `DLNA-010/013/016`, zależnie od trybu i stanu transportu.

**Trwałość:** stan niekompletności, granice wiarygodnego zakresu i indeks bieżącego wyboru są sesyjne w **RAM**; bez dodatkowych zapisów do Flash/NVS. Ustawiony tryb odtwarzania zachowuje własną trwałość według `DLNA-009`.

**Testy akceptacyjne:**

- **T-DLNA-040-A:** katalog 1000 plików, zaufana część 1–200 → NEXT z wybranego pliku 100 przechodzi do 101, bez żądania pełnego indeksu 1000.
  - **T-DLNA-040-B:** na pliku 200 z niepełnej listy NEXT nie zawija do 1 i nie restartuje pliku 200.
  - **T-DLNA-040-C:** na pliku 1 z niepełnej listy PREV nie zawija do 200 i nie restartuje pliku 1.
  - **T-DLNA-040-D:** przy brakującej/zdublowanej pozycji po stronie serwera nie zgadywać sąsiada; zachować aktualny wybór i pokazać ograniczenie.
  - **T-DLNA-040-E:** podczas STOP NEXT w wiarygodnym zakresie zmienia wskazanie bez PLAY; STOP i metadane pozostają zgodne z `DLNA-016/039`.
  - **T-DLNA-040-F:** podczas PAUSE NEXT do innego wiarygodnego pliku uruchamia nową pozycję zgodnie z `DLNA-017`, bez pozornych danych starego utworu.
  - **T-DLNA-040-G:** w `REPEAT_ONE` na niepełnej liście ostatnia i pierwsza wiarygodna pozycja nie zawijają przez NEXT/PREV, ale naturalny EOF wybranego pliku nadal powtarza go (`DLNA-041`); po odzyskaniu kompletnego katalogu zawijanie działa według `DLNA-010/013/016`.
  - **T-DLNA-040-H:** nawigacja małym oknem nie buforuje pełnej biblioteki i nie generuje zapisu do Flash/NVS.

#### DLNA-041 — REPEAT ONE poprawnego pojedynczego pliku z niepełnego katalogu jest dozwolone

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** `SourceId=DLNA`; katalog jest częściowo wczytany, ale użytkownik świadomie wybrał jeden **wiarygodnie zidentyfikowany, odtwarzalny plik**; wybrany tryb `REPEAT_ONE`.

**Zachowanie:** plik odtwarza się i po każdym naturalnym EOF zostaje ponownie uruchomiony jako ten sam plik, bez konieczności kompletnego odczytu lub indeksowania reszty katalogu. Zatwierdzony brak pętli **całego niepełnego katalogu** (`DLNA-031`) nie blokuje powtarzania pojedynczego pliku. Nie podmieniać trybu na `REPEAT_FOLDER` i nie uruchamiać niepełnego shuffle.

**Wyjątki:** jeśli wybrany plik ulegnie uszkodzeniu lub stanie się niedostępny, obowiązuje `DLNA-012/033`: przerwij automatyczne próby, zgłoś błąd, czekaj na świadome PLAY; jego pojedyncze ponowienie zaczyna od początku i nie skanuje całego folderu. Utrata NAS podlega `DLNA-003`. STOP, standby, zmiana źródła i restart mają pierwszeństwo i nie powodują zaległego autoplay. Zmiana innych plików podczas wielogodzinnej pętli nie zmienia wybranego pliku ani trybu; jeśli sam plik staje się niedostępny, obowiązuje `DLNA-012/033`. Weryfikacja wykrycia tej sytuacji i identyfikatora jest zadaniem technicznym `Q-DLNA-REPEATONE-CATALOG-EDIT`.

**Trwałość:** tryb `REPEAT_ONE` zachowujemy po restarcie zgodnie z `DLNA-009`, lecz bieżący utwór, licznik obiegu i stan sesji tylko w **RAM**; bez cyklicznego zapisu na Flash/NVS.

**Testy akceptacyjne:**

- **T-DLNA-041-A:** niepełny katalog 200/1000; użytkownik wybiera poprawny A w `REPEAT_ONE` → A gra, EOF → A zaczyna znów, bez pełnego skanowania 1000 pozycji.
  - **T-DLNA-041-B:** trzy kolejne prawidłowe EOF A → nadal A, bez wyboru obcego pliku i bez błędu niekompletnego folderu.
  - **T-DLNA-041-C:** niepełny folder w `REPEAT_FOLDER` lub `SHUFFLE_FOLDER_REPEAT` nie uruchamia automatycznej pełnej pętli, zgodnie z `DLNA-031/023`.
  - **T-DLNA-041-D:** błąd samego A w REPEAT ONE → zatrzymanie i informacja o błędzie, bez zapętlonego retry.
  - **T-DLNA-041-E:** po błędzie A nowe PLAY podejmuje pojedynczą próbę tego samego pliku od początku, zgodnie z `DLNA-033`, bez skanu katalogu.
  - **T-DLNA-041-F:** STOP lub standby kończą powtarzanie; powrót zasilania nie wznawia go bez jawnego PLAY.
  - **T-DLNA-041-G:** po awarii NAS i jego powrocie A nie rusza bez nowego PLAY (`DLNA-003`).
  - **T-DLNA-041-H:** wiele obiegów tego samego A nie generuje zapisów RAM→Flash/NVS ani rosnących alokacji wynikających z powtarzania.

#### DLNA-042 — Wybór pliku z innego katalogu przełącza katalog odtwarzania na ten katalog

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne DLNA odtwarza A z katalogu Rock; użytkownik **świadomie wybiera odtwarzalny plik B** z przeglądanego katalogu Jazz. Nie dotyczy samego wejścia/nawigacji do Jazz bez wyboru utworu (`DLNA-032`).

**Zachowanie:** zatrzymać A, wybrać B i od razu rozpocząć jego odtwarzanie (`DLNA-002/005`); jednocześnie ustawić Jazz jako nowy katalog odtwarzania/zbiór pętli. W `SHUFFLE_FOLDER_REPEAT` ten świadomy wybór innego katalogu rozpoczyna nowy obieg i nową historię dla Jazz, bez przenoszenia wykorzystanych pozycji z Rock (P21-A). Na kolejnych naturalnych EOF działa aktualny wybrany tryb (`DLNA-004-A/B/C`, `DLNA-009`), lecz **wyłącznie w Jazz**, nie wracamy ukrycie do Rock. Jeśli Jazz jest katalogiem niepełnym, obowiązują `DLNA-031/040/041`: ręczny wybór B i `REPEAT_ONE` mogą działać, ale bez pełnej pętli katalogowej czy shuffle. Samo przeglądanie innego katalogu nie zmienia bieżącego odtwarzania ani katalogu pętli.

**Wyjątki:** jeśli B jest uszkodzony lub niedostępny po świadomym wyborze, zgłosić błąd zgodnie z `DLNA-012`; nie wznowić automatycznie Rock. Jeśli Jazz nie ma wiarygodnej listy plików, nie domyślać się możliwości pełnej pętli. Zachowanie identyfikatora katalogu, spóźnionych odpowiedzi Browse i konfliktów jednoczesnych komend powinno być odizolowane według generacji sesji; szczegóły potwierdzenia tożsamości folderu są **OTWARTE technicznie** (`Q-DLNA-PLAYBACK-FOLDER-IDENTITY`). Nie zapisujemy automatycznie nowego katalogu jako trwałej biblioteki lub ulubionego.

**Trwałość:** bieżący katalog odtwarzania, materiał B i pozycja w **RAM**. Konfigurowalny tryb DLNA nadal trwały tylko przy zmianie (`DLNA-009`); samo wybranie B nie powoduje zapisów Flash/NVS. Po restarcie nie przywracać historii SHUFFLE ani bieżącego utworu (`P21-A`, PERSIST-A); trwałe pozostają tylko wcześniej zatwierdzone ustawienia serwera/trybu (`DLNA-001/009`).

**Testy akceptacyjne:**

- **T-DLNA-042-A:** gra Rock/A; samo otwarcie Jazz w przeglądarce → Rock/A gra nadal, aktualny katalog pętli pozostaje Rock (`DLNA-032`).
  - **T-DLNA-042-B:** gra Rock/A; wybór Jazz/B → A zatrzymany, B natychmiast gra i katalog pętli to Jazz.
  - **T-DLNA-042-C:** w `REPEAT_FOLDER` po końcu Jazz/B odtwarzany jest następny utwór Jazz według kolejności serwera, nie utwór Rock.
  - **T-DLNA-042-D:** w `SHUFFLE_FOLDER_REPEAT` nowy pełny obieg jest tworzony wyłącznie w kompletnym katalogu Jazz, bez elementów Rock.
  - **T-DLNA-042-E:** wybór Jazz/B z niepełnej listy → B może zagrać, `REPEAT_ONE` może powtarzać B, ale automatycznej pętli folderowej nie wolno uruchomić.
  - **T-DLNA-042-F:** błąd Jazz/B nie powoduje automatycznego powrotu do Rock; zachować DLNA, opublikować błąd i czekać na użytkownika.
  - **T-DLNA-042-G:** spóźnione zdarzenia Rock/A lub pobranie poprzedniego folderu nie mogą przełączyć katalogu i tytułu z Jazz na Rock.
  - **T-DLNA-042-H:** zwykła zmiana katalogu odtwarzania nie zapisuje katalogu do Flash/NVS, nie zmienia startowego `SourceId`, a standby/boot nie wywołuje automatycznego PLAY.
  - **T-DLNA-042-I:** w niedokończonym SHUFFLE Rock wybór Jazz/B z kompletnego katalogu zatrzymuje Rock, uruchamia B i tworzy nowy obieg/historię wyłącznie Jazz; spóźnione zdarzenia Rock nie przywracają starego obiegu.
  - **T-DLNA-042-J:** samo otwarcie Jazz bez wyboru katalogu odtwarzania/pliku nie resetuje bieżącego obiegu Rock; Jazz z niepełną listą nie dostaje fikcyjnego pełnego SHUFFLE po świadomym wyborze pliku (`DLNA-031`).

### 14.11. SD — 8 wymagań

#### SD-001 — Świadomy wybór pliku SD od razu uruchamia odtwarzanie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil ma capability czytnika SD, karta jest dostępna, źródło `SD/Local` zostało świadomie wybrane, a użytkownik lub autoryzowany adapter wskazuje konkretny prawidłowy plik audio w przeglądarce lokalnej biblioteki.

**Zachowanie:** wybór odtwarzalnego pliku jest **jawnym poleceniem jego odtworzenia** — jeżeli materiał A już gra, należy bezpiecznie zakończyć A i **natychmiast** rozpocząć wybrany plik B, bez dodatkowego PLAY. Zachowanie wyboru pliku jest analogiczne do zatwierdzonego `DLNA-002/005`. Samo przeglądanie folderów bez wyboru pliku nie powinno zatrzymywać aktualnie grającego materiału (`CORE-001`; zasada dalszej nawigacji SD do osobnego zatwierdzenia).

**Granice i wyjątki:** (1) wybór źródła SD przy boot/restart/standby nie oznacza automatycznego wyboru pliku ani autoplay (`SRC-005/006`, `PWR-001`); po pełnym restarcie ostatni utwór i pozycja nie są przywracane (PERSIST-A); (2) wybór pliku podczas STOP jest świadomą akcją, która **uruchamia ten plik**, w odróżnieniu od wyboru stacji WEB podczas STOP (`WEB-003`); (3) brak karty, błąd mountu lub niedostępny plik nie może udawać PLAY ani przerzucać na inne źródło; po błędzie odczytu i odzyskaniu dostępności świadome PLAY ponawia nadal wybrany plik od początku, a dalsza niedostępność daje błąd (P13-A, `SD-007/008`); dokładny komunikat i rozpoznawanie nośnika/pliku pozostają technicznie otwarte w `Q-SD-MISSING-ERROR` i `Q-SD-REMOUNT-RESUME-IDENTITY`; (4) bez capability SD nie pokazujemy źródła w selektorach (`SRC-004-C`); (5) kolejność pętli, losowanie, seek/PAUSE, metadata i zachowanie NEXT/PREV dla SD **nie wynikają automatycznie z DLNA** — do odrębnego zatwierdzenia; pozycję w bieżącym uruchomieniu reguluje `SD-005`, a po pełnym restarcie PERSIST-A.

**Trwałość:** wybrany plik, stan odtwarzania, aktualna pozycja i sesja są w **RAM**. Nie zapisywać każdego wyboru czy pozycji do Flash/NVS; po pełnym restarcie nie przywracać ostatniego wyboru ani pozycji i niczego nie uruchamiać bez nowego świadomego polecenia (PERSIST-A, `SRC-006`).

**Testy akceptacyjne:**

- **T-SD-001-A:** na obsługującym SD profilu: aktywne SD STOP → świadomy wybór poprawnego FLAC → natychmiastowe odtwarzanie bez dodatkowego PLAY.
  - **T-SD-001-B:** SD gra A → wybór B z przeglądarki SD → A kończy się, a B zaczyna bez równoległego dekodowania.
  - **T-SD-001-C:** SD gra A → samo wejście do innego katalogu (bez wyboru pliku) → brak komendy startu nowego utworu i brak niejawnego przejęcia źródła.
  - **T-SD-001-D:** profil bez capability SD nie pokazuje SD i nie przyjmuje komendy odtwarzania lokalnego jako sukcesu.
  - **T-SD-001-E:** brak karty SD / niepoprawny plik przy wyborze → brak fałszywego PLAY, brak zmiany na WEB lub BT; szczegółowy komunikat pozostaje OTWARTY.
  - **T-SD-001-F:** pełny restart lub wybudzenie przy źródle startowym SD → brak przywróconego wyboru pliku i pozycji oraz brak automatycznego PLAY; playlista/biblioteka i zatwierdzona konfiguracja pozostają dostępne.
  - **T-SD-001-G:** spóźnione zdarzenia dekodera A po świadomym wyborze B nie nadpisują stanu metadanych/odtwarzania B.
  - **T-SD-001-H:** świadomy wybór pliku nie nadpisuje trwałego ustawienia źródła startowego i nie zapisuje cyklicznie pozycji do Flash/NVS.
  - **T-SD-001-I:** po błędzie odczytu nadal wiarygodnie wybrany plik A pozostaje wskazany; po odzyskaniu dostępności świadome PLAY uruchamia A od początku, bez ponownego wyboru pliku i bez zmiany `SourceId`.

#### SD-002 — Trzy tryby ciągłego odtwarzania SD, jak w DLNA

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil z capability SD, poprawnie zamontowana karta i dostępny co najmniej jeden odtwarzalny plik w wybranym zakresie; użytkownik świadomie wybiera materiał i uruchamia odtwarzanie (`SD-001`). Kontynuacja po naturalnym końcu utworu działa według aktywnego trybu.

**Zachowanie:** bez wymagania PLAY na granicy każdego utworu, tak jak w DLNA; dopóki trwa sesja odtwarzania, `REPEAT_ONE` wraca do początku tego samego utworu, `REPEAT_FOLDER` po ostatnim utworze ponownie zaczyna katalog, `SHUFFLE_FOLDER_REPEAT` nie wybiera automatycznie drugi raz już wykorzystanego utworu w tym samym obiegu. Po zakończeniu pełnego losowego obiegu powstaje nowy. STOP, zmiana źródła, standby/restart i błędy są granicami sesji zgodnie z odrębnymi zatwierdzonymi regułami CORE i dalszymi szczegółami SD.

**Wyjątki i kwestie otwarte:** `SRC-006`, `PWR-001` zabraniają autoplay po boot/standby, nawet gdy tryb jest ciągły. Brak karty, błąd mountu lub nieodtwarzalny plik nie może prowadzić do nieskończonego retry lub fałszywego PLAY. Po odzyskaniu dostępności tylko świadome PLAY ponawia nadal wybrany plik od początku (P13-A); `Q-SD-MISSING-ERROR` pozostaje dla szczegółów rozpoznawania przyczyny i komunikatu, bez alternatywnej polityki odtwarzania. Kolejność plików, NEXT/PREV, PAUSE i trwałość trybu określają `SD-003/004/005/006`; limity pamięci i raportowanie błędów wymagają osobnego sprawdzenia; zmianę zawartości katalogu określa P24-A. Gdy nie da się zagwarantować losowania bez powtórzeń, nie wolno po cichu uruchamiać zwykłego losowania z powtórkami ani raportować PLAY; mapowanie bezpiecznego błędu i komunikatu wymaga weryfikacji technicznej.

**Trwałość:** bieżąca kolejność losowania, licznik obiegu i stan sesji pozostają w **RAM**; nie zapisujemy zmian pozycji, kolejnych utworów ani stanu shuffle per utwór do Flash/NVS. Wybór trybu SD jest trwały i zapisuje się tylko przy zmianie (`SD-004`). Tryb domyślny nowych ustawień to `REPEAT_FOLDER`.

**Testy akceptacyjne:**

- **T-SD-002-A:** po ręcznym wyborze pliku w SD i `REPEAT_ONE` naturalny koniec pliku uruchamia ten sam plik od początku; powtórzenie działa wielokrotnie, bez nowych kliknięć PLAY.
  - **T-SD-002-B:** `REPEAT_FOLDER` na folderze A/B/C odtwarza kolejno pliki i po C wraca do początku; nie wymaga PLAY przy przejściu utworów.
  - **T-SD-002-C:** świeżo zainicjalizowany tryb katalogu SD ma wartość `REPEAT_FOLDER`.
  - **T-SD-002-D:** `SHUFFLE_FOLDER_REPEAT` dla A/B/C: każdy utwór zostaje automatycznie wybrany dokładnie raz przed przejściem do nowego obiegu.
  - **T-SD-002-E:** po zakończeniu pełnego losowego obiegu urządzenie rozpoczyna nowy obieg i nadal respektuje brak powtórzeń w nim.
  - **T-SD-002-F:** odtwarzanie SD w dowolnym trybie → STOP/standby/restart → nie następuje niedozwolone autoplay ani pozostawienie aktywnego dekodera po zmianie źródła.
  - **T-SD-002-G:** brak karty lub nieodtwarzalny plik w pętli nie może prowadzić do nieskończonego zajmowania CPU, fałszywego PLAY, mieszania audio ani samoczynnego przełączenia źródła.
  - **T-SD-002-H:** po wielokrotnym obiegu REPEAT/SHUFFLE nie ma cyklicznych zapisów Flash/NVS per plik czy per zdarzenie.
  - **T-SD-002-I:** błąd odczytu w `REPEAT_ONE`, `REPEAT_FOLDER` i `SHUFFLE_FOLDER_REPEAT` zatrzymuje automatykę; samo odzyskanie pliku/karty nie uruchamia audio ani nie wybiera następnego, a świadome PLAY próbuje nadal wybranego pliku od początku.

#### SD-003 — Kolejność z lokalnego systemu plików, bez sortowania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil z capability SD, poprawnie zamontowana karta i wybrany katalog z co najmniej jednym odtwarzalnym plikiem; tryb `REPEAT_FOLDER` lub wejściowy porządek dla `SHUFFLE_FOLDER_REPEAT`.

**Zachowanie:** NEXT/PREV, które w przyszłości zostaną zatwierdzone dla SD, oraz kolejne automatycznie odtwarzane pliki odwołują się do tego samego porządku danego katalogu. Z końca katalogu `REPEAT_FOLDER` przechodzi do pierwszej odtwarzalnej pozycji. Losowanie musi korzystać z każdego kwalifikującego się pliku raz na obieg (`SD-002`) niezależnie od kolejności bazowej.

**Wyjątki:** kolejność zwracana przez FAT/exFAT lub bibliotekę może zmienić się po dodaniu/usunięciu/ponownym zapisaniu plików lub remoncie nośnika; **nie gwarantujemy stałego alfabetu ani identycznej kolejności po modyfikacji karty**. Ukryte i nieobsługiwane pliki nie są automatycznie uruchamiane. NEXT/PREV przy STOP/PAUSE podlega `SD-006`; zmiana zawartości katalogu podczas obiegu podlega P24-A i `SD-006`. Nie kopiować bez pytania wszystkich reguł DLNA.

**Trwałość:** nie zapisujemy ręcznie wyliczonego sortowania ani listy kolejności do NVS/Flash; odczyt jest odtwarzany z zawartości katalogu. Bieżące wskaźniki i stan obiegu w RAM; tryb odtwarzania ma osobny, trwały rekord według `SD-004`.

**Testy akceptacyjne:**

- **T-SD-003-A:** spreparowany katalog z kolejnością enumeracji B, A, C → `REPEAT_FOLDER` odtwarza B, A, C, B; nie A, B, C.
  - **T-SD-003-B:** pliki `1.mp3`, `10.mp3`, `2.mp3` przy kolejności enumeracji 10, 2, 1 → VoxOne zachowuje 10, 2, 1 i nie stosuje naturalnego sortowania.
  - **T-SD-003-C:** pliki nieodtwarzalne, katalogi i pozycje niebędące audio nie trafiają do kolejki odtwarzania.
  - **T-SD-003-D:** `REPEAT_ONE` powtarza wybrany utwór, nie zmieniając porządku folderu.
  - **T-SD-003-E:** `SHUFFLE_FOLDER_REPEAT` odwiedza raz każdy kwalifikujący się plik w obiegu, niezależnie od porządku enumeracji.
  - **T-SD-003-F:** odtworzenie następnego pliku w katalogu nie wywołuje sortowania ani zbędnych zapisów do Flash/NVS.
  - **T-SD-003-G:** zmiana plików na karcie po odświeżeniu katalogu może zmienić kolejność, ale nie powoduje samodzielnego przełączenia źródła ani autoplay po restarcie.
  - **T-SD-003-H:** odmontowanie/wyjęcie SD kończy niebezpieczny odczyt bez crashu, nie uruchamia innego źródła i nie raportuje nieistniejącej listy jako kompletnej.

#### SD-004 — Trwały wybór trybu odtwarzania SD, zapisywany tylko po zmianie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil posiada capability SD; wybór trybu został zatwierdzony przez użytkownika lub autoryzowany adapter. Dozwolone wartości: `REPEAT_ONE`, `REPEAT_FOLDER`, `SHUFFLE_FOLDER_REPEAT`.

**Zachowanie:** przy pierwszym uruchomieniu/po świadomym resecie ustawień domyślną wartością jest `REPEAT_FOLDER`. Po rzeczywistej zmianie trybu zapisać go atomowo w trwałej konfiguracji; po restarcie odtworzyć wartość trybu **bez uruchamiania muzyki**. Tryb SD jest odrębny od ustawienia trybu DLNA, nie nadpisuje go ani nie otrzymuje niejawnej aktualizacji przy zmianie źródła.

**Wyjątki:** zapis tej samej wartości jest no-op. Utrata/wyjęcie SD nie kasuje zapisanego wyboru. Jeśli aktualna karta nie zawiera plików, tryb nadal może być wyświetlany, ale nie uruchamia pustego odtwarzania. Wartość nieznana/uszkodzony rekord: bezpieczne zachowanie powinno nie powodować autoplay, a szczegółowa polityka naprawy rekordu pozostaje **OTWARTE — `Q-SD-MODE-CORRUPT`**. Numer i struktura pola persistence podlegają projektowi technicznemu oraz zgodności migracji konfiguracji, nie są częścią tej decyzji.

**Trwałość:** tylko świadomie zmieniony tryb do Flash/NVS (zapis pojedynczy, bez cyklicznego utrwalania). Aktualny plik, historia losowania, pozycja, bieżący obieg i metadata są w RAM, nie przywracają autoplay.

**Testy akceptacyjne:**

- **T-SD-004-A:** świeża konfiguracja SD → domyślny `REPEAT_FOLDER`, bez odtwarzania przed świadomą akcją.
  - **T-SD-004-B:** wybrać `REPEAT_ONE` → restart → tryb pozostaje `REPEAT_ONE`, audio nie zaczyna grać samoczynnie.
  - **T-SD-004-C:** wybrać `SHUFFLE_FOLDER_REPEAT` → restart → tryb zachowany, losowy obieg nie odtwarza się sam.
  - **T-SD-004-D:** wybór dokładnie tego samego trybu wielokrotnie nie wykonuje zbędnych zapisów do Flash/NVS.
  - **T-SD-004-E:** odtwarzanie 100 utworów przy niezmiennym trybie nie tworzy 100 zapisów konfiguracji.
  - **T-SD-004-F:** zmiana trybu SD nie zmienia zapisanej preferencji DLNA; odwrotnie również nie.
  - **T-SD-004-G:** karta wyjęta → świadoma zmiana trybu w konfiguracji → po restarcie wartość pozostaje, bez próby odtwarzania bez karty.
  - **T-SD-004-H:** STOP/standby/restart przy zapamiętanym trybie SD nie wznawia automatycznie muzyki (`SRC-006`, `PWR-001`).

#### SD-005 — PAUSE zachowuje pozycję; PLAY wznawia; STOP kończy sesję i czyści metadane

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne SD i poprawny plik audio wybrany/odtwarzany świadomie; dane dostępne z karty. Transportowe PLAY/PAUSE/STOP są obsługiwane wyłącznie w kontekście aktywnego SD.

**Zachowanie:** `PAUSE` zatrzymuje postęp odtwarzania, zachowuje bieżącą pozycję w **RAM** i pokazuje rzeczywisty stan PAUSE; bieżące pola artist/title/codec/bitrate/sample rate zostają wyczyszczone z prezentacji zgodnie z kontraktem wspólnym. `PLAY` wznawia ten sam plik od zapamiętanej pozycji i po potwierdzonym wznowieniu może przywrócić wyłącznie metadane zweryfikowane dla **tego samego pliku/sesji**, nigdy dla innej pozycji. `STOP` zatrzymuje audio, anuluje samoczynne pętle i oczekujące przejścia, czyści bieżące metadane; karta/katalog/wybrany plik mogą pozostać wybrane logicznie do następnej jawnej decyzji.

**Wyjątki:** błąd odczytu, wyjęta karta, zniknięcie pliku lub brak bezpiecznego seek nie mogą skutkować fałszywym PAUSE/PLAY ani cichym odtwarzaniem od złej pozycji. W takich przypadkach należy bezpiecznie zakończyć wadliwy transport, wyczyścić pola bieżącego audio po końcowym błędzie (META-A), zachować osobny wiarygodny wybór pliku i zgłosić problem. Po błędzie odczytu i odzyskaniu dostępności świadome PLAY ponawia nadal wybrany plik **od początku**, nie od pozycji dawnego PAUSE (P13-A); gdy plik nadal jest niedostępny, pokazać błąd. `Q-SD-MISSING-ERROR` i `Q-SD-SEEK-FAIL` pozostają dla dokładnej klasyfikacji/komunikatu i awarii seek, nie dla automatycznego ponowienia. Jeśli PAUSE nastąpi w czasie buforowania, spóźnione zdarzenia nie mogą przywrócić dźwięku. Po opuszczeniu SD w potwierdzonym PAUSE i powrocie w tej samej sesji pozostaje PAUSE do świadomego PLAY (P1-A, `SRC-002`); świadome NEXT/PREV nadal działa według `SD-006`. Po pełnym restarcie plik i pozycja nie są przywracane (PERSIST-A); po standby brak autoplay (`SRC-006`, `PWR-001/002`).

**Trwałość:** bieżąca pozycja, stan PLAY/PAUSE/STOP, bufory, metadane i identyfikator sesji — **RAM**, bez cyklicznych zapisów Flash/NVS. Tylko zmiana trybu odtwarzania jest trwała wg `SD-004`.

**Testy akceptacyjne:**

- **T-SD-005-A:** SD gra A w pozycji >0 → PAUSE → cisza, prawdziwy stan PAUSE i pozycja w RAM zachowana.
  - **T-SD-005-B:** ten sam plik A: PAUSE → PLAY → odtwarzanie od zapamiętanej pozycji, a nie od początku.
  - **T-SD-005-C:** PAUSE pokazuje puste pola bieżącego utworu i parametrów, bez usunięcia zapisanej pozycji.
  - **T-SD-005-D:** po PLAY tego samego pliku wracają tylko wiarygodne metadane A, bez danych poprzedniego pliku.
  - **T-SD-005-E:** SD PLAY → STOP → odtwarzanie i pętla kończą się, pola bieżącego audio puste; samo odświeżenie katalogu nie uruchamia audio.
  - **T-SD-005-F:** wielokrotne PAUSE/PLAY/STOP w jednej sesji nie wykonują trwałych zapisów NVS/Flash.
  - **T-SD-005-G:** PAUSE → fizyczne wyjęcie karty → PLAY nie deklaruje sukcesu i nie odtwarza błędnych bajtów; reakcja błędu bez zmiany `SourceId`.
  - **T-SD-005-H:** PAUSE/PLAY/STOP wykonywane z WWW i dostępnych lokalnych adapterów prowadzą do tego samego stanu CORE, a reboot nie przywraca audio.
  - **T-SD-005-I:** SD gra A z potwierdzonymi danymi audio → końcowy błąd odczytu bez STOP → status błędu i osobny wybór A pozostają, a artist/title/codec/bitrate/sample rate są puste; spóźnione zdarzenie nie przywraca danych.
  - **T-SD-005-J:** potwierdzony SD PAUSE A w pozycji >0 → WEB → SD w tej samej sesji → nadal PAUSE i cisza; dopiero świadome PLAY wznawia A z zapamiętanej pozycji, a świadome NEXT/PREV działa według `SD-006`.
  - **T-SD-005-K:** PAUSE A w pozycji >0, następnie błąd odczytu A → po odzyskaniu dostępności świadome PLAY zaczyna A od początku, bez użycia dawnej pozycji PAUSE i bez przywrócenia starych metadanych przed prawidłowym startem.

#### SD-006 — NEXT/PREV na SD jak w DLNA we wszystkich trzech trybach i stanach STOP/PAUSE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne SD, wybrany aktualny folder i lista odtwarzalnych plików z bieżącej karty; tryb `REPEAT_ONE`, `REPEAT_FOLDER` lub `SHUFFLE_FOLDER_REPEAT` wg `SD-002/004`.

**Zachowanie przy PLAY:** w `REPEAT_FOLDER` NEXT/PREV przechodzą do sąsiedniego pliku zgodnie z kolejnością SD, z zawijaniem i natychmiastowym odtworzeniem (`DLNA-010`). W `REPEAT_ONE` NEXT/PREV świadomie wybierają sąsiedni plik, od razu go odtwarzają i odtąd powtarzają nowy (`DLNA-013`). W `SHUFFLE_FOLDER_REPEAT` NEXT przechodzi do następnego niewykorzystanego elementu aktualnej permutacji (`DLNA-014`), a PREV do faktycznego poprzedniego odtwarzanego pliku w historii (`DLNA-015/019/020`); ręcznie pominięty utwór liczy się jako wykorzystany (`DLNA-021`). Historia ograniczona do bieżącego obiegu (`DLNA-027`).

**Zachowanie przy STOP/PAUSE:** przy STOP NEXT/PREV **wyłącznie wybierają** plik, nie uruchamiają dźwięku (`DLNA-016`); przy potwierdzonym PAUSE NEXT/PREV przełączają na inny plik i **natychmiast uruchamiają** go od początku (`DLNA-017`). Zmiana trybu odtwarzania w trakcie PLAY nie przerywa aktualnego pliku; nowy tryb działa od następnej naturalnej granicy utworu (`DLNA-018`, `SD-004`).

**Wyjątki:** gdy brak plików lub nie wybrano katalogu, nie uruchamiać audio ani sztucznie wybierać materiału. Przy błędnym/wyjętym nośniku lub uszkodzonym pliku nie wolno wywołać crashu, autoretry bez zgody ani niejawnej zmiany źródła; po błędzie stosować P13-A: brak automatycznego pominięcia, a po odzyskaniu dostępności świadome PLAY ponawia nadal wybrany plik od początku. `Q-SD-MISSING-ERROR` pozostaje dla technicznego rozróżnienia błędów i komunikatów. Zasady DLNA o NAS/SSDP/niepełnej paginacji **nie mają automatycznego zastosowania do SD**. Techniczne granice folderu przy specjalnym trybie pozostają **OTWARTE — `Q-SD-NAV-EDGES`**. Zmiana zawartości katalogu SD podczas SHUFFLE zachowuje bieżący obieg i wykorzystane pozycje: pliki usunięte są pomijane, nowo dodane wchodzą dopiero do następnego obiegu; sama zmiana nie uruchamia nowego obiegu (P24-A). Fizyczne wyjęcie karty zatrzymuje audio, a jej ponowne włożenie nie uruchamia muzyki (`SD-007`). Jedynym aktywnym torem jest SD (`SRC-001`).

**Trwałość:** pozycja, historia PREV/NEXT, losowa permutacja i wykorzystane pozycje są **RAM**; nie zapisujemy ich per NEXT/PREV lub zakończenie utworu do NVS/Flash. Wybrany tryb odtwarzania jest trwały tylko wg `SD-004`.

**Testy akceptacyjne:**

- **T-SD-006-A:** SD `REPEAT_FOLDER` gra B → NEXT gra C → na końcu katalogu NEXT zawija do pierwszego; PREV z pierwszego zawija do ostatniego.
  - **T-SD-006-B:** `REPEAT_ONE` gra B → NEXT gra C i odtąd C powtarza się po EOF, bez przełączenia trybu.
  - **T-SD-006-C:** `SHUFFLE_FOLDER_REPEAT` kolejność C→A→D→B; przy D PREV gra A, po nim NEXT gra D z historii, bez ponownego losowania.
  - **T-SD-006-D:** shuffle na początku obiegu, pierwszy utwór → PREV nic nie zmienia, nie restartuje odtwarzania.
  - **T-SD-006-E:** utwór A pominięty NEXT po kilku sekundach zostaje wykorzystany w bieżącym obiegu, bez automatycznego ponownego wyboru.
  - **T-SD-006-F:** SD STOP, wybrany B → NEXT wybiera C, ale nie gra; przy SD PAUSE B → NEXT uruchamia C od początku.
  - **T-SD-006-G:** zmiana `REPEAT_FOLDER`→`REPEAT_ONE` podczas odtwarzania B nie resetuje B; po EOF B zaczyna się ponownie i nie dochodzi do zbędnego zapisu na każdej iteracji.
  - **T-SD-006-H:** nie ma plików, karta wyjęta albo błąd odczytu → NEXT/PREV bez crashu, błędnego odtwarzania, zmiany `SourceId` lub pętli błędów.
  - **T-SD-006-I:** NEXT wybiera plik B, którego odczyt zawodzi → błąd B i brak automatycznego NEXT do C; po odzyskaniu B tylko świadome PLAY ponawia B od początku.
  - **T-SD-006-J:** w SHUFFLE po wykorzystaniu A dodanie D do `[A,B,C]` zachowuje bieżący obieg i historię; B/C są odtwarzane bez powtórzeń, D wchodzi dopiero do następnego obiegu.
  - **T-SD-006-K:** usunięcie oczekującego B w SHUFFLE pomija B, zachowuje A jako wykorzystany i C jako pozostały; nie uruchamia nowego obiegu ani nie wykonuje auto-skip po błędzie pojedynczego pliku, którego usunięcia nie potwierdzono.
  - **T-SD-006-L:** po modyfikacji katalogu i usunięciu wszystkich oczekujących plików brak samoczynnego startu nowo dodanego D, gorącej pętli i fikcyjnego zakończenia pełnego obiegu.
  - **T-SD-006-M:** fizyczne wyjęcie karty podczas SD PLAY zatrzymuje audio, a ponowne włożenie nie uruchamia muzyki; dopiero świadome PLAY może ponowić wiarygodnie wybrany plik według P13-A.

#### SD-007 — Wyjęcie karty SD podczas odtwarzania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** profil z capability SD, aktywne SD; karta była obecna i podczas PLAY/odczytu staje się niedostępna (fizyczne wyjęcie, utrata nośnika wykryta przez odczyt/mount). Działanie ochronne wykonać **niezwłocznie po stwierdzeniu utraty**; nie obiecywać sprzętowego przerwania w chwili fizycznego wyjęcia, jeżeli profil nie ma detektora obecności karty.

**Zachowanie:** zakończyć bieżący odczyt i bezpiecznie posprzątać otwarte deskryptory, bufor/dekoder, przerwać bieżącą pętlę odtwarzania, unieważnić zaległe żądania automatycznego NEXT/PLAY, wyczyścić pola bieżącego audio (META-A) i pokazać stan błędu bez pozornego PLAY. Zachować logicznie wybrane źródło SD i osobną wiarygodną informację o wybranym pliku. Nowo włożona karta może zostać rozpoznana/zamontowana zgodnie z obsługą urządzenia, ale **nie jest to polecenie PLAY**. Po odzyskaniu dostępności świadome PLAY ponawia nadal wybrany, wiarygodnie rozpoznany plik od początku (P13-A), bez automatycznego pomijania; gdy plik jest nadal niedostępny, pokazać błąd i nie uruchamiać audio.

**Wyjątki:** jeżeli nie ma detekcji hot-swap, błąd można rozpoznać dopiero przy następnej operacji wejścia/wyjścia. Nie wolno dereferencjonować starego uchwytu ani odtwarzać pozostałości nieaktualnego bufora jako nowego utworu. Zachowanie i komunikat dla karty **obecnej, lecz niemożliwej do zamontowania** pozostają **OTWARTE — `Q-SD-MOUNT-FAIL`**; identyfikacja pliku po ponownym montowaniu i fallback gdy brak wybranego pliku pozostają **OTWARTE — `Q-SD-REMOUNT-RESUME-IDENTITY`**. Zewnętrzny nośnik i jego pliki nie mogą być modyfikowane przez próbę odzyskania.

**Trwałość:** stan wykrytej awarii, pozycja i sesja są **RAM**, nie zapisywać cyklicznie do NVS/Flash. Konfigurowalny tryb SD (`SD-004`) i źródło startowe (`SRC-005`) nie zmieniają się. Restart i standby nadal nie uruchamiają audio (`SRC-006`, `PWR-001`).

**Testy akceptacyjne:**

- **T-SD-007-A:** SD PLAY pliku A → wyjęcie karty → po wykryciu utraty odczyt kończy się, a `SourceId` nadal SD.
  - **T-SD-007-B:** wyjęcie podczas pętli katalogu lub REPEAT ONE → brak automatycznych prób czytania z usuniętej karty i brak zapętlenia błędów.
  - **T-SD-007-C:** po utracie karty PLAYER/WWW pokazuje „Brak karty” i brak fałszywego PLAY; inne źródła nadal dają się wybrać.
  - **T-SD-007-D:** włożenie tej samej karty po błędzie → bez automatycznego dźwięku aż do nowego świadomego PLAY.
  - **T-SD-007-E:** włożenie innej karty po błędzie → bez samoczynnego uruchomienia starego pliku/pozycji; nie używać starego deskryptora.
  - **T-SD-007-F:** profil bez SD nie udostępnia źródła SD (`SRC-004-C`); brak zmian zachowania innych źródeł.
  - **T-SD-007-G:** szybkie wyjęcie i włożenie w trakcie odczytu nie powoduje crasha, podwójnego dekodera ani przestarzałego callbacku PLAY.
  - **T-SD-007-H:** usunięcie/ponowne włożenie nie zapisuje błędu do NVS/Flash i nie zmienia zapisanego trybu odtwarzania SD.
  - **T-SD-007-I:** SD A gra z potwierdzonymi danymi → wykryta utrata karty → „Brak karty”, osobny wiarygodny wybór A i puste artist/title/codec/bitrate/sample rate; nie przywracać starych pól po ponownym montowaniu.
  - **T-SD-007-J:** karta znika podczas A, wraca i A jest wiarygodnie rozpoznany jako nadal wybrany → brak samoczynnego dźwięku; jedno świadome PLAY uruchamia A od początku, bez starego uchwytu i bez odtwarzania zaległego bufora.
  - **T-SD-007-K:** po powrocie karty wybrany wcześniej A nie jest już dostępny → świadome PLAY pokazuje błąd A, bez wyboru zastępczego pliku, zmiany źródła lub automatycznego retry.
  - **T-SD-007-L:** po włożeniu innej karty o niepotwierdzonej tożsamości dawnego A nie uruchamiać na świadome PLAY przypadkowego pliku o tym samym indeksie; zgłosić błąd/niepewność, zachować brak autoplay, szczegóły weryfikacji tożsamości pozostają otwarte.

#### SD-008 — Uszkodzony lub nieodtwarzalny plik lokalny

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywne SD, pojedynczy wybrany plik lub plik wybrany automatycznie przez tryb katalogu/losowania; plik jest nieczytelny, niespójny lub format/dekoder uznaje go za nieodtwarzalny.

**Zachowanie:** zakończyć nieudaną sesję/odczyt, bezpiecznie zwolnić związane zasoby, wyczyścić pola bieżącego audio (META-A) i pokazać błąd rzeczywistego pliku oraz osobną wiarygodną informację o wybranym pliku, bez fałszywego PLAY. `SourceId=SD` pozostaje bez zmian. W trybach `REPEAT_ONE`, `REPEAT_FOLDER`, `SHUFFLE_FOLDER_REPEAT` **nie podejmować automatycznego NEXT, retry ani ponownego okrążenia** uszkodzonej pozycji. Po odzyskaniu dostępności świadome PLAY ponawia **nadal wybrany plik od początku** (P13-A); nie wybiera innego pliku i nie wraca do dawnej pozycji. Jeśli plik pozostaje niedostępny, ponowna próba kończy się widocznym błędem bez auto-skip/retry. Świadomy wybór innego pliku nadal podlega `SD-001`.

**Wyjątki:** odróżniać błąd pojedynczego pliku od fizycznej utraty karty (`SD-007`); krótkotrwałe buforowanie bez udowodnionej awarii nie jest samo w sobie „uszkodzonym plikiem”. Nie usuwaj, nie poprawiaj i nie nadpisuj pliku na karcie. **OTWARTE technicznie `Q-SD-ERROR-RETRY`:** sposób ponownego odczytu indeksu, kod błędu i komunikat odróżniający uszkodzenie od braku wspieranego kodeka; początek odtwarzania, brak auto-skip/retry i konieczność świadomego PLAY są rozstrzygnięte przez P13-A. Wcześniejsze zatwierdzone zasady `SD-001` (jawny wybór poprawnego pliku = PLAY) obowiązują nadal.

**Trwałość:** błąd, licznik nieudanych operacji i identyfikator bieżącej sesji tylko RAM; bez zapisów do Flash/NVS przy błędzie. Tryb SD (`SD-004`) pozostaje zachowany, wybrany w konfiguracji `SourceId` bez zmiany. Restart nie powoduje autoodtwarzania.

**Testy akceptacyjne:**

- **T-SD-008-A:** kolejny utwór z katalogu jest nieodtwarzalny → stan błędu, SD aktywne, brak dalszego automatycznego NEXT.
  - **T-SD-008-B:** w REPEAT ONE nieczytelny plik nie powoduje zapętlenia ponawianych otwarć/odtwarzań.
  - **T-SD-008-C:** w SHUFFLE_FOLDER_REPEAT nieodtwarzalny plik nie powoduje cichego pominięcia i wylosowania nowego utworu.
  - **T-SD-008-D:** wybór innego, poprawnego pliku z interfejsu po błędzie rozpoczyna go jawnie zgodnie z `SD-001`.
  - **T-SD-008-E:** po błędzie PLAYER/WWW nie pokazują fałszywych artist/title ani stanu PLAY.
  - **T-SD-008-F:** błąd pliku nie usuwa, nie modyfikuje ani nie przepisuje plików na SD.
  - **T-SD-008-G:** fizyczne wyjęcie karty daje ścieżkę `SD-007` / „Brak karty”, a nie pętlę retry pliku `SD-008`.
  - **T-SD-008-H:** błędny plik i powrót z innego źródła nie uruchamia zaległego audio; brak niepotrzebnych zapisów do NVS/Flash.
  - **T-SD-008-I:** uszkodzony plik po wcześniejszym potwierdzeniu metadanych → końcowy błąd bez STOP, osobno wskazany plik i widoczny błąd; pola bieżącego utworu i parametrów audio pozostają puste na PLAYER/WWW.
  - **T-SD-008-J:** odczyt A zawodzi, potem dostępność A wraca → bez samoczynnego audio i bez pominięcia A; świadome PLAY uruchamia właśnie A od początku, nie wznawia z pozycji błędu.
  - **T-SD-008-K:** plik A nadal jest nieczytelny przy świadomym PLAY po błędzie → jedna nieudana próba, widoczny błąd A, puste pola bieżącego audio, brak automatycznego ponowienia lub przejścia do B.
  - **T-SD-008-L:** po błędzie A i odzyskaniu karty spóźniony callback starej sesji nie uruchamia A ani kolejnego utworu; nowa świadoma próba PLAY ma własną sesję i nie powoduje równoległych dekoderów.

### 14.12. AUX — 6 wycofanych ID wymagań

Źródło AUX (wejście analogowe) zostało usunięte z produktu decyzją OWNER (VOX-HW-05, D091). Identyfikatory wymagań `AUX-001…006` oraz ich 48 scenariuszy `T-AUX-001-A…T-AUX-006-H` są **wycofane**: nie definiują żadnego zachowania i nie mogą zostać ponownie użyte ani przypisane innemu źródłu. Trwała wartość `SourceId` 4 pozostaje zarezerwowana; zapisane źródło startowe o tej wartości jest nieprawidłowe i podlega `SRC-005` (WEB/STOP z błędem konfiguracji). Pełna treść wycofanej normy pozostaje w historii repozytorium.

### 14.13. CTRL — 16 zachowanych ID wymagań, 14 aktywnych w tym wydaniu

#### CTRL-001 — Obrót enkodera w NORMAL: głośność na PLAYER, nawigacja w menu/listach

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** `CTRL-001-A`, doprecyzowane później przez `CTRL-016-A`. W trybie enkodera **NORMAL** i widoku `PLAYER` obrót zmienia wspólną normalną głośność. W trybie **REVERSED** obrót na PLAYER nie reguluje głośności: nawiguje po stacjach lub utworach aktywnego źródła, jeśli ma ono taką funkcję. W menu, katalogach i listach obrót w obu trybach jest nawigacją, nie regulacją głośności. Oba tryby pozostają dostępne w istniejących ustawieniach WWW.

**Warunki:** profil ma enkoder i jego aktywny adapter, urządzenie jest w stanie normalnej pracy, aktywny kontekst UI znany. Obrót CW/CCW ma wykonywać odpowiednią nawigację/regulację zgodną z ustawionym kierunkiem adaptera; zakres wielkości kroku, akceleracja i orientacja sprzętowa pozostają do weryfikacji.

**Wyjątki:** `LINE-001` blokuje normalną zmianę poziomu w `LINE OUT` (obrót na PLAYER nie może zmienić stałego poziomu ani `AVRCP 100%`); w `MUTE` wolno zmieniać nastawę bez samoczynnego UNMUTE (`MUTE-002`); obowiązuje limit `VOL-003`. Gdy profil nie ma enkodera, nie tworzymy pozornego wejścia, nie przejmujemy funkcji z 3×SW bez osobnego ustalenia. W standby obrót nie budzi i nie jest kolejkowany (`PWR-007`). W czasie OTA/Recovery właściwa polityka bezpieczeństwa ma pierwszeństwo. Widok wyświetlacza i nawigacja nie mogą restartować aktualnego odtwarzania tylko wskutek obracania selektora.

**Trwałość:** zdarzenia obrotu i pozycja kursora tylko **RAM**; normalna nastawa głośności zachowuje istniejącą, zatwierdzoną politykę `VOL-001/002` oraz ograniczenia zapisu. Brak zapisu do Flash/NVS przy samym poruszaniu kursorem; krok/akceleracja/kierunek i ewentualna trwałość ich konfiguracji **OTWARTE — `Q-CTRL-ENCODER-PARAMS`**.

**Testy akceptacyjne:**

- **T-CTRL-001-A:** WEB na PLAYER, NORMAL → CW/CCW reguluje jedną wspólną głośność, nie zmienia stacji ani aktywnego źródła.
  - **T-CTRL-001-B:** BT, DLNA, HA lub SD na PLAYER w trybie NORMAL → obrót reguluje wspólną normalną nastawę CORE, z zachowaniem zatwierdzonych wyjątków źródła.
  - **T-CTRL-001-C:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-001-D:** otwarte menu/lista DLNA/SD/stacji → obrót nawigacja po pozycjach, nie zmienia głośności ani nie uruchamia pliku bez wyboru.
  - **T-CTRL-001-E:** aktywne LINE OUT, tryb NORMAL → obrót na PLAYER nie zmienia stałego poziomu LINE ani wyciszenia; pozostaje napis `LINE`.
  - **T-CTRL-001-F:** aktywne MUTE i tryb enkodera NORMAL → obrót zmienia normalną nastawę, ale na wyjściu jest cisza aż do świadomego UNMUTE.
  - **T-CTRL-001-G:** urządzenie w standby → obrót nie wybudza, nie zmienia źródła i nie uruchamia zaległego audio po WAKE.
  - **T-CTRL-001-H:** profil bez enkodera (np. DIN0 z odpowiednią capability) → brak wywołań brakującego wejścia i brak regresji 3×SW/WWW.

#### CTRL-002 — Krótki klik enkodera na PLAYER: wspólna akcja PLAY/PAUSE

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** 2026-12-01 (`CTRL-002-A`). Krótkie naciśnięcie enkodera **na PLAYER** generuje wspólną akcję transportową PLAY/PAUSE bieżącego źródła **tylko gdy źródło obsługuje odpowiednią funkcję**. Adapter emituje zdarzenie CORE, a nie lokalny, odrębny algorytm obsługi audio.

**Warunki:** stan normalnej pracy, istnieje enkoder, widok PLAYER, źródło aktywne; ostateczna akcja jest zależna od potwierdzonego stanu odtwarzania i capability źródła (`BTRX-004/013/016`, `WEB-*`, `DLNA-*`, `SD-*`, `HA-*`).

**Wyjątki i zasada (`CTRL-006`):** dla źródła obsługującego PLAY/STOP bez PAUSE wspólny klik przełącza PLAY/STOP (WEB). Nie wprowadzać jednak domyślnego STOP dla jawnego PAUSE w DLNA (`DLNA-037`) ani dla braku sterowania muzyką HA (`HA-011`); bez automatycznej zmiany źródła. **Doprecyzowane później (`CTRL-007`,):** krótki klik w menu/listach zatwierdza podświetloną pozycję; sam obrót jedynie nawiguje. Standby: klik nie budzi (`PWR-007`); OTA/Recovery zgodnie z ochroną systemu.

**Trwałość:** zdarzenie i stan oczekiwania transportu tylko **RAM**. Klik nie może zapisywać do Flash/NVS nowego stanu odtwarzania ani zmieniać źródła startowego. Parametry debounce/długiego naciśnięcia/dwukliku **OTWARTE — `Q-CTRL-CLICK-TIMING`**.

**Testy akceptacyjne:**

- **T-CTRL-002-A:** DLNA PLAY → krótki klik na PLAYER → PAUSE (jeśli transport wspiera); drugi klik → PLAY z tej samej pozycji i bez zmiany źródła.
  - **T-CTRL-002-B:** SD PLAY → klik na PLAYER → PAUSE → kolejny klik → PLAY od zapisanej pozycji; bez restartu MCU.
  - **T-CTRL-002-C:** BT aktywne i potwierdzony PLAY/PAUSE → klik generuje prawidłowe polecenie AVRCP wg `BTRX-004`, bez duplikatów oczekującej komendy (`BTRX-016`).
  - **T-CTRL-002-D:** BT z nieznanym stanem → jedna komenda PLAY zgodnie z `BTRX-013/022`, a nie losowe toggle.
  - **T-CTRL-002-E:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-002-F:** klik na PLAYER z poprawnie obsługiwanym transportem nie zmienia normalnej głośności, MUTE ani konfiguracji startowej.
  - **T-CTRL-002-G:** standby → klik nie wybudza i nie powoduje odroczonego PLAY po POWER.
  - **T-CTRL-002-H:** profil bez enkodera → brak awarii/pozornej komendy; WWW/3×SW wciąż wywołują wspólną semantykę źródła.

#### CTRL-003 — Domyślne przypisanie trzech SW: PREV / PLAY-PAUSE / NEXT

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** 2026-12-01 (`CTRL-003-A`). Domyślny **logiczny** układ sterowania: `SW1 = PREV`, `SW2 = PLAY/PAUSE`, `SW3 = NEXT`; wszystkie wysyłają te same zdarzenia CORE co odpowiednie polecenia z WWW i używają semantyki aktywnego źródła.

**Warunki:** normalna praca, poprawnie wykryty adapter 3×SW, profil wspiera 3 przyciski; rzeczywiste GPIO są zdefiniowane przez profil/capabilities, nie przez globalny kontrakt. Przyciski obsługują rozstrzygnięte różnice: WEB lista bez zawijania (`WEB-006/017`), DLNA/SD odpowiednie tryby i pętle, BT AVRCP (`BTRX-017`).

**Wyjątki:** SW2 dziedziczy zatwierdzoną w semantykę `CTRL-006` (PLAY/STOP tylko dla źródeł z PLAY i STOP, ale bez PAUSE; pozostałe wyjątki źródłowe nadal obowiązują); nie nadpisywać lokalnej konfiguracji przycisków ani nie zakładać możliwości jej zmiany — **`Q-CTRL-SW-CONFIG` OTWARTE**. `PWR-007` zabrania wybudzenia zwykłym SW; oddzielne, dedykowane POWER nie jest SW2. Żadna akcja SW nie ma samoczynnie przełączać źródeł. Długie naciśnięcia nie wykonują dodatkowych akcji i nie uruchamiają autorepeat (`CTRL-013`). Kombinacje kilku przycisków nie otrzymują dodatkowej funkcji bez osobnej decyzji.

**Trwałość:** domyślny układ jest kontraktem firmware/profile; nie dopisywać przy każdym kliknięciu konfiguracji do Flash/NVS. Ewentualna trwałość i zakres później zaakceptowanego mapowania użytkownika pozostaje do osobnej decyzji. Stan przycisku i debounce: RAM/runtime.

**Testy akceptacyjne:**

- **T-CTRL-003-A:** WEB gra → SW1 wysyła PREV, SW3 NEXT zgodnie z WEB; bez zmiany źródła i bez niezależnej ścieżki audio.
  - **T-CTRL-003-B:** WEB na pierwszej/ostatniej stacji → SW1/SW3 przestrzegają braku zawijania i nie restartują granicznej stacji.
  - **T-CTRL-003-C:** DLNA/SD PLAY → SW1/SW3 uruchamiają odpowiedni utwór według wybranego trybu, tak jak adapter WWW.
  - **T-CTRL-003-D:** DLNA/SD STOP → SW1/SW3 zmieniają wyłącznie wybór pliku i nie rozpoczynają audio; PAUSE stosuje reguły danego źródła.
  - **T-CTRL-003-E:** BT aktywne → SW1/SW3 wysyłają AVRCP PREV/NEXT, nie przełączają `SourceId` ani stacji WEB.
  - **T-CTRL-003-F:** SW2 odpowiada temu samemu transportowemu PLAY/PAUSE co krótki klik enkodera na PLAYER, z zachowaniem wyjątków źródła.
  - **T-CTRL-003-G:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-003-H:** standby → SW1/SW2/SW3 nie budzą urządzenia i nie powodują zaległej akcji po POWER; brak zapisów NVS od kliknięć.

#### CTRL-004 — Długie przytrzymanie enkodera na PLAYER: funkcja zależna od źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** 2026-12-01. Gdy wyświetlany jest normalny PLAYER, długie naciśnięcie enkodera otwiera kontekstowy widok zgodny z aktywnym `SourceId`, bez uruchamiania osobnej komendy PLAY/STOP i bez przełączania źródła:
  - **WEB Radio:** otwórz **wybór stacji** (`WEB-*`). Samo otwarcie widoku nie wybiera ani nie uruchamia stacji.
  - **Bluetooth RX:** przejdź do **sterowania telefonem** w kontekście BT (`BTRX-*`). Samo otwarcie nie wysyła AVRCP PLAY, PAUSE, STOP ani NEXT/PREV i nie łączy automatycznie telefonu.
  - **DLNA / SD:** otwórz **wybór utworu / pliku** z bieżącej biblioteki lub karty. Otwarcie nie przerywa bieżącego odtwarzania; świadomy wybór pliku podlega wcześniej zatwierdzonemu `DLNA-002/005` i `SD-001` (odtwarzanie po wyborze).
  - **HA:** **Doprecyzowane najnowszą decyzją (`HA-011`)** — co najwyżej otwórz podgląd informacji o dźwięku HA; bez elementów sterowania HA. Sam gest nie wysyła PLAY ani nie zmienia źródła.

**Warunki:** rzeczywista capability enkodera i normalny widok PLAYER; aktualne źródło jest obsługiwane przez profil. Otwierany widok ma korzystać ze wspólnej nawigacji CORE; obecność telefonu, serwera i karty jest prezentowana zgodnie z kontraktem danego źródła.

**Wyjątki:** `PWR-007` — długi klik nie budzi standby; Recovery/OTA mogą mieć odrębne priorytety bezpieczeństwa. Na profilach bez enkodera nie występuje zdarzenie. W zwykłych menu/listach długie przytrzymanie nie wykonuje akcji (`CTRL-010`); specjalne ekrany OTA/Recovery zachowują własne reguły bezpieczeństwa. Próg czasowy oraz tłumienie krótkiego kliku/dwukliku po rozpoznaniu long są wymaganiami wejściowymi do późniejszej decyzji (`Q-CTRL-CLICK-TIMING`); pojedynczy gest nie może wywołać kilku akcji.

**Trwałość:** otwarcie kontekstowego widoku, fokus, stan przytrzymania i wskaźnik źródła — wyłącznie **RAM**; bez zapisów Flash/NVS i bez zmiany trwałego źródła startowego. Następstwa *późniejszego świadomego wyboru* podlegają osobnym wymaganiom źródła.

**Testy akceptacyjne:**

- **T-CTRL-004-A:** WEB na PLAYER → long → otwarcie listy stacji; dotychczasowe audio nieprzerwane, brak PLAY i zmiany `SourceId`.
  - **T-CTRL-004-B:** WEB bez wybranej stacji → long → wybór stacji dostępny; bez automatycznego wyboru pierwszej i bez audio.
  - **T-CTRL-004-C:** BT aktywne, telefon połączony → long → sterowanie telefonem, bez samoistnego polecenia AVRCP i bez przełączenia źródła.
  - **T-CTRL-004-D:** BT bez telefonu → long → kontekst sterowania BT nie inicjuje połączenia i nie tworzy fałszywego stanu PLAY; szczegóły wyglądu zgodnie z istniejącą prezentacją BT.
  - **T-CTRL-004-E:** DLNA gra utwór A → long → widok wyboru utworów, A nadal gra do świadomego wyboru B albo polecenia transportowego.
  - **T-CTRL-004-F:** SD gra utwór A → long → lista plików, bez przerwania A; świadomy wybór B uruchamia B wg `SD-001`.
  - **T-CTRL-004-G:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-004-H:** standby/profil bez enkodera → long nie budzi i nie generuje akcji; brak zapisu Flash/NVS.

#### CTRL-005 — Dwuklik enkodera na PLAYER: lista dostępnych źródeł, bez natychmiastowego przełączania

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** 2026-12-01 (`CTRL-005-A`). Dwuklik na PLAYER otwiera **listę dostępnych źródeł**, z opcjami wynikającymi z capabilities. **Sam dwuklik nie zmienia `SourceId`, nie zatrzymuje bieżącego audio i nie uruchamia żadnego innego źródła.**

**Warunki:** normalny PLAYER i enkoder aktywny sprzętowo; lista uwzględnia wyłącznie fizycznie wspierane źródła (`SRC-004-C`), a czasowo niedostępne źródło wspierane przez profil zachowuje reguły `SRC-004` po *świadomym wyborze*.

**Wyjątki:** na profilach bez enkodera brak akcji. W standby nie budzi (`PWR-007`); OTA i Recovery nadrzędne. Późniejsze zatwierdzenie wyboru źródła w liście jest odrębnym zdarzeniem CORE, które może wykonać przełączenie zgodnie z `SRC-001/002/004`; sama nawigacja nie gra. **Zatwierdzanie pozycji:** krótki klik zgodnie z `CTRL-007`. Zatwierdzona kolejność źródeł to **WEB → BT → HA → DLNA → SD** (`UI-009`), z ukrywaniem źródeł nieobsługiwanych przez profil.

**Trwałość:** widoczność selektora i kursor w **RAM**; bez zapisu Flash/NVS, bez zmiany domyślnego źródła startowego; nie nadpisuj konfiguracji po otwarciu widoku.

**Testy akceptacyjne:**

- **T-CTRL-005-A:** WEB gra → dwuklik → lista źródeł, WEB nadal gra, `SourceId=WEB`.
  - **T-CTRL-005-B:** BT gra → dwuklik → lista źródeł, bez AVRCP STOP/PAUSE do czasu świadomego wyboru źródła.
  - **T-CTRL-005-C:** profil bez SD → dwuklik → źródła bez capability nie są wyświetlane.
  - **T-CTRL-005-D:** profil z SD, ale bez karty → lista pokazuje SD jako capability; wybranie SD zgodnie z `SRC-004` informuje o braku gotowości.
  - **T-CTRL-005-E:** po wejściu w listę samo przesuwanie kursora nie przełącza źródła ani nie restartuje strumienia.
  - **T-CTRL-005-F:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-005-G:** długie naciśnięcie nie może jednocześnie wygenerować dwukliku; osobne poprawne rozpoznawanie gestów.
  - **T-CTRL-005-H:** standby i profil bez enkodera → dwuklik bez wybudzenia i bez skutków ubocznych; brak zapisu NVS/Flash.

#### CTRL-006 — Wspólny PLAY/PAUSE dla źródła bez PAUSE: PLAY/STOP

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** 2026-12-01 (`CTRL-006-A`). Jeśli aktywne źródło udostępnia **PLAY i STOP**, ale nie obsługuje **PAUSE**, wspólny transportowy przycisk PLAY/PAUSE działa jak **PLAY/STOP**: gdy poprawnie odtwarza → STOP; gdy jest zatrzymane i ma prawidłowy materiał do uruchomienia → PLAY. Nie deklaruj nieistniejącego stanu PAUSE.

**Warunki:** normalne, źródłowo świadome sterowanie przyciskiem enkodera `CTRL-002`, SW2 `CTRL-003` oraz równoważnymi adapterami, które wysyłają wspólne zdarzenie PLAY/PAUSE. Typowy przypadek: **WEB Radio**, w którym kolejne naciśnięcia zatrzymują i rozpoczynają wybraną stację bez jej zmieniania.

**Wyjątki:** źródła z prawdziwym PAUSE (np. SD/DLNA przy wspieranym transporcie, BT AVRCP według potwierdzonego stanu) zachowują PLAY/PAUSE i nie korzystają z zastępczego STOP. Brak wybranej stacji WEB nie może uruchomić pierwszej z listy (`WEB-001/004/018`). Dla **HA** i konkretnego **DLNA** bez obsługi wstrzymania nie nadpisujemy wcześniejszych reguł `HA-011` (**brak lokalnego pilota HA**) i `DLNA-037` (**pozostań na PLAY, pokaż niedostępność PAUSE**); nie zmieniamy semantyki *jawnego polecenia PAUSE* na STOP. Błędy, buforowanie, oczekujące AVRCP, stan UNKNOWN i brak materiału podlegają uprzednio zatwierdzonym wymaganiom źródłowym; brak domyślnej dodatkowej komendy.

**Trwałość:** jedynie chwilowy stan transportu w **RAM**; bez zapisów NVS/Flash spowodowanych przełączeniem PLAY/STOP, bez zmiany źródła startowego i bez automatycznego odtwarzania po restarcie/standby.

**Testy akceptacyjne:**

- **T-CTRL-006-A:** WEB ma wybraną stację i gra → SW2/krótki klik → STOP, brak audio i puste pola bieżącego utworu (`WEB-034`).
  - **T-CTRL-006-B:** WEB po STOP z zachowaną stacją → ponowne SW2/krótki klik → PLAY tej stacji, bez automatycznego wyboru innej.
  - **T-CTRL-006-C:** WEB po restarcie bez wybranej stacji → krótki klik/SW2 niczego nie uruchamia i prosi o wybór (`WEB-004`).
  - **T-CTRL-006-D:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-006-E:** DLNA/SD z natywnym PAUSE → wspólny przycisk w PLAY daje PAUSE, nie STOP; ponowne PLAY wraca do pozycji (`DLNA-011`, `SD-005`).
  - **T-CTRL-006-F:** aktywne BT → sterowanie AVC/AVRCP zachowuje `BTRX-004/013/016/022`, bez lokalnego, nieuprawnionego STOP.
  - **T-CTRL-006-G:** DLNA dla materiału bez PAUSE → jawne PAUSE nie zatrzymuje muzyki, informacja o niedostępności zgodnie z `DLNA-037`; dla HA fizyczny przycisk nie wysyła komend transportu do HA (`HA-011`).
  - **T-CTRL-006-H:** przy STOP/PLAY z WEB nie ma restartu MAIN, zapisu Flash/NVS ani zmiany źródła; MUTE i LINE OUT zachowują swoje stany.

#### CTRL-007 — Krótki klik enkodera w menu/listach: zatwierdzenie podświetlonej pozycji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** Krótki pojedynczy klik w otwartym menu, selektorze źródła albo na liście pozycji **zatwierdza aktualnie podświetlony element**. Obrót wybiera element, a nie od razu wykonuje jego akcję (`CTRL-001`).

**Warunki i działanie:** w selektorze źródeł klik wybiera źródło zgodnie z `SRC-001/002/004`; w WEB Radio potwierdzenie stacji działa wg `WEB-002/003`; w katalogu DLNA/SD potwierdzenie konkretnego pliku świadomie rozpoczyna odtwarzanie (`DLNA-002/005`, `SD-001`); w menu ustawień klik otwiera podmenu albo zatwierdza wskazaną akcję zgodnie z jej odrębnymi regułami.

**Wyjątki:** otwarcie widoku i obrót kursora nie uruchamiają audio. Pusta lista, nieprawidłowa pozycja lub element niedostępny nie mogą uruchamiać sąsiadującej pozycji. Pozycja z capability, ale czasowo niegotowa, podlega `SRC-004`; źródła bez capability w ogóle nie pojawiają się w selektorze. Operacje krytyczne/destrukcyjne (np. factory reset, OTA) nie wynikają automatycznie z pojedynczego kliknięcia i wymagają osobnej zatwierdzonej polityki. `PWR-007` zabrania wybudzenia zwykłym kliknięciem; profil bez enkodera nie generuje gestu. Zasady aktywnego i nieaktywnego HA (`HA-004/005`) nadal obowiązują i nie mogą zostać obejście przez tę regułę.

**Trwałość:** kursor, stan wejściowy gestu i otwarcie podmenu — **RAM**; wybór pliku nie zapisuje pozycji do NVS/Flash. Klik na rzeczywistym ustawieniu trwałym korzysta wyłącznie z jego własnej, wcześniej zatwierdzonej polityki zapisu; samo przesuwanie/otwieranie menu nie powoduje zapisów. Zmiana źródła podczas pracy nie nadpisuje `SRC-005`.

**Testy akceptacyjne:**

- **T-CTRL-007-A:** WEB gra → dwuklik na PLAYER → selektor → obrót bez zmiany `SourceId` ani audio → krótki klik na BT dopiero wybiera BT.
  - **T-CTRL-007-B:** WEB gra stacja A → wejście w listę → obrót do B bez przerwania A → klik na B zmienia i gra B (`WEB-002`).
  - **T-CTRL-007-C:** WEB jest STOP → klik w stację B w liście wybiera B, ale nie uruchamia audio (`WEB-003`).
  - **T-CTRL-007-D:** DLNA gra A → obrót w katalogu bez przerwania A → klik na B zatrzymuje A i rozpoczyna B (`DLNA-005`).
  - **T-CTRL-007-E:** SD w menu listy → krótki klik w plik uruchamia wybrany plik (`SD-001`); klik w katalog tylko go otwiera i nie rozpoczyna utworu.
  - **T-CTRL-007-F:** profil bez SD → brak tej pozycji; klik na pustą/niedostępną pozycję nie wybiera przypadkowego sąsiada ani nie generuje PLAY.
  - **T-CTRL-007-G:** wejście w podmenu i samo podświetlenie opcji nie zapisują nic do Flash/NVS; ewentualne zatwierdzone ustawienie zapisuje się wyłącznie według własnego kontraktu.
  - **T-CTRL-007-H:** standby/Recovery/profil bez enkodera → brak zwykłej akcji klik i brak obejścia `PWR-007` lub polityki bezpieczeństwa.

#### CTRL-008 — Dwuklik w menu/listach: powrót o jeden poziom

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** dwuklik wraca dokładnie o jeden poziom nawigacji. LONG w zwykłym menu i listach jest no-op (`CTRL-010`).

**Warunki i działanie:** gdy otwarte jest podmenu/lista/selektor, poprawnie rozpoznany dwuklik cofa **dokładnie jeden poziom hierarchii nawigacji**, bez zatwierdzenia podświetlonej pozycji. Z głównego menu (lub najwyższego widoku nawigacji) wraca do PLAYER, jeśli jest to ekran nadrzędny. Na normalnym PLAYER dwuklik zachowuje osobną, wcześniejszą regułę `CTRL-005`: otwiera listę dostępnych źródeł i nie zmienia `SourceId`.

**Wyjątki:** dwuklik nie może uruchomić zatwierdzenia krótkiego kliku (`CTRL-007`) ani funkcji long (`CTRL-004/009`). Samo cofnięcie nie może wywołać PLAY/STOP, zmiany źródła ani restartu dekodera. W trakcie krytycznej operacji/ekranu potwierdzenia obowiązuje specyficzna polityka bezpieczeństwa, która może zabronić cofnięcia; szczegóły pozostają OTWARTE, a brak autoryzacji nie może zostać ominięty. Profil bez enkodera nie otrzymuje gestu, a standby nie jest wybudzany (`PWR-007`). **Długie naciśnięcie w zwykłym menu/listach jest rozstrzygnięte: brak akcji (`CTRL-010`).**

**Trwałość:** nawigacyjny stos widoków, stan gestu i pozycja kursora tylko **RAM**; brak zapisu Flash/NVS i brak wpływu na trwałą konfigurację źródła startowego.

**Testy akceptacyjne:**

- **T-CTRL-008-A:** PLAYER → dwuklik → wybór źródeł, bez zmiany źródła (`CTRL-005`).
  - **T-CTRL-008-B:** menu główne → podmenu AUDIO → dwuklik → menu główne, bez przejścia bezpośrednio na PLAYER.
  - **T-CTRL-008-C:** menu główne → podmenu AUDIO → podmenu EQ → dwuklik → AUDIO, czyli dokładnie jeden poziom wstecz.
  - **T-CTRL-008-D:** menu główne → dwuklik → PLAYER, bez zatwierdzenia zaznaczonej pozycji.
  - **T-CTRL-008-E:** DLNA/SD podczas odtwarzania → dwuklik w przeglądarce folderów cofa widok, a materiał nadal gra; brak automatycznego wyboru pliku.
  - **T-CTRL-008-F:** dwuklik podczas ruchu kursora nie generuje dwóch krótkich klików, PLAY, STOP ani przypadkowej zmiany źródła.
  - **T-CTRL-008-G:** long na PLAYER pozostaje funkcją `CTRL-004/009`, a dwuklik w menu pozostaje WSTECZ; oba gesty nie nakładają się.
  - **T-CTRL-008-H:** standby/profil bez enkodera → dwuklik nie budzi i nie modyfikuje pamięci trwałej; w trybie OTA/Recovery nie omija zabezpieczeń.

#### CTRL-009 — Długie naciśnięcie enkodera na PLAYER przy HA: ekran informacji i sterowania HA

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** Dla `SourceId=HA`, long na PLAYER może otworzyć **widok informacji o bieżącym dźwięku**. Nie jest to pilot do Home Assistant, nie uruchamia muzyki i nie steruje utworami (`HA-011`).

**Warunki i działanie:** normalny PLAYER, źródło HA dostępne wg capabilities, dekoder/transport może być w stanie PLAY, STOP, PAUSE, ERROR lub oczekiwania. Ekran pokazuje tylko wiarygodny wspólny stan HA i dostępną nawigację; widok nie zawiera poleceń sterujących muzyką HA; wyświetla tylko dostępne metadane i stan dźwięku. Sam gest wejścia w widok nie wysyła PLAY/PAUSE/STOP, nie inicjuje połączenia i nie zmienia `SourceId`.

**Wyjątki:** przy `standby` gest nie budzi (`PWR-007`). Przy braku odpowiednich informacji panel ma pola puste; nie fabrykuj metadanych. Ekran nie tworzy własnej kolejki ani nie przejmuje źródła z zewnątrz. Sterowanie muzyką HA z VoxOne nie należy do kontraktu (`HA-011`); nowe jawne rozpoczęcie tego samego materiału pochodzi z HA (`HA-012`). Widok nie dodaje funkcji sterowania i używa istniejącego układu; nie przerabiać innych wyświetlaczy.

**Trwałość:** otwarcie widoku i kursor w **RAM**; żadnego zapisu Flash/NVS ani zmiany trwałego źródła startowego. Rzeczywista akcja w widoku stosuje trwałość swojego wymaganego polecenia.

**Testy akceptacyjne:**

- **T-CTRL-009-A:** HA aktywne, nie gra → long na PLAYER → widok HA bez samoistnego PLAY i bez zmiany źródła.
  - **T-CTRL-009-B:** HA gra A → long → widok informacji HA, A gra dalej bez restartu lub przerwania.
  - **T-CTRL-009-C:** po wejściu do widoku HA nie są wysyłane dodatkowe komendy transportowe/WS do HA.
  - **T-CTRL-009-D:** podczas PAUSE/STOP pola bieżącego utworu respektują `HA-006`, bez fałszywych metadanych.
  - **T-CTRL-009-E:** podczas błędu strumienia ekran odzwierciedla błąd `HA-007`, bez automatycznego retry i bez skoku na WEB.
  - **T-CTRL-009-F:** widok HA nie oferuje komend PLAY/PAUSE/NEXT/PREV do Home Assistant; użytkownik zarządza muzyką w HA.
  - **T-CTRL-009-G:** long HA nie zmienia nastaw LINE/MUTE, nie zapisuje Flash/NVS i nie dokonuje samoczynnego wyboru stacji/utworu.
  - **T-CTRL-009-H:** brak enkodera/standby → brak funkcji long; nie ma naruszeń konfiguracji źródła startowego ani zabezpieczeń OTA/Recovery.

#### CTRL-010 — Długie naciśnięcie enkodera w menu i listach: brak akcji

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** Długie naciśnięcie enkodera w menu, podmenu, liście, selektorze źródła, przeglądarce DLNA/SD lub innym otwartym widoku nawigacyjnym **niczego nie wykonuje**. Nawigacja WSTECZ korzysta z **dwukliku** (`CTRL-008`), a zatwierdzanie pozycji z krótkiego kliku (`CTRL-007`).

**Warunki:** prawidłowo rozpoznany gest LONG przy aktywnym widoku menu/listy; widok PLAYER jest osobnym kontekstem i stosuje `CTRL-004/009`, **bez zmian**.

**Wyjątki:** dedykowany przycisk POWER jest osobnym zdarzeniem i nie dziedziczy tej reguły. Tryby Recovery/OTA i dedykowane fizyczne procedury bezpieczeństwa zachowują własne, odrębne kontrakty — nie utożsamiać ich z normalnym menu. Na profilach bez enkodera gest nie występuje. W standby long nie budzi VoxOne (`PWR-007`). Długi gest nie może przypadkiem wygenerować krótkiego kliknięcia ani dwukliku; dokładny próg i debounce nadal **OTWARTE** (`Q-CTRL-CLICK-TIMING`).

**Trwałość:** rozpoznanie gestu/stan bieżącego widoku tylko **RAM**; brak zmiany konfiguracji i zapisów Flash/NVS.

**Testy akceptacyjne:**

- **T-CTRL-010-A:** menu główne → long → bez otwarcia podmenu i bez powrotu do PLAYER.
  - **T-CTRL-010-B:** podmenu AUDIO → long → ten sam widok i ta sama pozycja kursora.
  - **T-CTRL-010-C:** lista stacji WEB → long → bez zmiany stacji i bez restartu audio.
  - **T-CTRL-010-D:** lista plików DLNA/SD → long → bez wyboru pliku i bez PLAY/STOP.
  - **T-CTRL-010-E:** lista wyboru źródeł → long → brak zmiany `SourceId`.
  - **T-CTRL-010-F:** dwuklik w tym samym menu nadal cofa dokładnie jeden poziom (`CTRL-008`).
  - **T-CTRL-010-G:** long w menu nie generuje także krótkiego potwierdzenia pozycji ani dwóch klików (`CTRL-007/008`).
  - **T-CTRL-010-H:** long na PLAYER nadal otwiera kontekst źródła (`CTRL-004/009`), a w standby/profilu bez enkodera nie wykonuje akcji ani zapisów NVS.
- **T-CTRL-010-I:** LONG/VeryLong w SOURCE oraz przeglądarkach DLNA/SD nie zamyka widoku, nie wybiera pozycji i nie wywołuje PLAY; dedykowany POWER zachowuje swoje działanie.

#### CTRL-011 — Trzy przyciski SW w menu/listach: góra / zatwierdź / dół

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** W menu, podmenu i listach obowiązuje kontekstowe przypisanie: **SW1 = pozycja w górę, SW2 = zatwierdź, SW3 = pozycja w dół**. Na ekranie PLAYER domyślne `CTRL-003` pozostaje **SW1 = PREV, SW2 = PLAY/PAUSE (ewentualnie PLAY/STOP wg `CTRL-006`), SW3 = NEXT**.

**Warunki:** urządzenie w normalnym trybie pracy, profil posiada odpowiednie wejścia, dostępny jest widok listy/menu. Nawigacja SW w menu musi używać tego samego modelu kursora i zatwierdzenia co obrót i krótki klik enkodera (`CTRL-001/007`). Jedynie SW2 uruchamia zatwierdzaną akcję; SW1/SW3 samoistnie nie przełącza źródeł, nie zmienia ustawień i nie uruchamia odtwarzania.

**Wyjątki:** na krańcach list i w widokach bez pozycji nie wolno wybierać błędnego indeksu ani uruchamiać sąsiadującej pozycji; **kursor zatrzymuje się na pierwszej/ostatniej pozycji** (`CTRL-015`); nie zawija się. Potwierdzenie operacji destrukcyjnej lub chronionej nadal wymaga odrębnej autoryzacji/zatwierdzenia. W standby SW nie budzą (`PWR-007`). Ewentualna konfiguracja własnych przypisań SW pozostaje `Q-CTRL-SW-CONFIG` — **OTWARTE**; długie przytrzymania są już rozstrzygnięte w `CTRL-013` (bez dodatkowej akcji). Poza normalnym menu/PLAYER szczególne ekrany mogą wymagać osobnej decyzji.

**Trwałość:** stan kursora i obsługa kliknięć SW tylko **RAM**, bez zapisów do Flash/NVS. Faktycznie zatwierdzone ustawienia zapisują się wyłącznie według własnego kontraktu (np. `VOL-002`, `SD-004`).

**Testy akceptacyjne:**

- **T-CTRL-011-A:** menu z 5 pozycjami → SW3 przesuwa kursor o jedną pozycję w dół bez otwierania jej.
  - **T-CTRL-011-B:** w tym samym menu → SW1 przesuwa kursor o jedną pozycję w górę bez zmiany aktywnego źródła.
  - **T-CTRL-011-C:** w podmenu → SW2 zatwierdza wskazaną pozycję, tak jak krótki klik enkodera (`CTRL-007`).
  - **T-CTRL-011-D:** selektor źródeł → SW1/SW3 zmieniają podświetlenie, ale dopiero SW2 wybiera źródło zgodnie z `SRC-001/004`.
  - **T-CTRL-011-E:** lista WEB/SD/DLNA → SW2 na pozycji wykonuje tę samą akcję co krótki klik enkodera, z zachowaniem specyficznych zasad PLAY i wyboru.
  - **T-CTRL-011-F:** podczas muzyki z WEB na PLAYER SW1=PREV, SW2=PLAY/STOP, SW3=NEXT; w otwartym menu te przyciski nie sterują stacjami ani dźwiękiem.
  - **T-CTRL-011-G:** podczas aktywnego BT na PLAYER SW1/SW3 wysyłają zgodne AVRCP NEXT/PREV; w menu przesuwają tylko kursor i nie wysyłają AVRCP.
  - **T-CTRL-011-H:** na granicy/pustej liście, w standby i przy operacji chronionej brak przypadkowego wyboru, wybudzenia, obejścia autoryzacji oraz zbędnych zapisów Flash.

#### CTRL-012 — Pilot IR i wspólne akcje CORE (ID historyczne poza zakresem wydania)

**Status normy:** ZAKRES WYCOFANY dla bieżącego wydania decyzją SCOPE-A. ID pozostaje w katalogu dla identyfikowalności; poniższy opis nie jest aktywnym celem implementacji ani kryterium odbioru.

**Opis historyczny, niewymagany w tym wydaniu:** skonfigurowane przyciski IR **PLAY, PAUSE, STOP, NEXT, PREV, VOL, POWER** miały wywoływać odpowiednie akcje wspólnego CORE; nie tworzyło to odrębnej polityki transportu zależnej od pilota. Ponowna aktywacja wymagałaby nowej decyzji właściciela.

**Warunki historyczne:** profil i konfiguracja miały obsługiwać odbiornik IR, a prawidłowo zdekodowany kod być przypisany do akcji. Ta możliwość nie jest capability bieżącego wydania. Obowiązujące zasady POWER i głośności dla działających adapterów pozostają w `PWR-007`, `VOL-001/003`, `LINE-001` i `MUTE-*`.

**Wyjątki historyczne:** IR nie nadawałby źródłom nieobsługiwanych możliwości: brak AVRCP/PAUSE zachowuje właściwą politykę BT, HA i DLNA. POWER nie może przerwać krytycznego OTA (`PWR-008`). Brak odbiornika IR nie jest błędem źródła; nierozpoznany kod nie wykonuje żadnej akcji. Dawne pytania o kody/mapowanie i repetycję IR nie są otwartymi decyzjami bieżącego wydania.

**Trwałość historyczna:** pojedyncze zdarzenia IR i stan repeat miały być tylko w RAM. Nie zatwierdza się teraz konfiguracji mapowania ani nowego zapisu Flash/NVS; obowiązujące zasady działających przycisków transportowych pozostają bez zmian.

**Testy historyczne — 8 ID zachowanych, niewymagane dla bieżącego wydania:**

- **T-CTRL-012-A:** WEB gra → IR NEXT/PREV ma taką samą semantykę jak WWW/3×SW, w tym brak zapętlenia na granicy playlisty.
  - **T-CTRL-012-B:** BT aktywne i połączone → IR NEXT/PREV sterują AVRCP; nie wybierają stacji WEB ani źródła.
  - **T-CTRL-012-C:** DLNA/SD w PLAY/PAUSE/STOP → IR PLAY/PAUSE/STOP/NEXT/PREV odpowiada identycznym akcjom CORE, z istniejącymi wyjątkami danego źródła.
  - **T-CTRL-012-D:** *(scenariusz wycofany — źródło AUX usunięte z produktu, VOX-HW-05; ID nie może być ponownie użyte)*
  - **T-CTRL-012-E:** IR VOL+/VOL− respektuje wspólny limit (`VOL-003`), LINE OUT i MUTE; nie omija polityki synchronizacji BT.
  - **T-CTRL-012-F:** IR POWER w standby w ramach obsługi POWER/WAKE inicjuje dozwolone wybudzenie, ale IR PLAY/NEXT/VOL nie wybudzają (`PWR-007`).
  - **T-CTRL-012-G:** podczas krytycznego OTA IR POWER nie przełącza standby i nie narusza procesu aktualizacji (`PWR-008`).
  - **T-CTRL-012-H:** profil bez IR lub nierozpoznany kod IR: brak niezamierzonych zmian audio/źródła/konfiguracji i brak zbędnych zapisów Flash/NVS.

#### CTRL-013 — Długie przytrzymanie SW bez dodatkowej funkcji i bez autorepeat

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** Długie przytrzymanie któregokolwiek z trzech przycisków SW **nie uruchamia funkcji alternatywnej** i **nie powoduje powtarzania akcji**. Jedno fizyczne naciśnięcie SW, także długie, odpowiada najwyżej **jednej zwykłej akcji** przypisanej temu przyciskowi w aktualnym widoku (`CTRL-003`, `CTRL-011`).

**Warunki:** poprawnie rozpoznana krawędź naciśnięcia i jej zwolnienie w normalnym trybie pracy. Na PLAYER: odpowiednio PREV / PLAY-PAUSE lub PLAY-STOP / NEXT. W menu/listach: góra / zatwierdź / dół. Trzymanie do momentu zwolnienia nie generuje następnych akcji.

**Wyjątki:** przycisk SW bez odpowiedniej capability pozostaje nieobecny; w standby SW nie wybudzają (`PWR-007`). Operacje Recovery, serwisowe i fizyczne sekwencje bezpieczeństwa zachowują własne, niezależne reguły — nie zmieniać ich przez ogólny kontrakt menu. Gest jednego naciśnięcia nie jest kombinacją wielu SW; **kombinacje SW pozostają OTWARTE**. Dokładne debounce i moment emisji pojedynczego zdarzenia są techniczne i podlegają osobnej weryfikacji, ale nie mogą zmienić liczby logicznych akcji.

**Trwałość:** stan przycisku, debounce i blokada ponownej emisji podczas trzymania tylko w **RAM**; brak zapisu Flash/NVS przez samo naciśnięcie (zapis dopiero przy świadomie zmienionej konfiguracji według właściwego wymagania).

**Testy akceptacyjne:**

- **T-CTRL-013-A:** na PLAYER przytrzymaj SW1 przez kilka sekund → dokładnie jedna akcja PREV, bez następnych przejść po utworach lub stacjach.
  - **T-CTRL-013-B:** na PLAYER przytrzymaj SW3 → dokładnie jedna akcja NEXT i brak cyklicznego przeskakiwania utworów.
  - **T-CTRL-013-C:** na PLAYER przytrzymaj SW2 → co najwyżej jedno przełączenie PLAY/PAUSE lub PLAY/STOP; brak wielokrotnego przełączania.
  - **T-CTRL-013-D:** w menu przytrzymaj SW1 i SW3 → dla każdego osobnego naciśnięcia tylko jeden krok kursora, bez autorepeat.
  - **T-CTRL-013-E:** w liście przytrzymaj SW2 → zaznaczona pozycja jest zatwierdzana najwyżej jeden raz; brak wielokrotnego PLAY lub zapisu ustawienia.
  - **T-CTRL-013-F:** przytrzymany SW na granicy listy nie zmienia pozycji po dojściu do krańca i nie przechodzi automatycznie na przeciwległy koniec (`CTRL-015`).
  - **T-CTRL-013-G:** w standby przytrzymanie SW nie wybudza, nie zmienia źródła i nie uruchamia audio (`PWR-007`).
  - **T-CTRL-013-H:** test bounce/hold/release: jeden naciśnięty i zwolniony SW nie emituje podwójnego zdarzenia; brak zbędnych zapisów Flash/NVS.

#### CTRL-014 — Pilot IR kierunki i OK (ID historyczne poza zakresem wydania)

**Status normy:** ZAKRES WYCOFANY dla bieżącego wydania decyzją SCOPE-A. ID pozostaje w katalogu dla identyfikowalności; poniższy opis nie jest aktywnym celem implementacji ani kryterium odbioru.

**Opis historyczny, niewymagany w tym wydaniu:** skonfigurowane kierunki i OK pilota IR miały używać tych samych akcji CORE co enkoder oraz SW (`CTRL-001/007/011`), bez osobnego systemu menu. Ponowna aktywacja wymagałaby nowej decyzji właściciela.

**Warunki historyczne:** profil miał capability odbiornika IR, rozpoznany i skonfigurowany kod oraz widok pozwalający na nawigację. Góra/dół miały poruszać kursorem, a OK zatwierdzać podświetlenie. Dawne nieustalone mapowanie lewo/prawo nie jest pytaniem bieżącego wydania ani upoważnieniem do dopisania funkcji.

**Wyjątki historyczne:** bez przycisków kierunkowych/OK lub bez mapowania nie uruchamiać działania zastępczego. Dawne pytania o mapowanie kodów, długie przytrzymanie i autorepeat IR nie są otwartymi decyzjami bieżącego wydania. Ewentualna przyszła funkcja wymagałaby nowej decyzji o zakresie i ponownej kwalifikacji; obecne zasady POWER/transport/głośności dla działających adapterów pozostają w `PWR-007/008`, LINE/MUTE.

**Trwałość historyczna:** zdarzenia IR i pozycja kursora miały pozostawać w RAM; nie zatwierdza się teraz trwałej konfiguracji mapowania IR. Działająca nawigacja SW/enkodera zachowuje własne reguły RAM/Flash.

**Testy historyczne — 8 ID zachowanych, niewymagane dla bieżącego wydania:**

- **T-CTRL-014-A:** pilot z przypisanym IR UP/DOWN przesuwa kursor menu dokładnie jak SW1/SW3 i obrót enkodera, bez zmiany audio.
  - **T-CTRL-014-B:** IR OK zatwierdza podświetloną pozycję tak samo jak SW2/krótki klik enkodera (`CTRL-007/011`).
  - **T-CTRL-014-C:** lista źródeł: IR góra/dół tylko przesuwa podświetlenie; dopiero IR OK wybiera nowy `SourceId`.
  - **T-CTRL-014-D:** menu stacji i plików: IR OK wywołuje zatwierdzoną semantykę danego źródła WEB/DLNA/SD, bez własnego fallbacku pilota.
  - **T-CTRL-014-E:** pilot bez obsługi/mappingu przycisków kierunkowych nie steruje kursorem i nie wysyła nieprzypisanych komend.
  - **T-CTRL-014-F:** w standby IR UP/DOWN/OK nie wybudza urządzenia; dozwolone POWER zachowuje działanie `PWR-007`.
  - **T-CTRL-014-G:** przy aktywnym menu IR nawigacja nie powoduje przypadkowego VOL, NEXT, PLAY, STOP ani przełączenia źródła.
  - **T-CTRL-014-H:** błędny, powtórzony lub nieznany kod nie obchodzi autoryzacji WWW/Recovery/OTA ani nie wykonuje zapisów konfiguracji; szczegóły repetycji nadal OTWARTE.

#### CTRL-015 — Kursor menu nie zawija się na końcach

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Ustalenie:** W zwykłym **menu, podmenu i listach nawigacyjnych** ruch kursora poza pierwszą lub ostatnią pozycję nie powoduje zawinięcia na drugi koniec. Na pierwszej pozycji GÓRA pozostawia pierwszą, na ostatniej DÓŁ pozostawia ostatnią.

**Warunki:** dostępny normalny widok nawigacyjny z 1 lub więcej pozycjami; źródłem ruchu może być enkoder, SW1/SW3 lub odpowiednik WWW, o ile działa na tym samym modelu kursora.

**Wyjątki:** to reguła **kursora menu/listy**, a nie transportowych NEXT/PREV z PLAYER. Nie zmienia pętli utworów DLNA/SD (`DLNA-010/013–015`, `SD-006`), ani granic stacji WEB (`WEB-006/017`). Szczególna karuzela lub widok, dla którego będzie osobno zatwierdzona inna semantyka, może mieć później świadomy wyjątek; karuzela SOURCE zapętla się zgodnie z `UI-002`, a zwykłe menu zatrzymuje kursor na granicy. Na pustej liście nie ma zaznaczenia i akcje nawigacyjne niczego nie wybierają.

**Trwałość:** indeks i stan kursora tylko **RAM**; brak zapisu do Flash/NVS przez zmianę podświetlenia.

**Testy akceptacyjne:**

- **T-CTRL-015-A:** menu 10 pozycji, kursor na 10; DÓŁ enkoderem nie przenosi go na pozycję 1.
  - **T-CTRL-015-B:** menu 10 pozycji, kursor na 1; GÓRA enkoderem nie przenosi go na pozycję 10.
  - **T-CTRL-015-C:** identyczne brzegi sterowane SW1/SW3 działają tak samo jak enkoder.
  - **T-CTRL-015-D:** HISTORYCZNY / poza bieżącym wydaniem: porównanie IR UP/DOWN z SW/enkoderem zachowane tylko dla identyfikowalności; nie zaliczać go jako kryterium odbioru SCOPE-A.
  - **T-CTRL-015-E:** lista z jedną pozycją: wiele ruchów w obie strony pozostawia tę samą pozycję i nie wyzwala potwierdzenia.
  - **T-CTRL-015-F:** pusta lista: brak ujemnego/nieprawidłowego indeksu, brak działania przy OK/SW2 i brak niespodziewanego PLAY.
  - **T-CTRL-015-G:** transport DLNA/SD poza menu nadal zachowuje własne zapętlenie NEXT/PREV, bez regresji względem `DLNA-010`, `SD-006`.
  - **T-CTRL-015-H:** wielokrotne ruchy na granicy nie zmieniają źródła, głośności, metadanych i nie powodują zapisów Flash/NVS.

#### CTRL-016 — Zachować istniejące tryby enkodera NORMAL i REVERSED

**Status normy:** ZATWIERDZONE (`CTRL-016-A`, 2026-12-01); zgodność wszystkich profili z bieżącym kodem: **TEST_PENDING**.

**Zachowanie:** istniejące tryby enkodera **NORMAL** oraz **REVERSED** pozostają wybieralne w WWW. W widoku PLAYER: NORMAL zmienia wspólną normalną głośność zgodnie z `CTRL-001`; REVERSED nawiguje po stacjach lub utworach aktywnego źródła, jeżeli dane źródło ma taką nawigację. Żaden tryb nie może samoczynnie przełączać `SourceId`, łamać MUTE, obchodzić LINE OUT ani sterować muzyką dostarczaną z HA. W menu i listach obrót w obu trybach nawiguje, a klik/dwuklik/długie naciśnięcie podlegają zatwierdzonym regułom kontekstowym `CTRL-002`–`CTRL-015`, bez tworzenia osobnej logiki sterowania źródłem.

**Granice i dowody:** dokument Codexa potwierdza w lokalnym kodzie oba tryby i ustawienie WWW (`src/core/ui_input.cpp:132-197,201-340`, `web-src/voxone.html:473-476`). Nie rozstrzyga natomiast jednoznacznie zachowania wszystkich kombinacji źródło × REVERSED, dodatkowych gestów, kierunku CW/CCW ani sposobu dostępu do regulacji głośności przy REVERSED. To **zadania audytu obecnego kodu**, nie upoważnienie do wymyślania nowych funkcji. Istniejące mapowania zachować, o ile nie kolidują z zatwierdzonymi regułami CORE.

**Trwałość:** wybór trybu jest dotychczasową konfiguracją użytkownika (WWW) i powinien zachować jej istniejący mechanizm zapisu; pozycje kursora i pojedyncze zdarzenia pozostają w RAM. Zmiana trybu nie może zapisywać konfiguracji przy każdym obrocie.

**Testy akceptacyjne:**

- **T-CTRL-016-A:** w WWW wybór NORMAL → na PLAYER obrót reguluje głośność, nie przeskakuje stacji ani utworu.
- **T-CTRL-016-B:** w WWW wybór REVERSED → na PLAYER obrót korzysta z istniejącej nawigacji po utworach/stacjach aktywnego źródła, nie zmienia głośności.
- **T-CTRL-016-C:** w menu oraz listach oba tryby obracają kursorem bez przypadkowego VOL, PLAY ani przełączenia źródła.
- **T-CTRL-016-D:** HA na PLAYER w REVERSED → obrót nie emituje komend transportowych do zewnętrznego odtwarzacza, zgodnie z pasywnym charakterem tego źródeł.
- **T-CTRL-016-E:** LINE OUT oraz globalny MUTE zachowują własne reguły w obu trybach; REVERSED nie zmienia stałego poziomu wyjścia, NORMAL nie wyłącza MUTE.
- **T-CTRL-016-F:** standby → żaden obrót w NORMAL ani REVERSED nie powoduje wybudzenia lub opóźnionego uruchomienia audio.
- **T-CTRL-016-G:** zmiana trybu przez WWW jest widoczna w CORE i pozostaje zgodna z dotychczasową polityką persistence; brak cyklicznych zapisów Flash przy nawigacji.
- **T-CTRL-016-H:** testy DIN0/S0/M0/L0 obejmują różne capability input (EC11, 3×SW, NONE); brak enkodera nie tworzy fałszywej obsługi REVERSED.

### 14.14. UI — 21 wymagań

#### UI-001 — Po uruchomieniu/wybudzeniu pokazuj PLAYER ze źródłem startowym

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** poprawne zakończenie zwykłego uruchamiania VoxOne albo funkcjonalne wybudzenie ze standby, po zastosowaniu skonfigurowanego źródła startowego (`SRC-005`, `SRC-005-A/B`, `PWR-002`).

**Zachowanie:** ekran startowy kończy się widokiem **PLAYER**, pokazującym **skonfigurowane źródło startowe**, jego prawidłowy stan gotowości oraz transport bez odtwarzania. Nie uruchamiać muzyki ani kolejki tylko z powodu pojawienia się PLAYER. Brak wybranej stacji WEB po starcie wynika nadal z `WEB-001`; poprawne, lecz chwilowo niedostępne startowe DLNA pozostaje wybrane i pokazuje problem; nieprawidłowa konfiguracja lub źródło bez capability daje WEB/STOP z błędem konfiguracji (`SRC-005`). Po standby zachowujemy semantykę świeżego uruchomienia (`PWR-002`) zamiast wracać do menu otwartego przed uśpieniem.

**Wyjątki:** pierwsze uruchomienie z koniecznym provisioningiem, tryb SECURITY Recovery, ekran krytycznego OTA/boot health i potwierdzony błąd uniemożliwiający normalny PLAYER nie są zwykłym startem. Ich szczegółowe widoki pozostają w oddzielnych wymaganiach systemowych, a nie są tutaj nadpisywane. Wyłączony sprzętowo wyświetlacz nie uprawnia do wymuszenia PLAYER. Wybór źródła bez capability jest zabroniony (`SRC-004-C`); polityka walidacji nieaktualnej konfiguracji źródła startowego wymaga odrębnego rozstrzygnięcia (zgodnie z `SRC-005`).

**Trwałość:** wybór źródła startowego w trwałej konfiguracji wg `SRC-005`; bieżąca strona/animacja/czas boot pozostają w **RAM** i nie są zapisywane przy samym przejściu na PLAYER. Brak dodatkowych zapisów do Flash/NVS przy starcie.

**Testy akceptacyjne:**

- **T-UI-001-A:** po normalnym boot z `startup=WEB` widok PLAYER pokazuje WEB bez PLAY, a przy braku wybranej stacji nie zaczyna odtwarzania.
  - **T-UI-001-B:** `startup=DLNA` przy niedostępnym NAS → PLAYER pokazuje DLNA jako niedostępne i nie przechodzi automatycznie do WEB.
  - **T-UI-001-C:** muzyka gra w SD, otwarte menu → standby → WAKE → PLAYER pokazuje **źródło startowe** i STOP, nie poprzednie menu/SD PLAY.
  - **T-UI-001-D:** opcja głośności LAST/FIXED i wyłączony MUTE po WAKE odpowiadają `PWR-002`, bez samoczynnego uruchomienia transportu.
  - **T-UI-001-E:** urządzenie w wymaganym Recovery/provisioningu nie jest przenoszone bezwarunkowo na normalny PLAYER.
  - **T-UI-001-F:** każdy obsługiwany layout pokazuje ten sam logiczny `SourceId` i transport; różnice graficzne nie zmieniają CORE.
  - **T-UI-001-G:** zmiana samej strony przy boot/WAKE nie modyfikuje zapisanych ustawień ani playlisty w NVS/Flash.
  - **T-UI-001-H:** brak capability dla źródła nie skutkuje pokazywaniem niewspieranego źródła jako gotowego; wyjątek oznaczony OTWARTE, bez samowolnego fallbacku.

#### UI-002 — Karuzela wyboru źródeł jest cykliczna

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** otwarto **karuzelę wyboru źródeł** (np. przez dwuklik enkodera z PLAYER zgodnie z `CTRL-005`); zbiór możliwości został przefiltrowany przez capabilities/configuration (`SRC-004-C`).

**Zachowanie:** ruch do przodu za ostatnią dostępną pozycję ustawia wskazanie pierwszej; ruch wstecz przed pierwszą wskazuje ostatnią. Przemieszczanie się po karuzeli **zmienia tylko podświetlony wybór**, a nie aktywne źródło. Świadome zatwierdzenie wskazanej pozycji wywołuje zwykłą zmianę `SourceId` według `CTRL-007`, `SRC-001`–`SRC-004`. Karuzela jest **świadomym wyjątkiem** od `CTRL-015`, które nadal nakazuje brak zawijania kursora w zwykłym menu i listach.

**Wyjątki:** pusty zbiór — brak kursora i brak zmiany źródła; jedna dostępna pozycja — ruch pozostawia ją wskazaną, bez nadmiernych efektów/ponownych inicjalizacji. Źródła bez capability nigdy nie pojawiają się w karuzeli, również na jej granicach. Przejście poza ekran/karuzelę nie może niejawnie wywoływać PLAY. **Zasada (`UI-009-A`):** kolejność karuzeli to `WEB → BT → HA → DLNA → SD` filtrowana według capabilities, nie według kolejności implementacji.

**Trwałość:** indeks zaznaczenia i stan otwarcia w **RAM**, bez Flash/NVS. Ręczne zatwierdzenie nowego źródła podczas normalnej pracy nie zmienia trwałej konfiguracji źródła startowego (`SRC-005`).

**Testy akceptacyjne:**

- **T-UI-002-A:** z ostatniego źródła w karuzeli ruch w przód wskazuje pierwsze.
  - **T-UI-002-B:** z pierwszego źródła ruch wstecz wskazuje ostatnie.
  - **T-UI-002-C:** obrót po karuzeli bez kliknięcia nie zmienia aktywnego `SourceId` ani nie zatrzymuje muzyki.
  - **T-UI-002-D:** zatwierdzenie pozycji wykonuje pojedynczą zmianę źródła przez CORE, bez odtwarzania dwóch torów.
  - **T-UI-002-E:** na profilu bez capability SD karuzela pomija SD również przy zawijaniu; próba bezpośrednia pozostaje odrzucona.
  - **T-UI-002-F:** przy jednej pozycji wielokrotny obrót nie wykonuje restartu źródła ani nie dodaje duplikatów.
  - **T-UI-002-G:** zwykłe menu 10 pozycji **nadal nie zawija** kursora (`CTRL-015`); wyjątek nie rozszerza się na inne listy.
  - **T-UI-002-H:** karuzela, jej animacja i indeks nie są zapisywane do NVS/Flash, a po boot widokiem jest PLAYER (`UI-001`).

#### UI-003 — Czas powrotu z menu do PLAYER jest konfigurowany przez WWW

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** otwarte jest menu główne, podmenu, lokalny edytor, SAVE_CONFIRM, SOURCE, przeglądarka DLNA albo SD, a użytkownik nie wykonał interakcji przez skonfigurowany czas. **Nowe, osobne ustawienie WWW „Czas powrotu z menu”** obowiązuje we wszystkich tych widokach (`UI-020-B`); nie jest to dotychczasowe `stationListTimeout` ani `btTransportTimeout`. W starszym odczycie AS_BUILT tego pola nie było; zgodnie z późniejszym raportem implementacji w kodzie jest już odrębne `menuSeconds`, ale działanie na urządzeniu pozostaje HIL PENDING.

**Zachowanie:** po upływie ustawionego czasu bezczynności UI wraca do **PLAYER** z tym samym aktywnym źródłem i niezmienionym stanem transportu. Jeśli muzyka gra, gra nadal; jeśli jest STOP/PAUSE, nie uruchamia się samoczynnie. Odpowiednie lokalne działania użytkownika w menu (obrót enkodera, klik, SW) rozpoczynają na nowo okres bezczynności. Aktualizacje tła (metryki, WebSocket status, metadane, VU) **nie** są interakcją użytkownika i nie resetują timeoutu.

**Wyjątki:** zwykła **niezatwierdzona edycja ustawienia** jest anulowana po timeout i jej robocze zmiany odrzucone zgodnie z `UI-004-B`; nie zostaje dopisana do konfiguracji trwałej. Podczas **aktywnej aktualizacji lub krytycznego zapisu** ekran postępu nie podlega `menuSeconds` i pokazuje rzeczywisty stan operacji aż do zakończenia lub przejścia do właściwego stanu wyniku/błędu (P16-A); timeout nie przerywa operacji ani nie potwierdza jej automatycznie. Rozpoczętego zapisu trwałego, krytycznego OTA/Recovery ani operacji destrukcyjnej nie wolno przerwać samym timeoutem; szczegółowe zabezpieczenia operacji pozostają w ich odrębnych kontraktach. SOURCE, DLNA i SD korzystają z `menuSeconds`; lista stacji i transport BT korzystają z własnych, oddzielnych timerów. Zwykły timeout wraca do PLAYER bez PLAY i bez utraty zatwierdzonych ustawień. Ręczne opuszczenie zwykłego menu i dozwolone standby mają pierwszeństwo, z zachowaniem blokad aktywnych faz OTA (`PWR-008`, P17-A).

**Trwałość:** nowy parametr czasu MENU jest zapisywany w pamięci trwałej **niezależnie od** istniejących parametrów czasu stacji i BT; zmiana jednej nastawy nie może nadpisywać dwóch pozostałych. Rozszerzenie schematu istniejącej konfiguracji musi zachować dotychczasowe zapisane wartości i migrację; na urządzeniu bez jeszcze zapisanego nowego pola zachować dotychczasowe 10 s jako wartość startową, dopóki użytkownik jej nie zmieni. Timer bezczynności i bieżący ekran wyłącznie **RAM**; bez zapisów do Flash/NVS podczas odliczania, przewijania i powrotu na PLAYER. Wdrożona semantyka w raporcie: **0–120 s, wartość 0 wyłącza timer MENU**, wartość startowa/migracyjna 10 s. Jest to stan implementacji do odbioru w HIL, bez zmiany timerów STATIONS i BT.

**Testy akceptacyjne:**

- **T-UI-003-A:** zmiana **oddzielnego czasu menu** przez nowe pole WWW → po bezczynności menu wraca do PLAYER zgodnie z wybraną nastawą, nie według sztywnych 10 s ani nastawy listy stacji.
  - **T-UI-003-B:** kolejne wejście w menu i obrót enkodera resetują odliczanie; powrót następuje dopiero po nowym pełnym okresie.
  - **T-UI-003-C:** przy muzyce WEB/DLNA/BT podczas timeoutu menu → ten sam `SourceId`, bez restartu audio ani przerwania strumienia.
  - **T-UI-003-D:** stan STOP/PAUSE pozostaje STOP/PAUSE po powrocie na PLAYER; timer nie wykonuje PLAY.
  - **T-UI-003-E:** automatyczne zdarzenia metadanych, WS, zegara, VU nie resetują czasu bezczynności.
  - **T-UI-003-F:** wybrana nastawa czasu zachowana po normalnym restarcie i funkcjonalnym WAKE, bez wymogu jej ponownego ustawienia w WWW.
  - **T-UI-003-G:** timeout podczas **zwykłej niezatwierdzonej edycji** anuluje ją bez zapisu (`UI-004`), ale aktywna aktualizacja lub krytyczny zapis zachowuje ekran rzeczywistego postępu do wyniku/błędu, bez przerwania i automatycznego zatwierdzenia (P16-A); zabezpieczenia Recovery nadal obowiązują.
  - **T-UI-003-H:** timer i powroty w menu nie generują serii zapisów NVS/Flash; ustawienie zapisuje się zgodnie z istniejącą polityką konfiguracji.

#### UI-004 — Timeout zamyka niezakończoną edycję i odrzuca niezatwierdzone zmiany

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik otworzył zwykły lokalny edytor parametru, zmienił wartość **tylko w buforze roboczym**, lecz nie zatwierdził jej; następnie upłynął okres bezczynności ustawiony w **oddzielnym polu „Czas powrotu z menu” WWW** (`UI-003`, `UI-020-B`).

**Zachowanie:** anulować lokalną edycję, odrzucić **wyłącznie niezatwierdzone** wartości i wrócić do PLAYER. Odtworzyć w UI rzeczywistą ostatnią zatwierdzoną wartość konfiguracji; nie zapisywać roboczych zmian do NVS/Flash ani nie deklarować sukcesu. Inne zapisane wcześniej ustawienia, wybór aktywnego źródła, transport i odtwarzanie pozostają nietknięte. Każda rzeczywista lokalna interakcja podczas edycji resetuje istniejący timer zgodnie z `UI-003`.

**Wyjątki:** rozpoczętego już *trwałego zapisu*, operacji destrukcyjnej/factory reset, OTA, Recovery, przywracania konfiguracji czy procedury, której przerwanie grozi utratą danych, **nie wolno** przerwać ani zatwierdzić samym timeoutem. Gdy trwa aktywna aktualizacja lub krytyczny zapis, także zapis przy przywracaniu konfiguracji, ekran postępu pozostaje przy rzeczywistym stanie do zakończenia operacji lub przejścia do właściwego wyniku/błędu, bez zwykłego timeoutu MENU (P16-A). Nie utożsamiać samego otwarcia ekranu aktualizacji z rozpoczęciem zapisu (P17-A); `UI-004` nie jest zezwoleniem na przerwanie zapisu Flash ani na automatyczne zatwierdzenie dialogu. Pozostałe zabezpieczenia Recovery i operacji destrukcyjnych obowiązują według ich odrębnych reguł. Nie wymuszać opóźnienia stałego 30 s ani zapisu edycji „na żywo” tylko dla potrzeb timeoutu. Zgodność cofania już zastosowanych, lecz niezatwierdzonych podglądów (np. jasność) z powrotem do ostatniej zatwierdzonej wartości wymaga testu implementacji (`Q-UI-EDIT-PREVIEW-ROLLBACK`); reguła nie dotyczy działań bez etapu zatwierdzenia.

**Trwałość:** bufor edycji, timer i stan widoku — **RAM**; konfiguracja trwała zmienia się wyłącznie po świadomym zatwierdzeniu zgodnie z wcześniej istniejącą polityką zapisu danego parametru. Timeout nie generuje zapisu Flash/NVS.

**Testy akceptacyjne:**

- **T-UI-004-A:** otwórz zwykły edytor, zmień 10→20 bez OK, poczekaj czas z WWW → PLAYER, wartość trwała pozostaje 10.
  - **T-UI-004-B:** po timeout ponownie otwórz edytor → widoczna zatwierdzona wartość 10, a nie odrzucony bufor 20.
  - **T-UI-004-C:** zmień **wyłącznie czas menu** przez WWW → edycja zamyka się według tego ustawienia, nie według 10 s z kodu ani timeoutu listy stacji/BT.
  - **T-UI-004-D:** obrót enkodera lub SW w trakcie edycji resetuje bezczynność; metadane/VU/WS nie resetują jej.
  - **T-UI-004-E:** potwierdź zmianę przed timeout → zatwierdzona wartość nie zostaje cofnięta przez późniejszy powrót na PLAYER.
  - **T-UI-004-F:** podczas muzyki z dowolnego aktywnego źródła timeout edycji nie zmienia `SourceId`, transportu, globalnego MUTE ani głośności bez rzeczywistej zatwierdzonej akcji.
  - **T-UI-004-G:** w trakcie rozpoczętego krytycznego zapisu / OTA / Recovery timeout nie przerywa operacji, nie zatwierdza destrukcyjnego dialogu i nie narusza integralności obrazu; aktywny ekran postępu trwa do właściwego wyniku/błędu.
  - **T-UI-004-H:** anulowanie wielu kolejnych edycji nie wykonuje zapisu NVS/Flash; po restarcie i WAKE utrzymują się jedynie ostatnio zatwierdzone nastawy.

#### UI-005 — Nowy utwór / nowe metadane nie zamykają lokalnego menu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** otwarto normalne lokalne menu, podmenu, listę lub edytor, a aktywne źródło samodzielnie zmieniło utwór, metadane, bitrate, stan PLAY/PAUSE lub skończyło odtwarzać zgodnie ze swoim zatwierdzonym kontraktem. Zdarzenie pochodzi od źródła, a nie od gestu użytkownika w menu.

**Zachowanie:** pozostawić **ten sam widok i kontekst nawigacji**, bez przymusowego powrotu do PLAYER; audio i transport źródła działają normalnie. CORE natychmiast aktualizuje kanoniczne pola transportu/metadanych, bez przechowywania w UI starego utworu jako aktualnego. Po świadomym wyjściu z menu albo timeoutem PLAYER pokazuje **najnowszy poprawny stan**. Odświeżenie w tle nie resetuje timera bezczynności (`UI-003`).

**Wyjątki:** zniknięcie źródła, błąd nośnika, zakończenie utworu i retry podlegają własnym kontraktom (`DLNA`, `SD`, `WEB`, `BT`, `HA`); samo zdarzenie nie może przejąć `SourceId` ani uruchomić nowego PLAY wbrew tym kontraktom. Zmiana zawartości katalogu podczas przeglądania nie uprawnia do zatwierdzenia nieistniejącego indeksu — przed potwierdzeniem należy ponownie sprawdzić tożsamość elementu i capability. Krytyczne ekrany OTA/Recovery oraz jawne POWER/standby korzystają z odrębnych reguł. Nie narzucać graficznego odświeżania całego SSD1322/TFT przy każdej zmianie.

**Trwałość:** model metadanych/transportu, bieżący ekran, indeks i timer przechowywane wg istniejącej polityki w **RAM**; żadne nowe zapisy Flash/NVS z powodu metadanych, przejść utworu czy samego otwartego menu. Trwałość list i pozycji wyłącznie według wcześniejszych reguł źródła.

**Testy akceptacyjne:**

- **T-UI-005-A:** DLNA gra utwór A, otwórz menu; po przejściu na B menu nadal jest otwarte, audio B trwa.
  - **T-UI-005-B:** WEB otrzymuje nowe ICY wykonawca/tytuł przy otwartym menu → CORE ma nowe wartości, menu nie zamyka się.
  - **T-UI-005-C:** BT AVRCP zmienia metadane utworu przy otwartym menu → nie przełącza `SourceId` i nie wymusza PLAYER.
  - **T-UI-005-D:** po zmianie utworu wyjdź dwuklikiem lub do PLAYER → widoczny aktualny B, bez starego A.
  - **T-UI-005-E:** zdarzenia metadanych, postępu i VU nie resetują timera bezczynności; timer może zamknąć menu zgodnie z WWW.
  - **T-UI-005-F:** utwór kończy się / zatrzymuje wg kontraktu źródła przy otwartym menu → menu pozostaje; po wyjściu PLAYER pokazuje prawidłowy STOP/PAUSE.
  - **T-UI-005-G:** lista otwarta, w tle zniknął plik → późniejsze zatwierdzenie nie uruchamia innego pliku o tym samym przesuniętym indeksie.
  - **T-UI-005-H:** szybkie zmiany metadanych podczas menu nie powodują restartu strumienia, pełnego migotania wyświetlacza ani serii zapisów NVS/Flash.

#### UI-006 — Zmiana źródła przez WWW nie zamyka lokalnego menu

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** lokalny ekran pokazuje normalne menu, listę, selektor lub edytor, a **autoryzowana** akcja WWW zmienia aktywne źródło zgodnie ze wspólnym `SourceManager/CORE`.

**Zachowanie:** CORE wykonuje prawidłową zmianę aktywnego źródła i transportu **niezależnie od lokalnej strony**, a lokalny ekran **nie przeskakuje automatycznie do PLAYER**: pozostaje w otwartym menu/widoku. Aktualizacja kanonicznego źródła, transportu i metadanych trafia do wspólnego modelu od razu; po wyjściu użytkownik zobaczy PLAYER już na **nowym źródle**. Sama zdalna zmiana źródła nie jest lokalnym gestem i nie powinna resetować timera bezczynności (`UI-003`).

**Wyjątki i konflikt widoku:** jeśli widok dotyczy **poprzedniego źródła** (np. przeglądanie folderu SD po zdalnej zmianie na BT), widok może pozostać otwarty zgodnie z decyzją A, ale przed kolejną lokalną akcją trzeba zweryfikować **aktualny `SourceId`, tożsamość elementu, capability i stan gotowości**. Nie wolno przypadkowo uruchomić pozycji ze starego kontekstu ani odtworzyć dawnego źródła bez świadomego zatwierdzenia. Po zmianie źródła pozycje i listy **poprzedniego nieaktywnego źródła zostają ukryte** według nowszego `UI-010`, przy zachowaniu otwartego poziomu menu; jakakolwiek spóźniona akcja ze starego kontekstu **musi być zablokowana** według `UI-007`. Forma pustego widoku pozostaje technicznie do uzgodnienia, bez narzucania nowego layoutu. Nie zmieniamy reguły `SRC-001` (jeden aktywny tor), `SRC-004` (niedostępność), `PWR-002/007` (standby/WAKE) ani `UI-004` (timeout bufora edycji). Rzeczywiste wymagania POWER/OTA/Recovery mają pierwszeństwo.

**Trwałość:** `SourceId` i stan menu — RAM zgodnie z istniejącą polityką; zdalna zmiana źródła nie zmienia źródła startowego (`SRC-005`) i sama nie zapisuje na Flash/NVS; przełączenie źródła normalnie bez restartu MCU (`SRC-003`).

**Testy akceptacyjne:**

- **T-UI-006-A:** WEB gra, otwarte menu → WWW wybiera BT → CORE ma BT, menu nadal widoczne na lokalnym ekranie.
  - **T-UI-006-B:** po zdalnej zmianie źródła użytkownik wraca z menu do PLAYER → PLAYER pokazuje BT, nie WEB; nie uruchamia automatycznie PLAY.
  - **T-UI-006-C:** WWW zmienia źródło podczas nawigowania zwykłym menu → kursor/poziom menu nie resetują się wyłącznie od tego zdarzenia.
  - **T-UI-006-D:** WWW zmienia źródło przy otwartej liście utworów starego źródła → zgodnie z `UI-010` pozycje tej listy znikają, kontener menu pozostaje otwarty, a spóźniony klik nie uruchamia starego indeksu.
  - **T-UI-006-E:** po zmianie źródła przez WWW timer lokalnej bezczynności biegnie nadal; przy timeout PLAYER pokazuje już nowe `SourceId`.
  - **T-UI-006-F:** zdalna zmiana źródła w normalnym menu nie włącza drugiego toru, nie resetuje MCU i nie nadpisuje trwałego źródła startowego.
  - **T-UI-006-G:** przy otwartej zwykłej edycji parametrów WWW zmienia źródło → menu/edycja pozostają, a timeout później odrzuca niezapisany bufor wg `UI-004`; nie zatwierdza go samoistnie.
  - **T-UI-006-H:** przy standby/OTA/Recovery zdalna akcja nie obchodzi autoryzacji POWER/WAKE, walidacji źródła ani ochrony aktualizacji; nie powoduje nieautoryzowanego PLAY.

#### UI-007 — Menu pozostaje otwarte, a nieaktywne źródło nie może zostać uruchomione (doprecyzowanie UI-010)

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** otwarto listę/pliki lub widok źródła X (np. DLNA), autoryzowane WWW przełączyło aktywne źródło na Y (np. WEB), a użytkownik pozostał na tym samym poziomie menu i nacisnął OK/SW2 albo spóźniona akcja nadal wskazuje X.

**Zachowanie:** **kontener menu pozostaje otwarty** (`UI-006`), lecz lista i pozycje nieaktywnego X **nie są dalej wyświetlane ani wybieralne** (`UI-010`). Każda spóźniona próba uruchomienia utworu z X jest **odrzucona bez PLAY i bez zmiany `SourceId`**. Powrót do X musi być **osobnym, świadomym wyborem źródła** przez zatwierdzoną karuzelę/WWW; dopiero potem można wybrać utwór zgodnie z kontraktem X. Przed każdą akcją sprawdzić aktualny `SourceId`, tożsamość elementu i capability; nie opierać decyzji na zachowanym indeksie lub starej miniaturze.

**Wyjątki:** ogólne menu (nieprzypisane do źródła) i karuzela wyboru źródeł mogą pozostać na ekranie; **źródła wspierane capability, lecz chwilowo offline, nadal są dostępne do świadomego wyboru** (`SRC-004/004-C`, `UI-009`). Gdy użytkownik jawnie przełączy z powrotem na X, akceptacja pliku zależy od świeżej walidacji elementu i wcześniejszych zasad `DLNA-002/005`, `SD-001`, `WEB-003/005`. Bez wymuszania zmian geometrii; po ukryciu starej listy **krótki „Źródło zmienione”** zgodnie z `UI-013`, a szczegółowa geometria pozostaje otwarta technicznie.

**Trwałość:** stary kontekst listy, znacznik nieaktualności i bieżący ekran wyłącznie **RAM**; brak zapisu Flash/NVS od walidacji, odmowy uruchomienia czy WWW-zmiany aktywnego źródła. Nie zmieniać ustawienia trwałego źródła startowego (`SRC-005`).

**Testy akceptacyjne:**

- **T-UI-007-A:** DLNA otwarta lista A; WWW przełącza na WEB; menu pozostaje otwarte, ale lista/utwór A nie są wyświetlane; spóźnione OK na A nie uruchamia A i nie przełącza na DLNA.
  - **T-UI-007-B:** po odrzuceniu starego OK WEB nadal pozostaje aktywnym `SourceId`, jego audio (jeśli trwa) nie zostaje przerwane.
  - **T-UI-007-C:** świadomie wybierz DLNA ponownie, następnie poprawny plik A → stosuj normalne `DLNA-002/005`, z odtwarzaniem dopiero po tej świadomej akcji.
  - **T-UI-007-D:** po zmianie SD→BT pozycje starej listy SD zostają ukryte; nawet spóźniony event OK nie może uruchomić SD ani zmienić aktywnego BT.
  - **T-UI-007-E:** przy zmianie X→Y zawartość katalogu X modyfikuje się; zapamiętany indeks wskazuje już inny plik → stary indeks nigdy nie uruchamia błędnego pliku.
  - **T-UI-007-F:** źródło X jawnie wybrane z powrotem, ale jest offline → pozostań na X i pokaż niedostępność, nie wracaj na Y i nie podejmuj starego PLAY.
  - **T-UI-007-G:** po zdalnej zmianie źródła następuje timeout menu → PLAYER pokazuje aktualny Y; bez dodatkowej zmiany źródła i zapisu NVS.
  - **T-UI-007-H:** przy szybkim WWW X→Y→Z i lokalnym OK istnieje najwyżej jeden aktywny tor; nie dochodzi do race uruchamiającego nieaktywną listę.

#### UI-008 — Zatwierdzona zmiana WWW ma pierwszeństwo przed niezatwierdzoną edycją lokalną tego samego ustawienia

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** lokalny enkoder/SW edytuje w buforze roboczym parametr P, nie zatwierdził wartości, a autoryzowane WWW skutecznie **zatwierdziło zmianę tego samego P**. Konflikt dotyczy tej samej tożsamości ustawienia, nie przypadkowo podobnej etykiety.

**Zachowanie:** zatwierdzona wartość WWW dla P obowiązuje w CORE; lokalny niezapisany bufor P jest natychmiast **anulowany** i zastąpiony aktualną zatwierdzoną wartością (lub edytor P jest zamykany bez jej nadpisania). Samo anulowanie nie musi zamykać całego menu ani wywoływać PLAYER (`UI-006`). Opóźnione lokalne OK z unieważnionego kontekstu nie może zapisać poprzedniej wartości. Stosować walidację wersji/generacji edycji lub równoważne bezpieczne szeregowanie zdarzeń; UX komunikatu pozostaje szczegółem implementacyjnym.

**Wyjątki:** zmiana innego ustawienia Q przez WWW nie anuluje lokalnej edycji P. Nieudana, nieautoryzowana lub tylko przygotowana zmiana WWW nie ma pierwszeństwa. Jeżeli lokalne OK zostało skutecznie zatwierdzone **przed** zatwierdzeniem WWW, następna zatwierdzona zmiana WWW może je normalnie zastąpić; nie cofamy udanych operacji historycznych. Równoczesne żądania muszą mieć deterministyczną serializację i odrzucenie **starego lokalnego** kontekstu, nie dwie równolegle zapisywane wartości. Operacje krytyczne zapisu/OTA/Recovery zachowują pierwszeństwo bezpieczeństwa (`UI-004`, `PWR-008`).

**Trwałość:** lokalny bufor P i token jego aktualności — **RAM**; tylko zatwierdzone przez WWW P podlega zwykłej istniejącej polityce zapisu, bez dodatkowego zapisu z powodu anulowania lokalnej edycji. Nie wprowadzać ciągłego zapisu NVS przy eventach WS.

**Testy akceptacyjne:**

- **T-UI-008-A:** lokalny edytor P ma roboczą wartość 20, WWW zatwierdza 30 → CORE i ponownie otwarty edytor pokazują 30, robocze 20 odrzucone.
  - **T-UI-008-B:** po zdarzeniu WWW=30 spóźniony lokalny OK dla starego bufora 20 → 30 pozostaje obowiązujące; brak zapisu 20.
  - **T-UI-008-C:** edytuj lokalnie P, WWW zatwierdza niezależne Q → bufor P nie jest odrzucony tylko z powodu Q.
  - **T-UI-008-D:** WWW próbuje nieautoryzowanego lub błędnego P=30 → brak skutecznego zatwierdzenia, lokalna edycja P nie jest anulowana.
  - **T-UI-008-E:** lokalne P=20 zostało zatwierdzone wcześniej, potem WWW zatwierdza P=30 → najnowsza zatwierdzona operacja WWW=30 obowiązuje, bez fałszywego rollbacku.
  - **T-UI-008-F:** przy otwartym edytorze P po zatwierdzeniu WWW menu pozostaje; nie wywołuje automatycznego PLAYER ani żadnego PLAY.
  - **T-UI-008-G:** seria szybkich zapisów P przez WWW i lokalny edytor → deterministyczna wartość, brak wyścigu i podwójnego commit nieaktualnego bufora.
  - **T-UI-008-H:** anulowanie lokalnego bufora po zatwierdzeniu WWW nie generuje dodatkowych zapisów Flash/NVS; restart przywraca ostatnią poprawną, zatwierdzoną wartość.
- **T-UI-008-I:** WWW zatwierdza parametr podczas lokalnej edycji tego samego pola; późniejszy lokalny zapis całego draftu nie nadpisuje nowszej zatwierdzonej wartości WWW.

#### UI-009 — Stała kolejność źródeł w karuzeli, z filtrowaniem capabilities

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik otwiera selektor/karuzelę źródeł na PLAYER (`CTRL-005`), niezależnie od profilu `DIN0/S0/M0/L0`, rozdzielczości wyświetlacza i aktualnej gotowości poszczególnych źródeł.

**Zachowanie:** filtrować wzorcową kolejność według **rzeczywistych capabilities profilu** (źródła fizycznie/programowo nieobsługiwane **nie występują**), zachować **kolejność względną** pozycji pozostałych. Karuzela zapętlona zgodnie z `UI-002` i wymaga świadomego zatwierdzenia (`CTRL-007`), bez zmiany `SourceId` przy samym przewijaniu. Dotyczy również widoku selektora źródeł wywołanego dwuklikiem — nie tworzyć dwóch rozbieżnych kolejności.

**Wyjątki:** **chwilowo niedostępne, ale obsługiwane** źródło nadal widnieje w selektorze i można je jawnie wybrać według `SRC-004`; nie mylić aktualnej gotowości Wi-Fi/SD/BT/NAS ze stałą capability. Gdy został jeden element, obrót pozostawia go zaznaczonym, bez fikcyjnego przełączenia; brak obsługiwanych źródeł jest stanem błędu konfiguracji/capabilities, nie podstawą do wymyślania pozycji. Nie zmieniać kolejności WEB playlisty ani DLNA/SD plików; `CTRL-015` nadal blokuje zawijanie w zwykłych listach.

**Trwałość:** kolejność wynika z kontraktu i capability/konfiguracji profilu, **bez osobnego ustawienia w NVS**; indeks karuzeli — RAM, bez zapisów podczas przewijania. Źródło startowe `SRC-005` pozostaje odrębnym, trwałym ustawieniem.

**Testy akceptacyjne:**

- **T-UI-009-A:** profil z 5 capabilities → karuzela dokładnie `WEB, BT, HA, DLNA, SD`, niezależnie od aktywnego źródła.
  - **T-UI-009-B:** profil bez SD → karuzela `WEB, BT, HA, DLNA`; bez pustych pozycji i błędnych ikon.
  - **T-UI-009-C:** profil z dowolnym dozwolonym podzbiorem capabilities → kolejność odpowiada wzorcowi z usuniętymi elementami, nigdy z przestawionymi.
  - **T-UI-009-D:** Wi-Fi offline, DLNA serwer nieosiągalny, SD chwilowo wyjęta → źródła ze wspieranym capability pozostają na liście; potwierdzenie pokazuje niedostępność zgodnie z `SRC-004`.
  - **T-UI-009-E:** na końcu karuzeli SD przewinięcie w przód przenosi na WEB; na początku WEB wstecz przenosi na SD (`UI-002`).
  - **T-UI-009-F:** przeglądanie źródeł bez kliknięcia nie zmienia `SourceId` ani nie inicjuje PLAY; potwierdzenie wybiera tylko wskazane źródło.
  - **T-UI-009-G:** tylko jedno wspierane źródło → przewijanie nie powoduje fałszywych przełączeń; zwykłe menu nadal nie zapętla się (`CTRL-015`).
  - **T-UI-009-H:** uruchomienie na małym OLED i TFT → identyczny logiczny porządek; żadnych zapisów Flash/NVS przy samym przewijaniu.

#### UI-010 — Nie wyświetlaj pozycji nieaktywnego źródła w jego menu i listach

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** renderowanie normalnej listy stacji/utworów/funkcji związanych z `SourceId=X` oraz zmiana aktywnego `SourceId` w CORE na inne źródło Y, np. z WWW, podczas otwartego widoku X.

**Zachowanie:** nie oferować otwarcia kontekstowej listy dla źródła innego niż aktywne. Gdy X staje się nieaktywne przy otwartym lokalnym widoku, **natychmiast ukryć jego pozycje i możliwość zatwierdzenia**, ale **nie przenosić automatycznie użytkownika na PLAYER** i nie niszczyć całego poziomu menu (`UI-006`). Nie wyświetlać historycznych tytułów/pozycji X jako aktualnych. Spóźnione zdarzenia OK/WS i buforowane akcje muszą być bezpiecznie odrzucone wg `UI-007`; samo ukrycie niczego nie zatrzymuje i nie zmienia `SourceId`.

**Wyjątki i granice:** **selektor/karuzela źródeł pokazuje wszystkie źródła wspierane capability** (`UI-009`, `SRC-004-C`), a nie tylko jedno aktywne — w przeciwnym razie nie można byłoby świadomie przełączyć źródła. Chwilowo niegotowe, ale wspierane źródło **pozostaje dostępne do wyboru** (`SRC-004`). Jeżeli takie źródło jest już aktywne, jego widok może pokazać komunikat braku karty/serwera zgodnie z wcześniejszymi kontraktami. Menu ogólne i edycja ustawień niezwiązanych z X pozostają dostępne. Po ukryciu starej listy **krótko pokaż „Źródło zmienione” i pozostań na tym poziomie menu** (`UI-013-A`,); dokładna geometria i czas animacji nadal **OTWARTE TECHNICZNIE**, bez narzucania layoutów.

**Trwałość:** widoczność list zależy od aktualnego `SourceId`, zdolności profilu i stanu widoku w **RAM**; bez nowego NVS/Flash ani dodatkowych zapamiętanych filtrów. Niezmienione trwałe źródło startowe i ustawienia profilu.

**Testy akceptacyjne:**

- **T-UI-010-A:** aktywne DLNA → lista plików DLNA widoczna; WWW przełącza na WEB → zawartość listy DLNA znika, kontener menu zostaje otwarty.
  - **T-UI-010-B:** po DLNA→WEB spóźnione OK na zapamiętanym indeksie listy DLNA → brak PLAY DLNA i brak zmiany `SourceId`.
  - **T-UI-010-C:** aktywne WEB → długie przytrzymanie enkodera otwiera stacje WEB; widok innych nieaktywnych źródeł nie pojawia się w tym menu.
  - **T-UI-010-D:** dwuklik na PLAYER → karuzela zawiera WEB i wszystkie inne źródła z capability, nawet gdy nie są aktywne; zgodnie z `UI-009` i `SRC-004-C`.
  - **T-UI-010-E:** DLNA wspierane, ale NAS offline → DLNA wciąż widoczne w karuzeli, można je jawnie wybrać i zobaczyć brak gotowości (`SRC-004`).
  - **T-UI-010-F:** profil bez SD → SD nigdzie nie pojawia się w selektorze ani w kontekstowych menu (`SRC-004-C`).
  - **T-UI-010-G:** zdalna zmiana X→Y przy otwartym *ogólnym* menu ustawień → menu nie znika, edycja niesprzeczna pozostaje, bez ukrywania niezwiązanych pozycji.
  - **T-UI-010-H:** wielokrotne X→Y→Z i szybkie OK → brak race, wycieków lub flash writes; tylko jeden aktywny tor i brak uruchomienia utworu ze starego kontekstu.

#### UI-011 — WWW anuluje lokalną edycję i wyświetla krótkie powiadomienie

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** aktywna lokalna **niezatwierdzona** edycja parametru P, a WWW **skutecznie zatwierdziło** nową wartość **tego samego P**; konflikt rozstrzyga `UI-008`.

**Zachowanie:** anulować lokalny bufor P, odświeżyć wyświetlaną wartość na zatwierdzoną z WWW i **krótko pokazać „Zmieniono w WWW”**, pozostając na bieżącym poziomie menu. Późniejsze lokalne potwierdzenie starego bufora jest nieskuteczne. Powiadomienie nie zastępuje istotnych komunikatów błędów, nie blokuje CORE i nie resetuje odtwarzania.

**Wyjątki:** zmiana innego parametru przez WWW nie anuluje P ani nie wyświetla fałszywego konfliktu; nieudana/nieautoryzowana zmiana WWW nie unieważnia lokalnej edycji. Gdy lokalny użytkownik wcześniej zakończył edycję, bez bieżącego konfliktu, nie wymagamy komunikatu. Nie narzucać czasu w milisekundach, modalnych okien ani nowej geometrii małych OLED. Timeout później działa według `UI-003/004`.

**Trwałość:** powiadomienie, odświeżony lokalny bufor i znacznik konfliktu wyłącznie w **RAM**; zapis następuje tylko w ramach właściwej zatwierdzonej konfiguracji WWW, bez powielania NVS/Flash.

**Testy akceptacyjne:**

- **T-UI-011-A:** lokalny P=10→20 w buforze, WWW zapisuje P=30 → krótki „Zmieniono w WWW”, w UI 30, bufor 20 odrzucony.
  - **T-UI-011-B:** po pokazaniu komunikatu spóźnione lokalne OK na P=20 nie nadpisuje 30.
  - **T-UI-011-C:** lokalna edycja P, WWW zmienia Q → brak komunikatu o konflikcie dla P i zachowanie jego niezatwierdzonego bufora.
  - **T-UI-011-D:** nieudana autoryzacja/zapis WWW parametru P → brak anulowania lokalnej edycji i brak fałszywego „Zmieniono w WWW”.
  - **T-UI-011-E:** komunikat nie zamyka menu i nie otwiera PLAYER; osobny WWW-timeout działa wg `UI-003/004`.
  - **T-UI-011-F:** mały OLED i TFT wyświetlają czytelne powiadomienie bez zakrycia krytycznego błędu i bez zmiany zatwierdzonego layoutu.
  - **T-UI-011-G:** seria szybkich zatwierdzeń WWW dla tego samego P → w UI i CORE ostatecznie najnowsza zatwierdzona wartość; żadna stara nie wygrywa przez opóźnienie zdarzeń.
  - **T-UI-011-H:** zamknięcie komunikatu/upływ czasu jego prezentacji nie generuje dodatkowych zapisów Flash/NVS i nie przerywa strumienia audio.

#### UI-012 — Karuzela otwiera się z zaznaczeniem aktywnego źródła

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** normalny PLAYER, dwuklik enkodera lub równoważne autoryzowane wejście otwiera selektor/karuzelę źródeł (`CTRL-005`, `UI-002/009`).

**Zachowanie:** początkowym zaznaczeniem jest **aktualne aktywne `SourceId`**, jeżeli należy do legalnej, filtrowanej przez capabilities listy profilu. Samo otwarcie lub przewijanie nie przełącza źródła, nie restartuje strumienia i nie uruchamia PLAY. Dopiero świadome zatwierdzenie pozycji wywołuje odpowiednią akcję CORE.

**Wyjątki:** wspierane, choć niegotowe źródło pozostaje zaznaczalne (`SRC-004`); `UI-012` nie ukrywa pozostałych wspieranych pozycji. Błędny startowy `SourceId` lub brak capability profilu podlega `SRC-005`: WEB/STOP z błędem konfiguracji; selektor pokazuje WEB bez samoczynnego audio. Zmiana `SourceId` przez WWW podczas otwartego selektora: **zachować lokalne podświetlenie**, bez cichego PLAY (`UI-014-B`, zatwierdzone w); ponowne otwarcie zaznacza nowy aktywny `SourceId` (`UI-012`).

**Trwałość:** podświetlenie selektora wyłącznie **RAM** w danym widoku, nie zapisywać jako nowej preferencji trwałej; ostatnia skonfigurowana wartość źródła startowego jest odrębna (`SRC-005`).

**Testy akceptacyjne:**

- **T-UI-012-A:** aktywne DLNA → otwarcie selektora → zaznaczone DLNA, nie WEB.
  - **T-UI-012-B:** aktywne BT → selektor pokazuje BT, bez wysłania AVRCP ani zmiany toru audio.
  - **T-UI-012-C:** aktywne, ale offline DLNA → zaznaczone DLNA, ponieważ nadal ma capability.
  - **T-UI-012-D:** użytkownik przesuwa podświetlenie na WEB, lecz nie klika OK → CORE pozostaje na dotychczasowym źródle.
  - **T-UI-012-E:** świadome OK na wspieranym źródle B → przełączenie dokładnie raz, zgodnie z `SRC-001/004`, bez auto-PLAY po samym podświetleniu.
  - **T-UI-012-F:** otwórz selektor dwa razy w różnych źródłach → przy każdym otwarciu podświetlone aktualne, bez zapamiętywania starego kursora.
  - **T-UI-012-G:** profil bez SD → SD nie występuje w selektorze, a źródło aktywne wybierane jest wyłącznie z legalnych ID.
  - **T-UI-012-H:** po restarcie i WAKE selektor początkowo zaznacza skonfigurowane źródło startowe; na małym OLED/TFT nie przerywa PLAYER/audio ani nie wykonuje zapisów NVS.

#### UI-013 — Po ukryciu listy nieaktywnego źródła pozostań w menu i pokaż „Źródło zmienione”

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** lokalna lista materiałów źródła X jest otwarta, a zdalne autoryzowane sterowanie zmieniło aktywny `SourceId` na Y; według `UI-010` zawartości X nie wolno już wyświetlać ani uruchamiać.

**Zachowanie:** natychmiast ukryć pozycje X, odrzucić ich stare akcje i na dotychczasowym poziomie krótko pokazać „Źródło zmienione”. **Nie przechodzić automatycznie poziom wyżej ani na PLAYER** (`UI-006`). **Dwuklik enkodera cofa o dokładnie jeden poziom** (`CTRL-008`), jak w innych menu; działają także zwykły timeout WWW (`UI-003/004`) oraz właściwe odpowiedniki WSTECZ z pilota/adapterów, jeśli są obsługiwane. Po wygaśnięciu komunikatu nie przywracać starej listy; zawartość nieaktywnego X pozostaje niewidoczna do świadomego powrotu do X.

**Wyjątki:** otwarte menu ogólne, niezwiązane z X, nie wymaga tego komunikatu tylko dlatego, że zmieniło się źródło (`UI-005/006`). Poziom tekstu/długość wyświetlania można dostosować do OLED/TFT **bez wymuszenia nowej geometrii**. Przy kolejnych szybkich zmianach X→Y→Z wyświetlić aktualne, nie kolejkę przestarzałych komunikatów. Bez samoczynnego uruchomienia audio i bez zmiany SOURCE na stary X. Komunikaty bezpieczeństwa o wyższym priorytecie nie mogą zostać nadpisane.

**Trwałość:** znacznik nieaktualnego kontekstu, komunikat i aktualny stos menu wyłącznie **RAM**; bez dodatkowych zapisów do NVS/Flash. Konfigurowalny timeout WWW pozostaje według `UI-003`.

**Testy akceptacyjne:**

- **T-UI-013-A:** otwarta lista DLNA, WWW zmienia na WEB → lista znika, kontener pozostaje, krótki napis „Źródło zmienione”.
  - **T-UI-013-B:** w stanie komunikatu dwuklik → cofa o jeden poziom menu, **nie** bezwarunkowo na PLAYER.
  - **T-UI-013-C:** po zniknięciu komunikatu nie pojawia się stara lista ani stary tytuł X jako bieżący.
  - **T-UI-013-D:** spóźnione lokalne OK na starej liście nie przełącza na X, nie wywołuje jego PLAY i nie omija `UI-007/010`.
  - **T-UI-013-E:** zdalna zmiana źródła przy otwartym niezależnym menu ustawień nie generuje błędnego alarmu „Źródło zmienione”.
  - **T-UI-013-F:** po odliczeniu istniejącego timeoutu menu wraca do PLAYER z aktualnym Y; bez dodatkowego PLAY lub zapisu NVS.
  - **T-UI-013-G:** szybkie WWW X→Y→Z, nie zalegają stare komunikaty ani wskaźniki list X/Y; CORE i PLAYER zachowują Z.
  - **T-UI-013-H:** na małym OLED oraz TFT krótkie powiadomienie jest czytelne i nie zmienia zatwierdzonego układu ani pracy toru audio.

#### UI-014 — WWW zmienia źródło przy otwartej karuzeli, ale nie przesuwa lokalnego kursora

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** użytkownik otworzył karuzelę/selektor źródeł, początkowo zaznaczony był aktywny `SourceId` zgodnie z `UI-012`; w trakcie oglądania lub przewijania WWW zmienia aktywne źródło na inne.

**Zachowanie:** CORE natychmiast aktualizuje `SourceId` zgodnie z zewnętrzną komendą; **nie przesuwa automatycznie podświetlenia karuzeli**, nawet jeśli przedtem użytkownik przesunął je na inną pozycję. Nadal można przewijać według `UI-002/009`, a lokalny świadomy klik OK zatwierdza **aktualnie podświetlone, legalne źródło** zgodnie z `CTRL-007`, `SRC-001/004`. Po zamknięciu i **ponownym otwarciu** selektora podświetlenie startowe ponownie odpowiada aktualnemu aktywnemu `SourceId` (`UI-012`). Sam zdalny update nie jest lokalnym OK ani PLAY.

**Wyjątki:** źródło, którego capability przestało być obsługiwane lub nie jest legalną pozycją selektora, **nie może zostać zatwierdzone** tylko z powodu starego kursora; dokładny UX takiej zmiany profilu pozostaje technicznie otwarty. Chwilowo offline, lecz wspierane źródło pozostaje wybieralne (`SRC-004`). Jeśli lokalnie zatwierdzono to samo aktywne źródło, zwykle obowiązuje no-op `SRC-003`; nie dokładać wymyślonego PLAY. Nie zmieniać zatwierdzonej polityki `UI-006` (zdalne WWW nie zamyka menu).

**Trwałość:** podświetlenie, wskaźnik otwarcia karuzeli i wersja stanu źródła wyłącznie **RAM**; żadnego zapisu indeksu do Flash/NVS przy zmianie WWW, ruchu czy timeout.

**Testy akceptacyjne:**

- **T-UI-014-A:** aktywne DLNA → otwórz karuzelę → DLNA zaznaczone; przesuń na BT, WWW zmienia na WEB → podświetlone pozostaje BT.
  - **T-UI-014-B:** karuzela otwarta z DLNA bez ruchu kursora, WWW zmienia na WEB → podświetlenie pozostaje na DLNA do zamknięcia.
  - **T-UI-014-C:** przy otwartej karuzeli i WWW źródło Y, lokalne OK na legalnym podświetlonym X świadomie wybiera X, bez odtwarzania od samego kursora.
  - **T-UI-014-D:** zamknij bez OK, otwórz ponownie po WWW→WEB → startowe podświetlenie = WEB, niezależnie od poprzedniego kursora.
  - **T-UI-014-E:** WWW X→Y→Z przy otwartym selektorze → zaznaczenie nie skacze i nie inicjuje niechcianych zmian źródła.
  - **T-UI-014-F:** zaznaczone wspierane, ale niegotowe SD/DLNA pozostaje legalne i możliwe do świadomego wyboru zgodnie z `SRC-004`.
  - **T-UI-014-G:** stara pozycja bez capability nie jest wykonywana przy spóźnionym OK; brak nielegalnego źródła i drugiego toru audio.
  - **T-UI-014-H:** mały OLED i TFT + wygaśnięcie WWW-timeoutu: kursor nie zapisuje się do NVS, po kolejnym otwarciu aktualny `SourceId` jest zaznaczony.

#### UI-015 — W karuzeli oznacz chwilową niedostępność wspieranego źródła, ale pozwól na wybór

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** istnieje odpowiednia capability profilu (np. DLNA, SD), ale bieżący stan gotowości CORE wskazuje brak serwera/karty/łączności lub inną wiarygodną chwilową niedostępność; selektor jest wyświetlany na OLED/TFT.

**Zachowanie:** zachować pozycję w stałej kolejności `WEB→BT→HA→DLNA→SD` (`UI-009`), z niewielkim sygnałem „niedostępne” właściwym dla layoutu; **nie wyszarzać jej w sposób blokujący wybór** i pozwolić użytkownikowi świadomie ją zatwierdzić. Po wyborze pozostawać na wskazanym źródle i pokazać brak gotowości według `SRC-004` (oraz odpowiedniego kontraktu źródła), **bez automatycznego fallbacku, PLAY ani przełączenia**. Zmiana gotowości może aktualizować oznaczenie na bieżąco, bez przesuwania kursora karuzeli (`UI-014`).

**Wyjątki:** **brak capability** oznacza brak pozycji w selektorze (`SRC-004-C`); to inny stan niż chwilowa niedostępność. Oznaczenie pokazuj tylko na podstawie **zweryfikowanego stanu**, nie zgaduj z braku metadanych. Sam fakt braku odtwarzania lub sparowanego telefonu BT nie musi oznaczać awarii źródła — szczegóły semantyki gotowości BT/HA/WEB oraz ikony na mikrowyświetlaczach pozostają **OTWARTE TECHNICZNIE** (`Q-UI-SOURCE-READY-INDICATOR`). Nie naruszać uprzednio zatwierdzonych ikon/ramek i geometrii SSD1322 ani innych profili.

**Trwałość:** symbol gotowości i stan UI są **RAM**, aktualizowane zdarzeniowo; bez zapisów Flash/NVS, bez osobnego ustawienia ukrywania źródeł. Nie tworzyć dodatkowego odczytu sieciowego na każdą klatkę.

**Testy akceptacyjne:**

- **T-UI-015-A:** DLNA wspierane, brak NAS → DLNA nadal w karuzeli, ma drobny wskaźnik niedostępności, nie znika.
  - **T-UI-015-B:** po świadomym zatwierdzeniu niedostępnego DLNA aktywne źródło = DLNA i status braku gotowości, bez powrotu do WEB ani auto-PLAY.
  - **T-UI-015-C:** SD wspierane, karta wyjęta → SD widoczne z oznaczeniem; świadomy wybór nie montuje fikcyjnej karty ani nie uruchamia audio.
  - **T-UI-015-D:** profil bez SD → jej pozycji w karuzeli nie ma w ogóle, a nie jest oznaczona jako „offline”.
  - **T-UI-015-E:** NAS/karta wraca → znika wskaźnik niedostępności po potwierdzeniu gotowości, bez zmiany kursora/source i bez automatycznego PLAY.
  - **T-UI-015-F:** źródło obsługiwane i zatrzymane na STOP, lecz gotowe → nie oznaczaj fałszywie jako „niedostępne” tylko dlatego, że nie gra.
  - **T-UI-015-G:** chwilowy brak Wi-Fi/serwera, szybkie zmiany gotowości i przeglądanie karuzeli → aktualny wskaźnik, zachowane kursory, brak race/cyklicznych zapisów Flash.
  - **T-UI-015-H:** wskaźnik na OLED 128×32, SSD1322 i TFT jest widoczny bez niszczenia zatwierdzonych layoutów; gdy status nieznany, nie pokazuje niepopartego oznaczenia awarii.

#### UI-016 — Długi tekst przewija się istniejącym mechanizmem, bez duplikacji ustawień

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** widoczne pole tekstowe dla nazwy stacji, wykonawcy/tytułu utworu, pozycji listy lub nazwy źródła, w którym tekst przekracza dostępną szerokość; profil i renderer obsługują to pole. Nazwa kodeka korzysta z istniejącego scrollu tylko wtedy, gdy jest on dostępny dla tego pola i pasuje do geometrii (P4-A/`WEB-029`); w przeciwnym razie można skrócić sam napis. Nie wymuszać przewijania stałych piktogramów, ramek, liczników, bitrate ani innych pól nieprzeznaczonych do scroll.

**Zachowanie:** długi tekst porusza się płynnie i czytelnie w granicach pola, zgodnie z bieżącym ustawieniem prędkości i pauzy ze strony WWW, bez nachodzenia na sąsiednie pola. Krótki tekst pozostaje nieruchomy. Zmiana tekstu, źródła lub ekranu resetuje odpowiednio stan przewijania, bez wyświetlania fragmentu poprzedniej wartości. Jeśli istniejąca konfiguracja dopuszcza wyłączenie przewijania, **zachować ją** i użyć dotychczasowego sposobu prezentacji zastępczej, nie zastępować nastawy decyzją hard-coded.

**Wyjątki:** obowiązują wcześniej zatwierdzone geometrie OLED SSD1306/SSD1322 oraz TFT ST7796S. Dla kodeka pełna wartość pozostaje w CORE/WWW także wtedy, gdy wyświetlacz pokazuje skrót; P4-A nie upoważnia do tworzenia nowego silnika scroll. Płynność i ewentualne różnice sterowników to problem **audytu istniejącego kodu**, nie mandat do przeprojektowania ekranów. Przewijanie nie może wywoływać blokowania AudioTask, migotania, globalnego odrysowania całej ramki bez potrzeby ani zapisu Flash/NVS per klatka.

**Trwałość:** prędkość, pauza, włączenie przewijania — **istniejąca trwała konfiguracja WWW**, bez alternatywnego formatu; offset, timery, bieżące pole — wyłącznie RAM. Nie zmieniać nastaw użytkownika przy OTA/boot/standby bez odrębnej decyzji.

**Testy akceptacyjne:**

- **T-UI-016-A:** nazwa mieszcząca się w polu na OLED/TFT nie przemieszcza się ani nie mruga.
  - **T-UI-016-B:** bardzo długa nazwa stacji i utworu przewija się czytelnie we właściwym polu i nie narusza ramek/ikon.
  - **T-UI-016-C:** zmiana prędkości w istniejących ustawieniach WWW rzeczywiście zmienia tempo przewijania na fizycznym wyświetlaczu.
  - **T-UI-016-D:** zmiana czasu pauzy w WWW jest respektowana w cyklu przesuwania, także po restarcie.
  - **T-UI-016-E:** istniejąca opcja wyłączenia scroll nadal działa; wyłączenie nie psuje krótkich tekstów i nie tworzy drugiej nastawy.
  - **T-UI-016-F:** przełączenie źródła, zmiana stacji/utworu i STOP nie pokazują fragmentu starej wartości ani nie wznawiają starego offsetu.
  - **T-UI-016-G:** jednoczesne przewijanie, VU, Wi-Fi i metadane nie prowadzą do migania SSD1322, OLED S0 ani TFT, ani do niepotrzebnych pełnych odrysów.
  - **T-UI-016-H:** test na każdym faktycznie obsługiwanym wariancie wyświetlacza i profilu rejestruje PASS/FAIL/SKIP z powodem; same testy WWW nie stanowią dowodu HIL.

#### UI-017 — Ekran OLED 128×32 priorytetyzuje czytelne informacje

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** faktycznie zainstalowany wariant OLED 128×32 na profilu posiadającym taką capability. Nie przenosić tej zasady jako polecenia modyfikacji większych SSD1322/TFT ani obecnych SSD1306 128×64.

**Zachowanie:** zachować poprawną tożsamość aktywnego źródła, wiarygodny stan transportu i najistotniejszą informację o materiale zgodnie z możliwościami małego layoutu. Jeśli mały layout pokazuje kodek, stosować P4-A w jego istniejącym polu; skrót ekranowy nie zmienia pełnej wartości w modelu. Wybór priorytetów i faktyczne dopasowanie oceniać wobec **obecnie działającego renderera**: najpierw sprawdzić, co jest już wyświetlane i czy nie kłamie o stanie. Nie projektować automatycznej karuzeli ekranów ani wielkiego refaktoru fontów bez odrębnego uzasadnienia.

**Wyjątki:** normalne menu, komunikaty krytyczne, OTA/Recovery i specjalne widoki zachowują własne priorytety bezpieczeństwa; brak pola na mini-OLED nie oznacza braku danych w CORE/WWW. Nie ukrywać błędu źródła, by pokazać ozdobnik. Nie uznawać jednego layoutu za wzór wymuszający zmianę pozostałych.

**Trwałość:** priorytety wynikają z capabilities/renderera, bez nowych ustawień NVS; dane źródła nadal aktualne w RAM i WWW.

**Testy akceptacyjne:**

- **T-UI-017-A:** fizyczny OLED 128×32 pokazuje poprawne źródło i faktyczny STOP/PLAY lub odpowiedni stan niedostępności.
  - **T-UI-017-B:** zmiana długości nazwy/tytułu nie powoduje ucięcia ikon lub nakładania się pól krytycznych.
  - **T-UI-017-C:** po zmianie metadanych i źródła CORE oraz WWW mają pełne dane, mimo że 128×32 nie wyświetla wszystkich pól.
  - **T-UI-017-D:** ekran 128×32 nie przełącza samoczynnie co kilka sekund niezależnych stron z danymi.
  - **T-UI-017-E:** normalny PLAY/STOP, MUTE/LINE i błąd źródła nie są mylone z animacją lub stanem z poprzedniego źródła.
  - **T-UI-017-F:** przejście MENU→PLAYER pokazuje aktualny model bez przypadkowego odtworzenia poprzedniej strony.
  - **T-UI-017-G:** wersje 128×64, SSD1322 i TFT zachowują swoje dotychczasowe layouty; nie wdrożono globalnej zmiany fontów/geometrii.
  - **T-UI-017-H:** po audycie istniejącego renderera każdą brakującą informację klasyfikować jako zamierzony priorytet, bug lub OTWARTE, nie jako domyślną zgodę na przebudowę.

#### UI-018 — Metadane aktualizują CORE/WWW, bez ukrytego odrysowania PLAYER

**Status normy:** ZATWIERDZONE (z zastrzeżeniem jawnych szczegółów technicznych).

**Warunki:** lokalne menu, selektor źródeł lub widok kontekstowy jest otwarty podczas zmiany utworu, metadanych, parametrów streamu, statusu odtwarzania lub łączności.

**Zachowanie:** model CORE nadal otrzymuje wszystkie właściwe zdarzenia i nie przestaje grać; WWW otrzymuje zgodny stan. Zmianę ukrytego PLAYER oznaczyć jako wymagającą właściwego odświeżenia po jego ponownym wejściu, bez rysowania w niewidocznym buforze lub SPI pełnych klatek wyłącznie dla nieaktywnej strony. Aktywny widok menu odświeża **tylko własne pola**, jeśli jego zawartość rzeczywiście zależy od danego zdarzenia. To dopełnia `UI-005` i nie oznacza zamrożenia modelu CORE.

**Wyjątki:** renderowanie musi zachować spójność po błędzie, zmianie źródła przez WWW (`UI-006/010/013`), wake, zmianie orientacji lub wymuszonej pełnej inicjalizacji ekranu; pełny redraw jest dopuszczalny, gdy faktycznie wymagany po utracie zawartości panelu, a nie na każdą metadaną. Wyświetlacze OLED/TFT korzystają z już istniejących mechanizmów invalidacji i częściowego odrysowania — nie dodawać równoległego renderera.

**Trwałość:** stan widoku, flaga dirty i cache renderera tylko w RAM, bez zapisu do NVS; ustawienia WWW nietknięte.

**Testy akceptacyjne:**

- **T-UI-018-A:** otwarte menu + zmiana artysty/utworu: menu pozostaje, audio gra, CORE i WWW mają nowe metadane.
  - **T-UI-018-B:** podczas otwartego menu licznik redraw/transfer SPI dla ukrytego PLAYER nie rośnie od samych metadanych, z wyjątkiem uzasadnionej invalidacji.
  - **T-UI-018-C:** po powrocie do PLAYER natychmiast pojawiają się najnowsze źródło, tytuł, wykonawca i stan transportu.
  - **T-UI-018-D:** wiele zmian metadanych przy otwartym menu nie wywołuje burstu historycznych odrysów po powrocie — liczy się ostatni stan.
  - **T-UI-018-E:** zdalna zmiana źródła przez WWW nie zamyka menu i nie powoduje renderowania starego PLAYER ani starej listy.
  - **T-UI-018-F:** OLED SSD1322 nie miga ani nie wysyła pełnej ramki przy każdej nieistotnej aktualizacji; nie jest to potwierdzone bez HIL.
  - **T-UI-018-G:** aktywne menu, którego pole wymaga odświeżenia, nadal aktualizuje **to pole**, bez globalnego przerysowania i bez utraty obsługi gestów.
  - **T-UI-018-H:** OTA/Recovery/standby/wybudzenie i wymuszony redraw po rzeczywistej utracie bufora pozostają poprawne; brak zamrożenia widoku.

#### UI-019 — Menu ustawień wizualnie i nawigacyjnie jak wybór stacji

**Status normy:** ZATWIERDZONE. **Stan implementacji:** wspólny `UnifiedCarouselRenderer` dla menu i stacji; IMPLEMENTED / SOFTWARE PASS według raportu implementacji / HIL PENDING na konkretnym obrazie i profilu.

**Ustalenie:** Menu Główne oraz wszystkie podmenu zawierające listę ustawień mają prezentować dostępne pozycje **tym samym wzorcem wizualnym i nawigacyjnym, którego VoxOne używa już do wyboru stacji**. Nie chodzi o pokazanie stacji w menu, lecz o **identyczny sposób pokazywania i wybierania ustawień**: wyeksponowana bieżąca pozycja, spójny nagłówek, informacja o miejscu w zestawie (jeśli dany layout ją obsługuje), ten sam styl zaznaczenia, ruchu i prezentacji długich nazw. Dostosować do geometrii dostępnego ekranu (S0 128×64, DIN0 128×32, M0 SSD1322 256×64, L0 TFT 480×320), zamiast kopiować wprost piksele pomiędzy różnymi rozdzielczościami. Nie zmieniać wyglądu zatwierdzonych ekranów PLAYER.

**Nawigacja:** obrót enkodera w obu trybach NORMAL/REVERSED przesuwa zaznaczenie menu o jedną pozycję; SW1/SW3 robią to samo jako GÓRA/DÓŁ, SW2 i krótki klik enkodera zatwierdzają. Zatwierdzenie kategorii otwiera następny poziom, zatwierdzenie nastawy otwiera dotychczasowy edytor, a świadome zatwierdzenie wartości stosuje istniejącą politykę zapisu/odrzucania zmian. Dwuklik wraca **o jeden poziom**, a z menu głównego do PLAYER. Długie przytrzymanie enkodera w otwartym menu nie wykonuje akcji. Sam ruch zaznaczenia nie zmienia ustawień, głośności, źródła ani odtwarzania.

**Granice i wyjątki:** przejmujemy wzorzec prezentacji i gesty nawigacyjne z wyboru stacji, **ale nie naruszamy wcześniej zatwierdzonego `CTRL-015`** — zwykłe menu na końcu listy nie zawija kursora na początek; to jawny wyjątek od karuzel o innej semantyce. Wybór źródeł nadal zapętla się zgodnie z `UI-002`. Puste listy, funkcje bez sterownika (`CAP-001`), ekran potwierdzenia zapisu, suwaki/edytory wartości, operacje krytyczne OTA/Recovery i specjalne widoki nie mogą być potraktowane jak zwykłe zaznaczenie opcji menu. Zmiana źródła przez WWW nie zamyka menu (`UI-006`); timeout i odrzucanie niezatwierdzonej edycji pozostają według `UI-003/004`. Nie wymuszać ponownego PLAY, resetu MCU ani ponownego rysowania całego ekranu przy każdym obrocie.

**Stan kodu:** `src/core/ui_menu.cpp`, `src/core/ui_input.cpp`, `src/core/unified_carousel_renderer.cpp`, `src/core/display.cpp` i backendy `src/displays/` używają wspólnego modelu pozycji i renderowania. Menu ma centralną prezentację, `ScrollGroupEngine` i wskaźnik „EDYCJA”. Raport implementacji potwierdza testy programowe; wygląd i wejścia wymagają HIL na konkretnym obrazie.

**Trwałość:** pozycja kursora, stan podmenu i animacja w RAM. Zmiana widoku lub przewinięcie pozycji nie zapisują NVS/SPIFFS. Ustawienia trwałe zapisują się wyłącznie zgodnie z istniejącym zatwierdzeniem (i nie zapisują przy anulowaniu lub timeout). Niezależny timeout menu jest określony w `UI-020-B`; nie należy podłączać go do starej wartości timeoutu stacji.

**Testy akceptacyjne:**

- **T-UI-019-A:** na S0, M0 i L0 porównać wybór stacji z Menu Głównym: zgodny sposób prezentacji podświetlonej pozycji, nagłówka i nawigacji, z zachowaniem specyfiki rozdzielczości.
- **T-UI-019-B:** obrót EC11 w menu przesuwa dokładnie jedną pozycję w górę lub dół; zarówno NORMAL, jak i REVERSED nie zmieniają głośności ani stacji w tym widoku.
- **T-UI-019-C:** SW1/SW3 przesuwają zaznaczenie, a SW2/krótki klik otwierają wskazane podmenu albo edytor, nie wykonując akcji dla pozycji sąsiedniej.
- **T-UI-019-D:** menu → AUDIO → konkretne ustawienie → dwuklik wraca do AUDIO, kolejny do Menu Głównego, następny do PLAYER; long w menu pozostaje bez akcji.
- **T-UI-019-E:** zmiana nastawy korzysta z obecnego edytora i wymaganego potwierdzenia; cofnięcie/timeout odrzuca niezapisany draft, nawigacja nie generuje zapisu Flash/NVS.
- **T-UI-019-F:** na pierwszej i ostatniej pozycji **zwykłego menu** dodatkowy ruch nie zawija kursora, mimo wspólnego wyglądu z karuzelą stacji (`CTRL-015`); karuzela wyboru źródeł nadal zachowuje własną pętlę.
- **T-UI-019-G:** OLED 128×32/128×64, SSD1322 i TFT pokazują czytelne i nieucięte pozycje, bez migotania i zbędnego pełnego transferu; działa istniejący scroll długich nazw i powrót z menu do bieżącego PLAYER.
- **T-UI-019-H:** muzyka podczas przechodzenia po menu gra bez przerwania; zmiana źródła przez WWW nie powoduje błędnej akcji, a funkcje bez sterownika są ukryte. Wyniki HIL zapisane osobno na konkretnym BIN/profilu.

#### UI-020 — Osobny konfigurowalny w WWW czas powrotu z MENU (wariant B)

**Status normy:** ZATWIERDZONE `UI-020-B` — **IMPLEMENTED / SOFTWARE PASS według raportu implementacji / HIL PENDING** dla wcześniejszego zakresu `menuSeconds`. P16-A/P17-A są zatwierdzoną normą bez potwierdzonego wykonania w tym raporcie; HIL na konkretnym obrazie i profilu nadal oczekuje na wykonanie.

**Warunki:** użytkownik korzysta z menu głównego, podmenu, edytora, SAVE_CONFIRM, SOURCE, DLNA albo SD. Pole `menuSeconds` jest niezależnie konfigurowalne przez WWW, obejmuje zakres 0–120 s i ma wartość domyślną 10 s; 0 wyłącza timeout tych widoków.

**Zachowanie:** WWW udostępnia **osobne ustawienie „Czas powrotu z menu”**. Są trzy **niezależne** czasy: (1) `menuSeconds` dla menu głównego, podmenu, edytorów, SAVE_CONFIRM, SOURCE, DLNA i SD, (2) lista stacji, (3) transport Bluetooth. Zmiana jednego nie wpływa na dwa pozostałe. Po wygaśnięciu czasu MENU następuje powrót do PLAYER, bez zmiany aktualnego `SourceId`, bez wywołania PLAY/STOP i bez przerwania już grającego materiału (`UI-003`). Jeśli edycja jest niezapisana, odrzucić wyłącznie jej draft (`UI-004-B`). Każda rzeczywista obsługiwana interakcja lokalna w menu rozpoczyna nowe odliczanie; zmiana metadanych lub pasywny status WWW nie resetują timera. Zapisywany parametr powinien korzystać ze sprawdzonego mechanizmu bezpiecznej, autoryzowanej aktualizacji konfiguracji, nie z nowej równoległej ścieżki zapisów w callbacku WWW.

**Zgodność wsteczna i trwałość:** dotychczasowe zapisane czasy listy stacji i BT pozostają nienaruszone. Po aktualizacji urządzenie bez zapisanego nowego parametru rozpoczyna z **10 s MENU** (zachowanie wcześniejszego firmware) do świadomej zmiany w WWW; później odczytuje własny zapis trwale przez restart i standby/WAKE. Samo odliczanie działa w RAM i nie powoduje zapisów NVS/Flash. Według implementacji i testów programowych przyjęto zakres 0–120 s, gdzie 0 wyłącza odliczanie; utrwalenie ma rekord NVS v2, a kopia konfiguracji schemat v3, zgodne wstecz z istniejącymi danymi.

**Wyjątki:** podczas aktywnej aktualizacji lub krytycznego zapisu ekran postępu **nie podlega zwykłemu `menuSeconds`**, nawet gdy otwarto go z MENU. Pokazuje prawdziwy postęp i stan operacji aż do jej zakończenia lub właściwego widoku wyniku/błędu (P16-A), bez fikcyjnego sukcesu, powrotu do PLAYER w połowie operacji i przerwania zapisu. Dotyczy również krytycznego zapisu przy przywracaniu konfiguracji; nie zmienia autoryzacji eksportu/importu kopii ani ścieżek `SECURITY`. Samo otwarcie ekranu aktualizacji bez uploadu i zapisu nie jest aktywną aktualizacją i nie blokuje zwykłego POWER (P17-A, `PWR-008`). Recovery i operacje destrukcyjne zachowują własne priorytety bezpieczeństwa. Lista stacji i BT nie zaczynają korzystać z nowej nastawy. Karuzela SOURCE oraz widoki DLNA i SD korzystają z `menuSeconds`; lista stacji i transport BT pozostają przy swoich timerach. Synchronizacja przez WWW w czasie lokalnej edycji nadal respektuje `UI-008/011`.

**Stan implementacji według raportu:** `src/core/ui_timeout_config.h/.cpp`, `src/core/ui_state.cpp`, `src/core/commandhandler.cpp`, `src/core/config_restore.h/.cpp`, `src/core/netserver.cpp`, `src/core/web_config_command.h`, `src/core/security_http_adapter.cpp`, `web-src/voxone.html/.js` oraz assety SPIFFS. Wymaga jeszcze HIL trwałości, migracji, odliczania i bezpieczeństwa podczas OTA. Raport nie dowodzi wykonania nowo dodanych P16-A/P17-A.

**Testy akceptacyjne:**

- **T-UI-020-A:** ustaw w WWW czas MENU inny niż czasy stacji i BT; menu główne zamyka się dokładnie według czasu MENU, a lista stacji i transport BT według własnych nastaw.
- **T-UI-020-B:** otwórz AUDIO, SCREEN i lokalny edytor wartości; wszystkie korzystają z czasu MENU, bez powrotu po starych, zaszytych 10 s, jeśli skonfigurowano inną wartość.
- **T-UI-020-C:** po aktualizacji z poprzedniej konfiguracji brak nowego pola daje 10 s MENU, bez utraty dotychczasowych nastaw stacji i BT; potem nastawę można zmienić i zapisać.
- **T-UI-020-D:** nowe ustawienie MENU przetrwa reset MCU i normalny wake, nie zmieni stanów SOURCE, MUTE ani głośności.
- **T-UI-020-E:** aktywna niezapisana lokalna edycja wygasa i odrzuca draft, a zapisana wcześniej wartość oraz inne ustawienia pozostają nienaruszone; po powrocie odtwarzanie trwa bez restartu.
- **T-UI-020-F:** ruch enkodera, SW1/SW2/SW3 i obsługiwane zdarzenia lokalne resetują timer MENU; metadane, Wi-Fi/VU i pasywne WS statusy nie resetują go.
- **T-UI-020-G:** odliczanie i zmiana widoku nie wykonują zapisów NVS/Flash, a WWW odrzuca wartości nieprawidłowe i nieautoryzowane bez zmiany trzech timerów.
- **T-UI-020-H:** podczas OTA, Recovery i rozpoczętego krytycznego zapisu timeout nie przerywa operacji ani nie deklaruje fałszywego sukcesu; przy aktywnej aktualizacji lub krytycznym zapisie ekran postępu pozostaje do wyniku/błędu (P16-A). SOURCE, DLNA i SD wracają do PLAYER według `menuSeconds`, bez PLAY; lista stacji i transport BT zachowują własne timery.
- **T-UI-020-I:** `menuSeconds=1` zamyka MAIN, podmenu, SOURCE, DLNA i SD do PLAYER bez PLAY; niezależne czasy listy stacji i transportu BT pozostają bez zmian, a zatwierdzone ustawienia trwają.
- **T-UI-020-J:** przy dirty draft timeout w MAIN/SOURCE/DLNA/SD odrzuca tylko niezapisane zmiany; bieżące źródło, stan transportu i zatwierdzone ustawienia pozostają bez zmian.
  - **T-UI-020-K:** `menuSeconds=1`, rozpoczęta aktualizacja MAIN/SPIFFS/VoxOneBT trwa dłużej niż timer → ekran postępu nie wraca do PLAYER, przedstawia faktyczny stan operacji przez upload/zapis/finalizację i przechodzi do właściwego wyniku dopiero po zakończeniu.
  - **T-UI-020-L:** `menuSeconds=1`, rozpoczęty krytyczny zapis przy przywracaniu konfiguracji trwa dłużej niż timer → ekran postępu pozostaje, zapis nie jest przerwany ani uznany przedwcześnie za udany; po błędzie widoczny jest rzeczywisty stan błędu zgodnie z kontraktem restore.
  - **T-UI-020-M:** aktywna aktualizacja kończy się błędem lub rollbackiem po upływie zwykłego czasu MENU → ekran nie pokazuje fikcyjnego sukcesu ani starego postępu, lecz właściwy stan wyniku/błędu; timeout nie uruchamia POWER, PLAY ani dodatkowego zapisu.
  - **T-UI-020-N:** nieuprawniona próba uploadu lub przywrócenia konfiguracji z otwartego menu nie omija `SECURITY` i nie tworzy pozornej aktywnej operacji; gdy operacja nie została rozpoczęta, zwykła nawigacja nie jest blokowana fikcyjnym ekranem postępu.

#### UI-021 — Wspólny układ ekranów nawigacyjnych (NAV-UI-A)

**Status normy:** ZATWIERDZONE, włącznie z nazwami nagłówków poziomu głównego DLNA i SD. Implementacja i HIL dla tej zmiany są niewykonane. Reguła dotyczy ekranów nawigacyjnych i ekranu głośności; istniejące layouty PLAYER, dostosowanie do rozdzielczości i SSD1322 LIVE v5 pozostają zatwierdzone.

**Wspólna geometria:** u góry mały wyśrodkowany nagłówek, pośrodku duża główna informacja, na dole małe wyśrodkowane informacje pomocnicze oraz opcjonalny wskaźnik po prawej. Na DIN0 128×32, S0 128×64, M0 SSD1322 256×64 i L0 TFT 480×320 dopasować rozmiary i odstępy do rzeczywistej geometrii bez ucinania istotnych danych, nakładania pól ani kolizji z PLAYER. Widok nie zmienia `SourceId`, intencji PLAY/STOP, regulacji audio, zapisanej konfiguracji ani timerów samym rysowaniem lub przesunięciem kursora (`CORE-001`, `UI-017/018`, `CTRL-007/015`). Nie tworzyć nowego renderera, jeśli wystarcza istniejący `UnifiedCarouselRenderer` i istniejące prymitywy ekranów. Nie zmieniać globalnych ustawień scroll ani sekwencji PLAYER.

**Głośność:** nagłówek „Głośność”; duże, aktualne `xx%` pośrodku; aktualny adres IP urządzenia wyśrodkowany na dole. W MUTE i LINE OUT nadal pokazywać rzeczywistą wartość procentową modelu użytkowego, bez zastępowania jej słowem „MUTE” lub „LINE”; jeżeli geometria pozwala, stan MUTE/LINE może być pokazany dodatkowo bez przesłaniania wymaganych pól. Brak uzyskanego adresu IP nie może być zastąpiony fałszywą wartością. Zasady `VOL-001/002/003`, `LINE-001`, MUTE i POWER, w tym brak regulacji użytkowej w LINE OUT, są niezmienione.

**Wybór stacji WEB:** nagłówek „Stacja”; duża nazwa zaznaczonej stacji; na dole `x/y` wyśrodkowane i „GRA” po prawej tylko dla stacji rzeczywiście odtwarzanej. Długą nazwę przewijać istniejącym mechanizmem jak w PLAYER, lecz w tym widoku bez fazy pauzy; konfiguracja scroll i PLAYER pozostają bez zmian. Ponowne zatwierdzenie grającej stacji zamyka wybór i wraca do PLAYER bez restartu, HTTP, resetu buforów lub metadanych (`WEB-020`, P8-A). Ta sama stacja w STOP/CONNECTING/BUFFERING/ERROR/RETRYING także nie uruchamia nowej próby tylko przez ponowne zatwierdzenie; inna stacja stosuje `WEB-002/005`, P7-A i P19-A. Sam wskaźnik „GRA” nie może opierać się jedynie na zgodności indeksu bez potwierdzenia źródła i transportu.

**Bluetooth:** ekran sterowania zachowuje zakres danych, wyglądu i działania M0 jako wzorzec produktu: stan połączenia i transportu, dostępne metadane, informacje pomocnicze oraz istniejące sterowanie. Dopasowanie DIN0, S0 i L0 do geometrii nie usuwa żadnej dostępnej informacji BT i nie zmienia semantyki AVRCP, timera BT ani stanów PLAYER. Obecny kod M0 pokazuje BT w PLAYER, ale nie deklaruje osobnego widoku BT_TRANSPORT dla SSD1322; wymaga to implementacji i porównania na urządzeniu, bez ogłaszania zgodności M0 na podstawie samego kodu.

**Karta SD:** na poziomie głównym nagłówek „KARTA SD”, głębiej wyśrodkowana nazwa bieżącego katalogu. Pośrodku duża nazwa zaznaczonego katalogu lub pliku. Na dole `x/y` pozycji w aktualnym katalogu oraz „GRA” po prawej tylko dla aktualnie odtwarzanego pliku. Bieżący katalog, zaznaczenie i grający plik to odrębne dane; samo przeglądanie lub narysowanie „GRA” nie uruchamia audio. Bez capability SD nie pokazywać tego widoku (`CAP-001`, `SD-001…008`).

**DLNA:** układ jak dla SD: na poziomie głównym nagłówek „DLNA”, po wejściu w katalog mały wyśrodkowany nagłówek z nazwą bieżącego katalogu, pośrodku duża nazwa zaznaczonego katalogu lub pliku, na dole wyśrodkowane `x/y` i „GRA” po prawej wyłącznie dla faktycznie odtwarzanego pliku. Licznik ma odzwierciedlać wiarygodny zakres aktualnego katalogu; przy częściowej liście nie wolno podawać widocznego wycinka jako pełnego `y` bez oznaczenia ograniczenia (`DLNA-025/030/040`). Zachować wybór serwera, przeglądanie, rozróżnienie katalogu od pliku, błędy NAS i tryby odtwarzania (`DLNA-001…042`). Bez capability DLNA nie pokazywać widoku.

**MENU:** stosować styl wyboru stacji i istniejący `UnifiedCarouselRenderer`, zachowując `UI-019`, osobny `menuSeconds` z `UI-020-B`, edycję i potwierdzanie, dwuklik BACK, brak zawijania zwykłych menu (`CTRL-015`) oraz timer ustawiany w WWW. Ekrany operacji krytycznych zachowują P16-A/P17-A; zmiana stylu nie powoduje PLAY lub przełączenia źródła.

**Stan kodu po audycie (bez statusu HIL):** `Display::_volume()` i `system_screen::volumePercent()` zastępują procent przez „MUTE”/„LINE”, a mały OLED 128×32 nie prezentuje IP w tym widoku. Lista WEB korzysta już z `UnifiedCarouselRenderer`, ale ma nagłówek „WEB - STACJE”, scroll z globalną pauzą i w ścieżce przewijanej nie rysuje „GRA”; `ui_input.cpp` wysyła PLAY po zatwierdzeniu stacji bez filtra ponownego wyboru. Menu używa wspólnego renderera. SD/DLNA mają w `ui_menu` dynamiczne pozycje i znacznik `playing`, lecz nagłówki są kategoriami, nie nazwą bieżącego katalogu, licznik opiera się na liczbie pozycji widocznych w menu i nie rozróżnia pełnego wyniku od częściowego. DIN0/S0 mają widok BT_TRANSPORT, L0 TFT też; M0 SSD1322 ma bogaty BT PLAYER, ale brak osobnego BT_TRANSPORT. W każdym profilu wymagane są sprawdzenia czytelności i stanów; sam kod nie zalicza HIL.

**Najmniejszy zakres przyszłej implementacji:** dostosować `src/core/display.cpp`, `src/core/system_screen_model.h`, `src/core/unified_carousel_renderer.cpp/.h`, `src/core/ui_input.cpp`, `src/core/ui_menu.cpp/.h`, `src/core/dlna_menu_controller.cpp`, `src/core/sd_menu_controller.cpp` i właściwe konfiguracje geometrii w `src/displays/conf/` oraz, jeśli potrzebne dla samego widoku nawigacyjnego M0, `src/displays/ssd1322_layout.h`. Dla M0 sprawdzić `src/hardware/hardware_descriptor.cpp` i istniejące widoki BT bez zmiany SSD1322 LIVE v5. Dane o katalogu, pełności listy i rzeczywistym pliku grającym przekazać z istniejących kontrolerów, nie przez nowy renderer; nagłówek główny DLNA ma zatwierdzony tekst „DLNA”.

**Testy akceptacyjne:** do wykonania, w tym HIL na konkretnym profilu i obrazie BIN.

- **T-UI-021-A:** DIN0/S0/M0/L0: na każdym obsługiwanym ekranie nawigacyjnym mały nagłówek jest u góry, duża główna informacja pośrodku, mały licznik/informacja na dole i opcjonalne „GRA” po prawej; brak nakładania pól i regresji PLAYER.
- **T-UI-021-B:** VOL na wszystkich profilach: „Głośność”, aktualne `xx%` i prawdziwy IP są czytelne; MUTE i LINE OUT zachowują procent i swoje zatwierdzone reguły audio; przy braku IP nie ma fikcyjnego adresu.
- **T-UI-021-C:** lista WEB pokazuje „Stacja”, nazwę, `x/y` i „GRA” wyłącznie przy rzeczywiście grającej zaznaczonej stacji, także przy przewijanej nazwie; STOP/ERROR/RETRYING nie pokazują fałszywego „GRA”.
- **T-UI-021-D:** długa nazwa stacji WEB przewija się istniejącym mechanizmem bez fazy pauzy tylko w tym widoku; globalne ustawienia scroll i PLAYER są bez zmian.
- **T-UI-021-E:** ponowne zatwierdzenie tej samej stacji w PLAY/STOP/CONNECTING/BUFFERING/ERROR/RETRYING wraca do PLAYER bez nowego PLAY/HTTP/resetu retry; wybór innej stacji respektuje WEB-002/005, P7-A i P19-A.
- **T-UI-021-F:** porównanie BT DIN0/S0/M0/L0 z danymi i zachowaniem M0 potwierdza pełne dostępne informacje, status i sterowanie; dla M0 osobny widok wymaga odbioru po implementacji, a brak widoku nie jest oznaczony jako PASS.
- **T-UI-021-G:** SD na M0/L0 pokazuje „KARTA SD” na poziomie głównym, mały wyśrodkowany nagłówek z nazwą bieżącego katalogu głębiej, zaznaczony katalog/plik dużą czcionką, poprawne `x/y` wyśrodkowane na dole i „GRA” po prawej wyłącznie dla faktycznie grającego pliku; DIN0/S0 bez SD nie pokazują nieobsługiwanego widoku.
- **T-UI-021-H:** DLNA na obsługiwanych profilach pokazuje nagłówek „DLNA” na poziomie głównym i wyśrodkowaną nazwę bieżącego katalogu na poziomach podrzędnych, zaznaczenie dużą czcionką, wiarygodne `x/y` na dole oraz „GRA” po prawej tylko dla rzeczywiście odtwarzanego pliku; S0 bez DLNA nie wystawia widoku.
- **T-UI-021-I:** częściowa lub zmienna lista DLNA nie jest prezentowana jako kompletne `x/y`; nawigacja, błąd NAS, PLAY/PAUSE/SHUFFLE i wybór katalogu zachowują wcześniejsze reguły bez ukrytego autostartu.
- **T-UI-021-J:** MENU na DIN0/S0/M0/L0 zachowuje renderer, edycję i potwierdzenie, dwuklik BACK, granice bez zawijania oraz niezależny timeout WWW `menuSeconds`; samo przeglądanie nie zmienia źródła, audio ani NVS.
- **T-UI-021-K:** ekran VOL/listy/BT/SD/DLNA/MENU podczas audio nie przerywa PLAYER ani nie zmienia `SourceId`; timeout lub BACK wraca bez nowego PLAY, a aktywna operacja krytyczna nie znika przez timeout MENU.

## 15. Niezależna kontrola spójności dokumentu

**ID i kompletność:** katalog zawiera **216 unikalnych ID wymagań** (208 aktywnych; 8 nieaktywnych: historyczne `CTRL-012/014` i wycofane `AUX-001…006`) i **1606 unikalnych ID testów** (1528 aktywnych, 78 historycznych lub wycofanych). Testy mają 1549 definicji punktowych (w tym 13 scenariuszy oznaczonych jako wycofane po usunięciu AUX, z czego `T-CTRL-012-D` był już historyczny), dziewięć definicji inline (`T-SRC-001-A…C`, `T-SRC-003-A…C`, `T-SRC-004-A…C`) oraz zbiorczy wpis 48 wycofanych ID `T-AUX-001-A…T-AUX-006-H`. Porównanie z zatwierdzonym kandydatem wykazało **0 utraconych ID i 0 powtórzonych definicji**; liczba scenariuszy nie oznacza ich wykonania.

**Weryfikacja treści:** sprawdzono zależności P22-A z `DLNA-005/008/012/014/015/019/021/027`, P23-A z `DLNA-003/012/029/033`, P24-A z `SD-002/003/006/007/008`, a nowego standardu z WEB, BT, VOL, MUTE, LINE, POWER, CORE, `UI-017/019/020-B`, zasadami PLAY/STOP i capability profili. Ręczny wybór utworu w tym samym katalogu DLNA SHUFFLE zachowuje obieg, skuteczny start rozlicza wykorzystanie; błąd pliku wymaga świadomego PLAY od początku; zmiana zawartości SD nie resetuje obiegu i ponowne włożenie karty nie powoduje autoplay. Ekrany nawigacyjne nie zmieniają zachowania PLAYER ani SSD1322 LIVE v5. **0 wykrytych sprzeczności między aktywnymi regułami, 0 powtórzeń ID**. Audyt kodu wskazuje rozbieżności implementacyjne opisane w `UI-021`; sama redakcja dokumentu nie dowodzi wykonania zmian.

**Zadania weryfikacyjne:** pozostaje **56 unikalnych znaczników `Q-*`** i **0 otwartych decyzji właściciela**. Ostatni znacznik produktowy usunięto po zatwierdzeniu nagłówka „DLNA”; P22-A/P23-A/P24-A zamknęły wcześniejsze trzy pytania. `Q-DLNA-ERROR-CLASSIFICATION` i `Q-SD-NAV-EDGES` zachowano tylko dla technicznej klasyfikacji i granic, nie dla polityki PLAY ani losu obiegu. Pozostałe znaczniki dotyczą implementacji, protokołu, wymiarowania, prezentacji lub HIL, a opcje nowej funkcjonalności są poza bieżącym wydaniem.

**Kod i dowód:** osiem grup rozbieżności C04–C07 i C09–C12 pochodzi z wcześniejszego audytu implementacji (sekcja 3); C09 zachowuje rzeczywisty stan śladów W5500/IR w kodzie i jest teraz także sprawdzane względem SCOPE-A. Nie deklaruje się usunięcia W5500, IR ani DSPmini/ADAU1701 z firmware. C01–C03 były błędami opisów lub mapowania dowodów, a C08 jest zamknięte normatywnie; żadna z tych grup nie jest sprzecznością między wymaganiami. UI-019/UI-020-B mają status **IMPLEMENTED / SOFTWARE PASS według raportu implementacji / HIL PENDING**; raport podaje 212/212 native i `verify.ps1: RESULT: PASS`, a D084 w `docs/TODO.md` zachowuje fizyczny HIL. Wiersze testów UI-019/UI-020 w raporcie oznaczają obszary pokrycia i nie dowodzą automatycznie wykonania identycznie nazwanych scenariuszy tego katalogu.

**Wynik końcowego audytu normatywnego: PASS — 0 otwartych decyzji właściciela, 0 wykrytych sprzeczności aktywnych reguł, 0 utraconych ID; zakres bieżącego wydania jest jednoznaczny.** UI-021 ma zatwierdzone nagłówki „DLNA” i „KARTA SD”. Rozbieżności implementacji i odbiór HIL pozostają zadaniami weryfikacyjnymi, bez zmiany normy. Audyt potwierdza warunki kanonizacji w `docs/VOXONE_SPEC.md`.

