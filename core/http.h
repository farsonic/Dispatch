/*
 * http.h - the one HTTP request Dispatch makes, and only when the user asks: an HTTPS GET of a
 * small document (account setup's autoconfig file). TLS always, certificates checked; nothing
 * but the host and path is sent (no cookies, no address, no credentials); the answer is capped
 * (DN_HTTP_MAX) and read as hostile. Stepped like the mail protocols.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_HTTP_H
#define DN_HTTP_H

#include "net.h"

#define DN_HTTP_MAX (256 * 1024)

typedef struct DnHttp DnHttp;

/* GET https://host/path (port 443 unless o says; o NULL: certificates checked) */
int  dn_https_get(DnNet *net, const char *host, const char *path, const DnNetOpts *o, DnHttp **out);
int  dn_http_step(DnHttp *h, int timeout_ms);              /* DN_EAGAIN, DN_OK (answer read), or an error */
int  dn_http_status(const DnHttp *h);                      /* 200 ... */
const DnBuf *dn_http_body(const DnHttp *h);
const char *dn_http_error(const DnHttp *h);
void dn_http_free(DnHttp *h);

/* a whole answer (status line, header, body by Content-Length, chunks or to the end):
   DN_OK, DN_EAGAIN (more must come), DN_EFORMAT, DN_ELIMIT */
int  dn_http_parse(const char *raw, size_t n, int closed, int *status, DnBuf *body);

#endif
