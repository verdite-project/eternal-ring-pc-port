/* The mouse in the game's own menus (port/platform/menu_mouse.c), as Holyland has it: the cursor goes to the line that is
   pointed at, a click chooses it, the right button goes back, the wheel goes up and down. The cursor gets there by the
   presses a player would make, one a frame, so a menu does what it does by the pad and nothing more.

   A menu says each frame where its lines are, in the 640 x 224 that it draws in, and then asks what is pressed: */
#ifndef PORT_MENU_MOUSE_H
#define PORT_MENU_MOUSE_H

#ifdef __cplusplus
extern "C" {
#endif

/* The menu's lines from here on; `menu` is any number of its own, `cursor` the line its cursor is on. */
void port_menu_mouse_lines(int menu, int cursor);
/* One line, or one place of a table: up and down go between the rows, left and right between the columns. */
void port_menu_mouse_line(int line, int column, int row, int x, int y, int width, int height);
/* A line's value, which left and right change. `most` 0: a number; a click left of its middle is less, right of it more.
   Else a bar of 0 to `most` that follows the mouse while the button is held. The wheel changes both. */
void port_menu_mouse_value(int line, int x, int y, int width, int height, int value, int most);
/* The menu cannot take a choice on this frame. */
void port_menu_mouse_not_yet(void);
/* A picture of the pad's buttons that is drawn at a place (the kinds of effect_emit_a_draw_element_icon) presses them. */
void port_menu_mouse_prompt(int kind, int x, int y);
/* The pad's buttons that the mouse presses on this frame. */
unsigned port_menu_mouse_press(void);

/* Before a menu of the game looks at its buttons */
#define MENU_MOUSE_PRESS()                              \
    do {                                                \
        unsigned mouse_press = port_menu_mouse_press(); \
        pad_buttons_held |= mouse_press;                \
        pad_buttons_pressed |= mouse_press;             \
    } while (0)

/* A menu asked within the last few frames: the mouse is its, not the pad's */
int port_menu_mouse_active(void);

/* The window's: where the mouse is over the picture's 4:3 middle (0 to 1 across it and down), its buttons, its wheel */
void port_menu_mouse_at(double x, double y);
void port_menu_mouse_button(int right, int down);
void port_menu_mouse_wheel(int notches_up);

#ifdef __cplusplus
}
#endif

#endif
