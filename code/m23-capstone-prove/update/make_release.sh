#!/usr/bin/env bash
# Makes a signed release: the program, its manifest and the signature of the manifest. Runs where the
# private key is. Everything in FOLDER may be published; the key must not be in there.
#   make_release.sh KEY.pem VERSION PROGRAM BASE_URL FOLDER
#   make_release.sh ~/sentinel-keys/update-key.pem 1.3.0 sentinel http://192.168.1.20:8000 release
set -euo pipefail
[ $# = 5 ] || { echo "usage: make_release.sh KEY.pem VERSION PROGRAM BASE_URL FOLDER" >&2; exit 2; }
key=$1 version=$2 program=$3 url=$4 folder=$5
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "a version looks like 1.2.3" >&2; exit 2; }
# nk::http_get refuses more than 1 MiB. Better to find that out here than on the device.
size=$(wc -c < "$program")
[ "$size" -le 1048576 ] || { echo "$program has $size bytes, the device takes 1048576. Build it with -O2 -s." >&2; exit 1; }

mkdir -p "$folder"
cp "$program" "$folder/sentinel-$version"
hash=$(openssl dgst -sha256 -r "$folder/sentinel-$version" | cut -d ' ' -f 1)
printf '{"version":"%s","sha256":"%s","url":"%s/sentinel-%s"}' "$version" "$hash" "$url" "$version" \
  > "$folder/manifest.json"
openssl pkeyutl -sign -rawin -inkey "$key" -in "$folder/manifest.json" -out "$folder/manifest.json.sig"
echo "release $version is in $folder: $size bytes, manifest signed"
