// MIT License

// Copyright (c) 2021 Vadim Grigoruk @nesbox // grigoruk@gmail.com
// Copyright (c) 2022 bzt png chunk stuff

// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:

// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.

// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "png.h"
#include "defines.h"

#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <setjmp.h>
#include <png.h>
#include "tic_assert.h"

#define EXTRA_CHUNK ((png_const_bytep) "caRt")
#define RGBA_SIZE   sizeof(u32)

png_buffer png_create(s32 size)
{
    return (png_buffer){malloc(size), size};
}

typedef struct
{
    png_buffer buffer;
    size_t pos;
} PngStream;

static void pngReadCallback(png_structp png, png_bytep out, png_size_t size)
{
    PngStream* stream = png_get_io_ptr(png);

    if(size > (size_t)stream->buffer.size - stream->pos)
        png_error(png, "unexpected end of PNG");

    memcpy(out, stream->buffer.data + stream->pos, size);
    stream->pos += size;
}

static void copyChunk(png_unknown_chunkp unknown, png_buffer* out)
{
    out->size = (s32)unknown->size;
    out->data = (u8*)malloc((size_t)out->size);
    if(out->data)
        memcpy(out->data, unknown->data, (size_t)out->size);
    else
        out->size = 0;
}

static void takeChunk(png_unknown_chunkp unknowns, int count, const char* name, png_buffer* out)
{
    if(!name || !out)
        return;

    for(int i = 0; i < count; i++)
        if(!memcmp(unknowns[i].name, name, 5))
        {
            copyChunk(&unknowns[i], out);
            return;
        }
}

png_img png_read(png_buffer buf, png_buffer* cart)
{
    return png_read_extra(buf, cart, NULL, NULL);
}

png_img png_read_extra(png_buffer buf, png_buffer* cart, const char* name, png_buffer* extra)
{
    png_img res = {0};

    if(!buf.data || buf.size < 8 || png_sig_cmp(buf.data, 0, 8) != 0)
        return res;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);

    if(!png)
        return res;

    png_infop info = png_create_info_struct(png);

    if(!info)
    {
        png_destroy_read_struct(&png, NULL, NULL);
        return res;
    }

    PngStream stream = {.buffer = buf};
    png_rgba* volatile pixels = NULL;
    png_bytep* volatile rows = NULL;

    // A broken file ends the read here instead of aborting inside libpng.
    if(setjmp(png_jmpbuf(png)))
    {
        free((void*)pixels);
        free((void*)rows);
        png_destroy_read_struct(&png, &info, NULL);
        return (png_img){0};
    }

    png_set_read_fn(png, &stream, pngReadCallback);
    png_read_info(png, info);

    res.width = png_get_image_width(png, info);
    res.height = png_get_image_height(png, info);
    s32 colorType = png_get_color_type(png, info);
    s32 bitDepth = png_get_bit_depth(png, info);

    if(bitDepth == 16)
        png_set_strip_16(png);

    if(colorType == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);

    // PNG_COLOR_TYPE_GRAY_ALPHA is always 8 or 16bit depth.
    if(colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
        png_set_expand_gray_1_2_4_to_8(png);

    if(png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);

    // These colorType don't have an alpha channel then fill it with 0xff.
    if(colorType == PNG_COLOR_TYPE_RGB ||
       colorType == PNG_COLOR_TYPE_GRAY ||
       colorType == PNG_COLOR_TYPE_PALETTE)
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);

    if(colorType == PNG_COLOR_TYPE_GRAY ||
       colorType == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);

    png_read_update_info(png, info);

    const size_t width = (size_t)res.width;
    const size_t height = (size_t)res.height;

    if(res.width <= 0 || res.height <= 0 ||
       width > SIZE_MAX / sizeof(png_rgba) / height ||
       height > SIZE_MAX / sizeof(png_bytep))
        png_error(png, "PNG dimensions too large");

    pixels = malloc(width * height * sizeof(png_rgba));
    rows = (png_bytep*)malloc(sizeof(png_bytep) * height);

    if(!pixels || !rows)
        png_error(png, "out of memory");

    res.data = (u8*)pixels;

    for(s32 i = 0; i < res.height; i++)
        rows[i] = res.data + res.width * i * RGBA_SIZE;

    png_read_image(png, rows);

    free((void*)rows);
    rows = NULL;

    // Read in cartridge data from chunk if possible. A sheet export asks for
    // its own private chunk in the same pass.
    const bool wantExtra = name && extra && strlen(name) == 4;

    if(cart || wantExtra)
    {
        png_unknown_chunkp unknowns = NULL;
        int num_unknowns;

        if(cart)
            png_set_keep_unknown_chunks(png, PNG_HANDLE_CHUNK_ALWAYS, EXTRA_CHUNK, 1);
        if(wantExtra)
            png_set_keep_unknown_chunks(png, PNG_HANDLE_CHUNK_ALWAYS, (png_const_bytep)name, 1);

        png_read_end(png, info);
        num_unknowns = png_get_unknown_chunks(png, info, &unknowns);
        takeChunk(unknowns, num_unknowns, (const char*)EXTRA_CHUNK, cart);
        if(wantExtra)
            takeChunk(unknowns, num_unknowns, name, extra);
    }

    png_destroy_read_struct(&png, &info, NULL);
    return res;
}

static void pngWriteCallback(png_structp png, png_bytep data, png_size_t size)
{
    PngStream* stream = png_get_io_ptr(png);

    stream->buffer.size += (u32)size;

    stream->buffer.data = realloc(stream->buffer.data, stream->buffer.size);
    memcpy(stream->buffer.data + stream->pos, data, size);
    stream->pos += size;
}

static void pngFlushCallback(png_structp png)
{
    (void)png;
}

png_buffer png_write(png_img src, png_buffer cart)
{
    return png_write_extra(src, cart, NULL, (png_buffer){0});
}

png_buffer png_write_extra(png_img src, png_buffer cart, const char* name, png_buffer extra)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png_create_info_struct(png);

    PngStream stream = {0};
    png_set_write_fn(png, &stream, pngWriteCallback, pngFlushCallback);

    // Output is 8bit depth, RGBA format.
    png_set_IHDR(
        png,
        info,
        src.width, src.height,
        8,
        PNG_COLOR_TYPE_RGBA,
        PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_DEFAULT,
        PNG_FILTER_TYPE_DEFAULT);

    // Save cartridge data in a chunk too. This supports bigger cartridges than steganography.
    // A sheet export adds its own private chunk the same way.
    {
        png_unknown_chunk unknowns[2] = {0};
        int count = 0;

        if(cart.data && cart.size > 0 && cart.size <= 0x7fffff)
        {
            memcpy(unknowns[count].name, EXTRA_CHUNK, 5);
            unknowns[count].data = cart.data;
            unknowns[count].size = cart.size;
            unknowns[count].location = PNG_AFTER_IDAT;
            count++;
        }

        if(name && strlen(name) == 4 && extra.data && extra.size > 0 && extra.size <= 0x7fffff)
        {
            memcpy(unknowns[count].name, name, 5);
            unknowns[count].data = extra.data;
            unknowns[count].size = extra.size;
            unknowns[count].location = PNG_AFTER_IDAT;
            count++;
        }

        if(count)
        {
            png_set_unknown_chunks(png, info, unknowns, count);
            for(int i = 0; i < count; i++)
                png_set_keep_unknown_chunks(png, PNG_HANDLE_CHUNK_ALWAYS, unknowns[i].name, 1);
        }
    }

    png_write_info(png, info);

    png_bytep* rows = malloc(sizeof(png_bytep) * src.height);
    for(s32 i = 0; i < src.height; i++)
        rows[i] = src.data + src.width * i * RGBA_SIZE;

    png_write_image(png, rows);
    png_write_end(png, info);

    png_destroy_write_struct(&png, &info);

    free(rows);

    return stream.buffer;
}

typedef union
{
    struct
    {
        u32 bits : 8;
        u32 size : 24;
    };

    u8 data[RGBA_SIZE];
} Header;

static_assert(sizeof(Header) == RGBA_SIZE, "header_size");

#define BITS_IN_BYTE 8
#define HEADER_BITS  4
#define HEADER_SIZE  (sizeof(Header) * BITS_IN_BYTE / HEADER_BITS)

static inline void bitcpy(u8* dst, u32 to, const u8* src, u32 from, u32 size)
{
    for(u32 i = 0; i < size; i++, to++, from++)
        BITCHECK(src[from >> 3], from & 7)
    ? _BITSET(dst[to >> 3], to & 7)
    : _BITCLEAR(dst[to >> 3], to & 7);
}

static inline s32 ceildiv(s32 a, s32 b)
{
    return (a + b - 1) / b;
}

png_buffer png_encode(png_buffer cover, png_buffer cart)
{
    png_img png = png_read(cover, NULL);

    if(!png.data)
        return (png_buffer){0};

    const s32 cartBits = cart.size * BITS_IN_BYTE;
    const s32 coverSize = png.width * png.height * RGBA_SIZE - HEADER_SIZE;
    Header header = {.bits = CLAMP(ceildiv(cartBits, coverSize), 1, BITS_IN_BYTE), .size = cart.size};

    // only save with steganography if there are enough pixels for the size of the cartidge
    if(coverSize >= cartBits)
    {
        for(s32 i = 0; i < (s32)HEADER_SIZE; i++)
            bitcpy(png.data, i << 3, header.data, i * HEADER_BITS, HEADER_BITS);

        u8* dst = png.data + HEADER_SIZE;
        s32 end = ceildiv(cartBits, header.bits);
        for(s32 i = 0; i < end; i++)
            bitcpy(dst, i << 3, cart.data, i * header.bits, header.bits);

        for(s32 i = end; i < coverSize; i++)
            bitcpy(dst, i << 3, (const u8[]){(u8)rand()}, 0, header.bits);
    }

    png_buffer out = png_write(png, cart);

    free(png.data);

    return out;
}

png_buffer png_decode(png_buffer cover)
{
    png_buffer cart = {0};
    png_img png = png_read(cover, &cart);

    // if we have a data from a png chunk, use that
    if(cart.data && cart.size > 0)
    {
        if(png.data)
            free(png.data);
        return cart;
    }

    // otherwise fallback to steganography
    if(png.data)
    {
        Header header = {0};

        for(s32 i = 0; i < (s32)HEADER_SIZE; i++)
            bitcpy(header.data, i * HEADER_BITS, png.data, i << 3, HEADER_BITS);

        if(header.bits > 0 && header.bits <= BITS_IN_BYTE && header.size > 0 && header.size <= png.width * png.height * RGBA_SIZE * header.bits / BITS_IN_BYTE - HEADER_SIZE)
        {
            s32 aligned = header.size + ceildiv(header.size * BITS_IN_BYTE % header.bits, BITS_IN_BYTE);
            png_buffer out = {malloc(aligned), header.size};

            const u8* from = png.data + HEADER_SIZE;
            for(s32 i = 0, end = ceildiv(header.size * BITS_IN_BYTE, header.bits); i < end; i++)
                bitcpy(out.data, i * header.bits, from, i << 3, header.bits);

            free(png.data);

            return out;
        }
    }

    free(png.data);

    return (png_buffer){0};
}
