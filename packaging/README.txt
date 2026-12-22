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
  The picture is drawn by the graphics card, with Vulkan 1.3. Where that does not start, the game says so and the
  processor draws, slowly: a newer graphics driver may be all it needs. The menu chooses too (Graphics, Renderer).

KEYS (all can be changed in the menu that F1 opens)
  W A S D            Walk, step aside
  Mouse, arrows      Turn and look; V levels the view
  Left button        Attack (or Space)
  Right button       Cast the chosen ring's spell
  Wheel, Q, 1 to 5   Choose a ring
  F or E             Talk, open, take
  R                  Use the shortcut item
  Left Shift         Held: walk slowly
  Escape or Tab      The game's menu
  In menus           W A S D or the arrows, F or Enter for yes, Escape for back
  F2, F4             Quick save, quick load
  F11, Alt+Enter     Full screen

CONTROLLER
  Left stick walks, right stick turns and looks (pressed: levels the view). Right trigger attacks, left trigger casts,
  the shoulder buttons choose a ring, A talks, opens and takes, Back uses the shortcut item, Start is the game's menu.
  The four layouts of the PS2's game are in the F1 menu, under Controls.

SAVES AND SETTINGS
  They are in the data folder:  %APPDATA%\eternal-ring on Windows, ~/.local/share/eternal-ring on Linux.

LICENCES
  The port and the decompilation it is built from are under the MIT licence. Neither gives any right to FromSoftware's
  game or Sony's libraries. The licences of everything in this package are in the folder licences.
