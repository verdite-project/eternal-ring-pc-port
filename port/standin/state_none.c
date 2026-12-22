/* For programs without the game (the tests and tools): the markers of port/platform/state_begin.c and state_end.c, with
   nothing between them. eternal-ring links those two, so the linker does not take this one from er_port. */
char port_state_data_begin[16] = {1}, port_state_data_end[16] = {1};
char port_state_bss_begin[16], port_state_bss_end[16];
