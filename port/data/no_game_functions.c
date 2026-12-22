/* Empty functions under the names the game's tables point at, for a program without the game's code. Each writes its
   own address, so that a linker that folds equal functions cannot make them one. */
static volatile unsigned called;

#define FUNCTION(address, name)                                                                                        \
    void name(void);                                                                                                   \
    void name(void) {                                                                                                  \
        called = address;                                                                                              \
    }
#include "generated/functions.inc"
