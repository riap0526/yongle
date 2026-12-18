/* The faster PKWARE compressor (third_party/julius/src/core/zip_fast.c) for test_autosave, with every copy it writes
 * reported to the test, which checks it uses only codes the games' own compressor writes. */
void test_autosave_copy(int length, int offset);
#define ZIP_FAST_TRACE_COPY(length, offset) test_autosave_copy(length, offset)
#include "core/zip_fast.c"
