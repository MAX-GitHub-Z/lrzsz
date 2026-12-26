#ifndef LRZSZ_INTERNAL_H
#define LRZSZ_INTERNAL_H

#include <stdint.h>
#include "lrzsz.h"
#include "lrzsz_port.h"

/* 模块内部共享的 CRC / 字节 IO / 状态工具。 */

/* ---- 状态机 ----
 * 协议实现里到处调用; 关闭调试时退化为空操作宏, 不产生代码。 */
#if LRZSZ_ENABLE_DEBUG
void lrzsz__set_state(lrzsz_state_t st);
#else
#define lrzsz__set_state(st)  ((void)0)
#endif

/* ---- 会话共享缓冲(单会话独占) ---- */
extern uint8_t lrzsz__blk_buf[LRZSZ_BLK_BUF_SIZE];
extern char    lrzsz__name_buf[LRZSZ_ZM_NAME_MAX];

/* ---- 字节 IO ----
 * lrzsz__getc 在等待期间按小片轮询并调用 LRZSZ_YIELD(), 因此所有协议慢等点
 * 天然让出 CPU。返回值 >=0 为字节, LRZSZ_TIMEOUT(错误码) 为超时。 */
int32_t lrzsz__getc(const lrzsz_io_t *io, uint32_t timeout_ms);
void    lrzsz__put(const lrzsz_io_t *io, const uint8_t *buf, uint32_t len);
void    lrzsz__putc(const lrzsz_io_t *io, uint8_t c);

/* ---- 回退字节(ZMODEM 解析 HEX 头尾部时使用) ---- */
void    lrzsz__unget_reset(void);
void    lrzsz__unget(int32_t c);
int32_t lrzsz__raw_byte(const lrzsz_io_t *io, uint32_t timeout_ms);

/* ---- CRC ---- */
uint16_t lrzsz__crc16_update(uint16_t crc, uint8_t c);
uint16_t lrzsz__crc16(const uint8_t *buf, uint32_t len);
uint8_t  lrzsz__sum8(const uint8_t *buf, uint32_t len);   /* XMODEM 校验和 */

/* ---- 移植表(懒加载 lrzsz_port_get()) ---- */
const lrzsz_port_t *lrzsz__port(void);
void lrzsz__yield(void);
void lrzsz__opt_apply(const lrzsz_opts_t *opt);

/* ---- 运行参数 ---- */
extern lrzsz_opts_t lrzsz__opt;          /* 当前会话参数(lrzsz_receive/send 开头生效) */
#define LRZSZ_OPT(f)   ((lrzsz__opt.flags & (f)) != 0U)
#define LRZSZ_TMO  ((lrzsz__opt.timeout_ms != 0U) ? lrzsz__opt.timeout_ms : (uint32_t)LRZSZ_BLK_TIMEOUT_MS)
#define LRZSZ_MAXERR   ((lrzsz__opt.max_errors != 0U) ? lrzsz__opt.max_errors : (uint32_t)LRZSZ_MAX_ERRORS)
#define LRZSZ_BLKLEN(def) ((lrzsz__opt.blk_len != 0U) ? (uint32_t)lrzsz__opt.blk_len : (uint32_t)(def))

/* ---- 提示输出(实现走移植表 puts, 未提供则丢弃) ----
 * lrzsz__say 自带行尾; 需要续行时用 lrzsz__putf(不带行尾)。
 * LRZSZ_ENABLE_DEBUG=0 时全部编译掉。 */
#if LRZSZ_ENABLE_DEBUG
void lrzsz__say(const char *fmt, ...);
void lrzsz__putf(const char *fmt, ...);
#define lrzsz__log(...)  do { if (!LRZSZ_OPT(LRZSZ_OPT_QUIET)) lrzsz__say(__VA_ARGS__); } while (0)
#else
#define lrzsz__say(...)  ((void)0)
#define lrzsz__putf(...) ((void)0)
#define lrzsz__log(...)  ((void)0)
#endif

/* ---- 杂项 ---- */
const char *lrzsz__basename(const char *name);
uint32_t    lrzsz__fmt_u32(char *out, uint32_t v);

/* ---- XMODEM 块级收发: YMODEM 复用, 只要 X 或 Y 有一个启用就编入 ---- */

int32_t lrzsz__xmodem_start_rx(const lrzsz_io_t *io, uint8_t *use_crc,
                               uint32_t timeout_ms);

/* 收一数据块。返回块长(128/1024), 或 LRZSZ_* 负值。 */
int32_t lrzsz__xmodem_rx_block(const lrzsz_io_t *io, uint8_t *block,
                               uint32_t cap, uint8_t *seq, uint8_t use_crc,
                               uint32_t timeout_ms);

int32_t lrzsz__xmodem_start_tx(const lrzsz_io_t *io, uint8_t *use_crc,
                               uint32_t timeout_ms);

void lrzsz__xmodem_tx_block(const lrzsz_io_t *io, const uint8_t *block,
                            uint32_t len, uint8_t seq, uint8_t use_crc);

/* ---- 各协议实现(由 lrzsz_receive/send 分发) ---- */
int32_t lrzsz__zmodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st);
int32_t lrzsz__zmodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st);
int32_t lrzsz__xmodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st);
int32_t lrzsz__xmodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st);
int32_t lrzsz__ymodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st);
int32_t lrzsz__ymodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st);

#endif /* LRZSZ_INTERNAL_H */
