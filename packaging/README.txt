Eternal Ring PC port @VERSION@
https://github.com/verdite-project/eternal-ring-pc-port

An early build for testing. Expect faults, and keep copies of your saves.

YOU NEED YOUR OWN DISC IMAGE
  No game data is included. You need an image of the US disc (SLUS-20015), as an .iso or a .chd. It is only read.

STARTING
  Start eternal-ring.exe (Linux: ./eternal-ring). The first time it asks for the disc image, and remembers where it is.
  Or name the image yourself:  eternal-ring.exe --disc "D:\Games\Eternal Ring.iso"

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
  F3                 Frame rate counter
  F11, Alt+Enter     Full screen

CONTROLLER
  Left stick walks, right stick turns and looks (pressed: levels the view). Right trigger attacks, left trigger casts,
  the shoulder buttons choose a ring, A talks, opens and takes, Back uses the shortcut item, Start is the game's menu.
  The four layouts of the PS2's game are in the F1 menu, under Controls.

SAVES AND SETTINGS
  They are in the data folder:  %APPDATA%\eternal-ring on Windows, ~/.local/share/eternal-ring on Linux.

IF SOMETHING GOES WRONG
  game.log in the data folder is the log of the last run, game.prev.log the one before it. Please send them with a report:
  https://github.com/verdite-project/eternal-ring-pc-port/issues
  Your name and folders are taken out of them.

LICENCES
  The port and the decompilation it is built from are under the MIT licence. Neither gives any right to FromSoftware's
  game or Sony's libraries. The licences of everything in this package are in the folder licences.
