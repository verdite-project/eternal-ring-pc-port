/* The mouse in the game's menus (port/platform/menu_mouse.c): menus as the game's are, moved by nothing but what it
   presses. */
#include "port/menu_mouse.h"

#include <stdio.h>

#include "port/input.h"
#include "port/platform.h"

static int failures;
static uint64_t vblank = 1000;

uint64_t port_vblank_count(void) {
    return vblank;
}

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static void at(double x, double y) {
    port_menu_mouse_at((x + 0.5) / 640.0, (y + 0.5) / 224.0);
}

/* ---- A list of 20 lines, 5 shown, which goes on when its cursor is at an edge (RingMenu_UpdateItemList) ---------- */
static int cursor, top, chosen, amount;

static unsigned list_frame(void) {
    unsigned buttons;

    vblank++;
    port_menu_mouse_lines(1, cursor);
    for (int row = 0; row < 5; row++) {
        port_menu_mouse_line(top + row, 0, top + row, 40, 60 + row * 14, 300, 14);
        port_menu_mouse_value(top + row, 300, 60 + row * 14, 40, 14, 0, 0);
    }
    buttons = port_menu_mouse_press();
    if (buttons == PAD_UP && cursor > 0) {
        cursor--;
    } else if (buttons == PAD_DOWN && cursor < 19) {
        cursor++;
    } else if (buttons == PAD_CROSS) {
        chosen = cursor;
    } else if (buttons == PAD_LEFT) {
        amount--;
    } else if (buttons == PAD_RIGHT) {
        amount++;
    }
    if (cursor == top && top > 0) {
        top--;
    } else if (cursor == top + 4 && cursor < 19) {
        top++;
    }
    return buttons;
}

static void frames(int count) {
    while (count-- > 0) {
        (void)list_frame();
    }
}

static void list(void) {
    int before;

    cursor = top = amount = 0;
    chosen = -1;
    at(100, 10); /* (over nothing) */
    frames(3);
    CHECK(cursor == 0);
    at(100, 60 + 2 * 14 + 3);
    CHECK(list_frame() == PAD_DOWN && cursor == 1);
    CHECK(list_frame() == PAD_DOWN && cursor == 2);
    CHECK(list_frame() == 0 && chosen == -1);
    cursor = 0; /* the pad moves it: a mouse at rest does not pull it back */
    frames(5);
    CHECK(cursor == 0);

    /* the last line shown: the list goes on by one and stays there */
    at(100, 60 + 4 * 14 + 3);
    frames(20);
    CHECK(cursor == 4 && top == 1 && chosen == -1);

    /* a click chooses the line it was on, once */
    at(100, 60 + 0 * 14 + 3);
    port_menu_mouse_button(0, 1);
    port_menu_mouse_button(0, 0);
    at(100, 60 + 3 * 14 + 3); /* (moved on already) */
    before = top + 3;
    frames(20);
    CHECK(chosen == before);
    chosen = -1;
    frames(20);
    CHECK(chosen == -1);

    /* the wheel: a line a notch, and a mouse that rests over a line does not hold it */
    before = cursor;
    port_menu_mouse_wheel(-3);
    frames(10);
    CHECK(cursor == before + 3);
    port_menu_mouse_wheel(1);
    frames(10);
    CHECK(cursor == before + 2);
    port_menu_mouse_wheel(-100);
    frames(30);
    CHECK(cursor == before + 10);

    port_menu_mouse_button(1, 1);
    CHECK(list_frame() == PAD_CIRCLE);
    CHECK(list_frame() == 0);
}

/* A line's number: a click on its right half is more, on its left half less, on the line that is pointed at */
static void numbers(void) {
    cursor = top = amount = 0;
    chosen = -1;
    at(330, 60 + 2 * 14 + 3);
    port_menu_mouse_button(0, 1);
    frames(10);
    CHECK(cursor == 2 && amount == 1 && chosen == -1);
    at(305, 60 + 2 * 14 + 3);
    port_menu_mouse_button(0, 1);
    frames(10);
    CHECK(cursor == 2 && amount == 0 && chosen == -1);
    at(305, 60 + 1 * 14 + 3);
    port_menu_mouse_wheel(4);
    frames(10);
    CHECK(cursor == 1 && amount == 4);
    port_menu_mouse_wheel(-2);
    frames(10);
    CHECK(cursor == 1 && amount == 2);
}

/* Nothing that was pressed before a menu is there chooses in it, and another menu does not go on where the last one was */
static void between(void) {
    cursor = top = 0;
    chosen = -1;
    vblank += 100;
    CHECK(!port_menu_mouse_active());
    at(100, 60 + 3 * 14 + 3);
    port_menu_mouse_button(0, 1);
    port_menu_mouse_wheel(3);
    vblank += 10;
    frames(10);
    CHECK(cursor == 0 && chosen == -1);
    CHECK(port_menu_mouse_active());

    at(100, 60 + 4 * 14 + 3);
    CHECK(list_frame() == PAD_DOWN);
    vblank++;
    port_menu_mouse_lines(2, 0);
    port_menu_mouse_line(0, 0, 0, 0, 0, 10, 10);
    port_menu_mouse_line(4, 0, 4, 0, 40, 10, 10);
    CHECK(port_menu_mouse_press() == 0);

    vblank = 5; /* (a state from an earlier time was loaded) */
    CHECK(!port_menu_mouse_active());
    vblank = 5000;
}

/* A line the cursor cannot get to is given up */
static void stuck(void) {
    int presses = 0;

    at(5, 45);
    for (int i = 0; i < 100; i++) {
        vblank++;
        port_menu_mouse_lines(3, 0);
        port_menu_mouse_line(0, 0, 0, 0, 0, 10, 10);
        port_menu_mouse_line(4, 0, 4, 0, 40, 10, 10);
        if (i == 1) {
            at(6, 45);
        }
        presses += port_menu_mouse_press() != 0;
    }
    CHECK(presses > 0 && presses < 40);
}

/* A table of 17 by 7, whose menu takes no choice for two frames after a step (RingMenu_UpdateCollection) */
static void table(void) {
    int place = 0, wait = 0, taken = -1;

    vblank += 100;

    at(80 + 9 * 32 + 5, 28 + 3 * 16 + 5);
    port_menu_mouse_button(0, 1);
    for (int i = 0; i < 40; i++) {
        unsigned buttons;

        vblank++;
        if (wait > 0) {
            wait--;
        }
        port_menu_mouse_lines(4, place);
        for (int n = 0; n < 119; n++) {
            port_menu_mouse_line(n, n % 17, n / 17, n % 17 * 32 + 80, n / 17 * 16 + 28, 32, 16);
        }
        if (wait != 0) {
            port_menu_mouse_not_yet();
        }
        buttons = port_menu_mouse_press();
        if (i == 0) { /* (what was pressed before it opened was not for it) */
            CHECK(buttons == 0);
            port_menu_mouse_button(0, 1);
        }
        place += buttons == PAD_UP ? -17 : buttons == PAD_DOWN ? 17 : buttons == PAD_LEFT ? -1 : buttons == PAD_RIGHT ? 1 : 0;
        if (buttons & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) {
            wait = 2;
        }
        if (buttons == PAD_CROSS) {
            CHECK(wait == 0 && taken == -1);
            taken = place;
        }
    }
    CHECK(taken == 3 * 17 + 9);
}

/* A bar follows the mouse while the button is held */
static void bar(void) {
    int value = 10, seen = 0;

    for (int i = 0; i < 200; i++) {
        unsigned buttons;

        vblank++;
        if (i == 1) {
            at(100 + 208 - 1, 45);
            port_menu_mouse_button(0, 1);
        } else if (i == 80) {
            seen = value;
            at(20, 100); /* (beside it, still held) */
        } else if (i == 170) {
            CHECK(value == 0);
            port_menu_mouse_button(0, 0);
        } else if (i == 175) {
            at(250, 45);
        }
        port_menu_mouse_lines(5, 1);
        port_menu_mouse_line(1, 0, 1, 0, 40, 400, 16);
        port_menu_mouse_value(1, 100, 40, 208, 16, value, 32);
        buttons = port_menu_mouse_press();
        value += buttons == PAD_RIGHT ? 1 : buttons == PAD_LEFT ? -1 : 0;
        CHECK(buttons != PAD_CROSS);
    }
    CHECK(seen == 32);
    CHECK(value == 0);
}

static void prompts(void) {
    static const unsigned wanted[] = {PAD_CIRCLE, PAD_CROSS, PAD_TRIANGLE, PAD_SQUARE};

    for (int kind = 0; kind < 5; kind++) {
        for (int i = 0; i < 2; i++) {
            unsigned buttons;

            vblank++;
            port_menu_mouse_lines(6, 0);
            if (i == 1) {
                at(200 + (kind == 4 ? 14 : 40), 205);
                port_menu_mouse_button(0, 1);
            }
            buttons = port_menu_mouse_press();
            port_menu_mouse_prompt(kind, 200, 202); /* (drawn after the menu asked) */
            if (i == 1) {
                CHECK(buttons == (kind == 4 ? PAD_RIGHT : wanted[kind]));
            }
        }
    }
}

int main(void) {
    list();
    numbers();
    between();
    stuck();
    table();
    bar();
    prompts();
    if (failures) {
        fprintf(stderr, "menu_mouse_test: %d failed\n", failures);
        return 1;
    }
    printf("menu_mouse_test: ok\n");
    return 0;
}
