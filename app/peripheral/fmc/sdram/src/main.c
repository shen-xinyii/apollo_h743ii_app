/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * FMC SDRAM verification test for the ALIENTEK Apollo STM32H743.
 *
 * The external SDRAM is driven by the FMC and appears as a plain memory-mapped
 * region. Its base/size are taken straight from the "sdram2" devicetree node,
 * so this test always matches whatever the DTS declares.
 *
 * Three classic tests are run (after Michael Barr's memory-test article):
 *   1. Data bus test  - walking-1 at a single cell; catches stuck / shorted
 *                        data lines (D0..D15 of the 16-bit device).
 *   2. Address bus test- writes to power-of-two offsets; catches stuck /
 *                        shorted / aliased address lines (wrong NR/NC, wrong
 *                        declared size, missing address wire).
 *   3. Device test     - fills the whole region and reads it back; catches
 *                        individual bad cells and refresh problems.
 *
 * If the SDRAM is misconfigured (wrong bank, wrong geometry, MEMC disabled),
 * these tests fail at a well-defined address instead of silently "sort of"
 * working.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/util.h>

/*
 * Resolve the SDRAM region from devicetree. Uses the "sdram2" node label
 * present in the board DTS. Base/size come from its "reg" property, so a
 * DTS edit is picked up automatically without touching this file.
 */
#define SDRAM_NODE DT_NODELABEL(sdram2)
BUILD_ASSERT(DT_NODE_HAS_STATUS(SDRAM_NODE, okay) ||
	     DT_NODE_EXISTS(SDRAM_NODE),
	     "sdram2 devicetree node not found");

#define SDRAM_BASE ((uintptr_t)DT_REG_ADDR(SDRAM_NODE))
#define SDRAM_SIZE ((size_t)DT_REG_SIZE(SDRAM_NODE))

/* Datum type used for the bus tests: 32-bit CPU word (two 16-bit FMC beats). */
typedef uint32_t datum_t;

/*
 * How much of the region to sweep in the full device test.
 * The address/data bus tests are cheap and always cover the whole region;
 * the device test writes every cell, so we allow limiting it for quick runs.
 * Set to SDRAM_SIZE for an exhaustive test.
 */
#define DEVICE_TEST_BYTES SDRAM_SIZE

/* ---------------------------------------------------------------------------
 * Test 1: data bus. Walk a single '1' bit through one cell.
 * Returns 0 on success, or the pattern that failed.
 * ------------------------------------------------------------------------- */
static datum_t data_bus_test(volatile datum_t *addr)
{
	for (datum_t pattern = 1U; pattern != 0U; pattern <<= 1) {
		*addr = pattern;

		/* Compiler barrier: force the read to actually hit the bus. */
		datum_t readback = *addr;
		if (readback != pattern) {
			return pattern;
		}
	}

	return 0;
}

/* ---------------------------------------------------------------------------
 * Test 2: address bus. Detects stuck-high/low and shorted/aliased address
 * lines by writing to each power-of-two word offset in the region.
 * Returns 0 on success, or the byte offset of the first fault (| 1 sentinel
 * folded out via a separate out-param).
 * ------------------------------------------------------------------------- */
static bool addr_bus_test(volatile datum_t *base, size_t nwords,
			  uintptr_t *fail_off)
{
	const datum_t pat = (datum_t)0xAAAAAAAAU;
	const datum_t anti = (datum_t)0x55555555U;

	/* Highest power-of-two word offset strictly inside the region. */
	size_t max = 1U;
	while ((max << 1) != 0U && (max << 1) < nwords) {
		max <<= 1;
	}

	/* Write the pattern at every power-of-two offset. */
	for (size_t off = 1U; off <= max; off <<= 1) {
		base[off] = pat;
	}
	base[0] = anti;

	/* Check for address lines stuck high (offset 0 got corrupted). */
	for (size_t off = 1U; off <= max; off <<= 1) {
		if (base[off] != pat) {
			*fail_off = (uintptr_t)off * sizeof(datum_t);
			return false;
		}
	}
	if (base[0] != anti) {
		*fail_off = 0;
		return false;
	}

	/* Check for address lines stuck low / shorted together. */
	base[0] = pat;
	for (size_t test = 1U; test <= max; test <<= 1) {
		base[test] = anti;

		if (base[0] != pat) {
			*fail_off = 0;
			return false;
		}
		for (size_t off = 1U; off <= max; off <<= 1) {
			if (base[off] != pat && off != test) {
				*fail_off = (uintptr_t)off * sizeof(datum_t);
				return false;
			}
		}
		base[test] = pat;
	}

	return true;
}

/* ---------------------------------------------------------------------------
 * Test 3: full device test. Fill with an address-derived pattern then verify,
 * in two complementary passes. Catches individual bad cells and refresh loss.
 * Returns 0 on success, or (fail_off + 1) so 0 stays "success".
 * ------------------------------------------------------------------------- */
static bool device_test(volatile datum_t *base, size_t nwords,
			uintptr_t *fail_off)
{
	datum_t pattern;
	datum_t antipattern;

	/* Pass 1: write incrementing pattern. */
	pattern = 1U;
	for (size_t i = 0U; i < nwords; i++) {
		base[i] = pattern;
		pattern++;
	}

	/* Pass 1: verify, and lay down the complement as we go. */
	pattern = 1U;
	for (size_t i = 0U; i < nwords; i++) {
		if (base[i] != pattern) {
			*fail_off = (uintptr_t)i * sizeof(datum_t);
			return false;
		}
		antipattern = ~pattern;
		base[i] = antipattern;
		pattern++;
	}

	/* Pass 2: verify the complement. */
	pattern = 1U;
	for (size_t i = 0U; i < nwords; i++) {
		antipattern = ~pattern;
		if (base[i] != antipattern) {
			*fail_off = (uintptr_t)i * sizeof(datum_t);
			return false;
		}
		pattern++;
	}

	return true;
}

/* ---------------------------------------------------------------------------
 * Sub-word access sanity: the device is 16-bit (MWID_16). Confirm 8- and
 * 16-bit accesses via the FMC byte-lane (NBL0/NBL1) work, not just words.
 * ------------------------------------------------------------------------- */
static bool subword_test(uintptr_t base)
{
	volatile uint8_t *b = (volatile uint8_t *)base;
	volatile uint16_t *h = (volatile uint16_t *)base;

	for (int i = 0; i < 4; i++) {
		b[i] = (uint8_t)(0xA0 + i);
	}
	for (int i = 0; i < 4; i++) {
		if (b[i] != (uint8_t)(0xA0 + i)) {
			return false;
		}
	}

	h[0] = 0x1234;
	h[1] = 0xBEEF;
	if (h[0] != 0x1234 || h[1] != 0xBEEF) {
		return false;
	}

	return true;
}

int main(void)
{
	printk("\n=== FMC SDRAM verification ===\n");
	printk("DT node   : %s\n", DT_NODE_FULL_NAME(SDRAM_NODE));
	printk("Base addr : 0x%08lx\n", (unsigned long)SDRAM_BASE);
	printk("Size      : %zu bytes (%zu MiB)\n",
	       SDRAM_SIZE, SDRAM_SIZE / (1024U * 1024U));

	volatile datum_t *sdram = (volatile datum_t *)SDRAM_BASE;
	const size_t nwords = SDRAM_SIZE / sizeof(datum_t);
	uintptr_t fail_off = 0;
	bool ok = true;

	/* Test 1 --------------------------------------------------------- */
	printk("\n[1/4] Data bus test @ 0x%08lx ... ",
	       (unsigned long)SDRAM_BASE);
	datum_t bad = data_bus_test(sdram);
	if (bad == 0U) {
		printk("PASS\n");
	} else {
		printk("FAIL (pattern 0x%08x did not read back)\n",
		       (unsigned int)bad);
		printk("      -> stuck/shorted data line, or SDRAM not "
		       "initialised (MEMC off / wrong bank).\n");
		ok = false;
	}

	/* Test 2 --------------------------------------------------------- */
	if (ok) {
		printk("[2/4] Address bus test (%zu words) ... ", nwords);
		if (addr_bus_test(sdram, nwords, &fail_off)) {
			printk("PASS\n");
		} else {
			printk("FAIL @ +0x%08lx (0x%08lx)\n",
			       (unsigned long)fail_off,
			       (unsigned long)(SDRAM_BASE + fail_off));
			printk("      -> address line fault or wrong "
			       "geometry/size (check NR/NC vs declared "
			       "reg size).\n");
			ok = false;
		}
	}

	/* Test 3 --------------------------------------------------------- */
	if (ok) {
		printk("[3/4] Sub-word (8/16-bit) access test ... ");
		if (subword_test(SDRAM_BASE)) {
			printk("PASS\n");
		} else {
			printk("FAIL (byte-lane NBL0/NBL1 problem)\n");
			ok = false;
		}
	}

	/* Test 4 --------------------------------------------------------- */
	if (ok) {
		const size_t dev_words = DEVICE_TEST_BYTES / sizeof(datum_t);

		printk("[4/4] Full device test (%zu MiB, be patient) ... ",
		       DEVICE_TEST_BYTES / (1024U * 1024U));
		uint32_t t0 = k_uptime_get_32();
		if (device_test(sdram, dev_words, &fail_off)) {
			uint32_t dt = k_uptime_get_32() - t0;
			printk("PASS (%u ms)\n", dt);
		} else {
			printk("FAIL @ +0x%08lx (0x%08lx)\n",
			       (unsigned long)fail_off,
			       (unsigned long)(SDRAM_BASE + fail_off));
			ok = false;
		}
	}

	printk("\n=== RESULT: %s ===\n", ok ? "SDRAM OK" : "SDRAM FAULT");
	if (!ok) {
		printk("Hints:\n");
		printk(" * Ensure CONFIG_MEMC=y (FMC SDRAM driver enabled).\n");
		printk(" * Pins use SDNE0/SDCKE0 => physical bank 1 @ "
		       "0xC0000000 => controller node must be "
		       "bank@0 { reg = <0>; }.\n");
		printk(" * NC_8 x NR_13 x NB_4 x 16-bit = 16 MiB; declared "
		       "size must match the geometry.\n");
	}

	while (1) {
		k_msleep(1000);
	}

	return 0;
}
