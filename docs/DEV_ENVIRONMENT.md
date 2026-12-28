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

## Toolchain firmware (izolowany katalog PlatformIO)

Firmware VoxOne buduje się wyłącznie z osobnym katalogiem core PlatformIO; globalny
`~/.platformio` na DEV-VM należy do innego projektu (inne wersje platformy) i nie wolno go
zmieniać:

```sh
export PLATFORMIO_CORE_DIR=/data/voxone/.pio-core
python3 -I scripts/pio_env_check.py      # OK = wersje i pliki jak niżej
pio run -e voxone-bench
python3 -I scripts/gen2_tests.py --json /tmp/gate.json --log-dir /tmp/gate   # bramka hosta
```

| Składnik | Wersja (pin) |
|---|---|
| platforma | pioarduino `espressif32` 55.03.37 (URL wydania w `platformio.ini`) |
| framework | Arduino-ESP32 3.3.7 (`framework-arduinoespressif32`) |
| biblioteki prekompilowane | `framework-arduinoespressif32-libs` 5.5.0+sha.87912cd291 (`esp32-core-3.3.7-libs`, ESP-IDF release/v5.5 87912cd291) |
| toolchain | `toolchain-xtensa-esp-elf` 14.2.0+20251107 (GCC 14.2.0) |
| esptool / SCons | `tool-esptoolpy` 5.1.2 / `tool-scons` 4.41101.0 |

Odtworzenie na czystej maszynie: ustawić `PLATFORMIO_CORE_DIR` na pusty katalog i uruchomić
`pio run -e voxone-bench`; PlatformIO pobiera platformę z URL przypiętego w `platformio.ini`,
a ona swoje pakiety i toolchain (`tools/` → `packages/`) w wersjach z tabeli. Potem
`scripts/pio_env_check.py` musi dać `OK`: sprawdza wersje i SHA-256 `liblwip.a` oraz
`sdkconfig.h` wariantu `qio_opi` (lwIP: 16 gniazd, 16 aktywnych TCP). Nie używać
`custom_sdkconfig` w tym katalogu: pioarduino przebudowuje wtedy biblioteki w miejscu
(i zapisuje `sdkconfig.<env>` w projekcie). Warianty eksperymentalne (np. inna konfiguracja
lwIP) — tylko we własnym katalogu core i kopii projektu, nigdy w `/data/voxone/.pio-core`.

Wariant lwIP 24 gniazd / 24 aktywnych TCP (VOX-GEN2-18, eksperyment odrzucony, nie wchodzi do
obrazów): `liblwip.a` przebudowany z ESP-IDF `87912cd291` (release/v5.5) i esp-lwip `fd432e4ee2`
tym samym toolchainem, flagami bibliotek i kolejnością obiektów; metodę potwierdza przebudowa
16/16 identyczna z wysłaną (rozmiary 93/93, deasemblaż 91/91). Wymiana `liblwip.a` i
`qio_opi/include/sdkconfig.h` w kopii katalogu core. Skrypt, nagłówki, SHA-256 i README:
pakiet HIL `VOXONE-GEN2-18-NETSTALL2-LWIP24-20261227T121432Z`, katalog `build/lwip24/`.

Przed autoryzowanym zapisem wymagaj właściwego profilu i obrazu, świeżej
weryfikacji SHA/partycji, backupu obejmującego dane zagrożone operacją,
procedury powrotu, preflight i readback. Pełny erase lub zapis NVS/SPIFFS
nie wynika z samej zgody na flash aplikacji. Procedury i granice:
[FULL_IMAGE.md](FULL_IMAGE.md), [ROM_FLASH_RECOVERY.md](ROM_FLASH_RECOVERY.md)
oraz [SPIFFS_USB_RECOVERY.md](SPIFFS_USB_RECOVERY.md). Nie przenoś backupów,
tokenów ani haseł do raportów lub usług zewnętrznych.
