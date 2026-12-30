#!/usr/bin/env bash
# Sign Orlok.app away from a Mac, with rcodesign (the apple-codesign crate).
#
#   scripts/sign-mac-elsewhere.sh <Orlok.app> <signed copy to write> <certificate.p12> <password file>
#
# Gives the app the same identity as `codesign` does in scripts/package-mac.sh:
# macOS keeps permissions such as Accessibility for as long as an app has the same
# bundle ID and was signed with the same certificate.
set -euo pipefail
[ $# -eq 4 ] || { echo "usage: scripts/sign-mac-elsewhere.sh <Orlok.app> <signed copy> <certificate.p12> <password file>" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/brand.sh"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Read the certificate, never the key. Keychain exports need openssl's -legacy.
openssl pkcs12 -legacy -in "$3" -passin "file:$4" -clcerts -nokeys 2>/dev/null |
  openssl x509 -outform der -out "$work/cert.der"
leaf="$(sha1sum "$work/cert.der" | cut -c1-40)"

# identifier "<bundle ID>" and certificate leaf = H"<certificate>", in Apple's
# binary form, because rcodesign would name the root certificate instead.
word() { printf '%08x' "$1"; }
name="$(printf '%s' "$BRAND_BUNDLE_ID" | od -An -v -tx1 | tr -d ' \n')"
while [ $((${#name} % 8)) -ne 0 ]; do name="${name}00"; done
rule="$(word 1)$(word 6)$(word 2)$(word ${#BRAND_BUNDLE_ID})$name$(word 4)$(word 0)$(word 20)$leaf"
rule="fade0c00$(word $((8 + ${#rule} / 2)))$rule"
printf '%b' "$(printf '%s' "$rule" | sed 's/../\\x&/g')" > "$work/rule"

rcodesign sign --timestamp-url none --p12-file "$3" --p12-password-file "$4" \
  --entitlements-xml-file "$ROOT/assets/Switchblade.entitlements" \
  --code-requirements-file "$work/rule" "$1" "$2"
echo "Signed with certificate $leaf"
