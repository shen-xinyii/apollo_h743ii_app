/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * QSPI NOR flash sample for the W25Q256 (256 Mbit / 32 MByte) wired to the
 * board's QUADSPI bank 1.
 *
 * Sequence (all steps reported over usart1, the console):
 *   1. Read and print the chip JEDEC ID  -> must succeed before any read/write.
 *   2. Erase one 4 KiB sector.
 *   3. Write a known pattern into that sector.
 *   4. Read the pattern back and verify it matches.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <string.h>

/* The board devicetree exposes the W25Q256 as the qspi_nor_flash node */
#define FLASH_NODE DT_CHOSEN(zephyr_flash_controller)

/* Sector-aligned test region, kept clear of offset 0 */
#define TEST_OFFSET 0x10000  /* 64 KiB */
#define SECTOR_SIZE 4096
#define TEST_SIZE   16

static const struct device * flash_dev = DEVICE_DT_GET(FLASH_NODE);

/* Read and print the 3-byte JEDEC ID (manufacturer, memory type, capacity) */
static int print_jedec_id(void)
{
	uint8_t id[3];
	int ret;

	ret = flash_read_jedec_id(flash_dev, id);
	if (ret < 0) {
		printk("Error %d: failed to read JEDEC ID\n", ret);
		return ret;
	}

	/* A W25Q256 reports EF 40 19 (Winbond, type 0x40, 0x19 = 32 MByte) */
	printk("JEDEC ID: %02X %02X %02X "
	       "(manufacturer 0x%02X, type 0x%02X, capacity 0x%02X)\n",
	       id[0], id[1], id[2], id[0], id[1], id[2]);

	return 0;
}

int main(void)
{
	uint8_t write_buf[TEST_SIZE];
	uint8_t read_buf[TEST_SIZE];
	int ret;

	if (!device_is_ready(flash_dev)) {
		printk("Error: flash device %s is not ready\n", flash_dev->name);
		return 0;
	}

	printk("QSPI flash sample on %s\n", flash_dev->name);

	/* Step 1: identify the chip before touching its contents */
	if (print_jedec_id() < 0) {
		return 0;
	}

	/* Build a recognisable test pattern: 0xA0, 0xA1, ... */
	for (int i = 0; i < TEST_SIZE; i++) {
		write_buf[i] = (uint8_t)(0xA0 + i);
	}

	/* Step 2: a sector must be erased (set to 0xFF) before it can be written */
	printk("Erasing %d bytes @ 0x%06X...\n", SECTOR_SIZE, TEST_OFFSET);
	ret = flash_erase(flash_dev, TEST_OFFSET, SECTOR_SIZE);
	if (ret < 0) {
		printk("Error %d: erase failed\n", ret);
		return 0;
	}

	/* Step 3: write the pattern */
	printk("Writing %d bytes...\n", TEST_SIZE);
	ret = flash_write(flash_dev, TEST_OFFSET, write_buf, TEST_SIZE);
	if (ret < 0) {
		printk("Error %d: write failed\n", ret);
		return 0;
	}

	/* Step 4: read it back */
	printk("Reading %d bytes...\n", TEST_SIZE);
	ret = flash_read(flash_dev, TEST_OFFSET, read_buf, TEST_SIZE);
	if (ret < 0) {
		printk("Error %d: read failed\n", ret);
		return 0;
	}

	printk("Read back:");
	for (int i = 0; i < TEST_SIZE; i++) {
		printk(" %02X", read_buf[i]);
	}
	printk("\n");

	/* Verify written and read data match */
	if (memcmp(write_buf, read_buf, TEST_SIZE) == 0) {
		printk("Verify OK: write/read/erase work\n");
	} else {
		printk("Verify FAILED: data mismatch\n");
	}

	return 0;
}
