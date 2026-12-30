# Złote ramki UI (M5a)

PNG z testu hosta `test/test_ui` (sceny `scenes()`; dane i nazwy stacji wymyślone, kod SETUP
przykładowy). `*_color.png` = `COLOR480x320` (ST7796S), `*_gray.png` = `GRAY256x64` (SSD1322,
powiększenie ×3, odcienie neutralne zamiast barwy panelu). Skróty ramek są bramką testu
(`test/test_ui/golden.inc`); te pliki służą tylko przeglądowi. Odtworzenie:

```
VOXONE_UI_DUMP=/tmp/frames .pio/build/native/program      # po pio test -e native -f test_ui
python3 -I -B scripts/ui_frames.py /tmp/frames docs/gen2/ui_frames
```
