/******************************************************************************
 *
 *  Copyright (C) 2014 Google, Inc.
 *  Modified for Rockbox: see lib/bluedroid/README
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at:
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 ******************************************************************************/

#ifndef _ALLOCATOR_H_
#define _ALLOCATOR_H_

#include <stddef.h>
#include <stdlib.h>
#include "bt_common.h"

char *osi_strdup(const char *str);

void *osi_malloc_func(size_t size);
void *osi_calloc_func(size_t size);
void osi_free_func(void *ptr);

#define osi_malloc_base(size)             osi_malloc_func((size))
#define osi_calloc_base(size)             osi_calloc_func((size))

// Memory alloc function with print and assertion when fails
#define osi_malloc(size)                  osi_malloc_func((size))
#define osi_calloc(size)                  osi_calloc_func((size))
#define osi_free(p)                       osi_free_func((p))

#define FREE_AND_RESET(a)   \
do {                        \
    if (a) {                \
        osi_free(a);        \
        a = NULL;           \
    }                       \
}while (0)


#endif /* _ALLOCATOR_H_ */
