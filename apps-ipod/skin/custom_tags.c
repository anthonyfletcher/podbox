/***************************************************************************
 * This build's extra skin tags, kept out of lib/skin_parser/tag_table.c so
 * that file can track RockBox unchanged. find_tag() asks find_custom_tag()
 * (weak-linked there) first, and the upstream table only when this one has
 * no match.
 * GNU General Public License (version 2+)
 *
 * Registry of this fork's non-upstream skin tags, kept separate so the
 * additions are visible in one place.
 ****************************************************************************/

#include <string.h>
#include "tag_table.h"
#include "custom_tokens.h"

/* Same row layout as legal_tags[] in tag_table.c: param_pos is the name's
 * length including the '\0', and name holds "name\0params". */
#define TAG(type,name,param,flag) {(type),sizeof(name),(name "\0" param),(flag)}
static const struct tag_info custom_tags[] =
{
    TAG(SKIN_TOKEN_VLED_BUILDING,      "lb", "",     SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_VLED_WORKING,       "lw", "",     SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LOADING_ANIM,       "la", "",     SKIN_REFRESH_DYNAMIC),
    /* The alignment argument is lowercase 's', not 'S', so it accepts '-'.
     * Arguments are positional and the parser rejects '-' on an uppercase type
     * outright, so an uppercase one here would make `gap` unreachable without
     * also writing an alignment. */
    TAG(SKIN_TOKEN_SPECTRUM_BARS,      "Sb", "i|siiisii",SKIN_REFRESH_SPECTRUM),
    /* The sleep timer's remaining time as a percentage of the length it was
     * started from; empty with no timer running, as %bs is. */
    TAG(SKIN_TOKEN_SLEEP_TIMER_PERCENT, "bsp", "",   SKIN_REFRESH_DYNAMIC),
    /* The playing audiobook's time left at Spoken Word Speed, as %pr gives a
     * track's, and the share of it heard; both empty for anything not an
     * audiobook. Names stop at three letters (MAX_TAG_LENGTH). */
    TAG(SKIN_TOKEN_BOOK_TIME_LEFT,     "prb", "",    SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_BOOK_HEARD_PERCENT, "pbp", "",    SKIN_REFRESH_DYNAMIC),
    /* True while Scrub has the wheel moving the play position, for a theme
     * to draw its scrubber; the progress tags already show the target. */
    TAG(SKIN_TOKEN_SCRUBBING,          "ms", "",     SKIN_REFRESH_DYNAMIC),
    /* The button that works each side of the quickscreen, for a player whose
     * sides are not the click wheel's edges: 0 none, 1 Back, 2 Menu, 3
     * Previous, 4 Next */
    TAG(SKIN_TOKEN_QS_BUTTON_TOP,      "Qkt", "",    SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_QS_BUTTON_LEFT,     "Qkl", "",    SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_QS_BUTTON_RIGHT,    "Qkr", "",    SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_QS_BUTTON_BOTTOM,   "Qkb", "",    SKIN_REFRESH_DYNAMIC),
    /* Bluetooth's state, numbered as BlackIsBlack's port numbers it so its
     * themes still work, with searching added after: 0 off, 1 on, 2
     * connected, 3 streaming, 4 searching. 0 on a player without it. */
    TAG(SKIN_TOKEN_BLUETOOTH_STATUS,   "Bt", "",     SKIN_REFRESH_DYNAMIC),
    /* %tP(x, y, width, height[, image][, vertical][, ruler, px per MHz]
     * [, scale, image]): a mark at each radio station's frequency across the
     * box, on the FM screen only. A drawing tag like %Sb, so DYNAMIC: it draws again each
     * time the %pb under it does. */
    TAG(SKIN_TOKEN_STATION_MARKS,      "tP", "[IP][IP][ip][ip]|s*",
        SKIN_REFRESH_DYNAMIC),
    /* The wrap argument is lowercase 's' for the same reason as the filter
     * chain after it: upstream's 'S' would make the arguments past it
     * reachable only by also writing wrap or nowrap.
     *
     * The chain is the row's own, not a setting's. One cached bitmap serves
     * every row on screen, so the browser keeps a slot per treatment rather
     * than filtering in place. */
    TAG(SKIN_TOKEN_LIST_ITEM_ALBUMART, "La", "|Isis", SKIN_REFRESH_DYNAMIC),

    /* List-level "the list on screen draws art rows", answered from browser
     * state rather than from a drawn row. %?La cannot do this job: it needs a
     * rendered %Lb to answer, so it can never decide which %Lb renders. */
    TAG(SKIN_TOKEN_LIST_HAS_ART_ROWS,  "Ld", "",     SKIN_REFRESH_DYNAMIC),

    /* Shadows upstream's %Lb ("Sii|S"): the same token with a fifth argument,
     * the row height to use when the list draws art. Without it that height
     * comes from a setting in the theme .cfg, which is a second height the skin
     * cannot see and one number for every art list on the player.
     *
     * The tile slot is lowercase here so '-' can reach past it. It stays fourth
     * rather than moving: tile is upstream, so a third-party theme may be using
     * it and reordering would break that theme silently. */
    TAG(SKIN_TOKEN_LIST_ITEM_CFG,      "Lb", "Sii|si", SKIN_REFRESH_DYNAMIC),

    /* Shadows upstream's %Cl ("[iP][iP][iP][iP]|ss"): the same token with
     * three more optional arguments, the filter chain (draw/img_filter.h), a
     * corner radius, and the label a %Cd calls this art by. The token id is
     * unchanged, so parse_albumart_load() still handles it and only grows a
     * clause.
     *
     * The names here that deliberately collide with upstream tags.
     * find_tag() consults this table first, which is what makes overriding a
     * tag possible at all rather than only adding to the set. The cost is
     * that a theme using the seventh parameter parses here and is rejected by
     * upstream Rockbox -- true of every tag in this file, and not new. */
    TAG(SKIN_TOKEN_ALBUMART_LOAD, "Cl", "[iP][iP][iP][iP]|sssis", 0|NOBREAK),

    /* Shadows upstream's %Cd (""): the same token, now able to name which %Cl
     * it draws, to reveal only a window of it, or to draw its reflection the
     * older way. Bare, it draws the nearest %Cl above it whole, which is what
     * every existing theme means by it. The window's four are lowercase so
     * each accepts '-', which is how a reflection reaches past them. */
    TAG(SKIN_TOKEN_ALBUMART_DISPLAY, "Cd", "|s[ip][ip][ip][ip]si",
        SKIN_REFRESH_STATIC),

    /* Shadows upstream's %dr ("[IP][IP][ip][ip]|ss"): the same token with two
     * more optional parameters, opacity 0..15 and corner radius in pixels,
     * both absent meaning a plain opaque rectangle. Optional parameters are
     * positional, so reaching either means writing the two colours as '-' --
     * parse_drawrectangle() accepts that and keeps the viewport's foreground,
     * which is what a panel tinted by the dynamic-colour palette needs. A
     * tint is only useful inside a %VB viewport; see lcd_blendrect(). */
    TAG(SKIN_TOKEN_DRAWRECTANGLE, "dr", "[IP][IP][ip][ip]|ssii",
        SKIN_REFRESH_STATIC),

    /* %tw/%Vw/%Vh transform or report their arguments and are consumed by an
     * enclosing %if/%sel, whose conditional render path drives the redraw, so
     * flag 0 (inherit) is right: the line's refresh follows its arguments.
     *
     * %sel is different -- its result is drawn directly. Render-time redraw
     * (skin_render.c: needs_update) reads only the top-level tag's OWN flag,
     * NOT its nested arguments, so a directly-drawn flag-0 tag would never mark
     * its line dirty and would redraw only erratically. %ss, the visible tag
     * that also takes a T arg, is DYNAMIC for exactly this reason; match it. */
    TAG(SKIN_TOKEN_TEXT_WIDTH,         "tw", "T|i",    0),
    TAG(SKIN_TOKEN_VIEWPORT_WIDTH,     "Vw", "",       0),
    TAG(SKIN_TOKEN_VIEWPORT_HEIGHT,    "Vh", "",       0),
    TAG(SKIN_TOKEN_SELECT,             "sel","T[ITS]*",SKIN_REFRESH_DYNAMIC),

    /* %wr(n, text): the nth word-wrapped line of text, wrapped to the current
     * viewport width. Drawn directly, so DYNAMIC for the same reason as %sel. */
    TAG(SKIN_TOKEN_WORD_WRAP,          "wr", "I[ITS]", SKIN_REFRESH_DYNAMIC),

    /* String/arithmetic helpers. Flag rationale as in %tw vs %sel: %sl/%sf are
     * measurement fed to a conditional (the conditional drives redraw -> 0);
     * %ma/%pd can be drawn directly, so they carry DYNAMIC to redraw reliably. */
    TAG(SKIN_TOKEN_MATH,               "ma", "[IT]S[IT]", SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_STRLEN,             "sl", "[ITS]",      0),
    TAG(SKIN_TOKEN_STRFIND,            "sf", "[ITS][ITS]", 0),
    TAG(SKIN_TOKEN_PAD,                "pd", "I[ITS]",     SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_TRIM,               "trm","[ITS]S",     SKIN_REFRESH_DYNAMIC),

    /* What the row's list says of it, beyond the text and icon upstream's %LT
     * and %LI give: its kind (enum list_row_kind -- values never change), its
     * number among the list's tracks and its disc on a list of several, a
     * track row's length, a setting row's value and where a number sits in
     * its range, and whether it is playing. The arguments are %LT's: an
     * offset to another row, and "nowrap". */
    TAG(SKIN_TOKEN_LIST_ITEM_KIND,     "Lk", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_POSITION, "Lp", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_DISC,     "Ls", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_LENGTH,   "Lz", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_VALUE,    "Lv", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_RANGE,    "Lr", "|IS",        SKIN_REFRESH_DYNAMIC),
    TAG(SKIN_TOKEN_LIST_ITEM_PLAYING,  "LP", "|IS",        SKIN_REFRESH_DYNAMIC),
    /* A row of a list that is selecting: "m" ticked, "u" not, empty for a
     * row that cannot be and on any other list. A skin that uses it draws
     * the mark; one that does not gets "[x] " in the text. */
    TAG(SKIN_TOKEN_LIST_ITEM_MARKED,   "Lm", "|IS",        SKIN_REFRESH_DYNAMIC),

    /* The selected row's description, wherever it is used: on a list of
     * podcast episodes, the episode's comment tag, or a space where it has
     * none -- so %?LD says the list is one -- and empty on any other list
     * and on one whose episodes have no notes. For a %wt below the list.
     * (%LC is upstream's row column.) */
    TAG(SKIN_TOKEN_LIST_SELECTED_DESC, "LD", "",           SKIN_REFRESH_DYNAMIC),

    /* The list's header, from the browser's state as %LD is: bare, the kind
     * of header ("album") or empty; with a field word, that field (name,
     * artist, year, tracks, length, discs, genre); with "art", the cover
     * drawn in the middle of the viewport, and a corner radius after it. */
    TAG(SKIN_TOKEN_LIST_HEADER,        "LH", "|SI",        SKIN_REFRESH_DYNAMIC),

    /* %wt(text[,align]): draw text word-wrapped and aligned to fill the current
     * viewport, ellipsised on overflow -- or, with %s on its line, scrolled up
     * through it. A drawing tag (renders directly like %Sb), so DYNAMIC to
     * redraw as the text changes. */
    TAG(SKIN_TOKEN_TEXT_BOX,           "wt", "T|ST",       SKIN_REFRESH_DYNAMIC),

    /* The height of the line box text sits in. The drawing code already centres
     * a string inside it (print_line, draw/line.c) and fills it for
     * %Vs(invert) (style_line); nothing let a skin say what it was. Left alone
     * it is the font's height, so a viewport taller than its font draws the
     * text at the top and fills only part of it. Bare, or '-', means the
     * viewport's own height -- what a skinned list row wants: text centred in
     * the row and the selection covering all of it. */
    TAG(SKIN_TOKEN_LINE_HEIGHT,        "Vy", "|i",
        SKIN_REFRESH_STATIC | NOBREAK),

    /* %Vt(colour[,x,y,blur,opacity]): a drop shadow behind the viewport's
     * text, from here down. '-' for the colour turns it off again. The four
     * numbers are lowercase so each accepts '-' and the one after it stays
     * reachable; left out they give a soft shadow a pixel down and to the
     * right.
     *
     * Separate from %Vs rather than a mode of it: %Vs replaces the line style
     * wholesale, so a shadow written as one would have to be re-stated after
     * every colour or gradient change. */
    TAG(SKIN_TOKEN_VIEWPORT_TEXTSHADOW, "Vt", "s|iiii",
        SKIN_REFRESH_STATIC | NOBREAK),

    /* %Vk(top,height[,align]), on a viewport's own line: the viewport joins
     * the stack of every other naming the same region. Members keep their
     * order by declared y, and those declared at one y share a row. Each pass
     * a row is as tall as its tallest member on show -- 0 when none is -- and
     * the rows are packed and aligned t, c (the default) or b in the region.
     * A member that moves is cleared where it stood, which can take pixels
     * from a viewport outside the stack drawn earlier in the pass. */
    TAG(SKIN_TOKEN_VIEWPORT_STACK,     "Vk", "ii|s",
        SKIN_REFRESH_STATIC | NOBREAK),

    TAG(SKIN_TOKEN_UNKNOWN,            "",   "",      0)   /* terminator */
};
#undef TAG

/* Mirrors search_tag() in tag_table.c: n is the candidate length (name length
 * plus the '\0'); the name is truncated to n-1 characters for the compare. */
static const struct tag_info* search_custom(const char* name, int n)
{
    const struct tag_info* current = custom_tags;
    while (current->param_pos > 1
        && (current->param_pos != n || strncmp(current->name, name, n - 1) != 0))
    {
        current++;
    }
    return (current->param_pos <= 1) ? NULL : current;
}

const struct tag_info* find_custom_tag(const char *name)
{
    const struct tag_info *tag = NULL;
    int i = MAX_TAG_LENGTH;
    while (!tag && i > 1)
    {
        tag = search_custom(name, i);
        i--;
    }
    return tag;
}
