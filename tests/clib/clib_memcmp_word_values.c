// The return values of sceClibMemcmp for compares of different lengths and alignments. The cases
// are 8 bytes with a difference in the last word, both ways round, 7 bytes with the difference past
// the count, 6 bytes with the difference in a partial last word, both ways round, 5 bytes, 3 bytes,
// and 8 bytes with a first pointer at an odd address.
//
// On a PS Vita TV on firmware 3.65 a difference in a full aligned last word gives -1 or 1. A
// difference past the count gives 0. A difference in the partial last word of 6 bytes gives
// 0xFFFFEAEC and 0x00001514, the difference of the two bytes as one big endian 16 bit number. 5
// bytes and 3 bytes give 0xFFFFFFEB, the difference of the first differing bytes ('e' minus 'z').
// The compare at an odd address gives 0xFFFFFFEE, the difference of 'h' and 'z'.
#include <psp2/kernel/clib.h>

#include "test.h"

static char A[8] __attribute__((aligned(4))) = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h' };
static char B[8] __attribute__((aligned(4))) = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'z' };
static char C[8] __attribute__((aligned(4))) = { 'a', 'b', 'c', 'd', 'z', 'z', 'z', 'z' };
static char M[16] __attribute__((aligned(4)));

int main(void) {
    // Copy abcdefgh to M + 1, so the compare below starts at a misaligned pointer
    sceClibMemcpy(M + 1, A, 8);

    // A differing full word, in both orders
    PRINT("compare abcdefgh with abcdefgz, 8 bytes", sceClibMemcmp(A, B, 8));
    PRINT("compare abcdefgz with abcdefgh, 8 bytes", sceClibMemcmp(B, A, 8));

    // The differing byte is past the count
    PRINT("compare abcdefgh with abcdefgz, 7 bytes", sceClibMemcmp(A, B, 7));

    // The partial word holds 2 bytes, ef against zz
    PRINT("compare abcdefgh with abcdzzzz, 6 bytes", sceClibMemcmp(A, C, 6));
    PRINT("compare abcdzzzz with abcdefgh, 6 bytes", sceClibMemcmp(C, A, 6));

    // The partial word holds 1 byte, e against z
    PRINT("compare abcdefgh with abcdzzzz, 5 bytes", sceClibMemcmp(A, C, 5));

    // A compare of 3 bytes, efg against zzz, which takes the first differing byte
    PRINT("compare efgh with zzzz, 3 bytes", sceClibMemcmp(A + 4, C + 4, 3));

    // A misaligned pointer, M + 1, compares byte by byte
    PRINT("compare abcdefgh at an odd address with abcdefgz, 8 bytes", sceClibMemcmp(M + 1, B, 8));

    test_exit();
    return 0;
}
