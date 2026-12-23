# M0 / DIN0 / VoxOneBT — kontrolowana czysta instalacja

Ten dokument przygotowuje późniejszą sesję fizyczną. Samo wykonanie kroków
offline nie zezwala na otwarcie portu, reset, erase, flash ani OTA.

## Bramka GPIO

Bieżące mapy MAIN potwierdzone w źródłach (nie pomiarem przewodów) są następujące:

| Profil | I2S OUT BCLK/WS/DOUT | input A/B/KEY | pozostałe zajęte GPIO |
|---|---|---|---|
| M0 | `5/6/4` | `41/40/39` | I2C `8/7`, display SPI `12/11/13`, DC/CS `9/10`, SD CS `18`, IR `38`, POWER `42` |
| DIN0 | `5/4/6` | `9/8/7` | I2C `1/2`, POWER `3` |

Źródła: `profiles/bases/devkit.h`, `profiles/bases/zero.h`, `profiles/m0.h`,
`profiles/din0.h`, `src/hardware/hardware_descriptor.cpp`. Są to rezerwacje
profilu, także dla opcjonalnych SD/IR — nie deklaracja podłączonych urządzeń.

| Klasa pinów | M0 | DIN0 |
|---|---|---|
| Zajęte bez BT / zarezerwowane przez profil | `4–13,18,38–42` | `1–9` |
| Zatwierdzone GPIO BT, bez kolizji z powyższymi | `15,16,1,2,17` | `44,43,11,12,13` |
| Niezajęte w mapie, niezakwalifikowane fizycznie (przykłady) | `14,21` | `10,14–18,21` |
| Native USB D−/D+ — nie używać do BT | `19/20` | `19/20` |
| Konfliktowe historyczne BT | RX I2S `41/40/39` = enkoder | RX I2S `4/5/6` = DAC; UART `7/8` = enkoder |
| Nie kwalifikujemy do propozycji | USB, linie Flash/PSRAM, boot/strapping, UART diagnostyczny, LED płytki, inne GPIO bez identyfikacji rewizji | tak samo; wymagany schemat konkretnego Zero N4R2 |

Nie jest to pełna lista fizycznie wyprowadzonych GPIO układu: ich dostępność
na złączach i dodatkowe połączenia płytki są **niepotwierdzone**. Nie wolno
uznać braku przypisania w nagłówku za wolny pin na stanowisku.

### Zatwierdzona mapa programowa — nadal wymaga kontroli przewodów

| Sygnał MAIN | M0 — jak L0 | DIN0 — jak S0 | drugi koniec VoxOneBT |
|---|---:|---:|---|
| UART RX | 15 | 44 | TX GPIO17 |
| UART TX | 16 | 43 | RX GPIO16 |
| I2S RX BCLK | 1 | 11 | BCLK GPIO18 |
| I2S RX WS | 2 | 12 | WS GPIO19 |
| I2S RX DIN | 17 | 13 | DOUT GPIO23 |

Numer GPIO należy czytać razem z nazwą MCU — np. MAIN GPIO16 i BT GPIO16
nie są tą samą linią wewnętrzną. Wariant używa osobnego UART1 oraz I2S1 RX
MAIN i nie zmienia istniejącego I2S OUT. Operator zatwierdził tę mapę do
implementacji 2026-11-18; bazy DevKit/Zero i L0/S0 pozostają bez zmian.
DIN0 przejmuje GPIO43/44 UART0 na UART1 BT: aplikacja używa wyłącznie
Native USB CDC (`ARDUINO_USB_CDC_ON_BOOT=1`), a profil blokuje kompilację
Arduino bez tej flagi. Nie dowodzi to wyciszenia komunikatów ROM na UART0
podczas startu; ich wpływ na podłączony moduł trzeba ocenić w HIL.
M0 zachowuje dotychczasową diagnostykę. Mapa musi być sprawdzona z ustawieniami
runtime, pomiarem baterii, AMP_ENABLE/MUTE i każdą dodatkową płytką.
Połączenie UART: 921600, 8N1, TX↔RX, wspólna masa, poziomy 3,3 V. BT pozostaje
master I2S TX, MAIN slave RX: Philips, signed 16-bit stereo; zmiana częstotliwości
musi zgadzać się z `SAMPLE_RATE` protokołu. Źródło: VoxOneBT `include/Pins.h`,
`include/AppConfig.h`, `src/audio`, `src/protocol/UartProtocol.cpp`, FW 0.6.7-dev / PROTO 2.

Historyczne M0 I2S RX `41/40/39` oraz DIN0 I2S RX `4/5/6` i UART
`7/8` kolidują z aktywnymi peryferiami. W repozytorium, archiwum HIL i na
bridge nie ma schematu ani pomiaru ciągłości potwierdzającego alternatywne
przewody stanowisk. Zgoda na mapę programową pozwala przygotować kandydatów
`VOXONE_HAS_BT=1`, ale **nie znosi blokady instalacji fizycznej**.

Przed flashowaniem operator musi dostarczyć dla każdego stanowiska osobno
potwierdzenie okablowania (albo jednoznaczny dowód HIL tej samej mapy):

1. zdjęcie lub schemat obu końców każdego przewodu;
2. pomiar ciągłości MAIN GPIO ↔ VoxOneBT UART TX17/RX16 oraz I2S
   BCLK18/WS19/DOUT23 przy wyłączonym zasilaniu;
3. potwierdzenie braku połączenia z liniami DAC, display, SD, enkodera,
   I2C, IR i POWER;
4. wynik kontroli elektrycznej poziomów 3,3 V, wspólnej masy i braku
   back-power.

Profilowe `BT_UART_*`, `BT_I2S_*`, `VOXONE_HAS_BT=1` i deskryptory są
przygotowane na podstawie decyzji operatora. Testy sprawdzają dokładne mapy,
unikalność i kolizje wszystkich pięciu linii BT z aktywnymi peryferiami.
Historyczne obrazy MAIN z RESUME nie mają BT; nie stają się obrazami BT-ready
przez zmianę dokumentacji ani przepięcie przewodów. Nowe buildy/manifesty/SHA
muszą być kwalifikowane osobno. Do czasu fizycznego potwierdzenia i backupu
żaden z nich nie jest dopuszczony do instalacji ani oznaczony Stable.

## Obrazy i role recovery

`scripts/rom_flash_recovery.py` rozdziela cztery urządzenia następująco:

| Urządzenie | profil narzędzia | chip / Flash | dozwolona rola prywatnego rejestru |
|---|---|---|---|
| M0 MAIN | `M0` | ESP32-S3 / 16 MiB | `M0_NATIVE` |
| M0 VoxOneBT | `M0_BT` | ESP32 / 4 MiB | `M0_BT` |
| DIN0 MAIN | `DIN0` | ESP32-S3 / 4 MiB | `DIN0_NATIVE` |
| DIN0 VoxOneBT | `DIN0_BT` | ESP32 / 4 MiB | `DIN0_BT` |

Profile MAIN wymagają tablicy `partitions_voxone.csv` i tokenu właściwego
profilu w każdym bootowalnym slocie. Profile BT wymagają klasycznego
bootloadera ESP32 od `0x1000`, standardowej tablicy 4 MiB projektu
VoxOneBT oraz dokładnie jednego poprawnego manifestu produktu w każdym
bootowalnym slocie. Role M0_BT i DIN0_BT są rozdzielone mimo identycznego
obrazu, aby backup i plan restore nie mogły zostać przypisane do niewłaściwego
stanowiska.

M0 deklaruje 16 MiB Flash i 8 MiB PSRAM OPI; DIN0 4 MiB Flash i 2 MiB PSRAM
QSPI. Tablica MAIN nadal mieści się w pierwszych 4 MiB: app0/app1 mają po
`0x1e0000` bajtów, SPIFFS `0x30000`. Zachowany kandydat DIN0 z RESUME ma
1 596 912 B aplikacji i 369 168 B zapasu w slocie. To nie pomiar wolnego heap
ani PSRAM runtime. Buildy etapu BT-GPIO z 2026-11-18 miały odpowiednio:
M0 BIN 1 630 432 B / zapas 335 648 B oraz DIN0 BIN 1 620 240 B / zapas
345 840 B. Statyczna RAM: M0 119 640 B, DIN0 117 512 B z 327 680 B;
rzeczywisty heap, DMA i PSRAM pod obciążeniem wymagają HIL.
Po korekcie I2C w final software preflight M0 zachowuje te rozmiary;
DIN0 BIN ma 1 620 224 B / zapas 345 856 B, RAM nadal 117 512 B.
Pełny verify zakończył się `RESULT: PASS`. Nowe obrazy i ich SHA-256:
`/data/voxone/voxone-hil/VOXONE-M0-DIN0-FINAL-SW-20261118-yVeIPi/`.
Stare obrazy BT-GPIO zachowano; nie zastępować nimi nowych kandydatów I2C.
M0: SSD1322/SPI, PCM5102A i warianty MAX98357/NONE,
EC11/Buttons3, flagi SD/IR; DIN0: SSD1306/I2C, PCM5102A, EC11/Buttons3,
bez SD/IR. Nowe profile obu MAIN włączają BT UART/PROTO 2 i I2S RX.
DIN0 udostępnia ekran transportu BT; M0 SSD1322 nie ma takiego renderera,
więc `supportsBtTransportUi=false` (nie wyłącza UART ani audio RX).
Aktualizacja modułu BT przez MAIN pozostaje wyłączona w obu profilach
(`VOXONE_BT_FW_UPDATE_ENABLED=0`). Clean-install użyje domyślnego BT enabled;
nie dodano migracji wymuszającej BT w zachowanej konfiguracji starego urządzenia.
Deklaracja capability nie zastępuje działającego
sterownika ani testu fizycznie podłączonego peryferium.

### Kontrakt I2C po final software preflight

Wszystkie cztery deskryptory korzystają z `I2CFREQ_HZ=400000UL` swoich
baz MCU. Usunięto dwa błędne literały 4 MHz M0/DIN0 oraz obniżono dwa
nieaktywne fallbacki legacy SSD1306/SH1106 do 400 kHz. Bazy, piny i ścieżki
L0/S0 nie zostały zmienione. To wspólna konfiguracja programowa, nie
deklaracja zmierzonego zegara ani kwalifikacja dowolnego modułu.

`initHardwareI2c()` przekazuje częstotliwość deskryptora do `TwoWire.begin`.
Runtime OLED używa jej przy inicjalizacji magistrali oraz konstrukcji
SSD1306 (128x32/128x64). SH1106 i CH1116G mają już 400 kHz, SSD1309 korzysta
z kompatybilnego backendu Adafruit SSD1305/GrayOLED (domyślnie 400 kHz).
Biblioteki Adafruit mogą przywracać 100 kHz po transakcji — 400 kHz nie
oznacza wymuszenia stałego zegara we wszystkich momentach pracy. RTC używa
tej samej magistrali, ale M0/DIN0 deklarują `RtcKind::None`. M0 SSD1322/SPI
nie wykonuje transferów I2C wyświetlacza.

Config v7 i rekord hardware v1/10 B zachowują format oraz identyfikatory
wyświetlaczy; zapisują wybór display/input/audio, nie GPIO ani timing I2C.
DIN0 ma runtime SSD1306/SSD1309/SH1106/CH1116G, M0 kompiluje SSD1322:
deklaracja wsparcia innego panelu w capabilities nie oznacza, że jego
renderer jest dostępny w tym BIN. Warstwa wyboru zachowuje fallback do
skompilowanego backendu. SourceManager nadal korzysta z capabilities;
zmiana I2C nie zmienia źródeł ani protokołu BT.

Przed czyszczeniem wymagana jest identyfikacja rzeczywistego modułu I2C,
adresu i pull-upów/poziomów; po instalacji pomiar timingów i HIL OLED pod
obciążeniem. Otwarte prace sprzętowe pozostają w `docs/TODO.md`.

### Warunki fizycznego dopuszczenia do czyszczenia — osobna bramka

Poniższe warunki są kryteriami wykonania tej procedury, nie nową roadmapą.
Każde urządzenie musi mieć własny komplet dowodów; historyczny PASS lub
zatwierdzenie mapy programowej nie zastępują aktualnego preflightu.

1. Potwierdzone obie końcówki pięciu przewodów BT z tabeli powyżej,
   wspólna masa, 3,3 V, brak back-power i kolizji z całym osprzętem;
   dla DIN0 Native USB CDC i ocena komunikatów ROM na GPIO43/44.
2. Znana rewizja płytki, Flash/PSRAM oraz wyświetlacz i jego magistrala.
   Bezpieczne BOOT/EN/DTR/RTS muszą być udokumentowane; brak zdalnego
   wejścia ROM oznacza konieczność obecności operatora, nie prób resetu.
3. Aktualna mapa 10 unikalnych USB by-id, brak właścicieli portów i
   kolidujących testów RC2; stabilne zasilanie/USB bez throttlingu i resetów.
4. Niezależnie potwierdzone MAC obu BT oraz chip/MAC/Flash/security każdego
   urządzenia. Nazwa mostka USB nie jest tożsamością układu ESP32.
5. Dwa zgodne pełne odczyty Flash, inspekcja NVS/partycji/OTA, prywatny
   zweryfikowany backup OMV przez przypięte SSH oraz plan restore.
   Konta, klucze, nośnik i niezależność OMV muszą być rzeczywiste, nie mock.
6. Osobna sesja instalacyjna z planem czyszczenia i dokładnym SHA kandydata;
   adapter restore odtwarza backup, nie jest narzędziem clean-install.
   Kolejność M0 MAIN → M0 BT → DIN0 MAIN → DIN0 BT, bez równoległych zapisów.

Po instalacji wymagane READY/OTA, UART PROTO 2, STOP/reconnect, RADIO/WWW,
I2S/PCM, heap/DMA/PSRAM, USB/WDT oraz odsłuch lub niezależny pomiar audio.
Brak fizycznego potwierdzenia audio oznacza PARTIAL, nie Stable.

Rejestr dla tej sesji musi być osobnym prywatnym plikiem. Nie modyfikować
kanonicznych ról L0/S0. Dane z wcześniejszego preflightu, **bez nowego
potwierdzenia ROM**:

| Rola | `/dev/serial/by-id/` + basename | MAC do niezależnego potwierdzenia |
|---|---|---|
| M0_NATIVE | `usb-Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:05-if00` | `02:00:00:00:00:05` |
| M0_BT | `usb-1a86_USB_Single_Serial_5B00000003-if00` | nieustalony |
| DIN0_NATIVE | `usb-Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:03-if00` | `02:00:00:00:00:03` |
| DIN0_BT | `usb-1a86_USB_Single_Serial_5B00000001-if00` | nieustalony |

Serial mostka USB nie jest MAC ESP32. `5B00000004` to pomocniczy UART M0,
nie zamiennik M0_NATIVE. Piny BOOT/EN i wpływ DTR/RTS nadal wymagają
kwalifikacji; narzędzie nie implementuje niepotwierdzonych sekwencji resetu.

Status implementacji po kontynuacji RESUME: adapter BT obsługuje IDENTIFY,
pełny BACKUP, VERIFY, restore-preflight, zapis jednorazowy i osobny
`postcheck-bt`. Testy używają plików syntetycznych oraz symulowanych odpowiedzi,
bez otwierania portów. Nie wolno uznać ich za kwalifikację fizyczną restore.
IDENTIFY sprawdza rodzinę, MAC, 4 MiB i dwa publiczne słowa eFuse BLOCK0
`0x3ff5a000/0x3ff5a018` przez `read_mem`. Odrzuca secure boot, każdy niezerowy
licznik szyfrowania, read protection i ograniczenia download; nie odczytuje
bloków kluczy. Maski pochodzą z przypiętego esptool 4.11 (`targets/esp32.py`,
`espefuse/efuse_defs/esp32.yaml`). Chroniony ESP32 wymaga osobnej procedury.

BT dopuszcza terminalne `VALID`, CRC-valid `UNDEFINED` albo całkowicie
wymazane otadata z poprawnym app0. Dopuszcza też dokładny hash-pinned szablon
Arduino `boot_app0.bin` (seq=1/0, UNDEFINED, poprawny app0/pusty app1), bez
deklarowania rollbacku; szczegóły w dokumencie ROM recovery.
Odrzuca NEW/PENDING_VERIFY/INVALID/ABORTED,
nieznane stany, uszkodzone CRC i częściowo zapisane sektory. SPIFFS BT może
być całkowicie puste (projekt go nie formatuje); zaprogramowany obszar musi
przejść walidację. Polityka MAIN pozostaje bez zmian: terminalne VALID.

POSTCHECK BT nie używa `/api/ready`. Sprawdza prywatny, powiązany z wynikiem
restore zapis UART2: pojedyncze READY, co najmniej dwa pełne STATUS i DIAG,
wersję z obrazu, PROTO 2, capabilities, OTA, brak WDT/brownout i monotoniczny
uptime przez minimum 60 s. To offline analiza dowodów, nie logger portu.
UART0 USB diagnostycznego nie wolno mylić z UART2 protokołu TX17/RX16.
PROTO 2 nie podaje MAC ani aktywnego slotu: wymagane jest jawne poświadczenie
operatora o połączeniu UART2 z właściwym BT. Wynik pozostaje PARTIAL,
`physicalRestoreQualified=false`, bez twierdzenia o odsłuchu/PCM ani
niezależnym potwierdzeniu slotu. Format capture opisuje dokument ROM recovery.
Lista dalszych prac pozostaje w `docs/TODO.md`.

Prywatny rejestr JSON musi znajdować się poza repozytorium, mieć tryb `0600`
i zawierać wyłącznie pełne `/dev/serial/by-id/`, VID, PID, serial oraz
`identityConfidence: CONFIRMED`. MAC jest dodatkowo wiązany przez polecenie
IDENTIFY. Numerów `ttyACM*` nie wolno zapisywać jako tożsamości.

## Backup i restore

Docelowa procedura każdego urządzenia jest sekwencyjna. Poniższe komendy
fizyczne wymagają osobnej sesji i potwierdzonego wejścia w ROM:

1. ręczne, potwierdzone wprowadzenie do ROM Download Mode;
2. `identify` z profilem, rolą i oczekiwanym MAC;
3. pierwszy pełny `backup`; MAIN wymaga prywatnych fingerprintów `vxcf`,
   `hardware` i `stations`, BT zabezpiecza konfigurację przez pełny raw Flash;
4. drugi niezależny odczyt przez `verify`, porównanie wszystkich bajtów,
   ponowna inspekcja bootloadera, tablicy, NVS, otadata, aplikacji i SPIFFS;
5. kopia na niezależnym failure domain i weryfikacja SHA-256;
6. osobny `restore-preflight`; zapis nadal ma `writeAuthorized=false`;
7. dopiero po osobnej zgodzie związanej z profilem, MAC, SHA obrazu i planem:
   pojedynczy `restore`, `verify_flash` i pełny readback.

Narzędzie używa `--before no_reset`, `--after no_reset`, `--no-stub` i
hash-pinned wrappera ograniczającego zapis do jednej próby. Nie wykonuje
automatycznego `erase_flash`; pełny zapis nadpisuje sektory objęte dokładnym
obrazem backupu. Utrata połączenia po rozpoczęciu zapisu daje
`FLASH_STATE_UNKNOWN` i nigdy nie powoduje automatycznego retry.

## Transfer bridge → Proxmox → OMV

Surowe backupy zawierają NVS i dane uwierzytelniające. Wszystkie katalogi
mają mieć `0700`, pliki `0600`, a transport wyłącznie SSH z weryfikacją klucza
hosta. Nazwy hostów, ścieżki i failure domains muszą zostać podane przez
operatora; nie wolno ich zgadywać.

Implementacja: `scripts/recovery_ssh.py` i `scripts/recovery_ssh_remote.py`,
integrowana przez `verify --offsite-ssh-config /prywatny/ssh.json` zamiast
`--offsite-output`. Proxmox jest jump hostem SSH, nie magazynem pośrednim:
raw dane płyną bridge → tunel Proxmox → OMV i nie zostają na Proxmox.
Nie potrzeba NFS/SSHFS na Raspberry, agent forwarding ani instalacji
odbiorcy na OMV (stdlib Python 3 przez izolowane `python3 -I -c`).

1. Operator wskazuje konta, uprzednio zweryfikowane klucze obu hostów,
   klucz klienta i prywatny istniejący katalog OMV. Pliki konfiguracyjne,
   key i known_hosts: `0600`; katalogi: `0700`. Klucze prywatne nie trafiają
   do bundle ani raportu; konfiguracja zawiera tylko ścieżkę i hash.
2. `offsite-probe` odczytuje przez SSH tożsamość filesystemu/nośnika.
   Operator porównuje ją z fizycznym OMV, wpisuje `expectedStorage` i
   przygotowuje atestację niezależności. Probe nie dowodzi niezależności.
3. VERIFY porównuje dwa odczyty, tworzy nowy katalog OMV (exclusive), przesyła
   każdą pozycję, fsync i ponownie przelicza zdalne SHA-256. Odbiorca odrzuca
   symlinki, hardlinki, złe prawa, zmiany mountu i nadpisanie pliku.
4. Manifest wiąże lokalną konfigurację transportu, hash odbiorcy, inventory
   i obie tożsamości storage. Każde `validate_verified_backup`, także
   restore-preflight/restore, ponownie sprawdza pliki i manifest na OMV.
   Niedostępne SSH nie jest zastępowane historycznym receipt: wynik BLOCKED.
5. Zerwane połączenie nie jest automatycznie ponawiane; częściowy bundle
   zostaje do analizy. Nie edytować istniejących manifestów ani kasować
   częściowych odczytów. Nowa sesja wymaga nowych ścieżek.

Adapter kwalifikuje obecnie bezpośredni dysk OMV z ext4/XFS, UUID oraz
WWN/serial. RAID, LVM/device-mapper, ZFS, btrfs, mounty sieciowe i brak
stabilnej tożsamości blokują ten adapter; nie są „udawane” atestacją.
Dotychczasowy wariant lokalnego/montowanego offsite i jego manifesty MAIN
pozostają obsługiwane bez migracji. W tej sesji nie ustalono ani nie użyto
kont/kluczy/katalogu OMV; transport został przetestowany bez sieci.

## Kolejność późniejszego HIL

Kolejność pozostaje: M0 MAIN, M0 VoxOneBT, DIN0 MAIN, DIN0 VoxOneBT. Do
następnego urządzenia wolno przejść dopiero po zgodnym readbacku i poprawnym
boot/READY poprzedniego. MAIN↔BT wymaga PROTO 2, UART 921600 8N1, I2S PCM,
CONNECT/DISCONNECT/STOP/reconnect i niezależnego potwierdzenia audio. Brak
fizycznego odsłuchu lub niezależnego PCM daje najwyżej PARTIAL. DIN0 musi
dodatkowo potwierdzić 4 MiB Flash, 2 MiB PSRAM i zapas pamięci w runtime.
