#!/usr/bin/env bash
# Makes the certificates for the HTTPS test: an authority that the qemu_s3 firmware trusts, and a server at
# 10.0.2.2, which is the computer seen from the emulator. Run it before `tools/build.sh os qemu_s3`. They are not kept in git.
set -euo pipefail
cd "$(dirname "$0")"
[ -f ca.pem ] && [ -f server.pem ] && exit
key=(-newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes)
openssl req -x509 "${key[@]}" -keyout ca.key -out ca.pem -days 3650 -subj "/CN=EspOS tests" -addext basicConstraints=critical,CA:true 2>/dev/null
openssl req "${key[@]}" -keyout server.key -out server.csr -subj "/CN=10.0.2.2" 2>/dev/null
openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 3650 \
    -extfile <(echo "subjectAltName=IP:10.0.2.2") -out server.pem 2>/dev/null
rm -f ca.key ca.srl server.csr
