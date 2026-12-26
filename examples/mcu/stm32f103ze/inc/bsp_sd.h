#ifndef BSP_SD_H
#define BSP_SD_H

#include <stdint.h>

/* ============================================================================
 *  bsp_sd.h —— SD 卡块设备契约
 *
 *  examples/mcu/fatfs/src/diskio.c 只认本头文件里的 5 个函数，把 FatFs 的
 *  磁盘回调绑到具体硬件。这里的实现见 src/sd.c（STM32F1 SDIO + HAL_SD 轮询）。
 *  换芯片时只替换 sd.c，diskio.c 和上层零改动。
 *
 *  扇区固定 512B（ffconf.h: FF_MIN_SS = FF_MAX_SS = 512）。
 * ========================================================================== */

#define BSP_SD_OK           0
#define BSP_SD_ERR_NOCARD   (-1)
#define BSP_SD_ERR_RW       (-2)

int32_t  bsp_sd_init(void);
uint8_t  bsp_sd_is_ready(void);
uint32_t bsp_sd_get_sector_count(void);
uint8_t  bsp_sd_get_card_type(void);
int32_t  bsp_sd_read_blocks(uint32_t sector, uint8_t *buf, uint32_t count);
int32_t  bsp_sd_write_blocks(uint32_t sector, const uint8_t *buf, uint32_t count);
int32_t  bsp_sd_sync(void);

#endif /* BSP_SD_H */
