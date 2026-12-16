// See zlib_inflate.h. stb_image.h is SDL 3.4.18's copy as it is (it takes SDL's integer types); only its zlib decoder
// is compiled here: no image format, no stdio, no SIMD, no error strings (SDL's copy reports them with SDL_SetError).
#include "core/options/zlib_inflate.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h> // the integer types SDL's copy of stb_image.h uses

#define STB_IMAGE_STATIC
#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

int core_zlib_inflate(const void *in, int inSize, void *out, int outSize)
{
    if (!in || !out || inSize <= 0 || outSize < 0) {
        return -1;
    }
    // SDL's copy leaves out stbi_zlib_decode_buffer; this is its body: the decoder writes into the caller's buffer and
    // is not allowed to grow it (data that says more than outSize bytes is an error, nothing is allocated).
    stbi__zbuf a;
    a.zbuffer = (stbi_uc *)in;
    a.zbuffer_end = (stbi_uc *)in + inSize;
    if (!stbi__do_zlib(&a, (char *)out, outSize, 0, 1)) {
        return -1;
    }
    return (int)(a.zout - a.zout_start);
}
