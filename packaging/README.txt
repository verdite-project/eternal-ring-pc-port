Eternal Ring PC port @VERSION@
https://github.com/verdite-project/eternal-ring-pc-port

An early build for testing. Expect faults, and keep copies of your saves.

YOU NEED YOUR OWN DISC IMAGE
  No game data is included. You need an image of the US disc (SLUS-20015), as an .iso or a .chd. It is only read.

STARTING
  Windows  Drop the disc image on play.bat, or run:  eternal-ring.exe --disc "D:\Games\Eternal Ring.iso"
  Linux    ./eternal-ring --disc "/path/to/Eternal Ring.iso"

  To start it without naming the disc each time, write this in settings.json in the data folder (below), on Windows with
  / in place of \:
      { "disc": "D:/Games/Eternal Ring.iso" }

  --help lists the options. Windows 10 or 11, or Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12), 64-bit.
  "--renderer native" draws with the graphics card (Vulkan 1.3). It is being worked on.

KEYS (they press the buttons of the PS2's controller, and work as those do in the game)
  W, S               Walk forward, back
  A, D               Turn (or the left and right arrows)
  Z, C               Step aside
  PageUp, PageDown   Look up and down (or the mouse wheel)
  Q                  Attack
  E                  Cast the chosen ring's spell
  Escape             Choose the next ring
  F or Enter         Talk, open, take; held: walk slowly
  R                  Use the shortcut item
  Tab                The game's menu
  In menus           W A S D or the arrows, F or Enter for yes, Escape for back
  F2, F4             Quick save, quick load
  F11                Full screen
  A controller works as the PS2's does. Looking with the mouse, and with a controller's right stick, does not work yet.

SAVES AND SETTINGS
  They are in the data folder:  %APPDATA%\eternal-ring on Windows, ~/.local/share/eternal-ring on Linux.

LICENCES
  The port and the decompilation it is built from are under the MIT licence. Neither gives any right to FromSoftware's
  game or Sony's libraries. The licences of everything in this package are in the folder licences.
