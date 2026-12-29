/* Forced into every source of a Windows tool with -include. mingw-w64's
 * <time.h> defines mktime inline, so each caller would take the C library's
 * local-time conversion and never reach the one in the tool's stubs.c; this
 * renames every call, and that definition, to tool_mktime. */
#include <time.h>

#define mktime tool_mktime
time_t tool_mktime(struct tm *tm);
