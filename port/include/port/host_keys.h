/* The port's own keys (port/platform/host_keys.c) */
#ifndef PORT_HOST_KEYS_H
#define PORT_HOST_KEYS_H

/* Before the window opens */
void port_host_keys_start(void);
/* --keys VBLANK:KEY,...: 0 when it is not understood */
int port_host_keys_script(const char *text);
/* Each vblank, once the window's events were read */
void port_host_keys_vblank(void);

#endif
