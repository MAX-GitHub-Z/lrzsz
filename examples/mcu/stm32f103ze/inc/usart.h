#ifndef USART_H
#define USART_H

#include <stdint.h>

/* USART1（PA9 TX / PA10 RX，115200 8N1）中断接收 + 环形缓冲。
 * 既是命令行的输入输出，也是 lrzsz 移植层的传输通道。 */

void     usart_init(void);
void     usart_write(const uint8_t *buf, uint32_t len);
void     usart_puts(const char *s);
void     usart_printf(const char *fmt, ...);

uint32_t usart_rx_read(uint8_t *buf, uint32_t len);   /* 立即返回，0=无数据 */
uint32_t usart_rx_available(void);
void     usart_rx_flush(void);
uint32_t usart_rx_dropped(void);

#endif /* USART_H */
