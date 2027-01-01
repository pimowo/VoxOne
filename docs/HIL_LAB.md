# Stanowisko HIL VoxOne

Stan inwentaryzacji: 2026-12-03. Norma zachowania: [VOXONE_SPEC.md](VOXONE_SPEC.md). Otwarte prace i wyniki kwalifikacji: [TODO.md](TODO.md) oraz [HIL_STATUS.md](HIL_STATUS.md). Ten dokument opisuje sprzęt i sposób prowadzenia prób; nie oznacza fizycznego PASS dla bieżącego RC. Dostęp z DEV-VM (`dev-vm`, x86_64) do Raspberry Pi `voxone-bridge` (`armv7l`) działa przez istniejący alias SSH. DEV-VM nie ma portów `/dev/serial/by-id`; porty są na bridge.

## Zweryfikowane połączenia

Poniższe aliasy `/dev/voxone/*` i odpowiadające im linki `/dev/serial/by-id/*` zostały odczytane na działającym bridge 2026-12-03. Wszystkie stanowiska są dostępne przez Raspberry Pi bez ręcznego przepinania. **Zawsze otwieraj istniejący alias `/dev/voxone/*`**. Sufiks `/dev/tty*` jest tylko migawką, może zmienić się po enumeracji i nie służy do wyboru celu. Nie zmieniaj mapowania ani konfiguracji portów bez wykrycia rzeczywistego problemu. Przed programowaniem rozwiąż alias i `by-id` do tego samego urządzenia oraz porównaj VID:PID, numer seryjny USB, profil i ROM MAC z właściwym prywatnym rejestrem i preflightem. Sam link USB nie potwierdza elektrycznego okablowania UART ani wersji wgranego firmware.

Identyfikatory w tabeli (MAC w nazwach `by-id`, numery seryjne USB) i adresy LAN w tym dokumencie są syntetyczne (D062, 2026-12-25). Rzeczywiste wartości porównuje się wyłącznie z prywatnym rejestrem stanowiska (`docs/DEV_USB_PORTS.local.json`, poza git); aliasy `/dev/voxone/*`, VID:PID i role są rzeczywiste.

| Profil/rola | Alias na bridge | Stały identyfikator `by-id` (nazwa po `usb-`) | USB VID:PID | TTY w tej migawce |
|---|---|---|---|---|
| DIN0 MAIN | `din0_mcu` | `Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:03-if00` | `303a:1001` | `ttyACM7` |
| DIN0 VoxOneBT | `din0_bt` | `1a86_USB_Single_Serial_5B00000001-if00` | `1a86:55d4` | `ttyACM8` |
| S0 MAIN | `s0_mcu` | `Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:04-if00` | `303a:1001` | `ttyACM3` |
| S0 VoxOneBT | `s0_bt` | `1a86_USB_Single_Serial_5B00000002-if00` | `1a86:55d4` | `ttyACM2` |
| M0 MAIN | `m0_mcu` | `Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:05-if00` | `303a:1001` | `ttyACM6` |
| M0 VoxOneBT | `m0_bt` | `1a86_USB_Single_Serial_5B00000003-if00` | `1a86:55d4` | `ttyACM4` |
| M0 USB–UART | `m0_uart` | `1a86_USB_Single_Serial_5B00000004-if00` | `1a86:55d3` | `ttyACM5` |
| L0 MAIN | `l0_mcu` | `Espressif_USB_JTAG_serial_debug_unit_02:00:00:00:00:07-if00` | `303a:1001` | `ttyACM0` |
| L0 VoxOneBT | `l0_bt` | `1a86_USB_Single_Serial_5B00000005-if00` | `1a86:55d4` | `ttyACM1` |
| L0 USB–UART | `l0_uart` | `FTDI_FT232R_USB_UART_A0000001-if00-port0` | `0403:6001` | `ttyUSB0` |

Dodatkowo widoczny jest FT232R `usb-FTDI_FT232R_USB_UART_A0000002-if00-port0` (`ttyUSB1`), bez aliasu `/dev/voxone`. Historycznie przeznaczony jako pasywny `L0_LOG_RX`; [DEV_USB_PORTS.md](DEV_USB_PORTS.md) stwierdza, że GPIO nie były podłączone. Nie używać go do logów ani flashowania bez ponownego potwierdzenia połączeń i poziomów. Połączenia DTR/RTS/EN/BOOT i wpływ otwarcia portów na reset pozostają niezakwalifikowane. Stary pięciorolowy opis w `DEV_USB_PORTS.md` jest migawką z wcześniejszego rozmieszczenia, a nie aktualną mapą dziesięciu aliasów bridge.

W pilocie M0 2026-12-03 samo otwarcie `/dev/voxone/m0_uart` do odczytu
(DTR/RTS ustawione na false, bez wysłania bajtów) spowodowało restart MAIN:
nowy `bootId` i log `rst:0x1 (POWERON)`. Port dostarczył log konsoli 115200,
ale otwarcie nie jest pasywną obserwacją. Przed kolejnym użyciem uwzględnić
ten reset w procedurze i sprawdzić okablowanie DTR/RTS/EN; nie przenosić
tego wyniku na `/dev/voxone/l0_uart` bez osobnego pomiaru.

W pierwszym wspólnym HIL 2026-12-03 otwarcie `/dev/voxone/l0_uart`
(FT232R, tylko odczyt, DTR/RTS false) również spowodowało POWERON reset
MAIN. Port pokazał konsolę ROM i błędy startowe GDMA, natomiast log aplikacji
L0 uzyskano przez stały alias `/dev/voxone/l0_mcu`; jego otwarcie także
resetuje MAIN. Próbę diagnostyczną zaczynaj więc przed właściwym scenariuszem,
zapisz nowy `bootId` i połączony peer dopiero po READY.

## Profile, sieć i możliwości

| Profil | MAIN / Flash / PSRAM według profilu i raportów ROM | VoxOneBT | DLNA | SD | Diagnostyka |
|---|---|---|---|---|---|
| DIN0 | ESP32-S3 Zero, 4 MiB / 2 MiB | zewnętrzny ESP32, własne USB | serwer osiągalny; profil deklaruje DLNA | brak capability SD | native USB; testowo SSD1306 i 3×SW |
| S0 | ESP32-S3 Zero, 4 MiB / 2 MiB | zewnętrzny ESP32, własne USB | serwer osiągalny; `VOXONE_HAS_DLNA=0` | `VOXONE_HAS_SD=0` | native USB; OLED/EC11 |
| M0 | ESP32-S3 DevKit N16R8, 16 MiB / 8 MiB | zewnętrzny ESP32, własne USB | serwer osiągalny; profil deklaruje DLNA | capability SD w kodzie; fizyczna karta niepotwierdzona | native USB i osobny USB–UART; SSD1322 |
| L0 | ESP32-S3 DevKit N16R8, 16 MiB / 8 MiB | zewnętrzny ESP32, własne USB | serwer osiągalny; profil deklaruje DLNA | fizyczna karta SD potwierdzona przez właściciela, capability w kodzie | native USB i osobny USB–UART; ST7796S |

Właściciel potwierdził osiągalność serwera DLNA w sieci każdego profilu. Bridge wykrył przez SSDP serwer `OMV-HP Media` (MiniDLNA 1.3.3) pod `192.0.2.15:8200`; jego `rootDesc.xml` odpowiedział przez HTTP 2026-12-03. Pomiar tej sesji dowodzi osiągalności **z bridge**, nie odkrywania ani odtwarzania przez MAIN. Integracja software pakietu 1D wymaga jeszcze fizycznego HIL z [D088](TODO.md#d088), w tym dużych katalogów, powrotu po zmianie źródła i rzeczywistego zużycia PSRAM. Nie uznawać testów NAS za PASS na podstawie samego HTTP.

Przy porównywaniu WWW używaj profilowego SPIFFS z
`.pio/build/<profil>/spiffs.bin` oraz jego manifestu. `data/www` jest
kanonicznym nadzbiorem zasobów: `VOXONE_INCLUDE_DSP=1` ma L0, a
DIN0/S0/M0 budują mniejszy zestaw bez DSP przez `scripts/build_web_assets.py`.
Różne `assetSet` L0 i M0 nie oznaczają same w sobie niezgodności.

Raspberry ma aktywny BlueZ i BlueALSA uruchomiony z `-p a2dp-source -p a2dp-sink`. `bluetoothctl show` zgłasza Audio Source/Sink oraz AVRCP, a `btmgmt info` potwierdza BR/EDR. Wcześniejszy pilot M0 udokumentował BlueALSA A2DP Source z SBC 48 kHz i odbiór przez VoxOneBT; opis w [HIL_STATUS.md](HIL_STATUS.md). Ten wynik nie kwalifikuje pozostałych profili, AVRCP, reconnect, 44,1 kHz ani odsłuchu. Przed testem sprawdzić aktualną konfigurację, parowanie i właściciela transportu; nie zakładać sukcesu z samych reklamowanych UUID.

Stan z VOX-GEN2-25 (2027-01-01): kontroler BT Raspberry (BCM43438 na UART) potrafi po starcie
nie odpowiadać (`Reading local name failed (-110)`, `btmgmt info` bez indeksów); przywraca go
ponowne związanie sterownika: `echo serial0-0 | sudo tee /sys/bus/serial/drivers/hci_uart_bcm/unbind`,
potem to samo do `…/bind` (pairing zostaje). BlueALSA 4.3.1 domyślnie wysyła SBC 48 kHz z
`SoftVolume: true`; do pomiarów poziomu HIL przełącza PCM na `soft-volume off` (jak telefon z
Absolute Volume), a 44,1 kHz uzyskuje tymczasowym `bluealsa … --a2dp-force-audio-cd` w miejsce
jednostki systemd (potem `systemctl start bluealsa`). VoxOneBT L0 startuje ze slotu **app1**
(`otadata` seq 6) — zapis obrazu dotyczy aktywnego slotu `0x150000`, bez zmiany `otadata`; backup
obu slotów przed zapisem poza repo (`/data/voxone/backups/L0-BT-GEN2-25-*`). `bridge_console.py`
przepuszcza tylko znane prefiksy komend: nowe komendy bench (np. `VXBT1`) trzeba dopisać.

W próbie 2026-12-03 BlueALSA nadal wysyłało PCM po AVRCP STOP i po
PAUSE fallback; BlueZ nie udostępniał dla tego peera obiektu MediaPlayer.
Wynik PROTO2 `UNCONFIRMED` jest prawidłowym brakiem potwierdzenia, a nie
zaliczeniem skutku STOP. Do testu skuteczności STOP/NEXT/PREV potrzebny jest
telefon lub inny peer faktycznie realizujący AVRCP i obserwacja jego stanu.

## Metody aktualizacji i odzyskiwania

- MAIN: normalne WWW aktualizuje nieaktywny slot OTA; USB native i kontrolowany ROM/esptool umożliwiają celowany zapis APP oraz odczyt/verify/readback. [FULL_IMAGE.md](FULL_IMAGE.md) i [ROM_FLASH_RECOVERY.md](ROM_FLASH_RECOVERY.md) podają layout i preflight profilu. M0 ma otwarty błąd OTA: udany zapis przewodowy go nie zamyka.
- WWW/SPIFFS: normalny panel obsługuje zgodny obraz; selektywne USB recovery opisuje [SPIFFS_USB_RECOVERY.md](SPIFFS_USB_RECOVERY.md). Przed zapisem potwierdzić zachowanie plików użytkownika. Historyczny pakiet DIN0/S0/L0 miał `SPIFFS HOLD` mimo udanego MAIN/BT, więc nie przenosić automatycznie jego wyniku na nowy RC.
- VoxOneBT: każdy moduł ma własny port USB i partycję APP/OTA. L0 ma dodatkowy tor MAIN→BT opisany w [BT_FIRMWARE_SENDER.md](BT_FIRMWARE_SENDER.md); jego użycie wymaga potwierdzonych capability i właściwego obrazu. Recovery USB/ROM i obsługa konkretnych profili zależą od bieżącego narzędzia oraz manifestu; nie zakładać, że ogólny `rom_flash_recovery.py` obsługuje każdy wariant BT.
- `bridge_executor` jest opisany jako `POLICY/MOCK PASS; DEPLOYMENT BLOCKED` w [BRIDGE_EXECUTOR.md](BRIDGE_EXECUTOR.md). Nie traktować go jako gotowej produkcyjnej drogi zapisu.

## Stała zgoda właściciela i bramki wykonania

Właściciel zezwala Codexowi na **przyszłe, kontrolowane flashowanie i automatyczny HIL** po ukończeniu wymaganych poprawek. Nie jest to zgoda na wgranie bieżących, niezweryfikowanych obrazów ani na destrukcyjne eksperymenty. Przed pierwszym zapisem wymagane są jednocześnie:

1. Wszystkie wymagane testy software i buildy PASS oraz komplet obrazów danego RC dla DIN0/S0/M0/L0.
2. Spójność MAIN, SPIFFS i VoxOneBT, jeden identyfikowalny zestaw wersji, manifest i SHA-256 każdego faktycznie użytego obrazu.
3. Dla każdej operacji aktualna kontrola aliasu, `by-id`, VID:PID/serial, ROM MAC, profilu, partycji/slotu, typu obrazu i SHA-256; plan ochrony danych dotkniętych zapisem oraz ścieżka odzyskania. Nie wykonywać zbędnego pełnego backupu ani kopiować całego repozytorium.
4. Jeden pilot: zapis, verify/readback, kontrola startu/READY/WWW i podstawowego audio. Dopiero po PASS pilota osobna kontrola i pozostałe urządzenia. Każdy błąd zatrzymuje dalsze flashowanie i wymaga raportu.
5. Bez masowego `erase_flash` i kasowania NVS, chyba że udokumentowana konieczność techniczna wymaga osobnego zakresu. Nie uznawać M0 OTA za naprawione przez USB. Po próbach zapisać dokładną wersję, profil, slot i SHA-256 MAIN/SPIFFS/VoxOneBT na każdym urządzeniu.

## Zakres HIL i zasady wyniku

Po przejściu bramek testować na profilach, które mają dany sprzęt/capability: start, restart, standby i wake; WWW, audio, STOP/PLAY/PAUSE; DLNA z katalogami, naturalnym EOF, REPEAT i SHUFFLE; kartę SD na L0; BT RX przez BlueALSA, AVRCP i reconnect po potwierdzeniu konfiguracji; UART, logi, błędy i resety. W przypadku źródła bez capability sprawdzać jego poprawną niedostępność, a nie wymuszać odtwarzanie. Rejestrować identyfikator obrazu, profil, port, warunki próby, komendy, logi i rzeczywisty wynik przejścia stanów. Odsłuch, jakość dźwięku, wyświetlacze i lokalne sterowanie wymagają obserwacji człowieka; bez niej wynik pozostaje PENDING. Bieżące zadania HIL pozostają w [TODO.md](TODO.md), w szczególności D032, D033, D078, D080, D086 i D088.

Obciążenie sieciowe L0 (G2-NET, `test/hil/l0_net_load.py`) ma dwa profile akceptacji (decyzja architekta, VOX-GEN2-20): **normalny** — granice użycia z [GEN2_API.md](GEN2_API.md), wymagany brak niekontrolowanych błędów i przestojów; **skrajny** — seria 12 równoległych nowych połączeń obok 4 WebSocketów, w którym kontrolowane `429`/`503`/`504` z `Retry-After` w limicie nie są utratą ani FAIL-em, a przestoje (`no_stalls`) są tylko raportowane. Raport podaje profil przy każdym wyniku. Limity lwIP 16/16 i backlog 4 bez zmian.

## Scenariusze BT dla następnego kontrolnego HIL

Po przygotowaniu i sprawdzeniu zgodnego zestawu obrazów RC otwórz wyłącznie
aliasy `/dev/voxone/<profil>_mcu` i `/dev/voxone/<profil>_bt` dla wybranego
pilota. Przed każdą próbą porównaj alias z `by-id` i identyfikatorem profilu.
Na bridge odczytaj `bluetoothctl show`, `btmgmt info` i aktywne parametry
BlueALSA; użyj testowego telefonu lub potwierdzonego A2DP Source z bridge.
Nie zakładaj, że sama reklama AVRCP oznacza obsługę STOP.

1. **STOP/PAUSE:** połącz telefon z VoxOneBT, wybierz BT w MAIN i rozpocznij
   odtwarzanie. Zarejestruj `BT_SESSION`, `STOP_REQ`, `ACCEPTED`, wynik
   `STACK_*`, `PLAYING/PAUSED/STOPPED` i końcowy `BT_RESULT`; sprawdź stan
   telefonu i brak PCM. Powtórz na peerze, który rzeczywiście ignoruje STOP:
   `PAUSE_FALLBACK` jest dozwolony tylko przy dalszych surowych ramkach z tej
   samej sesji. Osobno wyłącz telefon w oknie STOP i sprawdź brak spóźnionego
   fallbacku lub PLAY. Wynik odsłuchu wymaga potwierdzenia człowieka.
2. **Standby/wake:** z telefonem grającym oraz z telefonem połączonym w tle
   uruchom standby z WWW i lokalnym POWER. Wymagaj `DISCONNECTED` albo
   jawnego timeoutu, zerowego PCM i braku samoczynnego połączenia w standby.
   Po wake potwierdź odkrywalność, ręczny reconnect telefonu oraz brak
   automatycznego wyboru BT/PLAY. Próbę braku ACK wykonaj przez kontrolowane
   odłączenie łączności tylko po ocenie wpływu portu, bez kasowania NVS.
3. **Reset i recovery:** kasowanie bondów jest osobną destrukcyjną próbą
   akceptacyjną, poza pakietem 2B. Wykonaj ją dopiero w odpowiednio
   zatwierdzonym HIL i potwierdź na telefonie konieczność nowego parowania.
   Dla recovery najpierw fizycznie sprawdź schemat i połączenie RESET/EN lub
   sterowanego zasilania każdego modułu. Same aliasy USB i ponowne otwarcie
   UART nie dowodzą możliwości restartu zawieszonego VoxOneBT; do tego czasu
   automat nie wykonuje prób resetu modułu.

Automatycznie można zachować logi UART, wyniki `BT_RESULT`, timeouty i
ciągłość pracy WWW. Stan odtwarzania telefonu, odkrywalność, odsłuch i
fizyczną ścieżkę RESET/EN kwalifikuj dopiero po rzeczywistej obserwacji.
