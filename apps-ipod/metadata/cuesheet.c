/***************************************************************************
 * Original code from RockBox
 * was: apps/cuesheet.c
 * Copyright (C) 2007 Nicolas Pennequin, Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Cuesheet support: finds and parses a .cue beside a track, then reports
 * which indexed sub-track is playing so the UI can show it as a separate
 * song.
 ****************************************************************************/

#include "draw/screen_access.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <ctype.h>
#include <string.h>
#include "system.h"
#include "audio.h"
#include "kernel.h"
#include "rbpaths.h"
#include "logf.h"
#include "system/strutil.h"
#include "widgets/list.h"
#include "input/action.h"
#include "system/shutdown.h"         /* default_event_handler */
#include "lang.h"
#include "debug.h"
#include "settings/settings.h"
#include "system/app_buffer.h"
#include "audio/playback.h"
#include "cuesheet.h"
#include "screens/playback/wps.h"
#include "string-extra.h"
#include "rbunicode.h"
#include "screens/browse/browser.h"
#include "speech/talk.h"
#include "pathfuncs.h"

#define CUE_DIR ROCKBOX_DIR "/cue"

void cue_init(struct cuesheet *cue)
{
    memset(cue, 0, sizeof(struct cuesheet));
    cue->text_used = 1;   /* text[0] is the empty name */
}

uint16_t cue_add_text(struct cuesheet *cue, const char *s)
{
    size_t room = sizeof(cue->text) - cue->text_used;
    size_t len = strlen(s);
    uint16_t at = cue->text_used;

    if (len > MAX_NAME*3)
        len = MAX_NAME*3;
    if (room == 0)
        return 0;
    if (len > room - 1)
        len = room - 1;
    /* Not into the middle of a UTF-8 sequence */
    while (len > 0 && ((unsigned char)s[len] & 0xc0) == 0x80)
        len--;
    if (len == 0)
        return 0;

    memcpy(cue->text + at, s, len);
    cue->text[at + len] = '\0';
    cue->text_used += len + 1;
    return at;
}

static bool search_for_cuesheet(const char *path, struct cuesheet_file *cue_file)
{
    size_t len;
    char cuepath[MAX_PATH];
    char *dot, *slash_cuepath;
    const char *slash;

    cue_file->pos = 0;
    cue_file->size = 0;
    cue_file->path[0] = '\0';
    slash = strrchr(path, '/');
    if (!slash)
        return false;
    len = strlcpy(cuepath, path, MAX_PATH);
    slash_cuepath = &cuepath[slash - path];
    dot = strrchr(slash_cuepath, '.');
    if (dot)
        strmemccpy(dot, ".cue", MAX_PATH - (dot-cuepath));

    if (!dot || !file_exists(cuepath))
    {
        strcpy(cuepath, CUE_DIR);
        if (strlcat(cuepath, slash, MAX_PATH) >= MAX_PATH)
            goto skip; /* overflow */
        dot = strrchr(cuepath, '.');
        if (dot)
            strcpy(dot, ".cue");
        if (!file_exists(cuepath))
        {
skip:
            if ((len+4) >= MAX_PATH)
                return false;
            strmemccpy(cuepath, path, MAX_PATH);
            strlcat(cuepath, ".cue", MAX_PATH);
            if (!file_exists(cuepath))
                return false;
        }
    }

    strmemccpy(cue_file->path, cuepath, MAX_PATH);
    return true;
}

bool look_for_cuesheet_file(struct mp3entry *track_id3, struct cuesheet_file *cue_file)
{
    /* DEBUGF("look for cue file\n"); */
    /* An embedded "cuesheet" of chapters (CHAR_ENC_MP4_CHPL and up) is not
     * text: the chapter readers in chapters.c take those files. */
    if (track_id3->has_embedded_cuesheet
        && track_id3->embedded_cuesheet.encoding < CHAR_ENC_MP4_CHPL)
    {
        cue_file->pos = track_id3->embedded_cuesheet.pos;
        cue_file->size = track_id3->embedded_cuesheet.size;
        cue_file->encoding = track_id3->embedded_cuesheet.encoding;
        strmemccpy(cue_file->path, track_id3->path, MAX_PATH);
        return true;
    }

    return search_for_cuesheet(track_id3->path, cue_file);
}

static char *get_string(const char *line)
{
    char *start, *end;

    start = strchr(line, '"');
    if (!start)
    {
        start = strchr(line, ' ');

        if (!start)
            return NULL;
    }

    end = strchr(++start, '"');
    if (end)
        *end = '\0';

    return start;
}

static unsigned long parse_cue_index(const char *line)
{
    /* assumes strncmp(line, "INDEX 01", 8) & NULL terminated string */
    /* INDEX 01 MM:SS:FF\0 (00:00:00\0 - 99:99:99\0)*/
    const unsigned field_m[3] = {60 * 1000, 1000, 13}; /* MM:SS:~FF*/
    const unsigned field_max[3] = {30000, 59, 74}; /* MM, SS, FF */
    const char f_sep = ':';
    int field = -1;
    unsigned long offset = 0; /* ms from start of track */
    unsigned long value = 0;
    while (*line)
    {
        if (!isdigit(*line))  /* search for numbers */
        {
            line++;
            continue;
        }

        while (isdigit(*line))
        {
            value = 10 * value + (*line - '0');
            if (field >= 0 && value > field_max[field]) /* Sanity check bail early */
                return 0;
            line++;
        }

        if (field < 0) /*Filter INDEX 01*/
        {
            /* safe to assume value == 1 */
        }
        else if (field <= 2)
        {
            while(*line && *line != f_sep)
                    line++;

            if (*line || field == 2) /* if *line valid we found f_sep */
                offset += (unsigned long) field_m[field] * value;
        }
        else
            break;

        value = 0;
        field++;
    }

    return offset;
}

enum eCS_SUPPORTED_TAGS {
    eCS_TRACK = 0, eCS_INDEX_01, eCS_TITLE,
    eCS_PERFORMER, eCS_SONGWRITER, eCS_FILE,
    eCS_COUNT_TAGS_COUNT, eCS_NOTFOUND = -1
};

static enum eCS_SUPPORTED_TAGS cuesheet_tag_get_option(const char *option)
{
    #define CS_OPTN(str) {str, sizeof(str)-1}
    static const struct cs_option_t {
        const char *str;
        const int len;
    } cs_options[eCS_COUNT_TAGS_COUNT + 1] = {
        [eCS_TRACK] = CS_OPTN("TRACK"),
        [eCS_INDEX_01] = CS_OPTN("INDEX 01"),
        [eCS_TITLE] =CS_OPTN("TITLE"),
        [eCS_PERFORMER] =CS_OPTN("PERFORMER"),
        [eCS_SONGWRITER] =CS_OPTN("SONGWRITER"),
        [eCS_FILE] =CS_OPTN("FILE"),
        [eCS_COUNT_TAGS_COUNT] = {NULL, 0} /*SENTINEL*/
    };

    const struct cs_option_t *op;
    for (int i=0; ((op=&cs_options[i]))->str != NULL; i++)
    {
        if (strncmp(option, op->str, op->len) == 0)
            return i;
    }
    return eCS_NOTFOUND;
#undef CS_OPTN
}

/* parse cuesheet "cue_file" and store the information in "cue" */
bool parse_cuesheet(struct cuesheet_file *cue_file, struct cuesheet *cue)
{
    char line[MAX_PATH];
    char *s;
    unsigned char char_enc = CHAR_ENC_ISO_8859_1;
    bool is_embedded = false;
    int line_len;
    int bytes_left = 0;
    int read_bytes = MAX_PATH;
    unsigned char utf16_buf[MAX_PATH];

    int fd = open(cue_file->path, O_RDONLY, 0644);
    if(fd < 0)
        return false;
    if (cue_file->pos > 0)
    {
        is_embedded = true;
        lseek(fd, cue_file->pos, SEEK_SET);
        bytes_left = cue_file->size;
        char_enc = cue_file->encoding;
    }

    /* Look for a Unicode BOM */
    unsigned char bom_read = 0;
    if (read(fd, line, BOM_UTF_8_SIZE) > 0)
    {
        if(!memcmp(line, BOM_UTF_8, BOM_UTF_8_SIZE))
        {
            char_enc = CHAR_ENC_UTF_8;
            bom_read = BOM_UTF_8_SIZE;
        }
        else
        {
            bool le;
            if (utf16_has_bom(line, &le))
            {
                char_enc = le ? CHAR_ENC_UTF_16_LE : CHAR_ENC_UTF_16_BE;
                bom_read = BOM_UTF_16_SIZE;
            }
        }
    }

    if (bom_read < BOM_UTF_8_SIZE)
        lseek(fd, cue_file->pos + bom_read, SEEK_SET);
    if (is_embedded)
    {
        if (bom_read  > 0)
            bytes_left -= bom_read;
        if (read_bytes > bytes_left)
            read_bytes = bytes_left;
    }

    /* Initialization */
    cue_init(cue);
    strcpy(cue->path, cue_file->path);
    cue->curr_track = cue->tracks;

    if (is_embedded)
        strcpy(cue->file, cue->path);

    while ((line_len = read_line(fd, line, read_bytes)) > 0)
    {
        if (char_enc == CHAR_ENC_UTF_16_LE)
        {
            s = utf16decode(line, utf16_buf, line_len>>1, sizeof(utf16_buf) - 1, true);
            /* terminate the string at the newline */
            *s = '\0';
            strcpy(line, utf16_buf);
            /* chomp the trailing 0 after the newline */
            lseek(fd, 1, SEEK_CUR);
            line_len++;
        }
        else if (char_enc == CHAR_ENC_UTF_16_BE)
        {
            s = utf16decode(line, utf16_buf, line_len>>1, sizeof(utf16_buf) - 1, false);
            *s = '\0';
            strcpy(line, utf16_buf);
        }
        s = skip_whitespace(line);

/*   RECOGNIZED  TAGS ***********************
*    eCS_TRACK = 0, eCS_INDEX_01, eCS_TITLE,
*    eCS_PERFORMER, eCS_SONGWRITER, eCS_FILE,
*/
        enum eCS_SUPPORTED_TAGS option = cuesheet_tag_get_option(s);
        if (option == eCS_TRACK)
        {
            /* Stop at a track past the last that fits, not straight after
               reading the last one, which still needs its index and title */
            if (cue->track_count >= MAX_TRACKS)
                break;
            cue->track_count++;
        }
        else if (option == eCS_INDEX_01)
        {
#if 0
            s = strchr(s,' ');
            s = skip_whitespace(s);
            s = strchr(s,' ');
            s = skip_whitespace(s);
            cue->tracks[cue->track_count-1].offset = 60*1000 * atoi(s);
            s = strchr(s,':') + 1;
            cue->tracks[cue->track_count-1].offset += 1000 * atoi(s);
            s = strchr(s,':') + 1;
            cue->tracks[cue->track_count-1].offset += 13 * atoi(s);
#else
            cue->tracks[cue->track_count-1].offset = parse_cue_index(s);
#endif
        }
        else if (option != eCS_NOTFOUND)
        {
            char *dest = NULL;
            uint16_t *text = NULL;  /* a track's name, kept in cue->text */
            char *string = get_string(s);
            if (!string)
                break;

            size_t count = MAX_NAME*3 + 1;
            struct cue_track_info *track = cue->track_count > 0
                ? &cue->tracks[cue->track_count-1] : NULL;

            switch (option)
            {
                case eCS_TITLE: /* TITLE */
                    if (track)
                        text = &track->title;
                    else
                        dest = cue->title;
                    break;

                case eCS_PERFORMER: /* PERFORMER */
                    if (track)
                        text = &track->performer;
                    else
                        dest = cue->performer;
                    break;

                case eCS_SONGWRITER: /* SONGWRITER */
                    if (track)
                        text = &track->songwriter;
                    else
                        dest = cue->songwriter;
                    break;

                case eCS_FILE: /* FILE */
                    if (is_embedded || cue->track_count > 0)
                        break;

                    dest = cue->file;
                    count = MAX_PATH;
                    break;
                case eCS_TRACK:
                    /*Fall-Through*/
                case eCS_INDEX_01:
                    /*Fall-Through*/
                case eCS_COUNT_TAGS_COUNT:
                    /*Fall-Through*/
                case eCS_NOTFOUND: /*Shouldn't happen*/
                    logf(HZ * 2, "Bad Tag %d @ %s", (int) option, __func__);
                    dest = NULL;
                    break;
            }

            /* utf16_buf is free once the line is decoded into line[] */
            if (text)
                dest = (char *)utf16_buf;

            if (dest)
            {
                char *start = dest;

                if (char_enc == CHAR_ENC_ISO_8859_1)
                {
                    dest = iso_decode_ex(string, dest, -1,
                        strlen(string), count - 1);
                    *dest = '\0';
                }
                else
                {
                    strmemccpy(dest, string, count);
                }

                if (text)
                    *text = cue_add_text(cue, start);
            }
        }

        if (is_embedded)
        {
            bytes_left -= line_len;
            if (bytes_left <= 0)
                break;
            if (bytes_left < read_bytes)
                read_bytes = bytes_left;
        }
    }
    close(fd);

    /* If just a filename, add path information from cuesheet path */
    if (*cue->file && !strrchr(cue->file, '/'))
    {
        strcpy(line, cue->file);
        strcpy(cue->file, cue->path);
        char *slash = strrchr(cue->file, '/');
        if (!slash++) slash = cue->file;
        strmemccpy(slash, line, MAX_PATH - (slash - cue->file));
    }

    /* If some songs don't have performer info, we copy the cuesheet performer */
    uint16_t performer = cue_add_text(cue, cue->performer);
    uint16_t songwriter = cue_add_text(cue, cue->songwriter);
    int i;
    for (i = 0; i < cue->track_count; i++)
    {
        if (!cue->tracks[i].performer)
            cue->tracks[i].performer = performer;

        if (!cue->tracks[i].songwriter)
            cue->tracks[i].songwriter = songwriter;
    }

    /* A sheet with no tracks has nothing to show or skip between */
    return cue->track_count > 0;
}

/* takes care of seeking to a track in a playlist
 * returns false if audio  isn't playing */
static bool seek(unsigned long pos)
{
    if (!(audio_status() & AUDIO_STATUS_PLAY))
    {
        return false;
    }
    else
    {
        audio_pre_ff_rewind();
        audio_ff_rewind(pos);
        return true;
    }
}

/* returns the index of the track currently being played
   and updates the information about the current track. */
int cue_find_current_track(struct cuesheet *cue, unsigned long curpos)
{
    int i=0;
    /* A track starts at its offset, so a seek onto one lands inside it */
    while (i < cue->track_count-1 && cue->tracks[i+1].offset <= curpos)
        i++;

    cue->curr_track_idx = i;
    cue->curr_track = cue->tracks + i;
    return i;
}

/* Shared by the voice callback and the play branch below, which run on the
 * same thread and never overlap. On the stack it would be a second MAX_PATH
 * buffer in a screen that already carries one. */
static char cue_path_buf[MAX_PATH+1];

/* callback that gives list item titles for the cuesheet browser */
static const char* list_get_name_cb(int selected_item,
                                    void *data,
                                    char *buffer,
                                    size_t buffer_len)
{
    struct cuesheet *cue = (struct cuesheet *)data;

    if (cue->chapters)
    {
        int i = selected_item;

        if (cue->resume_row)
        {
            if (i == 0)
            {
                strmemccpy(buffer, str(LANG_BOOK_RESUME), buffer_len);
                return buffer;
            }
            i--;
        }

        snprintf(buffer, buffer_len, "%02d. %s", i+1,
                 cue_text(cue, cue->tracks[i].title));
    }
    else if (selected_item & 1)
        strmemccpy(buffer, cue_text(cue, cue->tracks[selected_item/2].title),
                   buffer_len);
    else
        snprintf(buffer, buffer_len, "%02d. %s", selected_item/2+1,
                 cue_text(cue, cue->tracks[selected_item/2].performer));

    return buffer;
}

/* Every row plays, except the Resume row above a book's chapters. */
static enum list_row_kind list_get_kind_cb(int selected_item, void *data)
{
    struct cuesheet *cue = (struct cuesheet *)data;

    if (cue->chapters && cue->resume_row && selected_item == 0)
        return LIST_ROW_COMMAND;
    return LIST_ROW_TRACK;
}

/* Voices a row: the track number, then the performer and the title, using
 * talk clips from the cuesheet's own directory where it has them. */
static int cuesheet_list_voice_cb(int list_index, void* data)
{
    struct cuesheet *cue = (struct cuesheet *) data;
    int index = cue->chapters ? list_index : list_index / 2;
    const char *nameptr;
    size_t dirlen;

    if (cue->chapters)
    {
        if (cue->resume_row)
        {
            if (list_index == 0)
            {
                talk_id(LANG_BOOK_RESUME, true);
                return 0;
            }
            index--;
        }

        /* A chapter has no directory of talk clips to draw on, so its name
           is spelled rather than looked up. */
        talk_id(LANG_CHAPTER, true);
        talk_number(index + 1, true);
        talk_name(cue_text(cue, cue->tracks[index].title), true);
        return 0;
    }

    talk_id(LANG_PLAYTIME_TRACK, true);
    talk_number(index + 1, true);

    dirlen = path_dirname(cue->file, &nameptr);
    strmemccpy(cue_path_buf, cue->file, MIN(dirlen + 1, sizeof(cue_path_buf)));

    talk_file_or_spell(cue_path_buf,
                       cue_text(cue, cue->tracks[index].performer),
                       TALK_IDARRAY(LANG_ID3_ARTIST), true);
    talk_file_or_spell(cue_path_buf, cue_text(cue, cue->tracks[index].title),
                       TALK_IDARRAY(LANG_ID3_TITLE), true);

    return 0;
}

enum cue_browse_result browse_cuesheet(struct cuesheet *cue)
{
    struct gui_synclist lists;
    int action;
    bool done = false;
    enum cue_browse_result chose = CUE_BROWSE_NONE;

    /* The Resume row sits above the chapters, so every row below it is one
       further down than its chapter. */
    int first = cue->resume_row ? 1 : 0;
    char title[MAX_PATH];
    int len;

    /* A cuesheet track carries a performer above its title; a chapter does
       not, so it takes a single row the way a track list reads. */
    int rows = cue->chapters ? 1 : 2;

    struct cuesheet_file cue_file;
    struct mp3entry *id3 = audio_current_track();

    if (*cue->performer)
        len = snprintf(title, sizeof(title), "%s: %s", cue->performer,
                       cue->title);
    else
        len = snprintf(title, sizeof(title), "%s", cue->title);

    if ((unsigned) len > sizeof(title))
        title[sizeof(title) - 2] = '~'; /* give indication of truncation */

    gui_synclist_init(&lists, list_get_name_cb, cue, false, rows, NULL);
    gui_synclist_set_nb_items(&lists, rows*cue->track_count + first);
    gui_synclist_set_title(&lists, title, 0);
    gui_synclist_set_row_callbacks(&lists, list_get_kind_cb, NULL, NULL);

    if(global_settings.talk_menu)
        gui_synclist_set_voice_callback(&lists, cuesheet_list_voice_cb);

    /* A book opened from the shelf starts on its Resume row, which is the
       gesture that carries on where it was left. Otherwise the list opens on
       the chapter playing now. */
    if (cue->resume_row)
        gui_synclist_select_item(&lists, 0);
    else if (id3)
    {
        gui_synclist_select_item(&lists,
                                 rows*cue_find_current_track(cue, id3->elapsed));
    }

    /* The loop below redraws at the top of every pass, so the opening frame is
       settled here rather than there -- the alternative settles again on every
       keypress. */
    gui_synclist_draw_settled(&lists);
    gui_synclist_speak_item(&lists);

    while (!done)
    {
        gui_synclist_draw(&lists);
        action = get_action(CONTEXT_LIST,
                            list_do_action_timeout(&lists, TIMEOUT_BLOCK));
        if (gui_synclist_do_button(&lists, &action))
            continue;
        switch (action)
        {
            case ACTION_STD_OK:
            {
                bool startit = true;
                int sel = gui_synclist_get_sel_pos(&lists);
                unsigned long elapsed;

                if (cue->resume_row && sel == 0)
                {
                    chose = CUE_BROWSE_RESUME;
                    done = true;
                    break;
                }

                elapsed = cue->tracks[(sel - first)/rows].offset;

                id3 = audio_current_track();
                if (id3 && *id3->path)
                {
                    if (cue->chapters)
                    {
                        /* A chapter list belongs to the one file it was
                           read from: seek within that file when it is the
                           one playing, and start it otherwise. */
                        startit = strcmp(id3->path, cue->file) != 0;
                    }
                    else
                    {
                        look_for_cuesheet_file(id3, &cue_file);
                        if (!strcmp(cue->path, cue_file.path))
                            startit = false;
                    }
                }

                if (!startit)
                    startit = !seek(elapsed);

                /* A chapter is a place in one file, so the list has done its
                   job the moment the seek lands -- or the book starts. Either
                   way it closes and leaves the player showing where it went. */
                if (!startit)
                {
                    if (cue->chapters)
                    {
                        chose = CUE_BROWSE_PLAYED;
                        done = true;
                    }
                    break;
                }

                /* The book is not the one playing. A cuesheet names a file
                   in a directory and can be started from here; a book opened
                   from the shelf has its playlist built out of the database,
                   so only the caller knows how to start it. */
                if (cue->chapters)
                {
                    cue->curr_track_idx = (sel - first)/rows;
                    cue->curr_track = cue->tracks + cue->curr_track_idx;
                    chose = CUE_BROWSE_START;
                    done = true;
                    break;
                }

                if (!*cue->file)
                    break;

                strmemccpy(cue_path_buf, cue->file, sizeof(cue_path_buf));
                char *fname = strrsplt(cue_path_buf, '/');
                char *dirname = fname <= cue_path_buf + 1 ? "/" : cue_path_buf;
                bookmark_play(dirname, 0, elapsed, 0, current_tick, fname);
                break;
                } /* ACTION_STD_OK */

            case ACTION_STD_CANCEL:
                done = true;
                break;
            default:
                /* This loop owns the button queue while the screen is up, so
                 * a USB connect has to be handled here rather than dropped:
                 * the storage handover waits for the acknowledgement
                 * default_event_handler() sends, and leaves the host looking
                 * at an empty drive until it arrives. */
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                {
                    chose = CUE_BROWSE_USB;
                    done = true;
                }
                break;
        }
    }

    return chose;
}

bool display_cuesheet_content(char* filename)
{
    size_t bufsize = 0;
    struct cuesheet_file cue_file;
    struct cuesheet *cue = (struct cuesheet *)app_get_buffer(&bufsize, "cuesheet");
    if (!cue || bufsize < sizeof(struct cuesheet))
        return false;

    strmemccpy(cue_file.path, filename, MAX_PATH);
    cue_file.pos = 0;
    cue_file.size = 0;

    if (!parse_cuesheet(&cue_file, cue))
        return false;

    browse_cuesheet(cue);
    return true;
}

/* skips backwards or forward in the current cuesheet
 * the return value indicates whether we're still in a cusheet after skipping
 * it also returns false if we weren't in a cuesheet.
 * direction should be 1 or -1.
 */
bool curr_cuesheet_skip(struct cuesheet *cue, int direction, unsigned long curr_pos)
{
    int track = cue_find_current_track(cue, curr_pos);

    if (direction >= 0 && track == cue->track_count - 1)
    {
        /* we want to get out of the cuesheet */
        return false;
    }
    else
    {
        if (!(direction <= 0 && track == 0))
        {
            /* If skipping forward, skip to next cuesheet segment. If skipping
            backward before DEFAULT_SKIP_THRESH milliseconds have elapsed, skip
            to previous cuesheet segment. If skipping backward after
            DEFAULT_SKIP_THRESH seconds have elapsed, skip to the start of the
            current cuesheet segment */
            if (direction == 1 ||
                  ((curr_pos - cue->tracks[track].offset) < DEFAULT_SKIP_THRESH))
            {
                track += direction;
            }
        }

        seek(cue->tracks[track].offset);
        return true;
    }

}

static inline void draw_veritcal_line_mark(struct screen * screen,
                                           int x, int y, int h)
{
    screen->set_drawmode(DRMODE_COMPLEMENT);
    screen->vline(x, y, y+h-1);
}

/* draw the cuesheet markers for a track of length "tracklen",
   between (x,y) and (x+w,y) */
void cue_draw_markers(struct screen *screen, struct cuesheet *cue,
                      unsigned long tracklen,
                      int x, int y, int w, int h)
{
    int i,xi;
    unsigned long tracklen_seconds = tracklen/1000; /* duration in seconds */

    for (i=1; i < cue->track_count; i++)
    {
        /* Convert seconds prior to multiplication to avoid overflow. */
        xi = x + (w * (cue->tracks[i].offset/1000)) / tracklen_seconds;
        draw_veritcal_line_mark(screen, xi, y, h);
    }
}

bool cuesheet_subtrack_changed(struct mp3entry *id3)
{
    struct cuesheet *cue = id3->cuesheet;
    if (cue && (id3->elapsed < cue->curr_track->offset
            || (cue->curr_track_idx < cue->track_count - 1
                && id3->elapsed >= (cue->curr_track+1)->offset)))
    {
        cue_find_current_track(cue, id3->elapsed);
        return true;
    }
    return false;
}
