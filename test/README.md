# Testy GEN2

Kanoniczny rejestr testów to [`manifest.json`](manifest.json). Każdy plik w `test/` jest w nim
zapisany jako test (z kategorią `area` i bramą `gate`) albo jako plik pomocniczy (`support`).
Bramę uruchamia:

```sh
python3 -I scripts/gen2_tests.py [--log-dir DIR] [--json OUT]
```

Runner:
- przerywa pracę, gdy znajdzie plik testowy spoza manifestu albo wpis bez pliku;
- uruchamia suite'y Unity we wszystkich ABI z `abis`, czyli `native` (char ze znakiem) i
  `native-uchar` (`-funsigned-char`, jak na xtensa), zawsze z ASan i UBSan;
- testy HTTP, Node i Chromium wykonuje na serwerze hosta `support/host_api_server.cpp`, który
  używa routera API i zasobów WWW z firmware, w obu ABI;
- pomija test wyłącznie z jawnym `skip` i powodem w manifeście albo przy braku narzędzia (Node,
  Chromium); każde pominięcie pojawia się w podsumowaniu jako `SKIP` z przyczyną.

Testy z bramą `hil` (`test/device/*`) działają na L0. Buduje się je poleceniem
`pio test -e voxone-bench --without-uploading --without-testing`, wgrywa przez mostek HIL, a
wynik odczytuje z konsoli USB (`DEVTEST result=…`).

Testy GEN1 (125) i bramka G1–G7 pozostają na tagu `gen1-r11c-hw07`. Manifest przyjmie je
później jako kolejne wpisy z własnym `area`.
