/*
 * This project's addition to Julius's zip.c (third_party/julius/README.md). Licensed under the GNU Affero General
 * Public License v3.0, as the rest of this project (see LICENSE in the project root).
 */
#ifndef CORE_ZIP_FAST_H
#define CORE_ZIP_FAST_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compresses the input buffer into the same PKWARE DCL "implode" stream as zip_compress (binary literals, 4 KB
 * dictionary), with a faster but shallower search for repeated bytes: at most max_candidates earlier places are
 * tried for each position, newest first. The output is larger than zip_compress's but zip_decompress (and any DCL
 * "explode") reads it. Only codes zip_compress also writes are used: lengths 2..516, distances up to 4,095, and
 * length 2 only for distances up to 256.
 * @param input_buffer Input buffer to compress
 * @param input_length Length of input buffer
 * @param output_buffer Output buffer to write the compressed data to
 * @param output_length IN: available length of the output buffer, OUT: written bytes
 * @param max_candidates Earlier places tried for each position (at least 1)
 * @return boolean true on success, false on error (including an output that does not fit)
 */
int zip_compress_fast(const void *input_buffer, int input_length, void *output_buffer, int *output_length,
                      int max_candidates);

#ifdef __cplusplus
}
#endif

#endif // CORE_ZIP_FAST_H
