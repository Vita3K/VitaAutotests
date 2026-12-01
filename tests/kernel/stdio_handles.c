// The standard stream handles. Each of sceKernelGetStdin, sceKernelGetStdout and sceKernelGetStderr is
// called twice, and the test prints whether the two ids are equal, whether the id is valid and whether
// the three streams have different ids. A 0 byte write to stdout comes last.
//
// On a PS Vita TV on firmware 3.65 each of the three streams has a valid id, and a second call
// gives the same id as the first. The three ids differ from each other. The 0 byte write to stdout
// gives 0x00000000, with the id from the first call and with the id from a new call.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>

#include "test.h"

int main(void) {
    const SceUID out1 = sceKernelGetStdout();
    const SceUID out2 = sceKernelGetStdout();
    const SceUID in1 = sceKernelGetStdin();
    const SceUID in2 = sceKernelGetStdin();
    const SceUID err1 = sceKernelGetStderr();
    const SceUID err2 = sceKernelGetStderr();

    PRINT("stdout is valid", out1 >= 0);
    PRINT("stdout twice gives the same id", out1 == out2);
    PRINT("stdin is valid", in1 >= 0);
    PRINT("stdin twice gives the same id", in1 == in2);
    PRINT("stderr is valid", err1 >= 0);
    PRINT("stderr twice gives the same id", err1 == err2);
    PRINT("stdout and stdin differ", out1 != in1);
    PRINT("stdout and stderr differ", out1 != err1);
    PRINT("stdin and stderr differ", in1 != err1);

    PRINT("write 0 bytes to stdout", sceIoWrite(out1, "", 0));
    PRINT("write 0 bytes to stdout again", sceIoWrite(sceKernelGetStdout(), "x", 0));

    test_exit();
    return 0;
}
