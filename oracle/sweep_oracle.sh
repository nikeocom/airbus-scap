#!/usr/bin/env bash
# Batch variant of run_oracle.sh: pushes every .IN through the ORIGINAL OCTOPUS
# library inside a single container invocation, so parameter sweeps do not pay
# the container start-up cost per case.
#
# Usage:
#   ENGINE=docker oracle/sweep_oracle.sh out_dir case1.IN [case2.IN ...]
# Writes <out_dir>/<case>.OUT.oracle for each input.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ENGINE="${ENGINE:-podman}"
IMAGE="docker.io/i386/debian:bookworm-slim"
WORKDIR="$REPO/oracle/run"

OUTDIR="$1"; shift
mkdir -p "$OUTDIR" "$WORKDIR/config" "$WORKDIR/batch"
rm -f "$WORKDIR/batch"/*

cp "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/errors.cnf" \
   "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/limits.cnf" "$WORKDIR/config/"
sed 's#\.\\config\\errors\.cnf#./config/errors.cnf#; s#\.\\config\\limits\.cnf#./config/limits.cnf#' \
    "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/octocnf" > "$WORKDIR/octocnf"

if [ ! -x "$REPO/oracle/harness32" ] || [ "$REPO/oracle/harness.c" -nt "$REPO/oracle/harness32" ]; then
  "$ENGINE" run --rm --platform linux/386 -v "$REPO":/work "$IMAGE" sh -c \
    'apt-get update -qq >/dev/null 2>&1; apt-get install -y -qq gcc libc6-dev >/dev/null 2>&1; gcc -o /work/oracle/harness32 /work/oracle/harness.c'
fi

names=()
for IN in "$@"; do
  ABS="$(cd "$(dirname "$IN")" && pwd)/$(basename "$IN")"
  NAME="$(basename "${ABS%.IN}")"
  names+=("$NAME")
  tr -d '\r' < "$ABS" \
    | sed -E 's#([A-Za-z]:\\|/)([^ =]*[\\/])?([A-Za-z0-9_]+)(\.pre|\.clsd)?$#/work/Data/\3\4#' \
    > "$WORKDIR/batch/$NAME.IN"
done

"$ENGINE" run --rm --platform linux/386 -v "$REPO":/work "$IMAGE" sh -c '
  cd /work/oracle/run
  for f in batch/*.IN; do
    n=$(basename "$f" .IN)
    cp "$f" SCAP.IN
    rm -f SCAP.OUT errors.tra
    /work/oracle/harness32 /work/SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so SCAP.IN >/dev/null 2>&1 || true
    [ -f SCAP.OUT ] && cp SCAP.OUT "batch/$n.OUT" || true
  done
'

for NAME in "${names[@]}"; do
  if [ -f "$WORKDIR/batch/$NAME.OUT" ]; then
    cp "$WORKDIR/batch/$NAME.OUT" "$OUTDIR/$NAME.OUT.oracle"
  else
    echo "WARNING: no output for $NAME" >&2
  fi
done
echo "wrote ${#names[@]} case(s) to $OUTDIR"
