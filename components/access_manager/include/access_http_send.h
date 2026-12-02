// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Called only by the optional HTTP worker. Returns the response status or -1.
int access_http_send(const char *url, const char *method, const char *headers,
                     const char *body, unsigned timeout_ms);
