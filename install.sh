#!/bin/sh
# Installs wrapped from a GitHub release.
#
#   curl -fsSL https://raw.githubusercontent.com/govijr/wrapped/main/install.sh | sh
#
# Settings, as environment variables:
#   WRAPPED_VERSION    a version such as 1.1.0 (default: the latest release)
#   WRAPPED_PREFIX     where it goes (default: ~/.local)
#   WRAPPED_RELEASES   where releases are downloaded from (default: this repository's GitHub releases)
#
# Nothing needs sudo. To uninstall:
#   rm -rf ~/.local/lib/wrapped ~/.local/bin/wrapped
set -eu

say() { printf 'wrapped: %s\n' "$*"; }
die() { printf 'wrapped: %s\n' "$*" >&2; exit 1; }

# Everything runs from main, so a download cut short does nothing.
main() {
  prefix=${WRAPPED_PREFIX:-$HOME/.local}
  lib=$prefix/lib/wrapped
  bin=$prefix/bin/wrapped
  releases=${WRAPPED_RELEASES:-https://github.com/govijr/wrapped/releases}
  file=wrapped-macos-universal.tar.gz

  [ "$(uname -s)" = Darwin ] || die "this is a macOS app"
  [ "$(sw_vers -productVersion | cut -d. -f1)" -ge 13 ] || die "macOS 13 or later is needed"
  node -e 'process.exit(Number(process.versions.node.split(".")[0]) < 18 ? 1 : 0)' 2>/dev/null ||
    die "Node.js 18 or later is needed. Get it from https://nodejs.org or run: brew install node"
  if [ -e "$bin" ] && [ ! -f "$lib/wrapped-ui" ]; then die "another program is already at $bin; not replacing it"; fi

  if [ -n "${WRAPPED_VERSION:-}" ]; then
    base=$releases/download/v${WRAPPED_VERSION#v}
  else
    base=$releases/latest/download
  fi

  mkdir -p "$prefix/bin" "$prefix/lib"
  # Unpacked next to its destination, so putting it in place is a rename.
  tmp=$(mktemp -d "$prefix/lib/.wrapped.XXXXXX")
  trap 'rm -rf "$tmp"' EXIT
  say "downloading $file"
  curl -fsSL "$base/$file" -o "$tmp/$file" || die "couldn't download $base/$file"
  curl -fsSL "$base/SHA256SUMS" -o "$tmp/SHA256SUMS" || die "couldn't download $base/SHA256SUMS"
  want=$(awk -v f="$file" '$2 == f {print $1}' "$tmp/SHA256SUMS")
  [ -n "$want" ] || die "SHA256SUMS doesn't list $file"
  got=$(shasum -a 256 "$tmp/$file" | awk '{print $1}')
  [ "$got" = "$want" ] || die "$file doesn't match its checksum; not installing it"
  tar -xzf "$tmp/$file" -C "$tmp"
  version=$("$tmp/wrapped/bin/wrapped" --version) || die "the downloaded copy doesn't run on this Mac"

  if [ -e "$lib" ]; then mv "$lib" "$tmp/old"; fi
  mv "$tmp/wrapped/lib/wrapped" "$lib"
  mv -f "$tmp/wrapped/bin/wrapped" "$bin"
  say "installed $version in $prefix"

  case ":$PATH:" in
    *":$prefix/bin:"*) say "run: wrapped" ;;
    *)
      say "$prefix/bin isn't on your PATH. Add it, for example:"
      printf '    echo '\''export PATH="%s:$PATH"'\'' >> ~/.zshrc\n' "$prefix/bin"
      ;;
  esac
  say "it needs a terminal such as Ghostty, kitty or WezTerm; Terminal.app can't show it"
}
main "$@"
