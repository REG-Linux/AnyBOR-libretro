/* AnyBOR modification record: 2026-12-12.
 * Port maintained by retrodiv <retrodiv@proton.me>.
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> (original contributions).
 * These contributions are licensed under BSD-3-Clause; see LICENSE at the root.
 * Upstream code retains its original license and notices.
 * Blend screen, multiply and half rows through the shared row kernels,
 * with results identical to the per-pixel blend functions.
 * See MODIFICATIONS.md and docs/modifications/6391.md
 * at the source repository root. Original notices follow below.
 */

/*
 * OpenBOR - http://www.chronocrash.com
 * -----------------------------------------------------------------------
 * All rights reserved, see LICENSE in OpenBOR root for details.
 *
 * Copyright (c) 2004 - 2014 OpenBOR Team
 */

#include <stdio.h>
#include <string.h>
#include "types.h"
#include "anybor_blend32.h"

unsigned blend_screen32(unsigned color1, unsigned color2);
unsigned blend_multiply32(unsigned color1, unsigned color2);
unsigned blend_half32(unsigned color1, unsigned color2);

/* Row kernel for a native blend function, or none to keep the pixel path.
 * The kernels match the blend tables; the fallback without one swaps channels. */
static int blend32_row_op(u32 (*blendfp)(u32, u32))
{
    if(!OBOR_BLEND32_ROWS) return OBOR_BLEND32_NONE;
    if(blendfp == blend_screen32 && blendtables[BLEND_SCREEN]) return OBOR_BLEND32_SCREEN;
    if(blendfp == blend_multiply32 && blendtables[BLEND_MULTIPLY]) return OBOR_BLEND32_MULTIPLY;
    if(blendfp == blend_half32 && blendtables[BLEND_HALF]) return OBOR_BLEND32_HALF;
    return OBOR_BLEND32_NONE;
}

//with remap, work only under 8bit pixel format
void putscreenx8p32(s_screen *dest, s_screen *src, int x, int y, int key, u32 *remap, u32(*blendfp)(u32, u32))
{
    unsigned char *sp = src->data;
    u32 *dp = (u32 *)dest->data;
    int i;
    int sw = src->width;
    int sh = src->height;
    int dw = dest->width;
    int cw = sw, ch = sh;
    int sox, soy;
    int xmin = useclip ? clipx1 : 0,
        xmax = useclip ? clipx2 : dest->width,
        ymin = useclip ? clipy1 : 0,
        ymax = useclip ? clipy2 : dest->height;

    // Copy anything at all?
    if(x >= xmax)
    {
        return;
    }
    if(sw + x <= xmin)
    {
        return;
    }
    if(y >= ymax)
    {
        return;
    }
    if(sh + y <= ymin)
    {
        return;
    }

    sox = 0;
    soy = 0;

    // Clip?
    if(x < xmin)
    {
        sox = xmin - x;
        cw -= sox;
    }
    if(y < ymin)
    {
        soy = ymin - y;
        ch -= soy;
    }

    if(x + sw > xmax)
    {
        cw -= (x + sw) - xmax;
    }
    if(y + sh > ymax)
    {
        ch -= (y + sh) - ymax;
    }

    if(x < xmin)
    {
        x = xmin;
    }
    if(y < ymin)
    {
        y = ymin;
    }

    sp += (soy * sw + sox);
    dp += (y * dw + x);

    if(!remap)
    {
        remap = (u32 *)src->palette;
    }

    if(!remap)
    {
        return;
    }

    if(blendfp && blend32_row_op(blendfp))
    {
        int op = blend32_row_op(blendfp);
        do
        {
            obor_blend32_row_x8(op, (uint32_t *)dp, sp, (const uint32_t *)remap, cw, key);
            sp += sw;
            dp += dw;
        }
        while(--ch);
    }
    else if(blendfp)
    {
        if(key) // color key, should be slower
        {
            // blend
            do
            {
                i = cw - 1;
                do
                {
                    if(!sp[i])
                    {
                        continue;
                    }
                    dp[i] = blendfp(remap[sp[i]], dp[i]);
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
        else // without colorkey
        {
            // blend
            do
            {
                i = cw - 1;
                do
                {
                    dp[i] = blendfp(remap[sp[i]], dp[i]);
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
    }
    else //without blend
    {
        if(key) // with color key
        {
            // Copy data
            do
            {
                i = cw - 1;
                do
                {
                    if(!sp[i])
                    {
                        continue;
                    }
                    dp[i] = remap[sp[i]];
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
        else // without colorkey
        {
            // Copy data
            do
            {
                //u32pcpy(dp, sp, remap, cw);
                i = cw - 1;
                do
                {
                    dp[i] = remap[sp[i]];
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
    }
}

//32 to 32
void blendscreen32(s_screen *dest, s_screen *src, int x, int y, int key, u32(*blendfp)(u32, u32))
{
    u32 *sp = (u32 *)src->data;
    u32 *dp = (u32 *)dest->data;
    int i;
    int sw = src->width;
    int sh = src->height;
    int dw = dest->width;
    int cw = sw, ch = sh;
    int sox, soy;
    int xmin = useclip ? clipx1 : 0,
        xmax = useclip ? clipx2 : dest->width,
        ymin = useclip ? clipy1 : 0,
        ymax = useclip ? clipy2 : dest->height;

    // Copy anything at all?
    if(x >= xmax)
    {
        return;
    }
    if(sw + x <= xmin)
    {
        return;
    }
    if(y >= ymax)
    {
        return;
    }
    if(sh + y <= ymin)
    {
        return;
    }

    sox = 0;
    soy = 0;

    // Clip?
    if(x < xmin)
    {
        sox = xmin - x;
        cw -= sox;
    }
    if(y < ymin)
    {
        soy = ymin - y;
        ch -= soy;
    }

    if(x + sw > xmax)
    {
        cw -= (x + sw) - xmax;
    }
    if(y + sh > ymax)
    {
        ch -= (y + sh) - ymax;
    }

    if(x < xmin)
    {
        x = xmin;
    }
    if(y < ymin)
    {
        y = ymin;
    }

    sp += (soy * sw + sox);
    dp += (y * dw + x);

    /* Rows are blended in order, so only distinct buffers take the kernel. */
    if(blendfp && src->data != dest->data && blend32_row_op(blendfp))
    {
        int op = blend32_row_op(blendfp);
        do
        {
            obor_blend32_row(op, (uint32_t *)dp, (const uint32_t *)sp, cw, key);
            sp += sw;
            dp += dw;
        }
        while(--ch);
    }
    else if(blendfp)
    {
        if(key) // with colour key
        {
            // Copy data
            do
            {
                i = cw - 1;
                do
                {
                    if(sp[i] == 0)
                    {
                        continue;
                    }
                    dp[i] = blendfp(sp[i], dp[i]);
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
        else //without colour key
        {
            // Copy data
            do
            {
                i = cw - 1;
                do
                {
                    dp[i] = blendfp(sp[i], dp[i]);
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
    }
    else // without blend
    {
        if(key) // with colour key
        {
            // Copy data
            do
            {
                i = cw - 1;
                do
                {
                    if(sp[i] == 0)
                    {
                        continue;
                    }
                    dp[i] = sp[i];
                }
                while(i--);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
        else //without colour key
        {
            // Copy data
            do
            {
                memcpy(dp, sp, cw << 2);
                sp += sw;
                dp += dw;
            }
            while(--ch);
        }
    }

}

// Scale screen
void scalescreen32(s_screen *dest, s_screen *src)
{
    int sw, sh;
    int dw, dh;
    int dx, dy;
    u32 *sp;
    u32 *dp;
    u32 *lineptr;
    unsigned int xstep, ystep, xpos, ypos;
    int pixelformat = src->pixelformat;

    //if(dest->pixelformat!=pixelformat || pixelformat!=PIXEL_16) return;
    if(dest->pixelformat != pixelformat)
    {
        return;
    }

    if(src == NULL || dest == NULL)
    {
        return;
    }
    sp = (u32 *)src->data;
    dp = (u32 *)dest->data;

    sw = src->width;
    sh = src->height;
    dw = dest->width;
    dh = dest->height;

    xstep = (sw << 16) / dw;
    ystep = (sh << 16) / dh;

    ypos = 0;
    for(dy = 0; dy < dh; dy++)
    {
        lineptr = sp + ((ypos >> 16) * sw);
        ypos += ystep;
        xpos = 0;
        for(dx = 0; dx < dw; dx++)
        {
            *dp = lineptr[xpos >> 16];
            ++dp;
            xpos += xstep;
        }
    }
}
