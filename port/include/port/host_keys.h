/* The port's own keys (port/platform/host_keys.c) */
#ifndef PORT_HOST_KEYS_H
#define PORT_HOST_KEYS_H

/* Before the window opens */
void port_host_keys_start(void);
/* --keys TIME:KEY,...: 0 when it is not understood. KEY: one of the port's own actions (player_menu, game_save...),
   menu.INPUT (port_ui_input) or shot[=NAME] (port/include/port/shots.h) */
int port_host_keys_script(const char *text);
/* Each vblank, once the window's events were read */
void port_host_keys_vblank(void);
/* How many of the script's keys are still to come */
int port_host_keys_left(void);

#endif
