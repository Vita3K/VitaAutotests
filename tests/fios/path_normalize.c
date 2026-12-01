// The FIOS2 overlay resolve of paths with "." and ".." names, runs of slashes and backslashes, with
// an overlay from dst/ to src/, and an overlay whose destination has a ".." name in it.
//
// On a PS Vita TV on firmware 3.65 the path is made plain before the overlay is matched, so every
// spelling of dst/file resolves to src/file, a ".." that leaves dst/ is not matched, and an overlay
// added with "other/../dst/" matches dst/file.
#include "fios.h"

#define P FIOS_DIR "/pnorm"

static char out[0x400];

static void resolve_test(const char *label, const char *in) {
    sceClibMemset(out, 0, sizeof(out));
    const int ret = fios_resolve_range(0, in, out, sizeof(out), 0, 0x7F);
    PRINTF(ret, "%s: %s -> [%s]", label, in, ret < 0 ? "" : fios_short(out));
}

int main(void) {
    fios_init();
    sceIoMkdir(FIOS_DIR, 0777);
    sceIoMkdir(P, 0777);
    sceIoMkdir(P "/dst", 0777);
    sceIoMkdir(P "/dst/sub", 0777);
    sceIoMkdir(P "/src", 0777);
    sceIoMkdir(P "/other", 0777);
    fios_write_file(P "/dst/file");
    fios_write_file(P "/dst/sub/file");
    fios_write_file(P "/src/file");
    fios_write_file(P "/src/sub_file");

    // Overlay: dst/ -> src/
    SceFiosOverlay overlay = fios_overlay(SCE_FIOS_OVERLAY_TYPE_OPAQUE, 0, P "/dst/", P "/src/");
    SceFiosOverlayID id = -1;
    fios_add(&overlay, &id);

    // Dot and dot dot names after dst/
    resolve_test("dot in input after dst", P "/dst/./file");
    resolve_test("dot-dot in input after dst", P "/dst/sub/../file");

    // A dot dot name before dst/ that reaches it
    resolve_test("dot-dot reaching dst", P "/other/../dst/file");

    // A dot dot name that leaves dst/
    resolve_test("dot-dot leaving dst", P "/dst/../other/file");

    // Runs of slashes
    resolve_test("double slash in input", P "/dst//file");
    resolve_test("multiple slashes in input", P "///dst///file");

    // Backslashes
    resolve_test("backslash in input", P "\\dst\\file");

    fios_remove(id);

    // A dot dot name in the destination of the overlay
    SceFiosOverlay ov_dot = fios_overlay(SCE_FIOS_OVERLAY_TYPE_OPAQUE, 0, P "/other/../dst/", P "/src/");
    SceFiosOverlayID id_dot = -1;
    const int add_ret = fios_add(&ov_dot, &id_dot);
    PRINT("add overlay with dot-dot in dst", add_ret);
    if (add_ret >= 0) {
        resolve_test("match overlay defined with dot-dot", P "/dst/file");
        fios_remove(id_dot);
    }

    sceIoRemove(P "/dst/file");
    sceIoRemove(P "/dst/sub/file");
    sceIoRemove(P "/src/file");
    sceIoRemove(P "/src/sub_file");
    sceIoRmdir(P "/dst/sub");
    sceIoRmdir(P "/dst");
    sceIoRmdir(P "/src");
    sceIoRmdir(P "/other");
    sceIoRmdir(P);
    test_exit();
    return 0;
}
