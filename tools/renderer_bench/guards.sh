#!/bin/bash
# The two guards every renderer speed change must pass (docs/gpu-compositor.md, last section).
#   guards.sh checksums TAG [NAME=value ...]   composed-image checksums at fixed cadence, Near/Far/Maximum,
#                                              compared with the baseline in private/renderer-bench/baseline
#   guards.sh baseline                         (re)write that baseline from the current build
#   guards.sh statehash                        the replay's final machine hash, the current build against the interpreter
# A speed change is accepted only when every distance prints IDENTICAL and the two final hashes agree
# (the hash of the replay is dd47aec12ff0547b as of 4 December 2026 (R88), the interpreter's; 0e01e124b129d6d3 before R88, same 901 pictures per distance).
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=${F117_REPO:-$(cd "$HERE/../.." && pwd)}
WORK=${BENCH_WORK:-$HOME/f117-bench}
BASE=${BASE:-$ROOT/private/renderer-bench/baseline}
# The baseline is the EXACT decal rule's; the simplified rule is the default since 10 November 2026, so the guards turn it off unless F117_DECAL_SIMPLE is set (then use BASE=...baseline-simple).
export F117_DECAL_SIMPLE=${F117_DECAL_SIMPLE:-0}
# The baselines are the exact compute compositor's; hardware drawing is the default since 3 December 2026 and differs by a pixel here and there.
export F117_HW_RASTER=${F117_HW_RASTER:-0}
# The copy ahead is the default since 10 December 2026 (R101): it shows each picture one pass later, so the checksums at a clock are the previous picture's.
# The guards turn it off; SHIFT=1 with F117_COPY_AHEAD=1 compares its checksums with the baseline one picture later (every picture after the first).
export F117_COPY_AHEAD=${F117_COPY_AHEAD:-0}
# The picture at the display's own size is the default since 16 December 2026 (R107), also without the GPU; the baselines are the canvas's, stretched.
export F117_OWN_SIZE=${F117_OWN_SIZE:-0}
C="F117_REPLAY_FIXED_CADENCE=1 F117_PRESENT_HASH_FROM=3900000000 F117_REMASTER_THREADS=8"
hashes() {   # TAG DEST [env...]
  local tag=$1 dest=$2; shift 2
  mkdir -p "$dest"
  # The three distances are independent runs (own work folder and own output file each) and deterministic, so they run at the same time (17 Nov 2026: the gate's longest
  # stage-1 chain was these three one after another); F117_GUARDS_SERIAL=1 runs them one after another as before.
  for d in near far maximum; do
    (
      "$HERE/bench.sh" "h_${tag}_$d" $d $C "$@" >/dev/null 2>&1
      grep -h -i "hash" "$WORK/h_${tag}_$d/out.txt" | grep -v native > "$dest/hash_${tag}_$d.txt"
      echo "$tag $d: $(wc -l < "$dest/hash_${tag}_$d.txt") checksums"
    ) &
    [ -n "${F117_GUARDS_SERIAL:-}" ] && wait
  done
  wait
}
case "$1" in
  baseline) hashes base "$BASE" ;;
  checksums)
    tag=$2; shift 2
    hashes "$tag" "$WORK" "$@" >/dev/null
    for d in near far maximum; do
      if [ -n "${SHIFT:-}" ]; then
        py -I - "$BASE/hash_base_$d.txt" "$WORK/hash_${tag}_$d.txt" "$d" <<'PY'
import sys
a = [l.split()[-1] for l in open(sys.argv[1]) if l.strip()]; b = [l.split()[-1] for l in open(sys.argv[2]) if l.strip()]
bad = [i for i in range(1, len(b)) if i - 1 >= len(a) or b[i] != a[i - 1]]
print("%s: %s (%d checksums one picture later)" % (sys.argv[3], "IDENTICAL" if len(b) == len(a) and not bad else "DIFFERENT at %s" % bad[:5], len(b) - 1))
PY
      elif cmp -s "$BASE/hash_base_$d.txt" "$WORK/hash_${tag}_$d.txt"; then echo "$d: IDENTICAL ($(wc -l < "$WORK/hash_${tag}_$d.txt") checksums)"
      else echo "$d: DIFFERENT"; diff "$BASE/hash_base_$d.txt" "$WORK/hash_${tag}_$d.txt" | head -3; fi
    done ;;
  statehash)
    # The reference is the interpreter running the same build (3 December 2026). STATEHASH_OLD=EXE compares with another build's default engine
    # instead; with this ini's AdLib effects option, builds before and after 2 December end in different states (docs/renderer-audit.md).
    # Archived executables may share the current build's unchanged runtime DLLs.
    runtime_dir=$(dirname "${EXE:-$ROOT/build/f117a.exe}")
    if command -v cygpath >/dev/null 2>&1; then runtime_dir=$(cygpath -u "$runtime_dir"); fi
    export PATH="$runtime_dir:$PATH"
    for d in near maximum; do
      for b in old new; do
        E=${EXE:-$ROOT/build/f117a.exe}; X=""
        if [ $b = old ]; then if [ -n "${STATEHASH_OLD:-}" ]; then E=$STATEHASH_OLD; else X="--engine interp"; fi; fi
        EXE=$E MODE=gpu XARGS="$X --log $WORK/sh_${b}_$d.log" "$HERE/bench.sh" "sh_${b}_$d" $d F117_REPLAY_FIXED_CADENCE=1 >/dev/null 2>&1
        final=$(grep -h 'final hash' "$WORK/sh_${b}_$d.log" | tail -1)
        if [ -z "$final" ]; then
          echo "$b $d: FAILED (no final hash; inspect $WORK/sh_${b}_$d/out.txt)" >&2
          exit 1
        fi
        echo "$b $d: $final"
        # Agreement alone passed a replay that left the flight early (R88, 4 December 2026: both engines shared a
        # scheduler change and ended in END.EXE), so the recorded flight's own final hash is required as well.
        expect=${STATEHASH_EXPECT:-dd47aec12ff0547b}
        case "$final" in
          *"final hash $expect"*) ;;
          *) echo "$b $d: FAILED (final hash differs from the recorded flight's $expect; STATEHASH_EXPECT names another)" >&2; exit 1 ;;
        esac
      done
    done ;;
  *) echo "usage: guards.sh baseline | checksums TAG [NAME=value ...] | statehash"; exit 2 ;;
esac
