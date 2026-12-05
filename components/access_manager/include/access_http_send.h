// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>

// One TLS session at a time: each costs about 20 KiB of heap, and HTTPS actions
// and cloud setup calls would otherwise overlap during association.
void access_tls_gate_init(void);
bool access_tls_acquire(unsigned wait_ms);
void access_tls_release(void);
// Resource plan S1b: configuration writes are refused (retryable) while a TLS
// session holds the gate, so HTTPS actions keep priority for heap.
bool access_tls_busy(void);

// Called only by the optional HTTP worker. Returns the response status or -1.
int access_http_send(const char *url, const char *method, char *headers,
                     const char *body, unsigned timeout_ms);
