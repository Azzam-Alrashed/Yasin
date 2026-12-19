#ifndef YASIN_NET_INTERNAL_H
#define YASIN_NET_INTERNAL_H
#include "yasin_net.h"
void yn_fail(yn_error *err, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* مثل yn_route، لكن الموجِّه يحرر السياق بـfree. */
int yn_route_owned(yn_router *r, const char *method, const char *path, yn_handler h, void *ctx, yn_error *err);
#endif
