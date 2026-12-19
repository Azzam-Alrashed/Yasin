#ifndef YASIN_NET_INTERNAL_H
#define YASIN_NET_INTERNAL_H
#include "yasin_net.h"
void yn_fail(yn_error *err, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
