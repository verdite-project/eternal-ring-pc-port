/* Labels in an assembly file under the names C gives them, for ELF (Linux) and COFF (Windows). */
#ifndef PORT_DATA_ASM_SYMBOLS_H
#define PORT_DATA_ASM_SYMBOLS_H

/* clang-format off */
#define PORT_JOIN_(a, b) a##b
#define PORT_JOIN(a, b) PORT_JOIN_(a, b)
#define PORT_SYMBOL(name) PORT_JOIN(__USER_LABEL_PREFIX__, name)

#ifdef __ELF__
#define PORT_LABEL(name) .globl PORT_SYMBOL(name); .type PORT_SYMBOL(name), %object; PORT_SYMBOL(name):
#define PORT_END .section .note.GNU-stack, "", %progbits
#else
#define PORT_LABEL(name) .globl PORT_SYMBOL(name); PORT_SYMBOL(name):
#define PORT_END
#endif

#define PORT_BSS .bss
/* clang-format on */

#endif
