/* The VU0 macro-mode operations (port/include/port/vu0_macro.h) against values worked out by hand. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "port/vu0_macro.h"

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                                   \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void set(int reg, float x, float y, float z, float w) {
    float v[4] = {x, y, z, w};

    vu0_lqc2(reg, v, 0);
}

static int is(int reg, float x, float y, float z, float w) {
    float v[4];

    vu0_sqc2(reg, v, 0);
    return v[0] == x && v[1] == y && v[2] == z && v[3] == w;
}

static void test_arithmetic(void) {
    set(1, 1, 2, 3, 4);
    set(2, 10, 20, 30, 40);
    set(3, 0, 0, 0, 0);
    vu0_add(VU0_XYZW, 3, 1, 2);
    CHECK(is(3, 11, 22, 33, 44));
    vu0_sub(VU0_XYZ, 3, 2, 1); /* w stays */
    CHECK(is(3, 9, 18, 27, 44));
    vu0_mul(VU0_W, 3, 1, 2);
    CHECK(is(3, 9, 18, 27, 160));
    vu0_mul_f(VU0_XYZW, VU0_ACC, 1, 2.0f);
    vu0_madd_f(VU0_XYZW, 3, 2, vu0_lane(1, 1)); /* ACC + vf2 * 2 */
    CHECK(is(3, 22, 44, 66, 88));
    set(1, -1, 2, -3, 4);
    vu0_max_f(VU0_XYZW, 3, 1, 0.0f);
    CHECK(is(3, 0, 2, 0, 4));
    /* the source may be the destination */
    vu0_add_f(VU0_XYZW, 1, 1, 1.0f);
    CHECK(is(1, 0, 3, -2, 5));
}

static void test_cross(void) {
    set(1, 1, 0, 0, 5);
    set(2, 0, 1, 0, 6);
    set(3, 0, 0, 0, 7);
    vu0_opmula(1, 2);
    vu0_opmsub(3, 2, 1);
    CHECK(is(3, 0, 0, 1, 7));
}

static void test_divider(void) {
    set(1, 3, 0, 16, 2);
    vu0_div_q(1, 0, 1, 3);
    CHECK(ee_vu0.q == 1.5f);
    vu0_sqrt_q(1, 2);
    CHECK(ee_vu0.q == 4.0f);
    vu0_rsqrt_q(1, 3, 1, 2);
    CHECK(ee_vu0.q == 0.5f);
    /* no infinity on the VU: its largest number, which IEEE 754 reads as a NaN */
    vu0_div_q(1, 0, 1, 1);
    CHECK(vu_float_bits(ee_vu0.q) == 0x7FFFFFFFu);
}

static void test_fixed_point(void) {
    int32_t i[4];

    set(1, 1.99f, -1.99f, 1e20f, -1e20f);
    vu0_ftoi(2, 1, 0);
    memcpy(i, ee_vu0.vf[2], 16);
    CHECK(i[0] == 1 && i[1] == -1 && i[2] == INT32_MAX && i[3] == INT32_MIN);
    set(1, 1.5f, 0, -2, 0.0625f);
    vu0_ftoi(2, 1, 4);
    memcpy(i, ee_vu0.vf[2], 16);
    CHECK(i[0] == 24 && i[1] == 0 && i[2] == -32 && i[3] == 1);
    vu0_itof(3, 2, 4);
    CHECK(is(3, 1.5f, 0, -2, 0.0625f));
}

int main(void) {
    test_arithmetic();
    test_cross();
    test_divider();
    test_fixed_point();
    if (failures) {
        fprintf(stderr, "vu0_macro_test: %d failed\n", failures);
        return 1;
    }
    puts("vu0_macro_test: ok");
    return 0;
}
