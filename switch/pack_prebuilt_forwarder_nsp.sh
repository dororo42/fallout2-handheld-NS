#!/bin/sh
# Pack the GitHub Actions prebuilt NSP forwarder sections (forwarder-exefs/) into
# an installable .nsp on YOUR computer, using hacBrewPack and YOUR OWN prod.keys.
#
# No compiler, no devkitPro and no nacptool are needed on your computer.
# Your keys file is only read by hacBrewPack; it is NEVER copied, printed or uploaded.
#
# Usage:
#   sh pack_prebuilt_forwarder_nsp.sh /path/to/prod.keys [forwarder-exefs目录] [输出目录]
# Env overrides:
#   HACBREWPACK=/path/to/hacBrewPack   (if hacBrewPack is not on PATH)
#   KEYGENERATION=8                   (default 8 = firmware 7.0.0+ incl. 19.1.0)
set -eu

if [ "$#" -lt 1 ]; then
    echo "Usage: sh $0 /path/to/prod.keys [forwarder-exefs dir] [output dir]" >&2
    exit 2
fi

KEYS="$1"
HERE="$(cd "$(dirname "$0")" && pwd)"
PREBUILT="${2:-$HERE/forwarder-exefs}"
OUT="${3:-$HERE/nsp-out}"

if [ ! -f "$KEYS" ]; then
    echo "ERROR: keys file not found: $KEYS" >&2
    exit 1
fi
for req in exefs/main exefs/main.npdm control/control.nacp control/icon_AmericanEnglish.dat; do
    if [ ! -f "$PREBUILT/$req" ]; then
        echo "ERROR: missing prebuilt forwarder section: $PREBUILT/$req" >&2
        exit 1
    fi
done

HBP="${HACBREWPACK:-}"
if [ -z "$HBP" ]; then
    if command -v hacBrewPack >/dev/null 2>&1; then
        HBP="hacBrewPack"
    elif command -v hacbrewpack >/dev/null 2>&1; then
        HBP="hacbrewpack"
    else
        echo "ERROR: hacBrewPack not found on PATH; set HACBREWPACK=/path/to/hacBrewPack" >&2
        exit 1
    fi
fi

KG="${KEYGENERATION:-8}"
mkdir -p "$OUT"
OUT_ABS="$(cd "$OUT" && pwd)"
TMPD="$(mktemp -d "${TMPDIR:-/tmp}/f2-nsp-pack.XXXXXX")"
trap 'rm -rf "$TMPD"' EXIT INT TERM

# Silence stdout/stderr lines that contain key material or hex key strings from hacBrewPack.
"$HBP" -k "$KEYS" \
    --exefsdir "$PREBUILT/exefs" \
    --controldir "$PREBUILT/control" \
    --noromfs --nologo \
    --keygeneration "$KG" \
    --nspdir "$OUT_ABS" \
    --ncadir "$TMPD/nca" \
    --tempdir "$TMPD/tmp" \
    --backupdir "$TMPD/backup" > "$TMPD/hbp.log" 2>&1 || {
        grep -viE 'key|^[0-9a-fA-F]{32,}' "$TMPD/hbp.log" | tail -n 20 >&2 || true
        echo "ERROR: hacBrewPack failed (log cleaned up with temp dir)" >&2
        exit 1
    }

NSP_PATH="$OUT_ABS/01f2a11ce7f2a100.nsp"
if [ ! -s "$NSP_PATH" ]; then
    echo "ERROR: expected NSP output not produced: $NSP_PATH" >&2
    exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
    (cd "$OUT_ABS" && sha256sum "$(basename "$NSP_PATH")" > "$(basename "$NSP_PATH").sha256")
elif command -v shasum >/dev/null 2>&1; then
    (cd "$OUT_ABS" && shasum -a 256 "$(basename "$NSP_PATH")" > "$(basename "$NSP_PATH").sha256")
fi

echo "OK: $NSP_PATH"
