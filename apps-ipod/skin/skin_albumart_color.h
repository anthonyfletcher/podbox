/***************************************************************************
 * Original code from RockPod
 * was: apps/gui/skin_engine/skin_albumart_color.h
 * Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * Interface to skin_albumart_color.c.
 ****************************************************************************/

#ifndef SKIN_ALBUMART_COLOR_H
#define SKIN_ALBUMART_COLOR_H


/* Initialize dynamic colors: save theme defaults, register playback events */
void dynamic_colors_init(void);

/* Resolve a color: if it matches theme fg/bg and dynamic colors are active,
 * return the album-art-derived color (with fade interpolation).
 * Otherwise return the original color unchanged.
 *
 * Also where COLOR_FIXED (draw/color.h) comes off, so a colour a skin wrote
 * with a leading '!' passes through untouched, and where a palette word --
 * `accent`, `dominant` or `vivid`, with its tone, shade and fallback --
 * becomes a colour. Every skin colour reaches the display through here, which
 * is what makes one strip enough. */
unsigned int dynamic_colors_resolve(unsigned int original);

/* True for a short window after the palette changes, during which whatever is
 * on screen owes itself a repaint. The colours have already changed -- this is
 * not a transition in progress -- but a screen that only redraws on input
 * would otherwise keep the previous ones until the next keypress, and one
 * blocked waiting for input would keep them indefinitely. */
bool dynamic_colors_needs_repaint(void);

/* Check if color extraction is needed and perform it (call from UI thread) */
void dynamic_colors_check_extraction(int aa_slot);

/* Run a skin's %Cl filter chain over the art in the given slot, at most once
 * per buffered image. Cheap to call every render pass, and does nothing for
 * a chain with no stages.
 *
 * A chain that only rewrites pixels does so in the slot's own copy; one that
 * blurs renders into the skin's filter buffer instead and leaves the art
 * alone. Either way draw_album_art() picks up the result.
 *
 * Call it after dynamic_colors_check_extraction(), never before: the palette
 * must be derived from the unfiltered art. UI thread only, for the same
 * reason extraction is -- the source bitmap is movable and read unpinned. */
struct skin_albumart;
void skin_albumart_filter(int aa_slot, struct skin_albumart *aa);

/* The same for a skin that is not on screen, ahead of its next render, a band
 * of rows per call: true while there is more to do, false once every blurring
 * %Cl it has is current. For the bar under Now Playing, so leaving it finds
 * the cover already blurred. UI thread only. */
struct wps_data;
bool skin_albumart_prefilter(struct wps_data *data);

/* When `handle` was last opened, as a count of art loads; 0 for one not
 * remembered. A blur whose handle matches and whose stamp equals this is
 * still that cover -- a question a handle id cannot answer on its own, since
 * buflib reissues ids. Compared, never interpreted. */
unsigned skin_albumart_gen(int handle);

/* Playback has loaded a new art bitmap, and `handle` is where it put it. Two
 * things follow: the chain owes that buffer a pass, and any record of having
 * filtered a handle of this id describes a picture that no longer exists,
 * since buflib reissues ids.
 *
 * Call it from the load and not from the track change. Art outlives a track --
 * playback hands the same handle back for every track of an album -- and a
 * chain that rewrites pixels in place must not run over one of those twice.
 *
 * Called on the audio thread, and safe there because playback makes the handle
 * current only after this returns: the UI thread cannot match on an id this
 * has not finished striking off. */
void skin_albumart_art_opened(int handle);

/* Take the palette from the folder the last session's resume point belongs to.
 * Boot only, called before the first screen is painted: it establishes the
 * colours rather than changing them, so nothing repaints. Does nothing without
 * a resume point, a remembered folder, or a thumbnail cached for it. */
void dynamic_colors_seed_resume(void);

/* Re-save theme default colors (call after theme .cfg is applied) */
void dynamic_colors_save_theme(void);

/* Returns true once after a fade completes, to request a full screen redraw */
bool dynamic_colors_needs_full_update(void);

/* Returns true once after a fade completes, to clear full-screen bg gaps */
bool dynamic_colors_screen_clear_needed(void);

/* Returns true when color extraction is queued but not yet performed */
bool dynamic_colors_pending(void);

/* The album's `dominant` and `vivid` colours, before any tone bound: what
 * the palette words start from, with vivid falling back to the lighter of the
 * pair as `vivid>` does. False, and nothing written, when no palette is in
 * use. */
bool dynamic_colors_roles(unsigned int *dominant, unsigned int *vivid);

/* The colours a built-in screen draws with -- System Info, Signal Path, the
 * EQ editor, About and the like. With an album palette in use: a ground
 * taken near black or near white from the album's dominant colour, white or
 * black text, and two accents from its vivid colour, so the album shows in
 * the tint and the accents and never costs the text its contrast. Without
 * one: the theme's own pair, its selector colour as both accents where that
 * reads against the background, else the foreground. */
struct screen_palette
{
    unsigned bg, surface;       /* the ground, and a card or node on it */
    unsigned fg, dim;           /* text, and secondary text */
    unsigned accent;            /* the selection, the line, a curve */
    unsigned accent2;           /* a measurement: a gauge's fill */
    bool album;                 /* from the album, not the theme */
};
void dynamic_colors_screen(struct screen_palette *c);

/* The same pair worked out from the art the cache keeps under `hash` (an
 * album's cover, a person's picture), whatever is playing: kept by the
 * cache, or else one small thumbnail read. False when the cache has none.
 * UI thread only. */
bool dynamic_colors_palette_of(unsigned int hash, unsigned int *dominant,
                               unsigned int *vivid);

/* The colours of the track at `path`, put up now rather than when it starts
 * playing: for a screen that has just chosen what plays, as the radio's tune
 * has, whose track starts half a second later. Only from the art cache's
 * palettes, so nothing is read; false when it keeps none. UI thread only. */
bool dynamic_colors_show_next(const char *path);


#endif /* SKIN_ALBUMART_COLOR_H */
