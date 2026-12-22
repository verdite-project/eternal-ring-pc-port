/* Whether a file is the disc this port plays: Eternal Ring for North America, SLUS-20015, as an ISO image or a CHD. By
   what the disc says it boots, not by the file's name. */
#ifndef PORT_DISC_CHECK_H
#define PORT_DISC_CHECK_H

#ifdef __cplusplus
extern "C" {
#endif

/* NULL when it is; else why not, a sentence for the player (good until the next call). */
const char *port_disc_check(const char *path);

#ifdef __cplusplus
}
#endif

#endif
