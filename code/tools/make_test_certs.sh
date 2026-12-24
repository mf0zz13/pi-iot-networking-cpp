#!/usr/bin/env bash
# Make throw-away certificates for TLS tests. NOT for a real device: the keys have
# no passphrase and the CA key is left next to everything else.
#   ./make_test_certs.sh DIR
#
#   ca.pem ca.key                 our private certificate authority
#   server.pem server.key         good server: localhost, 127.0.0.1
#   client.pem client.key         good client: common name sentinel-01
#   wrong-ca.pem                  an authority that signed none of these
#   expired.pem expired.key       right name, right CA, but ended in 2020
#   wronghost.pem wronghost.key   right CA, valid dates, issued to wrong.example
set -euo pipefail
mkdir -p "${1:?usage: make_test_certs.sh DIR}"
cd "$1"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# openssl prints progress chatter on stderr; show it only when something fails.
quiet() { "$@" 2>"$work/log" || { cat "$work/log" >&2; exit 1; }; }

new_key() {  # new_key FILE — elliptic-curve keys: small, and quick to make on a Pi
  quiet openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out "$1"
  chmod 600 "$1"
}

new_ca() {  # new_ca CERT KEY NAME — a CA signs its own certificate
  new_key "$2"
  quiet openssl req -x509 -new -key "$2" -days 3650 -subj "/CN=$3" -out "$1" \
    -addext "keyUsage=critical,keyCertSign,cRLSign"
}

new_cert() {  # new_cert BASE COMMON_NAME USAGE ALT_NAMES [START END]
  local base=$1 name=$2 usage=$3 names=$4 start=${5:-} end=${6:-}
  new_key "$base.key"
  quiet openssl req -new -key "$base.key" -subj "/CN=$name" -out "$work/request.pem"
  : >"$work/index.txt"
  cat >"$work/ca.cnf" <<CONFIG
[ca]
default_ca = test_ca
[test_ca]
database = $work/index.txt
new_certs_dir = $work
rand_serial = yes
default_md = sha256
default_days = 3650
policy = any_name
x509_extensions = extensions
[any_name]
commonName = supplied
[extensions]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = $usage
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = $names
CONFIG
  # "openssl ca" rather than "openssl x509 -req": it can set dates in the past.
  quiet openssl ca -batch -notext -config "$work/ca.cnf" -cert ca.pem -keyfile ca.key \
    ${start:+-startdate "$start"} ${end:+-enddate "$end"} \
    -in "$work/request.pem" -out "$base.pem"
}

new_ca ca.pem ca.key "netkit test CA"
new_ca wrong-ca.pem "$work/wrong-ca.key" "some other CA"
new_cert server localhost serverAuth "DNS:localhost,IP:127.0.0.1"
new_cert client sentinel-01 clientAuth "DNS:sentinel-01"
new_cert expired localhost serverAuth "DNS:localhost,IP:127.0.0.1" 20190101000000Z 20200101000000Z
new_cert wronghost wrong.example serverAuth "DNS:wrong.example"
echo "certificates written to $PWD"
