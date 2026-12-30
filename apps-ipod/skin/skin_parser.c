/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/skin_engine/skin_parser.c
 * Copyright (C) 2007 Nicolas Pennequin, Dan Everton, Matthias Mohr
 * Portions Copyright (C) 2026 RockPod contributors
 *               2010 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Parses a .wps/.sbs skin file into the internal element tree: tags,
 * viewports, conditionals, images and their buflib allocations.
 *
 * The whole parsed tree lives inside one movable buflib allocation, which is
 * why nothing in it is linked by pointer. Every reference is an *offset* from
 * the base of that block, declared OFFSETTYPE(x) and dereferenced through
 * SKINOFFSETTOPTR(skin_buffer, off) -- see lib/skin_parser/skin_parser.h.
 * Offsets survive the block being moved; pointers would not. A negative
 * offset means NULL. Storing a raw pointer into the tree is the mistake to
 * watch for here.
 *
 * Parsing is table-driven: each skin tag names a parse function in the tag
 * table, and adding a tag means adding an entry plus its parse_*() below.
 *
 * Parts, in order:
 *   - parameter accessors and the offset-linked token lists
 *   - image, font and album-art loading (the tags that own resources)
 *   - viewport tags: colours, gradients, text style, rectangles
 *   - conditionals, logical operators and timeouts
 *   - progress bars and the list/spectrum display tags
 *   - the tag table, and skin_parse() driving the whole thing
 ****************************************************************************/

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "config.h"
#include "system/hash.h"
#include "core_alloc.h"
#include "file.h"
#include "kernel.h"
#include "system/app_util.h"
#include "draw/color.h"
#include "system/strutil.h"
#include "system/app_buffer.h"
#include "system/debug_log.h"
#include "draw/viewport.h"
#include "draw/round_rect.h"
#include "draw/tilt.h"
#include "audio/spectrum_meter.h"   /* SPECTRUM_MAX_BANDS */

#include "skin_buffer.h"
#include "skin_debug.h"
#include "skin_parser.h"
#include "tag_table.h"

#include "debug.h"
#include "widgets/splash.h"
#include "lang.h"
#include "speech/language.h"

#include <ctype.h>
#include <stdbool.h>
#include "font.h"

#include "wps_internals.h"
#include "custom_tokens.h"
#include "skin_engine.h"
#include "settings/settings.h"
#include "settings/settings_list.h"
#include "rbpaths.h"
#include "pathfuncs.h"
#include "draw/bmp.h"
#include "draw/img_filter.h"

#include "audio/playback.h"

#include "backdrop.h"
#include "statusbar_skinned.h"
#include "string-extra.h"
#include "theme_options.h"

#define WPS_ERROR_INVALID_PARAM         -1

static char* skin_buffer = NULL;
static char *backdrop_filename;
static struct skin_stats *_stats = NULL;

static bool isdefault(struct skin_tag_parameter *param)
{
    return param->type == DEFAULT;
}

static inline char*
get_param_text(struct skin_element *element, int param_number)
{
    struct skin_tag_parameter* params = SKINOFFSETTOPTR(skin_buffer, element->params);
    return SKINOFFSETTOPTR(skin_buffer, params[param_number].data.text);
}

static inline struct skin_element*
get_param_code(struct skin_element *element, int param_number)
{
    struct skin_tag_parameter* params = SKINOFFSETTOPTR(skin_buffer, element->params);
    return SKINOFFSETTOPTR(skin_buffer, params[param_number].data.code);
}

static inline struct skin_tag_parameter*
get_param(struct skin_element *element, int param_number)
{
    struct skin_tag_parameter* params = SKINOFFSETTOPTR(skin_buffer, element->params);
    return &params[param_number];
}

/* which screen are we parsing for? */
static enum screen_type curr_screen;
/* And which skin. %Lt, for one, means nothing outside an .sbs. */
static enum skinnable_screens curr_skin;

/* the current viewport */
static struct skin_element *curr_viewport_element;
static struct skin_viewport *curr_vp;
static struct skin_element *first_viewport;

static struct line *curr_line;

/* The last %wt and the line of the last %s, so that a %s on a %wt's line
 * finds it from either side. */
static struct skin_textbox *curr_textbox;
static int curr_textbox_line, curr_scroll_line;

/* The %Cl parsed most recently, which is the art a bare %Cd draws. NULL until
 * the first one, so a %Cd written above every %Cl still resolves -- at render
 * time, to the skin's first. */
static struct skin_albumart *curr_albumart;

static int follow_lang_direction = 0;

typedef int (*parse_function)(struct skin_element *element,
                              struct wps_token *token,
                              struct wps_data *wps_data);

/* add a skin_token_list item to the list chain. ALWAYS appended because some of the
 * chains require the order to be kept.
 */
static void add_to_ll_chain(OFFSETTYPE(struct skin_token_list *) *listoffset,
        struct skin_token_list *item)
{
    struct skin_token_list *list = SKINOFFSETTOPTR(skin_buffer, *listoffset);
    if (list == NULL)
    {
        *listoffset = PTRTOSKINOFFSET(skin_buffer, item);
    }
    else
    {
        while (SKINOFFSETTOPTR(skin_buffer, list->next))
            list = SKINOFFSETTOPTR(skin_buffer, list->next);
        list->next = PTRTOSKINOFFSET(skin_buffer, item);
    }
}

void *skin_find_item(const char *label, enum skin_find_what what,
                     struct wps_data *data)
{
    char *databuf = get_skin_buffer(data);
    union {
        struct skin_token_list *linkedlist;
        struct skin_element *vplist;
    } list = {NULL};
    bool isvplist = false;
    void *ret = NULL;
    if (!databuf)
        databuf = skin_buffer;
    /* The skin is unloaded (settings_apply_skins() frees every skin before
     * reloading). Against a NULL base SKINOFFSETTOPTR gives the raw offset,
     * not NULL, and the walk below would read the vector page as elements. */
    if (!databuf)
        return NULL;
    switch (what)
    {
        case SKIN_FIND_UIVP:
        case SKIN_FIND_VP:
            list.vplist = SKINOFFSETTOPTR(databuf, data->tree);
            isvplist = true;
        break;
        case SKIN_FIND_IMAGE:
            list.linkedlist = SKINOFFSETTOPTR(databuf, data->images);
        break;
        case SKIN_FIND_ALBUMART:
            list.linkedlist = SKINOFFSETTOPTR(databuf, data->albumart);
        break;
        case SKIN_VARIABLE:
            list.linkedlist = SKINOFFSETTOPTR(databuf, data->skinvars);
        break;
    }

    while (list.linkedlist)
    {
        bool skip = false;
        struct wps_token *token = NULL;
        const char *itemlabel = NULL;
        if (!isvplist)
            token = SKINOFFSETTOPTR(databuf, list.linkedlist->token);
        switch (what)
        {
            case SKIN_FIND_UIVP:
            case SKIN_FIND_VP:
                ret = SKINOFFSETTOPTR(databuf, list.vplist->data);
                if (!ret) break;
                if (((struct skin_viewport *)ret)->label == VP_DEFAULT_LABEL)
                    itemlabel = VP_DEFAULT_LABEL_STRING;
                else
                    itemlabel = SKINOFFSETTOPTR(databuf, ((struct skin_viewport *)ret)->label);
                skip = !(((struct skin_viewport *)ret)->is_infovp ==
                    (what==SKIN_FIND_UIVP));
                break;
            case SKIN_FIND_IMAGE:
                if (!token) break;
                ret = SKINOFFSETTOPTR(databuf, token->value.data);
                if (!ret) break;
                itemlabel = SKINOFFSETTOPTR(databuf, ((struct gui_img *)ret)->label);
                break;
            case SKIN_FIND_ALBUMART:
                if (!token) break;
                ret = SKINOFFSETTOPTR(databuf, token->value.data);
                if (!ret) break;
                itemlabel = SKINOFFSETTOPTR(databuf,
                                        ((struct skin_albumart *)ret)->label);
                break;
            case SKIN_VARIABLE:
                if (!token) break;
                ret = SKINOFFSETTOPTR(databuf, token->value.data);
                if (!ret) break;
                itemlabel = SKINOFFSETTOPTR(databuf, ((struct skin_var *)ret)->label);
                break;
        }
        if (!skip && itemlabel && !strcmp(itemlabel, label))
        {
            return ret;
        }

        if (isvplist)
            list.vplist = SKINOFFSETTOPTR(databuf, list.vplist->next);
        else
            list.linkedlist = SKINOFFSETTOPTR(databuf, list.linkedlist->next);
    }
    return NULL;
}

/* create and init a new wpsll item.
 * passing NULL to token will alloc a new one.
 * You should only pass NULL for the token when the token type (table above)
 * is WPS_NO_TOKEN which means it is not stored automatically in the skins token array
 */
static struct skin_token_list *new_skin_token_list_item(struct wps_token *token,
                                                        void* token_data)
{
    struct skin_token_list *llitem = skin_buffer_alloc(sizeof(*llitem));
    if (!token)
        token = skin_buffer_alloc(sizeof(*token));
    if (!llitem || !token)
        return NULL;
    llitem->next = PTRTOSKINOFFSET(skin_buffer, NULL);
    llitem->token = PTRTOSKINOFFSET(skin_buffer, token);
    if (token_data)
        token->value.data = PTRTOSKINOFFSET(skin_buffer, token_data);
    return llitem;
}

static int parse_statusbar_tags(struct skin_element* element,
                                struct wps_token *token,
                                struct wps_data *wps_data)
{
    (void)element;
    if (token->type == SKIN_TOKEN_DRAW_INBUILTBAR)
    {
        token->value.data = PTRTOSKINOFFSET(skin_buffer, (void*)&curr_vp->vp);
    }
    else
    {
        struct skin_viewport *skin_default = SKINOFFSETTOPTR(skin_buffer, first_viewport->data);
        if (first_viewport->params_count == 0)
        {
            wps_data->wps_sb_tag = true;
            wps_data->show_sb_on_wps = (token->type == SKIN_TOKEN_ENABLE_THEME);
        }
        if (wps_data->show_sb_on_wps)
        {
            viewport_set_defaults(&skin_default->vp, curr_screen);
        }
        else
        {
            viewport_set_fullscreen(&skin_default->vp, curr_screen);
        }
    }
    return 0;
}

static int get_image_id(int c)
{
    if(c >= 'a' && c <= 'z')
        return c - 'a';
    else if(c >= 'A' && c <= 'Z')
        return c - 'A' + 26;
    else
        return -1;
}

void get_image_filename(const char *start, const char* bmpdir,
                                char *buf, int buf_size)
{
    path_append(buf, bmpdir, start, buf_size);
}

static int parse_image_display(struct skin_element *element,
                               struct wps_token *token,
                               struct wps_data *wps_data)
{
    char *label = get_param_text(element, 0);
    char sublabel = '\0';
    int subimage;
    struct gui_img *img;
    struct image_display *id = skin_buffer_alloc(sizeof(*id));

    if (element->params_count == 1 && strlen(label) <= 2)
    {
        /* backwards compatability. Allow %xd(Aa) to still work */
        sublabel = label[1];
        label[1] = '\0';
    }
    /* sanity check */
    img = skin_find_item(label, SKIN_FIND_IMAGE, wps_data);
    if (!img || !id)
    {
        return WPS_ERROR_INVALID_PARAM;
    }
    id->label = img->label;
    id->offset = 0;
    id->last = IMAGE_LAST_NONE;
    id->token = PTRTOSKINOFFSET(skin_buffer, NULL);
    if (img->using_preloaded_icons)
    {
        token->type = SKIN_TOKEN_IMAGE_DISPLAY_LISTICON;
    }

    if (token->type == SKIN_TOKEN_IMAGE_DISPLAY_9SEGMENT)
        img->is_9_segment = true;

    if (element->params_count > 1)
    {
        struct skin_tag_parameter *param1 = get_param(element, 1);
        if (param1->type == CODE)
            id->token = get_param_code(element, 1)->data;
        /* specify a number. 1 being the first subimage (i.e top) NOT 0 */
        else if (param1->type == INTEGER)
        {
            /* Bounded here for the same reason the letter form below
             * is: nothing downstream asks. wps_display_images() tests
             * only that img->display is not negative, and bmp_part()
             * takes the row it is given, so a subimage past the last
             * one reads that far past the loaded bitmap. */
            id->subimage = param1->data.number - 1;
            if (id->subimage < 0 || id->subimage >= img->num_subimages)
                return WPS_ERROR_INVALID_PARAM;
        }
        if (element->params_count > 2)
            id->offset = get_param(element, 2)->data.number;
    }
    else
    {
        if ((subimage = get_image_id(sublabel)) != -1)
        {
            if (subimage >= img->num_subimages)
                return WPS_ERROR_INVALID_PARAM;
            id->subimage = subimage;
        } else {
            id->subimage = 0;
        }
    }
    token->value.data = PTRTOSKINOFFSET(skin_buffer, id);
    return 0;
}

/* helper function if param type is PERCENT multiply by mult and divide by 1000 */
static int percent_parse_param(struct skin_tag_parameter *param, int mult)
{
    if (param->type == PERCENT)
        return param->data.number * mult / 1000;
    return param->data.number;
}

static int parse_image_load(struct skin_element *element,
                            struct wps_token *token,
                            struct wps_data *wps_data)
{
    const char* filename;
    const char* id;
    int x = 0,y = 0, subimages = 1;
    struct gui_img *img;

    /* format: %x(n,filename.bmp[,x,y])
       or %xl(n,filename.bmp[,x,y])
       or %xl(n,filename.bmp[,x,y,num_subimages])
    */

    id = get_param_text(element, 0);
    filename = get_param_text(element, 1);
    /* x,y,num_subimages handling:
     * If all 3 are left out use sane defaults.
     * If there are 2 params it must be x,y
     * if there is only 1 param it must be the num_subimages
     */
    if (element->params_count == 3)
        subimages = get_param(element, 2)->data.number;
    else if (element->params_count > 3)
    {
        x = percent_parse_param(get_param(element, 2), curr_vp->vp.width);
        y = percent_parse_param(get_param(element, 3), curr_vp->vp.height);

        if (element->params_count == 5)
            subimages = get_param(element, 4)->data.number;
    }
    /* check the image number and load state */
    if(skin_find_item(id, SKIN_FIND_IMAGE, wps_data))
    {
        /* Invalid image ID */
        return WPS_ERROR_INVALID_PARAM;
    }
    /* One subimage is the whole picture; fewer is not a picture. Zero
     * divides when the height is split below -- silently on the player,
     * where ARM integer division yields zero, and fatally in the
     * simulator -- and a negative count puts every subimage above the
     * top of the bitmap. */
    if (subimages < 1)
        return WPS_ERROR_INVALID_PARAM;

    img = skin_buffer_alloc(sizeof(*img));
    if (!img)
        return WPS_ERROR_INVALID_PARAM;
    /* save a pointer to the filename */
    img->bm.data = (char*)filename;
    img->label = PTRTOSKINOFFSET(skin_buffer, (void*)id);
    img->x = x;
    img->y = y;
    img->num_subimages = subimages;
    img->display = -1;
    img->using_preloaded_icons = false;
    img->buflib_handle = -1;
    img->is_9_segment = false;
    img->loaded = false;
    img->dither = false;

    if (token->type == SKIN_TOKEN_IMAGE_DISPLAY)
    {
        token->value.data = PTRTOSKINOFFSET(skin_buffer, img);
        if (curr_vp)
            img->dither = curr_vp->output_to_backdrop_buffer;
    }

    if (!strcmp(img->bm.data, "__list_icons__"))
    {
        img->num_subimages = Icon_Last_Themeable;
        img->using_preloaded_icons = true;
    }

    struct skin_token_list *item = new_skin_token_list_item(NULL, img);
    if (!item)
        return WPS_ERROR_INVALID_PARAM;
    add_to_ll_chain(&wps_data->images, item);

    return 0;
}
struct skin_font {
    int id; /* the id from font_load */
    char *name;  /* filename without path and extension */
    int glyphs;  /* how many glyphs to reserve room for */
};
static struct skin_font skinfonts[MAXUSERFONTS];
static int parse_font_load(struct skin_element *element,
                           struct wps_token *token,
                           struct wps_data *wps_data)
{
    (void)wps_data; (void)token;
    int id = get_param(element, 0)->data.number;
    char *filename = get_param_text(element, 1);
    int  glyphs;
    char *ptr;

    if(element->params_count > 2)
        glyphs = get_param(element, 2)->data.number;
    else
        glyphs = global_settings.glyphs_to_cache;
    if (id < 2)
    {
        DEBUGF("font id must be >= 2 (%d)\n", id);
        return -1;
    }
#if defined(DEBUG)
    if (skinfonts[id-2].name != NULL)
    {
        DEBUGF("font id %d already being used\n", id);
    }
#endif
    /* make sure the filename contains .fnt,
     * we dont actually use it, but require it anyway */
    ptr = strrchr(filename, '.');
    if (!ptr || strncmp(ptr, ".fnt", 4))
        return WPS_ERROR_INVALID_PARAM;
    skinfonts[id-2].id = -1;
    skinfonts[id-2].name = filename;
    skinfonts[id-2].glyphs = glyphs;

    return 0;
}

static int parse_playlistview(struct skin_element *element,
                              struct wps_token *token,
                              struct wps_data *wps_data)
{
    (void)wps_data;
    struct playlistviewer *viewer = skin_buffer_alloc(sizeof(*viewer));
    if (!viewer)
        return WPS_ERROR_INVALID_PARAM;
    viewer->show_icons = true;
    viewer->start_offset = get_param(element, 0)->data.number;
    viewer->line = PTRTOSKINOFFSET(skin_buffer, get_param_code(element, 1));

    token->value.data = PTRTOSKINOFFSET(skin_buffer, (void*)viewer);

    return 0;
}

static int parse_viewport_gradient_setup(struct skin_element *element,
                                   struct wps_token *token,
                                   struct wps_data *wps_data)
{
    (void)wps_data;
    struct gradient_config *cfg;
    if (element->params_count < 2) /* only start and end are required */
        return 1;
    cfg = skin_buffer_alloc(sizeof(*cfg));
    if (!cfg)
        return 1;
    if (!parse_color(curr_screen, get_param_text(element, 0), &cfg->start) ||
        !parse_color(curr_screen, get_param_text(element, 1), &cfg->end))
        return 1;
    if (element->params_count > 2)
    {
        if (!parse_color(curr_screen, get_param_text(element, 2), &cfg->text))
            return 1;
    }
    else
    {
        cfg->text = curr_vp->vp.fg_pattern;
    }

    token->value.data = PTRTOSKINOFFSET(skin_buffer, cfg);
    return 0;
}

/* %LH's field word, as a browser_header_field, and for art a corner radius.
 * A word it does not know fails the skin, so a typo is seen at once rather
 * than drawing nothing. */
static int parse_list_header(struct skin_element *element,
                             struct wps_token *token,
                             struct wps_data *wps_data)
{
    static const char * const fields[] = {
        [BROWSER_HEADER_NAME]   = "name",
        [BROWSER_HEADER_ARTIST] = "artist",
        [BROWSER_HEADER_YEAR]   = "year",
        [BROWSER_HEADER_TRACKS] = "tracks",
        [BROWSER_HEADER_LENGTH] = "length",
        [BROWSER_HEADER_DISCS]  = "discs",
        [BROWSER_HEADER_ART]    = "art",
        [BROWSER_HEADER_GENRE]  = "genre",
    };
    struct list_header *lh = skin_buffer_alloc(sizeof(*lh));
    const char *word;

    (void)wps_data;
    if (!lh)
        return -1;
    memset(lh, 0, sizeof(*lh));         /* field BROWSER_HEADER_KIND */
    lh->art.mask = PTRTOSKINOFFSET(skin_buffer, NULL);
    lh->art.filter = PTRTOSKINOFFSET(skin_buffer, NULL);
    lh->art.centre = true;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, lh);
    if (element->params_count == 0)
        return 0;

    word = get_param_text(element, 0);
    lh->field = -1;
    for (unsigned i = 0; i < ARRAYLEN(fields); i++)
        if (fields[i] && !strcasecmp(word, fields[i]))
        {
            lh->field = i;
            break;
        }
    if (lh->field < 0)
        return -1;

    /* %LH(art, radius): the cover's corners, as %La rounds a row's */
    if (element->params_count > 1)
    {
        int radius = get_param(element, 1)->data.number;
        unsigned char *mask;

        if (lh->field != BROWSER_HEADER_ART || radius < 0
            || radius > ROUND_RECT_MAX_RADIUS)
            return -1;
        if (radius > 0)
        {
            mask = skin_buffer_alloc(round_rect_mask_size(radius));
            if (!mask)
                return -1;
            round_rect_build_mask(mask, radius, LCD_BLEND_OPAQUE);
            lh->art.radius = (uint8_t)radius;
            lh->art.mask = PTRTOSKINOFFSET(skin_buffer, mask);
        }
    }
    return 0;
}

static int parse_listitem(struct skin_element *element,
                        struct wps_token *token,
                        struct wps_data *wps_data)
{
    (void)wps_data;
    struct listitem *li = skin_buffer_alloc(sizeof(*li));
    if (!li)
        return -1;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, li);
    li->radius = 0;
    li->mask = PTRTOSKINOFFSET(skin_buffer, NULL);
    li->filter = PTRTOSKINOFFSET(skin_buffer, NULL);
    li->filter_hash = 0;
    li->centre = false;
    if (element->params_count == 0)
    {
        li->offset = 0;
        li->wrap = true;
    }
    else
    {
        li->offset = get_param(element, 0)->data.number;
        /* Written as '-' to reach the radius past it, wrap stays on -- and the
         * text of a defaulted parameter must not be read at all. */
        if (element->params_count > 1 && !isdefault(get_param(element, 1)))
            li->wrap = strcasecmp(get_param_text(element, 1), "nowrap") != 0;
        else
            li->wrap = true;
    }

    /* Third parameter: corner radius. Only %La's argument list reaches this
     * far -- the text and icon tags sharing this parser take two. */
    if (element->params_count > 2 && !isdefault(get_param(element, 2)))
    {
        int radius = get_param(element, 2)->data.number;
        unsigned char *mask;

        if (radius < 0 || radius > ROUND_RECT_MAX_RADIUS)
            return -1;
        if (radius > 0)
        {
            mask = skin_buffer_alloc(round_rect_mask_size(radius));
            if (!mask)
                return -1;
            round_rect_build_mask(mask, radius, LCD_BLEND_OPAQUE);
            li->radius = (uint8_t)radius;
            li->mask = PTRTOSKINOFFSET(skin_buffer, mask);
        }
    }

    /* Fourth parameter: the filter chain, compiled here so a misspelt filter
     * fails the skin at load rather than quietly drawing nothing.
     *
     * IMG_CLASSES_INPLACE refuses two things. `blur` needs a destination of
     * its own, and a row's cover is drawn from a browser slot sized for the
     * picture and nothing else. The adaptive filters need the cover measured
     * before the chain runs, and nothing on this path measures one -- so they
     * are refused here too, rather than compiling into a pass that costs a
     * walk over every thumbnail and changes nothing. */
    if (element->params_count > 3 && !isdefault(get_param(element, 3)))
    {
        struct img_filter *f = skin_buffer_alloc(sizeof(*f));

        if (!f)
            return -1;
        if (!img_filter_compile(get_param_text(element, 3),
                                IMG_CLASSES_INPLACE, f))
        {
            DEBUGF("%%La: %s\n", f->error);
            return -1;
        }
        if (f->stages)
        {
            li->filter = PTRTOSKINOFFSET(skin_buffer, f);
            /* FNV-1a over the compiled chain: two %La naming the same
             * treatment share a slot, and a slot loaded under one chain is
             * never reused for another. Everything up to `error`, which is
             * the one field that says nothing about what the chain does.
             * img_filter_compile() zeroes the whole struct first, so the
             * padding between fields is hashed and is stable. */
            uint32_t h = fnv1a_bytes(f, offsetof(struct img_filter, error));

            li->filter_hash = h ? h : 1;   /* 0 means "no chain" */
        }
    }
    return 0;
}

static int parse_spectrumbars(struct skin_element *element,
                              struct wps_token *token,
                              struct wps_data *wps_data)
{
    (void)wps_data;
    struct spectrum_bars *sb = skin_buffer_alloc(sizeof(*sb));
    if (!sb)
        return -1;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, sb);
    sb->bars = get_param(element, 0)->data.number;
    if (sb->bars < 1)
        sb->bars = 1;
    else if (sb->bars > SPECTRUM_MAX_BANDS)
        sb->bars = SPECTRUM_MAX_BANDS;
    /* skin_buffer_alloc() does not zero, so both of these are written on
     * every path. Radiate opens out from the centre of the viewport in both
     * directions, so it carries centre growth with it. */
    sb->center_aligned = false;
    sb->radiate = false;
    if (element->params_count > 1 && !isdefault(get_param(element, 1)))
    {
        const char *align = get_param_text(element, 1);
        if (strcasecmp(align, "radiate") == 0)
            sb->center_aligned = sb->radiate = true;
        else
            sb->center_aligned = strcasecmp(align, "center") == 0;
    }
    /* Corner radius. No upper clamp: fill_round_rect() fits it to whatever
     * bar it is drawing, and a short bar rounds less than a tall one. */
    if (element->params_count > 2 && !isdefault(get_param(element, 2)))
        sb->radius = get_param(element, 2)->data.number;
    else
        sb->radius = 0;
    if (sb->radius < 0)
        sb->radius = 0;
    /* Gap between bars. Absent keeps what every %Sb written before this got:
     * one pixel, or none when there is only one bar to separate. */
    if (element->params_count > 3 && !isdefault(get_param(element, 3)))
        sb->gap = get_param(element, 3)->data.number;
    else
        sb->gap = (sb->bars > 1 || sb->radiate) ? 1 : 0;
    if (sb->gap < 0)
        sb->gap = 0;
    /* Peak caps. The thickness is what switches them on, so a theme can have
     * the falling marker without having to pick a colour for it -- and the
     * colour after it stays reachable either way. No upper clamp: the
     * viewport height is not settled here, so the renderer fits it. */
    sb->peak_h = 0;
    sb->peak_colour = 0;
    sb->peak_tinted = false;
    if (element->params_count > 4 && !isdefault(get_param(element, 4)))
        sb->peak_h = get_param(element, 4)->data.number;
    if (sb->peak_h < 0)
        sb->peak_h = 0;
    if (element->params_count > 5 && !isdefault(get_param(element, 5)))
    {
        if (!parse_color(curr_screen, get_param_text(element, 5),
                         &sb->peak_colour))
            return -1;
        sb->peak_tinted = true;
    }
    /* Segments: their height switches them on, as the cap's thickness does,
     * and the gap between them is a pixel unless the skin says otherwise. */
    sb->seg_h = 0;
    sb->seg_gap = 1;
    if (element->params_count > 6 && !isdefault(get_param(element, 6)))
        sb->seg_h = get_param(element, 6)->data.number;
    if (sb->seg_h < 0)
        sb->seg_h = 0;
    if (element->params_count > 7 && !isdefault(get_param(element, 7)))
        sb->seg_gap = get_param(element, 7)->data.number;
    if (sb->seg_gap < 0)
        sb->seg_gap = 0;
    return 0;
}

static int parse_listitemviewport(struct skin_element *element,
                                  struct wps_token *token,
                                  struct wps_data *wps_data)
{
    struct skin_tag_parameter *param;
    struct listitem_viewport_cfg *cfg = skin_buffer_alloc(sizeof(*cfg));
    if (!cfg)
        return -1;
    cfg->data = wps_data;
    /* skin_buffer_alloc() does not zero, and both of these are read on every
     * row draw whether or not the tag named them. */
    cfg->tile = false;
    cfg->art_height = 0;
    cfg->label = PTRTOSKINOFFSET(skin_buffer, get_param_text(element, 0));
    cfg->width = -1;
    cfg->height = -1;

    param = get_param(element, 1);
    if (!isdefault(param))
        cfg->width = param->data.number;

    param = get_param(element, 2);
    if (!isdefault(param))
        cfg->height = param->data.number;

    /* isdefault() first: the slot is a nullable string now, so '-' can appear
     * here to reach the art height past it, and the text of a defaulted
     * parameter must not be read at all. */
    if (element->params_count > 3 && !isdefault(get_param(element, 3)) &&
        !strcmp(get_param_text(element, 3), "tile"))
        cfg->tile = true;

    /* A tiled list divides by both sizes on every draw, so each must be a
     * real one; a non-tiled list falls back to the font height only for an
     * unnamed height, so an explicit 0 is refused there too. */
    if (cfg->height == 0 ||
        (cfg->tile && (cfg->width < 1 || cfg->height < 1)))
        return -1;

    /* The row height for a list that draws art. Zero means the theme says
     * nothing and the setting still answers -- see list_item_height(). */
    if (element->params_count > 4 && !isdefault(get_param(element, 4)))
        cfg->art_height = get_param(element, 4)->data.number;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, (void*)cfg);
    return 0;
}

/* Optional numbers, with sane defaults: a shadow written as %Vt(colour) is
 * one pixel down and right, softened just enough to read as a shadow rather
 * than a second copy of the text. */
#define SHADOW_DEFAULT_OFFSET  1
#define SHADOW_DEFAULT_BLUR    2

static int shadow_param(struct skin_element *element, int n, int dflt,
                        int lowest, int highest)
{
    if (element->params_count <= n || isdefault(get_param(element, n)))
        return dflt;

    int value = get_param(element, n)->data.number;
    if (value < lowest)
        value = lowest;
    else if (value > highest)
        value = highest;
    return value;
}

static int parse_viewporttextshadow(struct skin_element *element,
                                    struct wps_token *token,
                                    struct wps_data *wps_data)
{
    (void)wps_data;
    struct line_desc *line = skin_buffer_alloc(sizeof(*line));
    unsigned colour;

    if (!line)
        return -1;
    *line = (struct line_desc)LINE_DESC_DEFINIT;

    /* A '-' colour is the way off: the style then carries no STYLE_SHADOW,
     * which the render clause reads as "drop the shadow from here down". */
    if (!isdefault(get_param(element, 0)))
    {
        if (!parse_color(curr_screen, get_param_text(element, 0), &colour))
            return 1;
        line->style = STYLE_SHADOW;
        line->shadow_color = colour;
        line->shadow_x = shadow_param(element, 1, SHADOW_DEFAULT_OFFSET,
                                      -TEXT_SHADOW_MAX_OFFSET,
                                      TEXT_SHADOW_MAX_OFFSET);
        line->shadow_y = shadow_param(element, 2, SHADOW_DEFAULT_OFFSET,
                                      -TEXT_SHADOW_MAX_OFFSET,
                                      TEXT_SHADOW_MAX_OFFSET);
        line->shadow_blur = shadow_param(element, 3, SHADOW_DEFAULT_BLUR,
                                         0, TEXT_SHADOW_MAX_BLUR);
        line->shadow_opacity = shadow_param(element, 4, LCD_BLEND_OPAQUE,
                                            0, LCD_BLEND_OPAQUE);
    }

    token->value.data = PTRTOSKINOFFSET(skin_buffer, line);
    return 0;
}

static int parse_viewporttextstyle(struct skin_element *element,
                                   struct wps_token *token,
                                   struct wps_data *wps_data)
{
    (void)wps_data;
    char *mode = get_param_text(element, 0);
    struct line_desc *line = skin_buffer_alloc(sizeof(*line));
    if (!line)
        return 1;
    *line = (struct line_desc)LINE_DESC_DEFINIT;
    unsigned colour;

    static const char * const vp_options[] = { "invert", "color", "colour",
                                 "clear", "gradient", NULL};

    int vp_op = string_option(mode, vp_options, false);

    if (vp_op == 0) /*invert*/
    {
        line->style = STYLE_INVERT;
    }
    else if (vp_op == 1 || vp_op == 2) /*color/colour*/
    {
        if (element->params_count < 2 ||
            !parse_color(curr_screen, get_param_text(element, 1), &colour))
            return 1;
        /* STYLE_COLORED is only a modifier and can't be used on its own */
        line->style = STYLE_COLORED | STYLE_DEFAULT;
        line->text_color = colour;
    }
    else if (vp_op == 4) /*gradient*/
    {
        int num_lines;
        if (element->params_count < 2)
            num_lines = 1;
        else /* atoi() instead of using a number in the parser is because [si]
              * will select the number for something which looks like a colour
              * making the "colour" case (above) harder to parse */
            num_lines = atoi(get_param_text(element, 1));
        /* The gradient is spread over nlines rows and divides by them. */
        if (num_lines < 1)
            return 1;
        line->style = STYLE_GRADIENT;
        line->nlines = num_lines;
    }
    else if (vp_op == 3) /*clear*/
    {
        line->style = STYLE_DEFAULT;
    }
    else
        return 1;

    token->value.data = PTRTOSKINOFFSET(skin_buffer, line);
    return 0;
}

/* %tP: a box as %dr's, then in any order the label of an %xl image to mark
 * with, "vertical", "ruler" with its pixels per MHz, and "scale" with the
 * label of the image a ruler scrolls under its marks. A keyword wins
 * over an image of the same name, and anything after the image that is not
 * one is ignored, as %pb ignores it. */
static int parse_station_marks(struct skin_element *element,
                               struct wps_token *token,
                               struct wps_data *wps_data)
{
    (void)wps_data;
    static const char * const options[] = { "vertical", "ruler", "scale",
                                            NULL };
    struct skin_tag_parameter *param;
    struct station_marks *marks = skin_buffer_alloc(sizeof(*marks));
    const char *label = NULL, *scale = NULL;

    if (!marks)
        return -1;
    marks->x = percent_parse_param(get_param(element, 0), curr_vp->vp.width);
    marks->y = percent_parse_param(get_param(element, 1), curr_vp->vp.height);
    param = get_param(element, 2);
    marks->width = isdefault(param) ? curr_vp->vp.width - marks->x
                   : percent_parse_param(param, curr_vp->vp.width);
    param = get_param(element, 3);
    marks->height = isdefault(param) ? curr_vp->vp.height - marks->y
                    : percent_parse_param(param, curr_vp->vp.height);
    marks->vertical = false;
    marks->ruler = 0;
    for (int i = 4; i < element->params_count; i++)
    {
        const char *text;

        if (isdefault(get_param(element, i)))
            continue;
        text = get_param_text(element, i);
        switch (string_option(text, options, false))
        {
        case 0:
            marks->vertical = true;
            break;
        /* ruler and scale take the next argument, which must be given */
        case 1:
            if (++i >= element->params_count
                || isdefault(get_param(element, i))
                || (marks->ruler = atoi(get_param_text(element, i))) <= 0)
                return WPS_ERROR_INVALID_PARAM;
            break;
        case 2:
            if (++i >= element->params_count
                || isdefault(get_param(element, i)))
                return WPS_ERROR_INVALID_PARAM;
            scale = get_param_text(element, i);
            break;
        default:
            if (label == NULL)
                label = text;
            break;
        }
    }
    marks->label = PTRTOSKINOFFSET(skin_buffer, label);
    marks->scale = PTRTOSKINOFFSET(skin_buffer, scale);
    token->value.data = PTRTOSKINOFFSET(skin_buffer, marks);
    return 0;
}

static int parse_drawrectangle( struct skin_element *element,
                                struct wps_token *token,
                                struct wps_data *wps_data)
{
    (void)wps_data;
    struct skin_tag_parameter *param;
    struct draw_rectangle *rect = skin_buffer_alloc(sizeof(*rect));

    if (!rect)
        return -1;

    rect->x = percent_parse_param(get_param(element, 0), curr_vp->vp.width);
    rect->y = percent_parse_param(get_param(element, 1), curr_vp->vp.height);

    param = get_param(element, 2);
    if (isdefault(param))
        rect->width = curr_vp->vp.width - rect->x;
    else
        rect->width = percent_parse_param(param, curr_vp->vp.width);

    param = get_param(element, 3);
    if (isdefault(param))
        rect->height = curr_vp->vp.height - rect->y;
    else
        rect->height = percent_parse_param(param, curr_vp->vp.height);

    rect->start_colour = curr_vp->vp.fg_pattern;
    rect->end_colour = curr_vp->vp.fg_pattern;

    /* The colours accept '-' as well as being absent, so an opacity can be
     * given without one -- which is what a panel tinted in the viewport's own
     * (possibly album-derived) foreground needs. */
    if (element->params_count > 4 && !isdefault(get_param(element, 4)))
    {
        if (!parse_color(curr_screen, get_param_text(element, 4),
                    &rect->start_colour))
            return -1;
        rect->end_colour = rect->start_colour;
    }
    if (element->params_count > 5 && !isdefault(get_param(element, 5)))
    {
        if (!parse_color(curr_screen, get_param_text(element, 5),
                    &rect->end_colour))
            return -1;
    }

    /* Seventh parameter: opacity, 0..LCD_BLEND_OPAQUE. Absent means opaque, so
     * every %dr written before this existed keeps the plain fill path. */
    rect->opacity = LCD_BLEND_OPAQUE;
    if (element->params_count > 6)
    {
        param = get_param(element, 6);
        if (!isdefault(param))
        {
            if (param->data.number < 0 ||
                param->data.number > LCD_BLEND_OPAQUE)
                return -1;
            rect->opacity = (uint8_t)param->data.number;
        }
    }

    /* Eighth parameter: corner radius. The coverage mask belongs to the tag
     * rather than to a cache, because both of the things it depends on are
     * settled here -- two rounded rectangles of different radii would
     * otherwise rebuild it against each other on every frame they share. */
    rect->radius = 0;
    rect->mask = PTRTOSKINOFFSET(skin_buffer, NULL);
    if (element->params_count > 7 && !isdefault(get_param(element, 7)))
    {
        int radius = get_param(element, 7)->data.number;
        unsigned char *mask;

        if (radius < 0 || radius > ROUND_RECT_MAX_RADIUS)
            return -1;
        /* A radius larger than the box is reduced to fit, the way the
         * hard-edged rounded rectangles treat one. */
        if (radius > rect->width / 2)
            radius = rect->width / 2;
        if (radius > rect->height / 2)
            radius = rect->height / 2;

        if (radius > 0)
        {
            mask = skin_buffer_alloc(round_rect_mask_size(radius));
            if (!mask)
                return -1;
            round_rect_build_mask(mask, radius, rect->opacity);
            rect->radius = (uint8_t)radius;
            rect->mask = PTRTOSKINOFFSET(skin_buffer, mask);
        }
    }

    token->value.data = PTRTOSKINOFFSET(skin_buffer, rect);

    return 0;
}

/* %Vk(top,height[,align]): read only on the viewport's own line, as its
 * rectangle is, since the stack moves that rectangle */
static int parse_viewport_stack(struct skin_element *element,
                                struct wps_token *token,
                                struct wps_data *wps_data)
{
    (void)token;
    (void)wps_data;
    int height = get_param(element, 1)->data.number;
    char align = 'c';

    if (element->line != curr_viewport_element->line || height <= 0)
        return -1;
    if (element->params_count > 2 && !isdefault(get_param(element, 2)))
    {
        align = get_param_text(element, 2)[0];
        if (align != 't' && align != 'c' && align != 'b')
            return -1;
    }
    curr_vp->stack_top = get_param(element, 0)->data.number;
    curr_vp->stack_height = height;
    curr_vp->stack_align = align;
    curr_vp->stack_decl_y = curr_vp->vp.y;
    return 0;
}

static int parse_viewportcolour(struct skin_element *element,
                                struct wps_token *token,
                                struct wps_data *wps_data)
{
    (void)wps_data;
    struct skin_tag_parameter *param = get_param(element, 0);
    struct viewport_colour *colour = skin_buffer_alloc(sizeof(*colour));
    if (!colour)
        return -1;
    if (isdefault(param))
    {
        unsigned int fg_color;
        unsigned int bg_color;

        switch (curr_screen)
        {
        default:
            fg_color = global_settings.fg_color;
            bg_color = global_settings.bg_color;
            break;
        }

        if (token->type == SKIN_TOKEN_VIEWPORT_FGCOLOUR)
            colour->colour = fg_color;
        else
            colour->colour = bg_color;
        colour->is_default = true;
    }
    else
    {
        if (!parse_color(curr_screen, SKINOFFSETTOPTR(skin_buffer, param->data.text),
                    &colour->colour))
            return -1;
        colour->is_default = false;
    }
    token->value.data = PTRTOSKINOFFSET(skin_buffer, colour);
    if (element->line == curr_viewport_element->line)
    {
        if (token->type == SKIN_TOKEN_VIEWPORT_FGCOLOUR)
        {
            curr_vp->vp.fg_pattern = colour->colour;
            curr_vp->dc_orig_fg = colour->colour;
        }
        else
        {
            curr_vp->vp.bg_pattern = colour->colour;
            curr_vp->dc_orig_bg = colour->colour;
        }
    }
    return 0;
}

static int parse_image_special(struct skin_element *element,
                               struct wps_token *token,
                               struct wps_data *wps_data)
{
    (void)wps_data; /* kill warning */
    (void)token;

    char *filename;
    if (token->type == SKIN_TOKEN_IMAGE_BACKDROP)
    {
        if (isdefault(get_param(element, 0)))
        {
            filename = "-";
        }
        else
        {
            filename = get_param_text(element, 0);
            /* format: %X(filename.bmp) or %X(d) */
            if (!strcmp(filename, "d"))
                filename = NULL;
        }
        backdrop_filename = filename;
    }

    return 0;
}

static int parse_progressbar_tag(struct skin_element* element,
                                 struct wps_token *token,
                                 struct wps_data *wps_data);

/* Settings this build removed because their behaviour is now fixed: %St
 * reads the value the player always has, so a skin's test of one picks the
 * branch that matches what the player does */
static const bool fixed_on = true;
static const int fixed_quick = 2;
static const struct settings_list fixed_settings[] = {
    { .flags = F_T_BOOL|F_HAS_CFGVALS, .setting = (void *)&fixed_on,
      .lang_id = -1, .cfg_name = "gather runtime data", .cfg_vals = "off,on" },
    { .flags = F_T_BOOL|F_HAS_CFGVALS, .setting = (void *)&fixed_on,
      .lang_id = -1, .cfg_name = "tagcache_autocommit", .cfg_vals = "off,on" },
    { .flags = F_T_INT|F_HAS_CFGVALS, .setting = (void *)&fixed_quick,
      .lang_id = -1, .cfg_name = "tagcache_ram",
      .cfg_vals = "off,on,quick" },
};

static const struct settings_list *find_skin_setting(const char *name)
{
    const struct settings_list *setting = find_setting_by_cfgname(name);
    for (size_t i = 0; !setting && i < ARRAYLEN(fixed_settings); i++)
        if (!strcmp(name, fixed_settings[i].cfg_name))
            setting = &fixed_settings[i];
    return setting;
}

static int parse_setting_and_lang(struct skin_element *element,
                                  struct wps_token *token,
                                  struct wps_data *wps_data)
{
    (void)wps_data;
    char *temp = get_param_text(element, 0);

    if (token->type == SKIN_TOKEN_TRANSLATEDSTRING)
    {
        int i = lang_english_to_id(temp);
        if (i < 0) {
            DEBUGF("Translated String [%s] NOT FOUND\n", temp);
            /* Due to conditionals in a theme, a missing string
               might never be hit.  So currently we have to just treat
               this as an advisory */
#if 1
            i = LANG_LAST_INDEX_IN_ARRAY;
#else
            return WPS_ERROR_INVALID_PARAM;
#endif
        }
#ifdef DEBUG_SKIN_ENGINE
        else if (debug_wps) {
            DEBUGF("Translated String [%s] = %d\n", temp, i);
        }
#endif
        token->value.i = i;
    }
    else if (element->params_count > 1)
    {
        if (element->params_count > 4)
            return parse_progressbar_tag(element, token, wps_data);
        else
            return WPS_ERROR_INVALID_PARAM;
    }
    else
    {
        const struct settings_list *setting = find_skin_setting(temp);
        /* A setting upstream has and this build does not, such as a tuner's
         * or a removed one, is always off: one tag must not fail the skin */
        if (!setting)
        {
#ifdef CHECKWPS
            printf("WARNING: Unknown setting, read as off: %s\n", temp);
#endif
            debug_log(DEBUG_LOG_SKIN, "setting %s: none here, read as off",
                      temp);
            token->type = SKIN_TOKEN_UNKNOWN;
            return 0;
        }
        token->value.xdata = (void *)setting;
    }
    return 0;
}

static int parse_logical_andor(struct skin_element *element,
                             struct wps_token *token,
                             struct wps_data *wps_data)
{
    (void)wps_data;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, element);
    return 0;
}

/* %tw(tag) -- keep just the token being measured, the way %ss keeps its own
 * text argument, so the render side has no argument list to walk. */
/* Tags whose whole argument list is walked at render time and whose arg count
 * is already enforced by their param spec: just stash the element. */
static int parse_store_element(struct skin_element *element,
                               struct wps_token *token,
                               struct wps_data *wps_data)
{
    (void)wps_data;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, element);
    return 0;
}

/* %wr(n, text) -- keep the whole element; the render side reads the line index
 * (param 0) and wraps the text (param 1) to the current viewport width. */
static int parse_wordwrap(struct skin_element *element,
                          struct wps_token *token,
                          struct wps_data *wps_data)
{
    (void)wps_data;
    if (element->params_count != 2)
        return WPS_ERROR_INVALID_PARAM;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, element);
    return 0;
}

/* %wt(text[,align]) -- store the text token plus a 2-char alignment code
 * (vertical t/c/b then horizontal l/c/r); the render side wraps and draws it. */
static int parse_textbox(struct skin_element *element,
                         struct wps_token *token,
                         struct wps_data *wps_data)
{
    (void)wps_data;
    struct skin_textbox *tb = skin_buffer_alloc(sizeof(*tb));
    if (!tb)
        return 1;
    tb->token = get_param_code(element, 0)->data;
    tb->fallback = INVALID_OFFSET;
    tb->valign = 't';
    tb->halign = 'l';
    /* The WPS's clock moves it, and the status bar's tick in the .sbs */
    tb->scroll = (curr_skin == WPS || curr_skin == CUSTOM_STATUSBAR)
                 && element->line == curr_scroll_line;
    if (tb->scroll)
        curr_vp->has_scroll_textbox = true;
    tb->offset = 0;
    tb->due = 0;
    tb->hash = 0;
    curr_textbox = tb;
    curr_textbox_line = element->line;
    if (element->params_count > 1)
    {
        const char *a = get_param_text(element, 1);
        if (a && a[0])
        {
            tb->valign = tolower(a[0]);
            if (a[1])
                tb->halign = tolower(a[1]);
        }
    }
    if (element->params_count > 2)
        tb->fallback = get_param_code(element, 2)->data;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, tb);
    return 0;
}

/* %sel(subject, key1, value1, ..., [default]) -- the whole argument list is
 * kept and walked at render time, so this only has to check the shape. After
 * the subject the arguments pair up; a lone trailing one is the default. */
static int parse_select(struct skin_element *element,
                        struct wps_token *token,
                        struct wps_data *wps_data)
{
    (void)wps_data;
    if (element->params_count < 3)
        return WPS_ERROR_INVALID_PARAM;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, element);
    return 0;
}

static int parse_logical_if(struct skin_element *element,
                             struct wps_token *token,
                             struct wps_data *wps_data)
{
    (void)wps_data;
    char *op = get_param_text(element, 1);
    struct logical_if *lif = skin_buffer_alloc(sizeof(*lif));
    if (!lif)
        return -1;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, lif);
    lif->token = get_param_code(element, 0)->data;

    /* one or two operator conditionals */
    #define OPS2VAL(op1, op2) ((int)op1 << 8 | (int)op2)
    #define CLAUSE(op1, op2, symbol) {OPS2VAL(op1, op2), symbol }

    struct clause_symbol {int value;int symbol;};
    static const struct clause_symbol get_clause_match[] =
    {
        CLAUSE('=', '=', IF_EQUALS),
        CLAUSE('!', '=', IF_NOTEQUALS),
        CLAUSE('>', '=', IF_GREATERTHAN_EQ),
        CLAUSE('<', '=', IF_LESSTHAN_EQ),
        /*All Single value items @ end */
        CLAUSE('>', 0, IF_GREATERTHAN),
        CLAUSE('<', 0, IF_LESSTHAN),
        CLAUSE('=', 0, IF_EQUALS),
    };

    int val1 = OPS2VAL(op[0], 0);
    int val2;
    if (val1 != 0) /* Empty string ?*/
    {
        val2 = OPS2VAL(op[0], op[1]);
        for (unsigned int i = 0; i < ARRAYLEN(get_clause_match); i++)
        {
            const struct clause_symbol *sym = &get_clause_match[i];
            if(sym->value == val1 || sym->value == val2)
            {
                lif->op = sym->symbol;
                break;
            }
        }
    }
    memcpy(&lif->operand, get_param(element, 2), sizeof(lif->operand));
    if (element->params_count > 3)
        lif->num_options = get_param(element, 3)->data.number;
    else
        lif->num_options = TOKEN_VALUE_ONLY;
    return 0;

}

static int parse_timeout_tag(struct skin_element *element,
                             struct wps_token *token,
                             struct wps_data *wps_data)
{
    (void)wps_data;
    int val = 0;
    int params_count = element->params_count;
    if (params_count == 0)
    {
        switch (token->type)
        {
            case SKIN_TOKEN_SUBLINE_TIMEOUT:
                return -1;
            case SKIN_TOKEN_BUTTON_VOLUME:
            case SKIN_TOKEN_TRACK_STARTING:
            case SKIN_TOKEN_TRACK_ENDING:
                val = 10;
                break;
            case SKIN_TOKEN_LASTTOUCH:
                val = 100;      /* 10 s: tenths, as a D parameter parses */
                break;
            default:
                break;
        }
    }
    else
    {
        val = get_param(element, 0)->data.number;
        if (token->type == SKIN_TOKEN_SUBLINE_TIMEOUT && params_count == 2)
        {
            struct wps_subline_timeout *st = skin_buffer_alloc(sizeof(*st));
            if (st)
            {
                st->show = val;
                st->hide = get_param(element, 1)->data.number;
                st->next_tick = current_tick; /* show immediately the first time */
                token->type = SKIN_TOKEN_SUBLINE_TIMEOUT_HIDE;
                token->value.data = PTRTOSKINOFFSET(skin_buffer, st);
                return 0;
            }
        }
    }
    token->value.i = val * TIMEOUT_UNIT;
    return 0;
}

static int parse_substring_tag(struct skin_element* element,
                                 struct wps_token *token,
                                 struct wps_data *wps_data)
{
    (void)wps_data;
    struct substring *ss = skin_buffer_alloc(sizeof(*ss));
    if (!ss)
        return 1;
    ss->start = get_param(element, 0)->data.number;
    if (get_param(element, 1)->type == DEFAULT)
        ss->length = -1;
    else
        ss->length = get_param(element, 1)->data.number;
    ss->token = get_param_code(element, 2)->data;
    if (element->params_count > 3)
        ss->expect_number = !strcmp(get_param_text(element, 3), "number");
    else
        ss->expect_number = false;
    token->value.data = PTRTOSKINOFFSET(skin_buffer, ss);
    return 0;
}

static int parse_progressbar_tag(struct skin_element* element,
                                 struct wps_token *token,
                                 struct wps_data *wps_data)
{
    struct progressbar *pb;
    struct viewport *vp = &curr_vp->vp;
    struct skin_tag_parameter *param = get_param(element, 0);
    int curr_param = 0;
    int setting_offset = 0;
    char *image_filename = NULL;

    /* The number form of %pL and %pR keeps value.i: 1 for %pL(vu), the
     * reading with VU ballistics, else 0. Their tag table entry lets a bar
     * give fewer than four positions, so refuse that here. */
    if (token->type == SKIN_TOKEN_PEAKMETER_LEFT ||
        token->type == SKIN_TOKEN_PEAKMETER_RIGHT)
    {
        token->value.i = 0;
        if (element->params_count == 0)
            return 0;
        if (param->type == STRING)
        {
            if (element->params_count != 1 ||
                strcmp(get_param_text(element, 0), "vu"))
                return WPS_ERROR_INVALID_PARAM;
            token->value.i = 1;
            return 0;
        }
        if (element->params_count < 4)
            return WPS_ERROR_INVALID_PARAM;
    }
    if (element->params_count == 0 &&
        element->tag->type != SKIN_TOKEN_PROGRESSBAR)
        return 0; /* nothing to do */
    pb = skin_buffer_alloc(sizeof(*pb));

    token->value.data = PTRTOSKINOFFSET(skin_buffer, pb);

    if (!pb)
        return WPS_ERROR_INVALID_PARAM;
    pb->follow_lang_direction = follow_lang_direction > 0;
    pb->nofill = false;
    pb->noborder = false;
    pb->nobar = false;
    pb->track = false;
    pb->thumb = false;
    pb->hold = false;
    pb->hold_size = 1;
    pb->level = pb->hold_pos = 0;
    pb->last_tick = pb->hold_tick = 0;
    pb->image = PTRTOSKINOFFSET(skin_buffer, NULL);
    pb->slider = PTRTOSKINOFFSET(skin_buffer, NULL);
    pb->backdrop = PTRTOSKINOFFSET(skin_buffer, NULL);
    pb->setting = NULL;
    pb->invert_fill_direction = false;
    pb->horizontal = true;

    if (element->params_count == 0)
    {
        pb->x = 0;
        pb->width = vp->width;
        pb->height = SYSFONT_HEIGHT-2;
        pb->y = -1; /* Will be computed during the rendering */
        pb->type = element->tag->type;
        return 0;
    }

    /* (x, y, width, height, ...) */
    if (!isdefault(param))
    {
        pb->x = percent_parse_param(param, vp->width);

        if (pb->x < 0 || pb->x >= vp->width)
            return WPS_ERROR_INVALID_PARAM;
    }
    else
        pb->x = 0;
    param++;

    if (!isdefault(param))
    {
        pb->y = percent_parse_param(param, vp->height);

        if (pb->y < 0 || pb->y >= vp->height)
            return WPS_ERROR_INVALID_PARAM;
    }
    else
        pb->y = -1; /* computed at rendering */
    param++;

    if (!isdefault(param))
    {
        pb->width = percent_parse_param(param, vp->width);

        if (pb->width <= 0 || (pb->x + pb->width) > vp->width)
            return WPS_ERROR_INVALID_PARAM;
    }
    else
        pb->width = vp->width - pb->x;
    param++;

    if (!isdefault(param))
    {
        int max;
        pb->height = percent_parse_param(param, vp->height);

        /* include y in check only if it was non-default */
        max = (pb->y > 0) ? pb->y + pb->height : pb->height;
        if (pb->height <= 0 || max > vp->height)
            return WPS_ERROR_INVALID_PARAM;
    }
    else
    {
        if (vp->font > FONT_UI)
            pb->height = -1; /* calculate at display time */
        else
        {
            pb->height = font_get(vp->font)->height;
        }
    }
    /* optional params, first is the image filename if it isnt recognised as a keyword */

    curr_param = 4;
    if (isdefault(get_param(element, curr_param)))
    {
        param++;
        curr_param++;
    }

    pb->horizontal = pb->width > pb->height;

    enum
    {
        eINVERT = 0, eNOFILL, eNOBORDER, eNOBAR, eSLIDER, eIMAGE,
        eBACKDROP, eVERTICAL, eHORIZONTAL, eNOTOUCH, eSETTING, eSETTING_OFFSET,
        eHOLD, eTRACK, eTHUMB, e_PB_TAG_COUNT
    };

    static const char *pb_options[e_PB_TAG_COUNT + 1] = {[eINVERT] = "invert",
                 [eNOFILL] = "nofill", [eNOBORDER] = "noborder", [eNOBAR] = "nobar",
                 [eSLIDER] = "slider", [eIMAGE] = "image", [eBACKDROP] = "backdrop",
                 [eVERTICAL] = "vertical", [eHORIZONTAL] = "horizontal",
                 [eNOTOUCH] = "notouch", [eSETTING] = "setting",
                 [eSETTING_OFFSET] = "soffset", [eHOLD] = "hold",
                 [eTRACK] = "track", [eTHUMB] = "thumb",
                 [e_PB_TAG_COUNT] = NULL};
    int pb_op;

    while (curr_param < element->params_count)
    {
        char* text;
        param++;
        text = SKINOFFSETTOPTR(skin_buffer, param->data.text);

        pb_op = string_option(text, pb_options, false);
        if (pb_op == eINVERT)
            pb->invert_fill_direction = true;
        else if (pb_op == eNOFILL)
            pb->nofill = true;
        else if (pb_op == eNOBORDER)
            pb->noborder = true;
        else if (pb_op == eNOBAR)
            pb->nobar = true;
        else if (pb_op == eTRACK)
            pb->track = true;
        else if (pb_op == eTHUMB)
            pb->thumb = true;
        else if (pb_op == eHOLD)
        {
            pb->hold = true;
            /* optional: the thickness of the held peak */
            if (curr_param+1 < element->params_count)
            {
                struct skin_tag_parameter *next = param + 1;
                int size = -1;
                if (next->type == INTEGER)
                    size = next->data.number;
                else if (next->type == STRING)
                {
                    text = SKINOFFSETTOPTR(skin_buffer, next->data.text);
                    if (isdigit(*text))
                        size = atoi(text);
                }
                if (size >= 0)
                {
                    if (size == 0)
                        return WPS_ERROR_INVALID_PARAM;
                    pb->hold_size = size;
                    curr_param++;
                    param++;
                }
            }
        }
        else if (pb_op == eSLIDER)
        {
            if (curr_param+1 < element->params_count)
            {
                curr_param++;
                param++;
                text = SKINOFFSETTOPTR(skin_buffer, param->data.text);
                pb->slider = PTRTOSKINOFFSET(skin_buffer,
                        skin_find_item(text, SKIN_FIND_IMAGE, wps_data));
            }
            else /* option needs the next param */
                return -1;
        }
        else if (pb_op == eIMAGE)
        {
            if (curr_param+1 < element->params_count)
            {
                curr_param++;
                param++;
                image_filename = SKINOFFSETTOPTR(skin_buffer, param->data.text);
            }
            else /* option needs the next param */
                return -1;
        }
        else if (pb_op == eBACKDROP)
        {
            if (curr_param+1 < element->params_count)
            {
                curr_param++;
                param++;
                text = SKINOFFSETTOPTR(skin_buffer, param->data.text);
                pb->backdrop = PTRTOSKINOFFSET(skin_buffer,
                        skin_find_item(text, SKIN_FIND_IMAGE, wps_data));

            }
            else /* option needs the next param */
                return -1;
        }
        else if (pb_op == eVERTICAL)
        {
            pb->horizontal = false;
            if (isdefault(get_param(element, 3)))
                pb->height = vp->height - pb->y;
        }
        else if (pb_op == eHORIZONTAL)
            pb->horizontal = true;
        else if (token->type == SKIN_TOKEN_SETTING && pb_op == eSETTING_OFFSET)
        {
            if (curr_param+1 < element->params_count)
            {
                curr_param++;
                param++;
                setting_offset = param->data.number;
            }
        }
        else if (token->type == SKIN_TOKEN_SETTING && pb_op == eSETTING)
        {
            if (curr_param+1 < element->params_count)
            {
                curr_param++;
                param++;
                text = SKINOFFSETTOPTR(skin_buffer, param->data.text);
                pb->setting = find_setting_by_cfgname(text);
                if (!pb->setting)
                    return WPS_ERROR_INVALID_PARAM;
                pb->setting_offset = setting_offset;
            }
        }
        else if (curr_param == 4)
            image_filename = text;

        curr_param++;
    }

    if (image_filename)
    {
        /* noborder is incompatible together with image. There is no border
         * anyway. */
        if (pb->noborder)
            return WPS_ERROR_INVALID_PARAM;

        pb->image = PTRTOSKINOFFSET(skin_buffer,
                skin_find_item(image_filename, SKIN_FIND_IMAGE, wps_data));
        if (!SKINOFFSETTOPTR(skin_buffer, pb->image)) /* load later */
        {
            struct gui_img *img = skin_buffer_alloc(sizeof(*img));
            if (!img)
                return WPS_ERROR_INVALID_PARAM;
            /* save a pointer to the filename */
            img->bm.data = (char*)image_filename;
            img->label = PTRTOSKINOFFSET(skin_buffer, image_filename);
            img->x = 0;
            img->y = 0;
            img->num_subimages = 1;
            img->display = -1;
            img->using_preloaded_icons = false;
            img->buflib_handle = -1;
            img->is_9_segment = false;
            img->loaded = false;
            img->dither = false;
            struct skin_token_list *item = new_skin_token_list_item(NULL, img);
            if (!item)
                return WPS_ERROR_INVALID_PARAM;
            add_to_ll_chain(&wps_data->images, item);
            pb->image = PTRTOSKINOFFSET(skin_buffer, img);
        }
    }

    if (token->type == SKIN_TOKEN_VOLUME)
        token->type = SKIN_TOKEN_VOLUMEBAR;
    else if (token->type == SKIN_TOKEN_BATTERY_PERCENT)
        token->type = SKIN_TOKEN_BATTERY_PERCENTBAR;
    else if (token->type == SKIN_TOKEN_TUNER_RSSI)
        token->type = SKIN_TOKEN_TUNER_RSSI_BAR;
    else if (token->type == SKIN_TOKEN_PEAKMETER_LEFT)
        token->type = SKIN_TOKEN_PEAKMETER_LEFTBAR;
    else if (token->type == SKIN_TOKEN_PEAKMETER_RIGHT)
        token->type = SKIN_TOKEN_PEAKMETER_RIGHTBAR;
    else if (token->type == SKIN_TOKEN_PLAYLIST_PERCENT)
        token->type = SKIN_TOKEN_PLAYLIST_PERCENTBAR;
    else if (token->type == SKIN_TOKEN_PLAYLIST_ELAPSED_PERCENT)
    {
        wps_playlist_percent_enable(); /* enable scanning track lengths */
        token->type = SKIN_TOKEN_PLAYLIST_PROGRESSBAR;
    }
    else if (token->type == SKIN_TOKEN_LIST_NEEDS_SCROLLBAR)
        token->type = SKIN_TOKEN_LIST_SCROLLBAR;
    else if (token->type == SKIN_TOKEN_SETTING)
        token->type = SKIN_TOKEN_SETTINGBAR;

    pb->type = token->type;

    return 0;
}

static int parse_filetext(struct skin_element *element,
                            struct wps_token *token,
                            struct wps_data *wps_data)
{
    (void)wps_data;
    const char* filename;
    /* Static: a %ft sits at any depth of the parser's recursion, and the
     * parse runs on the UI thread only */
    static char path[MAX_PATH];
    static char buf[MAX_PATH];
    int line = 0;
    const char *search_text = NULL;
    int search_len = 0;
    int rd;

    /* format: %ft(filename[,line|search text]) */
    filename = get_param_text(element, 0);

    if (element->params_count == 2)
    {
        struct skin_tag_parameter *param1 = get_param(element, 1);
        if (param1->type == INTEGER)
            line = param1->data.number;
        else if (param1->type == STRING)
        {
            search_text = get_param_text(element, 1);
            /* Whitespace around the key is trimmed, so "key:" and "key: "
             * match the same line whatever the file's spacing; the value's
             * own whitespace is skipped after the match. */
            while (*search_text == ' ' || *search_text == '\t')
                search_text++;
            search_len = strlen(search_text);
            while (search_len > 0 && (search_text[search_len - 1] == ' '
                                   || search_text[search_len - 1] == '\t'))
                search_len--;
            DEBUGF("%s: found search text %s\n", __func__, search_text);
        }
        else
            return WPS_ERROR_INVALID_PARAM;
    }
    else if (element->params_count != 1)
    {
        DEBUGF("%s(file, line): %s Error: param count %d\n",
                  __func__, filename, element->params_count);
        return WPS_ERROR_INVALID_PARAM;
    }

    while(*filename == PATH_SEPCH) /* no absolute paths! */
        filename++;

#ifdef CHECKWPS
    /* CheckWPS runs in the folder holding .rockbox, not at its root */
    path_append(path, ROCKBOX_DIR + 1, filename, sizeof(path));
    theme_options_check(path, search_text, search_len);
#else
    path_append(path, ROCKBOX_DIR, filename, sizeof(path));
    /* A theme's .preferences is completed from its options before the
     * first read */
    theme_options_met(path);
#endif
    DEBUGF("%s %s[%d]\n", __func__, path, line);

    rd = theme_options_filetext(path, search_text, search_len, line,
                                buf, sizeof(buf));
    if (rd < 0)
    {
        DEBUGF("%s: Error Reading %s\n", __func__, filename);
        goto failure;
    }

#ifndef CHECKWPS
    /* A theme option's value is read at each draw, so the Theme Options
     * menu changes it without a reload */
    int live = theme_options_live(path, search_text, search_len, line, buf);
    if (live >= 0)
    {
        token->value.i = live;
        return 0;
    }
#endif

    if (element->is_conditional)
        rd = 1; /* just alloc enough for the conditional to work*/
    buf[rd] = '\0';

    char * skinbuf = skin_buffer_alloc(rd+1);

    if (!skinbuf)
    {
        DEBUGF("%s: Error No Buffer %s\n", __func__, filename);
        return WPS_ERROR_INVALID_PARAM;
    }
    strcpy(skinbuf, buf);
    token->value.data = PTRTOSKINOFFSET(skin_buffer, skinbuf);
    token->type = SKIN_TOKEN_STRING;
    return 0;
failure:
    element->type = COMMENT;
    element->data = INVALID_OFFSET;
    token->type = SKIN_TOKEN_NO_TOKEN;
    token->value.data = INVALID_OFFSET;
    return 0;
}


/* Read a number of 1 to 100 at *p, or `def` when there are no digits. */
static bool reflect_amount(const char **p, int def, uint8_t *out)
{
    int v = def;

    if (isdigit((unsigned char)**p))
    {
        v = 0;
        while (isdigit((unsigned char)**p) && v <= 100)
            v = v * 10 + (*(*p)++ - '0');
    }
    if (v < 1 || v > 100)
        return false;
    *out = v;
    return true;
}

/* `angle[[-]degrees]`: 1 to TILT_MAX_ANGLE either way, 25 when bare. A
 * minus needs its degrees. */
static bool angle_amount(const char *p, const char *end, int8_t *out)
{
    int sign = 1, v = 25;

    if (p < end && *p == '-')
    {
        sign = -1;
        if (++p == end)
            return false;
    }
    if (p < end)
    {
        v = 0;
        while (p < end && isdigit((unsigned char)*p) && v <= TILT_MAX_ANGLE)
            v = v * 10 + (*p++ - '0');
    }
    if (p != end || v < 1 || v > TILT_MAX_ANGLE)
        return false;
    *out = sign * v;
    return true;
}

/* %Cl's chain may carry `reflect[height][:strength]` and `angle[degrees]`.
 * They are geometry rather than pixel filters, drawn by draw_album_art() and
 * not by img_filter, so they are taken out here and the rest of the chain is
 * left in *chain for img_filter_compile(). A static buffer: the parse is on
 * the UI thread and the text is compiled before this runs again. */
static bool albumart_take_geometry(const char **chain, struct skin_albumart *aa)
{
    static char rest[96];
    const char *p = *chain;
    char *out = rest;

    aa->reflect_height = aa->reflect_strength = 0;
    aa->angle = 0;
    if (!p)
        return true;

    while (*p)
    {
        const char *end = strchr(p, '+');
        size_t len = end ? (size_t)(end - p) : strlen(p);

        if (!strncmp(p, "angle", 5)
            && (len == 5 || isdigit((unsigned char)p[5]) || p[5] == '-'))
        {
            if (aa->angle || !angle_amount(p + 5, p + len, &aa->angle))
                return false;
        }
        else if (!strncmp(p, "reflect", 7)
            && (len == 7 || isdigit((unsigned char)p[7]) || p[7] == ':'))
        {
            const char *q = p + 7;

            if (aa->reflect_height || !reflect_amount(&q, 15, &aa->reflect_height))
                return false;
            if (*q == ':' && (q++, !reflect_amount(&q, 0, &aa->reflect_strength)))
                return false;
            if (q != p + len)
                return false;
            if (!aa->reflect_strength)
                aa->reflect_strength = 35;
        }
        else
        {
            if (out + len + 2 > rest + sizeof rest)
                return false;
            if (out != rest)
                *out++ = '+';
            memcpy(out, p, len);
            out += len;
        }
        p += len;
        if (*p == '+' && !*++p)
            return false;                       /* a chain ending in '+' */
    }
    *out = '\0';
    *chain = out != rest ? rest : NULL;
    return true;
}

static int parse_albumart_load(struct skin_element* element,
                               struct wps_token *token,
                               struct wps_data *wps_data)
{
    struct dim dimensions;
    struct skin_token_list *item;
    bool swap_for_rtl = lang_is_rtl() && follow_lang_direction;
    struct skin_albumart *aa = skin_buffer_alloc(sizeof(*aa));
    (void)token; /* silence warning */
    if (!aa)
        return -1;

    /* reset albumart info in wps */
    aa->xalign = WPS_ALBUMART_ALIGN_CENTER; /* default */
    aa->yalign = WPS_ALBUMART_ALIGN_CENTER; /* default */

    aa->x = percent_parse_param(get_param(element, 0), curr_vp->vp.width);
    aa->y =  percent_parse_param(get_param(element, 1), curr_vp->vp.height);
    aa->width =  percent_parse_param(get_param(element, 2), curr_vp->vp.width);
    aa->height =  percent_parse_param(get_param(element, 3), curr_vp->vp.height);
    aa->draw_handle = -1;

    /* if we got here, we parsed everything ok .. ! */
    if (aa->width < 0)
        aa->width = 0;

    if (aa->height < 0)
        aa->height = 0;

    if (swap_for_rtl)
        aa->x = (curr_vp->vp.width - aa->width - aa->x);

    aa->filter_handle = -1;
    aa->filtered_art = -1;
    aa->filtered_gen = 0;       /* moot: filtered_art matches no handle */
    aa->filter_avoid = -1;
    aa->slot = -1;
    aa->label = PTRTOSKINOFFSET(skin_buffer, NULL);
    aa->draw_win = PTRTOSKINOFFSET(skin_buffer, NULL);

    /* The filter chain has to be compiled before the slot is claimed: a
     * blurred chain wants a much smaller source than it draws, and the size
     * asked for here is what every buffered track will carry. Compiled here
     * rather than at draw time, so a misspelt filter fails the skin at load
     * instead of quietly drawing nothing. A skin that named no chain
     * compiles the empty one, which has no stages. */
    const char *chain = NULL;
    if (element->params_count > 6 && !isdefault(get_param(element, 6)))
        chain = get_param_text(element, 6);

    aa->tilt_handle = -1;
    aa->tilted_art = -1;
    aa->tilted_gen = 0;
    if (!albumart_take_geometry(&chain, aa))
    {
        DEBUGF("%%Cl: reflect takes a height and a :strength, 1 to 100, "
               "and angle 1 to %d degrees either way\n", TILT_MAX_ANGLE);
        return WPS_ERROR_INVALID_PARAM;
    }
    if (swap_for_rtl)
        aa->angle = -aa->angle;

    /* The box holds the cover and its reflection, so the cover gets the share
     * that leaves room for the reflection under it -- and that share is the
     * size it is fitted and buffered at, before anything below reads it. */
    aa->box_height = aa->height;
    if (aa->reflect_height)
    {
        int den = 100 + aa->reflect_height;
        aa->height = (aa->height * 100 + den / 2) / den;
    }

    if (!img_filter_compile(chain, IMG_CLASSES_ALL, &aa->filter))
    {
        DEBUGF("%%Cl: %s\n", aa->filter.error);
        return WPS_ERROR_INVALID_PARAM;
    }

    /* A blurring chain renders into a buffer of width x height, and its
     * render writes at least one pixel, so an empty box would overrun it. */
    if ((aa->filter.stages & IMG_CLASS_RESIZE)
        && (aa->width < 1 || aa->height < 1))
        return WPS_ERROR_INVALID_PARAM;

    /* A turned cover is drawn from the buffered art alone, into a box it has
     * to know: no blur, which renders a picture of its own, and no corner
     * radius, which would have to turn with it. */
    if (aa->angle && ((aa->filter.stages & IMG_CLASS_RESIZE)
                      || aa->width < 1 || aa->height < 1
                      || (element->params_count > 7
                          && !isdefault(get_param(element, 7)))))
    {
        DEBUGF("%%Cl: angle needs a box, and takes no blur or radius\n");
        return WPS_ERROR_INVALID_PARAM;
    }

    /* Eighth parameter: corner radius. Clamped to the box rather than to the
     * art, which is only known once a track has one -- art smaller than the
     * box than falls back to square corners at draw time rather than taking
     * a curve too big for it. */
    aa->radius = 0;
    aa->mask = PTRTOSKINOFFSET(skin_buffer, NULL);
    if (element->params_count > 7 && !isdefault(get_param(element, 7)))
    {
        int radius = get_param(element, 7)->data.number;
        unsigned char *mask;

        if (radius < 0 || radius > ROUND_RECT_MAX_RADIUS)
            return WPS_ERROR_INVALID_PARAM;
        if (radius > aa->width / 2)
            radius = aa->width / 2;
        if (radius > aa->height / 2)
            radius = aa->height / 2;

        if (radius > 0)
        {
            mask = skin_buffer_alloc(round_rect_mask_size(radius));
            if (!mask)
                return -1;
            round_rect_build_mask(mask, radius, LCD_BLEND_OPAQUE);
            aa->radius = (uint8_t)radius;
            aa->mask = PTRTOSKINOFFSET(skin_buffer, mask);
        }
    }

    /* Ninth parameter: the name a %Cd refers to this art by. Names have to be
     * unique within the skin or a %Cd could not say which art it meant. */
    if (element->params_count > 8 && !isdefault(get_param(element, 8)))
    {
        const char *label = get_param_text(element, 8);

        if (skin_find_item(label, SKIN_FIND_ALBUMART, wps_data))
        {
            DEBUGF("%%Cl: duplicate label %s\n", label);
            return WPS_ERROR_INVALID_PARAM;
        }
        aa->label = PTRTOSKINOFFSET(skin_buffer, (void*)label);
    }

    /* Slots dedupe by dimension, and a blurred %Cl claims its decimated size,
     * so it does not share a large slot with a same-sized unblurred one.
     * That is what keeps the saving: audio_load_albumart() runs per buffered
     * track, so a full-screen slot costs ~115 KiB per track where the
     * decimated one costs about seven.
     *
     * The same dedupe is what makes several %Cl affordable: any that agree on
     * size share the one buffered bitmap, whether they are in this skin or the
     * other one. Only a new size costs anything, and there are only
     * MAX_MULTIPLE_AA of those to go round -- past that the claim fails and
     * the art simply does not draw. An unblurred chain filters the buffered
     * bitmap in place, so it keys its slot by the compiled chain and shares
     * the bitmap only with the same chain. */
    int div = img_filter_source_divisor(&aa->filter, aa->width, aa->height);
    dimensions.width = (aa->width + div - 1) / div;
    dimensions.height = (aa->height + div - 1) / div;

    uint32_t key = 0;
    if (!(aa->filter.stages & IMG_CLASS_RESIZE)
        && (aa->filter.stages || aa->filter.has_adaptive))
        key = fnv1a_bytes(&aa->filter, offsetof(struct img_filter, error)) | 1;

    /* A turned cover wants the largest square whose turned picture fills
     * the box, and is drawn scaled from the buffered art, so any cover
     * either skin already buffers at that size or larger serves it. */
    if (aa->angle)
    {
        dimensions.width = dimensions.height =
                tilt_fit(aa->angle, aa->width, aa->height);
        aa->slot = playback_claim_aa_slot_covering(&dimensions, key);
    }
    else
        aa->slot = playback_claim_aa_slot_keyed(&dimensions, key);

    /* Appended only now that nothing can still fail: an entry in the chain is
     * one skin_data_free_buflib_allocs() will release a slot for. */
    item = new_skin_token_list_item(NULL, aa);
    if (!item)
    {
        playback_release_aa_slot(aa->slot);
        return WPS_ERROR_INVALID_PARAM;
    }
    add_to_ll_chain(&wps_data->albumart, item);
    curr_albumart = aa;   /* what a following bare %Cd will draw */

    if (element->params_count > 4 && !isdefault(get_param(element, 4)))
    {
        switch (tolower(*get_param_text(element, 4)))
        {
            case 'l':
                if (swap_for_rtl)
                    aa->xalign = WPS_ALBUMART_ALIGN_RIGHT;
                else
                    aa->xalign = WPS_ALBUMART_ALIGN_LEFT;
                break;
            case 'c':
                aa->xalign = WPS_ALBUMART_ALIGN_CENTER;
                break;
            case 'r':
                if (swap_for_rtl)
                    aa->xalign = WPS_ALBUMART_ALIGN_LEFT;
                else
                    aa->xalign = WPS_ALBUMART_ALIGN_RIGHT;
                break;
        }
    }
    if (element->params_count > 5 && !isdefault(get_param(element, 5)))
    {
        switch (tolower(*get_param_text(element, 5)))
        {
            case 't':
                aa->yalign = WPS_ALBUMART_ALIGN_TOP;
                break;
            case 'c':
                aa->yalign = WPS_ALBUMART_ALIGN_CENTER;
                break;
            case 'b':
                aa->yalign = WPS_ALBUMART_ALIGN_BOTTOM;
                break;
        }
    }

    return 0;
}

/* %Cd([label][,x,y,w,h][,reflect[,strength]]): draw one of the skin's %Cl
 * declarations, optionally through a window or as a reflection -- see struct
 * skin_albumart_draw.
 *
 * A bare %Cd draws the nearest %Cl above it, which is what the load-then-draw
 * pairing reads as and what skins written before labels existed rely on --
 * `%Cl(a)%Cd%Cl(b)%Cd` draws a then b. With one %Cl, every %Cd means it, so
 * nothing about an ordinary skin changes.
 *
 * A %Cd above every %Cl leaves the art NULL and is resolved at render time to
 * the skin's first. A named one must already exist, the same rule %xd follows
 * for images. */
static int parse_albumart_display(struct skin_element* element,
                                  struct wps_token *token,
                                  struct wps_data *wps_data)
{
    struct skin_albumart_draw *ad = skin_buffer_alloc(sizeof(*ad));
    struct skin_albumart *aa = curr_albumart;
    int given = 0;

    if (!ad)
        return -1;

    ad->x = ad->y = ad->w = ad->h = 0;   /* w == 0: the whole art box */
    ad->reflect = 0;

    if (element->params_count > 0 && !isdefault(get_param(element, 0)))
    {
        const char *label = get_param_text(element, 0);

        aa = skin_find_item(label, SKIN_FIND_ALBUMART, wps_data);
        if (!aa)
        {
            DEBUGF("%%Cd: no %%Cl called %s\n", label);
            return WPS_ERROR_INVALID_PARAM;
        }
    }

    /* The window is all four or none: three of them describes no rectangle,
     * and silently ignoring the ones that were written would hide the typo. */
    for (int i = 1; i <= 4; i++)
    {
        if (element->params_count > i && !isdefault(get_param(element, i)))
            given++;
    }

    if (given == 4)
    {
        ad->x = percent_parse_param(get_param(element, 1), curr_vp->vp.width);
        ad->y = percent_parse_param(get_param(element, 2), curr_vp->vp.height);
        ad->w = percent_parse_param(get_param(element, 3), curr_vp->vp.width);
        ad->h = percent_parse_param(get_param(element, 4), curr_vp->vp.height);

        if (ad->w <= 0 || ad->h <= 0)
        {
            DEBUGF("%%Cd: window has no area\n");
            return WPS_ERROR_INVALID_PARAM;
        }
    }
    else if (given != 0)
    {
        DEBUGF("%%Cd: a window needs all of x, y, width and height\n");
        return WPS_ERROR_INVALID_PARAM;
    }

    /* The older reflection, superseded by %Cl's `reflect` and kept only so
     * third-party themes written for it still load. Remove it -- this clause,
     * skin_albumart_draw.reflect, its branch in draw_album_art() and the "si"
     * on %Cd in custom_tags.c -- once those themes have moved to %Cl's. */
    if (element->params_count > 5 && !isdefault(get_param(element, 5)))
    {
        int strength = 35;

        if (strcmp(get_param_text(element, 5), "reflect") || given)
        {
            DEBUGF("%%Cd: the sixth argument is reflect, with no window\n");
            return WPS_ERROR_INVALID_PARAM;
        }
        if (element->params_count > 6 && !isdefault(get_param(element, 6)))
            strength = get_param(element, 6)->data.number;
        if (strength < 1 || strength > 100)
        {
            DEBUGF("%%Cd: reflection strength runs 1 to 100\n");
            return WPS_ERROR_INVALID_PARAM;
        }
        ad->reflect = strength;
    }

    ad->art = PTRTOSKINOFFSET(skin_buffer, aa);
    token->value.data = PTRTOSKINOFFSET(skin_buffer, ad);
    return 0;
}

/* Skin variables. A skin refers to one by name; the first tag that mentions a
 * name creates it, so %vg can read a variable a later %vs writes. */
static struct skin_var* find_or_add_var(const char* label,
                                        struct wps_data *data)
{
    struct skin_var* ret = skin_find_item(label, SKIN_VARIABLE, data);
    if (ret)
        return ret;
    ret = skin_buffer_alloc(sizeof(*ret));
    if (!ret)
        return ret;
    ret->label = PTRTOSKINOFFSET(skin_buffer, label);
    ret->value = 1;
    ret->last_changed = 0xffff; /* "never", as %vl tests for */
    struct skin_token_list *item = new_skin_token_list_item(NULL, ret);
    if (!item)
        return NULL;
    add_to_ll_chain(&data->skinvars, item);
    return ret;
}

static int parse_skinvar(  struct skin_element *element,
                           struct wps_token *token,
                           struct wps_data *wps_data)
{
    const char* label = get_param_text(element, 0);
    struct skin_var* var = find_or_add_var(label, wps_data);
    if (!var)
        return WPS_ERROR_INVALID_PARAM;
    switch (token->type)
    {
        case SKIN_TOKEN_VAR_GETVAL:
            token->value.data = PTRTOSKINOFFSET(skin_buffer, var);
            return 0;
        case SKIN_TOKEN_VAR_SET:
        {
            static const char * const sv_options[] = {"touch", "set", "inc", "dec", NULL};
            struct skin_var_changer *data = skin_buffer_alloc(sizeof(*data));
            if (!data)
                return WPS_ERROR_INVALID_PARAM;
            data->var = PTRTOSKINOFFSET(skin_buffer, var);
            char *text_param1 = get_param_text(element, 1);
            int sv_op = string_option(text_param1, sv_options, false);
            if (!isdefault(get_param(element, 2)))
                data->newval = get_param(element, 2)->data.number;
            else if (sv_op != 0) /*!touch*/
                return WPS_ERROR_INVALID_PARAM;
            data->max = 0;
            if (sv_op == 1) /*set*/
                data->direct = true;
            else if (sv_op == 2) /*inc*/
            {
                data->direct = false;
            }
            else if (sv_op == 3) /*dec*/
            {
                data->direct = false;
                data->newval *= -1;
            }
            else if (sv_op == 0) /*touch*/
            {
                data->direct = false;
                data->newval = 0;
            }
            if (element->params_count > 3)
                data->max = get_param(element, 3)->data.number;
            token->value.data = PTRTOSKINOFFSET(skin_buffer, data);
        }
        return 0;
        case SKIN_TOKEN_VAR_TIMEOUT:
        {
            struct skin_var_lastchange *data = skin_buffer_alloc(sizeof(*data));
            if (!data)
                return WPS_ERROR_INVALID_PARAM;
            data->var = PTRTOSKINOFFSET(skin_buffer, var);
            data->timeout = 10;
            if (element->params_count > 1)
                data->timeout = get_param(element, 1)->data.number;
            data->timeout *= TIMEOUT_UNIT;
            token->value.data = PTRTOSKINOFFSET(skin_buffer, data);
        }
        default:
            return 0;
    }
}

static bool check_feature_tag(const int type)
{
    switch (type)
    {
        case SKIN_TOKEN_RTC_PRESENT:
            return true;
        case SKIN_TOKEN_HAVE_RECORDING:
            return false;
        case SKIN_TOKEN_HAVE_TUNER:
            return true;
        case SKIN_TOKEN_HAVE_TOUCH:
            return false;

        default: /* not a tag we care about, just don't skip */
            return true;
    }
}

/* This is used to free any buflib allocations before the rest of
 * wps_data is reset.
 * The call to this in settings_apply_skins() is the last chance to do
 * any core_free()'s before wps_data is trashed and those handles lost
 */
void skin_data_free_buflib_allocs(struct wps_data *wps_data)
{
    if (wps_data->wps_loaded)
        skin_buffer = get_skin_buffer(wps_data);

    if (!skin_buffer)
        goto abort;

    struct skin_token_list *list = SKINOFFSETTOPTR(skin_buffer, wps_data->images);
    int16_t *font_ids = SKINOFFSETTOPTR(skin_buffer, wps_data->font_ids);
    while (list)
    {
        struct wps_token *token = SKINOFFSETTOPTR(skin_buffer, list->token);
        struct gui_img *img = NULL;
        if (token)
            img = (struct gui_img*)SKINOFFSETTOPTR(skin_buffer, token->value.data);
        if (img && img->buflib_handle > 0)
        {
            struct skin_token_list *imglist = SKINOFFSETTOPTR(skin_buffer, list->next);

            core_free(img->buflib_handle);
            while (imglist)
            {
                struct wps_token *freetoken = SKINOFFSETTOPTR(skin_buffer, imglist->token);
                struct gui_img *freeimg = NULL;
                if (freetoken)
                    freeimg = (struct gui_img*)SKINOFFSETTOPTR(skin_buffer, freetoken->value.data);
                if (freeimg && img->buflib_handle == freeimg->buflib_handle)
                    freeimg->buflib_handle = -1;
                imglist = SKINOFFSETTOPTR(skin_buffer, imglist->next);
            }
        }
        list = SKINOFFSETTOPTR(skin_buffer, list->next);
    }
    if (font_ids != NULL)
    {
        while (wps_data->font_count > 0)
            font_unload(font_ids[--wps_data->font_count]);
    }

    /* Both jobs are done here rather than in skin_data_reset(): the album art
     * chain lives in the buffer this function goes on to free, so by the time
     * that runs the filter handles and the slots they were claimed against
     * can no longer be read. Clearing the chain below makes a second call a
     * no-op, so no slot is released twice. */
    {
        struct skin_token_list *node =
                SKINOFFSETTOPTR(skin_buffer, wps_data->albumart);

        while (node)
        {
            struct skin_albumart *aa = skin_albumart_of(skin_buffer, node);

            if (aa)
            {
                if (aa->filter_handle > 0)
                    aa->filter_handle = core_free(aa->filter_handle);
                if (aa->tilt_handle > 0)
                    aa->tilt_handle = core_free(aa->tilt_handle);
                playback_release_aa_slot(aa->slot);
            }
            node = SKINOFFSETTOPTR(skin_buffer, node->next);
        }
    }

abort:
    wps_data->font_ids = PTRTOSKINOFFSET(skin_buffer, NULL); /* Safe if skin_buffer is NULL */
    wps_data->images = PTRTOSKINOFFSET(skin_buffer, NULL);
    wps_data->albumart = PTRTOSKINOFFSET(skin_buffer, NULL);
    if (wps_data->buflib_handle > 0)
        core_unpin(wps_data->buflib_handle); /* balance the pin in skin_data_load() */
    wps_data->buflib_handle = core_free(wps_data->buflib_handle);
}

/*
 * initial setup of wps_data; does reset everything
 * except fields which need to survive, i.e.
 * Also called if the load fails
 **/
static void skin_data_reset(struct wps_data *wps_data)
{
    skin_data_free_buflib_allocs(wps_data);
    wps_data->images = INVALID_OFFSET;
    wps_data->tree = INVALID_OFFSET;
    wps_data->skinvars = INVALID_OFFSET;
    if (wps_data->backdrop_id >= 0)
        skin_backdrop_unload(wps_data->backdrop_id);
    backdrop_filename = NULL;
    wps_data->albumart = INVALID_OFFSET;   /* slots already released above */

    wps_data->peak_meter_enabled = false;
    wps_data->spectrum_enabled = false;
    wps_data->textbox_moving = false;
    wps_data->draws_quickscreen = false;
    wps_data->wps_sb_tag = false;
    wps_data->show_sb_on_wps = false;
    wps_data->use_extra_framebuffer = false;
    wps_data->wps_loaded = false;
}

static int buflib_move_callback(int handle, void* current, void* new)
{
    (void)handle;
    (void)current;
    (void)new;
    /* Any active skins may be scrolling - which means using viewports which
     * will be moved after this callback returns. This is a hammer to make that
     * safe. TODO: use a screwdriver instead.
     */
    FOR_NB_SCREENS(i)
        screens[i].scroll_stop();

    for (int i = 0; i < SKINNABLE_SCREENS_COUNT; i++)
        skin_request_full_update(i);

    return BUFLIB_CB_OK;
}

static int load_skin_bmp(struct wps_data *wps_data, struct gui_img *img, char* bmpdir)
{

    (void)wps_data; /* only needed for remote targets */
    static char img_path[MAX_PATH]; /* off the main stack, see load_skin_data() */
    struct bitmap *bitmap = &img->bm;

    get_image_filename(bitmap->data, bmpdir,
                       img_path, sizeof(img_path));

    static struct buflib_callbacks buflib_ops = {buflib_move_callback, NULL, NULL};
    int handle;
    int bmpformat;
    ssize_t buf_reqd;
    bmpformat = img->dither ? FORMAT_ANY|FORMAT_DITHER|FORMAT_TRANSPARENT :
                              FORMAT_ANY|FORMAT_TRANSPARENT;

    handle = core_load_bmp(img_path, bitmap, bmpformat, &buf_reqd, &buflib_ops);
    if (handle != CLB_ALOC_ERR)
    {
        /* NOTE!: bitmap->data == NULL to force a crash later if the
           caller doesnt call core_get_data() */
        _stats->buflib_handles++;
        _stats->images_size += buf_reqd;
        return handle;
    }

    if (buf_reqd == CLB_READ_ERR)
    {
        /* Abort if we can't load an image */
        DEBUGF("Couldn't load '%s' (%zu)\n", img_path, buf_reqd);
        debug_log(DEBUG_LOG_SKIN, "bitmap %s: cannot read", img_path);
    }
    else
    {
        DEBUGF("Not enough skin buffer: need %zd more.\n",
                buf_reqd - skin_buffer_freespace());
        debug_log(DEBUG_LOG_SKIN, "bitmap %s: no room for %ld bytes",
                  img_path, (long)buf_reqd);
    }

    return -1;
}

/* Marks the first member of each %Vk stack, which lays it out when the render
 * reaches it, and no_hold on every member, which can move. A %VB viewport
 * draws into the backdrop, which a move would not clear, so it is left out,
 * and so is a member past the SKIN_STACK_MAX that stack_layout() places: it
 * stays where the skin put it. */
static void mark_stacks(struct skin_element *tree)
{
    struct skin_element *el, *earlier;

    for (el = tree; el; el = SKINOFFSETTOPTR(skin_buffer, el->next))
    {
        struct skin_viewport *a = SKINOFFSETTOPTR(skin_buffer, el->data);
        int before = 0;

        if (!a || !a->stack_height)
            continue;
        if (a->output_to_backdrop_buffer)
        {
            a->stack_height = 0;
            continue;
        }
        for (earlier = tree; earlier != el;
             earlier = SKINOFFSETTOPTR(skin_buffer, earlier->next))
        {
            struct skin_viewport *b = SKINOFFSETTOPTR(skin_buffer, earlier->data);

            if (b && skin_vp_same_stack(a, b))
                before++;
        }
        if (before >= SKIN_STACK_MAX)
        {
            a->stack_height = 0;
            continue;
        }
        a->no_hold = true;
        a->stack_first = before == 0;
    }
}

/* Marks no_hold on each viewport a later one overlaps: the later one's clear,
 * when it is hidden, erases the earlier one's images after their pass */
static void mark_overlapped(struct skin_element *el)
{
    for (; el; el = SKINOFFSETTOPTR(skin_buffer, el->next))
    {
        struct skin_viewport *a = SKINOFFSETTOPTR(skin_buffer, el->data);
        struct skin_element *later;

        if (!a)
            continue;
        for (later = SKINOFFSETTOPTR(skin_buffer, el->next);
             later && !a->no_hold;
             later = SKINOFFSETTOPTR(skin_buffer, later->next))
        {
            struct skin_viewport *b = SKINOFFSETTOPTR(skin_buffer, later->data);

            if (b && a->vp.x < b->vp.x + b->vp.width
                && b->vp.x < a->vp.x + a->vp.width
                && a->vp.y < b->vp.y + b->vp.height
                && b->vp.y < a->vp.y + a->vp.height)
                a->no_hold = true;
        }
    }
}

static bool load_skin_bitmaps(struct wps_data *wps_data, char *bmpdir)
{
    struct skin_token_list *list;
    bool retval = true; /* return false if a single image failed to load */

    /* regular images */
    list = SKINOFFSETTOPTR(skin_buffer, wps_data->images);
    while (list)
    {
        struct wps_token *token = SKINOFFSETTOPTR(skin_buffer, list->token);
        if (!token) goto skip;
        struct gui_img *img = (struct gui_img*)SKINOFFSETTOPTR(skin_buffer, token->value.data);

        if (img && !img->loaded)
        {
            if (img->using_preloaded_icons)
            {
                img->loaded = true;
                token->type = SKIN_TOKEN_IMAGE_DISPLAY_LISTICON;
            }
            else
            {
                static char path[MAX_PATH]; /* see load_skin_data() */
                int handle;
                strmemccpy(path, img->bm.data, sizeof(path));
                handle = load_skin_bmp(wps_data, img, bmpdir);
                img->buflib_handle = handle;
                img->loaded = img->buflib_handle > 0;

                if (img->loaded)
                {
                    struct skin_token_list *imglist = SKINOFFSETTOPTR(skin_buffer, list->next);
                    img->subimage_height = img->bm.height / img->num_subimages;
                    struct bitmap* loaded_bm = &img->bm;
                    while (imglist)
                    {
                        token = SKINOFFSETTOPTR(skin_buffer, imglist->token);
                        if (token) {
                            img = (struct gui_img*)SKINOFFSETTOPTR(skin_buffer, token->value.data);
                            if (img && img->bm.data && !strcmp(path, img->bm.data))
                            {
                                img->loaded = true;
                                img->buflib_handle = handle;
                                img->bm = *loaded_bm;
                                img->subimage_height = img->bm.height / img->num_subimages;
                            }
                        }
                        imglist = SKINOFFSETTOPTR(skin_buffer, imglist->next);
                    }
                }
                else
                    retval = false;
            }
        }
    skip:
        list = SKINOFFSETTOPTR(skin_buffer, list->next);
    }

    wps_data->backdrop_id = skin_backdrop_assign(backdrop_filename, bmpdir, curr_screen);
    return retval;
}

static bool skin_load_fonts(struct wps_data *data)
{
    /* don't spit out after the first failue to aid debugging */
    int16_t id_array[MAXUSERFONTS];
    int font_count = 0;
    bool success = true;
    struct skin_element *vp_list;
    int font_id;
    /* walk though each viewport and assign its font */
    for(vp_list = SKINOFFSETTOPTR(skin_buffer, data->tree);
        vp_list; vp_list = SKINOFFSETTOPTR(skin_buffer, vp_list->next))
    {
        /* first, find the viewports that have a non-sys/ui-font font */
        struct skin_viewport *skin_vp =
                SKINOFFSETTOPTR(skin_buffer, vp_list->data);
        if (!skin_vp) continue;
        struct viewport *vp = &skin_vp->vp;

        font_id = skin_vp->parsed_fontid;
        if (font_id == 1)
        {   /* the usual case -> built-in fonts */
            vp->font = screens[curr_screen].getuifont();
            continue;
        }
        else if (font_id <= 0)
        {
            vp->font = FONT_SYSFIXED;
            DEBUGF("WARNING: Do not use SYSFONT (id 0) in viewports!\n");
            continue;
        }

        /* now find the corresponding skin_font */
        struct skin_font *font = &skinfonts[font_id-2];
        if (!font->name)
        {
            if (success)
            {
                splashf(HZ, ID2P(LANG_FONT_LOAD_ERROR), "(no name)");
                DEBUGF("font %d not specified\n", font_id);
                debug_log(DEBUG_LOG_SKIN, "font %d: used but not named",
                          font_id);
            }
            success = false;
            continue;
        }

        /* load the font - will handle loading the same font again if
         * multiple viewports use the same */
        if (font->id < 0)
        {
            char path[MAX_PATH];
            snprintf(path, sizeof path, FONT_DIR "/%s", font->name);
            font->id = font_load_ex(path, 0, skinfonts[font_id-2].glyphs);

            /* printf("[%d] %s -> %d\n",font_id, font->name, font->id); */
            id_array[font_count++] = font->id;
        }

        if (font->id < 0)
        {
            splashf(HZ, ID2P(LANG_FONT_LOAD_ERROR), font->name);
            DEBUGF("Unable to load font %d: '%s'\n", font_id, font->name);
            debug_log(DEBUG_LOG_SKIN, "font %s: cannot load", font->name);
            font->name = NULL; /* to stop trying to load it again if we fail */
            success = false;
            continue;
        }

        /* finally, assign the font_id to the viewport */
        vp->font = font->id;
    }
    if (font_count)
    {
        int16_t *font_ids = skin_buffer_alloc(font_count * sizeof(font_ids[0]));
        if (!success || font_ids == NULL)
        {
            while (font_count > 0)
            {
                if(id_array[--font_count] != -1)
                    font_unload(id_array[font_count]);
            }
            data->font_ids = PTRTOSKINOFFSET(skin_buffer, NULL);
            return false;
        }
        memcpy(font_ids, id_array, sizeof(font_ids[0])*font_count);
        data->font_count = font_count;
        data->font_ids = PTRTOSKINOFFSET(skin_buffer, font_ids);
    }
    else
    {
        data->font_count = 0;
        data->font_ids = PTRTOSKINOFFSET(skin_buffer, NULL);
    }
    return success;
}

static int convert_viewport(struct wps_data *data, struct skin_element* element)
{
    struct skin_viewport *skin_vp = skin_buffer_alloc(sizeof(*skin_vp));
    struct screen *display = &screens[curr_screen];

    if (!skin_vp)
        return CALLBACK_ERROR;

    skin_vp->hidden_flags = 0;
    skin_vp->label = PTRTOSKINOFFSET(skin_buffer, NULL);
    skin_vp->is_infovp = false;
    skin_vp->has_busy_tag = false;
    skin_vp->has_scroll_textbox = false;
    skin_vp->no_hold = false;
    skin_vp->parsed_fontid = 1;
    element->data = PTRTOSKINOFFSET(skin_buffer, skin_vp);
    curr_vp = skin_vp;
    curr_viewport_element = element;
    if (!first_viewport)
        first_viewport = element;

    viewport_set_defaults(&skin_vp->vp, curr_screen);

    skin_vp->output_to_backdrop_buffer = false;
    skin_vp->vb_unkeepable = false;
    skin_vp->vb_key = 0;
    skin_vp->stack_top = skin_vp->stack_height = skin_vp->stack_decl_y = 0;
    skin_vp->stack_align = 'c';
    skin_vp->stack_first = skin_vp->stack_moved = false;
    skin_vp->start_gradient.start = global_settings.lss_color;
    skin_vp->start_gradient.end = global_settings.lse_color;
    skin_vp->start_gradient.text = global_settings.lst_color;
    skin_vp->dc_orig_fg = skin_vp->vp.fg_pattern;
    skin_vp->dc_orig_bg = skin_vp->vp.bg_pattern;


    struct skin_tag_parameter *param = get_param(element, 0);
    if (element->params_count == 0) /* default viewport */
    {
        if (data->tree == INVALID_OFFSET) /* first viewport in the skin */
            data->tree = PTRTOSKINOFFSET(skin_buffer, element);
        skin_vp->label = VP_DEFAULT_LABEL;
        return CALLBACK_OK;
    }

    if (element->params_count == 6)
    {
        if (element->tag->type == SKIN_TOKEN_UIVIEWPORT_LOAD)
        {
            skin_vp->is_infovp = true;
            if (isdefault(param))
            {
                skin_vp->hidden_flags = VP_NEVER_VISIBLE;
                skin_vp->label = VP_DEFAULT_LABEL;
            }
            else
            {
                skin_vp->hidden_flags = VP_NEVER_VISIBLE;
                skin_vp->label = param->data.text;
            }
        }
        else
        {
                skin_vp->hidden_flags = VP_DRAW_HIDEABLE|VP_DRAW_HIDDEN;
                skin_vp->label = param->data.text;
        }
        param++;
    }
    /* x */
    if (!isdefault(param))
    {
        skin_vp->vp.x = param->data.number;
        if (param->data.number < 0)
            skin_vp->vp.x += display->lcdwidth;
        else if (param->type == PERCENT)
            skin_vp->vp.x = param->data.number * display->lcdwidth / 1000;
    }
    param++;
    /* y */
    if (!isdefault(param))
    {
        skin_vp->vp.y = param->data.number;
        if (param->data.number < 0)
            skin_vp->vp.y += display->lcdheight;
        else if (param->type == PERCENT)
            skin_vp->vp.y = param->data.number * display->lcdheight / 1000;
    }
    param++;
    /* width */
    if (!isdefault(param))
    {
        skin_vp->vp.width = param->data.number;
        if (param->data.number < 0)
            skin_vp->vp.width = (skin_vp->vp.width + display->lcdwidth) - skin_vp->vp.x;
        else if (param->type == PERCENT)
            skin_vp->vp.width = param->data.number * display->lcdwidth / 1000;
    }
    else
    {
        skin_vp->vp.width = display->lcdwidth - skin_vp->vp.x;
    }
    param++;
    /* height */
    if (!isdefault(param))
    {
        skin_vp->vp.height = param->data.number;
        if (param->data.number < 0)
            skin_vp->vp.height = (skin_vp->vp.height + display->lcdheight) - skin_vp->vp.y;
        else if (param->type == PERCENT)
            skin_vp->vp.height = param->data.number * display->lcdheight / 1000;
    }
    else
    {
        skin_vp->vp.height = display->lcdheight - skin_vp->vp.y;
    }
    param++;
    /* font */
    if (!isdefault(param))
        skin_vp->parsed_fontid = param->data.number;
    if ((unsigned) skin_vp->vp.x >= (unsigned) display->lcdwidth ||
        skin_vp->vp.width + skin_vp->vp.x > display->lcdwidth ||
        (unsigned) skin_vp->vp.y >= (unsigned) display->lcdheight ||
        skin_vp->vp.height + skin_vp->vp.y > display->lcdheight)
        return CALLBACK_ERROR;

    /* Fix x position for RTL languages */
    if (follow_lang_direction && lang_is_rtl())
        skin_vp->vp.x = display->lcdwidth - skin_vp->vp.x - skin_vp->vp.width;

    return CALLBACK_OK;
}

static int skin_element_callback(struct skin_element* element, void* data)
{
    struct wps_data *wps_data = (struct wps_data *)data;
    struct wps_token *token;
    parse_function function = NULL;

    switch (element->type)
    {
        /* IMPORTANT: element params are shared, so copy them if needed
         *            or use then NOW, dont presume they have a long lifespan
         */
        case TAG:
        {
            token = skin_buffer_alloc(sizeof(*token));
            if (!token)
                return CALLBACK_ERROR;
            memset(token, 0, sizeof(*token));
            token->type = element->tag->type;
            token->value.data = INVALID_OFFSET;

            if (element->tag->flags&SKIN_RTC_REFRESH)
            {
                curr_line->update_mode |= SKIN_REFRESH_DYNAMIC;
            }
            else
                curr_line->update_mode |= element->tag->flags&SKIN_REFRESH_ALL;

            element->data = PTRTOSKINOFFSET(skin_buffer, token);

            /* Some tags need special handling for the tag, so add them here */
            switch (token->type)
            {
                case SKIN_TOKEN_ALIGN_LANGDIRECTION:
                    follow_lang_direction = 2;
                    break;
                case SKIN_TOKEN_SUBLINE_SCROLL:
                    curr_scroll_line = element->line;
                    if (curr_vp)
                        curr_vp->no_hold = true;
                    if ((curr_skin == WPS || curr_skin == CUSTOM_STATUSBAR)
                        && curr_textbox
                        && curr_textbox_line == element->line)
                    {
                        curr_textbox->scroll = true;
                        curr_vp->has_scroll_textbox = true;
                    }
                    break;
                case SKIN_TOKEN_LOGICAL_IF:
                    function = parse_logical_if;
                    break;
                case SKIN_TOKEN_LOGICAL_AND:
                case SKIN_TOKEN_LOGICAL_OR:
                    function = parse_logical_andor;
                    break;
                case SKIN_TOKEN_SUBSTRING:
                    function = parse_substring_tag;
                    break;
                case SKIN_TOKEN_SELECT:
                    function = parse_select;
                    break;
                case SKIN_TOKEN_TEXT_WIDTH:
                    function = parse_store_element;
                    break;
                case SKIN_TOKEN_WORD_WRAP:
                    function = parse_wordwrap;
                    break;
                case SKIN_TOKEN_MATH:
                case SKIN_TOKEN_STRLEN:
                case SKIN_TOKEN_STRFIND:
                case SKIN_TOKEN_PAD:
                case SKIN_TOKEN_TRIM:
                    function = parse_store_element;
                    break;
                case SKIN_TOKEN_TEXT_BOX:
                    function = parse_textbox;
                    break;
                case SKIN_TOKEN_PROGRESSBAR:
                case SKIN_TOKEN_VOLUME:
                case SKIN_TOKEN_BATTERY_PERCENT:
                case SKIN_TOKEN_PLAYER_PROGRESSBAR:
                case SKIN_TOKEN_PEAKMETER_LEFT:
                case SKIN_TOKEN_PEAKMETER_RIGHT:
                case SKIN_TOKEN_PLAYLIST_PERCENT:
                case SKIN_TOKEN_PLAYLIST_ELAPSED_PERCENT:
                case SKIN_TOKEN_LIST_NEEDS_SCROLLBAR:
                    function = parse_progressbar_tag;
                    break;
                case SKIN_TOKEN_SUBLINE_TIMEOUT:
                case SKIN_TOKEN_BUTTON_VOLUME:
                case SKIN_TOKEN_TRACK_STARTING:
                case SKIN_TOKEN_TRACK_ENDING:
                case SKIN_TOKEN_LASTTOUCH:
                    function = parse_timeout_tag;
                    break;
                case SKIN_TOKEN_LIST_ITEM_TEXT:
                case SKIN_TOKEN_LIST_ITEM_ICON:
                case SKIN_TOKEN_LIST_ITEM_ALBUMART:
                case SKIN_TOKEN_LIST_ITEM_KIND:
                case SKIN_TOKEN_LIST_ITEM_POSITION:
                case SKIN_TOKEN_LIST_ITEM_DISC:
                case SKIN_TOKEN_LIST_ITEM_LENGTH:
                case SKIN_TOKEN_LIST_ITEM_VALUE:
                case SKIN_TOKEN_LIST_ITEM_RANGE:
                case SKIN_TOKEN_LIST_ITEM_PLAYING:
                    function = parse_listitem;
                    break;
                case SKIN_TOKEN_SPECTRUM_BARS:
                    function = parse_spectrumbars;
                    break;
                case SKIN_TOKEN_DISABLE_THEME:
                case SKIN_TOKEN_ENABLE_THEME:
                case SKIN_TOKEN_DRAW_INBUILTBAR:
                    function = parse_statusbar_tags;
                    break;
                case SKIN_TOKEN_LIST_TITLE_TEXT:
                    sb_skin_has_title(curr_screen);
                    break;
                /* Only the statusbar skin's parse resets these three flags,
                 * so only it may set them. */
                case SKIN_TOKEN_LIST_HEADER:
                    if (curr_skin == CUSTOM_STATUSBAR)
                        sb_skin_uses_header(curr_screen);
                    function = parse_list_header;
                    break;
                case SKIN_TOKEN_LIST_ITEM_MARKED:
                    if (curr_skin == CUSTOM_STATUSBAR)
                        sb_skin_uses_mark(curr_screen);
                    function = parse_listitem;
                    break;
                case SKIN_TOKEN_TOP_QUICKSETTING_NAME:
                case SKIN_TOKEN_TOP_QUICKSETTING_VALUE:
                case SKIN_TOKEN_BOTTOM_QUICKSETTING_NAME:
                case SKIN_TOKEN_BOTTOM_QUICKSETTING_VALUE:
                case SKIN_TOKEN_LEFT_QUICKSETTING_NAME:
                case SKIN_TOKEN_LEFT_QUICKSETTING_VALUE:
                case SKIN_TOKEN_RIGHT_QUICKSETTING_NAME:
                case SKIN_TOKEN_RIGHT_QUICKSETTING_VALUE:
                    wps_data->draws_quickscreen = true;
                    break;
                case SKIN_TOKEN_DRAWRECTANGLE:
                    function = parse_drawrectangle;
                    break;
                case SKIN_TOKEN_STATION_MARKS:
                    function = parse_station_marks;
                    break;
                case SKIN_TOKEN_FILE_DIRECTORY:
                    token->value.i = get_param(element, 0)->data.number;
                    break;
                case SKIN_TOKEN_FILE_TEXT:
                    function = parse_filetext;
                    break;
                case SKIN_TOKEN_VIEWPORT_FGCOLOUR:
                case SKIN_TOKEN_VIEWPORT_BGCOLOUR:
                    function = parse_viewportcolour;
                    break;
                case SKIN_TOKEN_IMAGE_BACKDROP:
                    function = parse_image_special;
                    break;
                case SKIN_TOKEN_VIEWPORT_TEXTSTYLE:
                    function = parse_viewporttextstyle;
                    break;
                case SKIN_TOKEN_VIEWPORT_TEXTSHADOW:
                    function = parse_viewporttextshadow;
                    break;
                case SKIN_TOKEN_VIEWPORT_STACK:
                    function = parse_viewport_stack;
                    break;
                case SKIN_TOKEN_LINE_HEIGHT:
                    /* 0 stands for "the viewport's own height", which is only
                     * known at render; a written height is taken as it is, and
                     * a negative one is refused, since value.i is unsigned. */
                    if (element->params_count > 0 &&
                        !isdefault(get_param(element, 0)))
                    {
                        if (get_param(element, 0)->data.number < 0)
                            return CALLBACK_ERROR;
                        token->value.i = get_param(element, 0)->data.number;
                    }
                    else
                        token->value.i = 0;
                    break;
                case SKIN_TOKEN_VLED_HDD:
                case SKIN_TOKEN_VLED_BUILDING:
                case SKIN_TOKEN_VLED_WORKING:
                    curr_vp->has_busy_tag = true;
                    break;
                case SKIN_TOKEN_VIEWPORT_DRAWONBG:
                    curr_vp->output_to_backdrop_buffer = true;
                    backdrop_filename = BACKDROP_BUFFERNAME;
                    wps_data->use_extra_framebuffer = true;
                    break;
                case SKIN_TOKEN_VIEWPORT_GRADIENT_SETUP:
                    function = parse_viewport_gradient_setup;
                    break;
                case SKIN_TOKEN_TRANSLATEDSTRING:
                case SKIN_TOKEN_SETTING:
                    function = parse_setting_and_lang;
                    break;
                case SKIN_TOKEN_VIEWPORT_CUSTOMLIST:
                    function = parse_playlistview;
                    break;
                case SKIN_TOKEN_LOAD_FONT:
                    function = parse_font_load;
                    break;
                case SKIN_TOKEN_VIEWPORT_ENABLE:
                case SKIN_TOKEN_UIVIEWPORT_ENABLE:
                    token->value.data = get_param(element, 0)->data.text;
                    break;
                case SKIN_TOKEN_IMAGE_PRELOAD_DISPLAY:
                case SKIN_TOKEN_IMAGE_DISPLAY_9SEGMENT:
                    function = parse_image_display;
                    break;
                case SKIN_TOKEN_IMAGE_PRELOAD:
                case SKIN_TOKEN_IMAGE_DISPLAY:
                    function = parse_image_load;
                    break;
                case SKIN_TOKEN_LIST_ITEM_CFG:
                    if (curr_skin == CUSTOM_STATUSBAR)
                        sb_skin_uses_rows(curr_screen);
                    function = parse_listitemviewport;
                    break;
                case SKIN_TOKEN_ALBUMART_LOAD:
                    function = parse_albumart_load;
                    break;
                case SKIN_TOKEN_ALBUMART_DISPLAY:
                    function = parse_albumart_display;
                    break;
                case SKIN_TOKEN_VAR_SET:
                case SKIN_TOKEN_VAR_GETVAL:
                case SKIN_TOKEN_VAR_TIMEOUT:
                    function = parse_skinvar;
                    break;
                default:
                    break;
            }
            if (function)
            {
                if (function(element, token, wps_data) != 0)
                    return CALLBACK_ERROR;
            }
            /* tags that start with 'F', 'I' or 'D' are for the next file */
            if ( *(element->tag->name) == 'I' || *(element->tag->name) == 'F' ||
                 *(element->tag->name) == 'D')
                token->next = true;
            else if ( token->type == SKIN_TOKEN_TRACK_LENGTH && *(element->tag->name) == 'P')
                token->next = true;

            if (follow_lang_direction > 0 )
                follow_lang_direction--;
            break;
        }
        case VIEWPORT:
            return convert_viewport(wps_data, element);
        case LINE:
        {
            curr_line = skin_buffer_alloc(sizeof(*curr_line));
            if (!curr_line)
                return CALLBACK_ERROR;
            curr_line->update_mode = SKIN_REFRESH_STATIC;
            element->data = PTRTOSKINOFFSET(skin_buffer, curr_line);
        }
        break;
        case LINE_ALTERNATOR:
        {
            struct line_alternator *alternator = skin_buffer_alloc(sizeof(*alternator));
            if (!alternator)
                return CALLBACK_ERROR;
            alternator->current_line = 0;
            alternator->next_change_tick = current_tick;
            element->data = PTRTOSKINOFFSET(skin_buffer, alternator);
        }
        break;
        case CONDITIONAL:
        {
            struct conditional *conditional = skin_buffer_alloc(sizeof(*conditional));
            if (!conditional)
                return CALLBACK_ERROR;
            conditional->last_value = -1;
            conditional->token = element->data;
            element->data = PTRTOSKINOFFSET(skin_buffer, conditional);
            if (!check_feature_tag(element->tag->type))
            {
                return FEATURE_NOT_AVAILABLE;
            }
            return CALLBACK_OK;
        }
        case TEXT:
            curr_line->update_mode |= SKIN_REFRESH_STATIC;
            break;
        default:
            break;
    }
    return CALLBACK_OK;
}

/* to setup up the wps-data from a format-buffer (isfile = false)
   from a (wps-)file (isfile = true)*/
static bool load_skin_data(enum skinnable_screens skin,
                           enum screen_type screen, struct wps_data *wps_data,
                           const char *buf, bool isfile,
                           struct skin_stats *stats)
{
    char *wps_buffer = NULL;
    if (!wps_data || !buf)
        return false;
    int i;
    for (i=0;i<MAXUSERFONTS;i++)
    {
        skinfonts[i].id = -1;
        skinfonts[i].name = NULL;
    }
#ifdef DEBUG_SKIN_ENGINE
    if (isfile && debug_wps)
    {
        DEBUGF("\n=====================\nLoading '%s'\n=====================\n", buf);
    }
#endif

    _stats = stats;
    skin_clear_stats(stats);
    /* get buffer space from the plugin buffer */
    size_t buffersize = 0;
    wps_buffer = (char *)app_get_buffer(&buffersize, "skin parser");

    if (!wps_buffer)
        return false;

    skin_data_reset(wps_data);
    wps_data->wps_loaded = false;
    curr_screen = screen;
    curr_skin = skin;
    curr_line = NULL;
    curr_textbox = NULL;
    curr_scroll_line = -1;
    curr_vp = NULL;
    curr_viewport_element = NULL;
    first_viewport = NULL;
    curr_albumart = NULL;

    if (isfile)
    {
        int fd = open_utf8(buf, O_RDONLY);

        if (fd < 0)
        {
            debug_log(DEBUG_LOG_SKIN, "cannot open");
            return false;
        }
        /* The whole file in one read, its CRs dropped and a newline put after
           the last line: the parser wants every line to end in one. */
        ssize_t got = read(fd, wps_buffer, buffersize - 2);
        unsigned int start = 0;
        for (ssize_t i = 0; i < got; i++)
        {
            if (wps_buffer[i] != '\r')
                wps_buffer[start++] = wps_buffer[i];
        }
        if (start > 0 && wps_buffer[start - 1] != '\n')
            wps_buffer[start++] = '\n';
        wps_buffer[start] = 0;
        close(fd);
        if (start <= 0)
        {
            debug_log(DEBUG_LOG_SKIN, "empty");
            return false;
        }
        start++;
        skin_buffer = &wps_buffer[start];
        buffersize -= start;
    }
    else
    {
        skin_buffer = wps_buffer;
        wps_buffer = (char*)buf;
    }

    /* align to long */
    ALIGN_BUFFER(skin_buffer, buffersize, sizeof(long));
    backdrop_filename = "-";
    wps_data->backdrop_id = -1;
    /* parse the skin source */
    skin_buffer_init(skin_buffer, buffersize);
    struct skin_element *tree = skin_parse(wps_buffer, skin_element_callback, wps_data);
    wps_data->max_depth = skin_parse_max_depth();
    wps_data->tree = PTRTOSKINOFFSET(skin_buffer, tree);
    mark_overlapped(tree);
    mark_stacks(tree);
    if (!SKINOFFSETTOPTR(skin_buffer, wps_data->tree)) {
#ifdef DEBUG_SKIN_ENGINE
        if (isfile && debug_wps)
            skin_error_format_message();
#endif
        /* The parser keeps no error position on the player; CheckWPS
         * names the line */
        debug_log(DEBUG_LOG_SKIN, "does not parse");
        skin_data_reset(wps_data);
        return false;
    }
#ifdef SIMULATOR
    /* players reject this skin, see SKIN_MAX_DEPTH: tell the theme author */
    if (skin_parse_max_depth() > SKIN_MAX_DEPTH)
    {
        const char *name = isfile ? strrchr(buf, '/') : NULL;
        name = name ? name + 1 : (isfile ? buf : "skin");
        DEBUGF("%s nests %d levels deep, players reject skins nested more"
               " than %d levels deep\n", name, skin_parse_max_depth(),
               SKIN_MAX_DEPTH);
        splashf(4*HZ, "%s nests %d levels deep: players allow %d and won't"
                " load it", name, skin_parse_max_depth(), SKIN_MAX_DEPTH);
    }
#endif

    /* This and the bitmap loaders' paths are static, off the main stack: a
     * theme loaded from Settings > Theme's file browser is its deepest
     * route. A nested load (a splash during skin_load_fonts()) comes after
     * each buffer's last use. */
    static char bmpdir[MAX_PATH];
    if (isfile)
    {
        /* get the bitmap dir */
        const char *dot = strrchr(buf, '.');
        strmemccpy(bmpdir, buf, dot - buf + 1);
    }
    else
    {
        snprintf(bmpdir, MAX_PATH, "%s", BACKDROP_DIR);
    }
    /* load the bitmaps that were found by the parsing */
    if (!load_skin_bitmaps(wps_data, bmpdir) ||
        !skin_load_fonts(wps_data))
    {
        skin_data_reset(wps_data);
        return false;
    }
    /* The skin wants album art, so the sizes playback buffers have just
     * changed -- have it rebuffer against the slots now claimed. */
    if (skin_albumart_first(skin_buffer, wps_data->albumart))
        playback_update_aa_dims();
    wps_data->buflib_handle = core_alloc(skin_buffer_usage());
    if (wps_data->buflib_handle > 0)
    {
        /* Pin the skin buffer so it never moves. list-skinned.c (listcfg) and
         * skin viewports cache raw pointers into this buffer; if background
         * buflib compaction (e.g. a tagcache commit or the album-art
         * thumbnail cache) relocated it, those pointers would dangle and
         * skinlist_draw() would take a data abort. */
        core_pin(wps_data->buflib_handle);
        wps_data->wps_loaded = true;
        memcpy(core_get_data(wps_data->buflib_handle), skin_buffer,
                skin_buffer_usage());
        stats->buflib_handles++;
        stats->browser_size = skin_buffer_usage();

        /* A blurring %Cl draws from a buffer of its own rather than from the
         * buffered art, so give it one -- now, at skin load, and not at the
         * track change that first needs it. A core_alloc from a screen
         * shrinks the audio buffer and forces a rebuffer; doing that on every
         * track would stutter playback. Backdrops allocate here for the same
         * reason.
         *
         * The bounding box is an upper bound: the art is fitted inside it
         * keeping its aspect, so square art in a full-screen box uses 240x240
         * of the 320x240 asked for. */
        char *live_buffer = get_skin_buffer(wps_data);
        struct skin_token_list *node =
                SKINOFFSETTOPTR(live_buffer, wps_data->albumart);

        while (node)
        {
            struct skin_albumart *live = skin_albumart_of(live_buffer, node);

            if (live && (live->filter.stages & IMG_CLASS_RESIZE))
            {
                size_t bytes = (size_t)live->width * live->height
                             * sizeof(fb_data);

                live->filter_handle = core_alloc(bytes);
                if (live->filter_handle <= 0)
                    DEBUGF("%%Cl: no room for a %zu byte filter buffer\n", bytes);
                else
                    stats->buflib_handles++;
            }
            /* A turned cover's picture, for the same reason */
            if (live && live->angle)
            {
                size_t bytes = tilt_buffer_size(live->width, live->box_height);

                live->tilt_handle = core_alloc(bytes);
                if (live->tilt_handle <= 0)
                    DEBUGF("%%Cl: no room for a %zu byte tilt buffer\n", bytes);
                else
                    stats->buflib_handles++;
            }
            node = SKINOFFSETTOPTR(live_buffer, node->next);
        }
    }
    else
    {
        debug_log(DEBUG_LOG_SKIN, "no room for a %lu byte copy: it draws "
                  "nothing", (unsigned long)skin_buffer_usage());
        /* No buflib copy, so the lists of images, fonts and album art slots
         * die with the parse buffer this function is about to let go of.
         * They are freed here, while skin_buffer still is that buffer, and
         * no offset into it is kept. The skin is inert: get_skin_buffer()
         * returns NULL without a handle and every renderer turns round on
         * that. */
        skin_data_free_buflib_allocs(wps_data);
        wps_data->tree = INVALID_OFFSET;
        wps_data->skinvars = INVALID_OFFSET;
    }

    skin_buffer = NULL;
    return true;
}

/* load_skin_data()'s own lines say why a load failed; this one says which
 * load it was, and what it came to */
bool skin_data_load(enum skinnable_screens skin, enum screen_type screen,
                    struct wps_data *wps_data,
                    const char *buf, bool isfile, struct skin_stats *stats)
{
    bool ok = load_skin_data(skin, screen, wps_data, buf, isfile, stats);

    if (debug_log_enabled(DEBUG_LOG_SKIN))
        debug_log(DEBUG_LOG_SKIN, "%s %s: %s, skin %lu bytes, images %lu",
                  skin == WPS ? "wps" : skin == FM_SCREEN ? "fms" : "sbs",
                  isfile ? buf : "built-in",
                  !ok ? "FAILED" : wps_data->wps_loaded ? "loaded" : "blank",
                  (unsigned long)stats->browser_size,
                  (unsigned long)stats->images_size);
    return ok;
}
