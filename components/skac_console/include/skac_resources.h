// SPDX-License-Identifier: GPL-3.0-only
// Nonsecret runtime resource diagnostics (ADR-040, resource plan S0).
#ifndef SKAC_RESOURCES_H
#define SKAC_RESOURCES_H
#include <stdbool.h>
#include <stddef.h>

// Registers the heap allocation-failure hook. Call once at startup.
void skac_resources_init(void);
// Records the calling task's stack high-water mark. Transient tasks call this
// immediately before vTaskDelete(NULL) so their headroom survives their exit.
void skac_resources_task_exit(void);
// Writes {"alloc_failures":..,"alloc_failures_local":..,"largest_failed_alloc":..,
// "last_failed_task":"..","stack_unused_min":{"task":bytes,..}} into out.
// Returns false when out is too small.
bool skac_resources_write_json(char *out, size_t size);
#endif
