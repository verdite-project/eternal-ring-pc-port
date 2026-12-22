/* Windows shows a box and waits for a click when a program crashes or misses a DLL. In a test nobody is there to
   click, so every program of the build but the game itself has this (CMakeLists.txt), and the game when headless
   (main_host.c). A program inherits it from the one that starts it too, which is what helps for its own DLLs. */
#include <windows.h>

__attribute__((constructor)) static void no_error_boxes(void) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
}
