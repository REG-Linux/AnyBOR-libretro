/* AnyBOR modification record: 2026-09-12.
 * Port maintained by retrodiv <retrodiv@proton.me>.
 * Copyright (c) 2026 retrodiv <retrodiv@proton.me> (original contributions).
 * These contributions are licensed under BSD-3-Clause; see LICENSE at the root.
 * Upstream code retains its original license and notices.
 * Preserve native water palette fallback, row sampling, copy-case capacity
 * and blend ordering in indexed 32-bit output.
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> (original contributions):
 * blend screen, multiply and half rows, water rows included, through the
 * shared row kernels, with results identical to the per-pixel blend
 * functions.
 * Existing changes recorded here; this is not their implementation date.
 * See MODIFICATIONS.md and docs/modifications/3400.md
 * at the source repository root. Original notices follow below.
 */

/*
 * OpenBOR - http://www.LavaLit.com
 * -----------------------------------------------------------------------
 * All rights reserved, see LICENSE in OpenBOR root for details.
 *
 * Copyright (c) 2004 - 2011 OpenBOR Team
 */

#include <stdio.h>
#include <string.h>
#include "types.h"

#include "obor_water.h"
#include "anybor_blend32.h"

unsigned blend_screen32(unsigned color1, unsigned color2);
unsigned blend_multiply32(unsigned color1, unsigned color2);
unsigned blend_half32(unsigned color1, unsigned color2);

/* Row kernel for a native blend function, or none to keep the pixel path.
 * The kernels match the blend tables; this engine's fallback keeps channels too. */
static int blend32_row_op(u32 (*blendfp)(u32, u32))
{
    if(!OBOR_BLEND32_ROWS) return OBOR_BLEND32_NONE;
    if(blendfp == blend_screen32) return OBOR_BLEND32_SCREEN;
    if(blendfp == blend_multiply32) return OBOR_BLEND32_MULTIPLY;
    if(blendfp == blend_half32) return OBOR_BLEND32_HALF;
    return OBOR_BLEND32_NONE;
}
extern float _sinfactors[256];
#define distortion(x, a) ((int)(_sinfactors[x]*a+0.5))

//with remap, work only under 8bit pixel format
void putscreenx8p32_water(s_screen * dest, s_screen * src, int x, int y, int key, u32* remap, u32(*blendfp)(u32,u32), int amplitude, float wavelength, int time, int watermode)
{
    obor_water_rows w;
    int row, sx, dx, count, j, op;
    if(!obor_water_begin(&w, dest, src, x, y, amplitude, wavelength, time, watermode)) return;
    if((obor_profile_build < 3390 || obor_profile_build >= 3401) && !remap) remap = (u32*)src->palette;
    if(!remap) return;
    /* 3390-3400 blend against the base rows; leave those to the pixel loop. */
    op = (obor_profile_build < 3390 || obor_profile_build >= 3401) ? blend32_row_op(blendfp) : OBOR_BLEND32_NONE;
    for(row = 0; row < w.rows; ++row) {
        unsigned char *sp;
        u32 *dp;
        if(!obor_water_span(&w, row, &sx, &dx, &count)) continue;
        sp = src->data + (size_t)(w.sy + row) * w.sw + sx;
        dp = ((u32*)dest->data) + (size_t)(w.dy + row) * w.dw + dx;
        if((size_t)count > (size_t)w.dw * w.dh - ((size_t)(w.dy + row) * w.dw + dx))
            count = (int)((size_t)w.dw * w.dh - ((size_t)(w.dy + row) * w.dw + dx));
        if(op) {
            obor_blend32_row_x8(op, (uint32_t *)dp, sp, (const uint32_t *)remap, count, key);
            continue;
        }
        if(obor_profile_build < 3390 && !key && !blendfp) {
            u32pcpy(dp, sp, remap, (unsigned)count);
            continue;
        }
        for(j = 0; j < count; ++j) {
            int i = obor_profile_build < 3390 ? count - 1 - j : j;
            if(!key || sp[i]) {
                if(obor_profile_build < 3390 || obor_profile_build >= 3401)
                    dp[i] = blendfp ? blendfp(remap[sp[i]], dp[i]) : remap[sp[i]];
                else
                    /* Color and blend destination use the original base rows. */
                    dp[i] = blendfp ? blendfp(remap[src->data[i]], ((u32*)dest->data)[i]) : remap[src->data[i]];
            }
        }
    }
}

//with remap, work only under 8bit pixel format
void putscreenx8p32(s_screen * dest, s_screen * src, int x, int y, int key, u32* remap, u32(*blendfp)(u32,u32))
{
	unsigned char *sp = src->data;
	u32 *dp = (u32*)dest->data;
	int i;
	int sw = src->width;
	int sh = src->height;
	int dw = dest->width;
	int dh = dest->height;
	int cw = sw, ch = sh;
	int sox, soy;

	// Copy anything at all?
	if(x >= dw) return;
	if(sw+x <= 0) return;
	if(y >= dh) return;
	if(sh+y <= 0) return;

	if(!remap) remap = (u32*)src->palette;

	if(!remap) return;

	sox = 0;
	soy = 0;

	// Clip?
	if(x<0) {sox = -x; cw += x;}
	if(y<0) {soy = -y; ch += y;}

	if(x+sw > dw) cw -= (x+sw) - dw;
	if(y+sh > dh) ch -= (y+sh) - dh;

	if(x<0) x = 0;
	if(y<0) y = 0;

	sp += (soy*sw + sox);
	dp += (y*dw + x);

	if(blendfp && blend32_row_op(blendfp))
	{
		int op = blend32_row_op(blendfp);
		do{
			obor_blend32_row_x8(op, (uint32_t *)dp, sp, (const uint32_t *)remap, cw, key);
			sp += sw;
			dp += dw;
		}while(--ch);
	}
	else if(blendfp)
	{
		if(key) // color key, should be slower
		{
		    // blend
			do{
				i=cw-1;
				do
				{
				   if(sp[i])continue;
				   dp[i] = blendfp(remap[sp[i]], dp[i]);
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
		else // without colorkey
		{
		    // blend
			do{
				i=cw-1;
				do
				{
				   dp[i] = blendfp(remap[sp[i]], dp[i]);
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
	}
	else //without blend
	{
		if(key) // with color key
		{
			// Copy data
			do{
				i=cw-1;
				do
				{
				   if(!sp[i])continue;
				   dp[i] = remap[sp[i]];
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
		else // without colorkey
		{
			// Copy data
			do{
				u32pcpy(dp, sp, remap, cw);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
	}
}

//32 to 32
void blendscreen32(s_screen * dest, s_screen * src, int x, int y, int key, u32(*blendfp)(u32, u32))
{
	u32 *sp = (u32*)src->data;
	u32 *dp = (u32*)dest->data;
	int i;
	int sw = src->width;
	int sh = src->height;
	int dw = dest->width;
	int dh = dest->height;
	int cw = sw, ch = sh;
	int sox, soy;

	// Copy anything at all?
	if(x >= dw) return;
	if(sw+x <= 0) return;
	if(y >= dh) return;
	if(sh+y <= 0) return;

	sox = 0;
	soy = 0;

	// Clip?
	if(x<0) {sox = -x; cw += x;}
	if(y<0) {soy = -y; ch += y;}

	if(x+sw > dw) cw -= (x+sw) - dw;
	if(y+sh > dh) ch -= (y+sh) - dh;

	if(x<0) x = 0;
	if(y<0) y = 0;

	sp += (soy*sw + sox);
	dp += (y*dw + x);

	/* Rows are blended in order, so only distinct buffers take the kernel. */
	if(blendfp && src->data != dest->data && blend32_row_op(blendfp))
	{
		int op = blend32_row_op(blendfp);
		do{
			obor_blend32_row(op, (uint32_t *)dp, (const uint32_t *)sp, cw, key);
			sp += sw;
			dp += dw;
		}while(--ch);
	}
	else if(blendfp)
	{
		if(key) // with colour key
		{
			// Copy data
			do{
				i=cw-1;
				do
				{
				   if(sp[i]==0) continue;
				   dp[i] = blendfp(sp[i], dp[i]);
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
		else //without colour key
		{
			// Copy data
			do{
				i=cw-1;
				do
				{
				   dp[i] = blendfp(sp[i], dp[i]);
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
	}
	else // without blend
	{
		if(key) // with colour key
		{
			// Copy data
			do{
				i=cw-1;
				do
				{
				   if(sp[i]==0) continue;
				   dp[i] = sp[i];
				}while(i--);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
		else //without colour key
		{
			// Copy data
			do{
				memcpy(dp, sp, cw<<2);
				sp += sw;
				dp += dw;
			}while(--ch);
		}
	}

}

// Scale screen
void scalescreen32(s_screen * dest, s_screen * src)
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
	if(dest->pixelformat!=pixelformat) return;

	if(src==NULL || dest==NULL) return;
	sp = (u32*)src->data;
	dp = (u32*)dest->data;

	sw = src->width;
	sh = src->height;
	dw = dest->width;
	dh = dest->height;

	xstep = (sw<<16) / dw;
	ystep = (sh<<16) / dh;

	ypos = 0;
	for(dy=0; dy<dh; dy++)
	{
		lineptr = sp + ((ypos>>16) * sw);
		ypos += ystep;
		xpos = 0;
		for(dx=0; dx<dw; dx++)
		{
			*dp = lineptr[xpos>>16];
			++dp;
			xpos += xstep;
		}
	}
}
