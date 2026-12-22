/* "Eternal Ring stopped unexpectedly" (port/ui/stopped_page.cpp): a window of its own with the reason, the log's end and
   what to do now. After Holyland's launcher's page. */
#ifndef PORT_STOPPED_PAGE_H
#define PORT_STOPPED_PAGE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_STOPPED_CLOSED, PORT_STOPPED_AGAIN } PortStopped;

/* why: a few words ("exception 0xC0000005 in ..."); folder: the data folder, where the log is. Returns when the player has
   chosen. */
PortStopped port_stopped_page(const char *why, const char *folder);

#ifdef __cplusplus
}
#endif

#endif
