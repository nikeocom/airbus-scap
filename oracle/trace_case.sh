#!/usr/bin/env bash
# Run a SCAP .IN case through the ORIGINAL library with the LD_PRELOAD tracer
# attached, producing <case>.OUT and <case>.trace next to the trace directory.
#
# The tracer is transparent: the .OUT it produces is byte-for-byte what an
# untraced run gives, so a traced run can always be checked against
# oracle/run_oracle.sh output.
#
# Generate the tracer first, choosing what to record, for example:
#   python3 scripts/gen_tracer.py --tags ta --returns wflita_ \
#       --watch-on wflita_ --watch 'biroot_$Y0:f' 'biroot_$XLOW:f' \
#       --out oracle/trace_gen.c
#
# Usage:
#   oracle/trace_case.sh NAME path/to/case.IN
# Environment:
#   ENGINE  container engine (default docker)
#   ARGS    SCAP_TRACE_ARGS, how many argument slots to decode (default 6)
#   ONLY    SCAP_TRACE_ONLY, comma-separated routines to log (default all)
#   STACK   SCAP_TRACE_STACK, stack words to scan for the call chain (default 0)
#   ARRAYS  SCAP_TRACE_ARRAYS, routine:arg:count[,...] to dump as REAL arrays
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ENGINE="${ENGINE:-docker}"
IMAGE="scap-trace:i386"
WORKDIR="$REPO/oracle/run"
OUTDIR="$WORKDIR/traces"

if [ "$#" -ne 2 ]; then
  echo "usage: $0 NAME path/to/case.IN" >&2
  exit 2
fi
NAME="$1"
IN="$2"
mkdir -p "$OUTDIR"

# Normalise to LF and point the data paths at the mounted /work/Data.
tr -d '\r' < "$IN" \
  | sed -E 's#([A-Za-z]:\\|/)([^ =]*[\\/])?([A-Za-z0-9_]+)(\.pre|\.clsd)?$#/work/Data/\3\4#' \
  > "$WORKDIR/SCAP.IN"
cp "$WORKDIR/SCAP.IN" "$OUTDIR/$NAME.IN"

"$ENGINE" run --rm --platform linux/386 -v "$REPO":/work "$IMAGE" sh -c "
  set -e
  gcc -shared -fPIC -O1 -o /work/oracle/trace_gen32.so /work/oracle/trace_gen.c -ldl
  cd /work/oracle/run && rm -f SCAP.OUT errors.tra
  SCAP_TRACE_ARGS='${ARGS:-6}' SCAP_TRACE_STACK='${STACK:-0}' ${ONLY:+SCAP_TRACE_ONLY='$ONLY'} \
  ${ARRAYS:+SCAP_TRACE_ARRAYS='$ARRAYS'} \
  SCAP_TRACE_FILE=/work/oracle/run/traces/$NAME.trace \
  LD_PRELOAD=/work/oracle/trace_gen32.so \
    /work/oracle/harness32 /work/SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so SCAP.IN >/dev/null 2>&1
  cp SCAP.OUT /work/oracle/run/traces/$NAME.OUT
"
echo "$IN -> $OUTDIR/$NAME.OUT, $OUTDIR/$NAME.trace"
