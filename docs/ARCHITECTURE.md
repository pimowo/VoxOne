# Architektura VoxOne CORE

VoxOne utrzymuje **jeden CORE** dla DIN0, S0, M0 i L0. `profiles/*.h` oraz
`src/hardware/hardware_descriptor.cpp` definiują domyślny sprzęt i możliwości;
wybór runtime musi mieścić się w tych możliwościach i w skompilowanych
backendach. Sama deklaracja capability nie dowodzi działającego połączenia
ani fizycznego HIL. Matryca i pinouty: [HARDWARE_TARGETS.md](HARDWARE_TARGETS.md).

Każda rozdzielczość ma wspólny model UI niezależny od profilu; SSD1306,
SSD1309, SH1106 i CH1116G 128×64 używają tego samego layoutu i odrębnych
sterowników. To kontrakt architektury, a nie deklaracja fizycznego HIL.

## DIN0 — trzy odrębne stany

| Warstwa | Stan |
|---|---|
| Fizyczne stanowisko | ESP32-S3 Zero i VoxOneBT Wemos D1 mini ESP32; brak domyślnego ekranu i sterowania. Testowo SSD1306 128×32 i trzy przyciski SW. |
| Docelowa konfiguracja firmware | Domyślnie `display=none`, `input=none`; opcjonalne testowe urządzenia wymagają świadomego wyboru i HIL. |
| Aktualny kod | Runtime default to `display=none`, `input=none`. Profil kompiluje opcjonalny SSD1306 128×32 i dopuszcza wyłącznie Buttons3 na GPIO9/8/7; bez zapisanej konfiguracji żaden z tych backendów nie jest aktywowany. |

Zadanie doprowadzenia profilu do celu i fizycznej kwalifikacji jest w
[TODO.md](TODO.md).

## Przepływ danych i odpowiedzialność

1. `src/audioI2S/Audio.cpp` dekoduje i odtwarza lokalne PCM; zewnętrzny
   VoxOneBT przesyła audio i telemetrię przez osobny interfejs.
2. `src/core/player.cpp` prowadzi odtwarzanie i wyjście audio, a
   `src/core/source_manager.cpp` wybiera źródło oraz jego stan.
3. CORE obsługuje komendy, nawigację, menu, `display_scroll`, ustawienia,
   politykę VU i wspólny `PlayerDisplayView` w
   `src/core/player_display_view.cpp`.
4. `src/core/display.cpp` wybiera stronę i aktywny renderer. Sterownik ekranu
   odpowiada za magistralę i transmisję, a renderer za odwzorowanie modelu
   bez sterowania odtwarzaczem. Szczegóły: [DISPLAY_CONTRACT.md](DISPLAY_CONTRACT.md).
5. `src/core/netserver.cpp` i `web-src/` udostępniają WWW/API/WebSocket;
   kontrakt tras: [voxone_api.md](voxone_api.md).

Konfiguracja trwała korzysta z Config v7/NVS. Aktualizacja MAIN, WWW/SPIFFS,
FIRST BOOT, Recovery i OTA mają osobne warunki bezpieczeństwa opisane w
[STABLE_CONTRACT.md](STABLE_CONTRACT.md) i [FULL_IMAGE.md](FULL_IMAGE.md).

## Stan a plan

Wspólny model wyświetlacza, część ekranów Hi-Fi, podstawowy VU stereo oraz
wybór backendu są zaimplementowane. M0 SSD1322 Hi-Fi v5 ma fizyczne
potwierdzenie przewijania, clippingu, braku migotania, VU L/R i wyglądu;
poprawka informacji BT kHz ma software PASS i oczekuje fizycznego HIL.
Pełny HIL S0/DIN0/L0, następne OTA M0 i pozostałe bramki są otwarte.
Szczegóły i pozostałe zadania są **wyłącznie** w [TODO.md](TODO.md).

Globalny audyt VU wykazał, że lokalny pomiar PCM i BT mają różne skale,
M0 nie filtruje opadania w rendererze, domyślny L0 robi to na klatkę,
a Spectrum L0 jest animacją niezależną od PCM. To stan obecny, nie
zatwierdzona wspólna polityka. Jej poprawa pozostaje otwartą pracą w TODO.
