# VoxOne — GEN2 (gałąź `gen2`)

Nowe, czyste firmware VoxOne dla ESP32-S3. Stan **M2b**: szkielet platformy, start, panel
ST7796S z wzorem testowym orientacji, partycja danych LittleFS, wersjonowana konfiguracja
sprzętu, jeden katalog możliwości oraz API v2 i strona „Sprzęt” (tylko odczyt) — opis w
[docs/GEN2_API.md](docs/GEN2_API.md). Brak odtwarzania audio, wejść, menu, BT i zapisu przez
sieć — te warstwy powstają w kolejnych etapach (lista prac: [docs/TODO.md](docs/TODO.md)).

Aplikacja GEN1 (profile DIN0/S0/M0/L0, `src/`, WWW, 125 testów, bramka G1–G7) jest
zamrożona na tagu `gen1-r11c-hw07` i na `main`; na `gen2` nie jest kompilowana ani
przenoszona. Dokumenty w `docs/` poza `TODO.md`, `VOXONE_SPEC.md` i `HIL_LAB.md`
opisują GEN1 (wyjątek: `GEN2_API.md`). `reference/` jest tylko do odczytu.

## Struktura

| Ścieżka | Zawartość |
|---|---|
| `firmware/platform/` | fakty o układzie, pamięci i obrazie, health przy starcie |
| `firmware/board/` | deskryptor płyty (jedyne miejsce z numerami GPIO) i jego walidacja |
| `firmware/drivers/` | sterowniki sprzętu (ST7796S po SPI) |
| `firmware/gfx/` | interfejs wyjścia graficznego, orientacja, font 5×7, tekst |
| `firmware/config/` | katalog możliwości, logika dostępności, model i plik konfiguracji, magazyn ustawień |
| `firmware/storage/` | partycja danych LittleFS i dostęp do plików |
| `firmware/api/` | router API v2 (tylko odczyt), JSON, zasoby WWW |
| `firmware/net/` | Wi-Fi STA stanowiska (bez NVS), provisioning z konsoli USB do RAM (tylko `voxone-bench`), adapter serwera HTTP |
| `firmware/app/` | `setup()/loop()`, wersja, rejestr mechanizmów, wzór testowy |
| `web/` | strona „Sprzęt” (HTML/CSS/JS, bez frameworków), osadzana przy buildzie |
| `third_party/` | upstream ESP32-audioI2S 4.0.1 bez zmian + seria P0–P9 ([rejestr](third_party/UPSTREAM-AUDIO.md)) |
| `partitions/` | tablica partycji 16 MB (OTA app0/app1, NVS, coredump, dane) |
| `test/` | testy GEN2 i ich [manifest](test/README.md) |
| `scripts/` | `gen2_tests.py` (brama testów), `embed_web.py`, `build_id.py`, `bench_secret.py` (sekret Wi-Fi stanowiska → linia konsoli), `audio_patchset.py`, narzędzia stanowiska HIL |

## Target

Jedyny env firmware to `voxone-bench`: laboratoryjny DevKit ESP32-S3 N16R8 + ST7796S
480×320 (stanowisko L0). Nie jest profilem produktu i zniknie przed Stable. Produktem
jest **VoxOne**, docelowo **VoxOne-DIN**; deskryptor płyty `voxone` powstanie po
ustaleniu pinmapy PCB.

Toolchain przypięty: pioarduino 55.03.37 (Arduino-ESP32 3.3.7, ESP-IDF 5.5.2, GCC 14.2.0).

```sh
pio run -e voxone-bench               # obraz; kod projektu z -Wall -Wextra -Werror
python3 -I scripts/gen2_tests.py      # brama testów GEN2 (manifest, oba ABI, ASan/UBSan, HTTP/JS/Chromium)
python3 -I scripts/audio_patchset.py verify
```

Samo powodzenie builda nie jest HIL PASS. Repozytorium jest udostępniane na warunkach
[GPLv3](LICENSE); ESP32-audioI2S zachowuje własną licencję GPLv3
(`third_party/ESP32-audioI2S/LICENSE`).
