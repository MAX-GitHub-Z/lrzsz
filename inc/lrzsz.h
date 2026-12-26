#ifndef LRZSZ_H
#define LRZSZ_H

#include <stdint.h>
#include "lrzsz_port.h"

/* ============================================================================
 *  lrzsz —— XMODEM / YMODEM / ZMODEM 收发协议核心
 *
 *  模块边界:
 *    本模块只认"字节流回调 + 文件读写回调", 不 include 任何 BSP/FatFs/shell。
 *    回调定义在 lrzsz_port.h(移植契约); 命令解析与命令行接口见本文件末尾。
 * ========================================================================== */

/* ---------------- 运行参数(由命令行选项设置) ----------------
 * 一份模块内缺省值; lrzsz_receive/lrzsz_send 传 NULL = 全部缺省。
 * 每个位对应一个命令行选项, 见 lrzsz_cli.c 的选项表。 */
typedef struct
{
    uint32_t flags;         /* -q -v -a -b -y -+ -p -E -n -N -j -f -H -e -r -u -U -D -O -T -c */
    uint16_t blk_len;       /* -k/-4/-8/-5/-9 决定的块长: 0=缺省, 否则 128/1024 */
    uint32_t timeout_ms;    /* -t N(0.1s): 单块超时; 0 = 缺省 */
    uint32_t max_errors;    /* --errors N: 连续错误上限; 0 = 缺省 */
    uint32_t buf_size;      /* -B N: 缓冲长度; 0 = 缺省 */
    uint32_t min_bps;       /* -m N: 最低速率; 0 = 不限 */
    uint32_t stop_at_s;     /* -s +N: N 秒后停止; 0 = 不限 */
} lrzsz_opts_t;

#define LRZSZ_OPT_QUIET         (1UL << 0)
#define LRZSZ_OPT_VERBOSE       (1UL << 1)
#define LRZSZ_OPT_BINARY        (1UL << 3)
#define LRZSZ_OPT_ASCII         (1UL << 2)   /* -a: 接受但按二进制传 */
#define LRZSZ_OPT_OVERWRITE     (1UL << 4)
#define LRZSZ_OPT_APPEND        (1UL << 5)
#define LRZSZ_OPT_PROTECT       (1UL << 6)
#define LRZSZ_OPT_RENAME        (1UL << 7)
#define LRZSZ_OPT_NEWER         (1UL << 8)   /* -n/-N: 无 stat, 解析后忽略 */
#define LRZSZ_OPT_NEWER_LONGER  (1UL << 9)
#define LRZSZ_OPT_JUNK_PATH     (1UL << 10)
#define LRZSZ_OPT_FULL_PATH     (1UL << 11)
#define LRZSZ_OPT_CRC_CHECK     (1UL << 12)
#define LRZSZ_OPT_ESCAPE        (1UL << 13)
#define LRZSZ_OPT_UNLINK        (1UL << 15)
#define LRZSZ_OPT_UNRESTRICT    (1UL << 16)
#define LRZSZ_OPT_NULL_DEV      (1UL << 17)
#define LRZSZ_OPT_NO_TIMEOUT    (1UL << 18)
#define LRZSZ_OPT_TURBO         (1UL << 19)
#define LRZSZ_OPT_USE_CRC       (1UL << 20)
#define LRZSZ_OPT_SET(f, b)     (((f) & (b)) != 0U)

typedef enum
{
    LRZSZ_PROTO_ZMODEM = 0,
    LRZSZ_PROTO_XMODEM,
    LRZSZ_PROTO_YMODEM
} lrzsz_proto_t;

/* ---------------- 返回码 ---------------- */
#define LRZSZ_OK           0
#define LRZSZ_ERR         (-1)   /* 协议/数据错误 */
#define LRZSZ_TIMEOUT     (-2)   /* 等待超时 */
#define LRZSZ_CANCELLED   (-3)   /* 对端 CAN 取消或用户中止 */
#define LRZSZ_IO_ERROR    (-4)   /* 文件/传输回调失败 */
#define LRZSZ_INVALID_ARG (-5)   /* 参数非法或该协议未编入 */

/* ---------------- 状态(供上层显示/诊断) ---------------- */
typedef enum
{
    LRZSZ_ST_IDLE = 0,
    LRZSZ_ST_HANDSHAKE,   /* 等对端起手/发握手帧 */
    LRZSZ_ST_FILE_HDR,    /* 收/发文件头(名字、长度) */
    LRZSZ_ST_DATA,        /* 数据块收发中 */
    LRZSZ_ST_WAIT_ACK,    /* 等对端确认 */
    LRZSZ_ST_EOF,         /* 文件尾确认 */
    LRZSZ_ST_FIN,         /* 会话收尾 */
    LRZSZ_ST_ERROR        /* 会话异常结束 */
} lrzsz_state_t;

/* ---------------- 传输接口: 调用方提供 ---------------- */
typedef struct
{
    void     *ctx;
    /* 读取最多 len 字节; 无数据时最多等 timeout_ms, 返回实际字节数(可为 0) */
    uint32_t (*read)(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms);
    /* 写出全部 len 字节(内部阻塞到发完) */
    void     (*write)(void *ctx, const uint8_t *buf, uint32_t len);
    /* 毫秒时基 */
    uint32_t (*tick)(void *ctx);
} lrzsz_io_t;

/* ---------------- 接收落地 ---------------- */
typedef struct
{
    void    *ctx;
    /* 新建/截断文件。name 为对端文件名(size=0 表示未知)。0=成功 */
    int32_t (*open)(void *ctx, const char *name, uint32_t size);
    int32_t (*write)(void *ctx, const uint8_t *data, uint32_t len);
    /* ok=1 正常收完; ok=0 出错(调用方应删除残缺文件)。0=成功 */
    int32_t (*close)(void *ctx, uint8_t ok);
    /* 可选: 进度回调(可为 NULL) */
    void    (*progress)(void *ctx, uint32_t got, uint32_t total);
} lrzsz_sink_t;

/* ---------------- 发送来源 ---------------- */
typedef struct
{
    void    *ctx;
    /* 打开待发文件, *size 返回长度。0=成功 */
    int32_t (*open)(void *ctx, const char *name, uint32_t *size);
    /* 读取最多 len 字节, *got 返回实际读取数(0=EOF)。0=成功。
     * 契约: 只有到文件尾才允许短读, 否则会被当成 EOF。 */
    int32_t (*read)(void *ctx, uint8_t *buf, uint32_t len, uint32_t *got);
    /* 可选: 定位到 pos(重传时使用)。NULL 表示不支持 */
    int32_t (*seek)(void *ctx, uint32_t pos);
    void    (*close)(void *ctx);
    void    (*progress)(void *ctx, uint32_t sent, uint32_t total);
} lrzsz_source_t;

/* ---------------- 统计 ---------------- */
typedef struct
{
    uint32_t files_ok;
    uint32_t files_failed;
    uint32_t bytes;
    uint32_t retries;
} lrzsz_stats_t;

/* 接收: 会话直到对端结束(ZMODEM=ZFIN, XMODEM=EOT, YMODEM=空块 0)。
 * proto 指定的协议未编入时返回 LRZSZ_INVALID_ARG。
 * opt 为 NULL 时全部使用缺省参数。 */
int32_t lrzsz_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                      lrzsz_proto_t proto, lrzsz_stats_t *st,
                      const lrzsz_opts_t *opt);

/* 发送: 发送单个文件(name 为对端看到的文件名)。 */
int32_t lrzsz_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                   const char *name, lrzsz_proto_t proto,
                   lrzsz_stats_t *st, const lrzsz_opts_t *opt);

/* 当前会话状态(会话结束后保持最后一次, 新的会话开始时复位)。
 * LRZSZ_ENABLE_DEBUG=0 时不提供(状态机不编入)。 */
#if LRZSZ_ENABLE_DEBUG
lrzsz_state_t lrzsz_state_get(void);
#endif

/* 返回码 -> 一行可读描述 */
const char *lrzsz_strerror(int32_t rc);



/* ============================================================================
 *  rz/sz 命令行层(与具体 shell 无关)
 *
 *    rz|rb|rx [options] [dir]          接收(dir 缺省 = 当前目录)
 *    sz|sb|sx [options] <file>...      发送一个或多个文件
 *    -h / --help, --version
 * ========================================================================== */

/* shell 需要注册的命令名表(以 NULL 结尾), 已按 LRZSZ_ENABLE_* 裁剪 */
extern const char *const lrzsz_cmd_names[];

/* 执行一条 lrzsz 命令。argv[0] 为命令名, argc ≥ 1。 */
int32_t lrzsz_cmd(uint8_t argc, char **argv);

/* ---- shell 侧可覆写的输出(弱符号默认走移植表 puts) ---- */
void lrzsz_cli_puts(const char *line);
void lrzsz_cli_printf(const char *fmt, ...);

/* ---- 会话层位于 lrzsz_cli.c: 把选项/文件接到协议核心 ---- */
int32_t lrzsz_cli_rx(lrzsz_proto_t proto, const lrzsz_opts_t *opt, const char *dir);
int32_t lrzsz_cli_tx(lrzsz_proto_t proto, const lrzsz_opts_t *opt,
                     const char *const *files, uint8_t nfiles);

#endif /* LRZSZ_H */
