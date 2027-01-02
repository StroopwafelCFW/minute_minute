/*
 *  minute - a port of the "mini" IOS replacement for the Wii U.
 *
 *  Copyright (C) 2016          SALT
 *  Copyright (C) 2016          Daz Jones <daz@dazzozo.com>
 *
 *  This code is licensed to you under the terms of the GNU GPL, version 2;
 *  see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
 */
#include "console.h"
#include "types.h"
#include "utils.h"
#include "gfx.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>

#include "sdmmc.h"
#include "sdhc.h"
#include "sdcard.h"
#include "mlc.h"
#include "nand.h"
#include "isfs.h"
#include "main.h"
#include "prsh.h"
#include "latte.h"
#include "ancast.h"
#include "seeprom.h"
#include "crc32.h"
#include "mbr.h"
#include "rednand.h"
#include "ppc.h"

#include "ff.h"

#include "smc.h"
#include "crypto.h"
#include "irq.h"
#include "memory.h"
#include "sha.h"

#ifndef MINUTE_BOOT1
#ifndef FASTBOOT

extern seeprom_t seeprom;
extern otp_t otp;
extern bool main_loaded_from_ptb;
extern u8 partial_overwrite_data[0x40];

extern void boot1_prshhax_payload(void);
extern void boot1_prshhax_payload_end(void);

void dump_set_sata_type(void);
void dump_set_sata_type_1(void);
void dump_set_sata_type_2(void);
void dump_set_sata_type_3(void);
void dump_set_sata_type_4(void);
void dump_set_sata_type_5(void);
void dump_set_sata_type_6(void);
void dump_set_sata_type_7(void);
void dump_set_sata_type_8(void);
static void _dump_delete_scfm(void);
static void _dump_delete_scfm_slccmpt(void);
static void _dump_delete_scfm_rednand(void);
static void _dump_toggle_ivs(void);
static void dump_corrupt_primary_boot1_checksum(void);
static int _dump_seeprom_write_boot1_slot(bool secondary, u16 new_version, u16 sector);
static void dump_format_redslc(void);
static void dump_format_slc(void);

// Forward declaration for the menu callback
void dump_print_mlc_info_menu(void);

static u8 nand_page_buf[PAGE_SIZE + PAGE_SPARE_SIZE] ALIGNED(NAND_DATA_ALIGN);
static u8 nand_ecc_buf[ECC_BUFFER_ALLOC] ALIGNED(NAND_DATA_ALIGN);

menu menu_dump = {
    "minute", // title
    {
            "Backup and Restore", // subtitles
    },
    1, // number of subtitles
    {
			{"Return to Main Menu", &menu_close},
            {"Dump SEEPROM & OTP", &dump_seeprom_otp},
            {"Dump Espresso OTP & bootrom", &dump_espresso},
            {"Dump boot0 (Starbuck bootrom)", &dump_boot0},
            {"Dump OTP via PRSHhax", &dump_otp_via_prshhax},
            {"Dump AES engine partial overwrite data", &dump_partial_overwrite},
            {"Dump SLC.RAW", &dump_slc_raw},
            {"Dump SLCCMPT.RAW", &dump_slccmpt_raw},
            //{"Dump BOOT1_SLC.RAW", &dump_boot1_raw},
            //{"Dump BOOT1_SLCCMPT.RAW", &dump_boot1_vwii_raw},
            {"Dump factory log", &dump_factory_log},
            {"Dump sys crash logs", &dump_logs_slc},
            {"Dump sys crash logs from redslc", &dump_logs_redslc},
            {"Format redNAND", &dump_format_rednand},
            {"Restore SLC.RAW", &dump_restore_slc_raw},
            {"Restore SLCCMPT.RAW", &dump_restore_slccmpt_raw},
            {"Flash boot1_slc.img", &dump_restore_boot1_img},
            {"Flash boot1_slccmpt.img", &dump_restore_boot1_vwii_img},
            {"Restore seeprom.bin", &dump_restore_seeprom},
            {"Erase MLC", &dump_erase_mlc},
            {"Delete scfm.img", &_dump_delete_scfm},
            {"Delete SLCCMPT scfm.img", &_dump_delete_scfm_slccmpt},
            {"Delete redNAND scfm.img", &_dump_delete_scfm_rednand},
            {"Restore redNAND MLC", &dump_restore_rednand},
            {"Sync SEEPROM boot1 versions with NAND", &dump_sync_seeprom_boot1_versions},
            //{"[TEST] Corrupt primary boot1 checksum in SEEPROM", &dump_corrupt_primary_boot1_checksum},
            {"Set SEEPROM SATA device type", &dump_set_sata_type},
            {"Toggle ivs.bin", &_dump_toggle_ivs},
            {"Format SLC filesystem", &dump_format_slc},
            {"Format redSLC filesystem", &dump_format_redslc},
            {"Erase SLC", &dump_erase_slc},
            {"Test SLC and Restore SLC.RAW", &dump_restore_test_slc_raw},
            {"Print SLC superblocks", &dump_print_slc_superblocks},
            {"Print MLC Info", &dump_print_mlc_info_menu},
    },
    30, // number of options
    0,
    0
};

menu menu_sata = {
    "minute", // title
    {
            "Set SEEPROM SATA device type", // subtitles
    },
    1, // number of subtitles
    {
            {"Default", &dump_set_sata_type_1},
            {"No device", &dump_set_sata_type_2},
            {"ROM drive (Retail)", &dump_set_sata_type_3},
            {"R drive (Test/Kiosk CAT-I)", &dump_set_sata_type_4},
            {"MION (Debug)", &dump_set_sata_type_5},
            {"SES (Kiosk CAT-SES)", &dump_set_sata_type_6},
            {"GEN2-HDD (Kiosk CAT-I with HDD)", &dump_set_sata_type_7},
            {"GEN1-HDD (Kiosk CAT-I with HDD)", &dump_set_sata_type_8},
            {"Cancel and return", &menu_close},
    },
    9, // number of options
    0,
    0
};

const char* _dump_sata_type_str(int type)
{
    switch (type)
    {
        case 0:
            return "Unk0";
        case SATA_TYPE_DEFAULT:
            return "Default";
        case SATA_TYPE_NODRIVE:
            return "No device";
        case SATA_TYPE_ROMDRIVE:
            return "ROM drive (Retail)";
        case SATA_TYPE_RDRIVE:
            return "R drive (Test/Kiosk CAT-I)";
        case SATA_TYPE_MION:
            return "MION (Debug)";
        case SATA_TYPE_SES:
            return "SES (Kiosk CAT-SES)";
        case SATA_TYPE_GEN2HDD:
            return "GEN2-HDD (Kiosk CAT-I with HDD)";
        case SATA_TYPE_GEN1HDD:
            return "GEN1-HDD (Kiosk CAT-I with HDD)";
        default:
            return "Unk";
    }
}

static const char* get_sd_manufacturer_name(u16 mid) {
    switch (mid) {
        case 0x01: return "Panasonic";
        case 0x02: return "Toshiba/Kingston/Viking";
        case 0x03: return "SanDisk";
        case 0x08: return "Silicon Power";
        case 0x18: return "Infineon";
        case 0x1b: return "Transcend/Samsung";
        case 0x1c: return "Transcend";
        case 0x1d: return "Corsair/AData";
        case 0x1e: return "Transcend";
        case 0x1f: return "Kingston";
        case 0x27: return "Delkin/Phison";
        case 0x28: return "Lexar";
        case 0x30: return "SanDisk";
        case 0x31: return "Silicon Power";
        case 0x33: return "STMicroelectronics";
        case 0x41: return "Kingston";
        case 0x5d: return "Swissbit";
        case 0x6f: return "STMicroelectronics";
        case 0x74: return "Transcend";
        case 0x76: return "Patriot";
        case 0x82: return "Gobe/Sony";
        case 0x89: return "Unknown";
        case 0x9e: return "PNY";
        default:   return "Unknown";
    }
}

static const char* get_emmc_manufacturer_name(u16 mid) {
    switch (mid) {
        case 0x11: return "Toshiba";
        case 0x15: return "Samsung";
        case 0x90: return "Hynix";
        default:   return "Unknown";
    }
}

static void print_sdmmc_card_info(const sdmmc_device_context_t* card_info, const char* device_name) {
    if (!card_info) {
        printf("%s: Error retrieving card data.\n", device_name);
        return;
    }

    const bool is_sd = card_info->is_sd;
    // big endian
    const u8 *cid = card_info->cid;
    const u8 mid = cid[14];
    printf("%s Information\n\n", device_name);
    printf("Type: %s\n", is_sd ? "SD Card" : cid[13]&1?"eMMC":"MMC");

    const char *manufacturer_name = is_sd?get_sd_manufacturer_name(mid):get_emmc_manufacturer_name(mid);
    printf("Manufacturer ID (MID): 0x%02X (%s)\n", mid, manufacturer_name);

    u16 oid = cid[12] | ((u16)cid[13] << 8);
    // Printing OID as hex and attempting char conversion.
    // ASCII check for individual bytes:
    char oid_char1 = (cid[13] >= 32 && cid[13] <= 126) ? cid[13] : '.';
    char oid_char2 = (cid[12] >= 32 && cid[12] <= 126) ? cid[12] : '.';
    printf("OEM/Application ID (OID): 0x%04X (%c%c)\n", oid, oid_char1, oid_char2);

    // PNM: card_info->cid[11] down to card_info->cid[6] (6 chars)
    char pnm_str[] = { cid[11], cid[10], cid[9], cid[8], cid[7], 0, 0 };
    if(!is_sd)
        pnm_str[5] = cid[6];
    for(int i=0; pnm_str[i]; i++) { // Filter non-printable characters
        if (pnm_str[i] < 32 || pnm_str[i] > 126) pnm_str[i] = '.';
    }
    printf("Product Name (PNM): %s\n", pnm_str);

    // PRV: card_info->cid[3] (upper nibble major, lower nibble minor)
    u8 prv_byte = cid[is_sd?6:5];
    int prv_major = (prv_byte >> 4) & 0x0F;
    int prv_minor = prv_byte & 0x0F;
    printf("Product Revision (PRV): %d.%d\n", prv_major, prv_minor);

    size_t psn_off = is_sd?5:4;
    printf("Product Serial Number (PSN) raw bytes: 0x%02X%02X%02X%02X\n",
            cid[psn_off], cid[psn_off-1], cid[psn_off-2], cid[psn_off-3]);

    u8 mdt_month, mdt_year_offset;
    u16 mdt_year;
    if(card_info->is_sd){
        mdt_month = cid[0] & 0xf;
        mdt_year_offset = (cid[0] >> 4) | (cid[1] << 4);
        mdt_year = 2000 + mdt_year_offset;
    } else {
        mdt_month = cid[0] >> 4;
        mdt_year_offset = cid[0] & 0xf;
        mdt_year = 1997 + mdt_year_offset;
        if(mdt_year < 2005)
            mdt_year += 0x10;
    }
    printf("Manufacturing Date: %02d/%04d (Year offset: %d)\n", mdt_month, mdt_year, mdt_year_offset);
    if (mdt_month == 0 || mdt_month > 12) {
        printf(" (Warning: Invalid MDT month from cid[14])\n");
    }

    // Card Size
    if (card_info->num_sectors > 0) {
        unsigned long long card_size_bytes = (unsigned long long)card_info->num_sectors * 512;
        unsigned long long card_size_mb = card_size_bytes / (1024 * 1024);
        // unsigned long long card_size_gb = card_size_bytes / (1024 * 1024 * 1024); // GB can be added if needed
        printf("Size: %llu MB (%llu sectors)\n", card_size_mb, (unsigned long long)card_info->num_sectors);
    } else {
        printf("Size: Unknown (0 sectors reported)\n");
    }

    printf("Raw CID (15 bytes): ");
    for (int i = 14; i >= 0; i--) {
        printf("%02X ", card_info->cid[i]);
    }
    printf("\n");

    printf("Raw CSD (15 bytes): ");
    for (int i = 14; i >= 0; i--) {
        printf("%02X ", card_info->csd[i]);
    }
    printf("\n");
}

// This function is called by an entry in menu_dump
void dump_print_mlc_info_menu(void)
{
    gfx_clear(GFX_ALL, BLACK);
    printf("Attempting to retrieve MLC Information...\n");

    if (mlc_init() != 0) {
        printf("MLC Init Error\n");
        printf("Could not initialize the MLC device.\n");
        console_power_to_exit();
        return;
    }

    const sdmmc_device_context_t* info = mlc_get_card_info();
    // print_sdmmc_card_info handles NULL info check internally
    print_sdmmc_card_info(info, "MLC");

    console_power_to_exit();
}

void dump_menu_show()
{
    menu_init(&menu_dump);
}

static u32 dump_get_iosu_mlc_sectors(void){
    const sdmmc_device_context_t* mlc_info = mlc_get_card_info();
    if (!mlc_info) return (u32)-1; // Error if no info
    u32 sectors = mlc_info->num_sectors;
    // if(sectors == -1) // num_sectors is u32, so -1 check is not typical here unless an error val
    //     return -1;
    if (sectors < 0xe60000) {
        // smaller than 8GB
        sectors -= 1;
    }
    else if (sectors < 0x3a30000) {
        sectors = 0xe5ffff; //8GB
    }
    else if (sectors < 0x7478000) {
        sectors = 0x3a2ffff; //32GB
    }
    else {
        sectors = 0x7477fff; //64GB
    }
    return sectors -0xffff;
}

void dump_factory_log()
{
    FILE* f_log = NULL;
    int ret = 0;

    if(mlc_init()){
        printf("Error initilizing MLC\n");
        goto ret;
    }

    const u32 mlc_sectors = dump_get_iosu_mlc_sectors();
    if(mlc_sectors == -1){
        printf("Error getting MLC size\n");
        goto ret;
    }

    gfx_clear(GFX_ALL, BLACK);

    f_log = fopen("sdmc:/factory-log.txt", "wb");
    if(!f_log)
    {
        printf("Failed to open sdmc:/factory-log.txt\n");
        goto close_ret;
    }
    u8* sector_buf = memalign(32, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX);

    // calculate number of extra sectors
    u32 total_sec = mlc_get_card_info()->num_sectors;

    u32 block_size_bytes = SDHC_BLOCK_COUNT_MAX * 0x200;
    for(u32 sector = mlc_sectors; sector < total_sec; sector += SDHC_BLOCK_COUNT_MAX)
    {
        do ret = mlc_read(sector, SDHC_BLOCK_COUNT_MAX, sector_buf);
        while(ret);

        // stop dumping at the first 0x00 byte
        int i;
        for(i = 0; i < block_size_bytes; i++)
        {
            if(sector_buf[i] != 0)
                continue;
            fwrite(sector_buf, 1, i, f_log);
            break;
        }
        // break when we've written the end of the log
        if(i != block_size_bytes) break;

        fwrite(sector_buf, 1, block_size_bytes, f_log);
    }

    free(sector_buf);
    printf("\nDone!\n");

close_ret:
    if(f_log) fclose(f_log);
ret:
    console_power_or_eject_to_return();
}

int mandatory_seeprom_otp_backups()
{
    char tmp[128];
    FILE* f_otp = NULL;
    FILE* f_eep = NULL;

    int ret = 1;

    printf("Making mandatory OTP/SEEPROM backups...\n");

    for (int try = 0; try < 128; try++)
    {
        snprintf(tmp, 127, "sdmc:/backup_otp_%u.bin", try);
        tmp[127] = 0;

        f_otp = fopen(tmp, "rb");
        if (f_otp) {
            fclose(f_otp);
            continue;
        }
        f_otp = fopen(tmp, "wb");
        if (f_otp) break;
    }

    printf("Dumping OTP to `%s`...\n", tmp);
    if(!f_otp)
    {
        printf("Failed to open `%s`.\n", tmp);
        ret = 0;
    }
    else {
        fwrite(&otp, 1, sizeof(otp_t), f_otp);
        fclose(f_otp);
    }

    for (int try = 0; try < 128; try++)
    {
        snprintf(tmp, 127, "sdmc:/backup_seeprom_%u.bin", try);
        tmp[127] = 0;

        f_eep = fopen(tmp, "rb");
        if (f_eep) {
            fclose(f_eep);
            continue;
        }
        f_eep = fopen(tmp, "wb");
        if (f_eep) break;
    }

    printf("Dumping SEEPROM to `%s`...\n", tmp);
    if(!f_eep)
    {
        printf("Failed to open `%s`.\n", tmp);
        ret = 0;
    }
    else {
        fwrite(&seeprom, 1, sizeof(seeprom_t), f_eep);
        fclose(f_eep);
    }

    return ret;
}

void dump_seeprom_otp(void)
{
    gfx_clear(GFX_ALL, BLACK);

    char* otp_path = "sdmc:/otp.bin";
    if (crypto_otp_is_de_Fused) {
        otp_path = "sdmc:/de_Fuse_otp.bin";
    }

    printf("Dumping OTP to `%s`...\n", otp_path);
    FILE* f_otp = fopen(otp_path, "wb");
    if(!f_otp)
    {
        printf("Failed to open `%s`.\n", otp_path);
        goto ret;
    }
    fwrite(&otp, 1, sizeof(otp_t), f_otp);
    fclose(f_otp);

    printf("Dumping SEEPROM to `sdmc:/seeprom.bin`...\n");
    FILE* f_eep = fopen("sdmc:/seeprom.bin", "wb");
    if(!f_eep)
    {
        printf("Failed to open sdmc:/seeprom.bin.\n");
        goto ret;
    }
    fwrite(&seeprom, 1, sizeof(seeprom_t), f_eep);
    fclose(f_eep);

    if (memcmp(&seeprom, &seeprom_decrypted, sizeof(seeprom)))
    {
        printf("Dumping decrypted SEEPROM to `sdmc:/seeprom_decrypted.bin`...\n");
        FILE* f_eep = fopen("sdmc:/seeprom_decrypted.bin", "wb");
        if(!f_eep)
        {
            printf("Failed to open sdmc:/seeprom_decrypted.bin.\n");
            goto ret;
        }
        fwrite(&seeprom_decrypted, 1, sizeof(seeprom_t), f_eep);
        fclose(f_eep);
    }

    printf("\nDone!\n");
ret:
    console_power_or_eject_to_return();
}

void dump_espresso(void)
{
    gfx_clear(GFX_ALL, BLACK);

    ppc_dump_bootrom_otp();

ret:
    console_power_or_eject_to_return();
}

#define BOOT0_SIZE      (0x4000)
#define BOOT0_DISABLE   (0x1000)
#define BOOT0_NUM_WIN   (2)

// boot0 can show up at either SRAM window, depending on the SRAM swap bit in LT_SRNPROT
static const u32 boot0_windows[BOOT0_NUM_WIN] = { 0xFFFE0000, 0xFFFF0000 };

// boot0 hides itself by setting LT_BOOT0 bit 12, but the bit can be cleared again.
// While boot0 is mapped, our vectors and SRAM text at 0xFFFF0000 may be gone, so this
// has to run from MEM2 with IRQs/FIQs masked and must not call anything in SRAM.
static u32 _dump_read_boot0(u32* dst)
{
    u32 cookie = irq_kill();

    // write back SRAM lines before the mapping changes, and don't hit stale SRAM lines
    dc_flushrange((void*)boot0_windows[0], 0x20000);
    clear32(LT_BOOT0, BOOT0_DISABLE);
    u32 boot0_reg = read32(LT_BOOT0);

    for (int w = 0; w < BOOT0_NUM_WIN; w++) {
        const vu32* src = (const vu32*)boot0_windows[w];
        for (u32 i = 0; i < BOOT0_SIZE / sizeof(u32); i++)
            *dst++ = src[i];
    }

    // drop the cached ROM lines, they would shadow SRAM
    for (int w = 0; w < BOOT0_NUM_WIN; w++)
        dc_invalidaterange((void*)boot0_windows[w], BOOT0_SIZE);
    set32(LT_BOOT0, BOOT0_DISABLE);
    ic_invalidateall();

    irq_restore(cookie);

    return boot0_reg;
}

void dump_boot0(void)
{
    gfx_clear(GFX_ALL, BLACK);

    u32* buf = memalign(32, BOOT0_SIZE * BOOT0_NUM_WIN);
    if (!buf) {
        printf("Failed to allocate buffer.\n");
        goto ret;
    }

    printf("LT_BOOT0: %08lx, LT_SRNPROT: %08lx\n", read32(LT_BOOT0), read32(LT_SRNPROT));
    printf("Reading boot0...\n");
    u32 boot0_reg = _dump_read_boot0(buf);
    dc_flushrange(buf, BOOT0_SIZE * BOOT0_NUM_WIN);
    printf("LT_BOOT0 while enabled: %08lx\n", boot0_reg);

    u32* boot0 = NULL;
    for (int w = 0; w < BOOT0_NUM_WIN; w++) {
        u32* win = buf + w * (BOOT0_SIZE / sizeof(u32));
        if (memcmp(win, (void*)boot0_windows[w], BOOT0_SIZE)) {
            printf("boot0 found at 0x%08lx\n", boot0_windows[w]);
            boot0 = win;
            break;
        }
    }

    if (!boot0) {
        printf("boot0 did not get mapped (read back SRAM), not writing a dump.\n");
        goto free;
    }

    u32 sha[5];
    sha_hash(boot0, sha, BOOT0_SIZE);
    printf("SHA-1: %08lx%08lx%08lx%08lx%08lx\n", sha[0], sha[1], sha[2], sha[3], sha[4]);

    printf("Dumping boot0 to `sdmc:/boot0.bin`...\n");
    FILE* f_boot0 = fopen("sdmc:/boot0.bin", "wb");
    if (!f_boot0) {
        printf("Failed to open sdmc:/boot0.bin.\n");
        goto free;
    }
    fwrite(boot0, 1, BOOT0_SIZE, f_boot0);
    fclose(f_boot0);

    printf("\nDone!\n");
free:
    free(buf);
ret:
    console_power_or_eject_to_return();
}

void _dump_sync_seeprom_boot1_versions(void)
{
    crypto_read_seeprom();

    if (!crypto_decrypt_verify_seeprom_ptr(&seeprom_decrypted, &seeprom, NULL)) {
        printf("\nSEEPROM failed to verify!\n");
        printf("boot1 version cannot be written to SEEPROM without a valid otp.bin!\n");
        return;
    }

    // Desired versions are kept in locals only; the slot write below
    // is the single place that mutates seeprom_decrypted (version,
    // sector, padding, checksum).
    u16 original_version_1 = seeprom_decrypted.boot1_params.version;
    u16 original_version_2 = seeprom_decrypted.boot1_copy_params.version;
    u16 new_version_1 = original_version_1;
    u16 new_version_2 = original_version_2;
    bool sync_primary = false;
    bool sync_secondary = false;

    {
        int bank = NAND_BANK_SLC;
        if (!(seeprom_decrypted.boot1_params.sector >> 12)) {
            bank = NAND_BANK_SLCCMPT;
        }
        int page = (seeprom_decrypted.boot1_params.sector & 0xFFF) * 0x40;
        nand_initialize(bank);
        nand_read_page(page, nand_page_buf, nand_ecc_buf);

        ancast_header* hdr = (ancast_header*)(nand_page_buf + 0x1A0);

        if (hdr->version == 0xFFFFFFFF || !hdr->version) {
            printf("Refusing to sync NAND boot1 version 0x%04x (erased NAND page?)\n");
        }
        else if (seeprom_decrypted.boot1_params.version != hdr->version) {
            printf("\nSEEPROM boot1 version v%u does not match NAND version v%u!\n", seeprom_decrypted.boot1_params.version, hdr->version);
            printf("Change SEEPROM boot1 version from v%u to v%u?\n", seeprom_decrypted.boot1_params.version, hdr->version);
            if(console_abort_confirmation_power_no_eject_yes()) return;

            sync_primary = true;
            new_version_1 = hdr->version;
        }
    }

    {
        int bank = NAND_BANK_SLC;
        if (!(seeprom_decrypted.boot1_copy_params.sector >> 12)) {
            bank = NAND_BANK_SLCCMPT;
        }
        int page = (seeprom_decrypted.boot1_copy_params.sector & 0xFFF) * 0x40;
        nand_initialize(bank);
        nand_read_page(page, nand_page_buf, nand_ecc_buf);


        ancast_header* hdr = (ancast_header*)(nand_page_buf + 0x1A0);

        if (hdr->version == 0xFFFFFFFF || !hdr->version) {
            printf("Refusing to sync NAND boot1 version 0x%04x (erased NAND page?)\n");
        }
        else if (seeprom_decrypted.boot1_copy_params.version != hdr->version) {
            printf("\nSEEPROM boot1 version v%u does not match NAND version v%u!\n", seeprom_decrypted.boot1_copy_params.version, hdr->version);
            printf("Change SEEPROM boot1 version from v%u to v%u?\n", seeprom_decrypted.boot1_copy_params.version, hdr->version);

            if(console_abort_confirmation_power_no_eject_yes()) return;

            sync_secondary = true;
            new_version_2 = hdr->version;
        }
    }

    if (!sync_primary && !sync_secondary) {
        printf("SEEPROM boot1 versions are already synced with NAND\n");
        return;
    }

    if (!mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        return;
    }
    printf("Done making mandatory backups.\n");

    {
        printf("\n\nSEEPROM will be synced to the following versions:\n");
        printf("Primary:   v%u -> v%u\n", original_version_1, new_version_1);
        printf("Secondary: v%u -> v%u\n", original_version_2, new_version_2);
        printf("Write these values to SEEPROM?\n");

        if(console_abort_confirmation_power_no_eject_yes()) return;
    }

    // Write only the boot1 slots that changed, preserving each slot's
    // existing sector; the slot write recomputes its checksum and
    // verifies by readback.
    if (sync_primary &&
        _dump_seeprom_write_boot1_slot(false, new_version_1,
                                       seeprom_decrypted.boot1_params.sector)) {
        printf("\nFailed to sync the primary boot1 slot.\n");
        return;
    }
    if (sync_secondary &&
        _dump_seeprom_write_boot1_slot(true, new_version_2,
                                       seeprom_decrypted.boot1_copy_params.sector)) {
        printf("\nFailed to sync the secondary boot1 slot.\n");
        return;
    }

    printf("\nSuccess!\n");
}

void dump_sync_seeprom_boot1_versions(void)
{
    gfx_clear(GFX_ALL, BLACK);

    _dump_sync_seeprom_boot1_versions();

    console_power_or_eject_to_return();
}

static void _dump_set_sata_type(int new_sata){
    seeprom_t crypt_verify;
    seeprom_t readback_verify;

    gfx_clear(GFX_ALL, BLACK);

    crypto_read_seeprom();

    if (!crypto_decrypt_verify_seeprom_ptr(&seeprom_decrypted, &seeprom, NULL)) {
        printf("\nSEEPROM failed to verify!\n");
        printf("SEEPROM cannot be written without a valid otp.bin on defuse!\n");
        goto ret;
    }

    if (!mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        goto ret;
    }
    printf("Done making mandatory backups.\n");

    u16 original_sata = seeprom_decrypted.bc.sata_device;
    seeprom_decrypted.bc.sata_device = new_sata; // none TODO

    seeprom_decrypted.bc_crc32 = crc32(&seeprom_decrypted.bc_size, seeprom_decrypted.bc_size - sizeof(u32));

    printf("\n\nSEEPROM will be set to the following SATA devices:\n");
    printf("Primary:   %u (%s) -> %u (%s)\n", original_sata, _dump_sata_type_str(original_sata), seeprom_decrypted.bc.sata_device, _dump_sata_type_str(seeprom_decrypted.bc.sata_device));
    printf("Write these values to SEEPROM?\n");
    if(console_abort_confirmation_power_no_eject_yes()){
        crypto_read_seeprom(); // restore original values
        return;
    }

    if (!crypto_encrypt_verify_seeprom_ptr(&seeprom, &seeprom_decrypted)) {
        goto ret;
    }
    printf("Done verifying.\n");

    seeprom_write(&seeprom.bc.sata_device, offsetof(seeprom_t, bc.sata_device)/2, 1);
    seeprom_write(&seeprom.bc_crc32, offsetof(seeprom_t, bc_crc32)/2, sizeof(seeprom.bc_crc32)/2);
    udelay(10);
    seeprom_read(&readback_verify, 0, sizeof(readback_verify)/2);

    int has_issues = 0;
    if (memcmp(&seeprom, &readback_verify, sizeof(seeprom))) {
        printf("\nSEEPROM write failed!\n");
        printf("Readback did not match!\n");

        u32 new_crc = crc32(&readback_verify.bc_size, readback_verify.bc_size - sizeof(u32));
        if(new_crc == readback_verify.bc_crc32){
            printf("Readback CRC matches???");
        }

        printf("Rename your mandatory backup to `seeprom.bin` and flash it ASAP.\n");

        printf("Read back:");
        u8* printout = (u8*)&readback_verify;
        for (int i = 0; i < sizeof(readback_verify); i++)
        {
            if (i % 16 == 0) {
                printf("\n");
            }
            printf("%02x ", *printout++);
        }
        printf("\n");

        printf("Expected:");
        printout = (u8*)&seeprom;
        for (int i = 0; i < sizeof(seeprom); i++)
        {
            if (i % 16 == 0) {
                printf("\n");
            }
            printf("%02x ", *printout++);
        }
        printf("\n");
        has_issues = 1;
    }

    if (!crypto_decrypt_verify_seeprom_ptr(&crypt_verify, &readback_verify, NULL)) {
        printf("\nSEEPROM CRC32s failed to verify!\n");
        printf("This unit might not boot up without de_Fuse now...\n");
        printf("Rename your mandatory backup to `seeprom.bin` and flash it ASAP.\n");
        has_issues = 1;
    }

    if (!has_issues) {
        printf("\nSuccess!\n");
    }
    else {
        printf("\nDone.\n");
    }

ret:
    menu_close();
    console_power_or_eject_to_return();
    return;
}

static void _dump_toggle_ivs(){
    crypto_read_seeprom();

    //_dump_update_seeprom(_dump_seeprom_toggle_ivsbin, 0);
    static const u16 FLAG_REAL_IVS_MASK = 0x10;
    u16 original_ivs_config = seeprom.external_key_status;
    u16 new_ivs_config = original_ivs_config ^ FLAG_REAL_IVS_MASK;
    printf("Changing IVS Config: 0x%X -> 0x%X\n", original_ivs_config, new_ivs_config);
    printf("%s will be used\n", new_ivs_config & FLAG_REAL_IVS_MASK ? "ivs.bin" : "SEEPROM IVS");
    printf("Write this value to SEEPROM?\n");
    if(console_abort_confirmation_power_no_eject_yes()){
        return;
    }

    if (!mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        goto ret;
    }

    seeprom_write(&new_ivs_config, offsetof(seeprom_t, external_key_status)/2, 1);
    udelay(10);
    seeprom_read(&original_ivs_config, offsetof(seeprom_t, external_key_status)/2, 1);
    if(original_ivs_config != new_ivs_config){
        printf("ERROR: Readback did not match!\n");
        printf("Expected: 0x%X, read back: 0x%X\n");
    } else {
        printf("Success\n");
    }
ret:
    console_power_or_eject_to_return();
    return;
}

// Quick test only: overwrite the stored CRC32 of the primary boot1 slot
// (boot1_params.crc32) with garbage, leaving the encrypted boot1_params
// themselves untouched. Deliberately bypasses crypto_encrypt_verify_seeprom_ptr(),
// which would reject a bad CRC. Restore via "Restore seeprom.bin" (or the
// mandatory backup made here) to undo.
static void dump_corrupt_primary_boot1_checksum(void)
{
    gfx_clear(GFX_ALL, BLACK);

    u32 garbage = 0xDEADBEEF;
    u32 original_crc = 0, readback_crc = 0;

    crypto_read_seeprom();
    original_crc = seeprom.boot1_params.crc32;
    printf("Primary boot1 checksum: 0x%08X -> 0x%08X (garbage)\n", original_crc, garbage);
    printf("WARNING: this corrupts the primary boot1 slot checksum in SEEPROM!\n");
    printf("Write this value to SEEPROM?\n");
    if (console_abort_confirmation_power_no_eject_yes()) {
        goto ret;
    }

    if (!mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        goto ret;
    }

    seeprom_write(&garbage, (offsetof(seeprom_t, boot1_params) + offsetof(boot1_params_t, crc32)) / 2, sizeof(garbage) / 2);
    udelay(10);
    seeprom_read(&readback_crc, (offsetof(seeprom_t, boot1_params) + offsetof(boot1_params_t, crc32)) / 2, sizeof(readback_crc) / 2);
    if (readback_crc != garbage) {
        printf("ERROR: Readback did not match! Expected: 0x%08X, read back: 0x%08X\n", garbage, readback_crc);
    } else {
        printf("Success: primary boot1 checksum is now garbage (0x%08X).\n", garbage);
    }
ret:
    console_power_or_eject_to_return();
}

void dump_set_sata_type(void)
{
    menu_init(&menu_sata);
}

void dump_set_sata_type_1(void)
{
    _dump_set_sata_type(1);
}

void dump_set_sata_type_2(void)
{
    _dump_set_sata_type(2);
}

void dump_set_sata_type_3(void)
{
    _dump_set_sata_type(3);
}

void dump_set_sata_type_4(void)
{
    _dump_set_sata_type(4);
}

void dump_set_sata_type_5(void)
{
    _dump_set_sata_type(5);
}

void dump_set_sata_type_6(void)
{
    _dump_set_sata_type(6);
}

void dump_set_sata_type_7(void)
{
    _dump_set_sata_type(7);
}

void dump_set_sata_type_8(void)
{
    _dump_set_sata_type(8);
}

void dump_restore_seeprom(void)
{
    gfx_clear(GFX_ALL, BLACK);

    seeprom_t to_write;
    seeprom_t crypt_verify;
    seeprom_t readback_verify;

    if (!mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        goto ret;
    }

    {
        printf("Write sdmc:/seeprom.bin to SEEPROM?\n");
        if(console_abort_confirmation_power_no_eject_yes()) return;
    }

    printf("Restoring SEEPROM from `sdmc:/seeprom.bin`...\n");
    FILE* f_eep = fopen("sdmc:/seeprom.bin", "rb");
    if(!f_eep)
    {
        printf("Failed to open sdmc:/seeprom.bin.\n");
        goto ret;
    }
    if (fread(&to_write, 1, sizeof(seeprom_t), f_eep) != sizeof(seeprom_t)) {
        fclose(f_eep);

        printf("sdmc:/seeprom.bin is the wrong size!! Aborting.\n");
        goto ret;
    }
    fclose(f_eep);

    printf("Verifying seeprom.bin...\n");
    if (!crypto_decrypt_verify_seeprom_ptr(&crypt_verify, &to_write, NULL)) {
        printf("\nSEEPROM failed to verify!\n");
        printf("(A valid otp.bin is required)\n");
        goto ret;
    }
    else {
        printf("Everything verified!\n\n");

        printf("Last chance: Are you sure you want to write SEEPROM?\n");
        printf("If you write an invalid SEEPROM and then fail to backup\n");
        printf("otp.bin, you will NOT be able to recover your Wii U!\n\n");

        printf("A missing otp.bin can ONLY be recovered with a valid\n");
        printf("seeprom.bin from the SAME Wii U, and a missing seeprom.bin\n");
        printf("can ONLY be partially recovered (enough to boot) with a\n");
        printf(" valid otp.bin from the SAME Wii U!\n\n");

        printf("If you lose BOTH otp.bin and seeprom.bin, you will be FORCED to\n");
        printf("use a donor copy from another Wii U.\n");
        printf("This *may* mean forfeiting the ability to play online!\n");
        printf("This WILL mean saves stored on NAND or USBs will be unrecoverable!\n");
        printf("This WILL mean your disk drive will no longer be usable!\n\n");

        printf("This is like, the one limitation of de_Fuse lol.\n");
        printf("You probably don't want to be here unless you're a developer\n");
        printf("and know what you're doing.\n\n");

        smc_get_events(); // Eat all existing events
        udelay(3000*1000);
        smc_get_events(); // Eat all existing events

        printf("Write sdmc:/seeprom.bin to SEEPROM?\n");
        if(console_konami_code()) return;
    }

    {
        int bank = NAND_BANK_SLC;
        if (!(crypt_verify.boot1_params.sector >> 12)) {
            bank = NAND_BANK_SLCCMPT;
        }
        int page = (crypt_verify.boot1_params.sector & 0xFFF) * 0x40;
        nand_initialize(bank);
        nand_read_page(page, nand_page_buf, nand_ecc_buf);

        ancast_header* hdr = (ancast_header*)(nand_page_buf + 0x1A0);

        if (crypt_verify.boot1_params.version != hdr->version) {
            printf("WARNING: SEEPROM boot1 version v%u does not match NAND version v%u!\n", crypt_verify.boot1_params.version, hdr->version);
            printf("Continue writing sdmc:/seeprom.bin to SEEPROM?\n");
            if(console_abort_confirmation_power_no_eject_yes()) return;
        }
    }

    {
        int bank = NAND_BANK_SLC;
        if (!(crypt_verify.boot1_copy_params.sector >> 12)) {
            bank = NAND_BANK_SLCCMPT;
        }
        int page = (crypt_verify.boot1_copy_params.sector & 0xFFF) * 0x40;
        nand_initialize(bank);
        nand_read_page(page, nand_page_buf, nand_ecc_buf);

        ancast_header* hdr = (ancast_header*)(nand_page_buf + 0x1A0);

        if (crypt_verify.boot1_copy_params.version != hdr->version) {
            printf("WARNING: SEEPROM boot1 version v%u does not match NAND version v%u!\n", crypt_verify.boot1_copy_params.version, hdr->version);
            printf("Continue writing sdmc:/seeprom.bin to SEEPROM?\n");
            if(console_abort_confirmation_power_no_eject_yes()) return;
        }
    }

    seeprom_write(&to_write, 0, sizeof(to_write)/2);
    seeprom_read(&readback_verify, 0, sizeof(readback_verify)/2);

    int has_issues = 0;
    if (memcmp(&to_write, &readback_verify, sizeof(to_write))) {
        printf("SEEPROM write failed!\n");
        printf("Readback did not match!\n");
        has_issues = 1;
    }
    else {
        memcpy(&seeprom, &to_write, sizeof(to_write)); // Update RAM copy
    }

    if (!crypto_decrypt_verify_seeprom_ptr(&crypt_verify, &readback_verify, NULL)) {
        printf("SEEPROM CRC32s failed to verify!\n");
        printf("This unit might not boot up without de_Fuse now...\n");
        has_issues = 1;
    }

    if (!has_issues) {
        printf("\nSuccess!\n");
    }
    else {
        printf("\nDone.\n");
    }

ret:
    console_power_or_eject_to_return();
}

int _dump_mlc(u32 base)
{
    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    if(mlc_init()){
        printf("Error initilizing MLC\n");
        return -1;
    }

    const u32 mlc_sectors = dump_get_iosu_mlc_sectors();
    if(mlc_sectors == -1){
        printf("Error getting MLC size\n");
        return -1;
    }

    int res = 0, mres = 0, sres = 0;
    if(base == 0) return -2;

    // This uses "async" read/write functions, combined with double buffering to achieve a
    // much faster dump. This works because these are two separate host controllers using DMA.
    // Instead of running a single command and waiting for completion, we queue both commands
    // and then wait for them both to complete at the end of each iteration.
    struct sdmmc_command mlc_cmd = {0}, sdcard_cmd = {0};

    u8* sector_buf1 = memalign(32, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX);
    u8* sector_buf2 = memalign(32, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX);

    u8* mlc_buf = sector_buf2;
    u8* sdcard_buf = sector_buf1;

    // Fill one of the buffers in advance, so SD card has something to work with.
    do res = mlc_read(0, SDHC_BLOCK_COUNT_MAX, sdcard_buf);
    while(res);

    // Do one less iteration than we need, due to having to special case the start and end.
    u32 sdcard_sector = base;
    for(u32 sector = SDHC_BLOCK_COUNT_MAX; sector < mlc_sectors; sector += SDHC_BLOCK_COUNT_MAX)
    {
        int complete = 0;
        // Make sure to retry until the command succeeded, probably superfluous but harmless...
        while(complete != 0b11) {
            // Issue commands if we didn't already complete them.
            if(!(complete & 0b01))
                mres = mlc_start_read(sector, SDHC_BLOCK_COUNT_MAX, mlc_buf, &mlc_cmd);
            if(!(complete & 0b10))
                sres = sdcard_start_write(sdcard_sector, SDHC_BLOCK_COUNT_MAX, sdcard_buf, &sdcard_cmd);

            // Only end the command if starting it succeeded.
            // If starting and ending the command succeeds, mark it as complete.
            if(!(complete & 0b01) && mres == 0) {
                mres = mlc_end_read(&mlc_cmd);
                if(mres == 0) complete |= 0b01;
            }
            if(!(complete & 0b10) && sres == 0) {
                sres = sdcard_end_write(&sdcard_cmd);
                if(sres == 0) complete |= 0b10;
            }
        }

        // Swap buffers.
        if(mlc_buf == sector_buf1) {
            mlc_buf = sector_buf2;
            sdcard_buf = sector_buf1;
        } else {
            mlc_buf = sector_buf1;
            sdcard_buf = sector_buf2;
        }

        sdcard_sector += SDHC_BLOCK_COUNT_MAX;

        if((sector % 0x10000) == 0) {
            printf("MLC: Sector 0x%08lX completed\n", sector);
        }
    }

    // Finish up the last iteration.
    do res = sdcard_write(sdcard_sector, SDHC_BLOCK_COUNT_MAX, sdcard_buf);
    while(res);

    free(sector_buf1);
    free(sector_buf2);

    return 0;
}

int _dump_restore_mlc(u32 base)
{
    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    if(mlc_init()){
        printf("Error initilizing MLC\n");
        return -2;
    }

    const u32 mlc_sectors = dump_get_iosu_mlc_sectors();
    if(mlc_sectors == -1){
        printf("Error getting MLC size\n");
        return -2;
    }

    int res = 0, mres = 0, sres = 0;
    if(base == 0) return -3;

    // This uses "async" read/write functions, combined with double buffering to achieve a
    // much faster dump. This works because these are two separate host controllers using DMA.
    // Instead of running a single command and waiting for completion, we queue both commands
    // and then wait for them both to complete at the end of each iteration.
    struct sdmmc_command mlc_cmd = {0}, sdcard_cmd = {0};

    u8* sector_buf1 = memalign(32, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX);
    u8* sector_buf2 = memalign(32, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX);

    u8* mlc_buf = sector_buf2;
    u8* sdcard_buf = sector_buf1;

    // Fill one of the buffers in advance, so SD card has something to work with.
    do res = sdcard_read(base, SDHC_BLOCK_COUNT_MAX, mlc_buf);
    while(res);

    // Read first block from MLC to compare against for safety checks.
    do res = mlc_read(0, SDHC_BLOCK_COUNT_MAX, sdcard_buf);
    while(res);

    bool allzero = true;
    for(size_t i = 0; i < SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX; i++){
        if(sdcard_buf[i]){
            allzero = false;
            break;
        }
    }
    // Check to see if the first block matches, if so, ask the user if they want to continue.
    if(allzero){
        printf("MLC: First block is empty, continue restoring?\n");
    } else if(memcmp(sdcard_buf, mlc_buf, SDMMC_DEFAULT_BLOCKLEN * SDHC_BLOCK_COUNT_MAX) == 0) {
        printf("MLC: First blocks match, continue restoring?\n");
    } else {
        printf("MLC: First blocks do not match!\n");
        printf("MLC: Aborting restore.\n");
        return -3;
    }
    if(console_abort_confirmation_power_no_eject_yes())
        return -4;
    printf("MLC: Continuing restore...\n");

    // Do one less iteration than we need, due to having to special case the start and end.
    u32 sdcard_sector = base + SDHC_BLOCK_COUNT_MAX;
    u32 mlc_sector = 0;

    while(mlc_sector < (mlc_sectors - SDHC_BLOCK_COUNT_MAX))
    {
        int complete = 0;
        int retries = 0;
        // Make sure to retry until the command succeeded, probably superfluous but harmless...
        while(complete != 0b11) {
            // Issue commands if we didn't already complete them.
            if(!(complete & 0b01))
                sres = sdcard_start_read(sdcard_sector, SDHC_BLOCK_COUNT_MAX, sdcard_buf, &sdcard_cmd);
            if(!(complete & 0b10))
                mres = mlc_start_write(mlc_sector, SDHC_BLOCK_COUNT_MAX, mlc_buf, &mlc_cmd);

            // Only end the command if starting it succeeded.
            // If starting and ending the command succeeds, mark it as complete.
            if(!(complete & 0b01) && sres == 0) {
                sres = sdcard_end_read(&sdcard_cmd);
                if(sres == 0) complete |= 0b01;
            }
            if(!(complete & 0b10) && mres == 0) {
                mres = mlc_end_write(&mlc_cmd);
                if(mres == 0) complete |= 0b10;
            }

            if (retries > 9999999) {
                printf("MLC: Still working on sector 0x%08lX\n", mlc_sector);
                retries = 0;
            }

            retries++;
        }

        // Swap buffers.
        if(mlc_buf == sector_buf1) {
            mlc_buf = sector_buf2;
            sdcard_buf = sector_buf1;
        } else {
            mlc_buf = sector_buf1;
            sdcard_buf = sector_buf2;
        }

        if((mlc_sector % 0x10000) == 0) {
            printf("MLC: Sector 0x%08lX written\n", mlc_sector);
        }

        sdcard_sector += SDHC_BLOCK_COUNT_MAX;
        mlc_sector += SDHC_BLOCK_COUNT_MAX;
    }

    // Finish up the last iteration.
    do res = mlc_write(mlc_sector, SDHC_BLOCK_COUNT_MAX, mlc_buf);
    while(res);

    free(sector_buf1);
    free(sector_buf2);

    return 0;
}

int _dump_slc_raw(u32 bank, int boot1_only)
{
    #define PAGES_PER_ITERATION (0x10)
    #define TOTAL_ITERATIONS ((boot1_only ? BOOT1_MAX_PAGE : NAND_MAX_PAGE) / PAGES_PER_ITERATION)

    static u8 file_buf[PAGES_PER_ITERATION][PAGE_SIZE + PAGE_SPARE_SIZE];

    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    const char* name = NULL;
    switch(bank) {
        case NAND_BANK_SLC: name = "SLC"; break;
        case NAND_BANK_SLCCMPT: name = "SLCCMPT"; break;
        default: return -2;
    }

    char path[64] = {0};
    if (!boot1_only) {
        sprintf(path, "%s.RAW", name);
    }
    else {
        sprintf(path, "BOOT1_%s.RAW", name);
    }

    FIL file = {0}; FRESULT fres = 0; UINT btx = 0;
    fres = f_open(&file, path, FA_READ | FA_WRITE | FA_CREATE_ALWAYS);
    if(fres != FR_OK) {
        printf("Failed to open %s (%d).\n", path, fres);
        return -3;
    }

    printf("Initializing %s...\n", name);
    nand_initialize(bank);

    for(u32 i = 0; i < TOTAL_ITERATIONS; i++)
    {
        u32 page_base = i * PAGES_PER_ITERATION;
        for(u32 page = 0; page < PAGES_PER_ITERATION; page++)
        {
            nand_read_page(page_base + page, nand_page_buf, nand_ecc_buf);
            nand_correct(page_base + page, nand_page_buf, nand_ecc_buf);

            memcpy(file_buf[page], nand_page_buf, PAGE_SIZE);
            memcpy(file_buf[page] + PAGE_SIZE, nand_ecc_buf, PAGE_SPARE_SIZE);
        }

        fres = f_write(&file, file_buf, sizeof(file_buf), &btx);
        if(fres != FR_OK || btx != sizeof(file_buf)) {
            f_close(&file);
            printf("Failed to write %s (%d).\n", path, fres);
            return -4;
        }

        if((i % 0x100) == 0) {
            printf("%s-RAW: Page 0x%05lX / 0x%05lX completed\n", name, page_base, PAGES_PER_ITERATION * TOTAL_ITERATIONS);
        }
    }

    fres = f_close(&file);
    if(fres != FR_OK) {
        printf("Failed to close %s (%d).\n", path, fres);
        return -5;
    }

    return 0;

    #undef PAGES_PER_ITERATION
    #undef TOTAL_ITERATIONS
}

void _dump_print_superblocks(int volume){
    printf("Initializing...\n");
    isfs_init(volume);
    gfx_clear(GFX_ALL, BLACK);
    isfs_ctx *slc = isfs_get_volume(volume);
    isfshax_super *superblock = memalign(NAND_DATA_ALIGN, ISFSSUPER_SIZE);
    for(int slot=0; slot<slc->super_count; slot++){
        if(slot == 32){
            console_power_to_continue();
            gfx_clear(GFX_ALL, BLACK);
        }
        int res = isfs_read_super(slc, superblock, slot);
        if(res < 0){
            printf("Slot %d: READ ERROR %d\n", slot, res);
            continue;
        }
        int magic[2] = { *(int*)superblock->magic };
        printf("Slot %d: generation: 0x%08X, magic: 0x%08X (%4s)\n", slot,
                superblock->generation, magic[0], magic);
        if(superblock->generation>=ISFSHAX_GENERATION_FIRST){
            printf(" isfshax: gen: 0x%08X, genbase: 0x%08X, index: 0x%08X, magic: 0x%08X, slots: [0x%x, 0x%x, 0x%x, 0x%x]\n",
            superblock->isfshax.generation, superblock->isfshax.generationbase,
            superblock->isfshax.index, superblock->isfshax.magic, *(u8*)(superblock->isfshax.slots),
            *(u8*)(superblock->isfshax.slots+1),*(u8*)(superblock->isfshax.slots+2),*(u8*)(superblock->isfshax.slots+3));
        }
    }
    console_power_to_continue();
}

void dump_print_slc_superblocks(void){
    _dump_print_superblocks(ISFSVOL_SLC);
}

static bool check_all32(u8* arr, u32 length, u8 value){
    for(u32 i=0; i<length; i++){
        if(arr[i] != value)
            return true;
    }
    return false;
}

static u8* dump_get_new_super(FIL *f, isfs_ctx *ctx, bool *same_slots){
    isfs_ctx file_ctx = *ctx;
    file_ctx.file = f;
    file_ctx.super = memalign(NAND_DATA_ALIGN, ISFSSUPER_SIZE);
    int res = isfs_load_super(&file_ctx);
    if(res){
        free(file_ctx.super);
        return NULL;
    }
    *same_slots = false;
    if(file_ctx.isfshax){
        *same_slots = !memcmp(file_ctx.isfshax_slots, ctx->isfshax_slots, ISFSHAX_REDUNDANCY);
    }
    for(int i=0; i<ISFSHAX_REDUNDANCY; i++){
        isfs_super_mark_slot(&file_ctx, file_ctx.isfshax_slots[i], FAT_CLUSTER_RESERVED);
    }
    for(int i=0; i<ISFSHAX_REDUNDANCY; i++){
        isfs_super_mark_slot(&file_ctx, file_ctx.isfshax_slots[i], FAT_CLUSTER_BAD);
    }

    return file_ctx.super;
}

static const u8 boot1_8377_sha1[20] = {
    0xef, 0x94, 0x3f, 0xf2, 0xb4, 0x30, 0x57, 0x6a, 0xdb, 0x2f,
    0x10, 0x5a, 0xa4, 0xe5, 0x76, 0x74, 0x42, 0x2c, 0x01, 0x88
};

static bool _dump_check_boot1_allowed(const u8 *data, bool is_raw)
{
    if (crypto_otp_is_de_Fused || main_loaded_from_ptb)
        return true;

    u8 sha[20];
    if (!is_raw) {
        sha_hash(data, sha, (BOOT1_MAX_PAGE / 2) * PAGE_SIZE);
    } else {
        sha_ctx ctx;
        sha_init(&ctx);
        for (u32 page = 0; page < BOOT1_MAX_PAGE / 2; page++) {
            sha_update(&ctx, data + page * (PAGE_SIZE + PAGE_SPARE_SIZE), PAGE_SIZE);
        }
        sha_final(&ctx, sha);
    }

    if (memcmp(sha, boot1_8377_sha1, sizeof(sha)) != 0) {
        printf("Boot1 restore not allowed without defuse or PTB (only boot1 v8377 is allowed)!\n");
        return false;
    }

    return true;
}

static void _dump_program_raw_block(u32 page_base, const u8 *block_buf, bool nand_test,
                                    u32 *program_test_failed, u32 *program_test_failed_blocks,
                                    u32 *erase_test_failed, u32 *erase_test_failed_blocks)
{
    #define PAGE_STRIDE (PAGE_SIZE + PAGE_SPARE_SIZE)

    if (nand_test) {
        bool is_badblock = false;
        //Test if page can be fully programmed to 0
        for (u32 page = 0; page < BLOCK_PAGES; page++) {
            memset32(nand_page_buf, 0, PAGE_SIZE);
            memset32(nand_ecc_buf, 0, PAGE_SPARE_SIZE);
            nand_write_page(page_base + page, nand_page_buf, nand_ecc_buf);
            memset32(nand_page_buf, 0xffffffff, PAGE_SIZE);
            memset32(nand_ecc_buf, 0xffffffff, PAGE_SPARE_SIZE);
            nand_read_page(page_base + page, nand_page_buf, nand_ecc_buf);
            if (check_all32(nand_page_buf, PAGE_SIZE, 0)) {
                printf("Page 0x%05lX failed program test\n", page_base + page);
                (*program_test_failed)++;
                if (!is_badblock) {
                    is_badblock = true;
                    (*program_test_failed_blocks)++;
                }
            }
        }
    }

    nand_erase_block(page_base);

    if (nand_test) {
        bool is_badblock = false;
        // Test if page can be fully erased to ff
        for (u32 page = 0; page < BLOCK_PAGES; page++) {
            memset32(nand_page_buf, 0, PAGE_SIZE);
            memset32(nand_ecc_buf, 0, PAGE_SPARE_SIZE);
            nand_read_page(page_base + page, nand_page_buf, nand_ecc_buf);
            if (check_all32(nand_page_buf, PAGE_SIZE, 0xff)) {
                printf("Page 0x%05lX failed erase test\n", page_base + page);
                (*erase_test_failed)++;
                if (!is_badblock) {
                    is_badblock = true;
                    (*erase_test_failed_blocks)++;
                }
            }
        }
    }

    for (u32 page = 0; page < BLOCK_PAGES; page++) {
        memcpy(nand_page_buf, &block_buf[page * PAGE_STRIDE], PAGE_STRIDE);
        memcpy(nand_ecc_buf, &block_buf[(page * PAGE_STRIDE) + PAGE_SIZE], PAGE_SPARE_SIZE);
        memcpy(nand_ecc_buf + PAGE_SPARE_SIZE, nand_ecc_buf + PAGE_SPARE_SIZE - 0x10, 0x10);

        int is_cleared = 1;
        for (int j = 0; j < PAGE_STRIDE; j++) {
            if (block_buf[(page * PAGE_STRIDE) + j] != 0xFF) {
                is_cleared = 0;
                break;
            }
        }

        // Don't need to program unprogrammed pages
        if (!is_cleared) {
            nand_write_page_raw(page_base + page, nand_page_buf, nand_ecc_buf);
        }

        nand_read_page(page_base + page, nand_page_buf, nand_ecc_buf);

        if (memcmp(nand_page_buf, &block_buf[page * PAGE_STRIDE], PAGE_STRIDE)) {
            printf("Failed to program page: 0x%05lX\n", page_base + page);
        }
    }

    #undef PAGE_STRIDE
}

// The only boot1 locations accepted: primary = SLC block 0, secondary = SLC
// block 1 (SEEPROM unified sectors NAND_BLOCK_COUNT and NAND_BLOCK_COUNT + 1;
// bit 12 selects the SLC bank, the low 12 bits are the block number).
// _dump_boot1_flash_preflight enforces these, so flashers use them directly
// instead of resolving the SEEPROM sectors.
#define BOOT1_PRIMARY_SECTOR   NAND_BLOCK_COUNT
#define BOOT1_SECONDARY_SECTOR (NAND_BLOCK_COUNT + 1)
#define BOOT1_PRIMARY_BANK     NAND_BANK_SLC
#define BOOT1_PRIMARY_BLOCK    0
#define BOOT1_SECONDARY_BANK   NAND_BANK_SLC
#define BOOT1_SECONDARY_BLOCK  1

static bool _dump_seeprom_unavailable_rescue()
{
    if (!crypto_otp_is_de_Fused)
        return false;

    printf("\nThe SEEPROM can't be decrypted (missing otp.bin?).\n");
    printf("Its boot1 sectors and versions can neither be checked nor updated.\n");
    printf("Flash the boot1 to the standard SLC blocks 0 and 1 WITHOUT touching\n");
    printf("the SEEPROM? (E.g. for a freshly soldered SLC with no boot1 on it.)\n");
    if (console_abort_confirmation_power_no_eject_yes()) {
        printf("Refusing to flash - the SEEPROM can't be verified.\n");
        return false;
    }

    printf("\nWARNING: the SEEPROM is NOT verified and NOT updated!\n");
    printf("The boot1 versions recorded in it stay at their old values.\n");
    printf("Make sure the version of the boot1 you are flashing matches the version\n");
    printf("recorded in the SEEPROM - boot0 boots by SEEPROM version, so a mismatch\n");
    printf("may leave the console booting the old copy.\n");
    return true;
}

// boot0 boots the highest-version SEEPROM slot with valid crc. 
// Returns -1 to refuse, 0 = secondary first, 1 = primary first. A bad-CRC
// slot (bad_crc_mask 2 = primary, 4 = secondary) is ignored by boot0, so
// flash it first, judging versions by the good slot only; likewise go
// primary-first when the secondary is newer (a previous flash died
// mid-way and boot0 boots the good secondary).
static int _dump_boot1_flash_preflight(u16 image_version, int bad_crc_mask)
{
    u16 primary_version = seeprom_decrypted.boot1_params.version;
    u16 secondary_version = seeprom_decrypted.boot1_copy_params.version;

    u16 primary_sector = seeprom_decrypted.boot1_params.sector;
    u16 secondary_sector = seeprom_decrypted.boot1_copy_params.sector;

    if (primary_sector != BOOT1_PRIMARY_SECTOR || secondary_sector != BOOT1_SECONDARY_SECTOR) {
        printf("SEEPROM boot1 sectors (primary 0x%04X, secondary 0x%04X) do not point to the expected SLC blocks 0 and 1 (sectors 0x%04X/0x%04X)!\n",
               primary_sector, secondary_sector, BOOT1_PRIMARY_SECTOR, BOOT1_SECONDARY_SECTOR);
        printf("Refusing to flash - unexpected boot1 sectors indicate something is wrong with the SEEPROM. Please ask for help.\n");
        return -1;
    }

    if (image_version == 0 || image_version == 0xFFFF) {
        printf("Boot1 image header version v%u is invalid (erased/uninitialized?). Refusing to flash.\n", image_version);
        return -1;
    }

    bool primary_bad = (bad_crc_mask & 2) && !(bad_crc_mask & 4);
    bool secondary_bad = (bad_crc_mask & 4) && !(bad_crc_mask & 2);

    // boot0 ignores a bad-checksum slot, so only the good slot's version
    // can be downgraded from (or upgraded past).
    u16 highest_version = primary_bad ? secondary_version
                       : secondary_bad ? primary_version
                       : secondary_version > primary_version ? secondary_version : primary_version;
    const char *highest_slot = primary_bad ? "secondary"
                            : secondary_bad ? "primary"
                            : secondary_version > primary_version ? "secondary" : "primary";

    if (image_version < highest_version) {
        printf("WARNING: downgrading boot1 from v%u (%s) to v%u.\n", highest_version, highest_slot, image_version);
    }

    if (primary_bad) {
        printf("Primary boot1 slot has a bad checksum - flashing the primary first, so a good slot stays enabled.\n");
        return 1;
    }
    if (secondary_bad) {
        printf("Secondary boot1 slot has a bad checksum - flashing the secondary first, so a good slot stays enabled.\n");
        return 0;
    }
    if (secondary_version > primary_version) {
        // Resuming a flash that stopped after the secondary was updated:
        // boot0 boots the (good) secondary, so the primary is safe to
        // erase first. Re-flashing the secondary first would erase the
        // copy currently in use.
        printf("SEEPROM secondary boot1 version v%u is newer than primary v%u - flashing the primary first.\n", secondary_version, primary_version);
        return 1;
    } else if (image_version == highest_version) {
        printf("Boot1 image version v%u matches the highest SEEPROM version - only copies that differ from the image will be flashed.\n", image_version);
    }

    return 0;
}

// Whether SLC block `block` already holds the boot1 image. Only the
// first BOOT1_MAX_PAGE/2 pages are meaningful - boot1 only reads the
// first 64 KiB, the rest of the block is padding - so mismatches there
// (and in the spare/ECC area) are ignored. Returns false on any
// meaningful mismatch or uncorrectable ECC.
static bool _dump_boot1_block_matches(u32 block, const u8 *image, bool is_raw)
{
    #define PAGE_STRIDE (PAGE_SIZE + PAGE_SPARE_SIZE)
    nand_initialize(NAND_BANK_SLC);
    for (u32 page = 0; page < BOOT1_MAX_PAGE / 2; page++) {
        if (nand_read_page(block * BLOCK_PAGES + page, nand_page_buf, nand_ecc_buf) ||
            nand_correct(block * BLOCK_PAGES + page, nand_page_buf, nand_ecc_buf) == NAND_ECC_UNCORRECTABLE) {
            return false;
        }
        const u8 *expected = is_raw ? image + page * PAGE_STRIDE : image + page * PAGE_SIZE;
        if (memcmp(nand_page_buf, expected, PAGE_SIZE)) {
            return false;
        }
    }
    return true;
    #undef PAGE_STRIDE
}


// Disable a boot1 slot by writing all 0xFFFF to its 16 SEEPROM bytes
static int _dump_seeprom_disable_boot1_slot(bool secondary)
{
    static const u16 erased[8] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                                   0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
    u16 readback[8];
    int slot_offset = secondary ? offsetof(seeprom_t, boot1_copy_params) / 2
                                : offsetof(seeprom_t, boot1_params) / 2;
    seeprom_write((void *)erased, slot_offset, 8);
    udelay(10);
    seeprom_read(readback, slot_offset, 8);
    if (memcmp(readback, erased, sizeof(erased))) {
        printf("SEEPROM erase failed! Readback did not match!\n");
        return -1;
    }
    return 0;
}

// (Re-)write a boot1 slot from scratch - only call this after the block
// was flashed and verified to match the image. All fields are set
// canonically (version, given sector, zeroed padding) and the
// checksum is recomputed. Only this slot's 16 bytes are written.
// Returns 0 on success, -1 on failure.
static int _dump_seeprom_write_boot1_slot(bool secondary, u16 new_version, u16 sector)
{
    seeprom_t readback_verify;

    boot1_params_t *params = secondary ? &seeprom_decrypted.boot1_copy_params
                                       : &seeprom_decrypted.boot1_params;
    params->version = new_version;
    params->sector = sector;
    memset(params->empty, 0, sizeof(params->empty));
    params->crc32 = crc32(params, 0xC);

    crypto_encrypt_seeprom_slot(&seeprom, &seeprom_decrypted, secondary);

    int slot_offset = secondary ? offsetof(seeprom_t, boot1_copy_params) / 2
                                : offsetof(seeprom_t, boot1_params) / 2;
    const void *slot = secondary ? (const void *)&seeprom.boot1_copy_params
                                 : (const void *)&seeprom.boot1_params;
    // Skip the write entirely when the hardware already holds exactly
    // these encrypted bytes (e.g. block matched and slot was already
    // canonical with a good checksum).
    u16 current[8];
    seeprom_read(current, slot_offset, 8);
    if (!memcmp(current, slot, 16))
        return 0;
    seeprom_write((void *)slot, slot_offset, 8);
    udelay(10);
    seeprom_read(&readback_verify, 0, sizeof(readback_verify) / 2);
    // Only the written slot is encrypted in &seeprom; the other slot
    // still holds decrypted plaintext there.
    if (secondary ? memcmp(&readback_verify.boot1_copy_params, &seeprom.boot1_copy_params, 16)
                  : memcmp(&readback_verify.boot1_params, &seeprom.boot1_params, 16)) {
        printf("SEEPROM write failed! Readback did not match!\n");
        printf("Rename your mandatory backup to `seeprom.bin` and flash it ASAP.\n");
        return -1;
    }
    return 0;
}


// Flash one boot1 copy (one NAND block) through ISFS with readback verify.
// The target bank/block comes from the SEEPROM, not from the menu selection.
// No HMAC: stock boot1 spares carry no HMAC, only ECC.
static int _dump_flash_boot1_block(u32 bank, u32 block, const u8 *file_buf)
{
    isfs_ctx* ctx = (bank == NAND_BANK_SLC) ? isfs_get_volume(ISFSVOL_SLC)
                                            : isfs_get_volume(ISFSVOL_SLCCMPT);
    if (!ctx) return -1;
    return isfs_write_volume(ctx, block * BLOCK_CLUSTERS, BLOCK_CLUSTERS,
                             ISFSVOL_FLAG_READBACK, NULL, (u8*)file_buf);
}


int _dump_restore_slc_raw(u32 bank, bool nand_test)
{
    int ret = 0;

    #define PAGE_STRIDE (PAGE_SIZE + PAGE_SPARE_SIZE)
    #define FILE_BUF_SIZE (BLOCK_PAGES * PAGE_STRIDE)

    static u8 file_buf[FILE_BUF_SIZE];

    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    const char* name = NULL;
    switch(bank) {
        case NAND_BANK_SLC: name = "SLC"; break;
        case NAND_BANK_SLCCMPT: name = "SLCCMPT"; break;
        default: return -2;
    }

    char path[64] = {0};
    sprintf(path, "%s.RAW", name);

    // Make sure the user is dedicated (and require a difficult button press)
    smc_get_events(); // Eat all existing events
    printf("Write sdmc:/%s to %s?\n", path, name);
    if (console_abort_confirmation_power_no_eject_yes()) return 0;

    FIL file = {0}; FRESULT fres = 0; UINT btx = 0;
    fres = f_open(&file, path, FA_READ);
    if(fres != FR_OK) {
        printf("Failed to open %s (%d).\n", path, fres);
        return -3;
    }

    u64 nand_file_size = f_size(&file);
    u64 nand_file_size_expected = NAND_MAX_PAGE * PAGE_STRIDE;
    if (nand_file_size != nand_file_size_expected) {
        f_close(&file);
        printf("Invalid file size! Expected 0x%llx, got 0x%llx.\n", nand_file_size_expected, nand_file_size);
        return -3;
    }

    isfs_ctx *ctx = NULL;
    bool protect_isfshax = false;
    u32 boot1_page = 0, boot1_copy_page = 0;
    if (bank == NAND_BANK_SLC) {
        isfs_init(ISFSVOL_SLC);
        if(!isfs_slc_has_isfshax_installed() && !crypto_otp_is_de_Fused && !main_loaded_from_ptb){
            printf("SLC Restore not allowed!\nNeither ISFShax nor defuse is detected\nSLC restore could brick the consolse.\n");
            f_close(&file);
            return -5;
        }
        if(!crypto_otp_is_de_Fused && !main_loaded_from_ptb){
            printf("Defuse not detected. boot1 and ISFShax superblocks will be protected during restore\nISFShax Superblocks: ");
            ctx = isfs_get_volume(ISFSVOL_SLC);
            for(int i = 0; i<ISFSHAX_REDUNDANCY; i++)
                printf("%u ", ctx->isfshax_slots[i]);
            printf("\n");
            protect_isfshax = true;
            u16 boot1_sector = seeprom_decrypted.boot1_params.sector;
            u16 boot1_copy_sector = seeprom_decrypted.boot1_copy_params.sector;
            boot1_page = (boot1_sector & 0xFFF) * 0x40;
            boot1_copy_page = (boot1_copy_sector & 0xFFF) * 0x40;
            printf("boot1 sectors: 0x%04X and 0x%04X (pages: 0x%X and 0x%X)\n",
                   boot1_sector, boot1_copy_sector, boot1_page, boot1_copy_page);
            // boot1 uses unified addressing where SLCCMPT comes first, so SLC
            // block N is at sector NAND_BLOCK_COUNT + N. Both copies are expected
            // in the first two blocks of SLC. Anything else (e.g. pointing into
            // SLCCMPT) means we would protect the wrong blocks, so refuse.
            if (boot1_sector < NAND_BLOCK_COUNT || boot1_sector >= NAND_BLOCK_COUNT + ISFS_BOOT1_BLOCKS ||
                boot1_copy_sector < NAND_BLOCK_COUNT || boot1_copy_sector >= NAND_BLOCK_COUNT + ISFS_BOOT1_BLOCKS) {
                f_close(&file);
                printf("boot1 sectors 0x%04X and 0x%04X are not in the first two blocks of SLC, refusing restore!\n",
                       boot1_sector, boot1_copy_sector);
                return -8;
            }
        }
    }

    fres = f_read(&file, file_buf, PAGE_STRIDE, &btx);
    if(fres != FR_OK || btx != PAGE_STRIDE) {
        f_close(&file);
        printf("Failed to read %s (%d).\n", path, fres);
        return -4;
    }

    u32 total_pages = NAND_MAX_PAGE;

    if(!protect_isfshax){
        printf("Unmounting ISFSs\n");
        isfs_fini();
    } else {
        bool same_slots;
        u8 *new_super = dump_get_new_super(&file, ctx, &same_slots);
        if(!new_super){
            printf("Error finding supberblock in %s\n", name);
            return -6;
        }
        if(same_slots){
            printf("isfshax superblocks line up\n");
        } else {
            int found_isfshax_super = 0;
            for(u32 slot=0; slot<ctx->super_count; slot++){
                if(isfs_is_isfshax_super(ctx, slot))
                    found_isfshax_super++;
            }
            if(found_isfshax_super != ISFSHAX_REDUNDANCY){
                printf("Error: Found %d isfshax superblocks, expected %d\n", found_isfshax_super, ISFSHAX_REDUNDANCY);
                return -7;
            }
            
            printf("isfshax superblocks don't line up\n");
            total_pages -= ctx->super_count * ISFSSUPER_CLUSTERS * CLUSTER_PAGES;
            printf("Clean out superblocks\n");
            for(u32 slot=0; slot<ctx->super_count; slot++){
                if(isfs_is_isfshax_super(ctx, slot))
                    continue;
                u32 page = NAND_MAX_PAGE - (ctx->super_count - slot) * CLUSTER_PAGES * ISFSSUPER_CLUSTERS;
                nand_erase_block(page);
            }
            printf("Commit latest superblock\n");
            free(ctx->super);
            ctx->super = new_super;
            isfs_commit_super(ctx);
        }
    }

    fres = f_rewind(&file);
    if(fres != FR_OK) {
        f_close(&file);
        printf("Failed to rewind %s (%d).\n", path, fres);
        return -3;
    }

    printf("Initializing %s...\n", name);
    nand_initialize(bank);

    u32 program_test_failed = 0;
    u32 program_test_failed_blocks = 0;
    u32 erase_test_failed = 0;
    u32 erase_test_failed_blocks = 0;
    u32 program_failed = 0;


    for(u32 page_base=0; page_base < total_pages; page_base += BLOCK_PAGES){
        fres = f_read(&file, file_buf, FILE_BUF_SIZE, &btx);
        if(fres != FR_OK || btx != min(FILE_BUF_SIZE, (total_pages-page_base) * PAGE_STRIDE)) {
            f_close(&file);
            printf("Failed to read %s (%d).\n", path, fres);
            return -4;
        }

        if(protect_isfshax){
            if(page_base == boot1_page || page_base == boot1_copy_page)
                continue; // leave boot1 alone
            int super_start_page = NAND_MAX_PAGE - ctx->super_count * ISFSSUPER_CLUSTERS * CLUSTER_PAGES;
            if(page_base >= super_start_page){
                u32 super_slot = page_base / (CLUSTER_PAGES * ISFSSUPER_CLUSTERS);
                if(isfs_is_isfshax_super(ctx, super_slot))
                    continue;
            }
        }

        _dump_program_raw_block(page_base, file_buf, nand_test,
                                &program_test_failed, &program_test_failed_blocks,
                                &erase_test_failed, &erase_test_failed_blocks);

        if((page_base % (BLOCK_PAGES * 0x10)) == 0)
        {
            printf("%s-RAW: Page 0x%05lX / 0x%05lX completed\n", name, page_base, total_pages);
        }

    }

    fres = f_close(&file);
    if(fres != FR_OK) {
        printf("Failed to close %s (%d).\n", path, fres);
        ret = -5;
    }

    if(nand_test){
        printf("%u pages in %u blocks failed program test\n",
                    program_test_failed, program_test_failed_blocks);
        printf("%u pages in %u blocks failed erase test\n",
                    erase_test_failed, erase_test_failed_blocks);
    }
    printf("%u pages failed to program\n", program_failed);

    if (bank == NAND_BANK_SLC)
        _dump_sync_seeprom_boot1_versions();

    return ret;

    #undef FILE_BUF_SIZE
    #undef PAGE_STRIDE
}
int _dump_restore_boot1_img(u32 bank)
{
    int ret = 0;

    #define FILE_BUF_SIZE (BLOCK_PAGES * PAGE_SIZE)

    static u8 file_buf[FILE_BUF_SIZE];

    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    const char* name = NULL;
    switch(bank) {
        case NAND_BANK_SLC:
            name = "SLC";
            break;
        case NAND_BANK_SLCCMPT:
            name = "SLCCMPT";
            break;
        default: return -2;
    }

    char path[64] = {0};
    sprintf(path, "BOOT1_%s.IMG", name);

    // Make sure the user is dedicated (and require a difficult button press)
    smc_get_events(); // Eat all existing events
    printf("Write sdmc:/%s to %s boot1?\n", path, name);
    if (console_abort_confirmation_power_no_eject_yes()) return 0;

    FIL file = {0}; FRESULT fres = 0; UINT btx = 0;
    fres = f_open(&file, path, FA_READ);
    if(fres != FR_OK) {
        printf("Failed to open %s (%d).\n", path, fres);
        return -3;
    }

    // boot1 only reads the first 64KiB, so the image must not be larger.
    // Unpadded images are fine - the rest of the block is zero-filled below.
    u64 boot1_file_size = f_size(&file);
    u64 boot1_file_size_max = (BOOT1_MAX_PAGE / 2) * PAGE_SIZE;
    if (boot1_file_size == 0 || boot1_file_size > boot1_file_size_max) {
        f_close(&file);
        printf("Invalid file size! Expected 1 to 0x%llx bytes (boot1 only reads the first 64KiB), got 0x%llx.\n", boot1_file_size_max, boot1_file_size);
        return -3;
    }

    // Stock boot1 blocks have their unused pages zero-filled, not erased (0xFF)
    memset(file_buf, 0x00, FILE_BUF_SIZE);
    fres = f_read(&file, file_buf, boot1_file_size, &btx);
    f_close(&file);
    if(fres != FR_OK || btx != boot1_file_size) {
        printf("Failed to read %s (%d).\n", path, fres);
        return -4;
    }

    if (bank == NAND_BANK_SLCCMPT) {
        // SLCCMPT boot1 is much less critical: it only ever gets our custom boot1
        // flashed for defuse, and it doesn't need to match anything in the SEEPROM.
        printf("Flashing custom boot1 to SLCCMPT blocks 0 and 1...\n");
        if (_dump_flash_boot1_block(NAND_BANK_SLCCMPT, 0, file_buf)) {
            printf("Failed to flash SLCCMPT boot1!\n");
            return -9;
        }
        printf("Done!\n");
        return ret;
    }

    if (!_dump_check_boot1_allowed(file_buf, false)) {
        return -6;
    }

    // SLC boot1: this is what boot0 boots (defuse/PTB only change how minute
    //  itself gets run). Both copies always go to BOOT1_PRIMARY_* /
    //  BOOT1_SECONDARY_*; the preflight enforces that in the SEEPROM.
    ancast_header* hdr = (ancast_header*)(file_buf + 0x1A0);
    u16 image_version = hdr->version & 0xFFFF;

    printf("Reading SEEPROM...\n");
    crypto_read_seeprom();
    // Verify tolerates one bad boot1 checksum (reported via bad_crc_mask:
    // 2 = primary, 4 = secondary); the preflight flashes that ignored
    // slot first. A bad mask without verification means the decryption
    // itself can't be trusted, so it falls through to the rescue below.
    int bad_crc_mask = 0;
    bool seeprom_verified = crypto_decrypt_verify_seeprom_ptr(&seeprom_decrypted, &seeprom, &bad_crc_mask);
    if (bad_crc_mask && seeprom_verified)
        printf("WARNING: a boot1 slot in the SEEPROM has a bad checksum. It will only be re-enabled after its block is flashed and verified.\n");

    bool seeprom_touched = true;
    int flash_mode = 0;
    if (seeprom_verified) {
        flash_mode = _dump_boot1_flash_preflight(image_version, bad_crc_mask);
        if (flash_mode < 0) {
            return -7;
        }
    } else if (_dump_seeprom_unavailable_rescue()) {
        // SEEPROM unavailable: flash to the standard blocks, don't touch it.
        seeprom_touched = false;
    } else {
        return -7;
    }

    printf("Flashing boot1 v%u from sdmc:/%s\n", image_version, path);
    printf("Secondary copy: SLC block %u\n", BOOT1_SECONDARY_BLOCK);
    printf("Primary copy:   SLC block %u\n", BOOT1_PRIMARY_BLOCK);

    // 1. Mandatory SEEPROM/OTP backup BEFORE touching NAND: if a later step
    //    fails, the SEEPROM can be restored from this backup.
    if (seeprom_touched && !mandatory_seeprom_otp_backups()) {
        printf("The mandatory SEEPROM/OTP backups are mandatory.\n");
        return -8;
    }

    // 2-5. Flash one copy, then promote its SEEPROM slot, before touching the
    // other copy (see the raw-partial restore for the invariant). Normally
    // secondary first; when the secondary is already newer (flash_mode 1)
    // primary first. A copy that already matches the image (padding
    // ignored) is not rewritten and its slot is not disabled, but the
    // slot is still synced below if it does not already hold the
    // canonical encrypted bytes (enable read-backs and skips then).
    bool secondary = (flash_mode == 0);
    for (int i = 0; i < 2; i++) {
        u32 block = secondary ? BOOT1_SECONDARY_BLOCK : BOOT1_PRIMARY_BLOCK;
        if (_dump_boot1_block_matches(block, file_buf, false)) {
            printf("%s boot1 copy already matches the image, skipping.\n", secondary ? "secondary" : "primary");
        } else {
            // Erase the slot first so boot0 ignores it and falls back to
            // the other copy while this block is rewritten.
            if (seeprom_touched && _dump_seeprom_disable_boot1_slot(secondary)) {
                return -9;
            }
            printf("Flashing %s boot1 copy...\n", secondary ? "secondary" : "primary");
            if (_dump_flash_boot1_block(bank, block, file_buf) ||
                !_dump_boot1_block_matches(block, file_buf, false)) {
                printf("Failed to flash/verify the %s boot1 copy - slot left disabled.\n", secondary ? "secondary" : "primary");
                return -9;
            }
        }
        // Only enable the slot once its block is known-good.
        if (seeprom_touched) {
            if (_dump_seeprom_write_boot1_slot(secondary, image_version,
                                               secondary ? BOOT1_SECONDARY_SECTOR : BOOT1_PRIMARY_SECTOR)) {
                return -9;
            }
        } else {
            printf("Skipping SEEPROM version update.\n");
        }
        secondary = !secondary;
    }

    printf("Done!\n");
    return ret;

    #undef FILE_BUF_SIZE
}

int _dump_slc_to_sdcard_sectors(u32 base, u32 bank)
{
    // how many sectors needed for a page (4)
    #define SECTORS_PER_PAGE (PAGE_SIZE / SDMMC_DEFAULT_BLOCKLEN)
    // the SD host controller can only transfer 512 sectors at a time (512*512 bytes)
    #define SECTORS_PER_ITERATION (SDHC_BLOCK_COUNT_MAX)
    // given the above constraint, the max number of SLC pages we can transfer to SD at a time (128)
    #define PAGES_PER_ITERATION (SECTORS_PER_ITERATION / SECTORS_PER_PAGE)
    // the number of SD transfer iterations required to complete the SLC dump (0x800)
    #define TOTAL_ITERATIONS (NAND_MAX_PAGE / PAGES_PER_ITERATION)

    static u8 page_buf[PAGES_PER_ITERATION][PAGE_SIZE] ALIGNED(NAND_DATA_ALIGN);

    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    int res = 0;
    if(base == 0) return -2;

    const char* name = NULL;
    switch(bank) {
        case NAND_BANK_SLC: name = "SLC"; break;
        case NAND_BANK_SLCCMPT: name = "SLCCMPT"; break;
        default: return -3;
    }

    printf("Initializing %s...\n", name);
    nand_initialize(bank);

    u32 sdcard_sector = base;
    for(u32 i = 0; i < TOTAL_ITERATIONS; i++)
    {
        u32 page_base = i * PAGES_PER_ITERATION;
        for(u32 page = 0; page < PAGES_PER_ITERATION; page++)
        {
            nand_read_page(page_base + page, page_buf[page], nand_ecc_buf);
            nand_correct(page_base + page, page_buf[page], nand_ecc_buf);
        }

        do res = sdcard_write(sdcard_sector, SECTORS_PER_ITERATION, page_buf);
        while(res);

        sdcard_sector += SECTORS_PER_ITERATION;

        if((i % 0x100) == 0) {
            printf("%s: Page 0x%05lX completed\n", name, page_base);
        }
    }

    return 0;

    #undef SECTORS_PER_PAGE
    #undef SECTORS_PER_ITERATION
    #undef PAGES_PER_ITERATION
    #undef TOTAL_ITERATIONS
}

int _dump_copy_rednand(u32 slc_base, u32 slccmpt_base, u32 mlc_base)
{
    sdcard_ack_card();
    if(sdcard_check_card() != SDMMC_INSERTED) {
        printf("SD card is not initialized.\n");
        return -1;
    }

    if(slc_base == 0 && slccmpt_base == 0 && mlc_base == 0) {
        return -2;
    }

    // Dump SLC.
    if(slc_base != 0) {
        _dump_slc_to_sdcard_sectors(slc_base, NAND_BANK_SLC);
    }

    // Dump SLCCMPT.
    if(slccmpt_base != 0) {
        _dump_slc_to_sdcard_sectors(slccmpt_base, NAND_BANK_SLCCMPT);
    }

    // Dump MLC.
    if(mlc_base != 0) {
        _dump_mlc(mlc_base);
    }

    return 0;
}

int _dump_partition_rednand(void)
{
    int res = 0;
    FRESULT fres = 0;

    mbr_sector mbr ALIGNED(32) = {0};

    res = sdcard_read(0, 1, &mbr);
    if(res) {
        printf("Failed to read MBR (%d)!\n", res);
        return -1;
    }

    if(mlc_init()){
        printf("Error initilizing MLC\n");
        return -2;
    }

    const u32 mlc_sectors = dump_get_iosu_mlc_sectors();
    if(mlc_sectors == -1){
        printf("Error getting MLC size\n");
        return -2;
    }

    u32 fat_base = LD_DWORD(mbr.partition[0].lba_start);
    u32 fat_sectors = LD_DWORD(mbr.partition[0].lba_length);
    u32 fat_end = fat_base + fat_sectors;

    const u32 slc_sectors = (NAND_MAX_PAGE * PAGE_SIZE) / SDMMC_DEFAULT_BLOCKLEN;
    const u32 data_sectors = 0x100000 / SDMMC_DEFAULT_BLOCKLEN;

    const u32 sdcard_num_sectors = sdcard_get_card_info()->num_sectors;
    u32 end = (u32)sdcard_num_sectors & 0xFFFF0000;
    u32 slccmpt_base = end - slc_sectors;
    u32 slc_base = slccmpt_base - slc_sectors;
    u32 mlc_base = slc_base - mlc_sectors;

    bool keep_fat = fat_end <= mlc_base;

    if(keep_fat){
        printf("Keeping first partition\n");
        printf("ALL DATA ON THE OTHER PARTITIONS WILL BE OVERWRITTEN!\n");
    } else {
        fat_sectors = mlc_base - 1 - data_sectors;
        fat_base = mlc_base - fat_sectors;
        printf("Repartition SD card?\n");
        printf("ALL DATA ON THE SD CARD WILL BE OVERWRITTEN!\n");
    }
    printf("THIS CANNOT BE UNDONE!\n");
    smc_get_events(); // Eat all existing events
    if(console_abort_confirmation_power_no_eject_yes()) return -1;

    printf("Partitioning SD card...\n");


    printf("Partition layout on SD with 0x%08lX (0x%08lX) sectors:\n", sdcard_num_sectors, end);

    printf("FAT32:   0x%08lX->0x%08lX\n", fat_base, fat_base + fat_sectors);
    printf("MLC:     0x%08lX->0x%08lX\n", mlc_base, mlc_base + mlc_sectors);
    printf("SLC:     0x%08lX->0x%08lX\n", slc_base, slc_base + slc_sectors);
    printf("SLCCMPT: 0x%08lX->0x%08lX\n", slccmpt_base, slccmpt_base + slc_sectors);

    if(console_abort_confirmation_power_exit_eject_continue()) return 1;

    if(!keep_fat){
        printf("Formatting to FAT32...\n");
        fres = f_mkfs("sdmc:", 0, 0, fat_base, fat_base + fat_sectors);
        if(fres != FR_OK) {
            printf("Failed to format card (%d)!\n", fres);
            return -2;
        }
        res = sdcard_read(0, 1, &mbr);
        if(res) {
            printf("Failed to read MBR (%d)!\n", res);
            return -3;
        }
        mbr.partition[0].type = 0x0C; //FAT32
    }

    printf("Updating MBR...\n");

    memset(&mbr.partition[1], 0x00, sizeof(mbr.partition[1]));
    mbr.partition[1].type = MBR_PARTITION_TYPE_MLC;
    ST_DWORD(mbr.partition[1].lba_start, mlc_base);
    ST_DWORD(mbr.partition[1].lba_length,  mlc_sectors);

    memset(&mbr.partition[2], 0x00, sizeof(mbr.partition[2]));
    mbr.partition[2].type = MBR_PARTITION_TYPE_SLC;
    ST_DWORD(mbr.partition[2].lba_start, slc_base);
    ST_DWORD(mbr.partition[2].lba_length, slc_sectors);

    memset(&mbr.partition[3], 0x00, sizeof(mbr.partition[3]));
    mbr.partition[3].type = MBR_PARTITION_TYPE_SLCCMPT;
    ST_DWORD(mbr.partition[3].lba_start, slccmpt_base);
    ST_DWORD(mbr.partition[3].lba_length, slc_sectors);

    res = sdcard_write(0, 1, &mbr);
    if(res) {
        printf("Failed to write MBR (%d)!\n", res);
        return -4;
    }

    // Mandatory backup
    mandatory_seeprom_otp_backups();

    return 0;
}

void dump_slc(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Dumping SLC...\n");

    u8 mbr[SDMMC_DEFAULT_BLOCKLEN] ALIGNED(32) = {0};
    u8* table = &mbr[0x1BE];
    u8* part4 = &table[0x30];

    res = sdcard_read(0, 1, mbr);
    if(res) {
        printf("Failed to read MBR (%d)!\n", res);
        goto slc_exit;
    }

    u32 slc_base = LD_DWORD(&part4[0x8]);

    res = _dump_slc_to_sdcard_sectors(slc_base, NAND_BANK_SLC);
    if(res) {
        printf("Failed to dump SLC (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_slc_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Dumping SLC.RAW...\n");

    res = _dump_slc_raw(NAND_BANK_SLC, 0);
    if(res) {
        printf("Failed to dump SLC.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_slccmpt_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Dumping SLCCMPT.RAW...\n");

    res = _dump_slc_raw(NAND_BANK_SLCCMPT, 0);
    if(res) {
        printf("Failed to dump SLCCMPT.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_boot1_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Dumping BOOT1_SLC.RAW...\n");

    res = _dump_slc_raw(NAND_BANK_SLC, 1);
    if(res) {
        printf("Failed to dump BOOT1_SLC.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_boot1_vwii_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Dumping BOOT1_SLCCMPT.RAW...\n");

    res = _dump_slc_raw(NAND_BANK_SLCCMPT, 1);
    if(res) {
        printf("Failed to dump BOOT1_SLCCMPT.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_restore_slc_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Restoring SLC.RAW...\n");
    printf("This is not recommended, if you don't know what you are doing stop\n");
    printf("This will desync the SCFM with the MLC. You will also need to restore or rebuild the MLC\n");
    printf("This will likely not fix your problem, please seek out help first\n");
    if (console_abort_confirmation_power_no_eject_yes())
        return;

    res = _dump_restore_slc_raw(NAND_BANK_SLC, false);
    if(res) {
        printf("Failed to restore SLC.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_restore_test_slc_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Testing SLC and Restoring SLC.RAW...\n");

    res = _dump_restore_slc_raw(NAND_BANK_SLC, true);
    if(res) {
        printf("Failed to restore SLC.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_restore_slccmpt_raw(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Restoring SLCCMPT.RAW...\n");

    res = _dump_restore_slc_raw(NAND_BANK_SLCCMPT, false);
    if(res) {
        printf("Failed to restore SLCCMPT.RAW (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_restore_boot1_img(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Flashing boot1_slc.img...\n");

    res = _dump_restore_boot1_img(NAND_BANK_SLC);
    if(res) {
        printf("Failed to flash boot1_slc.img (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_restore_boot1_vwii_img(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Flashing boot1_slccmpt.img...\n");

    res = _dump_restore_boot1_img(NAND_BANK_SLCCMPT);
    if(res) {
        printf("Failed to flash boot1_slccmpt.img (%d)!\n", res);
        goto slc_exit;
    }

slc_exit:
    console_power_to_exit();
}

void dump_format_rednand(void)
{
    int res = 0;

    gfx_clear(GFX_ALL, BLACK);
    printf("Formatting redNAND...\n");

    mbr_sector mbr ALIGNED(32) = {0};

    res = _dump_partition_rednand();
    if(res > 0) return;
    if(res < 0) goto format_exit;

    res = sdcard_read(0, 1, &mbr);
    if(res) {
        printf("Failed to read MBR (%d)!\n", res);
        goto format_exit;
    }

    smc_get_events(); // Eat all existing events
    printf("Dump SLC/SLCCMPT-RAW images? These are useful for sysNAND restore.\n");
    if(!console_abort_confirmation_power_skip_eject_dump())
    {
        printf("Dumping SLC-RAW to FAT32...\n");
        res = _dump_slc_raw(NAND_BANK_SLC, 0);
        if(res) {
            printf("Failed to dump SLC-RAW (%d)!\n", res);
            goto format_exit;
        }

        printf("Dumping SLCCMPT-RAW to FAT32...\n");
        res = _dump_slc_raw(NAND_BANK_SLCCMPT, 0);
        if(res) {
            printf("Failed to dump SLCCMPT-RAW (%d)!\n", res);
            goto format_exit;
        }
    }

    u32 mlc_base = LD_DWORD(mbr.partition[1].lba_start);
    u32 slc_base = LD_DWORD(mbr.partition[2].lba_start);
    u32 slccmpt_base = LD_DWORD(mbr.partition[3].lba_start);

    printf("Dumping redNAND...\n");
    res = _dump_copy_rednand(slc_base, slccmpt_base, mlc_base);
    if(res) {
        printf("Failed to dump redNAND (%d)!\n", res);
        goto format_exit;
    }

format_exit:
    console_power_to_exit();
}

void dump_erase_mlc(void){
    gfx_clear(GFX_ALL, BLACK);
    printf("Erase MLC\n");

    if(!isfs_slc_has_isfshax_installed() && !crypto_otp_is_de_Fused){
        printf("MLC Erase not allowed!\nNeither ISFShax nor defuse is detected\nMLC erase would brick the consolse.");
        goto erase_exit;
    }

    if (console_abort_confirmation_power_no_eject_yes())
        goto erase_exit;

    if(mlc_init())
        goto erase_exit;

    printf("Erasing...\n");

    int res = mlc_erase();
    if(res)
        printf("MLC erase failed\n");
    else
        printf("MLC erase complete!\n");

erase_exit:
    console_power_to_exit();

}

void dump_erase_slc(void){
    gfx_clear(GFX_ALL, BLACK);
    printf("Erase SLC\n");

    if(!crypto_otp_is_de_Fused && !main_loaded_from_ptb){
        printf("SLC Erase not allowed!\nNeither defuse nor PTB is detected\nErasing SLC completely would brick the console.\n");
        goto erase_exit;
    }

    if (console_abort_confirmation_power_no_eject_yes())
        goto erase_exit;

    nand_initialize(NAND_BANK_SLC);

    printf("Erasing...\n");

    // skip the first two blocks, as they contain boot1 and boot1 copy
    for(u32 page = 2*BLOCK_PAGES; page < NAND_MAX_PAGE; page += BLOCK_PAGES){
        if((page & 0xFFF) == 0)
            printf("Erase 0x%05x/%05x\n", page, NAND_MAX_PAGE);
        if(nand_erase_block(page) < 0)
            printf("Failed to erase block 0x%x\n", page / BLOCK_PAGES);
    }

    printf("SLC erase complete!\n");

erase_exit:
    console_power_to_exit();
}

static void dump_format_slc(void)
{
    gfx_clear(GFX_ALL, BLACK);
    printf("Format SLC filesystem\n");
    printf("You don't want to do this. STOP!\n");
    if(console_abort_confirmation_power_exit_eject_continue())
        return;
    printf("Seriously, this is a bad idea. STOP!\n");
    if(console_abort_confirmation_power_exit_eject_continue())
        return;
    printf("Only do this if you know exactly what you are doing STOP!\n");
    if(console_abort_confirmation_power_exit_eject_continue())
        return;

    bool mounted = isfs_init(ISFSVOL_SLC) >= 0;
    // also valid if mounting failed after ISFShax was found
    bool isfshax = isfs_get_volume(ISFSVOL_SLC)->isfshax;

    if(!isfshax && !crypto_otp_is_de_Fused && !main_loaded_from_ptb){
        printf("SLC format not allowed!\nNeither ISFShax nor defuse is detected\nSLC format would brick the console.\n");
        goto format_exit;
    }

    // additional boot1 locations from SEEPROM, the standard ones are always kept
    u32 boot_blocks[2];
    int boot_block_count = 0;
    seeprom_t decrypted;
    crypto_read_seeprom();
    if(crypto_decrypt_verify_seeprom_ptr(&decrypted, &seeprom, NULL)){
        u16 sectors[2] = {decrypted.boot1_params.sector, decrypted.boot1_copy_params.sector};
        for(int i = 0; i < 2; i++){
            u32 block = sectors[i] & 0xFFF;
            // upper bits clear means the copy is on SLCCMPT
            if(!(sectors[i] >> 12) || block < ISFS_BOOT1_BLOCKS)
                continue;
            printf("Keeping non standard boot1 block 0x%lx\n", block);
            boot_blocks[boot_block_count++] = block;
        }
    } else {
        printf("SEEPROM invalid, only keeping the standard boot1 blocks\n");
    }

    if(isfshax)
        printf("ISFShax superblocks will be kept\n");
    else
        printf("ISFShax not detected!\n");
    if(!mounted)
        printf("WARNING: SLC can't be mounted, bad blocks only known from\nthe NAND, not from the old filesystem\n");

    printf("ALL FILES ON SLC WILL BE DELETED!\n");
    printf("The console will not boot until the files are restored.\n");
    printf("This includes scfm.img, so MLC may become inconsistent.\n");
    smc_get_events(); // Eat all existing events
    if(console_abort_confirmation_power_no_eject_yes())
        goto format_exit;

    if(isfs_format_slc(boot_blocks, boot_block_count))
        printf("Format failed!\n");
    else
        printf("Format complete!\n");

format_exit:
    console_power_to_exit();
}

static void dump_format_redslc(void)
{
    gfx_clear(GFX_ALL, BLACK);
    printf("Format redSLC filesystem\n");

    if(init_rednand() < 0 || !rednand.slc.lba_length){
        printf("redslc not configured\n");
        goto format_exit;
    }

    printf("ALL FILES ON redSLC WILL BE DELETED!\n");
    printf("redNAND will not boot until the files are restored.\n");
    if(!rednand.disable_scfm)
        printf("This includes scfm.img, so redMLC may become inconsistent.\n");
    smc_get_events(); // Eat all existing events
    if(console_abort_confirmation_power_no_eject_yes())
        goto format_exit;

    printf("Formatting...\n");
    if(isfs_format_redslc())
        printf("Format failed, redslc may be in a mixed state!\n");
    else
        printf("Format complete!\n");

format_exit:
    clear_rednand();
    console_power_to_exit();
}

void dump_restore_rednand(void)
{
    gfx_clear(GFX_ALL, BLACK);
    printf("Restoring redNAND...\n");

    int res = rednand_load_mbr();
    if(res < 0 || !rednand.mlc.lba_length){
        printf("Failed to find redNAND MLC partition\n");
        goto restore_exit;
    }

    if(!isfs_slc_has_isfshax_installed() && !crypto_otp_is_de_Fused){
        printf("MLC restore not allowed!\nNeither ISFShax nor defuse is detected\nMLC restore would brick the consolse.");
        goto restore_exit;
    }

    smc_get_events(); // Eat all existing events

    printf("Restoring MLC...\n");
    res = _dump_restore_mlc(rednand.mlc.lba_start);
    if(res) {
        printf("Failed to restore MLC (%d)!\n", res);
        goto restore_exit;
    }

    // TODO: ask to restore SLC and SLCCMPT as well.

    printf("redNAND restore complete!\n");

restore_exit:
    clear_rednand();
    console_power_to_exit();
}

void dump_otp_via_prshhax(void)
{
    const u8 key_prod[16] = {0xB5, 0xD8, 0xAB, 0x06, 0xED, 0x7F, 0x6C, 0xFC, 0x52, 0x9F, 0x2C, 0xE1, 0xB4, 0xEA, 0x32, 0xFD};
    const u8 key_dev[16] = {0x2D, 0xC1, 0x9B, 0xDA, 0x70, 0x9C, 0x57, 0x21, 0xA8, 0x7E, 0x5C, 0x5F, 0x71, 0x43, 0xA2, 0x78};
    const u8 key_zero[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    void* payload_dst = (void*)PRSHHAX_PAYLOAD_DST;
    u32 boot_info_addr = 0x0;
    char* console_type_str = "unk";
    int has_mismatch = 0;
    ancast_header* hdr = (ancast_header*)(nand_page_buf + 0x1A0);
    u32 type_slot0 = 0;
    u32 version_slot0 = 0;
    u32 type_slot1 = 0;
    u32 version_slot1 = 0;

    nand_initialize(NAND_BANK_SLC);

    // TODO: technically these can be altered in SEEPROM, but also pls don't do that.
    // Read slot0 boot1 header
    nand_read_page(0, nand_page_buf, nand_ecc_buf);

    type_slot0 = hdr->type;
    version_slot0 = hdr->version & 0xFFFF;

    // Read slot1 boot1 header
    nand_read_page(BOOT1_MAX_PAGE, nand_page_buf, nand_ecc_buf);

    type_slot1 = hdr->type;
    version_slot1 = hdr->version & 0xFFFF;

    u32 boot1_type = version_slot1 > version_slot0 ? type_slot1 : type_slot0;
    u32 boot1_version = version_slot1 > version_slot0 ? version_slot1 : version_slot0;

    if (boot1_type == ANCAST_CONSOLE_TYPE_PROD) {
        console_type_str = "prod";
        switch(boot1_version)
        {
        case 8296:
            boot_info_addr = 0x0D40A7E5;
            break;
        case 8325:
            boot_info_addr = 0x0D40A7A5;
            break;
        case 8338:
            boot_info_addr = 0x0D40ABA5;
            break;
        case 8342:
            boot_info_addr = 0x0D40ABA9;
            break;
        case 8354:
            boot_info_addr = 0x0D40ABD5;
            break;
        case 8377:
            boot_info_addr = 0x0D40AC6D;
            break;
        default:
            printf("Unknown prod boot1 version: v%u (%04x).\n");
            printf("Either your NAND is corrupt of you've got something exotic,\n");
            printf("maybe ask ShinyQuagsire to add a bruteforce option.\n");
            goto fail;
        }
    }
    else if (boot1_type == ANCAST_CONSOLE_TYPE_DEV) {
        console_type_str = "dev";
        switch(boot1_version)
        {
        case 8296:
            boot_info_addr = 0x0D40A78D;
            break;
        case 8297:
        case 8325:
            boot_info_addr = 0x0D40A7A5;
            break;
        case 8339:
            boot_info_addr = 0x0D40AB69;
            break;
        case 8342:
            boot_info_addr = 0x0D40ABA9;
            break;
        case 8354:
            boot_info_addr = 0x0D40ABD5;
            break;
        case 8377:
            boot_info_addr = 0x0D40AC6D;
            break;
        case 8378:
            boot_info_addr = 0x0D40AC91;
            break;
        default:
            printf("Unknown dev boot1 version: v%u (%04x).\n");
            printf("Either your NAND is corrupt of you've got something exotic,\n");
            printf("maybe ask ShinyQuagsire to add a bruteforce option.\n");
            goto fail;
        }
    }
    else {
        printf("boot1 might be corrupt? Console type: %02x\n");
        printf("Can't continue.\n");
        goto fail;
    }

    prsh_set_entry("boot_info", (void*)(boot_info_addr), 0x58);

    if (!memcmp(otp.fw_ancast_key, key_zero, 16)) {
        u8 hwver = latte_get_hw_version() & 0xFF;

        /*printf("Guessing key based on hwver %02x == %02x\n", hwver, BSP_HARDWARE_VERSION_CAFE);
        if (!hwver || hwver == BSP_HARDWARE_VERSION_CAFE) {
            printf("  --> prod key\n");
            memcpy(otp.fw_ancast_key, key_prod, 16);
        }
        else {
            printf("  --> dev key\n");
            memcpy(otp.fw_ancast_key, key_dev, 16);
        }*/

        printf("Guessing key based on boot1 header type %x\n", hdr->type);
        if (boot1_type == ANCAST_CONSOLE_TYPE_DEV) {
            printf("  --> dev key\n");
            memcpy(otp.fw_ancast_key, key_dev, 16);
        }
        else {
            printf("  --> prod key\n");
            memcpy(otp.fw_ancast_key, key_prod, 16);
        }
    }
    otp.security_level |= 0x80000000;

    printf("Dumping OTP using boot1 %s v%u (slot0=v%u, slot1=v%u), and offset 0x%08x...\n", console_type_str, boot1_version, version_slot0, version_slot1, boot_info_addr);

    if (seeprom_decrypted.boot1_params.version != version_slot0) {
        has_mismatch = 1;
        printf("\nWARNING: SEEPROM slot0 boot1 version v%u does not match NAND version v%u!\n", seeprom_decrypted.boot1_params.version, version_slot0);
        printf("         Exploit might not work!\n\n");
    }
    if (seeprom_decrypted.boot1_copy_params.version != version_slot1) {
        has_mismatch = 1;
        printf("\nWARNING: SEEPROM slot1 boot1 version v%u does not match NAND version v%u!\n", seeprom_decrypted.boot1_copy_params.version, version_slot1);
        printf("         Exploit might not work!\n\n");
    }

    if (has_mismatch) {
        printf("If this is the first time you're dumping otp.bin, ignore this message.\n");
        printf("However, if you reflashed boot1, you might have to guess which boot1\n");
        printf("version was originally on NAND and will match the SEEPROM version.\n");
    }

    prsh_print();
    prsh_encrypt();
    write32(0x0, 0xEA000010); // b 0x48
    memcpy(payload_dst, boot1_prshhax_payload, ((u32)boot1_prshhax_payload_end-(u32)boot1_prshhax_payload));

    dc_flushrange(payload_dst, 0x1000);

    write32(PRSHHAX_OTPDUMP_PTR, PRSHHAX_FAIL_MAGIC);
    dc_flushrange((void*)PRSHHAX_OTPDUMP_PTR, 0x20);

    main_reset_no_defuse();
    return;

fail:
    console_power_to_exit();
}

static void _dump_delete(const char* path){
    printf("Delete %s\n", path);

    if (console_abort_confirmation_power_no_eject_yes())
        return;

    printf("Deleting...\n");

    int res = unlink(path);
    if(res)
        printf("Delete failed: %i\n", res);
    else
        printf("Delete complete!\n");

    console_power_to_exit();

}

static void _dump_delete_scfm(void){
    gfx_clear(GFX_ALL, BLACK);

    if(!isfs_slc_has_isfshax_installed() && !crypto_otp_is_de_Fused){
        printf("SCFM delete not allowed!\nNeither ISFShax nor defuse is detected\nSCFM delete would brick the consolse.");
        console_power_to_continue();
        return;
    }

    if(isfs_init(ISFSVOL_SLC)<0){
            console_power_to_continue();
            return;
    }

    _dump_delete("slc:/scfm.img");
}

static void _dump_delete_scfm_slccmpt(void){
    gfx_clear(GFX_ALL, BLACK);
    if(isfs_init(ISFSVOL_SLCCMPT)<0){
        console_power_to_continue();
        return;
    }
    _dump_delete("slccmpt:/scfm.img");
}

static void _dump_delete_scfm_rednand(void){
    gfx_clear(GFX_ALL, BLACK);
    int error = init_rednand();
    if(error<0){
        console_power_to_continue();
        return;
    }
    if(!rednand.slc.lba_length){
        printf("redslc not configured\n");
        console_power_to_continue();
        return;
    }

    if(isfs_init(ISFSVOL_REDSLC)<0){
        console_power_to_continue();
        return;
    }
    _dump_delete("redslc:/scfm.img");
}

int copy_file(const char* from, const char* to){
    int fd_to, fd_from;
    char buf[4096];
    ssize_t nread;
    int saved_errno;

    fd_from = open(from, O_RDONLY);
    if (fd_from < 0)
        return -1;

    fd_to = open(to, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd_to < 0)
        goto out_error;

    while (nread = read(fd_from, buf, sizeof buf), nread > 0)
    {
        char *out_ptr = buf;
        ssize_t nwritten;

        do {
            nwritten = write(fd_to, out_ptr, nread);

            if (nwritten >= 0)
            {
                nread -= nwritten;
                out_ptr += nwritten;
            }
            else if (errno != EINTR)
            {
                goto out_error;
            }
        } while (nread > 0);
    }

    if (nread == 0)
    {
        if (close(fd_to) < 0)
        {
            fd_to = -1;
            goto out_error;
        }
        close(fd_from);

        /* Success! */
        return 0;
    }

  out_error:
    saved_errno = errno;

    close(fd_from);
    if (fd_to >= 0)
        close(fd_to);

    errno = saved_errno;
    return -1;
}

static void _copy_dir(const char* dir, const char* dest){
    printf("Dumping %s\n", dir);

    int res = mkdir(dest, 777);
    if(res){
        if(errno != EEXIST) {
            printf("ERROR creating %s: %i\n", dest, errno);
            console_power_to_continue();
            return;
        }
        printf("Warning: '%s' directory already exists\n", dest);
        if (console_abort_confirmation_power_no_eject_yes())
            return;
    }
    DIR *dfd = opendir(dir);
    if(!dfd){
        printf("ERROR opening %s: %i\n", dir, errno);
        console_power_to_continue();
        return;
    }
    struct dirent *dp;
    while(dp = readdir(dfd)){
        char src_pathbuf[255];
        snprintf(src_pathbuf, 254, "%s/%s", dir, dp->d_name);
        char dst_pathbuf[255];
        snprintf(dst_pathbuf, 254, "%s/%s", dest, dp->d_name);

        printf("Dumping %s\n", src_pathbuf);
        int res = copy_file(src_pathbuf, dst_pathbuf);
        if(res){
            printf("Error copying %s\n", src_pathbuf);
        }
    }

    closedir(dfd);

}

void dump_logs_slc(void){
    gfx_clear(GFX_ALL, BLACK);
    if(isfs_init(ISFSVOL_SLC)<0){
        console_power_to_continue();
        return;
    }
    _copy_dir("slc:/sys/logs", "sdmc:/logs");
    console_power_or_eject_to_return();
}

void dump_logs_redslc(void){
    gfx_clear(GFX_ALL, BLACK);
    int error = init_rednand();
    if(error<0){
        console_power_to_continue();
        return;
    }
    if(!rednand.slc.lba_length){
        printf("redslc not configured\n");
        console_power_to_continue();
        return;
    }

    if(isfs_init(ISFSVOL_REDSLC)<0){
        console_power_to_continue();
        return;
    }
    _copy_dir("redslc:/sys/logs", "sdmc:/redlogs");
    console_power_or_eject_to_return();
}

static bool _is_all_zero(u8* buffer, size_t len) {
	for (size_t i = 0; i < len; i++) if (buffer[i] != 0) return false;
	return true;
}

void dump_partial_overwrite(void) {
	FILE* f = NULL;

	gfx_clear(GFX_ALL, BLACK);
	// If all zeroes, then AES engine had been cleared.
	if (_is_all_zero(partial_overwrite_data, sizeof(partial_overwrite_data))) {
		printf("AES engine was already cleared when minute started.\n");
		printf("To dump the boot1 key using this method, an earlier version of diag boot1 must be booted from the SD card.\n");
		printf("This requires the diag boot1 version in SEEPROM to be set to zero.\n");
		// Check the diag boot1 version already in seeprom.
		{
			u16 diag_boot1_ver = 0xff;
			seeprom_read(&diag_boot1_ver, 0x99, 1);
			if (diag_boot1_ver == 0) {
				printf("The diag boot1 version in SEEPROM is already zero.\n");
				console_power_or_eject_to_return();
				return;
			}
		}
		printf("Do you want to zero out diag boot1 version in SEEPROM?\n");
		if (!console_abort_confirmation_power_no_eject_yes()) {
			u16 ver = 0, readback_verify = 0xFF;
			seeprom_write(&ver, 0x99, 1);
			udelay(10);
			seeprom_read(&readback_verify, 0x99, 1);
			if (ver == readback_verify) {
				printf("Done\n");
			} else {
				printf("Failed, expected=%d,readback=%d\n", ver, readback_verify);
			}
		}

		console_power_or_eject_to_return();
		return;
	}

	u32* pod32 = (u32*)partial_overwrite_data;
	// dump to screen
	printf(
		"First3dwords0dEncData: %08x%08x%08x%08x\n"
		"First2dwords0dEncData: %08x%08x%08x%08x\n"
		"First1dwords0dEncData: %08x%08x%08x%08x\n"
		"FullKeyEncData: %08x%08x%08x%08x\n",
		pod32[0xc], pod32[0xd], pod32[0xe], pod32[0xf],
		pod32[0x8], pod32[0x9], pod32[0xa], pod32[0xb],
		pod32[0x4], pod32[0x5], pod32[0x6], pod32[0x7],
		pod32[0x0], pod32[0x1], pod32[0x2], pod32[0x3]
	);
	// create text file buffer
	char podText[1024];
	snprintf(podText, sizeof(podText),
		"First3dwords0dEncData: %08x%08x%08x%08x\r\n"
		"First2dwords0dEncData: %08x%08x%08x%08x\r\n"
		"First1dwords0dEncData: %08x%08x%08x%08x\r\n"
		"FullKeyEncData: %08x%08x%08x%08x\r\n",
		pod32[0xc], pod32[0xd], pod32[0xe], pod32[0xf],
		pod32[0x8], pod32[0x9], pod32[0xa], pod32[0xb],
		pod32[0x4], pod32[0x5], pod32[0x6], pod32[0x7],
		pod32[0x0], pod32[0x1], pod32[0x2], pod32[0x3]
	);


	sdcard_ack_card();
	if (sdcard_check_card() != SDMMC_INSERTED) {
		printf("SD card is not initialized.\n");
		console_power_or_eject_to_return();
		return;
	}

	f = fopen("sdmc:/partial-overwrite.txt", "wb");
	if (f == NULL) {
		printf("Failed to open sdmc:/partial-overwrite.txt\n");
		console_power_or_eject_to_return();
		return;
	}

	fwrite(podText, 1, strlen(podText), f);
	printf("Dumped to sdmc:/partial-overwrite.txt\n");
	fclose(f);
	console_power_or_eject_to_return();
}

#endif // FASTBOOT
#endif // MINUTE_BOOT1
