/* Memory card faults on request (port/sdk/libmc.c, --card-fault), so that the tests see what the game and the port do
   with a card that is missing, full, or fails half way. None unless asked for. */
#ifndef PORT_MC_FAULT_H
#define PORT_MC_FAULT_H

typedef struct {
    int no_card;     /* neither port has a card */
    int free_kb;     /* the card says it has this much free; -1: what there is */
    int write_bytes; /* writes fail after this many bytes more; -1: never */
    int close_fails; /* a file written does not close well */
    int changed;     /* another card at each look: the port's own never is */
    int unformatted; /* until the game formats it: the port's own never is */
} PortMcFault;
extern PortMcFault port_mc_fault;

/* "none", "free:KB", "write:BYTES", "close", "changed", "unformatted", or "ok" for no fault: 1, or 0 when it is none of
   them */
int port_mc_fault_parse(const char *text);

#endif
