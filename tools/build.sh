#!/usr/bin/env bash
# Build TempoSlice's .elemod against the elekloader named in ELEKLOADER, with
# the core and smpl-machines from the same checkout, then lint it and check
# that the three combine. Needs the m68k cross toolchain (docs/ADAPTING.md
# in elekloader) and your stock Analog Rytm MKII OS 1.74 .syx, which is
# never committed.
#
#   tools/build.sh /path/to/Analog-Rytm_MKII_OS1.74.syx [--patch OUT.syx VERSION]
#
# Output in out/: core-*.elemod, smpl-machines-*.elemod, temposlice-*.elemod
# (and with --patch a test .syx, with out/analog-rytm-mk2.lock.json kept
# for the next build).
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
stock="$(realpath "${1:?usage: tools/build.sh STOCK.syx [--patch OUT.syx VERSION]}")"
shift
repo=$(awk '$1=="repo"{print $2}' "$here/ELEKLOADER")
branch=$(awk '$1=="branch"{print $2}' "$here/ELEKLOADER")
el="${ELEKLOADER_DIR:-$here/.elekloader}"
if [ ! -d "$el/.git" ]; then
    git clone --depth 20 --branch "$branch" "$repo" "$el"
else
    git -C "$el" fetch --depth 20 origin "$branch"
    git -C "$el" checkout -q --detach FETCH_HEAD
fi
echo "elekloader: $(git -C "$el" log --oneline -1)"
out="$here/out"
mkdir -p "$out"
export PYTHONPATH="$el${PYTHONPATH:+:$PYTHONPATH}"
py() { (cd "$el" && python3 "$@"); }
py -m elekloader.sdk.build "$el/mods/core-ar2" --stock "$stock" --out "$out/" | head -1
py -m elekloader.sdk.build "$el/mods/smpl-machines" --stock "$stock" --out "$out/" | head -1
py -m elekloader.sdk.build "$here" --stock "$stock" --out "$out/" | head -2
core=$(ls -t "$out"/core-*.elemod | head -1)
smpl=$(ls -t "$out"/smpl-machines-*.elemod | head -1)
gs=$(ls -t "$out"/temposlice-*.elemod | head -1)
py -m elekloader.lint "$gs" --stock "$stock" --with "$core" --with "$smpl"
if [ "${1:-}" = "--patch" ]; then
    target="$(realpath -m "$2")"
    mkdir -p "$(dirname "$target")"
    py -m elekloader.patch --stock "$stock" --mod "$core" --mod "$smpl" --mod "$gs" \
        --out "$target" --version "$3" --lockfile "$out/analog-rytm-mk2.lock.json"
else
    py -m elekloader.patch --stock "$stock" --mod "$core" --mod "$smpl" --mod "$gs" --check
fi
for f in "$gs"; do echo "sha256 $(sha256sum "$f" | cut -d' ' -f1)  $(basename "$f")"; done
