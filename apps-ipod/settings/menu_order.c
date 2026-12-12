/***************************************************************************
 * Loads, writes and compares one menu's reorderable row order.
 *
 * Pure: no firmware header beyond the C library, so the same file builds in
 * the firmware and in the host test (tools/menu-order-test).
 ****************************************************************************/

#include <string.h>
#include "menu_order.h"

/* Index of the key in desc->keys, or -1. 'len' is the token's length. */
static int key_index(const struct menu_order *desc, const char *key, size_t len)
{
    int i;

    for (i = 0; i < (int)desc->count && desc->keys[i]; i++)
        if (strlen(desc->keys[i]) == len
            && strncmp(desc->keys[i], key, len) == 0)
            return i;
    return -1;
}

/* Whether row 'idx' already stands in the first 'placed' entries of order. */
static bool already_placed(const struct menu_order *desc, unsigned placed,
                           int idx)
{
    unsigned i;

    for (i = 0; i < placed; i++)
        if (desc->order[i] == idx)
            return true;
    return false;
}

static char *skip_spaces(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

/* Entry i of the default order. A NULL dflt[] is the identity, which is
 * what every m6 menu uses: its default order is the source order. */
static unsigned char default_index(const struct menu_order *desc, unsigned i)
{
    return desc->dflt ? desc->dflt[i] : (unsigned char)i;
}

/* A load or a default changes order[] away from what rows[] shows: keep the
 * shown order, so menu_order_apply() can permute from it to the new one. */
static void begin_change(struct menu_order *desc)
{
    if (desc->applied && !desc->pending)
    {
        memcpy(desc->applied, desc->order, desc->count);
        desc->pending = true;
    }
}

void menu_order_set_default(struct menu_order *desc)
{
    unsigned i;

    begin_change(desc);
    for (i = 0; i < (unsigned)desc->count; i++)
        desc->order[i] = default_index(desc, i);
}

void menu_order_load(struct menu_order *desc, char *value)
{
    unsigned placed = 0;
    char *next = value;

    begin_change(desc);
    if (*value == '-')
    {
        menu_order_set_default(desc);
        return;
    }

    while (next && *next && placed < (unsigned)desc->count)
    {
        char *start = next, *end;
        int idx;

        next = strchr(next, ',');
        if (next)
            *next++ = '\0';
        start = skip_spaces(start);
        if ((end = strchr(start, ' ')))
            *end = '\0';
        if (!*start)
            continue;
        idx = key_index(desc, start, strlen(start));
        if (idx < 0 || already_placed(desc, placed, idx))
            continue;
        desc->order[placed++] = (unsigned char)idx;
    }

    /* Rows the string does not name keep their default placement, after the
     * rows it did name. */
    for (unsigned i = 0;
         i < (unsigned)desc->count && placed < (unsigned)desc->count; i++)
    {
        int idx = default_index(desc, i);

        if (!already_placed(desc, placed, idx))
            desc->order[placed++] = (unsigned char)idx;
    }
}

char *menu_order_write(const struct menu_order *desc, char *buf, int buf_len)
{
    int pos = 0;
    unsigned i;

    if (buf_len <= 0)
        return buf;
    buf[0] = '\0';
    for (i = 0; i < (unsigned)desc->count; i++)
    {
        const char *key = desc->keys[desc->order[i]];
        int len = (int)strlen(key);
        int sep = i ? 2 : 0;

        /* Room for the separator, the key and its NUL. A key that does not
         * fit whole is left out: it reads back as an unknown key, and its row
         * takes its default placement. */
        if (pos + sep + len >= buf_len)
            break;
        if (sep)
        {
            buf[pos++] = ',';
            buf[pos++] = ' ';
        }
        memcpy(&buf[pos], key, len);
        pos += len;
        buf[pos] = '\0';
    }
    return buf + pos;
}

bool menu_order_is_changed(const struct menu_order *desc)
{
    unsigned i;

    for (i = 0; i < (unsigned)desc->count; i++)
        if (desc->order[i] != default_index(desc, i))
            return true;
    return false;
}

/* ---- m6: the registry of every reorderable menu ------------------------- */

/* Descriptors bound to a live row array, in bind order. Static: the whole
 * registry costs one pointer per menu, never a row. */
static struct menu_order *registry[MENU_ORDER_MAX_DESCRIPTORS];
static unsigned registry_count;

void menu_order_bind(struct menu_order *desc, const void *rows,
                     unsigned elem_size)
{
    unsigned i, count;

    if (!desc || !rows || !desc->keys)
        return;

    count = 0;
    while (count < MENU_ORDER_ROWS_MAX && desc->keys[count])
        count++;

    if (!desc->rows)
    {
        /* First bind: the rows start in source order, so the tracked order is
         * the identity. A load before the bind already put its target in
         * order[], which is kept for the apply that follows. */
        if (!desc->pending)
            for (i = 0; i < count; i++)
                desc->order[i] = (unsigned char)i;
        for (i = 0; i < count; i++)
            desc->applied[i] = (unsigned char)i;
    }
    desc->count = (unsigned char)count;
    desc->rows = rows;
    desc->elem_size = (unsigned char)elem_size;

    /* Last bind wins: a descriptor binds once, and a second bind of another
     * descriptor to the same rows must be found first. */
    for (i = 0; i < registry_count; i++)
    {
        if (registry[i] == desc)
        {
            memmove(&registry[i], &registry[i + 1],
                    (registry_count - i - 1) * sizeof(registry[0]));
            registry_count--;
            break;
        }
    }
    if (registry_count < MENU_ORDER_MAX_DESCRIPTORS)
        registry[registry_count++] = desc;
}

struct menu_order *menu_order_of(const void *rows)
{
    unsigned i;

    if (!rows)
        return NULL;
    for (i = registry_count; i > 0; i--)
        if (registry[i - 1]->rows == rows)
            return registry[i - 1];
    return NULL;
}

void menu_order_apply(struct menu_order *desc)
{
    unsigned char tmp[sizeof(void *)];
    unsigned i;

    if (!desc || !desc->rows || !desc->applied || !desc->pending)
        return;
    if (desc->elem_size > sizeof(tmp))
        return;

    for (i = 0; i < (unsigned)desc->count; i++)
    {
        while (desc->applied[i] != desc->order[i])
        {
            unsigned char *row_i = (unsigned char *)desc->rows
                                   + i * desc->elem_size;
            unsigned char *row_j;
            unsigned j, v;

            /* Where the row now at i belongs: applied[i] names its default
             * index, and order[] holds that index at its target position. */
            for (j = 0; j < (unsigned)desc->count
                        && desc->order[j] != desc->applied[i]; j++)
                ;
            if (j == (unsigned)desc->count)
                break; /* not a permutation: stop instead of looping */
            row_j = (unsigned char *)desc->rows + j * desc->elem_size;

            memcpy(tmp, row_i, desc->elem_size);
            memcpy(row_i, row_j, desc->elem_size);
            memcpy(row_j, tmp, desc->elem_size);

            v = desc->applied[i];
            desc->applied[i] = desc->applied[j];
            desc->applied[j] = (unsigned char)v;
        }
    }
    desc->pending = false;
}

unsigned char menu_order_default_index(const struct menu_order *desc,
                                       unsigned pos)
{
    if (!desc || !desc->order || pos >= (unsigned)desc->count)
        return (unsigned char)pos;
    return desc->order[pos];
}

void menu_order_build_display(struct menu_order *desc, const void *dflt_rows)
{
    unsigned i;

    if (!desc || !desc->rows || !dflt_rows || !desc->order
        || !desc->applied || desc->elem_size == 0
        || desc->elem_size > sizeof(void *))
        return;

    for (i = 0; i < (unsigned)desc->count; i++)
    {
        unsigned char idx = menu_order_default_index(desc, i);

        memcpy((unsigned char *)desc->rows + i * desc->elem_size,
               (const unsigned char *)dflt_rows + idx * desc->elem_size,
               desc->elem_size);
        desc->applied[i] = idx;
    }
    desc->pending = false;
}

void menu_order_cfg_load(struct menu_order *desc, bool value, char *string)
{
    (void)value;
    menu_order_load(desc, string);
    menu_order_apply(desc);
}

char *menu_order_cfg_write(struct menu_order *desc, char *buf, int buf_len)
{
    return menu_order_write(desc, buf, buf_len);
}

bool menu_order_cfg_is_changed(struct menu_order *desc)
{
    return menu_order_is_changed(desc);
}

void menu_order_cfg_set_default(struct menu_order *desc)
{
    menu_order_set_default(desc);
    menu_order_apply(desc);
}

/* ---- m8: the hide-list codec and the label slug -------------------------- */

/* Index of the key in a key table, or -1. 'len' is the token's length. */
static int hide_key_index(const char *const *keys, unsigned count,
                          const char *key, size_t len)
{
    unsigned i;

    for (i = 0; i < count && keys[i]; i++)
        if (strlen(keys[i]) == len
            && strncmp(keys[i], key, len) == 0)
            return (int)i;
    return -1;
}

void menu_order_hide_clear(unsigned count, unsigned char *hidden)
{
    unsigned i;

    if (!hidden)
        return;
    for (i = 0; i < count; i++)
        hidden[i] = 0;
}

void menu_order_hide_parse(const char *const *keys, unsigned count,
                           char *value, unsigned char *hidden)
{
    char *next = value;

    if (!keys || !hidden)
        return;
    menu_order_hide_clear(count, hidden);
    if (!value || *value == '-')
        return;

    while (next && *next)
    {
        char *start, *end;
        int idx;

        start = next;
        next = strchr(start, ',');
        if (next)
            *next++ = '\0';
        while (*start == ' ' || *start == '\t')
            start++;
        end = start + strlen(start);
        while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = '\0';
        if (!*start)
            continue;
        idx = hide_key_index(keys, count, start, strlen(start));
        if (idx >= 0)
            hidden[idx] = 1;
    }
}

char *menu_order_hide_write(const char *const *keys, unsigned count,
                            const unsigned char *hidden, char *buf,
                            int buf_len)
{
    int pos = 0;
    int written = 0;
    unsigned i;

    if (!buf || buf_len <= 0)
        return buf;
    buf[0] = '\0';
    if (!keys || !hidden)
        return buf;
    for (i = 0; i < count && keys[i]; i++)
    {
        const char *key;
        int len, sep;

        if (!hidden[i])
            continue;
        key = keys[i];
        len = (int)strlen(key);
        sep = written ? 2 : 0;

        /* Room for the separator, the key and its NUL. A key that does not
         * fit whole is left out and reads back shown (the truncation rule
         * of menu_order_write). */
        if (pos + sep + len >= buf_len)
            break;
        if (sep)
        {
            buf[pos++] = ',';
            buf[pos++] = ' ';
        }
        memcpy(&buf[pos], key, len);
        pos += len;
        buf[pos] = '\0';
        written++;
    }
    return buf + pos;
}

bool menu_order_hide_is_changed(unsigned count,
                                const unsigned char *hidden)
{
    unsigned i;

    if (!hidden)
        return false;
    for (i = 0; i < count; i++)
        if (hidden[i])
            return true;
    return false;
}

void menu_order_key_from_label(const char *label, char *out,
                               unsigned out_len)
{
    unsigned limit, pos = 0;
    bool dash = true; /* a run at the start is trimmed, not written */

    if (!out || out_len == 0)
        return;
    limit = out_len - 1;
    if (limit > 12)
        limit = 12;

    if (label)
    {
        const unsigned char *p = (const unsigned char *)label;

        for (; *p && pos < limit; p++)
        {
            unsigned char c = *p;

            if (c >= 'A' && c <= 'Z')
                c = (unsigned char)(c - 'A' + 'a');
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            {
                out[pos++] = (char)c;
                dash = false;
            }
            else if (!dash)
            {
                out[pos++] = '-';
                dash = true;
            }
        }
    }
    while (pos > 0 && out[pos - 1] == '-')
        pos--;
    if (pos == 0)
    {
        const char *empty = "row";
        unsigned n = limit < 3 ? limit : 3;

        memcpy(out, empty, n);
        pos = n;
    }
    out[pos] = '\0';
}
