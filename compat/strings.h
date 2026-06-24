/* ds4 shim: <strings.h>. MSVC has no strings.h; map to <string.h> + _stricmp.
 * On GCC/MinGW defer to the real header via include_next. */
#ifndef DS4_FAKE_STRINGS_H
#define DS4_FAKE_STRINGS_H
#if defined(_MSC_VER)
#include <string.h>
#ifndef strcasecmp
#define strcasecmp  _stricmp
#endif
#ifndef strncasecmp
#define strncasecmp _strnicmp
#endif
#else
#include_next <strings.h>
#endif
#endif
