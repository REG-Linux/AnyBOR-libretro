/* AnyBOR modification record: 2026-11-08.
 * Port maintained by retrodiv <retrodiv@proton.me>.
 * Copyright (c) 2026 retrodiv <retrodiv@proton.me> (original contributions).
 * These contributions are licensed under BSD-3-Clause; see LICENSE at the root.
 * Upstream code retains its original license and notices.
 * Declare the shared unsigned-long seed entry while retaining native signed-
 * int seed conversion in the custom generator profiles.
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> (original contributions):
 * keep the random seed in 64 bits on every target, as builds from 4432 on do,
 * so 32-bit and 64-bit builds draw the same numbers.
 * Existing changes recorded here; this is not their implementation date.
 * See MODIFICATIONS.md and docs/modifications/4086.md
 * at the source repository root. Original notices follow below.
 */

/*
 * OpenBOR - http://www.chronocrash.com
 * -----------------------------------------------------------------------
 * All rights reserved, see LICENSE in OpenBOR root for details.
 *
 * Copyright (c) 2004 - 2014 OpenBOR Team
 */

#ifndef RAND32_H
#define RAND32_H

extern unsigned long long seed;

unsigned int rand32(void);

void srand32(unsigned long n);

#endif




