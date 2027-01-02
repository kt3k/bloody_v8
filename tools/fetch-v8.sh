#!/usr/bin/env bash
# Fetches the pinned V8 archive and builds the Temporal library into lib/, for a native release.
# Users of the package do not need this: `package.blood` names the released archives.
#
# Usage: tools/fetch-v8.sh [windows-x64]
#
# Without an argument, this fetches the libraries for the host. Those for Windows come from any host:
# nothing here links.
#
# Needs curl, gzip, sha256sum or shasum, and cargo. For Windows, also Python 3 and the Rust target
# x86_64-pc-windows-msvc.
set -euo pipefail

RUSTY_V8_VERSION=158.1.0

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

v8=librusty_v8
ext=a
temporal=libbloody_v8_temporal.a
case "${1:-$(uname -s)-$(uname -m)}" in
  Linux-x86_64)
    target=x86_64-unknown-linux-gnu
    sha256=c5182b69b5530da17d086a99deb595509af439cc26cc3612713087ebd75b7894
    ;;
  Linux-aarch64)
    target=aarch64-unknown-linux-gnu
    sha256=cba08428385cbcd7f62e0ebd47646a65656372d6e762356f7212cb0d5dfafbe7
    ;;
  Darwin-arm64)
    target=aarch64-apple-darwin
    sha256=f122dc10a7007ed2f7473c3f99abef18d728f78b12bbc110ebf3254bd5d21985
    export MACOSX_DEPLOYMENT_TARGET=11.0
    ;;
  windows-x64)
    target=x86_64-pc-windows-msvc
    sha256=6eda664328789d105601de0388a136ab603c291a1ae2b77e6be99faae0b71745
    v8=rusty_v8
    ext=lib
    temporal=bloody_v8_temporal.lib
    ;;
  *)
    echo "unsupported target: ${1:-$(uname -s) $(uname -m)}" >&2
    exit 1
    ;;
esac

check() {
  if command -v sha256sum >/dev/null; then
    echo "$sha256  $1" | sha256sum -c - >/dev/null
  else
    echo "$sha256  $1" | shasum -a 256 -c - >/dev/null
  fi
}

mkdir -p lib
file=${v8}_release_$target.$ext.gz
archive=lib/v$RUSTY_V8_VERSION-$file
if [ ! -f "$archive" ] || ! check "$archive"; then
  echo "downloading $file $RUSTY_V8_VERSION"
  curl -fsSL --retry 3 -o "$archive.tmp" \
    "https://github.com/denoland/rusty_v8/releases/download/v$RUSTY_V8_VERSION/$file"
  mv "$archive.tmp" "$archive"
fi
check "$archive" || { echo "checksum mismatch: $archive" >&2; exit 1; }
gzip -dc "$archive" > "lib/$v8.$ext.tmp"
if [ "$ext" = lib ]; then
  # V8's objects ask for the static C runtime, but Blood links the dynamic one. Blank that request.
  # The objects work with both: rusty_v8 itself links them with the dynamic one by default.
  python3 - "lib/$v8.$ext.tmp" <<'PY'
import sys
path = sys.argv[1]
data = open(path, "rb").read()
option = b"/DEFAULTLIB:libcmt.lib"
assert option in data
open(path, "wb").write(data.replace(option, b" " * len(option)))
PY
fi
mv "lib/$v8.$ext.tmp" "lib/$v8.$ext"

cargo build --release --locked --manifest-path native/temporal/Cargo.toml --target "$target"
cp "native/temporal/target/$target/release/$temporal" lib/

ls -lh lib/*."$ext"
