/* ds4 MinGW shim: <net/if.h> — minimal, interface enumeration unsupported. */
#ifndef DS4_FAKE_NET_IF_H
#define DS4_FAKE_NET_IF_H
#include <ds4_compat.h>
#ifndef IFNAMSIZ
#define IFNAMSIZ 16
#endif
static inline unsigned int if_nametoindex(const char *ifname) { (void)ifname; return 0; }
#endif
