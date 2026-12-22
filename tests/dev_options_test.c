/* port/dev/dev_options.c: the words of --start-stage, --give and --do */
#include <stdio.h>
#include <string.h>

#include "port/dev_options.h"

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static const DevAction *last(void) {
    return &dev_options.actions[dev_options.action_count - 1];
}

int main(void) {
    CHECK(dev_options.start.stage == -1 && !dev_options.active);
    CHECK(!dev_option_start_stage("") && !dev_option_start_stage("x") && !dev_option_start_stage("-1"));
    CHECK(!dev_option_start_stage("3:") || dev_options.start.entrance == 0);
    CHECK(!dev_option_start_stage("3:1,2") && !dev_option_start_stage("3:1,2,3,4,5,6"));
    CHECK(dev_option_start_stage("12") && dev_options.start.stage == 12 && !dev_options.start.has_place);
    CHECK(dev_option_start_stage("12:3") && dev_options.start.entrance == 3 && dev_options.active);
    CHECK(dev_option_start_stage("7:-10,20.5,30,1.5") && dev_options.start.has_place);
    CHECK(dev_options.start.place[0] == -10.0f && dev_options.start.place[1] == 20.5f &&
          dev_options.start.turn[1] == 1.5f && dev_options.start.turn[0] == 0.0f);

    CHECK(dev_option_give("all") && dev_options.give_all && dev_options.action_count == 0);
    CHECK(dev_option_give("305:4") && last()->verb == DEV_GIVE && last()->number == 305 && last()->count == 4);
    CHECK(last()->after_start && last()->when == 0);
    CHECK(!dev_option_give("some") && !dev_option_give("3:x"));

    CHECK(dev_option_do("+60:cast:12") && last()->verb == DEV_CAST && last()->number == 12 && last()->when == 60 &&
          last()->after_start);
    CHECK(dev_option_do("+5:gain:5000") && last()->verb == DEV_GAIN && last()->number == 5000);
    CHECK(!dev_option_do("+5:gain"));
    CHECK(dev_option_do("900:kill") && last()->number == -1 && !last()->after_start);
    CHECK(dev_option_do("900:kill:4") && last()->number == 4);
    CHECK(dev_option_do("900:enemycast") && last()->number == -1);
    CHECK(dev_option_do("900:enemycast:4:170") && last()->number == 4 && last()->count == 170);
    CHECK(!dev_option_do("900:enemycast:4") && !dev_option_do("900:enemycast:4:-1"));
    CHECK(dev_option_do("+1:touch:item:7") && last()->kind == DEV_ITEM && last()->number == 7);
    CHECK(dev_option_do("+1:near:model:0") && last()->kind == DEV_MODEL);
    CHECK(dev_option_do("+1:stage:5:1") && last()->stage.stage == 5 && last()->stage.entrance == 1);
    CHECK(dev_option_do("+1:goto:1,2,3") && last()->stage.place[2] == 3.0f);
    CHECK(dev_option_do("+1:flag:69:2") && last()->verb == DEV_FLAG && last()->number == 69 && last()->count == 2);
    CHECK(dev_option_do("+1:home") && last()->verb == DEV_HOME);
    CHECK(dev_option_do("+1:look:90") && last()->verb == DEV_LOOK && last()->number == 90);
    CHECK(dev_option_do("+1:press:up+circle:30") && strcmp(last()->text, "up+circle:30") == 0);
    CHECK(dev_option_do("9:wear:2:12") && last()->number == 2 && last()->count == 12 && !dev_option_do("9:wear:11:12") &&
          !dev_option_do("9:wear:2"));
    CHECK(dev_option_do("+1:report") && dev_option_do("5:save:3") && !dev_option_do("5:save"));
    CHECK(!dev_option_do("+1:touch:door:7") && !dev_option_do("+1:cast") && !dev_option_do("cast:1") &&
          !dev_option_do("+1:dance") && !dev_option_do("+1:report:1") && !dev_option_do("@no such file"));
    return failures != 0;
}
