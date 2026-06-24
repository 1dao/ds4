/* ds4 shim: <sys/time.h>. struct timeval comes from winsock2; gettimeofday and
 * struct timezone are provided by ds4_compat.h. */
#ifndef DS4_FAKE_SYS_TIME_H
#define DS4_FAKE_SYS_TIME_H
#include <ds4_compat.h>
#endif
