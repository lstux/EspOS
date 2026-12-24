#!/usr/bin/env bash
# Assembles the web flasher in _site/: site/, the boards packaged in dist/ and esp-web-tools. Needs npm.
set -euo pipefail
cd "$(dirname "$0")/.."

rm -rf _site
cp -r site _site
for id in $(grep -o '"id": "[^"]*"' site/devices.json | cut -d'"' -f4); do
    [ -f "dist/$id/manifest.json" ] || { echo "dist/$id is missing: run tools/package.py $id" >&2; exit 1; }
    cp -r "dist/$id" "_site/$id"
done

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
npm install --prefix "$tmp" --no-save --ignore-scripts esp-web-tools@10.5.2 >/dev/null
cp -r "$tmp/node_modules/esp-web-tools/dist/web" _site/esp-web-tools
cp "$tmp/node_modules/esp-web-tools/LICENSE" _site/esp-web-tools/ 2>/dev/null || true
echo "Ready in _site/"
