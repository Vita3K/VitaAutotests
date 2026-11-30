// sceAppMgrSaveDataAddMount and the unmount calls with names and titles that are refused. The cases:
// - the mount of the app's own title ID and of a title ID that isn't listed for the app, with a valid
//   directory name and mount point
// - the mount with a null parameter block
// - the unmount of "savedata1:" that was never mounted, twice, through sceAppMgrUmount and
//   sceAppMgrSaveDataUmount
// - a stat of that name after the calls
// Nothing is mounted by a refused call, so the test leaves no state.
//
// On a PS Vita TV on firmware 3.65 the mount of the app's own title ID and of an unlisted one gives
// 0x8080000B. A null block gives 0x80800001. Unmounting a name that was never mounted gives 0x80800002
// through sceAppMgrUmount and 0x8002710B through sceAppMgrSaveDataUmount, also the second time. The
// name is not there afterwards, so the stat gives 0x80010013.
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define PARAM_TITLE_ID 12

// The block of the call, which the headers lack
typedef struct {
    char title_id[16];
    char dir_name[32];
    char mount_point[16];
} SaveDataAddMountParam;

int sceAppMgrSaveDataAddMount(SaveDataAddMountParam *param);
int sceAppMgrSaveDataUmount(const char *mount_point);

static void add_mount(const char *label, const char *title_id) {
    SaveDataAddMountParam param;
    sceClibMemset(&param, 0, sizeof(param));
    sceClibStrncpy(param.title_id, title_id, sizeof(param.title_id) - 1);
    sceClibStrncpy(param.dir_name, "VATSAVE", sizeof(param.dir_name) - 1);
    sceClibStrncpy(param.mount_point, "savedata1:", sizeof(param.mount_point) - 1);
    PRINTF(sceAppMgrSaveDataAddMount(&param), "add mount with %s", label);
}

int main(void) {
    char own[32];
    sceClibMemset(own, 0, sizeof(own));
    PRINT("get the own title ID", sceAppMgrAppParamGetString(0, PARAM_TITLE_ID, own, sizeof(own)));

    add_mount("the own title ID", own);
    add_mount("a title ID that isn't listed", "NPXX99999");
    PRINT("add mount with a null block", sceAppMgrSaveDataAddMount(NULL));

    PRINT("unmount a name that was never mounted", sceAppMgrUmount("savedata1:"));
    PRINT("save data unmount of it", sceAppMgrSaveDataUmount("savedata1:"));
    PRINT("save data unmount of it again", sceAppMgrSaveDataUmount("savedata1:"));
    SceIoStat stat;
    PRINT("stat savedata1:", sceIoGetstat("savedata1:", &stat));

    test_exit();
    return 0;
}
