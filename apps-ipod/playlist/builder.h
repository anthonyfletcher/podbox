/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to builder.c: playlists built from rules over the library.
 ****************************************************************************/

#ifndef _BUILDER_H
#define _BUILDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Rules in the list, a group counting as one, and in each group */
#define BUILDER_LIST_MAX   16
#define BUILDER_GROUP_MAX  8
#define BUILDER_GROUPS     8
/* Values one rule can hold On, and the text of all of a playlist's values */
#define BUILDER_VALUES_MAX 32
#define BUILDER_POOL       2048
#define BUILDER_NAME_MAX   64

enum builder_field
{
    BUILDER_GENRE = 0,
    BUILDER_ARTIST,
    BUILDER_ALBUMARTIST,
    BUILDER_ALBUM,
    BUILDER_COMPOSER,
    BUILDER_GROUPING,
    BUILDER_DECADE,
    BUILDER_YEAR,
    BUILDER_RATING,
    BUILDER_PLAYCOUNT,
    BUILDER_LENGTH,             /* minutes */
    BUILDER_ADDED,              /* days */
    BUILDER_FIELDS,
    BUILDER_GROUP = BUILDER_FIELDS,
};

enum builder_op
{
    BUILDER_IS = 0,
    BUILDER_ISNOT,
    BUILDER_BEFORE,
    BUILDER_AFTER,
    BUILDER_BETWEEN,
    BUILDER_ATLEAST,
    BUILDER_ATMOST,
    BUILDER_SHORTER,
    BUILDER_LONGER,
    BUILDER_WITHIN,             /* in the last a days */
    BUILDER_NOTWITHIN,
    BUILDER_OPS,
};

enum builder_choose
{
    BUILDER_RANDOM = 0,
    BUILDER_MOST_PLAYED,
    BUILDER_LEAST_RECENT,
    BUILDER_RECENTLY_ADDED,
    BUILDER_HIGHEST_RATED,
    BUILDER_CHOOSES,
};

enum builder_limit
{
    BUILDER_ALL = 0,
    BUILDER_SONGS,
    BUILDER_HOURS,
};

struct builder_rule
{
    uint8_t  field;             /* enum builder_field */
    uint8_t  op;                /* enum builder_op */
    uint8_t  n_vals;            /* text and decade rules: values On */
    int8_t   group;             /* a group: its list in groups[] */
    uint16_t vals;              /* offset of the first value in the pool */
    int32_t  a, b;              /* numbers: a, and b for Between */
};

struct builder_list
{
    bool any;                   /* Match Any, else All */
    bool used;                  /* a group's list in use */
    uint8_t n;
    struct builder_rule r[BUILDER_LIST_MAX];
};

struct builder_playlist
{
    struct builder_list top;
    struct builder_list groups[BUILDER_GROUPS];
    uint8_t limit;              /* enum builder_limit */
    uint16_t limit_n;           /* songs or hours */
    uint8_t choose;             /* enum builder_choose */
    bool update;                /* Keep Up to Date */
    bool spoken_out;            /* Leave Out Spoken Word */
    int32_t made;               /* the database's commit it was made at */
    uint16_t pool_used;
    char pool[BUILDER_POOL];    /* values, each ending in a NUL */
};

/* A new playlist: no rules, the options at their defaults */
void builder_clear(struct builder_playlist *pl);

static inline bool builder_has_values(int field)
{
    return field <= BUILDER_DECADE;
}

/* A rule's value i, in the pool */
const char *builder_value(const struct builder_playlist *pl,
                          const struct builder_rule *r, int i);
/* Set a rule's values from a list of texts, compacting the pool. False when
 * the pool or the rule is full. */
bool builder_set_values(struct builder_playlist *pl, struct builder_rule *r,
                        const char *const *vals, int n);
/* Remove rule n of list l, freeing a group's list and its values */
void builder_remove(struct builder_playlist *pl, struct builder_list *l,
                    int n);
/* A free group list, or -1 */
int builder_new_group(struct builder_playlist *pl);

/* The rule as a short sentence: "Genre is Jazz or Soul" */
void builder_describe(const struct builder_playlist *pl,
                      const struct builder_rule *r, char *buf, size_t size);
/* The whole playlist as one sentence, rules and options */
void builder_sentence(const struct builder_playlist *pl, char *buf,
                      size_t size);
/* Choose By's word for 'choose' */
const char *builder_choose_name(int choose);

/* Whether the library can be read: the database in RAM */
bool builder_offered(void);

/* How many tracks the rules match, ignoring the limit; -1 when the library
 * cannot be read. The second counts one group's rules alone. */
int builder_count(const struct builder_playlist *pl);
int builder_count_group(const struct builder_playlist *pl, int group);

/* A field's name, as the screens show it */
void builder_field_name(int field, char *buf, size_t size);
/* A rule's value i as shown: a decade as "1980s" */
void builder_value_text(const struct builder_playlist *pl,
                        const struct builder_rule *r, int i, char *buf,
                        size_t size);
/* A rating in stars, half stars as ".5" */
void builder_stars(int rating, char *buf, size_t size);

/* The values a field holds in the library, with their track counts, for the
 * values list. Returns how many, sorted as the Library sorts them. Each is
 * read with builder_values_name(); 'left_out' is set when there were more
 * than the list holds. UI thread. */
int builder_values_survey(int field, bool spoken_out, bool *left_out);
bool builder_values_name(int n, char *buf, size_t size);
int builder_values_count(int n);
/* The library's first and last year, 0 when it has none */
void builder_year_range(int *first, int *last);

/* Write the playlist to 'file' (a full path). An 'update' of a Random
 * playlist keeps the tracks the file holds that still match, in their order.
 * Returns how many tracks it holds, 0 for none written, -1 on failure. */
int builder_save(const struct builder_playlist *pl, const char *file,
                 bool update);

/* Read the rules heading 'file'. False for a plain playlist. */
bool builder_load(struct builder_playlist *pl, const char *file);
/* Whether 'file' is a built playlist kept up to date */
bool builder_kept_up_to_date(const char *file);
/* Turn Keep Up to Date off in 'file', leaving its tracks */
bool builder_stop_updating(const char *file);
/* Before a hand edit is saved over 'file': asks to stop keeping it up to
 * date when it is. True when the edit may go ahead. */
bool builder_ask_hand_edit(const char *file);

/* The background task that keeps built playlists up to date */
void builder_init(void);

#endif /* _BUILDER_H */
