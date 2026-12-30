#!/bin/sh
# Put the player's web page into a rockbox.zip produced by `make zip`.
#
# apps-ipod/net/web/ is the source; it ships as .rockbox/web/, which the
# player serves at http://podbox.local/ in USB Mode Network. Each file goes
# with a gzipped copy beside it, which the server sends to a browser that
# takes gzip. Without this the player serves its small built-in page, so a
# zip built by hand without it still works, with no library in the page.
#
# Usage: run from inside a build dir, or pass the build dir as an argument.
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILDDIR="$(cd "${1:-.}" && pwd)"
ZIP="$BUILDDIR/rockbox.zip"
SRC="$ROOT/apps-ipod/net/web"

if [ ! -f "$ZIP" ]; then
    echo "bundle-web.sh: no rockbox.zip in $BUILDDIR -- run 'make zip' first" >&2
    exit 1
fi
if [ ! -f "$SRC/index.html" ]; then
    echo "bundle-web.sh: missing $SRC/index.html" >&2
    exit 1
fi

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/.rockbox/web"
for f in "$SRC"/*; do
    [ -f "$f" ] || continue
    name="$(basename "$f")"
    # Unix line ends, whatever the checkout used
    tr -d '\r' < "$f" > "$STAGE/.rockbox/web/$name"
    gzip -9 -n -c "$STAGE/.rockbox/web/$name" > "$STAGE/.rockbox/web/$name.gz"
done

(cd "$STAGE" && zip -qr "$ZIP" .rockbox)

echo "bundled the web page into $ZIP"
