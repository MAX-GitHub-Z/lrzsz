/* ============================================================================
 *  clock.c —— 系统时钟与 SysTick
 *
 *  HSE 8MHz * PLL9 = 72MHz；HSE 起振失败时回退 HSI/2 * PLL16 = 64MHz。
 *  同时提供强符号 SysTick_Handler：启动文件里它是弱符号，落到 Default_Handler，
 *  不覆盖的话 HAL_GetTick() 永远不走。
 * ========================================================================== */
#include "stm32f1xx_hal.h"

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc;
    RCC_ClkInitTypeDef clk;

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
    osc.HSIState       = RCC_HSI_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLMUL     = RCC_PLL_MUL9;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK)
    {
        osc.OscillatorType     = RCC_OSCILLATORTYPE_HSI;
        osc.HSEState           = RCC_HSE_OFF;
        osc.HSIState           = RCC_HSI_ON;
        osc.PLL.PLLState       = RCC_PLL_ON;
        osc.PLL.PLLSource      = RCC_PLLSOURCE_HSI_DIV2;
        osc.PLL.PLLMUL         = RCC_PLL_MUL16;
        if (HAL_RCC_OscConfig(&osc) != HAL_OK)
        {
            while (1)
            {
            }
        }
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                         RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK)
    {
        while (1)
        {
        }
    }
    SystemCoreClockUpdate();
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}
