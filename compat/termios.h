/* ds4 MinGW shim: <termios.h>. On Windows ds4 uses linenoise's cooked NoTTY
 * path, so these cooked-mode stubs exist only to compile the unused raw-mode
 * code; tcgetattr/tcsetattr are no-ops. */
#ifndef DS4_FAKE_TERMIOS_H
#define DS4_FAKE_TERMIOS_H
#include <ds4_compat.h>
#include <string.h>

#define NCCS 32
struct termios {
    unsigned int  c_iflag, c_oflag, c_cflag, c_lflag;
    unsigned char c_cc[NCCS];
};
/* input/output/control/local flags — values are irrelevant (code never runs) */
#define BRKINT 0
#define ICRNL  0
#define INPCK  0
#define ISTRIP 0
#define IXON   0
#define OPOST  0
#define CS8    0
#define ECHO   0
#define ICANON 0
#define IEXTEN 0
#define ISIG   0
/* c_cc subscripts */
#define VMIN  6
#define VTIME 5
/* tcsetattr actions */
#define TCSANOW   0
#define TCSADRAIN 1
#define TCSAFLUSH 2

static inline int tcgetattr(int fd, struct termios *t) {
    (void)fd;
    if (t) memset(t, 0, sizeof(*t));
    return 0;
}
static inline int tcsetattr(int fd, int actions, const struct termios *t) {
    (void)fd; (void)actions; (void)t;
    return 0;
}
#endif
