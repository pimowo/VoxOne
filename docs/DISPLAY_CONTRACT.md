# Kontrakt wyświetlaczy

CORE odpowiada za stan źródła, komendy, nawigację, menu, przewijanie,
`PlayerDisplayView` oraz wybór i ważność danych VU. Renderery rysują model,
a sterowniki przenoszą wynik na sprzęt. Ten sam model wyświetlacza powinien
zachowywać się jednakowo na różnych profilach, o ile dany profil i backend
mają wymagane capability.

| Model | Bieżący profil domyślny | Backend i layout |
|---|---|---|
| SSD1322 256×64 | M0; wybieralny na L0 | Hi-Fi v5, dwa pionowe VU L/R, lokalne odświeżanie zmienionych pól |
| ST7796S 480×320 | L0 | Domyślny motyw i wybieralny Spectrum; Spectrum ma demonstracyjne słupki bez pomiaru audio |
| SSD1306 128×64 | S0; wybieralny na DIN0 | Compact Hi-Fi |
| SSD1309/SH1106/CH1116G 128×64 | wybieralne na S0/DIN0 w granicach capability | **Ten sam layout Compact Hi-Fi**, różni się sterownik |
| SSD1306 128×32 | wybieralny na S0/DIN0; testowy profil kompilacji DIN0 | Micro Hi-Fi |

Domyślny wybór runtime DIN0 to `display=none`, `input=none`. Kompilowany
SSD1306 128×32 i 3×SW są opcjonalnym wyposażeniem testowym, nadal bez
fizycznej kwalifikacji [D075](TODO.md#d075).

`src/displays/display_backend_selection.cpp` rozróżnia backend skompilowany
od dozwolonego dla sprzętu. Stanowisko DIN0 opisane przez operatora nie ma
domyślnie podłączonego sterowania ani ekranu. Fizyczny HIL wariantu bez
urządzeń i testowego 128×32/3×SW jest otwarty.

## Katalog sterowników

Kod, buildy i katalog WWW obejmują wyłącznie poniższe sterowniki oraz `NONE`.
„Aktywny” oznacza backend kompilowany i wybieralny w granicach capability, a
nie fizyczny HIL PASS.

| Sterownik | Status | Ścieżka w kodzie | Profile |
|---|---|---|---|
| ST7796S 480×320 | aktywny | SPI, PWM BL, motywy TFT, VU | L0 (domyślny); M0 tylko PLANOWANE w capability |
| SSD1322 256×64 | aktywny | SPI | M0 (domyślny), L0 |
| SSD1306 128×64 | aktywny | I²C, runtime OLED | S0 (domyślny), DIN0 |
| SSD1306 128×32 | aktywny | I²C, runtime OLED | S0, DIN0 (testowa tożsamość kompilacji) |
| SSD1309 128×64 | aktywny | I²C, runtime OLED przez bibliotekę Adafruit_SSD1305 | S0, DIN0 |
| SH1106 128×64 | aktywny | I²C, runtime OLED przez bibliotekę Adafruit_SH110X | S0, DIN0 |
| CH1116G 128×64 | aktywny | I²C, własny sterownik runtime OLED | S0, DIN0 |
| GC9A01A 240×240 | planowany, niekompilowany | kod sterownika bez buildu | PLANOWANE na L0 i M0 |
| ST7920 128×64 | planowany, niekompilowany | kod sterownika (HSPI) bez buildu | PLANOWANE na M0 |

GC9A01A i ST7920 nie mają potwierdzonego backendu ani fizycznego testu. Na L0
ścieżka runtime OLED jest kompilowana, ale małe OLED nie należą do capability
L0 i nie są wybieralne w WWW; L0 i M0 tolerują jedynie wcześniej zapisane
rekordy SSD1306/SSD1309/SH1106 128×64 (ścieżka legacy). Identyfikator runtime `3` jest wycofany i
odrzucany przy dekodowaniu; numeracja pozostałych identyfikatorów nie zmienia
się.

## Wspólne ekrany systemowe

CORE utrzymuje jeden stan dla powitania, pożegnania, głośności i wyboru
źródła. `system_screen_model.h` dostarcza wspólne teksty i warunki ważności
SSID/IP; renderery dopasowują geometrię. Powitanie pokazuje SSID bieżącej
próby połączenia, a bez konfiguracji neutralny stan. Animacje powitania i
pożegnania nie blokują przejścia READY ani zatrzymania audio.

Głośność pokazuje „Głośność”, dużą wartość `%` albo istniejący stan MUTE/LINE
oraz aktualny IP tylko przy połączeniu; ekran 128×32 nie pokazuje IP.
Karuzela pokazuje „Źródło”, wybraną nazwę i licznik z maski dostępnych
źródeł. CORE `display_scroll` steruje przewijaniem długiej nazwy. Samo
podświetlenie pozycji nie uruchamia audio. Zmiana zaznaczenia odświeża tylko
pasy nagłówka, nazwy i licznika; geometria PLAYER pozostaje osobna.

Tekst dłuższy od pola musi być przycinany, a zmiana metadanych resetuje
przewijanie. `display_scroll` zachowuje początkową pauzę, ruch, końcową pauzę
i cykl. SSD1322 odrysowuje oraz transmituje zmienione obszary bez zmiany
zaakceptowanej geometrii. Stan VU `Unavailable` lub `Stale` jest neutralny;
nie wolno wyświetlać starego poziomu. Dla BT **kHz oznacza częstotliwość
próbkowania, nie bitrate kb/s**. Aktualny stan HIL i dalsze testy:
[TODO.md](TODO.md).
