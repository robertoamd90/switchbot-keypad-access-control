// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_INTERNAL 0
#ifdef SKAC_HTTP_HOST_TEST
size_t heap_caps_get_free_size(unsigned caps);
size_t heap_caps_get_largest_free_block(unsigned caps);
#else
static inline size_t heap_caps_get_free_size(unsigned caps){(void)caps;return 0;}
static inline size_t heap_caps_get_largest_free_block(unsigned caps){(void)caps;return 0;}
static inline size_t heap_caps_get_minimum_free_size(unsigned caps){(void)caps;return 0;}
#endif
