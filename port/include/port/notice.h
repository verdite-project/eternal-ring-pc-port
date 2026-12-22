/* Notices: a short line for the player ("Quick saved to slot 1"), on the screen for a few seconds and in the log. One
   at a time: a new one takes the place of the last. The menu's drawing shows it; without it, it is only logged. */
#ifndef PORT_NOTICE_H
#define PORT_NOTICE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Shows a line, for the usual time. The game's thread. */
void port_notice(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* The same for so many seconds: a line that asks for something */
void port_notice_for(double seconds, const char *format, ...) __attribute__((format(printf, 2, 3)));
/* The line on the screen at the host's time `now` in seconds and how long it has been there, or NULL */
const char *port_notice_now(double now, double *age);
/* How long a line stays */
#define PORT_NOTICE_SECONDS 2.5

#ifdef __cplusplus
}
#endif

#endif
