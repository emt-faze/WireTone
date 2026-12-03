#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
bash ios/build.sh iphonesimulator
device=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
groups=json.load(sys.stdin)["devices"]
phones=[d for k in reversed(sorted(groups)) if ".iOS-" in k for d in groups[k] if d["name"].startswith("iPhone")]
print(next((d["udid"] for d in phones if "Pro" in d["name"] and "Max" not in d["name"]),phones[0]["udid"]))
')
xcrun simctl boot "$device"
xcrun simctl bootstatus "$device" -b
xcrun simctl install "$device" build/ios-simulator/Payload/WireTone.app
xcrun simctl launch "$device" io.wiretone.receiver
python3 - <<'PY'
import socket, time
for _ in range(90):
    try:
        with socket.create_connection(("127.0.0.1",47360),timeout=1) as peer:
            with peer.makefile("rb") as response:
                assert response.read(4)==b"WTR1"
        break
    except ConnectionRefusedError:
        time.sleep(.5)
else:
    raise SystemExit("Receiver did not start")
time.sleep(1)
PY
xcrun simctl io "$device" screenshot build/ios-simulator/WireTone-iPhone.png
