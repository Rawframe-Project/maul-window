// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The frame's caption (caption.h), pixel for pixel against the drawing
// it replaced, kept here as the reference: every pixel of each caption
// tested, its glyphs' edges among them, in both themes' palettes and one
// of colors not opaque; at scales 1 to 3; with no button under the
// pointer and each one; for a normal and a maximized window; and at
// widths narrower than the buttons, as wide, one wider, and wide. A
// caption of no size, or of buttons of no size, draws nothing.

#include "caption.h"
#include "test_harness.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MWIN_FRAME_CAPTION 28
#define GLYPH              10
#define MAX_WIDTH          1280
#define MAX_SCALE          3

enum
{
    buttonClose = mwin_captionClose,
    buttonMaximize = mwin_captionMaximize,
    BUTTONS = mwin_captionButtons,
};

typedef mwinCaptionPalette Palette;

// The reference: the caption as the Wayland frame drew it before, each
// pixel on its own.

// The distance from a point to a segment.
static float SegmentDistance(float x, float y, float ax, float ay, float bx, float by)
{
    float dx = bx - ax;
    float dy = by - ay;
    float t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    float ex = x - (ax + t * dx);
    float ey = y - (ay + t * dy);
    return sqrtf(ex * ex + ey * ey);
}

// The distance from a point to the outline of a square centered at the
// origin.
static float SquareDistance(float x, float y, float half)
{
    return fabsf(fmaxf(fabsf(x) - half, fabsf(y) - half));
}

// How much of a pixel a button's glyph covers, from its center in the
// glyph's units, for a line half a unit thick.
static float Coverage(int button, bool maximized, float x, float y, float pixel)
{
    float half = GLYPH / 2.0f;
    float distance = 0.0f;
    switch (button)
    {
    case buttonClose:
        distance = fminf(SegmentDistance(x, y, -half, -half, half, half),
                         SegmentDistance(x, y, -half, half, half, -half));
        break;
    case buttonMaximize:
        // Restoring shows two squares, one behind the other.
        distance = maximized ? fminf(SquareDistance(x + 1.5f, y - 1.5f, half - 1.5f),
                                     SquareDistance(x - 1.5f, y + 1.5f, half - 1.5f))
                             : SquareDistance(x, y, half);
        break;
    default:
        distance = SegmentDistance(x, y, -half, 0.0f, half, 0.0f);
        break;
    }
    float coverage = (0.5f + pixel / 2.0f - distance) / pixel;
    return coverage < 0.0f ? 0.0f : (coverage > 1.0f ? 1.0f : coverage);
}

static uint32_t Blend(uint32_t under, uint32_t over, float amount)
{
    uint32_t result = 0xFF000000u;
    for (int shift = 0; shift < 24; shift += 8)
    {
        float a = (float)((under >> shift) & 0xFFu);
        float b = (float)((over >> shift) & 0xFFu);
        result |= (uint32_t)lroundf(a + (b - a) * amount) << shift;
    }
    return result;
}

// Draws the caption: its background and, from the right, the close,
// maximize and minimize buttons.
static void DrawCaption(uint32_t* pixels, int32_t width, int32_t height, int32_t scale,
                        const Palette* palette, int hover, bool maximized)
{
    int32_t size = MWIN_FRAME_CAPTION * scale;
    for (int32_t y = 0; y < height; y++)
    {
        for (int32_t x = 0; x < width; x++)
        {
            int32_t button = (width - 1 - x) / size;
            uint32_t color = palette->background;
            if (button >= BUTTONS)
            {
                pixels[y * width + x] = color;
                continue;
            }
            bool closeHover = button == buttonClose && hover == buttonClose;
            color = button == hover ? (closeHover ? palette->closeHover : palette->hover) : color;
            float cx = (float)(width - button * size) - (float)size / 2.0f;
            float gx = ((float)x + 0.5f - cx) / (float)scale;
            float gy = ((float)y + 0.5f - (float)height / 2.0f) / (float)scale;
            float cover = Coverage(button, maximized, gx, gy, 1.0f / (float)scale);
            uint32_t glyph = closeHover ? palette->closeGlyph : palette->glyph;
            pixels[y * width + x] = Blend(color, glyph, cover);
        }
    }
}

static const Palette s_palettes[] = {
    {0xFFEBEBEBu, 0xFF2E2E2Eu, 0xFFD4D4D4u, 0xFFC42B1Cu, 0xFFFFFFFFu},
    {0xFF2B2B2Bu, 0xFFE6E6E6u, 0xFF454545u, 0xFFC42B1Cu, 0xFFFFFFFFu},
    // Not opaque: the background kept as given, the buttons made opaque.
    {0x80102030u, 0x40F0E0D0u, 0x00445566u, 0x7F010203u, 0x01FEFDFCu},
};

static uint32_t s_expected[MAX_WIDTH * MWIN_FRAME_CAPTION * MAX_SCALE * MAX_SCALE];
static uint32_t s_drawn[MAX_WIDTH * MWIN_FRAME_CAPTION * MAX_SCALE * MAX_SCALE];

static void CheckSame(void)
{
    static const int32_t widths[] = {1, 50, 83, 84, 85, 640, 1280};
    static const int hovers[] = {-1, buttonClose, buttonMaximize, mwin_captionMinimize};
    int cases = 0;
    int same = 0;
    for (size_t p = 0; p < sizeof(s_palettes) / sizeof(s_palettes[0]); p++)
    {
        for (int32_t scale = 1; scale <= MAX_SCALE; scale++)
        {
            for (size_t w = 0; w < sizeof(widths) / sizeof(widths[0]); w++)
            {
                for (size_t h = 0; h < sizeof(hovers) / sizeof(hovers[0]); h++)
                {
                    for (int maximized = 0; maximized < 2; maximized++)
                    {
                        // Pixels, not units: a button is 28 units wide.
                        int32_t width = widths[w] * scale;
                        int32_t height = MWIN_FRAME_CAPTION * scale;
                        size_t bytes = (size_t)width * (size_t)height * 4u;
                        memset(s_expected, 0xA5, bytes);
                        memset(s_drawn, 0x5A, bytes);
                        DrawCaption(s_expected, width, height, scale, &s_palettes[p], hovers[h],
                                    maximized != 0);
                        mwinDrawCaption(s_drawn, width, height, scale, MWIN_FRAME_CAPTION * scale,
                                        &s_palettes[p], hovers[h], maximized != 0);
                        cases += 1;
                        same += memcmp(s_expected, s_drawn, bytes) == 0;
                    }
                }
            }
        }
    }
    CHECK(same == cases, "every caption the same, pixel for pixel, as the reference draws it");
}

static void CheckEmpty(void)
{
    uint32_t pixels[4] = {1, 2, 3, 4};
    mwinDrawCaption(pixels, 0, 2, 1, 28, &s_palettes[0], -1, false);
    mwinDrawCaption(pixels, 2, 0, 1, 28, &s_palettes[0], -1, false);
    mwinDrawCaption(pixels, 2, 2, 1, 0, &s_palettes[0], -1, false);
    mwinDrawCaption(pixels, 2, 2, 0, 28, &s_palettes[0], -1, false);
    CHECK(pixels[0] == 1 && pixels[1] == 2 && pixels[2] == 3 && pixels[3] == 4,
          "a caption or buttons of no size draw nothing");
}

int main(void)
{
    CheckSame();
    CheckEmpty();
    return s_failures == 0 ? 0 : 1;
}
