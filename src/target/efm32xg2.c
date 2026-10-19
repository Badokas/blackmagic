/*
 * This file is part of the Black Magic Debug project.
 *
 * Copyright (C) 2015 Richard Meadows <richardeoin>
 * Copyright (C) 2022-2026 1BitSquared <info@1bitsquared.com>
 * Copyright (C) 2026 Paul Depping <pde@ssv-embedded.de>
 * Written by Paul Depping <pde@ssv-embedded.de>
 * Based on the EFM32 driver written by Richard Meadows <richardeoin>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * This file implements EFM32 target specific functions for
 * detecting the device, providing the memory map and Flash memory
 * programming.
 *
 * Since the series 2 chips function very differently from the prior
 * series, they have been implemented in a separate driver instead of
 * heavily modifying the existing driver.
 *
 * Tested with:
 * * EFR32FG23 (EFR Flex Gecko M33)
 */

/*
 * Refer to the family reference manuals:
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg21-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg22-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efm32pg22-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg23-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efm32pg23-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg24-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg25-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg26-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efm32pg26-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg27-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg28-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efm32pg28-rm.pdf
 * * https://www.silabs.com/documents/public/reference-manuals/efr32xg29-rm.pdf
 */

#include "general.h"
#include "target.h"
#include "target_internal.h"

bool efm32xg2_probe(target_s *target)
{
	(void)target;
	return false;
}
