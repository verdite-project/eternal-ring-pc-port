/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The play actions' pure part (port/include/port/play_controls.h): the presets' names, a stick's amount and the
   actions' amounts. No state. */
#include <string.h>

#include "port/play_controls.h"

static const struct {
    const char *id;
    const char *label;
} presets[PLAY_PRESET_COUNT] = {
    [PLAY_PRESET_TWIN_STICK] = {"twin_stick", "Twin-stick"},
    [PLAY_PRESET_TYPE_A] = {"original_a", "Original A"},
    [PLAY_PRESET_TYPE_B] = {"original_b", "Original B"},
    [PLAY_PRESET_TYPE_C] = {"original_c", "Original C"},
    [PLAY_PRESET_TYPE_D] = {"original_d", "Original D"},
};

const char *play_preset_id(int preset) {
    return preset >= 0 && preset < PLAY_PRESET_COUNT ? presets[preset].id : "";
}

const char *play_preset_label(int preset) {
    return preset >= 0 && preset < PLAY_PRESET_COUNT ? presets[preset].label : "";
}

int play_preset_from_id(const char *id) {
    for (int preset = 0; preset < PLAY_PRESET_COUNT; preset++) {
        if (strcmp(id, presets[preset].id) == 0) {
            return preset;
        }
    }
    return -1;
}

float play_stick_amount(int value, int toward_high) {
    int pushed = toward_high ? value : -value;
    float amount;

    if (pushed <= PLAY_STICK_DEAD_ZONE) {
        return 0.0f;
    }
    amount = (float)(pushed - PLAY_STICK_DEAD_ZONE) / (float)(32767 - PLAY_STICK_DEAD_ZONE);
    return amount > 1.0f ? 1.0f : amount; /* (-32768) */
}

void play_action_amounts(const PortControls *controls, PlayBindingAmount amount_of, const void *devices,
                         float out[PLAY_ACTION_COUNT]) {
    for (int i = 0; i < PLAY_ACTION_COUNT; i++) {
        int action = PORT_ACTION_PLAY_FIRST + i;
        int turns = action >= ACTION_TURN_LEFT && action <= ACTION_LOOK_DOWN;
        float most = 0.0f;

        for (int slot = 0; slot < BINDING_SLOTS; slot++) {
            int binding = controls->bindings[PORT_ACTION_PLAY_FIRST + i][slot];
            float amount = binding != BINDING_NONE ? amount_of(binding, devices) : 0.0f;

            if (turns && BINDING_KIND(binding) == BINDING_STICK) {
                amount *= (float)controls->stick_turn_speed / 100.0f;
            }

            most = amount > most ? amount : most;
        }
        out[i] = most;
    }
}
