/*
 * From Julius (https://github.com/bvschaik/julius), commit 34d1ecd54befb845c0139b371fa8a0438210dac1,
 * file src/core/zip.h. Copyright (C) the Julius contributors.
 * Licensed under the GNU Affero General Public License v3.0 (see LICENSE in the project root).
 * The original file has no copyright header of its own; this notice is the only change
 * (third_party/julius/README.md).
 */
#ifndef CORE_ZIP_H
#define CORE_ZIP_H

/**
 * @file
 * Compression functions.
 */

/**
 * Compresses the input buffer.
 * @param input_buffer Input buffer to compress
 * @param input_length Length of input buffer
 * @param output_buffer Output buffer to write the compressed data to
 * @param output_length IN: available length of the output buffer, OUT: written bytes
 * @return boolean true on success, false on error
 */
int zip_compress(const void *input_buffer, int input_length, void *output_buffer, int *output_length);

/**
 * Decompresses the input buffer
 * @param input_buffer Inputbuffer to decompress
 * @param input_length Length of the input buffer
 * @param output_buffer Output buffer to write decompressed data to
 * @param output_length IN: available length of the output buffer, OUT: written bytes
 * @return boolean true on success, false on error
 */
int zip_decompress(const void *input_buffer, int input_length, void *output_buffer, int *output_length);

#endif // CORE_ZIP_H
