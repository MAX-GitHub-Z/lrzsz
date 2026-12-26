/* ============================================================================
 *  sd.c —— STM32F103 SDIO 块设备（HAL_SD 轮询，1 位总线）
 *
 *  实现 bsp_sd.h 契约，供 examples/mcu/fatfs/src/diskio.c 调用。
 *  引脚：PC8..PC12(D0..D3/CLK) + PD2(CMD)。
 *
 *  逐块轮询（每次 1 块 512B）：多块传输中途出错容易把卡/外设状态机卡死，
 *  单块失败只损失 512B。读写失败后断电重识别一次再重试。
 * ========================================================================== */
#include "bsp_sd.h"
#include "stm32f1xx_hal.h"
#include <string.h>

#define SD_RW_TIMEOUT_MS   2000U
#define SD_WRITE_BUSY_MS   500U

static SD_HandleTypeDef s_hsd;
static uint8_t s_ready;
static uint8_t s_card_type;

void HAL_SD_MspInit(SD_HandleTypeDef *hsd)
{
    GPIO_InitTypeDef gpio;

    if (hsd->Instance != SDIO)
    {
        return;
    }
    __HAL_RCC_SDIO_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    gpio.Pin   = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                 GPIO_PIN_11 | GPIO_PIN_12;
    gpio.Mode  = GPIO_MODE_AF_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOC, &gpio);

    gpio.Pin = GPIO_PIN_2;
    HAL_GPIO_Init(GPIOD, &gpio);
}

static void sd_release(void)
{
    s_ready = 0U;
    __HAL_SD_DISABLE(&s_hsd);
    s_hsd.Instance->POWER = 0U;
    s_hsd.ErrorCode = HAL_SD_ERROR_NONE;
    s_hsd.State = HAL_SD_STATE_RESET;
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                           GPIO_PIN_11 | GPIO_PIN_12);
    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_2);
}

int32_t bsp_sd_init(void)
{
    HAL_SD_CardInfoTypeDef info;

    s_ready = 0U;
    s_card_type = 0U;

    (void)memset(&s_hsd, 0, sizeof(s_hsd));
    s_hsd.Instance = SDIO;

    /* 识别阶段由 HAL_SD_InitCard 内部用低速时钟（SDIO_INIT_CLK_DIV）完成；
     * 识别成功后 SD_InitCard 末尾按这里的 Init 把总线切到 1 位 + 下列分频。 */
    s_hsd.Init.ClockEdge           = SDIO_CLOCK_EDGE_RISING;
    s_hsd.Init.ClockBypass         = SDIO_CLOCK_BYPASS_DISABLE;
    s_hsd.Init.ClockPowerSave      = SDIO_CLOCK_POWER_SAVE_DISABLE;
    s_hsd.Init.BusWide             = SDIO_BUS_WIDE_1B;
    s_hsd.Init.HardwareFlowControl = SDIO_HARDWARE_FLOW_CONTROL_DISABLE;
    s_hsd.Init.ClockDiv            = 0x07U;

    (void)HAL_SD_Init(&s_hsd);

    /* 本 SDK 的 HAL_SD_Init 丢弃了 InitCard 的返回值，无卡时也返回 HAL_OK。
     * RCA/容量为 0 说明卡没识别成功，必须在这里拦住。 */
    if ((s_hsd.SdCard.RelCardAdd == 0U) || (s_hsd.SdCard.LogBlockNbr == 0U))
    {
        sd_release();
        return BSP_SD_ERR_NOCARD;
    }

    (void)HAL_SD_GetCardInfo(&s_hsd, &info);
    s_card_type = (info.CardType == CARD_SDHC_SDXC) ? 2U : 1U;
    s_ready = 1U;
    return BSP_SD_OK;
}

uint8_t bsp_sd_is_ready(void)
{
    return s_ready;
}

uint32_t bsp_sd_get_sector_count(void)
{
    HAL_SD_CardInfoTypeDef info;

    if ((s_ready == 0U) || (HAL_SD_GetCardInfo(&s_hsd, &info) != HAL_OK))
    {
        return 0U;
    }
    return info.LogBlockNbr;
}

uint8_t bsp_sd_get_card_type(void)
{
    return s_card_type;
}

int32_t bsp_sd_sync(void)
{
    uint32_t t0;

    if (s_ready == 0U)
    {
        return BSP_SD_ERR_NOCARD;
    }
    t0 = HAL_GetTick();
    for (;;)
    {
        s_hsd.ErrorCode = HAL_SD_ERROR_NONE;
        if (HAL_SD_GetCardState(&s_hsd) == HAL_SD_CARD_TRANSFER)
        {
            if ((s_hsd.ErrorCode & HAL_SD_ERROR_CMD_RSP_TIMEOUT) == 0U)
            {
                return BSP_SD_OK;
            }
        }
        if ((HAL_GetTick() - t0) >= SD_WRITE_BUSY_MS)
        {
            return BSP_SD_ERR_RW;
        }
        HAL_Delay(1U);
    }
}

static void sd_recover(void)
{
    sd_release();
    (void)bsp_sd_init();
}

int32_t bsp_sd_read_blocks(uint32_t sector, uint8_t *buf, uint32_t count)
{
    uint32_t i;

    if ((buf == NULL) || (count == 0U))
    {
        return BSP_SD_ERR_RW;
    }
    if (s_ready == 0U)
    {
        return BSP_SD_ERR_NOCARD;
    }
    if (bsp_sd_sync() != BSP_SD_OK)
    {
        sd_recover();
        return BSP_SD_ERR_RW;
    }
    for (i = 0U; i < count; i++)
    {
        uint32_t b = sector + i;
        uint8_t *p = buf + (i * 512U);

        if (HAL_SD_ReadBlocks(&s_hsd, p, b, 1U, SD_RW_TIMEOUT_MS) != HAL_OK)
        {
            (void)bsp_sd_sync();
            if (HAL_SD_ReadBlocks(&s_hsd, p, b, 1U, SD_RW_TIMEOUT_MS) != HAL_OK)
            {
                sd_recover();
                return BSP_SD_ERR_RW;
            }
        }
    }
    return BSP_SD_OK;
}

int32_t bsp_sd_write_blocks(uint32_t sector, const uint8_t *buf, uint32_t count)
{
    uint32_t i;

    if ((buf == NULL) || (count == 0U))
    {
        return BSP_SD_ERR_RW;
    }
    if (s_ready == 0U)
    {
        return BSP_SD_ERR_NOCARD;
    }
    if (bsp_sd_sync() != BSP_SD_OK)
    {
        sd_recover();
        return BSP_SD_ERR_RW;
    }
    for (i = 0U; i < count; i++)
    {
        uint32_t b = sector + i;
        const uint8_t *p = buf + (i * 512U);
        uint8_t tries;

        for (tries = 0U; tries < 3U; tries++)
        {
            if (HAL_SD_WriteBlocks(&s_hsd, (uint8_t *)p, b, 1U,
                                   SD_RW_TIMEOUT_MS) == HAL_OK)
            {
                break;
            }
            HAL_Delay(2U);
            (void)bsp_sd_sync();
        }
        if (tries == 3U)
        {
            sd_recover();
            return BSP_SD_ERR_RW;
        }
    }
    return BSP_SD_OK;
}
