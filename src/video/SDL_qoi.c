/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"

/*
   Code to load surfaces in Quite OK Image (QOI) format.
*/

#include "SDL_pixels_c.h"
#include "SDL_surface_c.h"

bool SDL_IsQOI(SDL_IOStream *src)
{
    Sint64 start;
    bool is_QOI;
    Uint8 magic[4];

    if (!src) {
        return false;
    }

    start = SDL_TellIO(src);
    is_QOI = false;
    if (SDL_ReadIO(src, magic, sizeof(magic)) == sizeof(magic)) {
        if (magic[0] == 'q' &&
            magic[1] == 'o' &&
            magic[2] == 'i' &&
            magic[3] == 'f') {
            is_QOI = true;
        }
    }
    SDL_SeekIO(src, start, SDL_IO_SEEK_SET);
    return is_QOI;
}

typedef struct PIXEL {
    uint8_t r, g, b, a;
} PIXEL;

static SDL_Surface *SDL_LoadQOI_IO_IMPL(SDL_IOStream *src)
{
    SDL_Surface* surface = NULL;
    uint32_t width, height;
    uint8_t channels, colorspace;

    PIXEL prev = {
        .r = 0,
        .g = 0,
        .b = 0,
        .a = 255,
    };
    PIXEL index[64] = {0};
    uint64_t pixel_count = 0;
    uint64_t pixel_total = 0;

    // src has already been validated
    SDL_TellIO(src);
    if (SDL_SeekIO(src, 4, SDL_IO_SEEK_SET) != 4) {
        SDL_SetError("Error when skipping magic number \"qoif\"");
        return NULL;
    } 

    // Le curseur est déjà positionné après le magic "qoif" grâce à SDL_IsQOI
    if (!SDL_ReadU32BE(src, &width) ||
        !SDL_ReadU32BE(src, &height) ||
        !SDL_ReadU8(src, &channels) ||
        !SDL_ReadU8(src, &colorspace)) {
        SDL_SetError("Error when reading QOI header");
        return NULL;
    }

    SDL_Log("QOI: %dx%d, channels=%d, colorspace=%d", width, height, channels, colorspace);

    surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        return NULL;
    }

    pixel_total = (uint64_t)width * height;
    PIXEL *pixels = (PIXEL *)surface->pixels;

    uint8_t byte, byte2;
    size_t hash;
    uint8_t idx; 
    uint8_t run; 
    
    while (pixel_count < pixel_total) { 
        if (SDL_ReadU8(src, &byte) != 1) {
            SDL_SetError("Premature end of QOI stream");
            SDL_DestroySurface(surface);
            return NULL;
        }

        if (byte == 0xFE) { // QOI_OP_RGB
            SDL_ReadU8(src, &prev.r);
            SDL_ReadU8(src, &prev.g);
            SDL_ReadU8(src, &prev.b);

        } else if (byte == 0xFF) { // QOI_OP_RGBA
            SDL_ReadU8(src, &prev.r);
            SDL_ReadU8(src, &prev.g);
            SDL_ReadU8(src, &prev.b);
            SDL_ReadU8(src, &prev.a);

        } else if ((byte & 0xC0) == 0x00) { // QOI_OP_INDEX
            idx = byte & 0x3F;
            prev = index[idx];
            pixels[pixel_count++] = prev;
            continue; 

        } else if ((byte & 0xC0) == 0x40) { // QOI_OP_DIFF
            prev.r += ((byte >> 4) & 0x03) - 2;
            prev.g += ((byte >> 2) & 0x03) - 2;
            prev.b += ( byte       & 0x03) - 2;

        } else if ((byte & 0xC0) == 0x80) { // QOI_OP_LUMA
            SDL_ReadU8(src, &byte2);
            uint8_t dg = (byte & 0x3F) - 32;
            prev.r += dg + (((byte2 >> 4) & 0x0F) - 8);
            prev.g += dg;
            prev.b += dg + (( byte2       & 0x0F) - 8);

        } else if ((byte & 0xC0) == 0xC0) { // QOI_OP_RUN
            run = (byte & 0x3F) + 1;
            if (pixel_count + run > pixel_total) {
                SDL_SetError("Overflow of number of RUN chunks");
                SDL_DestroySurface(surface);
                return NULL;
            }
            for (uint8_t i = 0; i < run; i++) {
                pixels[pixel_count++] = prev;
            }
            continue;
        }

        hash = (prev.r * 3 + prev.g * 5 + prev.b * 7 + prev.a * 11) % 64;
        index[hash] = prev;

        pixels[pixel_count++] = prev;
    }

    return surface;
}

SDL_Surface *SDL_LoadQOI_IO(SDL_IOStream *src, bool closeio)
{
    SDL_Surface *surface = NULL;

    CHECK_PARAM(!src) {
        SDL_InvalidParamError("src");
        goto done;
    }

    if (!SDL_IsQOI(src)) {
        SDL_SetError("File is not a QOI file");
        goto done;
    }

    surface = SDL_LoadQOI_IO_IMPL(src);

done:
    if (src && closeio) {
        SDL_CloseIO(src);
    }
    return surface;
}

SDL_Surface *SDL_LoadQOI(const char *file)
{
    SDL_IOStream *stream = SDL_IOFromFile(file, "rb");
    if (!stream) {
        return NULL;
    }

    return SDL_LoadQOI_IO(stream, true);
}