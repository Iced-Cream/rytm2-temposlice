#!/usr/bin/env bash
# The timing twin of a build (never a release build): smpl-machines with
# -DSMPL_MEASURE and TempoSlice with -DGS_MEASURE, which time the gate, each
# engine call, the pre-arm and the trig paths with DMA timer 0 and keep the
# numbers in RAM (smpl_cost, gs_cost; their addresses are in the .syx's
# map). The core is the plain build's.
#
#   tools/build-twin.sh STOCK.syx OUT.syx VERSION
#
# Run tools/build.sh first: it fetches elekloader and builds the core. Output
# in out/twin/. The plain build's lockfile is copied, never written back.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
stock="$(realpath "$1")"; target="$(realpath -m "$2")"; version="$3"
el="${ELEKLOADER_DIR:-$here/.elekloader}"
out="$here/out"; tw="$out/twin"; work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$tw" "$(dirname "$target")"
export PYTHONPATH="$el${PYTHONPATH:+:$PYTHONPATH}"
py() { (cd "$el" && python3 "$@"); }
flag() {  # flag DIR -DNAME: a copy of the mod with one more cflag
    cp -r "$1" "$work/$(basename "$1")"
    python3 - "$work/$(basename "$1")/mod.json" "$2" <<'PY'
import json, sys
p, f = sys.argv[1:]
m = json.load(open(p))
m.setdefault("cflags", []).append(f)
json.dump(m, open(p, "w"), indent=1)
PY
}
flag "$el/mods/smpl-machines" -DSMPL_MEASURE
mkdir -p "$work/temposlice"
cp -r "$here/src" "$here/mod.json" "$work/temposlice/"
python3 - "$work/temposlice/mod.json" <<'PY'
import json, sys
m = json.load(open(sys.argv[1]))
m.setdefault("cflags", []).append("-DGS_MEASURE")
json.dump(m, open(sys.argv[1], "w"), indent=1)
PY
py -m elekloader.sdk.build "$work/smpl-machines" --stock "$stock" --out "$tw/" | head -1
py -m elekloader.sdk.build "$work/temposlice" --stock "$stock" --out "$tw/" | head -1
core=$(ls -t "$out"/core-*.elemod | head -1)
smpl=$(ls -t "$tw"/smpl-machines-*.elemod | head -1)
gs=$(ls -t "$tw"/temposlice-*.elemod | head -1)
cp "$core" "$tw/"
cp "$out/analog-rytm-mk2.lock.json" "$tw/analog-rytm-mk2.lock.json"
py -m elekloader.lint "$gs" --stock "$stock" --with "$core" --with "$smpl" | tail -1
py -m elekloader.patch --stock "$stock" --mod "$core" --mod "$smpl" --mod "$gs" \
    --out "$target" --version "$version" --lockfile "$tw/analog-rytm-mk2.lock.json" | tail -2
python3 - "$target.map.json" <<'PY'
import json, sys
m = json.load(open(sys.argv[1]))
for k in sorted(m):
    if k.split(":")[-1] in ("smpl_cost", "gs_cost"):
        print(k, m[k])
PY
