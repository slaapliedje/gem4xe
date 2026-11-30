/* fujicmd.c -- the FujiNet's commands through Dsio (fujicmd.h). */
#include "fujicmd.h"

/* DCOMND, the FujiNet's command numbers. */
#define FC_READ_HOSTS   0xF4
#define FC_WRITE_HOSTS  0xF3
#define FC_READ_DEVS    0xF2
#define FC_WRITE_DEVS   0xF1
#define FC_MOUNT_HOST   0xF9
#define FC_UNMOUNT_HOST 0xE6
#define FC_OPEN_DIR     0xF7
#define FC_READ_ENTRY   0xF6
#define FC_CLOSE_DIR    0xF5
#define FC_SET_DIR_POS  0xE4
#define FC_SET_DEV_PATH 0xE2
#define FC_MOUNT_IMAGE  0xF8
#define FC_UNMOUNT_IMG  0xE9
#define FC_WIFI_STATUS  0xFA
#define FC_GET_SSID     0xFE
#define FC_SET_SSID     0xFB
#define FC_SCAN         0xFD
#define FC_SCAN_RESULT  0xFC
#define FC_ADAPTER      0xE8
#define FC_CONFIG_BOOT  0xD9
#define FC_DETAILS      0x80        /* Read directory entry's AUX2 */

/* AUX1 in the low byte, AUX2 in the high. */
#define AUX(a1, a2)     ((UWORD)(((UWORD)(a2) << 8) | ((a1) & 0xFF)))

static LONG none(WORD cmd, UWORD aux)
{
    return (Dsio)(DS_FUJI, cmd, aux, DS_NONE, 0, (FA_PARAM(void))0);
}

/* The buffers are FA_PARAM already: (Dsio), not the macro. */
static LONG in(WORD cmd, UWORD aux, FA_PARAM(void) buf, UWORD len)
{
    return (Dsio)(DS_FUJI, cmd, aux, DS_READ, len, buf);
}

static LONG out(WORD cmd, UWORD aux, FA_PARAM(const void) buf, UWORD len)
{
    return (Dsio)(DS_FUJI, cmd, aux, DS_WRITE, len, (FA_PARAM(void))buf);
}

LONG (fn_present)(void)
{
    uint8_t st[1];

    return in(FC_WIFI_STATUS, 0, FAR_ARG(st), 1);
}

LONG (fn_read_hosts)(FA_PARAM(void) buf)
{
    return in(FC_READ_HOSTS, 0, buf, FN_HOSTS_LEN);
}

LONG (fn_write_hosts)(FA_PARAM(const void) buf)
{
    return out(FC_WRITE_HOSTS, 0, buf, FN_HOSTS_LEN);
}

LONG (fn_read_devs)(FA_PARAM(void) buf)
{
    return in(FC_READ_DEVS, 0, buf, FN_DEVS_LEN);
}

LONG (fn_write_devs)(FA_PARAM(const void) buf)
{
    return out(FC_WRITE_DEVS, 0, buf, FN_DEVS_LEN);
}

LONG (fn_mount_host)(WORD host)
{
    return none(FC_MOUNT_HOST, AUX(host, 0));
}

LONG (fn_unmount_host)(WORD host)
{
    return none(FC_UNMOUNT_HOST, AUX(host, 0));
}

LONG (fn_open_dir)(WORD host, FA_PARAM(const void) path)
{
    return out(FC_OPEN_DIR, AUX(host, 0), path, FN_PATH_LEN);
}

LONG (fn_read_entry)(FA_PARAM(void) buf)
{
    return in(FC_READ_ENTRY, AUX(FN_ENT_LEN, FC_DETAILS), buf, FN_ENT_LEN);
}

LONG (fn_close_dir)(void)
{
    return none(FC_CLOSE_DIR, 0);
}

LONG (fn_set_dir_pos)(UWORD pos)
{
    return none(FC_SET_DIR_POS, pos);
}

LONG (fn_set_dev_path)(WORD drive, WORD host, WORD mode, FA_PARAM(const void) path)
{
    return out(FC_SET_DEV_PATH, AUX(drive, (host << 4) | (mode & 0x0F)), path,
               FN_PATH_LEN);
}

LONG (fn_mount_image)(WORD drive, WORD mode)
{
    return none(FC_MOUNT_IMAGE, AUX(drive, mode));
}

LONG (fn_unmount_image)(WORD drive)
{
    return none(FC_UNMOUNT_IMG, AUX(drive, 0));
}

LONG (fn_wifi_status)(FA_PARAM(void) one)
{
    return in(FC_WIFI_STATUS, 0, one, 1);
}

LONG (fn_get_ssid)(FA_PARAM(void) buf)
{
    return in(FC_GET_SSID, 0, buf, FN_NETCFG_LEN);
}

LONG (fn_set_ssid)(FA_PARAM(const void) buf)
{
    return out(FC_SET_SSID, 0, buf, FN_NETCFG_LEN);
}

LONG (fn_scan)(FA_PARAM(void) count4)
{
    return in(FC_SCAN, 0, count4, 4);
}

LONG (fn_scan_result)(WORD n, FA_PARAM(void) buf)
{
    return in(FC_SCAN_RESULT, AUX(n, 0), buf, FN_SCAN_LEN);
}

LONG (fn_adapter)(FA_PARAM(void) buf)
{
    return in(FC_ADAPTER, 0, buf, FN_AC_LEN);
}

LONG (fn_config_boot)(WORD on)
{
    return none(FC_CONFIG_BOOT, AUX(on ? 1 : 0, 0));
}
