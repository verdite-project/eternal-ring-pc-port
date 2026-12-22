/* What port/data/generated/records.c is written in: the fields of a record at their PS2 and PC offsets, and second
   names for places inside a record. */
#ifndef PORT_DATA_RECORD_FIELDS_H
#define PORT_DATA_RECORD_FIELDS_H

#include <stddef.h>

#include "game_data_tables.h"

/* `value`, or no compilation when the field is not of the size it stands for */
#define PORT_IF_SIZE(actual, expected, value) ((value) + 0 * sizeof(char[(actual) == (expected) ? 1 : -1]))

/* a field without pointers: the same bytes on both */
#define BYTES(T, field, ps2_offset, size)                                                                              \
    { ps2_offset, offsetof(T, field), PORT_IF_SIZE(sizeof(((T *)0)->field), size, size), 0 }
/* the same for a field that may be larger on the PC */
#define BYTES_AT_LEAST(T, field, ps2_offset, size)                                                                     \
    { ps2_offset, offsetof(T, field), PORT_IF_SIZE(sizeof(((T *)0)->field) >= (size), 1, size), 0 }
/* a field and the bit-fields after it, which have no offsetof */
#define BYTES_FROM(T, field, ps2_offset, size)                                                                         \
    { ps2_offset, offsetof(T, field), size, 0 }
/* a pointer or an array of them; size is the PS2's */
#define POINTERS(T, field, ps2_offset, size)                                                                           \
    { ps2_offset, offsetof(T, field), PORT_IF_SIZE(sizeof(((T *)0)->field), (size) / 4 * sizeof(void *), size), 1 }

#define RECORD(name, ps2_size)                                                                                         \
    const PortRecord port_record_##name = {#name, ps2_size, sizeof(Record_##name), fields_##name,                      \
                                           sizeof(fields_##name) / sizeof(fields_##name[0])}

/* The C declares some fields of these records as variables of their own. C cannot define such a name; the assembler can.
   The function is only there to hand it offsetof's value and is never called. */
#define PORT_TEXT_(x) #x
#define PORT_TEXT(x) PORT_TEXT_(x)
#define PORT_ALIASES_BEGIN                                                                                             \
    void port_data_aliases(void);                                                                                      \
    __attribute__((used, noinline)) void port_data_aliases(void) {
#define PORT_ALIAS(name, record, offset)                                                                               \
    __asm__ volatile(".globl " PORT_TEXT(__USER_LABEL_PREFIX__) #name "\n\t.set " PORT_TEXT(__USER_LABEL_PREFIX__) #name \
                     ", " PORT_TEXT(__USER_LABEL_PREFIX__) #record " + %c0"                                            \
                     :                                                                                                 \
                     : "i"(offset));
#define PORT_ALIASES_END }

#endif
