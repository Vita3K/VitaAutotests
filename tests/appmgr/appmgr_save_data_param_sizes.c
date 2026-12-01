// The parameter block checks of sceAppMgrSaveDataUmount and sceAppMgrSaveDataMount. Both take a
// struct that starts with its own size, unlike the name that sceAppMgrUmount takes. The test gives
// each call a 0x80 byte buffer that holds the size word, a name or title ID after it and zeros
// everywhere else. The cases:
// - sceAppMgrSaveDataUmount with the size words 0x15, 0x100 and 0xFFFFFFFF, and a NULL pointer
// - sceAppMgrSaveDataUmount with the size words 0, 4, 0x10 and 0x13, which are copied and then
//   refused for not being 0x14, and with the size word 0x14 for two mount points that were never
//   mounted
// - sceAppMgrSaveDataMount with the size words 0x3D, 0x100 and 0xFFFFFFFF, and a NULL pointer
// - sceAppMgrSaveDataMount with the size words 0, 4, 0x14 and 0x3B
// - a stat of the two mount points afterwards
// No call gets a block that passes the size checks for a mount, so nothing is mounted.
//
// On a PS Vita TV on firmware 3.65 a size word above the struct (0x14 for the unmount, 0x3C for
// the mount) gives 0x8002710B before the block is looked at. A NULL pointer, or a size word below
// the struct, gives 0x80800001. An unmount with the right size word for a mount point that was never
// mounted gives 0x80801081, the same twice. Nothing is there afterwards, so the stat gives
// 0x80010013.
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define BLOCK_SIZE 0x80
#define UMOUNT_SIZE 0x14
#define MOUNT_SIZE 0x3C

int sceAppMgrSaveDataMount(void *param);
int sceAppMgrSaveDataUmount(void *param);

static unsigned char block[BLOCK_SIZE] __attribute__((aligned(8)));

// Fills the block with the size word and a name after it
static void fill(SceUInt32 size, const char *name) {
    sceClibMemset(block, 0, sizeof(block));
    sceClibMemcpy(block, &size, sizeof(size));
    sceClibStrncpy((char *)block + 4, name, 15);
}

static void umount(const char *label, SceUInt32 size, const char *name) {
    fill(size, name);
    PRINTF(sceAppMgrSaveDataUmount(block), "save data unmount with %s", label);
}

static void mount(const char *label, SceUInt32 size) {
    fill(size, "NPXX99999");
    PRINTF(sceAppMgrSaveDataMount(block), "save data mount with %s", label);
}

int main(void) {
    umount("a size word of 0x15", UMOUNT_SIZE + 1, "savedata1:");
    umount("a size word of 0x100", 0x100, "savedata1:");
    umount("a size word of 0xFFFFFFFF", 0xFFFFFFFF, "savedata1:");
    PRINT("save data unmount with a NULL pointer", sceAppMgrSaveDataUmount(NULL));

    umount("a size word of 0", 0, "savedata1:");
    umount("a size word of 4", 4, "savedata1:");
    umount("a size word of 0x10", 0x10, "savedata1:");
    umount("a size word of 0x13", UMOUNT_SIZE - 1, "savedata1:");
    umount("a size word of 0x14 and savedata1:", UMOUNT_SIZE, "savedata1:");
    umount("a size word of 0x14 and savedata1: again", UMOUNT_SIZE, "savedata1:");
    umount("a size word of 0x14 and vatests:", UMOUNT_SIZE, "vatests:");

    mount("a size word of 0x3D", MOUNT_SIZE + 1);
    mount("a size word of 0x100", 0x100);
    mount("a size word of 0xFFFFFFFF", 0xFFFFFFFF);
    PRINT("save data mount with a NULL pointer", sceAppMgrSaveDataMount(NULL));

    mount("a size word of 0", 0);
    mount("a size word of 4", 4);
    mount("a size word of 0x14", UMOUNT_SIZE);
    mount("a size word of 0x3B", MOUNT_SIZE - 1);

    SceIoStat stat;
    PRINT("stat savedata1:", sceIoGetstat("savedata1:", &stat));
    PRINT("stat vatests:", sceIoGetstat("vatests:", &stat));

    test_exit();
    return 0;
}
