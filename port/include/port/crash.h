/* A crash (port/platform/crash.c): where it was, on stderr and so in the log, and in a run a person plays the page "Eternal
   Ring stopped" (port/include/port/stopped_page.h), as Holyland's launcher shows it. The page is this program started
   again, with the same command line, so whatever broke here is not in it, and "Start Again" is to go on from there. */
#ifndef PORT_CRASH_H
#define PORT_CRASH_H

#ifdef __cplusplus
extern "C" {
#endif

/* First of all in main. The words with which a run that crashed started this one to show its page; NULL: a run like any
   other. */
const char *port_crash_start(char **argv);
/* From here on a crash shows the page */
void port_crash_page_on(void);
/* Starts the page by hand, for an end that is no crash (PORT_FATAL): 1, or 0 when there is none */
int port_crash_page(const char *why);
/* What the program knows of its end that comes now: the page and the log say it in place of the bare signal */
void port_crash_words(const char *text);
/* A C++ exception that nobody takes is a crash (port/platform/crash_exception.cpp); port_crash_start calls it */
void port_crash_exceptions(void);
/* POSIX: the signal is a crash from here on, whoever had it */
void port_crash_signal(int number);

#ifdef __cplusplus
}
#endif

#endif
