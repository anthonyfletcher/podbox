/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * JSON written into a caller's buffer. Output that does not fit is cut off
 * and remembered, so a caller can rewind to a mark and send what fitted.
 ****************************************************************************/
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "net/json.h"

#define STRING_MAX              256

static char *out;
static int out_max, len;
static bool full;

void json_begin(char *buf, int max)
{
    out = buf;
    out_max = max;
    len = 0;
    full = false;
    out[0] = '\0';
}

int json_length(void)
{
    return len;
}

bool json_full(void)
{
    return full;
}

int json_mark(void)
{
    return len;
}

void json_rewind(int mark)
{
    len = mark;
    full = false;
    out[len] = '\0';
}

void json_cat(const char *fmt, ...)
{
    va_list ap;
    int n;

    if(full)
        return;
    va_start(ap, fmt);
    n = vsnprintf(out + len, out_max - len, fmt, ap);
    va_end(ap);
    if(n >= out_max - len) {
        full = true;
        len = out_max - 1;
    } else {
        len += n;
    }
}

void json_str(const char *s)
{
    json_cat("\"");
    for(int n = 0; *s && n < STRING_MAX && !full; s++, n++) {
        unsigned char ch = *s;

        if(ch == '"' || ch == '\\')
            json_cat("\\%c", ch);
        else if(ch < 0x20)
            json_cat("\\u%04x", ch);
        else if(len < out_max - 1)
            out[len++] = ch;
        else
            full = true;
    }
    out[len] = '\0';
    json_cat("\"");
}

const char *json_value(const char *body, const char *key)
{
    int n = strlen(key);
    const char *p = body;

    while((p = strchr(p, '"'))) {
        p++;
        if(strncmp(p, key, n) == 0 && p[n] == '"') {
            p += n + 1;
            while(*p == ' ')
                p++;
            if(*p != ':')
                return NULL;
            p++;
            while(*p == ' ')
                p++;
            return p;
        }
    }
    return NULL;
}

bool json_is(const char *body, const char *key, const char *word)
{
    const char *v = json_value(body, key);
    int n = strlen(word);

    return v && v[0] == '"' && strncmp(v + 1, word, n) == 0
           && v[n + 1] == '"';
}

void json_key_str(const char *key, const char *value)
{
    json_cat(",\"%s\":", key);
    json_str(value);
}
