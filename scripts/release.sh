#!/bin/sh
# Builds the release archive, its checksum and the Homebrew formula into dist/. Publishes nothing.
#
#   SIGN_IDENTITY    codesign identity (default: the first Developer ID Application; "-" for ad hoc)
#   NOTARY_PROFILE   notarytool keychain profile; when set, the binary is also notarized by Apple
#   AXTUI_DIR        a local AXTUI tree (default: the commit pinned in app/CMakeLists.txt)
set -eu
cd "$(dirname "$0")/.."
root=$PWD
version=$(node -p 'require("./package.json").version')
name=wrapped-macos-universal
work=$root/dist/work
stage=$work/wrapped
build=$work/build

rm -rf "$root/dist"
mkdir -p "$stage/bin" "$stage/lib/wrapped/src/sources"
cmake -S app -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DMW_ENGINE_PATH=engine.js
cmake --build "$build" -j 6

ui=$stage/lib/wrapped/wrapped-ui
install -m 755 "$build/mac-wrapped-ui" "$ui"
strip -x "$ui"
install -m 755 bin/wrapped "$stage/bin/wrapped"
install -m 644 package.json "$stage/lib/wrapped/"
install -m 644 src/*.js "$stage/lib/wrapped/src/"
install -m 644 src/sources/*.js "$stage/lib/wrapped/src/sources/"
install -m 644 LICENSE README.md "$stage/"
axtui=$(sed -n 's/^axtui_SOURCE_DIR:STATIC=//p' "$build/CMakeCache.txt")
{ echo "wrapped includes AXTUI (https://github.com/govijr/TUITron):"; echo; cat "$axtui/LICENSE"; } > "$stage/THIRD_PARTY_NOTICES.md"

identity=${SIGN_IDENTITY:-$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application: .*\)"/\1/p' | head -1)}
if [ "${identity:--}" = - ]; then
  echo "warning: no Developer ID; signing ad hoc" >&2
  codesign --force --sign - "$ui"
else
  codesign --force --options runtime --timestamp --identifier wrapped-ui --sign "$identity" "$ui"
fi
codesign --verify --strict "$ui"
if [ -n "${NOTARY_PROFILE:-}" ]; then
  ditto -c -k "$ui" "$work/notarize.zip"
  xcrun notarytool submit "$work/notarize.zip" --keychain-profile "$NOTARY_PROFILE" --wait | tee "$work/notary.log"
  grep -q 'status: Accepted' "$work/notary.log"
fi

[ "$("$stage/bin/wrapped" --version)" = "wrapped $version" ]
if strings "$ui" | grep -q "$HOME"; then echo "the binary holds a path from this Mac" >&2; exit 1; fi

COPYFILE_DISABLE=1 tar -C "$work" -czf "dist/$name.tar.gz" wrapped
(cd dist && shasum -a 256 "$name.tar.gz" > SHA256SUMS)
packaging/homebrew/formula.sh "$version" "$(awk '{print $1}' dist/SHA256SUMS)" > dist/wrapped.rb
rm -rf "$work"
echo "wrapped $version is in dist/"
