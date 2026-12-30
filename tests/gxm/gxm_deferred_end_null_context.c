// sceGxmEndCommandList with NULL for the context. It's refused, and the output stays as it was.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmCommandList list;
    sceClibMemset(&list, 0x55, sizeof(list));
    const SceGxmCommandList before = list;
    PRINT("end a list of NULL", sceGxmEndCommandList(NULL, &list));
    PRINT("the output stays as it was", sceClibMemcmp(&list, &before, sizeof(list)) == 0);

    test_exit();
    return 0;
}
