/* ============================================================================
 *  usart.c —— USART1 驱动（PA9 TX / PA10 RX，115200 8N1）
 *
 *  中断逐字节接收 -> 软件环形缓冲；发送阻塞轮询（io_write 要求返回即已发出）。
 *  既是本示例的 shell 通道，也是 lrzsz 移植层的传输通道（见 port.c）。
 * ========================================================================== */
#include "usart.h"
#include "stm32f1xx_hal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define USART_RX_BUF_SIZE  2048U

static UART_HandleTypeDef s_huart;
static uint8_t  s_rx_byte;
static uint8_t  s_rx_buf[USART_RX_BUF_SIZE];
static volatile uint32_t s_rx_head;      /* ISR 写 */
static volatile uint32_t s_rx_tail;      /* 主循环读 */
static volatile uint32_t s_rx_dropped;

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio;

    if (huart->Instance != USART1)
    {
        return;
    }
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    gpio.Pin   = GPIO_PIN_9;            /* TX: 复用推挽 */
    gpio.Mode  = GPIO_MODE_AF_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio);

    gpio.Pin  = GPIO_PIN_10;            /* RX: 浮空输入 */
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    HAL_NVIC_SetPriority(USART1_IRQn, 1U, 0U);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&s_huart);
}

static void rx_rearm(void)
{
    (void)HAL_UART_Receive_IT(&s_huart, &s_rx_byte, 1U);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    uint32_t next = (s_rx_head + 1U) % USART_RX_BUF_SIZE;

    (void)huart;
    if (next == s_rx_tail)
    {
        s_rx_dropped++;                 /* 缓冲满: 新字节丢弃，协议靠重传兜底 */
    }
    else
    {
        s_rx_buf[s_rx_head] = s_rx_byte;
        s_rx_head = next;
    }
    rx_rearm();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    /* ORE/FE/NE/PE 后 HAL 会结束接收（RxState=READY），必须重启接收机器 */
    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_PEFLAG(huart);
    (void)HAL_UART_AbortReceive(huart);
    huart->ErrorCode = HAL_UART_ERROR_NONE;
    rx_rearm();
}

void usart_init(void)
{
    memset(&s_huart, 0, sizeof(s_huart));
    s_huart.Instance          = USART1;
    s_huart.Init.BaudRate     = 115200U;
    s_huart.Init.WordLength   = UART_WORDLENGTH_8B;
    s_huart.Init.StopBits     = UART_STOPBITS_1;
    s_huart.Init.Parity       = UART_PARITY_NONE;
    s_huart.Init.Mode         = UART_MODE_TX_RX;
    s_huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    s_huart.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&s_huart);
    rx_rearm();
}

void usart_write(const uint8_t *buf, uint32_t len)
{
    while (len > 0U)
    {
        uint32_t chunk = (len > 256U) ? 256U : len;

        (void)HAL_UART_Transmit(&s_huart, (uint8_t *)buf, (uint16_t)chunk,
                                HAL_MAX_DELAY);
        buf += chunk;
        len -= chunk;
    }
}

void usart_puts(const char *s)
{
    usart_write((const uint8_t *)s, (uint32_t)strlen(s));
}

void usart_printf(const char *fmt, ...)
{
    char    buf[160];
    va_list ap;
    int     n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0)
    {
        uint32_t len = (uint32_t)n;

        if (len >= sizeof(buf))
        {
            len = sizeof(buf) - 1U;
        }
        usart_write((const uint8_t *)buf, len);
    }
}

uint32_t usart_rx_read(uint8_t *buf, uint32_t len)
{
    uint32_t got = 0U;

    while ((got < len) && (s_rx_tail != s_rx_head))
    {
        buf[got++] = s_rx_buf[s_rx_tail];
        s_rx_tail = (s_rx_tail + 1U) % USART_RX_BUF_SIZE;
    }
    return got;
}

uint32_t usart_rx_available(void)
{
    return (s_rx_head + USART_RX_BUF_SIZE - s_rx_tail) % USART_RX_BUF_SIZE;
}

void usart_rx_flush(void)
{
    s_rx_tail = s_rx_head;
}

uint32_t usart_rx_dropped(void)
{
    return s_rx_dropped;
}
