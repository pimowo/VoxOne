# VoxOne — kierunki rozwoju produktu

Ten dokument jest katalogiem koncepcji. Stan implementacji i fizycznej
kwalifikacji sprawdzaj w [ARCHITECTURE.md](ARCHITECTURE.md) i [TODO.md](TODO.md).
Nie traktuj wymienienia funkcji poniżej jako informacji, że jej brak w kodzie.
Planowane etapy wersji 1.2.0 oraz 1.3.0+ są powiązane z aktywnymi zadaniami
w [TODO.md](TODO.md); ich bieżący stan fizyczny opisuje
[HIL_STATUS.md](HIL_STATUS.md). Dawne checkpointy: [HISTORY.md](HISTORY.md).

Ten dokument opisuje oficjalny zakres planowanych funkcji i koncepcji dla
przyszłych wersji VoxOne. Nie jest listą bieżących zadań implementacyjnych; ich
kanoniczną listą pozostaje [`TODO.md`](TODO.md).

## Hardware

- L1, M1, S1 i DIN1 — przyszłe rewizje obecnych profili sprzętowych.
- VoxOne XL — koncepcja większego wariantu urządzenia.
- W5500 Ethernet — dedykowany kontroler sieci przewodowej na SPI3 profilu L0.
- Karta microSD — źródło Local Files na magistrali SPI współdzielonej z
  wyświetlaczem, z osobnym pinem CS.
- Wyjście do zewnętrznej końcówki mocy klasy D — planowana funkcja nowej
  generacji (opcja AMP_ENABLE), dziś nieobsługiwana; bez wyboru konkretnego
  układu.
- A2DP Transmitter — tryb TX w module VoxOneBT; urządzenie działa w danym
  momencie tylko jako odbiornik RX albo nadajnik TX.
- Odbiornik IR — lokalne sterowanie radiem pilotem podczerwieni; planowana
  opcja nowej generacji (Tak/Brak, domyślnie Brak), dziś nieobsługiwana na MAIN.

## Audio i DSP

- Tryb LINE OUT ze stałym poziomem, osobną zapamiętaną nastawą, ekranem `LINE`
  oraz konfiguracją w WWW i menu.
- AVRCP Absolute Volume automatyzujące poziom Bluetooth w trybie LINE OUT.
- DSPmini oparty na posiadanym module ADAU1701.
- Parametric EQ.
- Crossover.
- Obsługa subwoofera.
- Loudness.
- AutoEQ.

## Sieć i źródła

- Docelowa matryca źródeł: WEB Radio, Bluetooth, Home Assistant `SOURCE_HA` z
  metadanymi, DLNA i Local Files.
- DLNA z wykorzystaniem `minidlna`, nawigacją folderów i gestami enkodera.
- Local Files z karty microSD.
- Multiroom synchronizowany przez Snapcast z serwerem działającym na OMV.
- Lokalna konfiguracja Wi-Fi za pomocą enkodera i ekranu urządzenia.

## Sterowanie i UI

- Tryby enkodera: Normalny (obrót reguluje głośność), Odwrócony (obrót
  przełącza stacje) i Tylko stacje (brak regulacji głośności enkoderem), z
  zachowaniem stałego poziomu w LINE OUT.
- Gesty Menu: obrót — nawigacja, klik — wybór, dwuklik — wstecz, długi klik —
  wyjście.
- Gesty DLNA: długi klik — wejście, klik — folder lub utwór, dwuklik — katalog
  nadrzędny.
- Dwuklik w widoku Player przełączający źródła.
- Kontekstowa górna belka, między innymi `MENU` i `AUDIO`, oraz osobny ekran
  `LINE`.
- Docelowe ekrany `HOME`, `STATIONS`, `SETTINGS`, `UPDATE` i `STANDBY`.
- Opcjonalna obsługa ekranu LCD ST7920 w późniejszym etapie rozwoju.

## Multiroom i sterowanie zewnętrzne

- VoxOnePilot na ESP32-C3, komunikujący się przez WebSocket i przyjmujący
  komendy z pilota IR.
- Snapcast z serwerem OMV jako warstwa dokładnej synchronizacji wielu
  urządzeń VoxOne.

## GEN2 — po zakresie Stable

Decyzja OWNER (VOX-GEN2-08): poniższe pozycje nie wchodzą do zakresu Stable. Zostały usunięte z
katalogu GEN2 (`firmware/config/catalog.cpp`), więc nie pojawiają się w API, WWW ani menu;
zapisane w konfiguracji dają `unknown_id` i wartość domyślną. Powrót wymaga osobnej decyzji,
mechanizmu firmware i testu HIL.

- DSPmini (ADAU1701).
- MAX98357A stereo (para wzmacniaczy L/R). MAX98357A mono zostaje w katalogu jako `planned`.
- Wyświetlacze GC9A01A (okrągły TFT) i ST7920 (LCD 128×64).
- Ethernet W5500.
- Odbiornik IR.
- Pomiar prądu/napięcia INA.
- Dioda RGB.
- Sterowanie XSMT / AMP_ENABLE.
- Moduł Hard Power (twarde odcinanie zasilania).
