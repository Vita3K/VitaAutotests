// Which UID kinds the close and delete calls take in an app made for system software older than
// 3.10. The test app is made for 3.57, so tests/kernel/open_close_kinds only shows that app. This
// test runs app0:uid_kinds_old_app.bin with sceAppMgrLoadExec, a program whose process parameters say
// 2.00 (0x02000081), and that program prints the rest of the output.
//
// Each kind of sync object with an open call makes an openable object and opens it by its name.
// The cases for each kind:
// - object A: close the creating UID, the info call through the opened UID, delete the opened
//   UID, and open the name again and print the result
// - object B: delete the opened UID, the info call through the creating UID, and close the
//   creating UID
// Then a timer with a name of its own, object C: delete the opened UID, delete the creating UID,
// close the creating UID, and the info call through it.
// Last, a condition variable created with the openable attribute. If the create makes one, it is
// opened, its creating UID is closed and its opened UID is deleted.
//
// A create or open call prints 0 when it makes a UID, or its error code. Every other call prints
// its result as it is.
//
// On a PS Vita TV on firmware 3.65 the old app's close takes a creating UID and its delete takes
// an opened UID, for every kind. Closing the creating UID leaves the object usable through the
// opened UID, and deleting that UID, the last one, frees the name, so opening it again gives
// 0x8002450A (UID_CANNOT_FIND_BY_NAME). Deleting the opened UID first leaves every kind but the
// timer usable through the creating UID, whose close works. A timer deleted through its opened
// UID gives 0x80028241 (UNKNOWN_TIMER_ID) to the info call, the delete and the close through its
// creating UID. The old app can also create an openable condition variable and open it, close
// its creating UID and delete its opened UID, where the 3.57 app gets 0x8002000E (ILLEGAL_ATTR)
// from the create, as name_lookup shows.
#include <psp2/appmgr.h>

#include "test.h"

int main(void) {
    PRINT("the test app starts", 0);
    // This returns only when it fails
    PRINT("run the old app", sceAppMgrLoadExec("app0:uid_kinds_old_app.bin", NULL, NULL));
    test_exit();
    return 0;
}
