/* ============================================================================
 *  diskio.c —— FatFs 低层磁盘 I/O 胶合层(中间件层)
 *
 *  FatFs(R0.14b)只认 disk_status/disk_initialize/disk_read/disk_write/
 *  disk_ioctl 五个回调。本文件把驱动 0 绑定到 bsp_sd 的块设备接口,
 *  因此不含任何厂商符号(无 HAL_SD_xxx / SDIO_xxx / SD_HandleTypeDef)——
 *  换芯片时只替换 bsp/src/<chip>/.../bsp_sd.c, 本文件零改动。
 *
 *  扇区: 固定 512B(ffconf.h 中 FF_MIN_SS = FF_MAX_SS = 512),
 *  因此 GET_SECTOR_SIZE 不会被 FatFs 调用, 无需实现。
 * ========================================================================== */
#include "ff.h"
#include "diskio.h"
#include "bsp_sd.h"
#include <stddef.h>   /*NULL*/

/*物理驱动器号 -> bsp_sd 的绑定(当前只有一个卡槽)*/
#define DEV_SD  0U

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv != DEV_SD)
    {
        return STA_NOINIT;
    }
    return (bsp_sd_is_ready() != 0U) ? 0U : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv != DEV_SD)
    {
        return STA_NOINIT;
    }
    if (bsp_sd_init() != BSP_SD_OK)
    {
        return STA_NOINIT | STA_NODISK;
    }
    return 0U;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv != DEV_SD)
    {
        return RES_PARERR;
    }
    if ((count == 0U) || (buff == NULL))
    {
        return RES_PARERR;
    }
    if (bsp_sd_is_ready() == 0U)
    {
        return RES_NOTRDY;
    }
    return (bsp_sd_read_blocks((uint32_t)sector, buff, count) == BSP_SD_OK)
           ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv != DEV_SD)
    {
        return RES_PARERR;
    }
    if ((count == 0U) || (buff == NULL))
    {
        return RES_PARERR;
    }
    if (bsp_sd_is_ready() == 0U)
    {
        return RES_NOTRDY;
    }
    return (bsp_sd_write_blocks((uint32_t)sector, buff, count) == BSP_SD_OK)
           ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv != DEV_SD)
    {
        return RES_PARERR;
    }
    if (bsp_sd_is_ready() == 0U)
    {
        return RES_NOTRDY;
    }

    switch (cmd)
    {
        case CTRL_SYNC:
            return (bsp_sd_sync() == BSP_SD_OK) ? RES_OK : RES_ERROR;

        case GET_SECTOR_COUNT:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(LBA_t *)buff = (LBA_t)bsp_sd_get_sector_count();
            return RES_OK;

        case GET_BLOCK_SIZE:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(DWORD *)buff = 1U;    /*擦除块大小以扇区计: 交给卡内部管理*/
            return RES_OK;

        case MMC_GET_TYPE:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(BYTE *)buff = bsp_sd_get_card_type();
            return RES_OK;

        default:
            return RES_PARERR;
    }
}
