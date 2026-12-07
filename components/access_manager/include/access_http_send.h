// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>

// One TLS session at a time: each costs about 20 KiB of heap, and HTTPS actions
// and cloud setup calls would otherwise overlap during association.
void access_tls_gate_init(void);
bool access_tls_acquire(unsigned wait_ms);
void access_tls_release(void);
// Resource plan S1b/S2b: the gate also serializes heap-heavy web reads with TLS.
// Configuration writes are refused (retryable) while a TLS session holds it;
// heavy reads try-acquire it for their duration. HTTPS actions keep priority.
bool access_tls_busy(void);

// Called only by the optional HTTP worker, which must hold the TLS gate for an
// https:// URL (acquired before its final validity recheck). Returns the status or -1.
int access_http_send(const char *url, const char *method, char *headers,
                     const char *body, unsigned timeout_ms);
