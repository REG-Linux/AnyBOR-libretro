/* AnyBOR modification record: 2026-12-15.
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> (original contributions).
 * These contributions are licensed under BSD-3-Clause; see LICENSE at the root.
 * Upstream code retains its original license and notices.
 * Keep the random seed in 64 bits on every target, as builds from 4432 on do,
 * so 32-bit and 64-bit builds draw the same numbers.
 * See MODIFICATIONS.md and docs/modifications/3842.md
 * at the source repository root. Original notices follow below.
 */
/*
 * OpenBOR - http://www.LavaLit.com
 * -----------------------------------------------------------------------
 * All rights reserved, see LICENSE in OpenBOR root for details.
 *
 * Copyright (c) 2004 - 2011 OpenBOR Team
 */

#include "rand32.h"
#include "types.h"

unsigned long long seed = 1234567890;

unsigned int rand32(void)
{
  u64 t = seed;
  t *= 1103515245ull;
  t += 12345ull;
  seed = t;
  return (t >> 16) & 0xFFFFFFFF;
}

void srand32(int n) { seed = n; }

