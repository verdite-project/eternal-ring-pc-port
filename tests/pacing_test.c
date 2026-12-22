/* port/platform/pacing.c with a simulated clock: screens of 59.94 to 240 Hz whose present holds the game up until the
   next refresh (the worst a window can do), uneven work, and stalls. */
#include <math.h>
#include <stdio.h>

#include "port/pacing.h"

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

/* the most steps begun within any half second, which tells a visible speed-up */
#define HISTORY 64
typedef struct {
    double at[HISTORY];
    unsigned long long count;
    int most;
} Recent;

static void recent_add(Recent *r, double now) {
    int inside = 1;

    for (unsigned long long k = 1; k < HISTORY && k <= r->count; k++) {
        inside += now - r->at[(r->count - k) % HISTORY] < 0.5;
    }
    r->at[r->count++ % HISTORY] = now;
    r->most = inside > r->most ? inside : r->most;
}

/* minutes of play on a screen of hz (0: present never waits); a stall of stall_s once, after 10 seconds */
static void run(double hz, double stall_s) {
    const double length = 120.0, start = 1000.0;
    double now = start, stalled = 0.0;
    PortPacing pacing;
    Recent recent = {{0}, 0, 0};
    unsigned long long steps = 0;
    double expected;

    port_pacing_start(&pacing, now);
    while (now - start < length) {
        now += port_pacing_step(&pacing, now);
        recent_add(&recent, now);
        steps++;
        now += 0.002 + 0.001 * (double)(steps % 9); /* the step's work: 2 to 10 ms */
        if (stall_s > 0.0 && stalled == 0.0 && now - start > 10.0) {
            now += stalled = stall_s;
        }
        if (hz > 0.0) {
            now = start + ceil((now - start) * hz) / hz;
        }
    }
    expected = (now - start - pacing.dropped) * PORT_STEPS_PER_SECOND;
    printf("%6.2f Hz, stall %.2f s: %llu steps in %.2f s, %.3f s dropped, at most %d in half a second\n", hz, stall_s,
           steps, now - start, pacing.dropped, recent.most);
    /* solid: the steps are real time's, less what a stall dropped */
    CHECK(fabs((double)steps - expected) <= PORT_CATCH_UP_STEPS + 1);
    /* a stall within the limit is caught up whole; a longer one is dropped, but for the step it was in */
    if (stall_s <= 0.04) {
        CHECK(pacing.dropped == 0.0);
    } else {
        CHECK(pacing.dropped > stall_s - 2 * PORT_STEP_SECONDS && pacing.dropped < stall_s + PORT_STEP_SECONDS);
    }
    /* never visibly fast: half a second is 30 steps, and the few caught up */
    CHECK(recent.most <= 31 + PORT_CATCH_UP_STEPS);
}

/* Game Speed: at 1 the due times are to the bit those of a clock that knows of no speed; a change goes on from the last
   step, without a jump, and twice as fast is twice as many steps */
static void speeds(void) {
    PortPacing plain, with;
    double now = 1000.0, began, last = 0.0;
    int steps = 0;

    port_pacing_start(&plain, now);
    port_pacing_start(&with, now);
    for (int i = 0; i < 100000; i++) {
        port_pacing_speed(&with, 1.0);
        now += port_pacing_step(&plain, now);
        (void)port_pacing_step(&with, now);
        CHECK(port_pacing_due(&plain) == port_pacing_due(&with));
    }
    CHECK(fabs(port_pacing_due(&with) - (1000.0 + 100000 * 1001.0 / 60000.0)) < 1e-6);
    for (int percent = 125; percent <= 200; percent += 25) {
        began = last = port_pacing_due(&with);
        for (steps = 0; steps < 6000; steps++) {
            port_pacing_speed(&with, percent / 100.0);
            now += port_pacing_step(&with, now);
            CHECK(fabs(port_pacing_due(&with) - last - PORT_STEP_SECONDS * 100.0 / percent) < 1e-9);
            last = port_pacing_due(&with);
        }
        CHECK(fabs(last - began - 6000 * PORT_STEP_SECONDS * 100.0 / percent) < 1e-6 && with.dropped == 0.0);
    }
    port_pacing_speed(&with, 1.0);
    CHECK(with.step == PORT_STEP_SECONDS && port_pacing_due(&with) == last);
}

int main(void) {
    static const double screens[] = {0.0, 60000.0 / 1001.0, 60.0, 120.0, 144.0, 240.0};
    static const double stalls[] = {0.0, 0.03, 0.5, 30.0};

    for (size_t s = 0; s < sizeof(screens) / sizeof(screens[0]); s++) {
        for (size_t k = 0; k < sizeof(stalls) / sizeof(stalls[0]); k++) {
            run(screens[s], stalls[k]);
        }
    }
    speeds();
    if (failures > 0) {
        fprintf(stderr, "pacing: %d check(s) failed\n", failures);
        return 1;
    }
    printf("pacing: all passed\n");
    return 0;
}
