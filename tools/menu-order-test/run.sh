#!/bin/sh
# Host test of the menu order seam: build menu_order.c with the test main,
# run the assertions, leave nothing behind. Exit non-zero on any failure.

set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${HOME}/.cache/podbox/m11
cc=${CC:-cc}
bin=$out/menu_order_test

mkdir -p "$out"
trap 'rm -f "$bin"' EXIT HUP INT TERM

"$cc" -std=gnu11 -Wall -Wextra -Werror -DMENU_ORDER_HOST \
    -I "$root/apps-ipod/settings" \
    "$root/apps-ipod/settings/menu_order.c" \
    "$root/apps-ipod/settings/menu_order_tables_settings.c" \
    "$root/apps-ipod/settings/menu_order_tables_context.c" \
    "$here/menu_order_test.c" \
    -o "$bin"
"$bin"
