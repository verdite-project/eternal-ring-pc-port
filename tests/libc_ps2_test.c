/* port/sdk/libc_ps2.c: the library's sines with the game's own rounding, toward zero */
#include <math.h>
#include <stdio.h>

#include "port/libc_ps2.h"
#include "port/platform.h"

int main(void) {
    volatile float quarter = 1.5707964f; /* the game's HALF_PI */
    int failures = 0;

#if defined(__x86_64__) || defined(__i386__)
    uint32_t saved = __builtin_ia32_stmxcsr();
    uint32_t mode;

    __builtin_ia32_ldmxcsr(PORT_MXCSR_EE);
#endif
    /* a quarter turn in any number of steps ends at 1, as the game's attacks that end there need */
    for (int steps = 1; steps <= 3600; steps++) {
        volatile float angle = ((float)steps * quarter) / (float)steps;

        if (ps2_sinf(angle) != 1.0f || ps2_sinf(-angle) != -1.0f) {
            failures++;
        }
        if (ps2_cosf(angle * 0.0001f * 0.0001f) != 1.0f) {
            failures++;
        }
    }
    if (fabsf(ps2_atan2f(1.0f, 0.0f) - quarter) > 1e-6f || fabsf(ps2_acosf(0.0f) - quarter) > 1e-6f ||
            fabsf(ps2_asinf(1.0f) - quarter) > 1e-6f) {
        failures++;
    }
#if defined(__x86_64__) || defined(__i386__)
    mode = __builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr(saved);
    if ((mode & ~PORT_MXCSR_FLAGS) != PORT_MXCSR_EE) {
        failures++;
    }
#endif
    printf("%d failures\n", failures);
    return failures != 0;
}
