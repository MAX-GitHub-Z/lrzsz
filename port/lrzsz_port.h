#ifndef LRZSZ_PORT_H
#define LRZSZ_PORT_H

#include <stdint.h>

/* ============================================================================
 *  lrzsz_port.h —— 移植层唯一的头文件
 *
 *  上半部分: 编译裁剪与超时/重试参数(用 -D 或直接改这里)。
 *  下半部分: 新平台必须实现的移植函数(7 必选 + 4 可选 + lrzsz_port_get)。
 *  把本文件与你的 <平台>_lrzsz.c 放在一起、把本目录加入 include 路径即可。
 * ========================================================================== */

/* ============================================================================
 *  配置 —— 外部(工程/产品)通过 -D 或直接改本节来裁剪与调参
 *
 *  模块内部任何文件只允许 include 标准库、本文件与 lrzsz_port.h;
 *  依赖具体平台的代码一律放在移植层(见 port/ 下的模板与示例)。
 * ========================================================================== */

/* ---------------- 协议裁剪 ---------------- */
#ifndef LRZSZ_ENABLE_ZMODEM
#define LRZSZ_ENABLE_ZMODEM   1     /* ZMODEM(批量、流式、16 位 CRC) */
#endif
#ifndef LRZSZ_ENABLE_XMODEM
#define LRZSZ_ENABLE_XMODEM   1     /* XMODEM(单文件、无文件名) */
#endif
#ifndef LRZSZ_ENABLE_YMODEM
#define LRZSZ_ENABLE_YMODEM   1     /* YMODEM(批量、带文件名/长度) */
#endif

/* ---------------- 调试/诊断裁剪 ----------------
 * 1 = 编入状态机查询、进度回调(-v)与内部提示(crc 错、setup 帧等):
 *     便于定位问题, 但多约 0.3KB 代码; 还会让每条命令多打印进度行。
 * 0 = 移除全部调试内容; 传输与命令解析不受影响。 */
#ifndef LRZSZ_ENABLE_DEBUG
#define LRZSZ_ENABLE_DEBUG     1
#endif

/* ---------------- XMODEM ---------------- */
#ifndef LRZSZ_XM_BLK
#define LRZSZ_XM_BLK          128   /* 128 或 1024 */
#endif
#ifndef LRZSZ_XM_CRC
#define LRZSZ_XM_CRC          1     /* 1=优先 CRC16(发 'C'), 0=校验和(发 NAK) */
#endif
#ifndef LRZSZ_XM_NAME
#define LRZSZ_XM_NAME         "RECV.BIN"  /* XMODEM 无文件名, 接收时的落地名 */
#endif

/* ---------------- YMODEM ---------------- */
#ifndef LRZSZ_YM_BLK
#define LRZSZ_YM_BLK          1024  /* 128 或 1024 */
#endif

/* 三协议共用的块缓冲(同一时刻只跑一个会话)。X/YMODEM 最大块 1KB;
 * 若调大 LRZSZ_ZM_PKT 也要同步调大本值。
 * 接收块长由对端的 SOH/STX 决定, 本值不能小于 X/YMODEM 的最大块长。 */
#ifndef LRZSZ_BLK_BUF_SIZE
#define LRZSZ_BLK_BUF_SIZE    1024
#endif

/* ---------------- 公共时序 ---------------- */
#ifndef LRZSZ_BLK_TIMEOUT_MS
#define LRZSZ_BLK_TIMEOUT_MS  1000  /* 单字节/单块等待上限 */
#endif
#ifndef LRZSZ_START_TIMEOUT_MS
#define LRZSZ_START_TIMEOUT_MS 10000 /* 等对端起手的总时长 */
#endif
#ifndef LRZSZ_MAX_RETRY
#define LRZSZ_MAX_RETRY       10    /* 单块重试上限 */
#endif
#ifndef LRZSZ_MAX_ERRORS
#define LRZSZ_MAX_ERRORS      20    /* ZMODEM 连续错误上限 */
#endif

/* ---------------- ZMODEM ---------------- */
#ifndef LRZSZ_ZM_PKT
#define LRZSZ_ZM_PKT          1024  /* 单个数据子包上限 */
#endif
#ifndef LRZSZ_ZM_NAME_MAX
#define LRZSZ_ZM_NAME_MAX     256   /* ZFILE 文件名+属性串上限 */
#endif
#ifndef LRZSZ_ZM_WAIT_RINIT_MS
#define LRZSZ_ZM_WAIT_RINIT_MS 40000 /* 等 ZRINIT/ZFILE 的总时长 */
#endif
/* ZRINIT 的 P0/P1 必须为 0: 部分终端用正则匹配帧形状来拉起主机端 rz,
 * 填非 0 会导致主机端永远不起 sz。详见 README 的注意事项。 */
#ifndef LRZSZ_ZM_BUF_LEN
#define LRZSZ_ZM_BUF_LEN      0
#endif

/* ---------------- 让出 ----------------
 * 等待对端数据时, lrzsz__getc() 会按 10ms 切片轮询并在切片间调用让出钩子。
 * 钩子来自移植表 lrzsz_port_t::yield(可为 NULL = 不让出), 组件不直接
 * 依赖任何 RTOS/延时函数。 */

/* ============================================================================
 *  移植契约 —— 新平台要实现的就是下面这些（7 必选 + 4 可选 + lrzsz_port_get）
 *
 *  文件模型故意做成"打开一个句柄, 再读或写", 不区分收、发两套回调 ——
 *  换文件系统时只写 4 个函数。
 *
 *  通道(串口 / USB / ...)由调用方在调用 lrzsz_cmd() 之前接好, 组件不感知。
 * ========================================================================== */

#define LRZSZ_FILE_WRITE   1U   /* 打开供写入 */
#define LRZSZ_FILE_READ    2U   /* 打开供读取 */
#define LRZSZ_FILE_APPEND  4U   /* 追加到已有文件末尾 */
/* bit3 原为 RESUME(断点续传): 协议层从不使用已有偏移, 已删除, 勿再复用该位 */
#define LRZSZ_FILE_EXCL    16U  /* 仅新建: 已存在则返回 -1(用于 -p/-E) */

typedef struct
{
    void *ctx;

    /* ---- 传输通道 ---- */
    /* 读最多 len 字节, 无数据最多等 timeout_ms; 返回实得字节数(可为 0) */
    uint32_t (*io_read)(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms);
    /* 写出全部 len 字节 */
    void     (*io_write)(void *ctx, const uint8_t *buf, uint32_t len);
    /* 毫秒时基 */
    uint32_t (*tick)(void *ctx);

    /* ---- 文件 ---- */
    /* 成功返回 0 并给出 *h。
     *   WRITE: *pos = 已有长度(仅 APPEND 有意义), 其余为 0;
     *          APPEND 时实现方负责把写位置移到末尾(截断位不得生效);
     *   READ : *pos = 文件长度(用于 YMODEM 块 0 与进度)。 */
    int32_t  (*file_open)(void *ctx, const char *path, uint8_t mode,
                          void **h, uint32_t *pos);
    int32_t  (*file_read)(void *ctx, void *h, uint8_t *buf, uint32_t len, uint32_t *got);
    int32_t  (*file_write)(void *ctx, void *h, const uint8_t *buf, uint32_t len);
    /* ok=0 表示传输失败, 实现方可删除残缺文件 */
    void     (*file_close)(void *ctx, void *h, uint8_t ok);

    /* ---- 可选 ---- */
    int32_t  (*file_seek)(void *ctx, void *h, uint32_t pos);   /* NULL = 不支持 */
    int32_t  (*file_remove)(void *ctx, const char *path);      /* NULL = -D/-u 忽略 */
    void     (*yield)(void *ctx);                              /* NULL = 不让出 */
    void     (*puts)(void *ctx, const char *line);             /* NULL = 不输出 */
} lrzsz_port_t;

/* 工程实现: 返回本平台的移植表(常量地址, 组件不释放) */
const lrzsz_port_t *lrzsz_port_get(void);

#endif /* LRZSZ_PORT_H */
