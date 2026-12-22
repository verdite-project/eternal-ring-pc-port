/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The SIF (the EE's link to the IOP) and the IOP heap for the PC port (sdk/sifrpc.h, sdk/sifdev.h,
   port/include/port/iop.h). There is no IOP: an RPC call runs its server (registered by the port) on
   the calling thread and is done when it returns, a SIF DMA is a copy into the IOP's RAM, done at once,
   and the IOP's reboot and module loads do nothing. */
#include <string.h>

#include "port/host.h"
#include "port/iop.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "sdk/eekernel.h"
#include "sdk/libcdvd.h"
#include "sdk/sifrpc.h"

#define MAX_SERVERS 16
#define MAX_IOP_BLOCKS 128
/* the IOP heap: above the IOP kernel and modules, to the RAM's end */
#define IOP_HEAP_START 0x00100000u

static uint8_t iop_ram[IOP_RAM_SIZE] __attribute__((aligned(64)));

static struct {
    uint32_t sid;
    IopRpcServer server;
} servers[MAX_SERVERS];
static int server_count;

typedef struct {
    uint32_t start;
    uint32_t size;
} IopBlock;
static IopBlock iop_blocks[MAX_IOP_BLOCKS]; /* in use, by address */
static int iop_block_count;
static int dma_serial;

/* (the host's: not in a save state) */
static void (*watcher)(uint32_t iop_address, const void *bytes, uint32_t size);

void port_iop_watch(void (*written)(uint32_t iop_address, const void *bytes, uint32_t size)) {
    watcher = written;
}

void port_iop_written(uint32_t iop_address, uint32_t size) {
    if (watcher != NULL) {
        watcher(iop_address, iop_ram + iop_address, size);
    }
}

uint8_t *port_iop_ram(void) {
    return iop_ram;
}

void port_iop_register(uint32_t sid, IopRpcServer server) {
    if (server_count == MAX_SERVERS) {
        PORT_FATAL("too many IOP servers");
    }
    servers[server_count].sid = sid;
    servers[server_count].server = server;
    server_count++;
}

/* ---- RPC ------------------------------------------------------------------------------------------- */
void sceSifInitRpc(int mode) {
    (void)mode;
}

/* the client is bound at once; `serve` is nonzero, which the game waits for */
int sceSifBindRpc(sceSifRpcClientData *cd, unsigned int request, int mode) {
    (void)mode;
    cd->command = request;
    cd->serve = request;
    return 0;
}

int sceSifCallRpc(sceSifRpcClientData *cd, unsigned int rpc_number, unsigned int mode, void *sendbuf, int ssize,
        void *recvbuf, int rsize, sceSifEndFunc end_func, void *end_param) {
    /* the request, copied: the game often sends and receives in one buffer */
    static uint8_t request[0x10000];
    int i;

    (void)mode;
    if (ssize < 0 || (size_t)ssize > sizeof(request)) {
        PORT_FATAL("an RPC request of %d bytes", ssize);
    }
    if (sendbuf != NULL && ssize > 0) {
        memcpy(request, sendbuf, (size_t)ssize);
    }
    if (recvbuf != NULL && rsize > 0) {
        memset(recvbuf, 0, (size_t)rsize);
    }
    for (i = 0; i < server_count; i++) {
        if (servers[i].sid == cd->command) {
            servers[i].server(rpc_number, request, ssize, recvbuf, rsize);
            break;
        }
    }
    if (i == server_count) {
        PORT_TODO("an RPC to an IOP module the PC does not stand in for (it answers zeros)");
    }
    if (end_func != NULL) {
        end_func(end_param);
    }
    return 0;
}

/* every call is done when sceSifCallRpc returns */
int sceSifCheckStatRpc(sceSifRpcClientData *cd) {
    (void)cd;
    return 0;
}

/* ---- SIF DMA: a copy into the IOP's RAM ------------------------------------------------------------- */
int sceSifSetDma(sceSifDmaData *sdd, int len) {
    for (int i = 0; i < len; i++) {
        if (sdd[i].size < 0 || sdd[i].dest > IOP_RAM_SIZE || (uint32_t)sdd[i].size > IOP_RAM_SIZE - sdd[i].dest) {
            PORT_FATAL("SIF DMA of %d bytes to IOP %#x, past the IOP's RAM", sdd[i].size, sdd[i].dest);
        }
        if ((size_t)sdd[i].size > ee_bytes_from(sdd[i].src)) {
            PORT_FATAL("SIF DMA of %d bytes from EE %#x, past that memory's end", sdd[i].size, sdd[i].src);
        }
        memcpy(iop_ram + sdd[i].dest, EE_PTR(const void *, sdd[i].src), (size_t)sdd[i].size);
        port_iop_written(sdd[i].dest, (uint32_t)sdd[i].size);
    }
    dma_serial = dma_serial % 0x7FFFFFFF + 1; /* (never 0, which is a refusal) */
    return dma_serial;
}

/* negative: the transfer is done (they all are) */
int sceSifDmaStat(int id) {
    (void)id;
    return -1;
}

/* ---- The IOP's heap: first fit over the blocks in use --------------------------------------------- */
int sceSifInitIopHeap(void) {
    iop_block_count = 0;
    return 0;
}

int sceSifAllocIopHeap(int size) {
    uint32_t want = ((uint32_t)size + 63u) & ~63u;
    int i;

    if (size <= 0 || iop_block_count == MAX_IOP_BLOCKS) {
        return 0;
    }
    for (i = 0; i <= iop_block_count; i++) {
        uint32_t start = i == 0 ? IOP_HEAP_START : iop_blocks[i - 1].start + iop_blocks[i - 1].size;
        uint32_t end = i < iop_block_count ? iop_blocks[i].start : IOP_RAM_SIZE;

        if (end - start >= want) {
            memmove(&iop_blocks[i + 1], &iop_blocks[i], (size_t)(iop_block_count - i) * sizeof(IopBlock));
            iop_blocks[i].start = start;
            iop_blocks[i].size = want;
            iop_block_count++;
            return (int)start;
        }
    }
    return 0;
}

int sceSifFreeIopHeap(int addr) {
    int i;

    for (i = 0; i < iop_block_count; i++) {
        if (iop_blocks[i].start == (uint32_t)addr) {
            memmove(&iop_blocks[i], &iop_blocks[i + 1], (size_t)(iop_block_count - i - 1) * sizeof(IopBlock));
            iop_block_count--;
            return 0;
        }
    }
    return -1;
}

/* A file of the disc into the IOP's RAM (the EE hands the IOP address over as a pointer); negative when there is none */
int sceSifLoadIopHeap(char *name, void *addr) {
    static uint8_t sector[2048];
    uint32_t lsn, size, dest = (uint32_t)(uintptr_t)addr;

    if (!port_disc_find(name, &lsn, &size) || dest > IOP_RAM_SIZE || size > IOP_RAM_SIZE - dest) {
        port_log("sceSifLoadIopHeap: %s is not on the disc, or does not fit at IOP %#x", name, dest);
        return -1;
    }
    for (uint32_t done = 0; done < size; done += sizeof(sector)) {
        uint32_t piece = size - done < sizeof(sector) ? size - done : (uint32_t)sizeof(sector);

        if (!port_disc_read(lsn + done / (uint32_t)sizeof(sector), 1, sector)) {
            return -1;
        }
        memcpy(iop_ram + dest + done, sector, piece);
    }
    return 0;
}

/* ---- The IOP's reboot and its modules: nothing to do ------------------------------------------------ */
int sceSifRebootIop(const char *img) {
    (void)img;
    return 1;
}

int sceSifSyncIop(void) {
    return 1;
}

int sceSifLoadFileReset(void) {
    return 0;
}

/* a module's id: anything not negative */
int sceSifLoadModule(const char *name, int arglen, const char *args) {
    (void)name;
    (void)arglen;
    (void)args;
    return 1;
}

int sceFsReset(void) {
    return 0;
}

/* (a save state) the IOP's memory, its RPC servers and its heap */
void port_sif_state(PortStateIo *io) {
    PORT_STATE(io, iop_ram);
    PORT_STATE(io, servers);
    PORT_STATE(io, server_count);
    PORT_STATE(io, iop_blocks);
    PORT_STATE(io, iop_block_count);
    PORT_STATE(io, dma_serial);
}
