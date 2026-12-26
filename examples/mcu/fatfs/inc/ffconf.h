/*---------------------------------------------------------------------------/
/  FatFs Functional Configurations  (mcu_APP project configuration)
/
/  FatFs R0.14b (ChaN), vendored from the rt-thread elmfat copy so that the
/  project does not depend on an external download. The RT-Thread specific
/  hooks (RT_DFS_ELM_*) have been removed: this is a plain, bare-metal
/  configuration owned by this repository.
/
/  Changed values vs. the ChaN default are marked [mcu-app].
/---------------------------------------------------------------------------*/

#define FFCONF_DEF	86631	/* Revision ID */

/*---------------------------------------------------------------------------/
/ Function Configurations
/---------------------------------------------------------------------------*/

#define FF_FS_READONLY	0
/* 0: Read/Write. The shell `fs` command needs f_mkfs() and f_write(). */

#define FF_FS_MINIMIZE	0
/* 0: all basic functions. */

#define FF_USE_FIND	1
/* [mcu-app] 1: f_findfirst/f_findnext, used by the shell `ls` command. */

#define FF_USE_MKFS	1
/* [mcu-app] 1: f_mkfs, used by `fs format`. */

#define FF_USE_FASTSEEK	0
#define FF_USE_EXPAND	0
#define FF_USE_CHMOD	0
#define FF_USE_LABEL	0
#define FF_USE_FORWARD	0

#define FF_USE_STRFUNC	0
#define FF_PRINT_LLI	0
#define FF_PRINT_FLOAT	0
#define FF_STRF_ENCODE	3

/*---------------------------------------------------------------------------/
/ Locale and Namespace Configurations
/---------------------------------------------------------------------------*/

#define FF_CODE_PAGE	437
/* [mcu-app] 437 (U.S.). ffunicode.c in this repo implements only CP437; if a
/  different code page (e.g. 936 for Simplified Chinese file names) is needed,
/  replace ffunicode.c with ChaN's full version. */

#define FF_USE_LFN	1
#define FF_MAX_LFN	64
/* [mcu-app] 1: long file names with a static working buffer. This is what makes
/  `ls` print complete names instead of 8.3 aliases. Cost: FF_MAX_LFN+1 WCHARs
/  of .bss (512 B at 255) plus ffunicode.c in the build. Lower FF_MAX_LFN if
/  that RAM is needed elsewhere; 64 is plenty for typical names. */
/* [mcu-app] 2026-11-03 裁剪(64KB RAM 预算): 255 -> 64。静态 lfnbuf 从
/  512B 降到 130B, FILINFO 里的 fname 也从 256B 降到 65B(全工程有 3 处)。
/  代价: 超过 64 字符的长文件名会被 f_readdir 跳过(FF_LFN_BUF 之外看不
/  到), 而不是截断显示。本工程用到的名字最长是 /DAPLink_Box/chip 下的
/  STM32F103xE.JSON 一类, 远小于 64。 */

#define FF_LFN_UNICODE	0
#define FF_LFN_BUF		64
#define FF_SFN_BUF		12

/* [mcu-app] 2: relative-path API (f_chdir/f_getcwd) + the ".."/"." segments
/  are resolved by FatFs itself. Cost: one DWORD (fs->cdir) in FATFS plus the
/  f_chdir/f_getcwd code. Why not fake the cwd in the shell layer instead: every
/  f_open/f_opendir would then need a resolved absolute path, and ".." would have
/  to be normalised by hand — a path normaliser is exactly the kind of code that
/  silently copies to the wrong place when it gets an edge case wrong.
/  Consequence to keep in mind: a bare relative path is now relative to the
/  *current* directory, not to the root. Internal callers that must not move with
/  the user (chip_db's DAPLink_Box/chip) therefore use absolute paths. */
#define FF_FS_RPATH	2

/*---------------------------------------------------------------------------/
/ Drive/Volume Configurations
/---------------------------------------------------------------------------*/

#define FF_VOLUMES	1
/* [mcu-app] one logical drive: "0:" bound to pdrv 0 (the SD card). */

#define FF_STR_VOLUME_ID	0
#define FF_VOLUME_STRS		"SD"

#define FF_MULTI_PARTITION	0

#define FF_MIN_SS		512
#define FF_MAX_SS		512
/* [mcu-app] SD cards here are 512 B/sector, so FatFs is in fixed-sector mode
/  and disk_ioctl() does NOT need GET_SECTOR_SIZE. */

#define FF_LBA64		0
#define FF_MIN_GPT		0x10000000

#define FF_USE_TRIM		0

/*---------------------------------------------------------------------------/
/ System Configurations
/---------------------------------------------------------------------------*/

#define FF_FS_TINY		0

#define FF_FS_EXFAT		0
/* [mcu-app] 0: FAT12/16/32 only. exFAT would require FF_USE_LFN >= 1. */

#define FF_FS_NORTC		1
#define FF_NORTC_MON	1
#define FF_NORTC_MDAY	1
#define FF_NORTC_YEAR	2024
/* [mcu-app] 1: the board has no RTC battery, so every timestamp is the fixed
/  value above instead of calling get_fattime(). */

#define FF_FS_NOFSINFO	0

#define FF_FS_LOCK		0

#define FF_FS_REENTRANT	0
/* [mcu-app] 0: all FatFs calls happen from the shell/main context. */

/*--- End of configuration options ---*/
