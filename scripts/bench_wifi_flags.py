"""Lab-only Wi-Fi credentials for voxone-bench as compiler flags (PlatformIO dynamic build flag).

Taken from the environment of the build (VOXONE_BENCH_WIFI_SSID / VOXONE_BENCH_WIFI_PSK) and
never written to the repository. An image built with them contains the credentials: do not
copy it into evidence packages (scripts/build_id.py marks such builds with "-wifi").
Without the variables nothing is printed and the image starts without network.
"""

import os
import re
import sys

SAFE = re.compile(r"^[A-Za-z0-9._@+-]{1,63}$")


def main() -> int:
    ssid = os.environ.get("VOXONE_BENCH_WIFI_SSID", "")
    psk = os.environ.get("VOXONE_BENCH_WIFI_PSK", "")
    if not ssid:
        return 0
    if not SAFE.match(ssid) or not SAFE.match(psk):
        print("bench_wifi_flags: credentials must match " + SAFE.pattern, file=sys.stderr)
        return 1
    print(f'-DVOXONE_BENCH_WIFI_SSID=\\"{ssid}\\" -DVOXONE_BENCH_WIFI_PSK=\\"{psk}\\"')
    return 0


if __name__ == "__main__":
    sys.exit(main())
