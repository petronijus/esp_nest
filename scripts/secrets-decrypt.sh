#!/usr/bin/env bash
# Decrypt the SOPS-encrypted secrets of the private overlay into their
# gitignored plaintext file:
#
#   private/config/esphome-secrets.yaml.sops  -> esphome/secrets.yaml
#
# The age private key lives in 1Password (document "SOPS age key (dev repos)")
# and is fetched at runtime — it never touches disk in plaintext. A key that
# is already exported as SOPS_AGE_KEY is used as is. Requires the private
# overlay (esp_nest-private) cloned into ./private.
#
# A plaintext file that differs from the freshly decrypted content (an older
# decrypt, or local edits never folded back with secrets-edit.sh) is moved to
# the trash before it is replaced, never silently overwritten. Every plaintext
# target ends up mode 600, whether it was rewritten or already up to date.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077

KEY_ITEM="SOPS age key (dev repos)"
# encrypted source : plaintext target
PAIRS=(
  "private/config/esphome-secrets.yaml.sops:esphome/secrets.yaml"
)

command -v sops >/dev/null || { echo "sops not found — 'brew install sops age'"; exit 1; }

present=()
missing=()
for pair in "${PAIRS[@]}"; do
  if [ -f "${pair%%:*}" ]; then
    present+=("$pair")
  else
    missing+=("${pair%%:*}")
  fi
done

report_missing() {
  echo "Missing ${missing[*]} — clone the private overlay into ./private first"
  echo "(or pull it: cd private && git pull), then re-run."
}

if [ ${#present[@]} -eq 0 ]; then
  report_missing
  exit 1
fi

if [ -z "${SOPS_AGE_KEY:-}" ]; then
  command -v op >/dev/null || { echo "op (1Password CLI) not found"; exit 1; }
  key="$(op document get "$KEY_ITEM" 2>/dev/null)" \
    || { echo "Could not read '$KEY_ITEM' from 1Password."; exit 1; }
  SOPS_AGE_KEY="$(printf '%s\n' "$key" | grep '^AGE-SECRET-KEY')" \
    || { echo "'$KEY_ITEM' holds no AGE-SECRET-KEY line."; exit 1; }
  unset key
fi
export SOPS_AGE_KEY

# Move a file to the trash (freedesktop or macOS); fail if no trash exists.
trash_file() {
  if command -v gio >/dev/null; then
    gio trash -- "$1"
  elif command -v trash-put >/dev/null; then
    trash-put -- "$1"
  elif command -v trash >/dev/null; then
    trash "$1"
  else
    echo "No trash command (gio, trash-put, trash) to move the previous $1 to;"
    echo "move it away yourself and re-run."
    return 1
  fi
}

# Plaintext only ever exists in this private directory and in the targets.
tmp="$(mktemp -d "${XDG_RUNTIME_DIR:-${TMPDIR:-/tmp}}/esp_nest-secrets.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT

for pair in "${present[@]}"; do
  enc="${pair%%:*}"
  out="${pair#*:}"
  sops --input-type binary --output-type binary -d "$enc" > "$tmp/plain"
  if [ -f "$out" ] && cmp -s "$tmp/plain" "$out"; then
    echo "$out is up to date."
  else
    if [ -e "$out" ]; then
      trash_file "$out" || {
        echo "Could not move the previous $out (it differs from $enc) to the trash;"
        echo "it was left untouched."
        exit 1
      }
      echo "The previous $out differed from $enc and was moved to the trash."
    fi
    mv "$tmp/plain" "$out"
    echo "Wrote $out (gitignored)."
  fi
done

# umask only covers files this script creates; an older plaintext copy (or
# one whose .sops is missing in this run) may still be group/world readable.
for pair in "${PAIRS[@]}"; do
  out="${pair#*:}"
  if [ -f "$out" ]; then
    chmod 600 "$out"
  fi
done

if [ ${#missing[@]} -gt 0 ]; then
  report_missing
  exit 1
fi
