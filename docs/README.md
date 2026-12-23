# Dokumentacja VoxOne — punkt wejścia

VoxOne to jeden CORE radia sieciowego i odtwarzacza dla rodziny DIN0/S0/M0/L0.
Profil określa sprzęt i capability; wspólna logika obsługuje źródła, komendy,
stan, menu oraz model prezentacji. **Implementacja**, **software PASS**,
**zdalny HIL** i **fizyczny HIL** są różnymi stanami. Żaden build nie nadaje
profilowi statusu STABLE.

| Potrzeba | Dokument kanoniczny |
|---|---|
| Zasady pracy agenta | [AGENTS.md](../AGENTS.md) |
| Obecna architektura CORE i granice adapterów | [ARCHITECTURE.md](ARCHITECTURE.md) |
| Kontrakt ekranów i wspólny layout OLED | [DISPLAY_CONTRACT.md](DISPLAY_CONTRACT.md) |
| Stanowiska, DEV-VM, Raspberry i bezpieczny dostęp | [DEV_ENVIRONMENT.md](DEV_ENVIRONMENT.md) |
| Profile, pinouty i capability | [HARDWARE_TARGETS.md](HARDWARE_TARGETS.md) |
| Techniczny zakres Stable i bramki wydania | [STABLE_CONTRACT.md](STABLE_CONTRACT.md) |
| **Jedyne aktualne otwarte zadania** | [TODO.md](TODO.md) |
| Bieżący stan HIL per stanowisko | [HIL_STATUS.md](HIL_STATUS.md) |
| Checkpointy, raporty i mapa migracji dawnego TODO | [HISTORY.md](HISTORY.md) |
| Kierunek produktu i przyszłe warianty | [VISION.md](VISION.md), [ROADMAP.md](ROADMAP.md) |
| HTTP, WebSocket i stany API | [voxone_api.md](voxone_api.md) |

Procedury szczegółowe: [obrazy i instalacja](FULL_IMAGE.md),
[ROM Flash](ROM_FLASH_RECOVERY.md), [SPIFFS](SPIFFS_USB_RECOVERY.md),
[FIRST BOOT](FIRST_BOOT_USB_RECOVERY.md), [BT firmware](BT_FIRMWARE_SENDER.md)
oraz [porty USB](DEV_USB_PORTS.md). Starsze lub węższe opracowania zachowują
swój zakres: [baseline regresji](REGRESSION_BASELINE.md),
[legacy yoRadio](YORADIO_LEGACY.md), [YV-M0](YV-M0.md),
[przygotowanie M0](M0_CLEAN_INSTALL_PREPARATION.md) i
[czysta instalacja M0/DIN0](M0_DIN0_CLEAN_INSTALL.md).
Historyczne raporty HIL poza repo są dowodami z chwili testu, a nie opisem
aktualnego BIN lub stanowiska.
