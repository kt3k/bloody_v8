#!/usr/bin/env bash
# Fetches the pinned V8 archive and builds the Temporal library into lib/, for a native release.
# Users of the package do not need this: `package.blood` names the released archives.
#
# Needs curl, gzip, sha256sum or shasum, and cargo.
set -euo pipefail

RUSTY_V8_VERSION=158.1.0

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

case "$(uname -s)-$(uname -m)" in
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
  *)
    echo "unsupported host: $(uname -s) $(uname -m)" >&2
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
file=librusty_v8_release_$target.a.gz
archive=lib/v$RUSTY_V8_VERSION-$file
if [ ! -f "$archive" ] || ! check "$archive"; then
  echo "downloading $file $RUSTY_V8_VERSION"
  curl -fsSL --retry 3 -o "$archive.tmp" \
    "https://github.com/denoland/rusty_v8/releases/download/v$RUSTY_V8_VERSION/$file"
  mv "$archive.tmp" "$archive"
fi
check "$archive" || { echo "checksum mismatch: $archive" >&2; exit 1; }
gzip -dc "$archive" > lib/librusty_v8.a.tmp
mv lib/librusty_v8.a.tmp lib/librusty_v8.a

cargo build --release --locked --manifest-path native/temporal/Cargo.toml
cp native/temporal/target/release/libbloody_v8_temporal.a lib/

ls -lh lib/*.a
