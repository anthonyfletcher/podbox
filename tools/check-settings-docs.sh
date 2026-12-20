#!/bin/sh
# Whether the two settings documents still describe the settings that exist.
#
# Run from the repository root. Silence means they agree; every line printed
# names a setting that has fallen out of step, and the file it is missing from.
#
# Seven checks, because no single one sees everything:
#
#   1. every tagged setting has an Explain stanza
#   2. every *named* setting has one, tagged or not -- an untagged setting is
#      absent from both sides of check 1 and passes it unexamined
#   3. every stanza reached settings-guide.md
#   4. every guide row quotes its own setting's stanza, whole
#   5. every "action: " stanza still names a row that exists
#   6. every stanza fits what Explain reads, whole
#   7. no two stanzas share a heading, since Explain shows only the first
#
# Check 2 reads settings_list.c with a regexp and so has a known tail of false
# positives: the remembered-state settings, which carry a lang id the table
# wants but have no menu row, and three lang description strings it mistakes
# for cfg names. They are listed in KNOWN_UNDOCUMENTED and filtered out.
#
# It sees only settings declared with a LANG_ id. A TEXT_SETTING, a
# FILENAME_SETTING or a raw initialiser with lang id -1 is invisible to it, so
# one of those left untagged with a menu row passes every check here.

HELP=docs/podbox/settings-help.txt
GUIDE=docs/podbox/settings-guide.md
LIST=apps-ipod/settings/settings_list.c
TAGS=apps-ipod/settings/settings_tags.c
# Not LANG: that names the locale, and rebinding it here would change how sort
# and comm order every list below.
PHRASES=apps-ipod/lang/english.lang

for f in "$HELP" "$GUIDE" "$LIST" "$TAGS" "$PHRASES"; do
    [ -f "$f" ] || { echo "not found: $f -- run from the repository root" >&2; exit 2; }
done

# Settings with no setting row of their own, plus three lang description
# strings check 2's regexp cannot tell from a cfg name. None of these want a
# stanza. Selective Backlight Actions is the exemption mask, set through an
# action row rather than shown as a setting.
KNOWN_UNDOCUMENTED='^(album covers articles carried|album covers year sort order|Selective Backlight Actions|context hidden (now playing|track|album|artist|folder|book|podcast|reading|radio)|database album sort contexts|music menu hidden|music menu signature|qs (bottom|left|right|top)|root menu order)$'

# Byte order throughout, because sort and comm have to agree about what "in
# order" means. Under a UTF-8 locale sort collates "usb hid", "usb keypad
# mode" and "usb mode" with the space ignored, while comm compares bytes, so
# comm reports differences that are not there -- and only on some machines.
LC_ALL=C
export LC_ALL

tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT

grep -oE '^\[[^]]+\]' "$HELP" | tr -d '[]' | sort -u > "$tmp/stanzas"

# ---- 1. every tagged setting has a stanza ----------------------------------

grep -E '^\{ "' "$TAGS" | sed 's/^{ "//; s/".*//' | sort -u > "$tmp/tagged"
comm -13 "$tmp/stanzas" "$tmp/tagged" \
  | sed 's/^/no Explain stanza (tagged): /' > "$tmp/out"

# ---- 2. every named setting has a stanza, tagged or not --------------------

# A cfg name is the argument one or two places after the setting's lang id.
tr -d '\r' < "$LIST" | tr '\n' ' ' \
  | grep -oE 'LANG_[A-Z0-9_]+ *,( *[^,"]+,)? *"[^"]+"' \
  | sed 's/.*"\(.*\)"/\1/' | sort -u > "$tmp/named"
comm -23 "$tmp/named" "$tmp/stanzas" | grep -Ev "$KNOWN_UNDOCUMENTED" \
  | sed 's/^/no Explain stanza (untagged, so check 1 missed it): /' >> "$tmp/out"

# ---- 3. every stanza reached the guide -------------------------------------

# A stanza's opening line survives verbatim inside the guide's table cell,
# because the guide joins the paragraphs rather than rewrapping them.
#
# Settings with no menu row of their own are excluded. They keep a stanza as
# reference for a theme author writing a .cfg by hand, but the guide lists what
# you meet in the menus, so there is no row for one to reach. Nothing shows
# these on the player either -- with no row there is no context menu to open
# Explain from -- so a stanza here is read in the file or not at all.
NO_GUIDE_ROW='\[(backdrop|filetype colours|font bold|font heading|font small|hold_lr_for_scroll_in_list|iconset|progress bar radius|ui viewport|viewers iconset)\]$'

awk '
    NR == FNR { guide = guide "\n" $0; next }
    /^\[/     { key = $0; getline line
                if (key !~ /^\[action: / && index(guide, line) == 0)
                    print "no guide row: " key }
' "$GUIDE" "$HELP" | grep -Ev "^no guide row: $NO_GUIDE_ROW" >> "$tmp/out"

# ---- 4. every guide row quotes its own stanza, whole -----------------------

# One line per stanza, "key<TAB>text", paragraphs joined -- what a guide cell
# should quote.
tr -d '\r' < "$HELP" | awk '
    /^\[/        { if (key != "") print key "\t" buf
                   key = tolower(substr($0, 2, length($0) - 2)); buf = ""; next }
    /^#/         { next }
    /^[ 	]*$/   { next }   # blank line: paragraphs join with one space
                 { gsub(/^[ \t]+|[ \t]+$/, ""); buf = (buf == "" ? $0 : buf " " $0) }
    END          { if (key != "") print key "\t" buf }
' > "$tmp/flat"

# "label<TAB>cfg name" for every setting declared with a LANG_ id, through the
# English phrase of that id -- how a guide row's name finds its stanza.
tr -d '\r' < "$PHRASES" | awk '
    /^ *id:/              { id = $2; got = 0 }
    /<source>/            { src = 1; next }
    /<\/source>/          { src = 0 }
    src && !got && /: *"/ { s = $0; sub(/^[^"]*"/, "", s); sub(/"[^"]*$/, "", s)
                            if (s != "") { print id "\t" s; got = 1 } }
' > "$tmp/idlabel"
tr -d '\r' < "$LIST" | tr '\n' ' ' \
  | grep -oE 'LANG_[A-Z0-9_]+ *,( *[^,"]+,)? *"[^"]+"' \
  | sed 's/^\(LANG_[A-Z0-9_]*\).*"\(.*\)"$/\1	\2/' > "$tmp/idcfg"

# A row's stanza is "action: <label>" or the cfg name of a setting whose
# phrase is the label, the last part of the row's name; two settings can share
# a label, so any of them will do. A row whose label leads to no cfg name -- a
# TEXT_SETTING, or a colour declared with lang id -1 -- need only quote some
# stanza whole, since it quotes the cfg stanza this cannot find. The guide's Library -- Maintenance table
# summarises the action rows in its own shorter words, so it is skipped: its
# header is "| Action |", not "| Setting |".
awk -F '\t' '
    FILENAME == ARGV[1] { flat[$1] = $2; any[$2] = 1; next }
    FILENAME == ARGV[2] { label[$1] = $2; next }
    FILENAME == ARGV[3] { if ($1 in label) cfgs[label[$1]] = cfgs[label[$1]] "\t" tolower($2)
                          next }
    /^\| Action \| What it does \|/ { skip = 1 }
    /^\| Setting \|/                { skip = 0 }
    /^\| / {
        if (skip) next
        n = split($0, f, "|")
        name = f[2]; text = f[3]
        gsub(/^ +| +$/, "", name); gsub(/^ +| +$/, "", text)
        if (name == "Setting" || name == "Action" || text == "") next
        last = name; sub(/.*▸ */, "", last)
        keys = "action: " tolower(last) cfgs[last]
        m = split(keys, k, "\t"); ok = 0
        for (i = 1; i <= m; i++)
            if (k[i] in flat && flat[k[i]] == text) ok = 1
        if (!ok && cfgs[last] == "") ok = (text in any)
        if (!ok)
            print "guide row is not its stanza, whole: " name
    }
' "$tmp/flat" "$tmp/idlabel" "$tmp/idcfg" "$GUIDE" >> "$tmp/out"

# ---- 5. every action stanza still names a row ------------------------------

# An action row has no cfg name, so its stanza is keyed by the words on the row
# -- which is also what a language override rewrites. Rename either and Explain
# on that row finds nothing and shows nothing, with no other symptom.
#
# The test is only that the words are still *a* phrase somewhere: two rows can
# read the same, and nothing here knows which menu a phrase reaches. A stanza
# for a row that was deleted outright therefore survives this check if its
# wording is still in use elsewhere.
sed -n 's/^\[action: \(.*\)\]$/\1/p' "$HELP" | LC_ALL=C sort -u > "$tmp/actions"
sed -n 's/^[[:space:]]*[^:]*:[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$PHRASES" \
  | LC_ALL=C sort -u > "$tmp/phrases"
LC_ALL=C comm -23 "$tmp/actions" "$tmp/phrases" \
  | sed 's/^/action stanza names no phrase: /' >> "$tmp/out"

# ---- 6. every stanza fits what Explain reads -------------------------------

# settings_help_lookup() reads a line into HELP_LINE (160) bytes and joins a
# stanza into explain()'s buffer in widgets/menu.c (1024), each line taking one
# byte more than its text, and cuts at either limit without a sign. Keep the
# two numbers here in step with those.
tr -d '\r' < "$HELP" | awk '
    function done() { if (key != "" && n > 1023)
                          print "stanza too long for Explain (" n " of 1023 bytes): " key }
    /^#/  { next }
    /^\[/ { done(); key = $0; n = 0; next }
          { if (length($0) > 159)
                print "line too long for Explain (" length($0) " of 159 bytes): " key
            n += length($0) + 1 }
    END   { done() }
' >> "$tmp/out"

# ---- 7. no two stanzas share a heading -------------------------------------

# settings_help_lookup() ignores case and returns the first match, so a second
# stanza under the same heading is never shown. Two action rows that read the
# same land here: give one a distinct label.
tr -d '\r' < "$HELP" | grep -oE '^\[[^]]+\]' | tr 'A-Z' 'a-z' | sort | uniq -d \
  | sed 's/^/stanza heading used twice: /' >> "$tmp/out"

cat "$tmp/out"
[ -s "$tmp/out" ] && exit 1
exit 0
