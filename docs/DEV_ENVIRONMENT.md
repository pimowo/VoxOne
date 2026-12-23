# Środowisko DEV i stanowiska fizyczne

| Profil | MCU MAIN i USB | VoxOneBT i USB | Dodatkowe interfejsy | Stanowisko |
|---|---|---|---|---|
| DIN0 | ESP32-S3 Zero, 1 USB | Wemos D1 mini ESP32, 1 USB | testowe 3 SW i SSD1306 128×32 | fizycznie bez domyślnego sterowania i ekranu; cel firmware `display=none`, `input=none`; obecny kod: runtime default `none/none`, kompilowana tożsamość testowa SSD1306 128×32 |
| S0 | ESP32-S3 Zero, 1 USB | Wemos D1 mini ESP32, 1 USB | enkoder, SSD1306 128×64 | kwalifikacja fizyczna otwarta |
| M0 | ESP32-S3 DevKit N16R8, 2 USB | Wemos D1 mini ESP32, 1 USB | dodatkowy USB/UART, enkoder, SSD1322 256×64 | częściowy fizyczny HIL SSD1322 PASS |
| L0 | ESP32-S3 DevKit N16R8, 2 USB | Wemos D1 mini ESP32, 1 USB | enkoder, ST7796S 480×320 | częściowy HIL, pełna kwalifikacja otwarta |

DEV-VM: `192.0.2.10`; Raspberry `voxone-bridge`: `192.0.2.17`.
To adresy stanowiska, nie gwarancja bieżącej dostępności. Zasoby repo
znajdują się pod `/data/voxone/projects/VoxOne`; przed pracą sprawdź
`pwd`, Git status i [TODO.md](TODO.md).

Codex może zmieniać kod tylko w ramach zlecenia. Claude i inni audytorzy
pracują READ-ONLY. Dostęp SSH lub USB nie jest zgodą na otwarcie portu,
reset, erase, flash, zmianę systemu ani operacje na innym profilu.
Identyfikuj port przez `/dev/serial/by-id/`, sysfs i aktualne mapowanie;
`ttyACM*`/`ttyUSB*` nie są stałą tożsamością. Historyczny rejestr i jego
ograniczenia: [DEV_USB_PORTS.md](DEV_USB_PORTS.md).

Przed autoryzowanym zapisem wymagaj właściwego profilu i obrazu, świeżej
weryfikacji SHA/partycji, backupu obejmującego dane zagrożone operacją,
procedury powrotu, preflight i readback. Pełny erase lub zapis NVS/SPIFFS
nie wynika z samej zgody na flash aplikacji. Procedury i granice:
[FULL_IMAGE.md](FULL_IMAGE.md), [ROM_FLASH_RECOVERY.md](ROM_FLASH_RECOVERY.md)
oraz [SPIFFS_USB_RECOVERY.md](SPIFFS_USB_RECOVERY.md). Nie przenoś backupów,
tokenów ani haseł do raportów lub usług zewnętrznych.
