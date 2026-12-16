#!/bin/bash
# updates.nulph.dev's nginx site (tools/server/nginx/updates-nulph-dev) on the build host, with sudo (the owner's leave,
# 2026-12-16, for this site alone). The site file and its link; `nginx -t`, and the reload only if it passes (a
# failing test takes the new site out again, the other sites untouched); then the site asked over HTTPS.
set -e
here=$(cd "$(dirname "$0")" && pwd)
site=updates-nulph-dev
avail=/etc/nginx/sites-available/$site
enabled=/etc/nginx/sites-enabled/$site
sudo install -m 644 "$here/nginx/$site" "$avail"
sudo ln -sfn "$avail" "$enabled"
if ! sudo nginx -t; then
    sudo rm -f "$enabled"
    echo "install-nginx: nginx -t failed: $site taken out again, nginx not reloaded" >&2
    exit 1
fi
sudo systemctl reload nginx
sleep 1
curl -sS --max-time 10 https://updates.nulph.dev/glos/hello.txt
code=$(curl -s -o /dev/null -w '%{http_code}' --max-time 10 -X POST --data 'x' https://updates.nulph.dev/glos/report)
echo "install-nginx: a non-report POSTed over HTTPS: $code (400 wanted)"
