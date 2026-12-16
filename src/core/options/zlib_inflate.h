// zlib decompression of a buffer into a buffer of known size (stb_image's zlib decoder from SDL 3.4.18's source,
// third_party/stb): Emperor's saves are blocks of zlib data. Any thread.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Inflates one zlib stream (with its header) into out (room for outSize bytes). Returns the number of bytes written,
// or -1 when the data is not valid or does not fit.
int core_zlib_inflate(const void *in, int inSize, void *out, int outSize);

#ifdef __cplusplus
}
#endif
