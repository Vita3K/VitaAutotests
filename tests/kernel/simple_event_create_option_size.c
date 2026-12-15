// Which option sizes a simple event create accepts. The option struct is 16 bytes, zeroed except
// for its size word, and the attribute and init pattern are valid. Each create that succeeds is
// deleted and its delete result is printed. The cases are option sizes 0, 4, 5 and 0xFFFFFFFF.
//
// On a PS Vita TV on firmware 3.65 the sizes 0 and 4 create an event, which deletes. The sizes 5
// and 0xFFFFFFFF give 0x8002000B (ILLEGAL_SIZE).
#include "test.h"
#include "threadmgr_extra.h"

// An option struct of 16 bytes, which is larger than any option size the cases pass
typedef struct SizeOpt {
    SceUInt32 size;
    SceUInt32 reserved[3];
} SizeOpt;

// Creates a simple event with an option struct of the given size, prints the result, and deletes the
// event if it was created
static void create_with_size(const char *label, SceUInt32 size) {
    SizeOpt opt = { .size = size };
    const SceUID event = sceKernelCreateSimpleEvent("opt", 0, 0, &opt);
    PRINTF(test_created(event), "%s, create", label);
    if (event >= 0)
        PRINTF(sceKernelDeleteSimpleEvent(event), "%s, delete", label);
}

int main(void) {
    create_with_size("simple event, option size 0", 0);
    create_with_size("simple event, option size 4", 4);
    create_with_size("simple event, option size 5", 5);
    create_with_size("simple event, option size 0xFFFFFFFF", 0xFFFFFFFF);

    test_exit();
    return 0;
}
