# M0 — przygotowanie czystej instalacji, 2026-11-20

Wynik: **READY FOR CLEAN INSTALL — kwalifikacja offline**.
Standardowe M0, SECURITY=production, 1.1.0-dev; nie jest to promocja Stable
ani zgoda na fizyczne wdrożenie. Pełny verify.ps1: **RESULT: PASS, exit 0**.

Aktualny pakiet: `/home/piotrek/voxone-hil/VOXONE-M0-FINAL-BLOCKERS-20261120/`.
FULL M0: 16777216 B, SHA-256
`52d5d760297c1cb6e7f3270c32f3c55e498f564be49ff3d4af49ce1b512817a2`.
`REPORT.txt`, `qualification.json` i `artifact-sha256.json` zawierają wyniki,
komponenty i sumy. Wcześniejsze pakiety CLEAN-PREP/SPIFFS-RESUME zachowano
jako historyczne, niezakwalifikowane kandydaty. Używać wyłącznie nowego SHA.

Ten dokument opisuje wynik oraz procedurę; otwarte zadania są tylko w `docs/TODO.md`.
Procedura dotyczy wyłącznie M0 MAIN, MAC `02:00:00:00:00:05`.
Zastępuje dla tej operacji wcześniejszy plan naprawy obiektów i kolejność
wielu urządzeń z `M0_DIN0_CLEAN_INSTALL.md`. VoxOneBT i inne MAIN są poza zakresem.

Fizyczna instalacja 2026-11-20 została wykonana na podstawie osobnej zgody:
erase/write/verify i pełny readback PASS. Operator potwierdził ekran FIRST BOOT.
STOP na konfiguracji użytkownika: `ready=false`, OTA `app0/undefined`,
reason `configuration`; WWW runtime READY, 7 zasobów verified. Pusta playlista
nie została niezależnie potwierdzona. Raport fizyczny:
`/home/piotrek/voxone-hil/VOXONE-M0-PHYSICAL-HIL-20261120-em96bg6r/REPORT.txt`.
Dalsze punkty procedury poniżej nie zostały wykonane automatycznie.

## READ32 i zakres dowodu

Przed tym etapem standardowe `env:m0` nie definiowało READ32 ani linkera
`--wrap=esp_partition_read`. Implementacja w `m0_storage_io.cpp` była dodatkowo
zamknięta w warunku diagnostyki. Samo skopiowanie flagi nie wystarczało.

Standardowe M0 otrzymało osobny `m0_spiffs_read32.cpp`: ten sam splitter i
warunki zakresu co fizycznie sprawdzony wariant HIL. Każdy odczyt niezaszyfrowanej
partycji DATA/SPIFFS mieści się w jednej granicy 32 B. Dotyczy także wewnętrznych
odczytów nagłówków i indeksów przed zapisem. NVS, aplikacje, inne podtypy,
szyfrowane partycje oraz niepoprawne argumenty zachowują oryginalną obsługę SDK.
Pierwszy błąd przerywa odczyt; nie ma retry ani zmiany kodu błędu.
Diagnostyczne warianty nadal używają swojego wrappera; standardowy nie zawiera
endpointu diagnostycznego, blokad RO ani endpointu naprawy.

Test rzeczywistego standardowego wrappera wykonuje 19200 zakresów, offsety
0..63, długości 1..300, model zawijania adresu w wyrównanym oknie 32 B,
wartowniki, błędy i przypadki przekazywane SDK; ASan/UBSan. Osobny test
sprawdza diagnostyczny backend. Model splitter-a rozszerzono o nieparzysty offset.
Historyczny HIL potwierdza READ32 i WWW, lecz nie fizyczny zapis nowego BIN.

## Ścieżka zapisu i kwalifikacja offline

Arduino File/stdio → VFS esp_spiffs → SPIFFS → esp_partition_write →
esp_flash_write → sterownik Flash → memspi_host_write_data_slicer → page_program.
Standardowe M0 nie dziedziczy eksperymentalnego ograniczenia zapisów do 32 B
ani bramki naprawy. SDK ma limit 64 B i granicę strony 256 B dla programowania
STR; READ32 nie zmienia programowania ani erase/GC. Nie należy przenosić
wyniku testu naprawy ze sztucznym podziałem 32 B na standardowe wywołania 64 B
bez opisania modelu.

Naprawa utrzymuje FINAL=1 do pełnego zapisu nagłówka i odczytu kontrolnego
HAL, a odczyt nazw jest ograniczony do ich pola. Publiczny typ indeksu ma
naturalne wyrównanie SDK; nieparzyste indeksy od offsetu 49 są kopiowane przez
memcpy. Nie zmieniono formatu Flash ani nie dodano paddingu. Asercje builda
sprawdzają układ struktur i IDF 4.4.7. Lokalny VFS M0 zwraca błąd open po
nieudanej aktualizacji mtime i zamyka deskryptor, zachowując pierwotny błąd.

ASan/UBSan: 81 przerwań i 81 błędów zapisu w każdym modelu odczytu PASS,
łącznie z fragmentami 18/41 i remount. Świeży obraz: 68 przerwań na model,
osiem plików WWW zachowane, bez flush po symulowanej awarii. Testy modelują
częściowe programowanie NOR do 32 B; nie twierdzą, że standardowy SDK zawsze
programuje nagłówek w takich fragmentach. Nie dodano WRITE32 ani retry.
Fizyczne programowanie, recovery/GC i stabilność wymagają osobnego HIL.

## Kontrakt obrazu i sprzętu

| Obszar | Offset | Rozmiar / zawartość |
|---|---:|---|
| bootloader | 0x0 | dopasowany ESP32-S3, qio_opi |
| partycje | 0x8000 | 0xC00, zgodne z CSV i MD5 |
| NVS | 0x9000 | 0x5000, całkowicie FF w FULL |
| otadata | 0xE000 | 0x2000, szablon boot_app0 z frameworka |
| app0 | 0x10000 | slot 0x1E0000, standardowe M0 |
| app1 | 0x1F0000 | 0x1E0000, całkowicie FF |
| SPIFFS | 0x3D0000 | 0x30000, manifest integralności + 7 zasobów WWW |
| niewykorzystany Flash | 0x400000 | 0xC00000, całkowicie FF |

FULL ma dokładnie 0x1000000 bajtów i zawiera wszystkie komponenty pod ich
adresami, z FF w pozostałych zakresach. Świeży SPIFFS nie zawiera danych Wi-Fi,
konfiguracji ani odziedziczonych obiektów playlisty. Boot/recovery i FIRST BOOT
mogą następnie tworzyć dane; nie należy wymagać niezmiennego SHA całego SPIFFS
po starcie. Pliki WWW mają pozostawać identyczne.

PlatformIO espressif32 6.12.0, Arduino 2.0.17 / IDF 4.4.7; pamięć qio_opi,
Flash QIO STR 80 MHz, deklarowane 16 MiB; PSRAM OPI/OCT 80 MHz, auto-detekcja.
Nagłówek obrazu jest DIO/80 MHz/16 MiB, zgodnie z kontraktem generatora:
DIO w nagłówku nie przeczy konfiguracji QIO bootloadera. SDK ma domyślną
stałą 4 MB i włączone FLASHSIZE_DETECT; rzeczywistym kontraktem obrazu jest
16 MiB zapisane w nagłówku i manifestach. Nie zmieniono bootloadera, tablicy
ani timingów w celu zamaskowania problemu. HISTORYCZNY preflight:
Flash JEDEC `0x1820c2`, 16 MiB; Secure Boot i szyfrowanie wyłączone.

Oczekiwane PSRAM to 8 MiB. Sama flaga BOARD_HAS_PSRAM ani komunikat builda
nie dowodzą rozmiaru: SDK ma SPIRAM_IGNORE_NOTFOUND. Nowy test startu ma jawnie
potwierdzić wykryte 8 MiB, poprawną inicjalizację i test pamięci. Przyczyna
fizycznej anomalii MSPI nadal nie jest rozstrzygnięta przez READ32.

## Zachowanie dowodów i możliwość odtworzenia

Zweryfikowano 92 pliki historycznego READ32 HIL według jego manifestu SHA;
nie zmieniono dowodów. Zachowano w nowym pakiecie wcześniejsze standardowe
artefakty, diff i hashe źródeł. `/home/piotrek/voxone-hil/VOXONE-M0-CLEAN-PREP-20261120/rollback/`
zawiera fizyczny readback aplikacji
RO SHA `6a0baebd2eae9b33e7a36dcc0b567800d3d04e2bc14b01592e43bf5f3760b71f`
i SPIFFS SHA `1cf380b460cec78955eec174c20b53c7d32e66b1c8f34c50aa5ef574ad3837f3`.
To stan historyczny i tylko część Flash, nie pełna kopia aktualnego urządzenia.

Przed przyszłym erase wymagane są dwa identyczne bieżące dumpy **całych 16 MiB**,
prywatny backup NVS/otadata/obu slotów/nieprzypisanej przestrzeni i niezależna
zweryfikowana kopia. Backup zachować jako raw mimo uszkodzonych obiektów SPIFFS;
nie naprawiać go i nie oznaczać jako healthy restore. Istniejący walidator
recovery może odrzucić jego uszkodzony SPIFFS — przed erase trzeba przygotować
osobny, przypięty SHA plan dokładnego raw restore, bez wyłączania ogólnych bramek.
Nie ustanowiono jeszcze takiego aktualnego pełnego backupu/restore-preflight.

## Procedura instalacji — osobna sesja sprzętowa, STOP przed sprzętem

1. W osobnej sesji sprzętowej powiązać zgodę na sesję z MAC i SHA zakwalifikowanego
   FULL. Używać wyłącznie M0 MAIN by-id
   `usb-Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:05-if00`.
   Sprawdzić właścicieli portu, stabilność USB/zasilania, sposób BOOT/RESET
   i możliwość powrotu z ROM. Zachować Ethernet; nie otwierać pozostałych portów.
2. W ROM ponownie odczytać chip/MAC/JEDEC/security/partycje/OTA. Niezgodność
   to STOP. Wykonać i porównać dwa pełne dumpy; zweryfikować niezależną kopię
   oraz plan raw restore. Zachować logi bez publikacji danych uwierzytelniających.
3. W jednej kontrolowanej sesji wykonać jedno pełne erase 16 MiB i jeden zapis
   zatwierdzonego FULL pod 0x0. Narzędzie/stub musi odpowiadać potwierdzonej
   konfiguracji stanowiska. Bez --force, automatycznych powtórzeń i OTA.
4. Przed startem aplikacji wykonać verify i pełny readback 0..0xFFFFFF.
   Wymagać identyczności wszystkich bajtów oraz SHA FULL, dodatkowo sprawdzić
   komponenty, tablicę, NVS=FF, app1=FF i ogon=FF. Błąd to STOP bez bootu;
   zachować stan po awarii, nie ponawiać zapisu automatycznie.
5. Dopiero po poprawnym readbacku pojedynczy kontrolowany boot z logowaniem.
   Reset Native USB może pozostać w DOWNLOAD; nie kwalifikować tego jako
   błędu firmware ani nie uruchamiać pętli resetów.

## Test akceptacyjny po instalacji

1. **Pierwszy start:** ESP32-S3/M0 1.1.0-dev, app0, poprawny Flash/PSRAM,
   brak panic/WDT/brownout, SPIFFS mounted, manifest integralności i wszystkie
   siedem zasobów WWW verified. Zachować `/api/ready`, bootId, OTA i powody
   ewentualnego not-ready. Przed zapisaniem FIRST BOOT oczekiwany jest stan
   konfiguracji początkowej; nie wymuszać ready=true ani licznika attempts.
   Sprawdzić AP/captive portal, domyślne wybory M0, brak starego SSID i ustawień.
2. **FIRST BOOT:** przez produkcyjny formularz zapisać kontrolne Wi-Fi i
   obsługiwany sprzęt M0. Zachować wynik transakcji i brak błędów storage;
   sprawdzić gotowość po zakończeniu i po wymaganym przez UI restarcie.
   Nie przesyłać danych do diagnostycznego endpointu naprawy.
3. **Konfiguracja:** zapisać rozpoznawalną nazwę HA i motyw przez standardowy
   panel; dla REST `202` odpytać `/api/config/operation` do `saved`, odczytać
   wartość ponownie. Dla innych ścieżek użyć ich rzeczywistego potwierdzenia.
   Sam HTTP 200/202 nie oznacza trwałości. Sprawdzić Config v7 i hardware v1.
4. **Playlista:** potwierdzić poprawną pustą CSV/index, dodać dwie kontrolne
   stacje, odczytać listę i kolejność, zmienić nazwę jednej i usunąć drugą.
   Potwierdzić liczbę, URL, rewizję i indeks; brak EIO, INDEX_REF, NO_SPACE
   oraz nierozstrzygniętych tmp/backup. Następnie ponownie zapisać dwie stacje
   jako zestaw kontrolny do testu trwałości.
5. **WWW:** ponownie zweryfikować manifest integralności i SHA zasobów wobec
   pakietu. Osobno otworzyć panel i manifest PWA w przeglądarce; to różne
   manifesty. Brak uszkodzonych zasobów po zapisach konfiguracji/playlisty.
6. **Trwałość:** kontrolowany restart, potem zimny start po zakończonych
   zapisach. Nowe bootId, zachowane Wi-Fi/nazwa/motyw/sprzęt/obie stacje,
   poprawny indeks, WWW READY i `/api/ready` bez powodów błędu. Brak pętli
   FIRST BOOT i nieoczekiwanych zapisów naprawczych.
7. **Niezależny readback:** po testach odczytać w ROM cały Flash, rozpakować
   SPIFFS pinned biblioteką, zweryfikować treści CSV/index/WWW i odczytać
   rekordy NVS prywatnie. Cały obraz nie będzie identyczny z instalacyjnym
   FULL — dozwolone zmiany NVS/otadata/SPIFFS muszą odpowiadać testom;
   bootloader, partycje i kod aplikacji mają być zgodne z pakietem.
   Zachować logi, SHA i wynik powrotu do normalnego startu.

Nie wykonywać fizycznych zaników zasilania podczas zapisu w tej sesji.
Kwalifikacja takich awarii wymaga osobnego planu HIL; wynik hosta nie
zastępuje fizycznego testu programowania.
Przy awarii zachować nowy dump, a dopiero potem, w zatwierdzonej sesji restore,
odtworzyć pełne 16 MiB sprzed erase i porównać readback przed bootem.
Rollback samej aplikacji nie odtwarza usuniętych NVS ani danych SPIFFS.
Odtworzony stan historyczny może nadal mieć READY=false — to nie naprawa.
