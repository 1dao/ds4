/* ds4 shim: <unistd.h>. MSVC has no unistd.h; the POSIX fd functions live in
 * <io.h>/<process.h>/<direct.h> (non-underscore aliases enabled by the build's
 * _CRT_NONSTDC_NO_WARNINGS). */
#ifndef DS4_FAKE_UNISTD_H
#define DS4_FAKE_UNISTD_H
#include <ds4_compat.h>
#include <io.h>
#include <process.h>
#include <direct.h>

#ifndef STDIN_FILENO
#define STDIN_FILENO  0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif
#ifndef F_OK
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#endif

#if defined(_MSC_VER)
#ifndef ftruncate
#define ftruncate(fd, len) _chsize_s((fd), (len))
#endif
#endif
#endif
