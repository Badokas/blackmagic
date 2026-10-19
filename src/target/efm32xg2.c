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
#include "cortexm.h"

/* Register access helpers */

/* Peripheral registers have set/clear aliases at fixed offsets from the register address */
#define EFM32_ALIAS_SET_OFFSET 0x1000U
#define EFM32_ALIAS_CLR_OFFSET 0x2000U

#define EFM32_SET(addr) ((addr) + EFM32_ALIAS_SET_OFFSET)
#define EFM32_CLR(addr) ((addr) + EFM32_ALIAS_CLR_OFFSET)

/* Memory map */

#define EFM32_PERIPH_BASE 0x50000000U
#define EFM32_XG2_DI      0x0fe08000U
#define EFM32_SRAM_BASE   0x20000000U

/* Memory System Controller (MSC) registers */

#define EFM32_MSC_BASE      (EFM32_PERIPH_BASE + 0x30000U)
#define EFM32_MSC_WRITECTRL (EFM32_MSC_BASE + 0x00cU)
#define EFM32_MSC_WRITECMD  (EFM32_MSC_BASE + 0x010U)
#define EFM32_MSC_STATUS    (EFM32_MSC_BASE + 0x01cU)
#define EFM32_MSC_LOCK      (EFM32_MSC_BASE + 0x03cU)

#define EFM32_MSC_WRITECTRL_WREN      (1U << 0U)
#define EFM32_MSC_WRITECMD_ERASEMAIN0 (1U << 8U)
#define EFM32_MSC_STATUS_BUSY         (1U << 0U)
#define EFM32_MSC_LOCK_LOCKKEY        0x1b71U

/* Clock Management Unit (CMU) registers */

#define EFM32_CMU_BASE   (EFM32_PERIPH_BASE + 0x8000U)
#define EFM32_CMU_CLKEN1 (EFM32_CMU_BASE + 0x068U)

/* Device Information (DI) area */

#define EFM32_XG2_DI_PART  (EFM32_XG2_DI + 0x004U)
#define EFM32_XG2_DI_MSIZE (EFM32_XG2_DI + 0x00cU)

#define EFM32_XG2_DI_PART_FAMILY_SHIFT    24U
#define EFM32_XG2_DI_PART_FAMILY_MASK     0x3fU
#define EFM32_XG2_DI_PART_FAMILYNUM_SHIFT 16U
#define EFM32_XG2_DI_PART_FAMILYNUM_MASK  0x3fU
#define EFM32_XG2_DI_PART_DEVICENUM_MASK  0xffffU

/* Flash size in the low half-word, RAM size in the high half-word, both in kiB */
#define EFM32_XG2_DI_MSIZE_MASK      0xffffU
#define EFM32_XG2_DI_MSIZE_RAM_SHIFT 16U

/* Large enough for the longest part number, e.g. EFR32FG23B021, and the terminator */
#define EFM32_XG2_PART_NUMBER_SIZE 16U

/* Raw fields decoded from DI_PART */
typedef struct efm32xg2_device_info_family {
	uint8_t family;
	uint8_t familynum;
	uint16_t devicenum;
} efm32xg2_device_info_family_s;

/* Family letters of the part number (EFR32FG, EFM32PG, ...), from the DI_PART FAMILY field */
typedef struct efm32xg2_device_family {
	uint8_t family_id;       /* Family for device matching */
	const char *name;        /* Friendly device family name */
	const char *description; /* Human-readable description */
} efm32xg2_device_family_s;

/* Series 2 config number of the part number (the 23 in EFR32FG23), from the DI_PART FAMILYNUM field */
typedef struct efm32xg2_device_family_num {
	target_addr_t flash_base;
	uint32_t clken1_bitmask; /* MSC clock enable bit in CMU_CLKEN1, 0 if CMU_CLKEN does not exist */
	uint8_t family_num;
} efm32xg2_device_family_num_s;

typedef struct efm32xg2_device {
	const efm32xg2_device_family_s *family;
	const efm32xg2_device_family_num_s *family_num;
	uint16_t device_num;
} efm32xg2_device_s;

static const efm32xg2_device_family_s efm32xg2_device_family_encoded_list[] = {
	{0U, "EFR32FG", "Flex Gecko"},
	{1U, "EFR32MG", "Mighty Gecko"},
	{2U, "EFR32BG", "Blue Gecko"},
	{3U, "EFR32ZG", "Z-wave Gecko"},
	{5U, "EFM32PG", "Pearl Gecko"},
	{7U, "EFR32MR", "Mighty Gecko RCP"},
	{8U, "EFR32SG", "Sidewalk Gecko"},
};

static const efm32xg2_device_family_num_s efm32xg2_device_family_num_list[] = {
	{0x00000000U, 0U, 21U}, /* no CLKEN */
	{0x00000000U, (1U << 17U), 22U},
	{0x08000000U, (1U << 16U), 23U},
	{0x08000000U, (1U << 16U), 24U},
	{0x08000000U, (1U << 16U), 25U},
	{0x08000000U, (1U << 16U), 26U},
	{0x08000000U, (1U << 17U), 27U},
	{0x08000000U, (1U << 16U), 28U},
	{0x08000000U, (1U << 17U), 29U},
};

/* Per-target state stored by probe */
typedef struct efm32xg2_priv {
	char efm32xg2_variant_string[60];
	efm32xg2_device_s device;
} efm32xg2_priv_s;

/* Helper functions */

/*
 * Helpers that return false on failure, true on success.
 * Note that this is the opposite of functions like target_mem32_write(), which returns false on success.
 */

/* Reads the EFM32 flash size in kiB */
static uint16_t efm32xg2_read_flash_size(target_s *target)
{
	return target_mem32_read32(target, EFM32_XG2_DI_MSIZE) & EFM32_XG2_DI_MSIZE_MASK;
}

/* Reads the EFM32 RAM size in kiB */
static uint16_t efm32xg2_read_ram_size(target_s *target)
{
	return (target_mem32_read32(target, EFM32_XG2_DI_MSIZE) >> EFM32_XG2_DI_MSIZE_RAM_SHIFT) & EFM32_XG2_DI_MSIZE_MASK;
}

static bool efm32xg2_msc_clock_enable(target_s *target)
{
	efm32xg2_priv_s *priv_storage = (efm32xg2_priv_s *)target->target_storage;
	uint32_t msc_clken = priv_storage->device.family_num->clken1_bitmask;
	if (msc_clken == 0)
		return true;

	return !target_mem32_write32(target, EFM32_SET(EFM32_CMU_CLKEN1), msc_clken);
}

/* Reads and decodes the DI_PART register (family, family number and device number) */
static bool efm32xg2_read_device_info_family(efm32xg2_device_info_family_s *output, target_s *target)
{
	const uint32_t part = target_mem32_read32(target, EFM32_XG2_DI_PART);

	if (target_check_error(target))
		return false;

	output->family = (part >> EFM32_XG2_DI_PART_FAMILY_SHIFT) & EFM32_XG2_DI_PART_FAMILY_MASK;
	output->familynum = (part >> EFM32_XG2_DI_PART_FAMILYNUM_SHIFT) & EFM32_XG2_DI_PART_FAMILYNUM_MASK;
	output->devicenum = part & EFM32_XG2_DI_PART_DEVICENUM_MASK;
	return true;
}

static const efm32xg2_device_family_s *efm32xg2_find_family(uint8_t family_id)
{
	for (size_t i = 0; i < ARRAY_LENGTH(efm32xg2_device_family_encoded_list); i++) {
		if (efm32xg2_device_family_encoded_list[i].family_id == family_id)
			return &efm32xg2_device_family_encoded_list[i];
	}
	return NULL;
}

static const efm32xg2_device_family_num_s *efm32xg2_find_family_num(uint8_t familynum)
{
	for (size_t i = 0; i < ARRAY_LENGTH(efm32xg2_device_family_num_list); i++) {
		if (efm32xg2_device_family_num_list[i].family_num == familynum)
			return &efm32xg2_device_family_num_list[i];
	}
	return NULL;
}

static void efm32xg2_get_device(efm32xg2_device_s *output, efm32xg2_device_info_family_s *family)
{
	output->family = efm32xg2_find_family(family->family);
	output->family_num = efm32xg2_find_family_num(family->familynum);
	output->device_num = family->devicenum;
}

/* Formats the part number (e.g. EFR32FG23B021) from the family, family number and device number */
static int efm32xg2_part_number(char *buffer, size_t size, const efm32xg2_device_s *device)
{
	const char letter = (char)('A' + (device->device_num / 1000U));
	const uint16_t number = device->device_num % 1000U;
	return snprintf(buffer, size, "%s%u%c%03u", device->family->name, device->family_num->family_num, letter, number);
}

static bool efm32xg2_unlock_msc(target_s *target)
{
	return !target_mem32_write32(target, EFM32_MSC_LOCK, EFM32_MSC_LOCK_LOCKKEY);
}

static bool efm32xg2_lock_msc(target_s *target)
{
	return !target_mem32_write32(target, EFM32_MSC_LOCK, 0);
}

/* Enables the MSC clock, unlocks the MSC and sets WREN to enable MSC write and erase functionality */
static bool efm32xg2_msc_enable(target_s *target)
{
	if (!efm32xg2_msc_clock_enable(target))
		return false;

	if (!efm32xg2_unlock_msc(target))
		return false;

	/* Set WREN bit to enable MSC write and erase functionality */
	return !target_mem32_write32(target, EFM32_SET(EFM32_MSC_WRITECTRL), EFM32_MSC_WRITECTRL_WREN);
}

/* Clears WREN to disable MSC write and erase functionality, then locks the MSC */
static bool efm32xg2_msc_disable(target_s *target)
{
	/* Unset WREN bit to disable MSC write and erase functionality */
	if (target_mem32_write32(target, EFM32_CLR(EFM32_MSC_WRITECTRL), EFM32_MSC_WRITECTRL_WREN))
		return false;

	return efm32xg2_lock_msc(target);
}

/* Waits for the MSC to finish its current operation, printing progress if requested */
static bool efm32xg2_msc_wait_busy(target_s *target, platform_timeout_s *print_progress)
{
	uint32_t status;
	do {
		status = target_mem32_read32(target, EFM32_MSC_STATUS);
		if (target_check_error(target))
			return false;
		if (print_progress)
			target_print_progress(print_progress);
	} while (status & EFM32_MSC_STATUS_BUSY);
	return true;
}

/* Shared Functions */

static bool efm32xg2_mass_erase(target_s *target, platform_timeout_s *print_progress);

bool efm32xg2_probe(target_s *target)
{
	/*
	 * Check for a Series 2 EFM32/EFR32 device. Criteria:
	 * DI_PART FAMILY is one of the known families (e.g. 0 for EFR32FG)
	 * DI_PART FAMILYNUM is one of the known Series 2 numbers (21 to 29)
	 */
	efm32xg2_device_info_family_s family;
	if (!efm32xg2_read_device_info_family(&family, target))
		return false;

	efm32xg2_device_s device;
	efm32xg2_get_device(&device, &family);

	if (device.family == NULL || device.family_num == NULL) {
		DEBUG_INFO("EFM32xG2: Unrecognised family %" PRIu32 ", family number %" PRIu32 "\n", (uint32_t)family.family,
			(uint32_t)family.familynum);
		return false;
	}

	char part_number[EFM32_XG2_PART_NUMBER_SIZE];
	efm32xg2_part_number(part_number, sizeof(part_number), &device);

	target->attach = cortexm_attach;
	target->detach = cortexm_detach;
	target->mass_erase = efm32xg2_mass_erase;

	efm32xg2_priv_s *priv_storage = calloc(1, sizeof(*priv_storage));
	if (!priv_storage) { /* calloc failed: heap exhaustion */
		DEBUG_ERROR("calloc: failed in %s\n", __func__);
		return false;
	}
	target->target_storage = priv_storage;

	priv_storage->device = device;

	/* Read memory sizes, convert to bytes */
	uint16_t flash_kib = efm32xg2_read_flash_size(target);
	uint16_t ram_kib = efm32xg2_read_ram_size(target);
	uint32_t ram_size = ram_kib * 1024U;

	const int result = snprintf(priv_storage->efm32xg2_variant_string, sizeof(priv_storage->efm32xg2_variant_string),
		"%sF%u %s", part_number, flash_kib, device.family->description);
	if (result < 0 || (size_t)result >= sizeof(priv_storage->efm32xg2_variant_string))
		return false;

	/* Setup Target */
	target->target_options |= TOPT_INHIBIT_NRST;
	target->driver = priv_storage->efm32xg2_variant_string;
	DEBUG_INFO("EFM32xG2: Flash %uKiB, RAM %uKiB\n", flash_kib, ram_kib);

	target_add_ram32(target, EFM32_SRAM_BASE, ram_size);

	return true;
}

static bool efm32xg2_mass_erase(target_s *const target, platform_timeout_s *const print_progress)
{
	if (!efm32xg2_msc_enable(target))
		return false;

	if (target_mem32_write32(target, EFM32_SET(EFM32_MSC_WRITECMD), EFM32_MSC_WRITECMD_ERASEMAIN0))
		return false;

	if (!efm32xg2_msc_wait_busy(target, print_progress))
		return false;

	return efm32xg2_msc_disable(target);
}
