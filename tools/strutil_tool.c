/* strutil.c for the desktop tools. The metadata readers, linked whole here
 * where the player takes them from an archive, carry the same
 * string_option(), so this copy is renamed out of the way: every caller
 * gets the readers' one, which does the same. */
#define string_option strutil_string_option
#include "system/strutil.c"
