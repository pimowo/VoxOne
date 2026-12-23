# Bridge executor B2.2 — kontrakt offline

Stan: **POLICY/MOCK PASS; DEPLOYMENT BLOCKED**. Ten kod nie jest zainstalowany na
bridge i nie jest podłączony do produkcyjnych poleceń ROM/SPIFFS.

## Podział odpowiedzialności

- DEV-VM: prywatny rejestr, wybór profilu/roli, obraz i jego SHA, odczyt tablicy
  partycji, zatwierdzenie przez operatora oraz podpisanie dokładnych bajtów planu
  kluczem SSH Ed25519. Moduł `scripts/bridge_plan_issue.py` buduje i sprawdza
  plan, ale go nie podpisuje i nie zastępuje zgody operatora.
- Bridge: `scripts/bridge_executor.py` weryfikuje kanoniczny plan i podpis
  SSH (`voxone-bridge-executor-v1`, principal `voxone-dev-vm`). Nie otrzymuje
  całego rejestru ani klucza prywatnego. Akceptuje wyłącznie `write_app` dla
  `app0`/`app1` przy stałym layoutcie partycji, obrazie i tablicy o zgodnym SHA.
  Obecny CLI udostępnia tylko `validate-plan` i `status`; wykonanie produkcyjne
  pozostaje celowo niedostępne do czasu odrębnego etapu wdrożenia.

## Sekwencja wykonania przygotowana do integracji

1. Sprawdzenie podpisu, okresu ważności, obrazu i zakresu; atomowe zajęcie ID
   operacji oraz wyłączna blokada wykonawcy.
2. Porównanie `by-id` i aliasu z tym samym urządzeniem oraz VID/PID/serial przez
   sysfs i udev. Otwarcie jednego połączenia ROM bez resetu i stubu; porównanie
   deskryptora otwartego portu z wcześniej sprawdzonym urządzeniem, chipu i MAC.
3. Odczyt tablicy partycji, ponowna kontrola portu, trwały zapis `UNKNOWN`
   *przed* pierwszą potencjalną zmianą Flash. Jeden zapis i readback w tej samej
   sesji. `PASS` wyłącznie po zgodnym SHA readbacku i potwierdzonej łączności.
4. Każde ID pozostaje zużyte także po błędzie. `UNKNOWN` wymaga odczytu statusu
   i osobnej diagnostyki; nie uruchamia automatycznego ponowienia.

## Bramki przed aktywacją

- Dostarczyć i zweryfikować na bridge podpisany pakiet kodu, lokalny klucz
  *publiczny* uprawnionego wystawcy, właściciela plików i przypięty SHA całego
  runtime esptool. Nie przyjmować ścieżek do allowed-signers ani runtime od
  żądającego zapisu. Przetestować prawdziwe API esptool 4.11 w jednej sesji
  poza działającymi urządzeniami, łącznie z licznikiem prób zapisu ustawionym
  na jeden. Zweryfikować trwałość dziennika na właściwym systemie plików.
- Zintegrować `rom_flash_recovery.py` oraz `spiffs_usb_recovery.py` jako klientów
  adaptera bez zmiany istniejących manifestów i powiązań SHA. Odrębny tryb i
  osobna zgoda są potrzebne dla SPIFFS; obecny adapter go odrzuca. Narzędzia
  `m0_flash_backup.py` i pakiet `m0_preflight_bundle.py` wymagają aktualizacji
  zależności przed nową sesją ROM.
- Wycofać stare kopie narzędzi na bridge z zatwierdzonego workflow. Użytkownik
  bridge ma obecnie grupę `dialout` i uprawnienia `sudo`; realna blokada
  bezpośredniego esptool wymaga osobnego etapu administracyjnego (konto/ACL lub
  usługa z ograniczonym dostępem do portów). Sam podpisany plan nie zatrzyma
  użytkownika, który może uruchomić stary skrypt bez adaptera.
- Próby podmiany aliasu, reenumeracji i rozłączenia SSH należy powtórzyć w
  kontrolowanym HIL bez zapisu, a następnie w osobno autoryzowanym teście zapisu.

`tools/verify.ps1` nie obejmuje nowych modułów i nie zmieniono jego zależności;
testy B2.2 są osobnym offline gate. Publiczny rejestr i archiwa historyczne
pozostają bez zmian.
