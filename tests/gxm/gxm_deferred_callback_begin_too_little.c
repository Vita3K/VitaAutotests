// The start of a list when the commands callback of a deferred context gives 4 bytes less than it was asked for. The
// context has recorded a list before, and the commands memory that it got for that is taken away. The start fails. When
// there is memory again, the next start asks for it, and the list has its commands there and its uniforms behind the
// ones of the first list. The lists are never executed, so the GPU doesn't take part. gxm_deferred_callback_begin_none
// has the same with a callback that gives nothing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_without_memory(TOO_LITTLE);
    test_exit();
    return 0;
}
