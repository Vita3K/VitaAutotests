// A 64 KiB memory block with no memory mapped right after it, for tests that give a system call an
// out pointer near the end of the block, or draw with a texture that ends there. A Vita doesn't
// promise where blocks go, so past_end_open makes 16 blocks of 64 KiB, each followed by a 64 KiB
// spacer block it frees after, and picks the first block with 64 KiB in no block right after it, as
// memblock_find_gaps does. All of them have the type PAST_END_TYPE, which is USER_RW unless a test
// defines it before it includes this file. Whatever objects the test needs must be made before, so
// nothing takes the addresses after the block. The app itself never touches the addresses after the
// block.
#pragma once

#include <psp2/kernel/sysmem.h>

#include "test.h"

#define PAST_END_KIB 0x400
#define PAST_END_SIZE (64 * PAST_END_KIB)
#define PAST_END_CANDIDATES 16
#define PAST_END_AREA 0x100
#ifndef PAST_END_TYPE
#define PAST_END_TYPE SCE_KERNEL_MEMBLOCK_TYPE_USER_RW
#endif

typedef struct PastEndBlock {
    SceUID uid;
    char *base;
} PastEndBlock;

static PastEndBlock past_end_blocks[PAST_END_CANDIDATES];
static const PastEndBlock *past_end_block;
static SceUID past_end_gap_error;

// Allocates 64 KiB of PAST_END_TYPE into made, and returns whether it has a base
static inline int past_end_make(PastEndBlock *made, const char *name) {
    made->uid = sceKernelAllocMemBlock(name, PAST_END_TYPE, PAST_END_SIZE, NULL);
    void *base = NULL;
    const int ok = made->uid >= 0 && sceKernelGetMemBlockBase(made->uid, &base) == 0 && base;
    made->base = base;
    return ok;
}

// Whether the 64 KiB from addr are in no block, a page at a time
static inline int past_end_in_no_block(const char *addr) {
    for (SceSize offset = 0; offset < PAST_END_SIZE; offset += 4 * PAST_END_KIB)
        if (sceKernelFindMemBlockByAddr(addr + offset, 0) != past_end_gap_error)
            return 0;
    return 1;
}

// Frees the blocks of past_end_open
static inline void past_end_close(void) {
    for (int i = 0; i < PAST_END_CANDIDATES; i++)
        sceKernelFreeMemBlock(past_end_blocks[i].uid);
}

// Finds the block. Returns 1 when past_end_block is set, 0 when no block has a gap after it (the
// test should skip) and -1 when it printed a failure (the test should exit).
static inline int past_end_open(void) {
    static PastEndBlock spacers[PAST_END_CANDIDATES];
    int made = 1;
    for (int i = 0; i < PAST_END_CANDIDATES; i++) {
        made &= past_end_make(&past_end_blocks[i], "past end");
        made &= past_end_make(&spacers[i], "past end spacer");
    }
    // Nothing is made from here on, so the spacers' addresses stay in no block
    for (int i = 0; i < PAST_END_CANDIDATES; i++)
        sceKernelFreeMemBlock(spacers[i].uid);
    // A block that isn't made fails the test, since only a layout without gaps is a skip
    if (!made) {
        PRINT("the blocks are made", 0);
        return -1;
    }
    past_end_gap_error = sceKernelFindMemBlockByAddr(spacers[0].base, 0);
    if (past_end_gap_error >= 0) {
        PRINT("find the base of a freed spacer", past_end_gap_error);
        return -1;
    }
    for (int i = 0; i < PAST_END_CANDIDATES && !past_end_block; i++)
        if (past_end_in_no_block(past_end_blocks[i].base + PAST_END_SIZE))
            past_end_block = &past_end_blocks[i];
    if (!past_end_block) {
        past_end_close();
        return 0;
    }
    // Printed once the test knows it runs, since a skip prints nothing but its own line
    PRINT("find the base of a freed spacer", past_end_gap_error);
    return 1;
}

// The first byte after the block
static inline char *past_end_end(void) {
    return past_end_block->base + PAST_END_SIZE;
}

// Sets the last PAST_END_AREA bytes of the block to marker
static inline void past_end_fill(unsigned char marker) {
    unsigned char *const area = (unsigned char *)past_end_end() - PAST_END_AREA;
    for (unsigned int i = 0; i < PAST_END_AREA; i++)
        area[i] = marker;
}

// A mask with bit n set when byte n from out (up to 32 bytes) isn't marker
static inline unsigned int past_end_changed(const void *out, unsigned int len, unsigned char marker) {
    unsigned int mask = 0;
    for (unsigned int i = 0; i < len && i < 32; i++)
        if (((const unsigned char *)out)[i] != marker)
            mask |= 1u << i;
    return mask;
}

// How many of the len bytes from out aren't marker
static inline unsigned int past_end_changed_count(const void *out, unsigned int len, unsigned char marker) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < len; i++)
        if (((const unsigned char *)out)[i] != marker)
            count++;
    return count;
}
