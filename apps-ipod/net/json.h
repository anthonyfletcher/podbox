/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * JSON written into a caller's buffer, for the web server's answers. One
 * writer at a time: the stack's thread.
 ****************************************************************************/
#ifndef NET_JSON_H
#define NET_JSON_H

#include <stdbool.h>

void json_begin(char *buf, int max);
int json_length(void);
/* Whether anything has been cut off for want of room */
bool json_full(void);
/* Where the output is now, and back to there: a list item that did not fit
 * is taken out whole */
int json_mark(void);
void json_rewind(int mark);

void json_cat(const char *fmt, ...);
/* A string quoted and escaped, cut at 256 bytes of input */
void json_str(const char *s);
/* ,"key":"value" */
void json_key_str(const char *key, const char *value);

/* Reading a request's body, a flat object: the text after "key":, or NULL
 * when the key is absent; and whether that is the string "word" */
const char *json_value(const char *body, const char *key);
bool json_is(const char *body, const char *key, const char *word);

#endif
