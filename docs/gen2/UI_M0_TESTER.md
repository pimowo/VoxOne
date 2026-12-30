# M0 — tester wyświetlacza SSD1322 (M5a, VOX-GEN2-20)

**To nie jest obraz produktu.** Env `voxone-m0-uitest` (`firmware/m0test/`) buduje tester
prezentacji `GRAY256x64` na płytce M0: ESP32-S3 DevKit N16R8 z panelem SSD1322 256×64. M0 nie
należy do katalogu produktowego GEN2, a tester nie ma Wi-Fi, audio, zapisu ustawień ani WWW.
Panel obsługuje firmware na M0; Raspberry `voxone-bridge` służy tylko do flashowania, konsoli
i logów (jak w [HIL_LAB.md](../HIL_LAB.md)).

## Co robi

- Uruchamia ten sam UI Core i tę samą prezentację `GRAY256x64` co kod produktu, zasilane
  syntetycznym `ui/demo_feed` (wymyślone stacje, tytuł z polskimi literami, VU podobne do
  muzyki). Każdy ekran ma oznaczenie `TEST`, a ekran startowy napis „TEST WYŚWIETLACZA — dane
  syntetyczne”. Nie jest to prawdziwe radio.
- Cykl prezentacji: BOOT (logo) → PLAYER → GŁOŚNOŚĆ (zmiana, MUTE) → STACJA (oczekujący wybór,
  anulowanie) → ŹRÓDŁA → plansza testowa (16 poziomów szarości `0`–`F`, linie na wszystkich
  krawędziach do kontroli przesunięcia kolumn i przycięcia) → od nowa.
- Konsola USB (`/dev/voxone/m0_mcu`, 115200):
  - `VXUI1 <rotl|rotr|click|double|long|pclick|pdouble|plong>`: akcje logiczne; zatrzymują cykl;
  - `VXUI1 state|stats|snap`: model widoku, `UISTAT` (FPS, CPU, czasy, stos, sterta) i ramka
    w base64;
  - `VXUI1 card on|off`, `tour on|off`, `invalidate`;
  - `VXUI1 ghost`: biała ramka, potem pełne przerysowanie; pozostałości oznaczają błąd;
  - `VXUI1 contrast <0-255>`, `invert on|off`.
- Piny jak w GEN1 `profiles/m0.h` (wspólna magistrala DevKit): SCK 12, MOSI 11, CS 10, DC 9,
  RST niepodłączony; SPI tryb 3, 8 MHz; przesunięcie kolumn 28.

## Kopia i przywrócenie poprzedniego firmware M0

Przed pierwszym zapisem (2026-12-30) odczytano całą pamięć flash M0 (GEN1, 16 MiB):

- Plik `/data/voxone/backups/M0-GEN2-20/m0_full_before.bin` (poza repozytorium), 16 777 216 B,
  SHA-256 `d67c959838c2236ab4feb1d06f413ede20bcdb6585466854f06a5ef1ceea261d`
  (`m0_full_before.bin.sha256` obok).
- Odczyt: `esptool.py --chip esp32s3 -p /dev/voxone/m0_mcu read_flash 0 0x1000000`, stub
  z kontrolą MD5. Tablica partycji GEN1 w kopii jest poprawna: `nvs` 0x9000, `otadata` 0xE000,
  `app0` 0x10000, `app1` 0x1F0000, `spiffs` 0x3D0000.
- Zapis testera zmienia tylko obszary 0x0–0x4FFF (bootloader), 0x8000 (tablica partycji),
  0xE000–0xFFFF (`otadata`, start z `app0`) i 0x10000 + rozmiar aplikacji. NVS (0x9000–0xDFFF)
  nie jest zapisywany.

Przywrócenie (przed zapisem sprawdzić tożsamość: alias, `by-id`, VID:PID i MAC z ROM jak przy
każdym flashowaniu):

```
sha256sum -c m0_full_before.bin.sha256
esptool.py --chip esp32s3 -p /dev/voxone/m0_mcu --before default_reset --after hard_reset \
  write_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 m0_full_before.bin
```

Zapis całych 16 MiB przywraca bootloader, partycje, NVS, oba sloty aplikacji i SPIFFS GEN1
dokładnie w stanie sprzed testu. Kopii nie usuwać.

## Ocena

Automatycznie: start, `READY`, FPS, CPU, czasy rysowania i przesyłu, stos, sterta, zgodność
skrótu ramki z `snap`. Fizyczna ocena panelu (przesunięcie, kontrast, 16 poziomów szarości,
brak duchów po unieważnieniu, gradacja logo, czytelność i płynność przewijania): **PENDING
OWNER**.
