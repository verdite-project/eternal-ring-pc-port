# The window

`port/platform/window_sdl.c` (events, the picture of the software reference) and `port/render/window.cpp` (the native
renderer's pictures).

- **Size:** at the first start 1600x900 at the system's scale, or 90% of what the screen has room for, in 16:9. After that
  as the player left it (`settings.json`, object `window`: `width`, `height`, `maximized`), cut to the screen that is
  there. Not smaller than 320x240. The menu's Window Size chooses one; a size the screen has no room for becomes the largest
  of its shape that fits.
- **Shape:** the picture is as large as fits, in the middle, black beside or above it: `graphics.shape` with the
  native renderer, which fills the window unless the player chose another; 4:3 with the others. All sizes are in the screen's own pixels, so a scaled desktop does not blur it.
- **Fullscreen:** F11, Alt+Enter, or `graphics.fullscreen`: a borderless window over the screen it is on, in the desktop's
  mode. The cursor is hidden two seconds after it last moved.
- **Another window in front:** the game goes on, as a console would, but gets no keys, mouse, buttons or rumble, and the
  mouse is let go. A key held while coming back does nothing until it is let go.
- **Minimised or hidden:** the native renderer draws nothing; the game goes on. It never waits for the screen: pictures
  have a thread of their own, which gives up on a picture after a tenth of a second.
- **Moved to another screen, a screen's mode changed:** size and refresh rate are asked for with every picture.
- **The graphics driver restarted:** the software reference's window makes its picture again. The native renderer
  starts again with everything in it, or saves and ends ([DESIGN.md](render/DESIGN.md)).

## Without a person

`window_test` uses SDL's dummy video driver: picture shapes by their pixels, focus, fullscreen, the kept size, devices.
`window_size_test`: the first size. `render_window`: the native renderer's hidden window.

The whole program with a hidden window (nothing on the screen, no sound, no controller of the machine's):

    eternal-ring --disc GAME.iso --skip-movies --frames 400 --start-stage 1 --renderer native \
        --window-sizes 0:960x720,60:1920x1080,100:500x900

## By hand

What no hidden window can show. Nobody has tried these yet:

1. Start: the window's size suits the screen; resize it, close it, start again: the same size. The same maximised.
2. F11 and Alt+Enter, there and back, in play and in the menu; the cursor goes after two seconds and comes back.
3. Alt+Tab out of play with W held, and back: the mouse is free outside, held again in play, nobody walks by themselves.
4. Minimise for a while and come back: picture and sound go on.
5. Drag the window between two screens of different scale or refresh rate; unplug the second screen.
6. `graphics.frame_rate` at the screen's rate, a limit and 60, each with VSync on and off: turning slowly by the stick
   and by the mouse is even; no tearing with VSync. On a FreeSync or G-Sync screen the same with VSync on Adaptive.
7. Drag and resize for some seconds (Windows holds the program while it does): the game's speed is right afterwards.
8. A controller: plugged in while the game runs, pulled out while its stick is pushed, plugged in again; rumble.
