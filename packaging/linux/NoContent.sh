#!/bin/sh
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
if [ ! -x ./NoContent ]; then
    echo "NoContent executable is missing or not executable." >&2
    exit 1
fi
exec ./NoContent "$@"
