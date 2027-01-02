/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * h2_btfile's extraction, for a program that links it in: build h2_btfile.c
 * with H2_BTFILE_LIB defined, which leaves out its main().
 ****************************************************************************/

#ifndef H2_BTFILE_H
#define H2_BTFILE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Writes the Bluetooth file found in flash (a dump from the bootloader's
 * Dump entire flash) into outdir, creating it, and passes each line of
 * progress to say. Returns the number of files written, 0 when the dump
 * has none, or -1 when it cannot be read. */
int h2_btfile_extract(const char *flash, const char *outdir,
                      void (*say)(const char *line, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif

#endif
