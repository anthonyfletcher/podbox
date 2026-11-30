/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Where each list was left, so it can open there again. The menus and the
 * database browser store a list's position as they leave it, whether
 * Remember List Positions is on or not, and recall it when they open the list
 * afresh; only the recall asks the setting, so turning it on finds the
 * positions already there. A fixed table in RAM, lost at power-off: when it
 * is full the list left longest ago gives way.
 ****************************************************************************/
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "settings/settings.h"
#include "list_memory.h"

#define LIST_MEMORY_SLOTS 32

static struct {
    const void *key;            /* NULL when free */
    uint32_t sub;
    int item;
    long id;
    unsigned age;               /* when last stored: larger is newer */
} slots[LIST_MEMORY_SLOTS];
static unsigned stamp;

void list_memory_store(const void *key, uint32_t sub, int item, long id)
{
    int i, oldest = 0;

    for (i = 0; i < LIST_MEMORY_SLOTS; i++)
    {
        if (slots[i].key == key && slots[i].sub == sub)
            break;
        if (slots[i].age < slots[oldest].age)
            oldest = i;
    }
    if (i == LIST_MEMORY_SLOTS)
        i = oldest;
    slots[i].key = key;
    slots[i].sub = sub;
    slots[i].item = item;
    slots[i].id = id;
    slots[i].age = ++stamp;
}

bool list_memory_recall(const void *key, uint32_t sub, int *item, long *id)
{
    if (!global_settings.remember_list_positions || !key)
        return false;
    for (int i = 0; i < LIST_MEMORY_SLOTS; i++)
        if (slots[i].key == key && slots[i].sub == sub)
        {
            *item = slots[i].item;
            *id = slots[i].id;
            return true;
        }
    return false;
}
