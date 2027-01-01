# GEN2 — Wi‑Fi: sieć domowa, AP konfiguracyjny i portal (M4e)

Dotyczy `main` od 2.0.10 (VOX-GEN2-24, wariant A zatwierdzony przez OWNERA). API:
[../GEN2_API.md](../GEN2_API.md) „Wi‑Fi i portal konfiguracji (M4e)”. Ekran: [UI_CORE.md](UI_CORE.md) §12.
Poza zakresem: mDNS, HTTPS, portal w internecie, OTA, konfiguracja enkoderem ([D045](../TODO.md#d045)).

## 1. Przepływ

1. **Brak zapisanej sieci** (pierwszy start, po factory reset): urządzenie skanuje pasmo 2,4 GHz
   (najwyżej 6 s), potem uruchamia tymczasowy AP `VoxOne-XXXX` (WPA2‑PSK/CCMP, najwyżej 2 klientów)
   na kanale najsilniejszej sieci. Na TFT pojawia się ekran **KONFIGURACJA WI‑FI** z nazwą AP,
   hasłem i adresem `http://192.168.4.1`; te same dane wypisuje natywna konsola USB (`NETSETUP`).
2. Telefon łączy się z AP. DHCP AP podaje DNS `192.168.4.1` i adres portalu (opcja 114, RFC 8910).
   Lokalny DNS odpowiada na każde zapytanie A adresem AP (AAAA bez odpowiedzi), a każda obca nazwa
   i ścieżka GET dostaje `302` na `http://192.168.4.1/` — telefon sam otwiera portal.
3. Portal pokazuje listę sieci (bez ukrytych, z siłą sygnału i zabezpieczeniem; Enterprise i WEP
   wyłączone), pole sieci ukrytej, hasło ukryte z „Pokaż hasło”, ostrzeżenie o sieci otwartej
   (wymaga potwierdzenia). Po „Połącz” urządzenie (AP+STA) próbuje tej sieci przy działającym AP.
4. **Błąd** (złe hasło, brak sieci, brak DHCP, przekroczony czas): nic nie jest zapisywane, portal
   wraca do formularza (złe hasło) albo do listy z opisem błędu.
5. **Sukces** = adres IP z DHCP. Dopiero wtedy konfiguracja jest zapisywana atomowo, portal pokazuje
   adres w sieci domowej, a AP znika po „Zakończ” (2 s) albo po 20 s. Dalej istniejący przepływ:
   kod SETUP konta na TFT/USB, a przy istniejącym koncie ekran PLAYER.
6. Kolejne starty łączą się z zapisaną siecią automatycznie.

Zalogowany administrator zmienia sieć w panelu WWW („Sieć”): skan, wybór, hasło (puste = bez zmian
dla tej samej sieci). Urządzenie trzyma starą sieć do chwili, gdy nowa da adres; w przeciwnym razie
wraca do starej (rollback) i pokazuje błąd przy polu. Nowa sieć oznacza zwykle nowy adres IP:
panel śledzi zmianę, a po jej utracie podpowiada odczyt adresu z wyświetlacza.

## 2. Stany (`net::NetState`) i czasy

| Stan | Znaczenie |
|---|---|
| `unconfigured` | brak sieci; skan przed AP |
| `connecting` | próba zapisanej sieci (także zmiana z panelu w toku) |
| `online` | adres IP w sieci domowej |
| `retrying` | utrata sieci albo pauza między próbami startowymi; bez portalu |
| `provisioning_ap` | AP konfiguracyjny i portal (`reason`: `no_config`, `saved_failed`, `config_rejected`) |
| `failed` | sterownik albo AP nie wystartował; ponowienie co 30 s |

Błędy (`error`): `none`, `wrong_password`, `not_found`, `timeout`, `no_dhcp`, `connect_failed`,
`config_rejected`, `storage_failed`, `ap_failed`, `driver_failed`, `lost`.
Powody rozłączenia ze sterownika: 15/204/202/14 → `wrong_password`; 201/210/211/212 → `not_found`;
8 (własne rozłączenie) pomijane; reszta → ponowienie w oknie próby, a po oknie `connect_failed`.

Czasy (`WifiTiming`, domyślne): okno próby 20 s, w tym DHCP 12 s; start z zapisaną siecią: 3 próby
co 5 s, potem **awaryjny AP** (`saved_failed`, błąd zostaje w stanie; zapis nie jest zmieniany);
z awaryjnego AP ponowienie zapisanej sieci co 120 s, tylko gdy do AP nikt nie jest podłączony.
W trakcie pracy utrata sieci = `retrying` z krokiem 0, 1, 2, 5, 5… s, bez portalu. Limit prób
z portalu/panelu: 5 na 60 s (`429`), skan najwyżej co 4 s (wynik do 24 sieci, najsilniejsza kopia
SSID, posortowane po RSSI).

## 3. Dane uwierzytelniające — gdzie leżą

- **Sieć domowa**: wyłącznie plik `/voxone/wifi.cfg` na partycji GEN2 (LittleFS). Format VXWF v1:
  nagłówek 16 B (`VXWF`, wersja 1, długość nagłówka 16, długość treści, CRC32 po bajtach 0–11
  nagłówka i treści), treść `u8 długość SSID, SSID, u8 długość hasła, hasło` (najwyżej 98 B).
  Zapis: `wifi.cfg.tmp` → odczyt kontrolny → `rename`. Zwykły odczyt nigdy nie pisze.
  Uszkodzony plik (magia, wersja, CRC, długość, niepoprawne dane) = bezpieczny stan „brak sieci”
  (`provisioning_ap`, `config_rejected`), bez paniki; plik zostaje na miejscu jako dowód, a
  pierwszy udany zapis przenosi go do `wifi.cfg.rejected`.
- **Hasło jest przechowywane jawnie.** WPA2‑PSK wymaga hasła (albo PSK wyliczonego z SSID), więc
  nie da się go haszować jak hasła konta. Partycja GEN2 i flash **nie są szyfrowane**: kto ma
  fizyczny dostęp do flasha (USB/JTAG, odczyt kości), odczyta hasło Wi‑Fi tak jak inne dane GEN2
  ([GEN2_API.md](../GEN2_API.md) „Magazyn”). Usunięcie: factory reset kasuje całą partycję razem
  z `wifi.cfg` (linia `RESET … wifi=removed`).
- **Sterownik Wi‑Fi bez NVS**: `nvs_enable=0` i `esp_wifi_set_storage(WIFI_STORAGE_RAM)` —
  poświadczenia są tylko w RAM sterownika, nic nie trafia do `nvs.net80211`. Jedyny wpis NVS, który
  może się zmienić, to `phy/cal_data` (kalibracja radia w IDF). Linia startowa: `NETCFG load=…
  reason=… saved=0|1 storage=ram_driver nvs=off`.
- **Hasło AP**: 12 małych liter bez `i`, `l`, `o` (ok. 54 bity) z `esp_fill_random` przy włączonym
  radiu (losowanie z odrzuceniem, bez obciążenia modulo), nowe przy każdej sesji AP; sufiks nazwy
  4 znaki z `A–Z` i `2–9` bez `I`/`O`. Tylko RAM, nigdy nie zapisywane, zerowane po zamknięciu AP.
  Widoczne wyłącznie na TFT (ekran KONFIGURACJA WI‑FI, grupy po 4 znaki) i na natywnej konsoli USB
  (`NETSETUP ap_ssid=… ap_password=… portal=http://192.168.4.1/ channel=…` przy każdej nowej
  sesji AP i co 60 s). Pakiety HIL redagują tę linię; zrzut ekranu NET_SETUP nie trafia do pakietu.
- **Nigdzie indziej**: API, WebSocket, portal i logi nigdy nie zwracają hasła (zapisanego,
  wpisanego ani AP). SSID nie jest tajemnicą (API i panel je pokazują), ale logi konsoli go nie
  zawierają (`NET …`, `NETSTAT …` podają tylko id stanów, kanał i liczniki). Bufory z hasłem
  (ciało żądania, JSON, kopie) są zerowane po użyciu. Obraz bench nadal przyjmuje `VXWIFI1`
  (dane stanowiska tylko w RAM, `bench=1`, niezapisywane).

## 4. Portal i zabezpieczenia

- Dostępny tylko w `provisioning_ap` i tylko dla żądania, które przyszło na adres AP
  (`HttpRequest.local` = 192.168.4.1). Z AP nie ma dostępu do reszty API, panelu, WebSocket,
  konta, stacji, ustawień, restartu ani OTA (`404`). W sieci domowej ścieżek portalu nie ma.
- `Host` musi być `192.168.4.1` (ochrona przed DNS rebinding): inaczej GET/HEAD → `302`, reszta
  `403 host_mismatch`. POST wymaga tokenu portalu `X-CSRF-Token` (16 B losowych, nowy na każdą sesję
  AP, podawany w `GET /api/v2/onboarding`), `Origin` równego `http://192.168.4.1` (gdy jest) i
  `Sec-Fetch-Site` `same-origin`/`none`. Ciało: `connect` tylko JSON do 512 B, `scan`/`finish` do 64 B.
  Odpowiedzi: `Cache-Control: no-store`, `nosniff`, CSP `default-src 'none'` + własne pliki,
  `Referrer-Policy: no-referrer`.
- Frontend `web/portal/` (osobny od panelu, po polsku, bez CDN, tylko `textContent`): hasło tylko
  w polu formularza i w ciele żądania; nigdy w URL, `localStorage`/`sessionStorage`/cookies ani
  konsoli przeglądarki; pole czyszczone po wysłaniu i przy `pagehide`.
- Walidacja (portal, panel i urządzenie jednakowo): SSID 1–32 bajty UTF‑8 bez znaków sterujących
  C0/C1/DEL i bez niepoprawnych sekwencji; hasło puste (sieć otwarta, w panelu `open:true`),
  8–63 drukowalne znaki ASCII albo 64 cyfry hex.

## 5. Moduły i testy

- `firmware/net/wifi_config` — walidacja, format VXWF, `WifiConfigStore` (host: `test/test_wifi`).
- `firmware/net/wifi_manager` — czysta maszyna stanów z portem `WifiPort` (sterownik) i
  wstrzykiwanym zegarem; cała logika prób, AP, rollbacku i limitów (host: `test/test_wifi`).
- `firmware/net/wifi_esp` — port ESP-IDF: AP+STA, kolejka zdarzeń sterownika opróżniana w pętli
  pod blokadą API, lokalny DNS (zadanie 3 KiB, rdzeń 0, tylko na adresie AP), `linkUp()` bez
  blokady dla zadania audio.
- `firmware/net/captive_dns` — odpowiedzi DNS (host: `test/test_wifi`).
- `firmware/api/network_api` — portal i zasoby administratora.
- Host: `test/http/test_wifi_http.py` (serwer hosta `--wifi 1`, symulowany sterownik, AP na
  127.0.0.2), `test/js/network.test.mjs`, `test/web/wifi_chromium.test.mjs`.
- HIL L0: [HIL_LAB.md](../HIL_LAB.md); fizyczny telefon, router i odczyt TFT — OWNER.
