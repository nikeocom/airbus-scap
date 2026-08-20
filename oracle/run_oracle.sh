#!/usr/bin/env bash
# Run one or more SCAP .IN cases through the ORIGINAL OCTOPUS library
# (scap_octopus_linux.so, 32-bit) under i386 emulation, producing the exact
# reference .OUT. This is the ground-truth oracle for the reimplementation:
# its output matches the shipped "DLL test" fixtures to float32 precision.
#
# Prerequisites (one-time), for podman:
#   podman machine set --rootful && podman machine start
#   podman run --rm --privileged docker.io/multiarch/qemu-user-static --reset -p yes
# Docker Desktop already ships the i386 binfmt handlers, so it needs no setup.
#
# Usage:
#   oracle/run_oracle.sh path/to/case.IN [more.IN ...]
# Set ENGINE=docker to run under Docker instead of podman.
# Each <case>.IN produces <case>.OUT next to it. The .IN may use Windows
# C:\...\Data\ paths (they are rewritten) or POSIX /work/Data paths.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
LIB="$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so"
ENGINE="${ENGINE:-podman}"
IMAGE="docker.io/i386/debian:bookworm-slim"
WORKDIR="$REPO/oracle/run"

mkdir -p "$WORKDIR/config"
cp "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/errors.cnf" \
   "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/limits.cnf" "$WORKDIR/config/"

# octocnf with POSIX-relative config paths (the library reads it from CWD).
sed 's#\.\\config\\errors\.cnf#./config/errors.cnf#; s#\.\\config\\limits\.cnf#./config/limits.cnf#' \
    "$REPO/SCAP_LINUX+WIN/SCAP-LINUX-SO/config/octocnf" > "$WORKDIR/octocnf"

# Build the dlopen harness once (inside the container, matching the ABI).
if [ ! -x "$REPO/oracle/harness32" ] || [ "$REPO/oracle/harness.c" -nt "$REPO/oracle/harness32" ]; then
  "$ENGINE" run --rm --platform linux/386 -v "$REPO":/work "$IMAGE" sh -c \
    'apt-get update -qq >/dev/null 2>&1; apt-get install -y -qq gcc libc6-dev >/dev/null 2>&1; gcc -o /work/oracle/harness32 /work/oracle/harness.c'
fi

for IN in "$@"; do
  ABS="$(cd "$(dirname "$IN")" && pwd)/$(basename "$IN")"
  BASE="${ABS%.IN}"; BASE="${BASE%.in}"
  # Normalise to LF and rewrite the data paths to the mounted /work/Data.
  tr -d '\r' < "$ABS" \
    | sed -E 's#([A-Za-z]:\\|/)([^ =]*[\\/])?([A-Za-z0-9_]+)(\.pre|\.clsd)?$#/work/Data/\3\4#' \
    > "$WORKDIR/SCAP.IN"
  # The sed above is intentionally conservative; if a case fails, edit the
  # ACMDBI/MISCLA/CPDFIL lines to /work/Data/<UPPERCASE-name> by hand.
  "$ENGINE" run --rm --platform linux/386 -v "$REPO":/work "$IMAGE" sh -c \
    'cd /work/oracle/run && rm -f SCAP.OUT errors.tra && /work/oracle/harness32 /work/SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so SCAP.IN >/dev/null 2>&1'
  cp "$WORKDIR/SCAP.OUT" "$BASE.OUT.oracle"
  echo "$IN -> $BASE.OUT.oracle"
done
