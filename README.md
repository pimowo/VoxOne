# VoxOne — GEN2 (gałąź `gen2`)

Nowe, czyste firmware VoxOne dla ESP32-S3. Etap **M2a**: szkielet platformy, start,
panel ST7796S z wzorem testowym orientacji. Brak WWW, API, odtwarzania audio, BT,
konfiguracji i UI — te warstwy powstają w kolejnych etapach (lista prac:
[docs/TODO.md](docs/TODO.md)).

Aplikacja GEN1 (profile DIN0/S0/M0/L0, `src/`, WWW, 125 testów, bramka G1–G7) jest
zamrożona na tagu `gen1-r11c-hw07` i na `main`; na `gen2` nie jest kompilowana ani
przenoszona. Dokumenty w `docs/` poza `TODO.md`, `VOXONE_SPEC.md` i `HIL_LAB.md`
opisują GEN1. `reference/` jest tylko do odczytu.

## Struktura

| Ścieżka | Zawartość |
|---|---|
| `firmware/platform/` | fakty o układzie, pamięci i obrazie, health przy starcie |
| `firmware/board/` | deskryptor płyty (jedyne miejsce z numerami GPIO) i jego walidacja |
| `firmware/drivers/` | sterowniki sprzętu (ST7796S po SPI) |
| `firmware/gfx/` | interfejs wyjścia graficznego, orientacja, font 5×7, tekst |
| `firmware/app/` | `setup()/loop()`, wersja, wzór testowy M2a |
| `third_party/` | upstream ESP32-audioI2S 4.0.1 bez zmian + seria P0–P9 ([rejestr](third_party/UPSTREAM-AUDIO.md)) |
| `partitions/` | tablica partycji 16 MB (OTA app0/app1, NVS, coredump, dane) |
| `test/` | testy hosta ([manifest](test/README.md)) |
| `scripts/` | `build_id.py`, `audio_patchset.py`, narzędzia stanowiska HIL |

## Target

Jedyny env firmware to `voxone-bench`: laboratoryjny DevKit ESP32-S3 N16R8 + ST7796S
480×320 (stanowisko L0). Nie jest profilem produktu i zniknie przed Stable. Produktem
jest **VoxOne**, docelowo **VoxOne-DIN**; deskryptor płyty `voxone` powstanie po
ustaleniu pinmapy PCB.

Toolchain przypięty: pioarduino 55.03.37 (Arduino-ESP32 3.3.7, ESP-IDF 5.5.2, GCC 14.2.0).

```sh
pio run -e voxone-bench                         # obraz; kod projektu z -Wall -Wextra -Werror
pio test -e native                              # testy orientacji i deskryptora
python3 -I -m unittest discover -s test/py -v   # integralność audioI2S 4.0.1 + P0–P9
python3 -I scripts/audio_patchset.py verify
```

Samo powodzenie builda nie jest HIL PASS. Repozytorium jest udostępniane na warunkach
[GPLv3](LICENSE); ESP32-audioI2S zachowuje własną licencję GPLv3
(`third_party/ESP32-audioI2S/LICENSE`).
