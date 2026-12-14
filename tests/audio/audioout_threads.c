// One audio output port used from several threads: the config each thread reads, and whether each
// thread's output is played, before and after another thread changes the port's config. A thread
// that output to the port before the change outputs again after it, and so does a thread that never
// used the port. Each thread outputs three buffers in a row once the port has drained: they take at
// least the time of one and a half buffers only if they are played, as each output waits for the
// buffer before it. Every buffer is silence.
//
// On a PS Vita on firmware 3.65 the config belongs to the port: every thread reads the same length,
// frequency and mode, and the change one thread makes, the others read. Every output of every
// thread returns the port's length at that time and is played, before the change and after it,
// whichever thread made it. The samples left to play read 0 right after an output.
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define LEN_A 256
#define LEN_B 512

static short silence[LEN_B * 2];
static int port;

// Waits up to a second for the port to have no samples left to play
static int drain(void) {
    for (int i = 0; i < 1000; i++) {
        if (sceAudioOutGetRestSample(port) == 0)
            return 1;
        sceKernelDelayThread(1000);
    }
    return 0;
}

static void print_config(const char *who) {
    PRINTF(sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_LEN), "%s: length", who);
    PRINTF(sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_FREQ), "%s: frequency", who);
    PRINTF(sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_MODE), "%s: mode", who);
}

// len and freq are the port's config, which the caller knows
static void output(const char *who, int len, int freq) {
    PRINTF(drain(), "%s: the port drained before the output", who);
    const SceInt64 start = sceKernelGetProcessTimeWide();
    const int first_output = sceAudioOutOutput(port, silence);
    const int samples_left = sceAudioOutGetRestSample(port);
    sceAudioOutOutput(port, silence);
    sceAudioOutOutput(port, silence);
    const SceInt64 took = sceKernelGetProcessTimeWide() - start;
    PRINTF(first_output, "%s: output", who);
    PRINTF(samples_left, "%s: samples left to play after it", who);
    PRINTF(took >= (SceInt64)len * 1500000 / freq, "%s: three outputs took the time of one and a half buffers", who);
    PRINTF(sceAudioOutOutput(port, NULL), "%s: output of NULL to wait for them", who);
}

// The second thread runs the step main asks for, then tells main it's done
static SceUID go_sema, done_sema;
static volatile int step;

static int second_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        sceKernelWaitSema(go_sema, 1, NULL);
        switch (step) {
        case 1:
            print_config("second thread, before the change");
            output("second thread, before the change", LEN_A, 48000);
            break;
        case 2:
            print_config("second thread, after main changed it");
            output("second thread, after main changed it", LEN_B, 44100);
            break;
        case 3:
            PRINT("second thread: set the config back to 256 samples, 48 kHz, stereo",
                  sceAudioOutSetConfig(port, LEN_A, 48000, SCE_AUDIO_OUT_MODE_STEREO));
            print_config("second thread, after it changed it back");
            output("second thread, after it changed it back", LEN_A, 48000);
            break;
        default:
            sceKernelSignalSema(done_sema, 1);
            return 0;
        }
        sceKernelSignalSema(done_sema, 1);
    }
}

static void run_step(int n) {
    step = n;
    sceKernelSignalSema(go_sema, 1);
    sceKernelWaitSema(done_sema, 1, NULL);
}

static int third_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    print_config("a new thread, after main changed it");
    output("a new thread, after main changed it", LEN_B, 44100);
    return 0;
}

int main(void) {
    port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, LEN_A, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    PRINT("open a bgm port with 256 samples, 48 kHz, stereo", port >= 0);
    if (port < 0) {
        test_exit();
        return 0;
    }

    go_sema = sceKernelCreateSema("go", 0, 0, 1, NULL);
    done_sema = sceKernelCreateSema("done", 0, 0, 1, NULL);
    const SceUID second = sceKernelCreateThread("second", second_thread, 0x10000100, 0x4000, 0, 0, NULL);
    sceKernelStartThread(second, 0, NULL);

    // Before any change, from both threads
    print_config("main, before the change");
    output("main, before the change", LEN_A, 48000);
    run_step(1);

    // Main changes the config, then each thread outputs
    PRINT("main: set the config to 512 samples, 44.1 kHz, mono", sceAudioOutSetConfig(port, LEN_B, 44100, SCE_AUDIO_OUT_MODE_MONO));
    print_config("main, after it changed it");
    output("main, after it changed it", LEN_B, 44100);
    run_step(2);
    const SceUID third = sceKernelCreateThread("third", third_thread, 0x10000100, 0x4000, 0, 0, NULL);
    sceKernelStartThread(third, 0, NULL);
    sceKernelWaitThreadEnd(third, NULL, NULL);
    sceKernelDeleteThread(third);

    // The second thread changes it back, then main outputs
    run_step(3);
    print_config("main, after the second thread changed it back");
    output("main, after the second thread changed it back", LEN_A, 48000);

    run_step(0);
    sceKernelWaitThreadEnd(second, NULL, NULL);
    sceKernelDeleteThread(second);
    sceKernelDeleteSema(go_sema);
    sceKernelDeleteSema(done_sema);
    PRINT("release the port", sceAudioOutReleasePort(port));
    test_exit();
    return 0;
}
