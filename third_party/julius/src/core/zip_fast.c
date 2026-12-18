/*
 * This project's addition to Julius's zip.c (third_party/julius/README.md). Licensed under the GNU Affero General
 * Public License v3.0, as the rest of this project (see LICENSE in the project root).
 *
 * A faster compressor for the PKWARE DCL "implode" format of Julius's zip.c. zip.c's own search tries every earlier
 * place with the same first two bytes, from the oldest; on a city's save data that takes most of a second. Here only
 * a few of the newest places are tried, which is many times faster for a slightly larger output. The bit writer and
 * its tables are zip.c's, so the stream is the one zip_decompress and the games read.
 *
 * zip.c is included here rather than compiled on its own: its bit writer is static. This file is the one compiled
 * (it gives zip_compress and zip_decompress too), so there is one copy of each.
 */
#include "core/zip.c"
#include "core/zip_fast.h"

enum {
    FAST_WINDOW = 4096, /* positions kept in the chain: one more than the farthest distance used */
    FAST_MAX_LENGTH = 516,
    FAST_HASH = 65536, /* the first two bytes exactly */
};

struct fast_state {
    int32_t head[FAST_HASH]; /* the newest position starting with these two bytes, or -1 */
    int32_t prev[FAST_WINDOW]; /* the position before it with the same two bytes */
    struct pk_comp_buffer buf;
};

static void fast_insert(struct fast_state *s, const uint8_t *in, int length, int pos)
{
    if (pos + 1 >= length) {
        return;
    }
    int key = in[pos] | (in[pos + 1] << 8);
    s->prev[pos & (FAST_WINDOW - 1)] = s->head[key];
    s->head[key] = pos;
}

/* The longest earlier copy of the bytes at pos among max_candidates places (0: none); *offset is the distance - 1. */
static int fast_find(const struct fast_state *s, const uint8_t *in, int length, int pos, int max_candidates,
                     int *offset)
{
    if (pos + 1 >= length) {
        return 0;
    }
    int candidate = s->head[in[pos] | (in[pos + 1] << 8)];
    int best = 0;
    int best_offset = 0;
    int limit = length - pos < FAST_MAX_LENGTH ? length - pos : FAST_MAX_LENGTH;
    int left = max_candidates;
    /* A distance of at most 4,095, as zip.c's own search: the place pos - 4,096 is never used. */
    while (candidate >= 0 && pos - candidate < FAST_WINDOW && left-- > 0) {
        if (best < 2 || in[candidate + best] == in[pos + best]) {
            int l = 2;
            while (l < limit && in[candidate + l] == in[pos + l]) {
                l++;
            }
            int d = pos - candidate - 1;
            /* A copy of 2 bytes has only 8 bits of distance. */
            if (l > best && !(l == 2 && d >= 256)) {
                best = l;
                best_offset = d;
                if (l >= limit) {
                    break;
                }
            }
        }
        int next = s->prev[candidate & (FAST_WINDOW - 1)];
        if (next >= candidate) {
            break; /* the slot was taken by a newer position */
        }
        candidate = next;
    }
    *offset = best_offset;
    return best;
}

static void fast_data(struct fast_state *s, const uint8_t *in, int length, int max_candidates)
{
    struct pk_comp_buffer *buf = &s->buf;
    for (int i = 0; i < FAST_HASH; i++) {
        s->head[i] = -1;
    }
    /* The stream's two header bytes, as pk_implode_data writes them: binary literals, the dictionary size. */
    buf->output_data[0] = 0;
    buf->output_data[1] = (uint8_t) buf->window_size;
    buf->output_ptr = 2;
    buf->current_output_bits_used = 0;
    int pos = 0;
    while (pos < length) {
        int offset = 0;
        int l = fast_find(s, in, length, pos, max_candidates, &offset);
        if (l >= 2) {
            struct pk_copy_length_offset copy = {l, (uint16_t) offset};
#ifdef ZIP_FAST_TRACE_COPY
            ZIP_FAST_TRACE_COPY(l, offset); /* an offline test's check of every copy written */
#endif
            pk_implode_write_copy_length_offset(buf, copy);
            for (int k = 0; k < l; k++) {
                fast_insert(s, in, length, pos + k);
            }
            pos += l;
        } else {
            pk_implode_write_bits(buf, buf->codeword_bits[in[pos]], buf->codeword_values[in[pos]]);
            fast_insert(s, in, length, pos);
            pos++;
        }
        if (buf->token->stop) {
            return; /* the output is full: no need to go on */
        }
    }
    pk_implode_write_bits(buf, buf->codeword_bits[PK_EOF], buf->codeword_values[PK_EOF]);
    if (buf->current_output_bits_used) {
        buf->output_ptr++;
    }
    buf->output_func(buf->output_data, buf->output_ptr, buf->token);
}

int zip_compress_fast(const void *input_buffer, int input_length, void *output_buffer, int *output_length,
                      int max_candidates)
{
    if (input_length < 0 || !output_length || *output_length < 0 || max_candidates < 1) {
        return 0;
    }
    struct fast_state *s = (struct fast_state *) malloc(sizeof(struct fast_state));
    if (!s) {
        return 0;
    }
    struct pk_token token;
    memset(s, 0, sizeof(struct fast_state));
    memset(&token, 0, sizeof(struct pk_token));
    token.input_data = (const uint8_t *) input_buffer;
    token.input_length = input_length;
    token.output_data = (uint8_t *) output_buffer;
    token.output_length = *output_length;

    /* The same tables as pk_implode with a 4 KB dictionary. */
    struct pk_comp_buffer *buf = &s->buf;
    buf->output_func = zip_output_func;
    buf->token = &token;
    buf->dictionary_size = 4096;
    buf->window_size = 6;
    buf->copy_offset_extra_mask = 0x3f;
    for (int i = 0; i < 256; i++) {
        buf->codeword_bits[i] = 9;
        buf->codeword_values[i] = (uint16_t) (i << 1);
    }
    int code_index = 256;
    for (int copy = 0; copy < 16; copy++) {
        int base_bits = pk_copy_length_base_bits[copy];
        int extra_bits = pk_copy_length_extra_bits[copy];
        int base_code = pk_copy_length_base_code[copy];
        int max = 1 << extra_bits;
        for (int i = 0; i < max; i++) {
            buf->codeword_bits[code_index] = (uint8_t) (1 + base_bits + extra_bits);
            buf->codeword_values[code_index] = (uint16_t) (1 | (base_code << 1) | (i << (base_bits + 1)));
            code_index++;
        }
    }

    fast_data(s, (const uint8_t *) input_buffer, input_length, max_candidates);
    int ok = !token.stop;
    if (ok) {
        *output_length = token.output_ptr;
    }
    free(s);
    return ok;
}
