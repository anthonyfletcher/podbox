/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Boundary shim. The X1000's debug-x1000.c includes "list.h" by bare name.
 * This keeps that name resolvable from the include path no matter where
 * the real header lives inside apps/ -- currently widgets/list.h -- so
 * apps/ can be reorganised without editing files outside it. Update the
 * path below when the real header moves.
 ****************************************************************************/
#include "../widgets/list.h"
