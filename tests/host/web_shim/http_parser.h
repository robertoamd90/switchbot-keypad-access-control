// SPDX-License-Identifier: GPL-3.0-only
// Only the valid loopback URLs used by the transport fixture.
#pragma once
#include <stddef.h>
enum { UF_HOST, UF_USERINFO };
struct http_parser_url { unsigned field_set; };
static inline void http_parser_url_init(struct http_parser_url *url) { url->field_set=0; }
static inline int http_parser_parse_url(const char *s,size_t n,int connect,struct http_parser_url *url)
{ (void)s;(void)n;(void)connect;url->field_set=1u<<UF_HOST;return 0; }
