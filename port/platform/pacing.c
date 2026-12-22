/* The game's clock against real time (port/include/port/pacing.h). */
#include "port/pacing.h"

void port_pacing_start(PortPacing *pacing, double now) {
    pacing->start = now;
    pacing->steps = 0;
    pacing->dropped = 0.0;
}

double port_pacing_step(PortPacing *pacing, double now) {
    double due, late;

    pacing->steps++;
    due = pacing->start + (double)pacing->steps * PORT_STEP_SECONDS;
    late = now - due;
    if (late > PORT_CATCH_UP_STEPS * PORT_STEP_SECONDS) {
        pacing->start += late; /* this step is due now, and the next a step from now */
        pacing->dropped += late;
        return 0.0;
    }
    return late < 0.0 ? -late : 0.0;
}

double port_pacing_due(const PortPacing *pacing) {
    return pacing->start + (double)pacing->steps * PORT_STEP_SECONDS;
}
