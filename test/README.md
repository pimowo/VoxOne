# Testy GEN2 — manifest

Testy hosta, niezależne od sprzętu. Testy GEN1 (125) i bramka G1–G7 pozostają na tagu
`gen1-r11c-hw07`; nie są tu przenoszone.

| Zestaw | Uruchomienie | Zakres |
|---|---|---|
| `test_orientation` | `pio test -e native -f test_orientation` | MADCTL zgodny ze spike'iem, obrót 180° jako odbicie punktowe każdego piksela, pokrycie RAM panelu, domyślna orientacja `voxone-bench` = landscape spike'a + 180° |
| `test_board` | `pio test -e native -f test_board` | pinmapa `voxone-bench`, walidacja: brak wymaganych pinów, GPIO nieistniejące / zarezerwowane (flash, PSRAM OPI, USB, strapping), konflikty między magistralami, zakres zegara SPI |
| `py/test_audio_patchset.py` | `python3 -I -m unittest discover -s test/py -v` | drzewo ESP32-audioI2S = 4.0.1 + dokładnie P0–P9; odrzucenie zmienionego pliku upstream, zmienionej, dodatkowej lub brakującej łatki |

Testy sprzętowe (HIL) nie są częścią tego katalogu; ich wyniki trafiają do pakietów
w `voxone-hil/` zgodnie z `docs/HIL_LAB.md`.
