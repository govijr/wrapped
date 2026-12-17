#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
prefix="${1:-$HOME/.local}"
lib="$prefix/lib/wrapped"
if [ -e "$prefix/bin/wrapped" ] && [ ! -f "$lib/wrapped-ui" ]; then
  echo "Unrelated executable already exists at $prefix/bin/wrapped" >&2
  exit 1
fi
mkdir -p "$prefix/bin" "$lib/src/sources"
install -m 755 app/build/mac-wrapped-ui "$lib/wrapped-ui"
install -m 644 package.json "$lib/"
install -m 644 src/*.js "$lib/src/"
install -m 644 src/sources/*.js "$lib/src/sources/"
install -m 755 bin/wrapped "$prefix/bin/wrapped"
"$prefix/bin/wrapped" --version
