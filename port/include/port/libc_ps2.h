/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The PS2 C runtime's functions the port provides (port/sdk/libc_ps2.c). */
#ifndef PORT_LIBC_PS2_H
#define PORT_LIBC_PS2_H

void ps2_srand(int seed);
int ps2_rand(void);
/* newlib's mktime on the SDK's 9-int struct tm: normalises it, returns seconds since 1970 */
int ps2_mktime(int *fields);
/* The library's sums to the nearest float, also where the game's own round toward zero: a sine whose peak is 1 */
float ps2_acosf(float x);
float ps2_asinf(float x);
float ps2_atan2f(float y, float x);
float ps2_cosf(float x);
float ps2_sinf(float x);

#endif
