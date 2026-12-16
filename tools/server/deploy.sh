#!/bin/bash
# The report receiver and the updates' folder on the build host (docs/v1/update-plan.md 6): its tests first, then the
# program copied to /srv/bulk/glos-server/bin, the user service installed and (re)started, and asked over 127.0.0.1.
# No root: the nginx site is tools/server/install-nginx.sh's.
set -e
here=$(cd "$(dirname "$0")" && pwd)
base=/srv/bulk/glos-server
python3 "$here/test_reportd.py" > /dev/null || { echo "deploy: the receiver's tests failed" >&2; exit 1; }
mkdir -p "$base/bin" "$base/updates/stable" "$base/updates/testing" "$base/updates/releases"
mkdir -p -m 700 "$base/reports"
chmod 755 "$base" "$base/bin" "$base/updates" "$base/updates/stable" "$base/updates/testing" "$base/updates/releases"
install -m 755 "$here/glos_reportd.py" "$here/reports.py" "$base/bin/"
[ -f "$base/updates/hello.txt" ] || echo "GLOS updates (updates.nulph.dev)" > "$base/updates/hello.txt"
chmod 644 "$base/updates/hello.txt"
mkdir -p ~/.config/systemd/user
install -m 644 "$here/glos-reportd.service" ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now glos-reportd.service
systemctl --user restart glos-reportd.service
sleep 1
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST --data 'x' http://127.0.0.1:8470/glos/report)
[ "$code" = 400 ] || { echo "deploy: the receiver answered $code, not 400, to a non-report" >&2; exit 1; }
echo "deploy: glos-reportd running on 127.0.0.1:8470; reports in $base/reports; updates from $base/updates"
