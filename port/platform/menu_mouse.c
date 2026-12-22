/* The mouse in the game's menus (port/include/port/menu_mouse.h). After Holyland's game/menu_pointer.c
   (github.com/verdite-project/holyland, MIT). It reads neither the game nor the window: tests/menu_mouse_test.c. */
#include "port/menu_mouse.h"

#include "port/input.h"
#include "port/platform.h"

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 224
#define MOST_LINES 160
#define MOST_VALUES 16
#define MOST_PROMPTS 16
#define ACTIVE_VBLANKS 4  /* a menu that asked this long ago is there still */
#define STUCK_FRAMES 30   /* the cursor stays where it is for so long: it does not go there */
#define MOST_NOTCHES 8    /* turned faster than the menu goes: no more than these wait */
#define BAR_FRAMES 2      /* a bar moves on every so many frames */
#define PROMPT_WIDTH 72   /* the picture and its word */
#define PROMPT_HEIGHT 13
#define PICTURE_WIDTH 24

typedef struct {
    int x, y, width, height;
} Box;

typedef struct {
    int line, column, row;
    Box box;
} Line;

typedef struct {
    int line, value, most;
    Box box;
} Value;

typedef struct {
    int kind;
    Box box;
} Prompt;

static struct {
    Line lines[MOST_LINES];
    Value values[MOST_VALUES];
    Prompt prompts[MOST_PROMPTS];
    int line_count, value_count, prompt_count;
    int menu, cursor, not_yet;
} shown;

static struct {
    double x, y;
    int moved;
    int left, right; /* clicks since the menu asked last */
    int held;        /* the left button */
    int notches;
} mouse = {.x = -1.0, .y = -1.0};

static struct {
    int menu;
    int line;    /* where the cursor is on its way to (-1: nowhere) */
    int confirm; /* what is to be done there */
    int more;    /* right so many times; left when it is below 0 */
    int bar;     /* its bar follows the mouse */
    int last, stuck, frames;
} way = {.line = -1};

static uint64_t asked_at;
static int asked;

static int inside(const Box *box) {
    double x = mouse.x * SCREEN_WIDTH, y = mouse.y * SCREEN_HEIGHT;

    return x >= box->x && x < box->x + box->width && y >= box->y && y < box->y + box->height;
}

/* ---- What a menu shows ------------------------------------------------------------------------------------------ */
void port_menu_mouse_lines(int menu, int cursor) {
    shown.menu = menu;
    shown.cursor = cursor;
    shown.line_count = shown.value_count = shown.not_yet = 0;
}

void port_menu_mouse_line(int line, int column, int row, int x, int y, int width, int height) {
    if (shown.line_count < MOST_LINES) {
        shown.lines[shown.line_count++] = (Line){line, column, row, {x, y, width, height}};
    }
}

void port_menu_mouse_value(int line, int x, int y, int width, int height, int value, int most) {
    if (shown.value_count < MOST_VALUES) {
        shown.values[shown.value_count++] = (Value){line, value, most, {x, y, width, height}};
    }
}

void port_menu_mouse_not_yet(void) {
    shown.not_yet = 1;
}

void port_menu_mouse_prompt(int kind, int x, int y) {
    if (shown.prompt_count < MOST_PROMPTS) {
        shown.prompts[shown.prompt_count++] = (Prompt){kind, {x, y, PROMPT_WIDTH, PROMPT_HEIGHT}};
    }
}

/* ---- The window's side ------------------------------------------------------------------------------------------ */
int port_menu_mouse_active(void) {
    uint64_t now = port_vblank_count();

    return asked && now - asked_at <= ACTIVE_VBLANKS; /* (a loaded state may have an earlier time: then not) */
}

/* What the mouse did while no menu was there is nothing to the next one */
static void forget(void) {
    mouse.moved = mouse.left = mouse.right = mouse.notches = 0;
    way.line = -1;
    way.confirm = way.more = way.bar = 0;
}

void port_menu_mouse_at(double x, double y) {
    if (x != mouse.x || y != mouse.y) {
        mouse.moved = 1;
    }
    mouse.x = x;
    mouse.y = y;
}

void port_menu_mouse_button(int right, int down) {
    if (!right) {
        mouse.held = down;
    }
    if (down) {
        *(right ? &mouse.right : &mouse.left) = 1;
    }
}

void port_menu_mouse_wheel(int notches_up) {
    mouse.notches += notches_up;
    mouse.notches = mouse.notches < -MOST_NOTCHES  ? -MOST_NOTCHES
                    : mouse.notches > MOST_NOTCHES ? MOST_NOTCHES
                                                   : mouse.notches;
}

/* ---- What it presses -------------------------------------------------------------------------------------------- */
static const Line *line_of(int line) {
    for (int i = 0; i < shown.line_count; i++) {
        if (shown.lines[i].line == line) {
            return &shown.lines[i];
        }
    }
    return NULL;
}

static const Line *line_pointed(void) {
    for (int i = 0; i < shown.line_count; i++) {
        if (inside(&shown.lines[i].box)) {
            return &shown.lines[i];
        }
    }
    return NULL;
}

static const Value *value_pointed(void) {
    for (int i = 0; i < shown.value_count; i++) {
        if (inside(&shown.values[i].box)) {
            return &shown.values[i];
        }
    }
    return NULL;
}

static unsigned prompt_pressed(void) {
    static const unsigned buttons[] = {PAD_CIRCLE, PAD_CROSS, PAD_TRIANGLE, PAD_SQUARE};

    for (int i = 0; i < shown.prompt_count; i++) {
        const Prompt *p = &shown.prompts[i];
        int second = mouse.x * SCREEN_WIDTH >= p->box.x + PICTURE_WIDTH / 2.0;

        if (!inside(&p->box)) {
            continue;
        }
        if (p->kind >= 0 && p->kind < 4) {
            return buttons[p->kind];
        }
        if (p->kind == 4 && mouse.x * SCREEN_WIDTH < p->box.x + PICTURE_WIDTH) {
            return second ? PAD_RIGHT : PAD_LEFT; /* (the halves of the picture) */
        }
    }
    return 0;
}

static void go(int line) {
    way.line = line;
    way.stuck = 0;
}

/* What the mouse asks for: where to, and what there */
static void take(void) {
    const Value *value = value_pointed();
    const Line *line = line_pointed();
    int busy = way.confirm || way.more != 0 || way.bar;

    if (mouse.left && value != NULL) {
        double middle = value->box.x + value->box.width / 2.0;

        go(value->line);
        way.confirm = 0;
        way.bar = value->most > 0;
        way.more = way.bar ? 0 : mouse.x * SCREEN_WIDTH < middle ? -1 : 1;
    } else if (mouse.left && line != NULL) {
        go(line->line);
        way.confirm = 1;
        way.more = way.bar = 0;
    } else if (mouse.notches != 0 && value != NULL) {
        go(value->line);
        way.more = mouse.notches;
        way.confirm = way.bar = 0;
        mouse.notches = 0;
    } else if (mouse.moved && !busy && line != NULL && line->line != way.line) {
        go(line->line);
    }
    mouse.left = mouse.moved = 0;
}

/* The bar's next step toward the mouse */
static unsigned bar_step(void) {
    for (int i = 0; i < shown.value_count; i++) {
        const Value *v = &shown.values[i];

        if (v->line == way.line && v->most > 0) {
            double at = (mouse.x * SCREEN_WIDTH - v->box.x) * v->most / v->box.width;
            int wanted = at <= 0.0 ? 0 : at >= v->most ? v->most : (int)(at + 0.5);

            if (wanted != v->value && way.frames++ % BAR_FRAMES == 0) {
                return wanted < v->value ? PAD_LEFT : PAD_RIGHT;
            }
            return 0;
        }
    }
    return 0;
}

static unsigned toward(void) {
    const Line *from = line_of(shown.cursor), *to = line_of(way.line);
    unsigned button;

    if (from == NULL || to == NULL) {
        way.line = -1; /* (it is not shown any more) */
        return 0;
    }
    if (from->row != to->row) {
        button = to->row < from->row ? PAD_UP : PAD_DOWN;
    } else {
        button = to->column < from->column ? PAD_LEFT : PAD_RIGHT;
    }
    way.stuck = shown.cursor == way.last ? way.stuck + 1 : 0;
    if (way.stuck > STUCK_FRAMES) {
        way.line = -1;
        return 0;
    }
    return button;
}

static unsigned next_press(void) {
    unsigned button;

    if (mouse.right) {
        forget();
        return PAD_CIRCLE;
    }
    if (mouse.left && (button = prompt_pressed()) != 0) {
        forget();
        return button;
    }
    take();
    if (way.line < 0) {
        way.confirm = way.more = way.bar = 0;
    } else if (way.line != shown.cursor) {
        return toward();
    } else if (way.bar) {
        way.bar = mouse.held;
        return bar_step();
    } else if (way.more != 0) {
        button = way.more < 0 ? PAD_LEFT : PAD_RIGHT;
        way.more += way.more < 0 ? 1 : -1;
        return button;
    } else if (way.confirm) {
        if (shown.not_yet) {
            return 0;
        }
        way.line = -1;
        way.confirm = 0;
        return PAD_CROSS;
    } else {
        way.line = -1;
    }
    if (mouse.notches != 0) {
        button = mouse.notches > 0 ? PAD_UP : PAD_DOWN;
        mouse.notches += mouse.notches > 0 ? -1 : 1;
        return button;
    }
    return 0;
}

unsigned port_menu_mouse_press(void) {
    unsigned button;

    if (!port_menu_mouse_active()) {
        forget();
        shown.prompt_count = 0; /* (of screens that did not ask) */
    } else if (shown.menu != way.menu) {
        way.line = -1;
        way.confirm = way.more = way.bar = mouse.notches = 0;
    }
    asked = 1;
    asked_at = port_vblank_count();
    way.menu = shown.menu;
    button = next_press();
    way.last = shown.cursor;
    shown.prompt_count = 0;
    return button;
}
