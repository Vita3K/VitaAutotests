// The option of a message pipe create, with its size word and its flags. Each case gives the option
// a heap kind of 0x80 in its last word. Cases:
// - a size of 0x14 with flags 0x104
// - a size of 0x10 with flags 0x100, where the size does not cover the heap kind word
// - a size of 0 with flags 0x100
// - a size of 0x14 with only the flag 0x1
// Each case creates a 4 KiB pipe and deletes it at once if it was created.
//
// On a PS Vita TV on firmware 3.65 every create works and every delete works.
#include "test.h"

// The create option, as the create call reads it
typedef struct PipeOpt {
    SceSize size;
    SceUInt32 flags;
    SceUInt32 reserved0;
    SceUInt32 reserved1;
    SceUInt32 open_limit;
} PipeOpt;

// Creates a pipe with opt, prints the create result and deletes the pipe if it was created
static void create(const char *label, PipeOpt *opt) {
    const SceUID pipe = sceKernelCreateMsgPipe("opt", MSG_PIPE_TYPE_USER, 0, 0x1000, opt);
    PRINTF(test_created(pipe), "%s: create", label);
    if (pipe >= 0)
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s: delete", label);
}

int main(void) {
    // The unknown bit 0x4 makes the whole option ignored, so the heap kind is never read
    PipeOpt unknown_bit = { 0x14, 0x104, 0, 0, 0x80 };
    create("flags 0x104", &unknown_bit);

    // The size word stops before the heap kind word, so the heap kind is never read
    PipeOpt short_size = { 0x10, 0x100, 0, 0, 0x80 };
    create("size 0x10", &short_size);

    // Nothing is copied, so the flags stay 0 and the heap path is skipped
    PipeOpt no_size = { 0, 0x100, 0, 0, 0x80 };
    create("size 0", &no_size);

    // The capability bit is valid and the heap bit is absent, so the heap kind is unused
    PipeOpt capability = { 0x14, 0x1, 0, 0, 0x80 };
    create("capability only", &capability);

    test_exit();
    return 0;
}
