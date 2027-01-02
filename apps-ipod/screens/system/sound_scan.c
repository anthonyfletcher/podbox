/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Measures every track in the library and writes the sound index.
 *
 * The whole of this screen is one loop: walk the database, decode a window of
 * each track that has no current record, and append what it measured. It runs
 * for hours and its design follows from that rather than from anything about
 * the analysis.
 *
 * Three rules fall out of the duration. It runs only on the charger, and asks
 * for one *after* explaining itself rather than before -- someone who does not
 * yet know what this is cannot be expected to have plugged in for it. Losing
 * the charger pauses it rather than ending it: a player running unpowered with
 * the disk awake is the worst state it can be in, but so is a message the user
 * cannot act on before the screen closes. And stopping never loses anything --
 * the index is appended to as it goes, so there are two endings and both keep
 * what was measured.
 *
 * While it runs the player charges without mounting (USB_MODE_CHARGE): a cable
 * found on a desk is nearly always power, and handing the disk to a laptop
 * a quarter of the way through loses the run for a connection nobody asked
 * for.
 *
 * Parts, in order:
 *   - progress and the display
 *   - the per-track callbacks the decoder polls
 *   - one track
 *   - the run
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "core_alloc.h"
#include "kernel.h"
#include "lang.h"
#include "lcd.h"
#include "font.h"
#include "power.h"
#include "powermgmt.h"
#include "backlight.h"
#include "audio.h"
#include "usb.h"
#include "file.h"
#include "metadata.h"
#include "string-extra.h"
#include "settings/settings.h"
#include "speech/talk.h"
#include "audio/beat_probe.h"
#include "audio/track_decode.h"
#include "database/sound_cal.h"
#include "database/db_spoken.h"
#include "database/path_key.h"
#include "database/sound_index.h"
#include "database/tagcache.h"
#include "screens/system/sound_scan.h"
#include "draw/screen_access.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "widgets/dialog.h"
#include "widgets/dialog_prose.h"
#include "draw/viewport.h"
#include "font.h"
#include "input/action.h"
#include "api/misc.h"
#include "system/format_time.h"

/* The window measured is SOUND_WINDOW_MS and its neighbours (sound_index.h),
 * which the desktop tool shares. */

/* The codec's view of the file. Must exceed the largest contiguous read any
 * codec asks for, or track_decode.c re-centres its window on every request. */
#define SS_WINDOW_BYTES  (256 * 1024)

static int           ss_handle;

static int           ss_total;
static int           ss_live;      /* Of those, not flagged deleted. 0 =
                                      could not be counted */
static int           ss_done;      /* Measured this run */
static int           ss_skipped;   /* Already current */
static int           ss_failed;

static long          ss_work;      /* Ticks spent measuring */
static unsigned long ss_audio_ms;  /* Audio measured, for the rate */

static char          ss_now[64];

static bool          ss_stop;      /* The user asked */
static bool          ss_unplugged;
static int           ss_event;     /* System event ss_abort() took, or 0 */


/** Progress **/

/* What the run is asking for, before it starts.
 *
 * Long enough to need scrolling, which is the point: three of these four
 * paragraphs are things a user would be annoyed to discover afterwards, and
 * the fourth is the one that makes the other three acceptable. */
static const int ss_explain_ids[] = {
    LANG_SOUND_SCAN_EXPLAIN_WHAT, LANG_SOUND_SCAN_EXPLAIN_TIME,
    LANG_SOUND_SCAN_EXPLAIN_POWER, LANG_SOUND_SCAN_EXPLAIN_STOP,
};

static const int ss_depth_explain_ids[] = {
    LANG_SOUND_SCAN_DEPTH_WHAT, LANG_SOUND_SCAN_DEPTH_COST,
    LANG_SOUND_SCAN_DEPTH_CHOOSE,
};

/* One buffer per dialog: the prose dialog keeps its wrap by the body's
 * address, so two bodies must not share one. */
static char ss_explain[1024];
static char ss_depth_explain[1024];

/* A body of paragraphs, one lang string each */
static const char *ss_paragraphs(char *buf, size_t size, const int *ids,
                                 int n)
{
    int i;

    buf[0] = '\0';
    for (i = 0; i < n; i++)
    {
        if (i > 0)
            strlcat(buf, "\n\n", size);
        strlcat(buf, str(ids[i]), size);
    }

    return buf;
}

/* Asked once the run has been agreed rather than before it: this is a
 * question about how long to spend, which only matters to somebody who has
 * decided to spend it. Remembered, so the answer also settles what a later
 * update does.
 *
 * It opens on whatever the setting of the same name currently says. The
 * Playlist Engine menu carries that setting too, so a dialog that always
 * opened on Thorough would offer somebody who had chosen Quick the opposite
 * of their own answer, and overwrite it if they took the highlighted one. */
static void ss_ask_depth(void)
{
    bool thorough = global_settings.analysis_depth != ANALYSIS_QUICK;

    global_settings.analysis_depth =
        dialog_prose_confirm(str(LANG_ANALYSIS_DEPTH),
                             ss_paragraphs(ss_depth_explain,
                                           sizeof (ss_depth_explain),
                                           ss_depth_explain_ids,
                                           ARRAYLEN(ss_depth_explain_ids)),
                             str(LANG_ANALYSIS_THOROUGH),
                             str(LANG_ANALYSIS_QUICK), thorough)
        ? ANALYSIS_THOROUGH : ANALYSIS_QUICK;

    settings_save();
}

/* The running display: a framed box with the figures and one button.
 *
 * A box rather than the whole screen because that is what it is -- one modal
 * thing happening over the player, with one way out. Drawn with the shared
 * dialog frame so it follows the theme, but not through dialog_run(): the
 * loop here belongs to the scan, which spends ten seconds inside a codec at
 * a time and polls for input from in there. */
/* Four lines and a button, in that order: what it is doing, what it is doing
 * it to, how long that leaves, and the bar. The pause takes the same four so
 * the box does not resize when the charger comes out. */
static void ss_draw(const char *paused)
{
    struct screen *lcd = &screens[SCREEN_MAIN];
    struct dialog_style style = *dialog_get_default_style();
    struct viewport vp, content, *last_vp;
    char line[64];
    int fh, bh;
    int y, w, bar;

    viewport_set_defaults(&vp, lcd->screen_type);
    last_vp = lcd->set_viewport(&vp);

    fh = font_get(vp.font)->height;
    bh = fh + 8;

    vp.width  = lcd->lcdwidth * 92 / 100;
    vp.height = fh * 4 + fh / 2 + bh + style.box_margin * 2 + 8;
    if (vp.height > lcd->lcdheight)
        vp.height = lcd->lcdheight;
    vp.x = (lcd->lcdwidth - vp.width) / 2;
    vp.y = (lcd->lcdheight - vp.height) / 2;

    dialog_frame_box(lcd, &vp, &style, &content);
    lcd->set_viewport(&content);
    lcd->set_drawmode(DRMODE_FG);

    /* No heading. The user chose this a moment ago and read a screen of prose
     * about it; a line saying what it is would be the only thing here that
     * tells them nothing. */
    y = 0;

    if (paused != NULL)
    {
        lcd->putsxy(0, y, str(LANG_SOUND_SCAN_PAUSED));
        y += fh;
        lcd->putsxy(0, y, paused);
        y += fh;

        /* The third line stays empty: there is no rate while nothing is
         * being measured, and an estimate left over from before the pause
         * would say the run was still going. */
        y += fh;
    }
    else
    {
        snprintf(line, sizeof (line), str(LANG_SOUND_SCAN_PROGRESS),
                 ss_done + ss_skipped, ss_total);
        lcd->putsxy(0, y, line);
        y += fh;

        /* Clipped rather than wrapped -- the line below it is load bearing
         * and a two-line name would push it out of the box. */
        lcd->putsxy(0, y, ss_now);
        y += fh;

        /* Only once a track has finished: before that the estimate is made
         * of one sample and jumps about. */
        if (ss_done > 0 && ss_work > 0)
        {
            int left = ss_total - ss_done - ss_skipped;
            long eta = (ss_work / ss_done) * (left > 0 ? left : 0) / HZ;

            if (eta >= 3600)
                snprintf(line, sizeof (line), str(LANG_SOUND_SCAN_LEFT_HOURS),
                         eta / 3600, (eta % 3600) / 60);
            else
                snprintf(line, sizeof (line), str(LANG_SOUND_SCAN_LEFT_MINUTES),
                         (eta + 59) / 60);

            lcd->putsxy(0, y, line);
        }
        else
        {
            lcd->putsxy(0, y, str(LANG_SOUND_SCAN_ESTIMATING));
        }

        y += fh;
    }

    y += fh / 4;

    /* The bar is the one thing readable at arm's length, and it keeps
     * running through a pause -- what has been done is still done. */
    w = content.width;
    bar = ss_total > 0 ? (ss_done + ss_skipped) * w / ss_total : 0;
    lcd->set_drawmode(DRMODE_SOLID);
    lcd->drawrect(0, y, w, fh - 2);
    lcd->fillrect(1, y + 1, bar > 2 ? bar - 2 : 0, fh - 4);

    /* One button, and it is the only thing this screen does. */
    dialog_draw_button(lcd, &style, content.width / 4,
                       content.height - bh, content.width / 2, bh,
                       str(LANG_SOUND_SCAN_STOP), true);

    lcd->set_viewport(&vp);
    lcd->update_viewport();
    lcd->set_viewport(last_vp);
}


/** What the decoder polls **/

/* Called from inside the codec, often. The charger is checked here rather
 * than once a track: a slow track takes tens of seconds, and that is a long
 * time to keep running unpowered with the disk awake. */
static bool ss_abort(void)
{
    int button;

    /* Any power in, not a qualified charger: the 6G qualifies its charger
     * separately, and a full battery need not be charging. */
    if (!power_input_present())
    {
        ss_unplugged = true;
        return true;
    }

    button = get_action(CONTEXT_STD, TIMEOUT_NOBLOCK);

    /* SELECT as well as the two back keys: the screen draws one button and
     * draws it selected, so pressing select has to be what it looks like. */
    if (button == ACTION_STD_OK || button == ACTION_STD_CANCEL ||
        button == ACTION_STD_MENU)
    {
        ss_stop = true;
        return true;
    }

    /* Handled once the walk has closed the index; until then every thread
     * waits on a USB connection, and a shutdown would leave the index open. */
    if (button == SYS_USB_CONNECTED || button == SYS_POWEROFF ||
        button == SYS_REBOOT)
    {
        ss_event = button;
        ss_stop = true;
        return true;
    }

    return false;
}


/** One track **/

/* The file's length, for the staleness check. The decoder reports this too,
 * but the point of the check is to decide whether to decode at all. */
static uint32_t ss_file_size(const char *path)
{
    int fd = open(path, O_RDONLY);
    off_t n;

    if (fd < 0)
        return 0;

    n = ffilesize(fd);
    close(fd);

    return n > 0 ? (uint32_t)n : 0;
}

/* Measure 'path' and append it. False only if the run should end. */
static bool ss_measure(const char *path, uint32_t mtime, uint32_t genre_key,
                       int year, unsigned long length_ms, void *buf)
{
    struct track_sound s;
    struct sound_record rec;
    unsigned long start_ms, analysed = 0;
    uint64_t key = path_key(path);
    uint32_t size = ss_file_size(path);
    long t0;
    int rc;

    if (sound_index_done(key, mtime, size, probe_file_format(path)))
    {
        ss_skipped++;
        return true;
    }

    start_ms = sound_index_window_start(length_ms);

    beat_probe_start();

    /* So that a decode which never comes back is not tried again */
    sound_index_attempt(key, mtime, size);

    t0 = current_tick;
    /* Quick hands the decode a reason to stop early; Thorough gives it none
     * and takes the whole window. Trap: the early stop is a tempo criterion
     * and ends every measurement with it -- loudness, the bands, the onsets
     * and the chroma -- so a Quick record has measured less of the track on
     * every axis; ss_depth_explain tells the user what that costs. */
    rc = track_decode_run(path, start_ms, SOUND_WINDOW_MS,
                          buf, SS_WINDOW_BYTES,
                          beat_probe_sink,
                          global_settings.analysis_depth == ANALYSIS_QUICK
                          ? beat_probe_settled : NULL,
                          ss_abort, &analysed);
    ss_work += current_tick - t0;

    if (ss_stop || ss_unplugged)
        return false;

    /* No record: the file was never tried, and the next run measures it. */
    if (rc == TRACK_DECODE_NO_THREAD)
    {
        ss_skipped++;
        return true;
    }

    beat_probe_result(&s);
    sound_index_fill(&rec, key, mtime, size, genre_key, year, &s, rc);

    /* A file that will not decode still gets a record, so the next run does
     * not spend the same seconds discovering the same thing. */
    if (rc == TRACK_DECODE_FAILED || rc == TRACK_DECODE_NO_CODEC ||
        rc == TRACK_DECODE_NO_FILE)
    {
        ss_failed++;
    }

    if (analysed < SOUND_MIN_LENGTH_MS / 2)
        rec.flags |= SOUND_F_SHORT;

    ss_audio_ms += analysed;
    ss_done++;

    return sound_index_add(&rec);
}


/** The run **/

/* Wait for power, with the screen still up, rather than giving up on the run.
 *
 * Saying "Connect to charger" and then closing asks the user to go and find a
 * cable and afterwards start again from the menu -- and the message is gone
 * by the time they have. Waiting costs nothing and is the same answer to both
 * cases: no charger at the start, and a charger pulled out half way through.
 * The second is a pause, not an abandonment; the run has lost nothing but the
 * track it was in the middle of.
 *
 * False if the user stopped instead of plugging in, or on an event ss_abort()
 * holds back, left in ss_event. */
static bool ss_wait_for_charger(void)
{
    if (!power_input_present() && global_settings.talk_menu)
        talk_id(LANG_SOUND_SCAN_CONNECT_CHARGER, false);
    while (!power_input_present())
    {
        int button;

        ss_draw(str(LANG_SOUND_SCAN_CONNECT_CHARGER));
        reset_poweroff_timer();

        button = get_action(CONTEXT_STD, HZ / 2);

        if (button == ACTION_STD_OK || button == ACTION_STD_CANCEL ||
            button == ACTION_STD_MENU)
        {
            ss_stop = true;
            return false;
        }

        /* As in ss_abort(): the database search and the index are open */
        if (button == SYS_USB_CONNECTED || button == SYS_POWEROFF ||
            button == SYS_REBOOT)
        {
            ss_event = button;
            ss_stop = true;
            return false;
        }

        default_event_handler(button);
    }

    ss_unplugged = false;

    return true;
}

/* Whether a finished index is already there to be thrown away. */
static bool ss_have_index(void)
{
    struct sound_index_reader r;

    if (sound_index_reader_open(&r) != SOUND_OK)
        return false;

    sound_index_reader_close(&r);

    return true;
}

static bool ss_gate(bool *fresh)
{
    int partial = 0;
    bool update = false;

    if (!tagcache_is_usable())
    {
        splash(HZ * 3, ID2P(LANG_SOUND_SCAN_NEEDS_DATABASE));
        return false;
    }

    /* A part-finished run outranks whichever row was chosen. Discarding it is
     * a decision made here, in front of the number, rather than a side-effect
     * of picking the rebuild row.
     *
     * yesno_pop() rather than yesno_pop_confirm(): the latter puts "Are you
     * sure?" on a line of its own above whatever it is given, which reads as
     * two questions when the thing below is already one. */
    if (sound_index_partial(&partial, &update))
    {
        char q[128];

        snprintf(q, sizeof (q), str(LANG_SOUND_SCAN_RESUME_ASK), partial);

        if (yesno_pop(q))
        {
            *fresh = false;
            return true;
        }

        if (!yesno_pop(str(LANG_SOUND_SCAN_RESTART_ASK)))
            return false;

        /* Again as the same kind of run: an abandoned update must not turn
         * into a full rebuild. */
        if (update)
        {
            sound_index_discard_part();
            *fresh = false;
        }
        else
            *fresh = true;
        return true;
    }

    if (!dialog_prose_confirm(str(LANG_SOUND_SCAN_TITLE),
                              ss_paragraphs(ss_explain, sizeof (ss_explain),
                                            ss_explain_ids,
                                            ARRAYLEN(ss_explain_ids)),
                              str(LANG_SOUND_SCAN_START),
                              str(LANG_SOUND_SCAN_NOT_NOW), true))
    {
        return false;
    }

    ss_ask_depth();

    /* Asked last, and only when it is a real question: there is a finished
     * index and the row picked was the one that throws it away. Measuring a
     * library again is a night, so the cheaper answer is offered rather than
     * just refused. */
    if (*fresh && ss_have_index())
    {
        if (yesno_pop(str(LANG_SOUND_SCAN_REBUILD_ASK)))
            return true;

        if (!yesno_pop(str(LANG_SOUND_SCAN_UPDATE_ASK)))
            return false;

        *fresh = false;
    }

    return true;
}

/* The result, left up until a button: the run takes hours, so whoever reads
 * this is coming back to it, and a splash that times out is usually gone
 * before they look. */
static void ss_result(const char *msg)
{
    int button;

    backlight_on();
    splash(0, msg);
    if (global_settings.talk_menu)
        talk_string(msg, false);
    action_wait_for_release();
    do
    {
        button = get_action(CONTEXT_STD, TIMEOUT_BLOCK);
        if (IS_SYSEVENT(button)
            && default_event_handler(button) == SYS_USB_CONNECTED)
            break;
    }
    while (button == ACTION_NONE || IS_SYSEVENT(button));
}

/* Charging without the disk, a dock's or a car's accessory protocol kept;
 * or the settings back. In a Car is held at Play from Car, since its
 * Automatic steps on to the disk and its USB Drive is the disk. */
static void ss_usb_charge(bool on)
{
    usb_set_connect(on ? USB_CONNECT_AUTO : global_settings.usb_connect);
    usb_set_mode(on ? USB_MODE_CHARGE : global_settings.usb_mode);
    usb_set_car_mode(on ? USB_CAR_PLAY : global_settings.car_connect);
}

static void ss_run(bool fresh)
{
    struct tagcache_search tcs;
    char path[MAX_PATH];
    char msg[64];
    int index_size;
    bool complete;
    int rc;

    audio_stop();

    /* Charge without mounting, for the length of the run. A cable found on a
     * desk is nearly always power, and a scan that gets a quarter of the way
     * through and then hands the disk to a laptop has lost the run for the
     * sake of a connection nobody asked for. Restored on every way out,
     * including the setup failures below: a mode left behind is a player that
     * charges from a computer and never appears on it, with nothing on screen
     * to say why and a reboot the only way back. */
    ss_usb_charge(true);

    /* Nothing else clears what the explanation dialog left behind: the run
     * draws a box, and a box leaves whatever was around it. */
    FOR_NB_SCREENS(rc)
    {
        screens[rc].clear_display();
        screens[rc].update();
    }

    ss_total = tagcache_get_stat()->total_entries;

    /* What the walk will actually yield, which is the total less the entries
     * flagged deleted -- taken here, beside the total it is derived from,
     * rather than at the end where a deletion made meanwhile would move it.
     * Zero where they cannot be counted; see the pruning decision below. */
    {
        struct tagcache_marks marks;

        tagcache_get_marks(&marks);
        ss_live = marks.deleted_ct >= 0 && marks.deleted_ct <= ss_total
                  ? ss_total - marks.deleted_ct : 0;
    }
    /* The total sizes the index; what the screen counts to is what the walk
     * yields, or the counter stops short of it on any library that has lost
     * a track and the run looks stuck at the end. */
    index_size = ss_total;
    if (ss_live > 0)
        ss_total = ss_live;

    ss_done = ss_skipped = ss_failed = 0;
    ss_work = 0;
    ss_audio_ms = 0;
    ss_stop = ss_unplugged = false;
    ss_event = 0;
    strlcpy(ss_now, "", sizeof (ss_now));

    /* Immovable. The window's address is handed to track_decode.c, which
     * holds it for the length of a decode -- tens of seconds inside a codec,
     * with a file read behind every callback. A movable block is one core
     * allocation anywhere from moving out from under that. */
    ss_handle = core_alloc_ex(SS_WINDOW_BYTES, &buflib_ops_locked);
    if (ss_handle <= 0)
    {
        ss_usb_charge(false);
        splash(HZ * 3, ID2P(LANG_OUT_OF_MEMORY));
        return;
    }

    rc = sound_index_begin(index_size + 1, fresh);
    if (rc != SOUND_OK)
    {
        core_free(ss_handle);
        ss_usb_charge(false);
        splash(HZ * 3, ID2P(LANG_SOUND_SCAN_OPEN_FAILED));
        return;
    }

    /* Asked for after the explanation, not before it: someone who does not
     * yet know what this is cannot be expected to have plugged in for it. The
     * screen is already up, so the request has somewhere to live and the run
     * starts the moment the cable goes in. */
    if (!ss_wait_for_charger())
    {
        sound_index_close();
        core_free(ss_handle);
        ss_usb_charge(false);
        if (ss_event)
            default_event_handler(ss_event);
        return;
    }

    ss_draw(NULL);

    if (!tagcache_search(&tcs, tag_filename))
    {
        sound_index_close();
        core_free(ss_handle);
        ss_usb_charge(false);
        splash(HZ * 3, ID2P(LANG_TAGCACHE_BUSY));
        return;
    }

    while (tagcache_get_next(&tcs, path, sizeof (path)))
    {
        char genre[48];
        unsigned long length_ms;
        uint32_t mtime;
        int year;
        bool spoken;

        /* No button is pressed for hours, so idle poweroff would otherwise
         * fire in the middle of the run. */
        reset_poweroff_timer();

        length_ms = (unsigned long)tagcache_get_numeric(&tcs, tag_length);
        mtime = (uint32_t)tagcache_get_numeric(&tcs, tag_mtime);
        year = (int)tagcache_get_numeric(&tcs, tag_year);

        genre[0] = '\0';
        tagcache_retrieve(&tcs, tcs.idx_id, tag_genre, genre, sizeof (genre));

        strlcpy(ss_now, strrchr(path, '/') ? strrchr(path, '/') + 1 : path,
                sizeof (ss_now));

        /* Spoken word is never measured, and is left unmarked so a finished
         * run drops any record it has: no mix may use one. Every other track
         * is marked before the length test, since what the mark means is
         * that the track still exists -- marking only the measured ones
         * would prune every short track's record. */
        spoken = db_spoken_is_spoken_genre(genre);
        if (!spoken)
            sound_index_seen(path_key(path));

        if (spoken || length_ms < SOUND_MIN_LENGTH_MS)
        {
            ss_skipped++;
        }
        else
        {
            /* Retried rather than skipped when the charger goes: the track
             * was abandoned mid-decode and measured nothing, and the walk has
             * already moved past it. Waiting and measuring it again is the
             * only way it gets done in this run. */
            while (!ss_measure(path, mtime, sound_index_genre_key(genre),
                               year, length_ms, core_get_data(ss_handle)))
            {
                if (ss_stop || !ss_unplugged)
                    break;

                if (!ss_wait_for_charger())
                    break;
            }
        }

        if (ss_stop)
            break;

        /* Once a track, not on a timer: at seconds a track there is nothing
         * to animate, and the backlight is off for most of the run anyway. */
        ss_draw(NULL);
    }

    tagcache_search_finish(&tcs);
    core_free(ss_handle);
    ss_usb_charge(false);

    /* Whether the walk reached every track the database holds, which is what
     * lets finish() drop the records of tracks that have left the player.
     *
     * A count rather than "the loop ended": tagcache_get_next() returns false
     * at the end of a walk and also when a read fails or the database goes
     * unreadable underneath one, and taking the second for the first throws
     * away the measurements of everything it had not reached yet.
     *
     * Counted against the live entries, not total_entries. delete_entry()
     * flags an entry and leaves the count alone (tagcache.c says so), and the
     * walk skips what it flagged -- so on any library a track has ever left,
     * comparing against the total can never be satisfied, and the pruning
     * would silently never happen on exactly the libraries that need it.
     *
     * ss_live is zero where the deleted entries cannot be counted, which is
     * off the ramcache. Nothing is pruned then; that is the safe answer to
     * not knowing. */
    complete = ss_live > 0 && ss_done + ss_skipped >= ss_live;

    /* Losing the charger is not an ending -- the run waits for it and
     * carries on -- so there are two: the user stopped, or it finished. */
    if (ss_stop)
    {
        sound_index_close();
        if (ss_event)
            default_event_handler(ss_event);
        else
            splashf(HZ * 4, str(LANG_SOUND_SCAN_STOPPED),
                    ss_done + ss_skipped, ss_total);
        return;
    }

    /* Saving and calibrating take a while on a large index, and the box
     * would otherwise sit on the last track's name as if nothing moved. */
    strlcpy(ss_now, str(LANG_SOUND_SCAN_SAVING), sizeof (ss_now));
    ss_draw(NULL);

    if (sound_index_finish(complete) == SOUND_OK)
    {
        /* Here rather than on first use, where sound_cal_ensure() would
         * otherwise reach it: this is a screen the user is already waiting
         * on, and a pass over the index it has just written is a second
         * against the hours behind it. */
        sound_cal_update();

        snprintf(msg, sizeof (msg), str(LANG_SOUND_SCAN_DONE),
                 ss_done - ss_failed, ss_failed);
        ss_result(msg);
    }
    else
    {
        sound_index_close();
        ss_result(str(LANG_SOUND_SCAN_WRITE_FAILED));
    }
}

bool sound_scan_screen(bool rebuild)
{
    bool fresh = rebuild;

    if (!ss_gate(&fresh))
        return false;

    /* Off for the run: the theme's status bar is redrawn on every button the
     * run reads, over the box, which then stays gone until the next track
     * ends. It would also show the depth question's title, which the dialog
     * leaves behind. */
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, false, NULL);
    ss_run(fresh);
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, true);
    return true;
}
