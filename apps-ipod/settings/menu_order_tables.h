/***************************************************************************
 * The m6 order tables: one descriptor per menu, and the arrays the
 * firmware, the cfg settings and the host harness walk.
 *
 * Pure data: including this header pulls in no firmware symbol.
 ****************************************************************************/

#ifndef MENU_ORDER_TABLES_H
#define MENU_ORDER_TABLES_H

#include "menu_order.h"

extern const struct menu_order *const menu_order_tables_settings[];
extern const unsigned menu_order_tables_settings_count;
extern const struct menu_order *const menu_order_tables_context[];
extern const unsigned menu_order_tables_context_count;

/* The descriptors, named by the settings and the binders. */
extern struct menu_order menu_order_settings_album_covers_filter_menu;
extern struct menu_order menu_order_settings_album_covers_menu;
extern struct menu_order menu_order_settings_album_covers_sort_menu;
extern struct menu_order menu_order_settings_art_cache_menu;
extern struct menu_order menu_order_settings_carousel_appearance_link;
extern struct menu_order menu_order_settings_carousel_appearance_menu;
extern struct menu_order menu_order_settings_backlight_menu;
extern struct menu_order menu_order_settings_peak_meter_menu;
extern struct menu_order menu_order_settings_scroll_settings_menu;
extern struct menu_order menu_order_settings_sel_backlight;
extern struct menu_order menu_order_settings_equalizer_menu;
extern struct menu_order menu_order_settings_accessories_menu;
extern struct menu_order menu_order_settings_album_sort_menu;
extern struct menu_order menu_order_settings_autoresume_menu;
extern struct menu_order menu_order_settings_car_adapter_mode_menu;
extern struct menu_order menu_order_settings_debug_logs_menu;
extern struct menu_order menu_order_settings_extra_rows_menu;
extern struct menu_order menu_order_settings_file_menu;
extern struct menu_order menu_order_settings_file_sort_menu;
extern struct menu_order menu_order_settings_keyclick_menu;
extern struct menu_order menu_order_settings_language_menu;
extern struct menu_order menu_order_settings_library_menu;
extern struct menu_order menu_order_settings_limits_menu;
extern struct menu_order menu_order_settings_liner_notes_menu;
extern struct menu_order menu_order_settings_maintenance_menu;
extern struct menu_order menu_order_settings_music_menu;
extern struct menu_order menu_order_settings_music_sort_menu;
extern struct menu_order menu_order_settings_playlist_engine_menu;
extern struct menu_order menu_order_settings_power_menu;
extern struct menu_order menu_order_settings_search_menu;
extern struct menu_order menu_order_settings_sleep_timer_menu;
extern struct menu_order menu_order_settings_startup_shutdown_menu;
extern struct menu_order menu_order_settings_storage_menu;
extern struct menu_order menu_order_settings_system_menu;
extern struct menu_order menu_order_settings_tagcache_menu;
extern struct menu_order menu_order_settings_tv_out_menu;
extern struct menu_order menu_order_settings_usb_dac_menu;
extern struct menu_order menu_order_settings_usb_menu;
extern struct menu_order menu_order_settings_viewers_menu;
extern struct menu_order menu_order_settings_voice_settings_menu;
extern struct menu_order menu_order_settings_wps_appearance_link;
extern struct menu_order menu_order_settings_wps_appearance_menu;
extern struct menu_order menu_order_settings_wps_settings;
extern struct menu_order menu_order_settings_lyric_viewer_menu;
extern struct menu_order menu_order_settings_manage_settings;
extern struct menu_order menu_order_settings_crossfade_settings_menu;
extern struct menu_order menu_order_settings_ff_rewind_settings_menu;
extern struct menu_order menu_order_settings_playback_settings;
extern struct menu_order menu_order_settings_replaygain_settings_menu;
extern struct menu_order menu_order_settings_unplug_menu;
extern struct menu_order menu_order_settings_currentplaylist_settings_menu;
extern struct menu_order menu_order_settings_playlist_options;
extern struct menu_order menu_order_settings_playlist_settings;
extern struct menu_order menu_order_settings_viewer_settings_menu;
extern struct menu_order menu_order_settings_lib_menu;
extern struct menu_order menu_order_settings_compressor_menu;
extern struct menu_order menu_order_settings_crossfeed_menu;
extern struct menu_order menu_order_settings_dock_sound_menu;
extern struct menu_order menu_order_settings_edit_dock_menu;
extern struct menu_order menu_order_settings_edit_usb_dac_menu;
extern struct menu_order menu_order_settings_effects_menu;
extern struct menu_order menu_order_settings_output_quality_menu;
extern struct menu_order menu_order_settings_outputs_menu;
extern struct menu_order menu_order_settings_room_menu;
extern struct menu_order menu_order_settings_sound_settings;
extern struct menu_order menu_order_settings_spatial_menu;
extern struct menu_order menu_order_settings_surround_menu;
extern struct menu_order menu_order_settings_usb_dac_sound_menu;
extern struct menu_order menu_order_settings_spun_menu;
extern struct menu_order menu_order_settings_text_viewer_menu;
extern struct menu_order menu_order_settings_activity_indicators_menu;
extern struct menu_order menu_order_settings_appearance_menu;
extern struct menu_order menu_order_settings_art_rows_menu;
extern struct menu_order menu_order_settings_colours_menu;
extern struct menu_order menu_order_settings_context_menus_menu;
extern struct menu_order menu_order_settings_edit_context_menus_menu;
extern struct menu_order menu_order_settings_dialog_settings;
extern struct menu_order menu_order_settings_elements_menu;
extern struct menu_order menu_order_settings_lss_settings;
extern struct menu_order menu_order_settings_menus_menu;
extern struct menu_order menu_order_settings_music_appearance_menu;
extern struct menu_order menu_order_settings_scrollbar_menu;
extern struct menu_order menu_order_settings_skins_menu;
extern struct menu_order menu_order_settings_time_menu;
extern struct menu_order menu_order_context_wps_playlist_menu;
extern struct menu_order menu_order_context_queue_menu;
extern struct menu_order menu_order_context_browser_playlist_menu;
extern struct menu_order menu_order_context_cat_playlist_menu;
extern struct menu_order menu_order_context_book_cat_menu;
extern struct menu_order menu_order_context_set_as_dir_menu;
extern struct menu_order menu_order_context_more_menu;
extern struct menu_order menu_order_context_manage_menu;
extern struct menu_order menu_order_context_wps_more_menu;
extern struct menu_order menu_order_context_browser_context_menu;
extern struct menu_order menu_order_context_now_playing_rows;
extern struct menu_order menu_order_context_track_rows;
extern struct menu_order menu_order_context_album_rows;
extern struct menu_order menu_order_context_artist_rows;
extern struct menu_order menu_order_context_folder_rows;
extern struct menu_order menu_order_context_audiobook_rows;
extern struct menu_order menu_order_context_podcast_rows;
extern struct menu_order menu_order_context_book_rows;

/* Bind every descriptor to its menu's live row array and apply its saved
 * order: main_menu.c binds the Settings menus, context_menu.c the context
 * ones. Idempotent; called before a menu is shown or its line loaded. */
void menu_order_bind_menus(void);
void menu_order_bind_settings_menus(void);
void menu_order_bind_context_menus(void);

#endif /* MENU_ORDER_TABLES_H */
