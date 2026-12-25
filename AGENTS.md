# Zasady pracy z VoxOne

- Przed każdym zadaniem przeczytaj `docs/TODO.md`; jest to jedyna kanoniczna lista zadań projektu.
- Nie twórz dodatkowych list TODO ani roadmap w innych plikach. Dodawaj nowe prace do `docs/TODO.md`.
- Po ukończeniu i odpowiedniej weryfikacji usuń wykonane zadanie z TODO; przy częściowym wykonaniu zostaw wyłącznie niewykonaną część.
- Nie usuwaj zadania wymagającego testu sprzętowego tylko dlatego, że build przeszedł. Przed zakończeniem pracy sprawdź, czy TODO odpowiada rzeczywistemu stanowi projektu, i opisz w raporcie zmiany w TODO.
- `reference/` jest tylko do odczytu. Nie modyfikuj jej.
- Nie commituj, nie taguj ani nie pushuj bez wyraźnego polecenia użytkownika.
- Jedyna gałąź to `main`: commity, tagi i push wyłącznie z `main`, bez force i bez przepisywania historii. Ważny checkpoint: zielone testy, wpis w `CHANGELOG.md`, podbicie `VERSION` (`x.y.z`), tag, push `main` + tag — według [docs/gen2/VERSIONING.md](docs/gen2/VERSIONING.md).
- Techniczny checkpoint nie zmienia `VERSION`. Preferuj małe etapy zamiast szerokich refaktorów.

## Stanowisko HIL

- Kanoniczną normą funkcjonalną jest [docs/VOXONE_SPEC.md](docs/VOXONE_SPEC.md); inwentarz stanowiska, granice upoważnienia i procedurę testów opisuje [docs/HIL_LAB.md](docs/HIL_LAB.md).
- Raspberry Pi `voxone-bridge` zapewnia dostęp do DIN0/S0/M0/L0 i ich VoxOneBT bez ręcznego przepinania. Do urządzeń zawsze używaj istniejących aliasów `/dev/voxone/*` z `docs/HIL_LAB.md`; nie zastępuj ich `/dev/ttyACM*` lub `/dev/ttyUSB*` ani nie zmieniaj mapowania bez wykrycia rzeczywistego problemu. Przed programowaniem potwierdź zgodność aliasu z fizycznym urządzeniem i profilem; sama obecność portu nie jest wynikiem HIL.
- Właściciel zezwala na kontrolowane flashowanie i automatyczny HIL dopiero po zamknięciu wymaganych poprawek i zweryfikowaniu kompletu obrazów danego RC, według bramek w `docs/HIL_LAB.md`. Nie obejmuje to eksperymentów destrukcyjnych ani niezweryfikowanych obrazów.
