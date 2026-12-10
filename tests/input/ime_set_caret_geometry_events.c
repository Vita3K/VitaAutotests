// The events sceImeSetCaret and sceImeSetPreeditGeometry give the app's handler. With the IME module
// loaded, the test opens the IME with an empty text and calls sceImeUpdate until the open event
// reaches the handler. Then for each call it prints:
// - what the call gives, and how many events reach the handler during the call
// - whether an event reaches the handler within 5 s of sceImeUpdate calls after it, the first one's
//   ID, and for a caret event its caret index, for a size event its rect
// The caret call asks for index 0 and then for index 5, past the end of the empty text. The geometry
// call asks for x 10, y 20 and height 30. The IME is closed at the end.
//
// On a PS Vita TV on firmware 3.65 neither call gives the handler an event, during the call or from
// sceImeUpdate after it. The caret call with index 5 and the text empty gives 0x80100703
// (INVALID_PARAM).
#include <psp2/kernel/threadmgr.h>
#include <psp2/libime.h>
#include <psp2/sysmodule.h>

#include "test.h"

#define MAX_TEXT 16

static SceUInt8 work[SCE_IME_WORK_BUFFER_SIZE] __attribute__((aligned(16)));
static SceWChar16 text[SCE_IME_MAX_PREEDIT_LENGTH + MAX_TEXT + 1];

static volatile int events;
static SceUInt32 first_id;
static SceUInt32 first_caret;
static SceImeRect first_rect;

static void handler(void *arg, const SceImeEventData *e) {
    (void)arg;
    if (events == 0) {
        first_id = e->id;
        first_caret = e->param.caretIndex;
        first_rect = e->param.rect;
    }
    events++;
}

static void reset_events(void) {
    events = 0;
    first_id = 0xFFFFFFFF;
    first_caret = 0xFFFFFFFF;
    first_rect = (SceImeRect){ 0, 0, 0, 0 };
}

static int open_ime(void) {
    SceImeParam param;
    sceImeParamInit(&param);
    param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
    param.type = SCE_IME_TYPE_DEFAULT;
    param.work = work;
    param.handler = handler;
    param.maxTextLength = MAX_TEXT;
    param.inputTextBuffer = text;
    param.enterLabel = SCE_IME_ENTER_LABEL_DEFAULT;
    return sceImeOpen(&param);
}

// Prints how many events reached the handler during a set call, then waits for one from
// sceImeUpdate calls and prints it
static void print_events_after(int during_call) {
    PRINT("events during the call", during_call);
    reset_events();
    TEST_WAIT_FOR((sceImeUpdate(), events > 0));
    PRINT("an event after it", events > 0);
    if (events == 0)
        return;
    PRINT("its ID", first_id);
    if (first_id == SCE_IME_EVENT_UPDATE_CARET)
        PRINT("its caret index", first_caret);
    if (first_id == SCE_IME_EVENT_CHANGE_SIZE) {
        PRINT("its rect x", first_rect.x);
        PRINT("its rect y", first_rect.y);
        PRINT("its rect width", first_rect.width);
        PRINT("its rect height", first_rect.height);
    }
}

static void set_caret(const char *name, SceUInt32 index) {
    SceImeCaret caret = { .x = 0, .y = 0, .height = 0, .index = index };
    reset_events();
    PRINT(name, sceImeSetCaret(&caret));
    print_events_after(events);
}

int main(void) {
    PRINT("load the IME module", sceSysmoduleLoadModule(SCE_SYSMODULE_IME));
    reset_events();
    PRINT("open", open_ime());
    TEST_WAIT_FOR((sceImeUpdate(), events > 0));
    PRINT("the open event", events > 0 && first_id == SCE_IME_EVENT_OPEN);

    set_caret("set the caret to index 0", 0);
    set_caret("set the caret to index 5", 5);

    SceImePreeditGeometry preedit = { .x = 10, .y = 20, .height = 30 };
    reset_events();
    PRINT("set the preedit geometry", sceImeSetPreeditGeometry(&preedit));
    print_events_after(events);

    PRINT("close", sceImeClose());
    test_exit();
    return 0;
}
