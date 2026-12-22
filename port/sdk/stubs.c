/* Stand-ins for the SDK's resets of units the PC has no state for. VU0's macros are C (port/include/port/vu0_macro.h)
   and the game runs no VU0 or VIF0 programs. */
#include "port/platform.h"
#include "sdk/libdev.h"

void sceDevVif0Reset(void) {
}

void sceDevVu0Reset(void) {
}

void sceDevVif1Reset(void) {
    port_vif1_reset();
}

void sceDevVu1Reset(void) {
    port_vu1_reset();
}
