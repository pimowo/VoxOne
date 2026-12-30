# GEN2 — pochodzenie zasobów UI (M5a, VOX-GEN2-20)

Raport pochodzenia każdego zasobu graficznego i czcionki użytych przez UI Core
i prezentacje `COLOR480x320` (ST7796S) oraz `GRAY256x64` (SSD1322). Generator:
`scripts/ui_assets.py` (tylko biblioteka standardowa Pythona; wynik
`firmware/ui/assets_generated.cpp` jest odtwarzalny ze źródeł, a test
`test/py/test_ui_assets.py` to sprawdza).

## Użyte

| Zasób | Źródło | Pochodzenie i licencja | Przetworzenie |
|---|---|---|---|
| Logo VoxOne (start, pożegnanie) | `assets/branding/svg/voxone-logo-dark-background.svg` (SHA-256 `e1da9b3c…f8e85c`) | Własny znak VoxOne. Dodany w GEN1 commitem `fdac598` („VoxOne: add official branding assets”, 2026-10-15); plik identyczny na tagu `gen1-r11c-hw07` i w drzewie GEN2. SVG to wektorowe obrysy zaakceptowanego logo (`assets/branding/README.md`), więc ponowna wektoryzacja nie była potrzebna. Bez zmian marki. | Rasteryzacja własnym skanerem z nadpróbkowaniem 8×8 (reguła even-odd) i gradientem z pliku SVG (`#237CF7` → `#00AAEF` → `#20CFE0`). Kolor: 420×102, RGB565 i alfa 4 bpp. Szarość: 216×53, 4 bpp na czerni; luminancja pierścienia podniesiona ×1,25, żeby gradient był widoczny w 16 poziomach. |
| Czcionki DejaVu Sans i DejaVu Sans Bold 2.37 | Pakiet Debiana `fonts-dejavu-core` 2.37-8 (`DejaVuSans.ttf` `57f73e11…c84e`, `DejaVuSans-Bold.ttf` `a4c5bc45…f890`; skróty sprawdza generator) | Licencja Bitstream Vera (wolna; DejaVu dodaje zmiany do domeny publicznej). Pełny tekst: `third_party/fonts/DejaVu-LICENSE`. Pliki TTF nie są w repozytorium; repozytorium zawiera tylko ich rasteryzacje. | Własny parser TrueType i rasteryzer (bez FreeType i bez hintingu), wygładzanie w 16 poziomach alfa. Kolor: R18/R24/R28, B26/B30/B40 oraz cyfry B96. Szarość: R10/R13, B16/B24 oraz cyfry B34. Zestaw znaków: ASCII, polskie litery, `– — … • · ° « »`, Latin-1. |
| Ikony Wi-Fi, głośnik, strzałki listy, paski VU, plakietki | Kod w `firmware/ui/renderer_color.cpp` i `renderer_gray.cpp` | Własne, rysowane prostokątami z kodu VOX-GEN2-20; bez bitmap. | — |
| Teksty ekranów | `firmware/ui/ui_core.cpp` | Własne. Brzmienie według UX_CONTRACT. „Do widzenia!” to tekst GEN1 (`src/core/system_screen_model.h`, `kGoodbye`). | — |
| Wartości rejestrów SSD1322 | `firmware/drivers/ssd1322.cpp` | Fakty o kontrolerze z karty katalogowej, potwierdzone fizycznie na M0 przez GEN1 (`gen1-r11c-hw07`: `profiles/m0.h`, `src/SSD1322`): zegar, multipleks, remap, wzmocnienia, fazy, prekompensacja, VCOMH, przesunięcie kolumn 28. Kod sterownika GEN2 jest napisany od nowa; kod GEN1 (port Adafruit/yoRadio) nie został skopiowany. | — |

## Przejrzane i nieużyte

- `assets/yoradio_glcdfont.c` (GEN1, yoRadio) i grafiki yoRadio/V-Tom: obcy materiał, nie użyto.
- Kod ekranów GEN1 (`src/core/display.cpp`, `src/displays/*`), w tym ekran aktualizacji GEN1
  („AKTUALIZACJA”, `update_display_view.h`): pomysł układu przejęty bez kodu. Ekran UPDATE w GEN2
  jest na razie tylko przygotowany w modelu (nagłówek i tekst). Postęp `%` przyjdzie z OTA.
- Ikony źródeł 8×8 z GEN1 (`source_icons.h`, własne): nie użyto, bo za małe dla obu klas.
- `assets/branding/display/*` (gotowe plansze BMP/XBM/RGB565): nie użyto. Plansze startowe
  powstają z wektora w docelowej rozdzielczości i z gradientem, a nie przez skalowanie bitmap.
- `firmware/gfx/font5x7` (własna czcionka 5×7 z M2a, tylko ASCII, wzorzec testowy TFT):
  usunięta razem z `TestPattern`, bo zastąpiło ją UI.

## Odtwarzanie

```
python3 -I -B scripts/ui_assets.py           # zapisuje firmware/ui/assets_generated.cpp (~13 s)
python3 -I -B scripts/ui_assets.py --check   # porównanie z plikiem w repozytorium
```

Bez czcionek DejaVu 2.37 w `/usr/share/fonts/truetype/dejavu` (inna wersja ma inne skróty)
generator przerywa pracę, a test pomija porównanie.
