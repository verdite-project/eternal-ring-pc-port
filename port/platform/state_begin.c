/* The start of the program's image of the game's data (port/platform/savestate.c), as Holyland's and Citadel's. The
   build links this object, then the game's, the SDK's built from the decomp and the game's data (port/data), then
   port/platform/state_end.c. The linker lays each object's data and its zeroed data out in that order, so all that
   those objects keep in globals and statics lies between these markers and the end's. */
char port_state_data_begin[16] __attribute__((aligned(16))) = {1};
char port_state_bss_begin[16] __attribute__((aligned(16)));
