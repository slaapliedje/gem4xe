/* fujicmd.h -- the FujiNet's commands, for the FujiNet program
 * (docs/fujinet-plan.md, step 3).  One function a command, each one Dsio
 * frame to device $70.  The layouts are the FujiNet's own, taken from its
 * firmware and fujinet-lib as a specification (the plan's table); no code
 * of theirs is here.
 *
 * NO STRUCTS: every layout is a byte buffer and the offsets below.  A
 * struct's size is two numbers under cc65816 (B7) and the 6502 compiler
 * pads differently again, while the FujiNet's frames are exact bytes.
 * Every buffer is the caller's, near or far: each call that takes one is
 * a macro below, passing it through FAR_ARG as gem.h's calls do.
 */
#ifndef GEM4XE_FUJICMD_H
#define GEM4XE_FUJICMD_H

#include "gem.h"

#define FN_HOSTS        8           /* host slots */
#define FN_DRIVES       8           /* device slots: D1: to D8: */

/* Read/Write host slots: FN_HOSTS names, FN_HOST_LEN bytes each, NUL
 * padded.  An empty slot's name is empty. */
#define FN_HOST_LEN     32
#define FN_HOSTS_LEN    (FN_HOSTS * FN_HOST_LEN)            /* 256 */

/* Read/Write device slots: FN_DRIVES of FN_DEV_LEN bytes -- the host slot
 * it is on (FN_NO_HOST for none), the mode, the image's name.  Read
 * answers the name WITHOUT its folder, and FN_MODE_MOUNTED in the mode
 * when the image is in (fujiDevice.cpp, fujicmd_read_device_slots). */
#define FN_DEV_LEN      38
#define FN_DEV_HOST     0
#define FN_DEV_MODE     1
#define FN_DEV_NAME     2
#define FN_DEV_NAMELEN  36
#define FN_DEVS_LEN     (FN_DRIVES * FN_DEV_LEN)            /* 304 */
#define FN_NO_HOST      0xFF
#define FN_MODE_READ    1           /* a mount's modes */
#define FN_MODE_WRITE   2
#define FN_MODE_MOUNTED 0x40        /* Read device slots: it is in */

/* A path, for Open directory and Set device full path: FN_PATH_LEN bytes,
 * NUL-terminated.  Open directory's may carry a filter after its NUL. */
#define FN_PATH_LEN     256

/* Read directory entry with the details: FN_ENT_DETAILS bytes, then the
 * name, NUL-terminated, a folder's ending in '/'.  FN_ENT_END in the
 * first two bytes ends the listing. */
#define FN_ENT_LEN      64          /* what is asked for: the name gets 51 */
#define FN_ENT_YEAR     0           /* years from 1970 */
#define FN_ENT_MONTH    1
#define FN_ENT_DAY      2
#define FN_ENT_HOUR     3
#define FN_ENT_MIN      4
#define FN_ENT_SEC      5
#define FN_ENT_SIZE     6           /* 4 bytes, low first */
#define FN_ENT_ISDIR    10
#define FN_ENT_TRUNC    11          /* the name was cut short */
#define FN_ENT_MEDIA    12
#define FN_ENT_DETAILS  13
#define FN_ENT_END      0x7F

/* ...and FIRMWARE 1.5.0 AND EARLIER's, ten bytes: the date as above, the
 * size in 2 bytes, then the flags and the media type.  A FujiNet of either
 * age answers the same command, so each entry is told apart by byte 10:
 * the new layout's folder flag, 0 or 1, and the old one's first letter of
 * the name, never either.  Read as the new one, an old FujiNet's names
 * lost their first three letters (a 800XL, 2026-12-01). */
#define FN_OLD_FLAGS    8           /* FN_OLD_DIR, FN_OLD_TRUNC */
#define FN_OLD_DIR      0x01
#define FN_OLD_TRUNC    0x02
#define FN_OLD_DETAILS  10

/* Get SSID / Set SSID: the network's name, then its password. */
#define FN_SSID_LEN     33
#define FN_PASS_LEN     64
#define FN_NETCFG_LEN   (FN_SSID_LEN + FN_PASS_LEN)         /* 97 */

/* Get scan result: an SSID, then its signal strength (signed, dBm). */
#define FN_SCAN_LEN     (FN_SSID_LEN + 1)

/* Get adapter config. */
#define FN_AC_SSID      0           /* 33 */
#define FN_AC_HOSTNAME  33          /* 64 */
#define FN_AC_IP        97          /* 4 */
#define FN_AC_GATEWAY   101
#define FN_AC_NETMASK   105
#define FN_AC_DNS       109
#define FN_AC_MAC       113         /* 6 */
#define FN_AC_BSSID     119         /* 6 */
#define FN_AC_VERSION   125         /* 15 */
#define FN_AC_LEN       140

/* Get Wi-Fi status: FN_WIFI_UP when connected. */
#define FN_WIFI_UP      3

/* Each answers Dsio's: 0, EDRVNR (no answer), EUNCMD, ERROR, or EINVFN on
 * a system without Dsio -- and EACCDN from the three that change a
 * drive's disk while a file is open on it (fn_set_dev_path, fn_mount_image,
 * fn_unmount_image).  A failed command that sends data can come back
 * EDRVNR with the FujiNet there (the plan, step 2): fn_present tells. */
LONG fn_present(void);                      /* 0 when a FujiNet answers */
LONG fn_read_hosts(FA_PARAM(void) buf);          /* FN_HOSTS_LEN */
LONG fn_write_hosts(FA_PARAM(const void) buf);
LONG fn_read_devs(FA_PARAM(void) buf);           /* FN_DEVS_LEN */
LONG fn_write_devs(FA_PARAM(const void) buf);
LONG fn_mount_host(WORD host);              /* slots from 0 */
LONG fn_unmount_host(WORD host);
LONG fn_open_dir(WORD host, FA_PARAM(const void) path);     /* FN_PATH_LEN */
LONG fn_read_entry(FA_PARAM(void) buf);          /* FN_ENT_LEN */
LONG fn_close_dir(void);
LONG fn_set_dir_pos(UWORD pos);
LONG fn_set_dev_path(WORD drive, WORD host, WORD mode, FA_PARAM(const void) path);
LONG fn_mount_image(WORD drive, WORD mode); /* drive slots from 0 */
LONG fn_unmount_image(WORD drive);
LONG fn_wifi_status(FA_PARAM(void) one);
LONG fn_get_ssid(FA_PARAM(void) buf);            /* FN_NETCFG_LEN; blank the password */
LONG fn_set_ssid(FA_PARAM(const void) buf);
LONG fn_scan(FA_PARAM(void) count4);             /* the count in byte 0 */
LONG fn_scan_result(WORD n, FA_PARAM(void) buf); /* FN_SCAN_LEN */
LONG fn_adapter(FA_PARAM(void) buf);             /* FN_AC_LEN */
LONG fn_config_boot(WORD on);               /* 0: boot D1:, not the config */

#define fn_read_hosts(b)        (fn_read_hosts)(FAR_ARG(b))
#define fn_write_hosts(b)       (fn_write_hosts)(FAR_ARG(b))
#define fn_read_devs(b)         (fn_read_devs)(FAR_ARG(b))
#define fn_write_devs(b)        (fn_write_devs)(FAR_ARG(b))
#define fn_open_dir(h, p)       (fn_open_dir)((h), FAR_ARG(p))
#define fn_read_entry(b)        (fn_read_entry)(FAR_ARG(b))
#define fn_set_dev_path(d, h, m, p) (fn_set_dev_path)((d), (h), (m), FAR_ARG(p))
#define fn_wifi_status(b)       (fn_wifi_status)(FAR_ARG(b))
#define fn_get_ssid(b)          (fn_get_ssid)(FAR_ARG(b))
#define fn_set_ssid(b)          (fn_set_ssid)(FAR_ARG(b))
#define fn_scan(b)              (fn_scan)(FAR_ARG(b))
#define fn_scan_result(n, b)    (fn_scan_result)((n), FAR_ARG(b))
#define fn_adapter(b)           (fn_adapter)(FAR_ARG(b))

#endif
