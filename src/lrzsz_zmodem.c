/* ============================================================================
 *  lrzsz_zmodem.c —— ZMODEM 协议核心(平台无关)
 *
 *  参考: 上游 lrzsz 0.12.21rc 的 zm.c(帧编解码)、lrz.c(接收状态机)、
 *        lsz.c(发送状态机)。按 MCU 资源约束重写:
 *    - 只用 16 位 CRC(CRC-16/XMODEM); ZRINIT 不置 CANFC32, 主机 sz 自动回落。
 *    - 不做窗口/分段优化; 数据用 ZCRCG 流式发, 出错回 ZRPOS 重传。
 *    - 单文件流式写文件系统, 不缓存整文件。
 *
 *  转义: 发送转义 ZDLE/XON/XOFF 与全部控制字符(等价 -e / Zctlesc);
 *        接收解转义并跳过裸 XON/XOFF。原因见 put_escaped() 的说明。
 *
 *  让出: 所有等待都经 lrzsz__getc(), 内部按 10ms 切片轮询并调用移植表 yield。
 * ========================================================================== */
#include "lrzsz_internal.h"
#include <string.h>

#if LRZSZ_ENABLE_ZMODEM

/* ---- 帧类型 ---- */
#define ZRQINIT      0
#define ZRINIT       1
#define ZSINIT       2
#define ZACK         3
#define ZFILE        4
#define ZSKIP        5
#define ZNAK         6
#define ZABORT       7
#define ZFIN         8
#define ZRPOS        9
#define ZDATA        10
#define ZEOF         11
#define ZFERR        12
#define ZCRC         13
#define ZCHALLENGE   14
#define ZCOMPL       15
#define ZCAN         16
#define ZFREECNT     17

/* ---- 数据子包结束符 ---- */
#define ZCRCE        0x68   /* 'h' */
#define ZCRCG        0x69   /* 'i' */
#define ZCRCQ        0x6A   /* 'j' */
#define ZCRCW        0x6B   /* 'k' */

/* ---- ZRINIT 能力位 ---- */
#define CANFDX       0x01
#define CANOVIO      0x02
#define ESCCTL       0x40

/* ---- 帧字节 ---- */
#define ZPAD         0x2A
#define ZDLE         0x18
#define ZBIN         0x41
#define ZBIN32       0x43
#define ZHEX         0x42
#define ZRUB0        0x6C
#define ZRUB1        0x6D
#define XON          0x11
#define XOFF         0x13
#define CAN          0x18

/* 内部读取返回码(>0xFF 与数据字节区分) */
#define RD_GOTCRCE   (0x100 | ZCRCE)
#define RD_GOTCRCG   (0x100 | ZCRCG)
#define RD_GOTCRCQ   (0x100 | ZCRCQ)
#define RD_GOTCRCW   (0x100 | ZCRCW)
#define RD_GOTCAN    (0x100 | ZCAN)
#define RD_ERROR     (-1)
#define RD_TIMEOUT   (-2)

#define ZM_MAX_GARBAGE  4096U
/* 共用会话缓冲, 定义在 lrzsz_util.c */
#define s_data_buf   lrzsz__blk_buf
#define s_name_buf   lrzsz__name_buf

#define LRZ_RX_FLAGS  ((uint8_t)(CANFDX | CANOVIO | ESCCTL))

/* 头字段索引: b[0]=P0/F0 ... b[3]=P3/F3 */
#define HDR_F0 3U
#define HDR_F1 2U
#define HDR_F2 1U

/* ============================================================================
 *  头字段读写
 * ========================================================================== */
static uint32_t hdr_pos(const uint8_t b[4])
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
           ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void hdr_set_pos(uint8_t b[4], uint32_t pos)
{
    b[0] = (uint8_t)(pos & 0xFFU);
    b[1] = (uint8_t)((pos >> 8) & 0xFFU);
    b[2] = (uint8_t)((pos >> 16) & 0xFFU);
    b[3] = (uint8_t)((pos >> 24) & 0xFFU);
}

/* ============================================================================
 *  转义发送
 *
 *  本实现**总是**对控制字符(0x00..0x1F 与 0x80..0x9F)转义, 等价 lrzsz -e。
 *  为什么必须: 很多终端把自带 rz/sz 用**文本模式管道**接到串口,
 *  子进程写的 "\n" 会被扩成 "\r\n"; ZMODEM 8 位透明, 一旦线上出现裸 0x0A,
 *  接收端 CRC 立刻错。转义后线路只剩可打印字节, 文本管道无从破坏。
 *  对端配合: 接收端在 ZRINIT 置 ESCCTL, 要求主机 sz 也这样发。
 * ========================================================================== */
static void put_escaped(const lrzsz_io_t *io, uint8_t c, uint8_t *last)
{
    if ((c == ZDLE) || (c == XON) || (c == XOFF) ||
        (c == (XON | 0x80)) || (c == (XOFF | 0x80)) ||
        (c < 0x20U) || ((c >= 0x80U) && (c <= 0x9FU)))
    {
        lrzsz__putc(io, ZDLE);
        lrzsz__putc(io, (uint8_t)(c ^ 0x40));
    }
    else if (((c & 0x7FU) == 0x0D) && ((*last & 0x7FU) == '@'))
    {
        lrzsz__putc(io, ZDLE);
        lrzsz__putc(io, (uint8_t)(c ^ 0x40));
    }
    else
    {
        lrzsz__putc(io, c);
    }
    *last = c;
}

/* 裸读(找帧头): 跳过 XON/XOFF 流控噪声 */
static int32_t get_raw7(const lrzsz_io_t *io, uint32_t timeout_ms)
{
    int32_t c;

    for (;;)
    {
        c = lrzsz__raw_byte(io, timeout_ms);
        if (c < 0)
        {
            return c;
        }
        if ((c == XON) || (c == XOFF) || (c == (XON | 0x80)) || (c == (XOFF | 0x80)))
        {
            continue;
        }
        return c & 0xFF;
    }
}

static int32_t get_escaped(const lrzsz_io_t *io, uint32_t timeout_ms)
{
    int32_t c;

    for (;;)
    {
        c = lrzsz__raw_byte(io, timeout_ms);
        if (c < 0)
        {
            return c;
        }
        if (c != ZDLE)
        {
            if ((c == XON) || (c == XOFF) ||
                (c == (XON | 0x80)) || (c == (XOFF | 0x80)))
            {
                continue;
            }
            return c & 0xFF;
        }

        for (;;)
        {
            c = lrzsz__raw_byte(io, timeout_ms);
            if (c < 0)
            {
                return c;
            }
            if ((c == XON) || (c == XOFF) ||
                (c == (XON | 0x80)) || (c == (XOFF | 0x80)))
            {
                continue;
            }
            break;
        }

        switch (c)
        {
            case ZRUB0:  return 0x7F;
            case ZRUB1:  return 0xFF;
            case ZCRCE:  return RD_GOTCRCE;
            case ZCRCG:  return RD_GOTCRCG;
            case ZCRCQ:  return RD_GOTCRCQ;
            case ZCRCW:  return RD_GOTCRCW;
            case CAN:
            {
                uint8_t n = 1U;

                while (n < 5U)
                {
                    if (lrzsz__raw_byte(io, 100U) != CAN)
                    {
                        break;
                    }
                    n++;
                }
                return (n >= 5U) ? RD_GOTCAN : RD_ERROR;
            }
            default:
                if ((c & 0x60) == 0x40)
                {
                    return (c ^ 0x40) & 0xFF;
                }
                return RD_ERROR;
        }
    }
}

/* ---- 头发送 ---- */
static void send_bin_hdr(const lrzsz_io_t *io, uint8_t type, const uint8_t f[4])
{
    uint16_t crc;
    uint8_t last = 0U;
    uint8_t i;

    lrzsz__putc(io, ZPAD);
    lrzsz__putc(io, ZDLE);
    lrzsz__putc(io, ZBIN);
    put_escaped(io, type, &last);
    crc = lrzsz__crc16_update(0U, type);
    for (i = 0U; i < 4U; i++)
    {
        put_escaped(io, f[i], &last);
        crc = lrzsz__crc16_update(crc, f[i]);
    }
    put_escaped(io, (uint8_t)(crc >> 8), &last);
    put_escaped(io, (uint8_t)(crc & 0xFFU), &last);
}

/* 接收端应答一律用 HEX 头(与 lrzsz 的 zshhdr 一致, 反向通道抗噪) */
static void send_hex_hdr(const lrzsz_io_t *io, uint8_t type, const uint8_t f[4])
{
    static const char hexd[] = "0123456789abcdef";
    uint8_t buf[24];
    uint16_t crc;
    uint32_t n = 0U;
    uint8_t i;

    crc = lrzsz__crc16_update(0U, type);
    for (i = 0U; i < 4U; i++)
    {
        crc = lrzsz__crc16_update(crc, f[i]);
    }

    buf[n++] = ZPAD;
    buf[n++] = ZPAD;
    buf[n++] = ZDLE;
    buf[n++] = ZHEX;
    buf[n++] = (uint8_t)hexd[(type >> 4) & 0x0FU];
    buf[n++] = (uint8_t)hexd[type & 0x0FU];
    for (i = 0U; i < 4U; i++)
    {
        buf[n++] = (uint8_t)hexd[(f[i] >> 4) & 0x0FU];
        buf[n++] = (uint8_t)hexd[f[i] & 0x0FU];
    }
    buf[n++] = (uint8_t)hexd[(crc >> 12) & 0x0FU];
    buf[n++] = (uint8_t)hexd[(crc >> 8) & 0x0FU];
    buf[n++] = (uint8_t)hexd[(crc >> 4) & 0x0FU];
    buf[n++] = (uint8_t)hexd[crc & 0x0FU];
    /* 与 lrzsz zshhdr 一致: 尾部 CR + (LF|0x80)。用 0x8A 避免文本管道折叠。 */
    buf[n++] = 0x0D;
    buf[n++] = 0x8A;
    if ((type != ZACK) && (type != ZFIN))
    {
        buf[n++] = XON;
    }
    lrzsz__put(io, buf, n);
}

/* 数据子包: 转义数据 + ZDLE + frameend + CRC16(数据+frameend) */
static void send_data(const lrzsz_io_t *io, const uint8_t *buf, uint32_t len,
                      uint8_t frameend)
{
    uint16_t crc = 0U;
    uint8_t last = 0U;

    for (uint32_t i = 0U; i < len; i++)
    {
        put_escaped(io, buf[i], &last);
        crc = lrzsz__crc16_update(crc, buf[i]);
    }
    lrzsz__putc(io, ZDLE);
    lrzsz__putc(io, frameend);
    crc = lrzsz__crc16_update(crc, frameend);
    put_escaped(io, (uint8_t)(crc >> 8), &last);
    put_escaped(io, (uint8_t)(crc & 0xFFU), &last);

    if (frameend == ZCRCW)
    {
        lrzsz__putc(io, XON);
    }
}

/* 收一帧头。返回帧类型或 RD_*。b[4] 输出头字段。 */
static int32_t recv_hdr(const lrzsz_io_t *io, uint32_t timeout_ms, uint8_t b[4])
{
    int32_t c;
    uint32_t junk;

    for (junk = 0U; junk < ZM_MAX_GARBAGE; junk++)
    {
        c = get_raw7(io, timeout_ms);
        if (c < 0)
        {
            return c;
        }
        if ((c & 0x7F) != ZPAD)
        {
            continue;
        }
        for (;;)
        {
            c = get_raw7(io, timeout_ms);
            if (c < 0)
            {
                return c;
            }
            if ((c & 0x7F) != ZPAD)
            {
                break;
            }
        }
        if ((c & 0x7F) != ZDLE)
        {
            continue;
        }
        c = get_raw7(io, timeout_ms);
        if (c < 0)
        {
            return c;
        }

        if (c == ZBIN)
        {
            uint16_t crc;
            uint8_t type;

            c = get_escaped(io, timeout_ms);
            if ((c < 0) || (c > 0xFF))
            {
                return (c == RD_GOTCAN) ? RD_GOTCAN
                                        : ((c == RD_TIMEOUT) ? RD_TIMEOUT : RD_ERROR);
            }
            type = (uint8_t)c;
            crc = lrzsz__crc16_update(0U, type);
            for (uint8_t i = 0U; i < 4U; i++)
            {
                c = get_escaped(io, timeout_ms);
                if ((c < 0) || (c > 0xFF))
                {
                    return (c == RD_GOTCAN) ? RD_GOTCAN
                                            : ((c == RD_TIMEOUT) ? RD_TIMEOUT : RD_ERROR);
                }
                b[i] = (uint8_t)c;
                crc = lrzsz__crc16_update(crc, b[i]);
            }
            for (uint8_t i = 0U; i < 2U; i++)
            {
                c = get_escaped(io, timeout_ms);
                if ((c < 0) || (c > 0xFF))
                {
                    return (c == RD_GOTCAN) ? RD_GOTCAN
                                            : ((c == RD_TIMEOUT) ? RD_TIMEOUT : RD_ERROR);
                }
                crc = lrzsz__crc16_update(crc, (uint8_t)c);
            }
            return (crc == 0U) ? (int32_t)type : RD_ERROR;
        }

        if (c == ZBIN32)
        {
            /* 不发起 32 位 FCS; 收到即当错误, 由上层以 16 位重试。
             * 载荷仍按转义规则消费, 否则会读错后续帧边界。 */
            for (uint8_t i = 0U; i < 8U; i++)
            {
                int32_t v = get_escaped(io, timeout_ms);

                if (v < 0)
                {
                    return (v == RD_TIMEOUT) ? RD_TIMEOUT : RD_ERROR;
                }
            }
            return RD_ERROR;
        }

        if (c == ZHEX)
        {
            uint8_t raw[7];
            uint16_t crc;
            uint8_t type;

            for (uint8_t i = 0U; i < 7U; i++)
            {
                int32_t hi = get_raw7(io, timeout_ms);
                int32_t lo;
                uint8_t hv;
                uint8_t lv;

                if (hi < 0)
                {
                    return hi;
                }
                lo = get_raw7(io, timeout_ms);
                if (lo < 0)
                {
                    return lo;
                }
                hv = (uint8_t)hi;
                lv = (uint8_t)lo;
                hv = (uint8_t)((hv >= (uint8_t)'a') ? (uint8_t)(hv - (uint8_t)'a' + 10U)
                                                    : (uint8_t)(hv - (uint8_t)'0'));
                lv = (uint8_t)((lv >= (uint8_t)'a') ? (uint8_t)(lv - (uint8_t)'a' + 10U)
                                                    : (uint8_t)(lv - (uint8_t)'0'));
                raw[i] = (uint8_t)((hv << 4) | lv);
            }
            type = raw[0];
            crc = lrzsz__crc16(raw, 7U);
            if (crc != 0U)
            {
                return RD_ERROR;
            }
            b[0] = raw[1];
            b[1] = raw[2];
            b[2] = raw[3];
            b[3] = raw[4];
            {
                int32_t d = lrzsz__raw_byte(io, 100U);

                if ((d == 0x0D) || (d == 0x8D))
                {
                    d = lrzsz__raw_byte(io, 100U);
                    if ((d == 0x0A) || (d == 0x8A))
                    {
                        (void)lrzsz__raw_byte(io, 100U);   /* 可能的 XON */
                    }
                    else if (d >= 0)
                    {
                        lrzsz__unget(d);
                    }
                }
                else if (d >= 0)
                {
                    lrzsz__unget(d);
                }
            }
            return (int32_t)type;
        }

        if (c == CAN)
        {
            return RD_GOTCAN;
        }
    }
    return RD_ERROR;
}

/* 收一个数据子包。frameend 输出结束符。 */
static int32_t recv_data(const lrzsz_io_t *io, uint32_t timeout_ms, uint8_t *buf,
                         uint32_t cap, uint32_t *len, uint8_t *frameend)
{
    uint16_t crc = 0U;
    uint32_t n = 0U;
    int32_t c;

    for (;;)
    {
        c = get_escaped(io, timeout_ms);
        if (c == RD_TIMEOUT)
        {
            return LRZSZ_TIMEOUT;
        }
        if (c == RD_GOTCAN)
        {
            return LRZSZ_CANCELLED;
        }
        if (c == RD_ERROR)
        {
            return LRZSZ_ERR;
        }
        if ((c == RD_GOTCRCE) || (c == RD_GOTCRCG) ||
            (c == RD_GOTCRCQ) || (c == RD_GOTCRCW))
        {
            int32_t hi = get_escaped(io, timeout_ms);
            int32_t lo;
            uint16_t want;
            uint8_t  fe = (uint8_t)(c & 0xFF);

            if (hi < 0)
            {
                return (hi == RD_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
            }
            lo = get_escaped(io, timeout_ms);
            if (lo < 0)
            {
                return (lo == RD_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
            }
            crc = lrzsz__crc16_update(crc, fe);
            want = (uint16_t)(((uint16_t)(hi & 0xFF) << 8) | (uint16_t)(lo & 0xFF));
            *len = n;
            *frameend = fe;
            return (crc == want) ? LRZSZ_OK : LRZSZ_ERR;
        }

        if (n >= cap)
        {
            return LRZSZ_ERR;
        }
        buf[n++] = (uint8_t)c;
        crc = lrzsz__crc16_update(crc, (uint8_t)c);
    }
}

/* ============================================================================
 *  会话层辅助
 * ========================================================================== */
/* 单包上限: -k/-B 可调, 不超过共享缓冲 */
static uint32_t lrzsz__zmax_pkt(void)
{
    uint32_t cap = LRZSZ_BLKLEN(LRZSZ_ZM_PKT);

    if ((lrzsz__opt.buf_size != 0U) && (lrzsz__opt.buf_size < cap))
    {
        cap = lrzsz__opt.buf_size;
    }
    return (cap > LRZSZ_BLK_BUF_SIZE) ? (uint32_t)LRZSZ_BLK_BUF_SIZE : cap;
}

static void send_zrinit(const lrzsz_io_t *io, uint8_t flags, uint32_t buf_len)
{
    uint8_t b[4];

    b[0] = (uint8_t)(buf_len & 0xFFU);
    b[1] = (uint8_t)((buf_len >> 8) & 0xFFU);
    b[2] = 0U;
    b[3] = flags;
    send_hex_hdr(io, ZRINIT, b);
}

static uint8_t hdr_is_noise(int32_t t)
{
    return (uint8_t)((t == ZRQINIT) || (t == ZACK) || (t == ZNAK) ||
                     (t == ZCOMPL) || (t == ZCHALLENGE) ||
                     (t == ZSINIT) || (t == ZFREECNT));
}

static void handle_setup_frames(const lrzsz_io_t *io, int32_t t,
                                uint32_t timeout_ms, const uint8_t hdr[4])
{
    if (t == ZSINIT)
    {
        uint32_t n = 0U;
        uint8_t  fe = 0U;
        uint8_t  z[4] = { 1U, 0U, 0U, 0U };

        (void)recv_data(io, timeout_ms, s_data_buf, sizeof(s_data_buf), &n, &fe);
        send_hex_hdr(io, ZACK, z);
    }
    else if (t == ZFREECNT)
    {
        uint8_t z[4] = { 0U, 0U, 0U, 0U };

        send_hex_hdr(io, ZACK, z);
    }
    else if (t == ZCHALLENGE)
    {
        send_hex_hdr(io, ZACK, hdr);
    }
}

static void send_cancel(const lrzsz_io_t *io)
{
    static const uint8_t seq[10] = { CAN, CAN, CAN, CAN, CAN,
                                     CAN, CAN, CAN, CAN, CAN };

    lrzsz__put(io, seq, sizeof(seq));
}

/* 解析 ZFILE 数据包: "name\0size modtime mode serial filesleft ..." */
static void parse_zfile(const uint8_t *buf, uint32_t len, char *name,
                        uint32_t name_cap, uint32_t *size)
{
    uint32_t i;

    *size = 0U;
    name[0] = '\0';

    for (i = 0U; (i < len) && ((i + 1U) < name_cap); i++)
    {
        if (buf[i] == 0U)
        {
            break;
        }
        name[i] = (char)buf[i];
    }
    name[i] = '\0';

    if (i < len)
    {
        uint32_t v = 0U;

        i++;
        while ((i < len) && (buf[i] >= (uint8_t)'0') && (buf[i] <= (uint8_t)'9'))
        {
            v = (v * 10U) + (uint32_t)(buf[i] - (uint8_t)'0');
            i++;
        }
        *size = v;
    }
}

/* ============================================================================
 *  接收会话(MCU 作为 rz, 主机运行 sz)
 * ========================================================================== */
int32_t lrzsz__zmodem_receive(const lrzsz_io_t *io, const lrzsz_sink_t *sink,
                              lrzsz_stats_t *st)
{
    uint8_t  hdr[4];
    uint32_t start_tick;
    uint32_t expect;
    uint32_t fsize;
    uint32_t errors;
    uint32_t n;
    uint8_t  fe;
    int32_t  rc;
    const char *nm;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }

    /* ================= 1. 握手: 等 ZFILE ================= */
    lrzsz__set_state(LRZSZ_ST_HANDSHAKE);
    start_tick = io->tick(io->ctx);
    for (;;)
    {
        if ((io->tick(io->ctx) - start_tick) >= LRZSZ_ZM_WAIT_RINIT_MS)
        {
            send_cancel(io);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_TIMEOUT;
        }

        send_zrinit(io, LRZ_RX_FLAGS, LRZSZ_ZM_BUF_LEN);

        rc = recv_hdr(io, LRZSZ_TMO, hdr);
        if (rc == RD_GOTCAN)
        {
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_CANCELLED;
        }
        if (rc < 0)
        {
            continue;
        }
        if (rc == ZFILE)
        {
            break;
        }
        if (rc == ZFIN)
        {
            goto finish;
        }
        if (hdr_is_noise((int32_t)rc) != 0U)
        {
            handle_setup_frames(io, (int32_t)rc, LRZSZ_TMO, hdr);
        }
    }

    /* ================= 2. 文件循环 ================= */
    for (;;)
    {
        lrzsz__set_state(LRZSZ_ST_FILE_HDR);
        for (;;)
        {
            n = 0U;
            fe = 0U;
            rc = recv_data(io, LRZSZ_TMO, s_data_buf, sizeof(s_data_buf) - 1U, &n, &fe);
            if (rc == LRZSZ_CANCELLED)
            {
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (rc == LRZSZ_OK)
            {
                break;
            }

            {
                uint8_t z[4] = { 0U, 0U, 0U, 0U };

                send_hex_hdr(io, ZNAK, z);
            }
            rc = recv_hdr(io, LRZSZ_TMO, hdr);
            if (rc == RD_GOTCAN)
            {
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (rc < 0)
            {
                send_cancel(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_TIMEOUT;
            }
            if (rc == ZFIN)
            {
                goto finish;
            }
            if (rc != ZFILE)
            {
                if (hdr_is_noise((int32_t)rc) != 0U)
                {
                    handle_setup_frames(io, (int32_t)rc, LRZSZ_TMO, hdr);
                }
                continue;
            }
        }

        s_data_buf[n] = 0U;
        parse_zfile(s_data_buf, n, s_name_buf, sizeof(s_name_buf), &fsize);

        nm = lrzsz__basename(s_name_buf);
        if (nm[0] == '\0')
        {
            nm = "RECV.BIN";
        }

        if (sink->open(sink->ctx, nm, fsize) != 0)
        {
            uint8_t z[4] = { 0U, 0U, 0U, 0U };

            send_hex_hdr(io, ZSKIP, z);
            if (st != NULL)
            {
                st->files_failed++;
            }
        }
        else
        {
            uint8_t sub = 0U;
            uint8_t next_is_zfile = 0U;

            expect = 0U;
            errors = 0U;

            hdr_set_pos(hdr, 0U);
            send_hex_hdr(io, ZRPOS, hdr);

            /* ---- 2.2 数据阶段 ---- */
            for (;;)
            {
                if (sub != 0U)
                {
                    lrzsz__set_state(LRZSZ_ST_DATA);
                    n  = 0U;
                    fe = 0U;
                    rc = recv_data(io, LRZSZ_TMO, s_data_buf, sizeof(s_data_buf), &n, &fe);
                    if (rc == LRZSZ_CANCELLED)
                    {
                        (void)sink->close(sink->ctx, 0U);
                        if (st != NULL)
                        {
                            st->files_failed++;
                        }
                        lrzsz__set_state(LRZSZ_ST_ERROR);
                        return LRZSZ_CANCELLED;
                    }
                    if (rc != LRZSZ_OK)
                    {
                        if (++errors >= LRZSZ_MAXERR)
                        {
                            (void)sink->close(sink->ctx, 0U);
                            if (st != NULL)
                            {
                                st->files_failed++;
                            }
                            send_cancel(io);
                            lrzsz__set_state(LRZSZ_ST_ERROR);
                            return (rc == LRZSZ_TIMEOUT) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
                        }
                        hdr_set_pos(hdr, expect);
                        send_hex_hdr(io, ZRPOS, hdr);
                        if (st != NULL)
                        {
                            st->retries++;
                        }
                        sub = 0U;
                        continue;
                    }

                    if (n != 0U)
                    {
                        if (sink->write(sink->ctx, s_data_buf, n) != 0)
                        {
                            (void)sink->close(sink->ctx, 0U);
                            if (st != NULL)
                            {
                                st->files_failed++;
                            }
                            send_cancel(io);
                            lrzsz__set_state(LRZSZ_ST_ERROR);
                            return LRZSZ_IO_ERROR;
                        }
                        expect += n;
                        if (st != NULL)
                        {
                            st->bytes += n;
                        }
                        if (sink->progress != NULL)
                        {
                            sink->progress(sink->ctx, expect, fsize);
                        }
                    }
                    errors = 0U;

                    if (fe == ZCRCG)
                    {
                        sub = 1U;
                    }
                    else if (fe == ZCRCQ)
                    {
                        hdr_set_pos(hdr, expect);
                        lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
                        send_hex_hdr(io, ZACK, hdr);
                        sub = 1U;
                    }
                    else if (fe == ZCRCW)
                    {
                        hdr_set_pos(hdr, expect);
                        lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
                        send_hex_hdr(io, ZACK, hdr);
                        sub = 0U;
                    }
                    else
                    {
                        sub = 0U;
                    }
                    continue;
                }

                lrzsz__set_state(LRZSZ_ST_DATA);
                rc = recv_hdr(io, LRZSZ_TMO, hdr);
                if (rc == RD_GOTCAN)
                {
                    (void)sink->close(sink->ctx, 0U);
                    if (st != NULL)
                    {
                        st->files_failed++;
                    }
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_CANCELLED;
                }
                if (rc < 0)
                {
                    if (++errors >= LRZSZ_MAXERR)
                    {
                        (void)sink->close(sink->ctx, 0U);
                        if (st != NULL)
                        {
                            st->files_failed++;
                        }
                        send_cancel(io);
                        lrzsz__set_state(LRZSZ_ST_ERROR);
                        return LRZSZ_TIMEOUT;
                    }
                    hdr_set_pos(hdr, expect);
                    send_hex_hdr(io, ZRPOS, hdr);
                    if (st != NULL)
                    {
                        st->retries++;
                    }
                    continue;
                }

                if (rc == ZDATA)
                {
                    if (hdr_pos(hdr) != expect)
                    {
                        if (++errors >= LRZSZ_MAXERR)
                        {
                            (void)sink->close(sink->ctx, 0U);
                            if (st != NULL)
                            {
                                st->files_failed++;
                            }
                            send_cancel(io);
                            lrzsz__set_state(LRZSZ_ST_ERROR);
                            return LRZSZ_ERR;
                        }
                        hdr_set_pos(hdr, expect);
                        send_hex_hdr(io, ZRPOS, hdr);
                        if (st != NULL)
                        {
                            st->retries++;
                        }
                        continue;
                    }
                    sub = 1U;
                    continue;
                }

                if (rc == ZEOF)
                {
                    if (hdr_pos(hdr) != expect)
                    {
                        if (++errors >= LRZSZ_MAXERR)
                        {
                            (void)sink->close(sink->ctx, 0U);
                            if (st != NULL)
                            {
                                st->files_failed++;
                            }
                            send_cancel(io);
                            lrzsz__set_state(LRZSZ_ST_ERROR);
                            return LRZSZ_ERR;
                        }
                        hdr_set_pos(hdr, expect);
                        send_hex_hdr(io, ZRPOS, hdr);
                        if (st != NULL)
                        {
                            st->retries++;
                        }
                        continue;
                    }

                    lrzsz__set_state(LRZSZ_ST_EOF);
                    if (sink->close(sink->ctx, 1U) != 0)
                    {
                        if (st != NULL)
                        {
                            st->files_failed++;
                        }
                        hdr_set_pos(hdr, 0U);
                        send_hex_hdr(io, ZFERR, hdr);
                        lrzsz__set_state(LRZSZ_ST_ERROR);
                        return LRZSZ_IO_ERROR;
                    }
                    if (st != NULL)
                    {
                        st->files_ok++;
                    }
                    break;
                }

                if (rc == ZFIN)
                {
                    if ((sink->close(sink->ctx, (uint8_t)(fsize == 0U || expect == fsize))) != 0)
                    {
                        if (st != NULL)
                        {
                            st->files_failed++;
                        }
                    }
                    else if (st != NULL)
                    {
                        st->files_ok++;
                    }
                    goto finish;
                }

                if (rc == ZFILE)
                {
                    if (sink->close(sink->ctx, 1U) == 0)
                    {
                        if (st != NULL)
                        {
                            st->files_ok++;
                        }
                    }
                    else if (st != NULL)
                    {
                        st->files_failed++;
                    }
                    next_is_zfile = 1U;
                    break;
                }

                if (rc == ZABORT)
                {
                    (void)sink->close(sink->ctx, 0U);
                    if (st != NULL)
                    {
                        st->files_failed++;
                    }
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_CANCELLED;
                }

                if (hdr_is_noise((int32_t)rc) != 0U)
                {
                    handle_setup_frames(io, (int32_t)rc, LRZSZ_TMO, hdr);
                }
            }

            if (next_is_zfile != 0U)
            {
                continue;              /* 外层循环重新读数据帧里的下一个 ZFILE */
            }
        }

        /* ---- 2.3 等下一个文件: 周期性发 ZRINIT ---- */
        lrzsz__set_state(LRZSZ_ST_HANDSHAKE);
        start_tick = io->tick(io->ctx);
        for (;;)
        {
            if ((io->tick(io->ctx) - start_tick) >= LRZSZ_ZM_WAIT_RINIT_MS)
            {
                send_cancel(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_TIMEOUT;
            }

            send_zrinit(io, LRZ_RX_FLAGS, LRZSZ_ZM_BUF_LEN);

            rc = recv_hdr(io, LRZSZ_TMO, hdr);
            if (rc == ZFILE)
            {
                break;
            }
            if (rc == ZFIN)
            {
                goto finish;
            }
            if (rc == RD_GOTCAN)
            {
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (rc == ZEOF)
            {
                uint8_t z[4] = { 0U, 0U, 0U, 0U };

                send_hex_hdr(io, ZACK, z);
                continue;
            }
            if (hdr_is_noise((int32_t)rc) != 0U)
            {
                handle_setup_frames(io, (int32_t)rc, LRZSZ_TMO, hdr);
            }
        }
    }

finish:
    /* ================= 3. 会话收尾 ================= */
    lrzsz__set_state(LRZSZ_ST_FIN);
    for (uint8_t i = 0U; i < 3U; i++)
    {
        uint8_t z[4] = { 0U, 0U, 0U, 0U };
        uint8_t ch = 0U;

        send_hex_hdr(io, ZFIN, z);
        if (io->read(io->ctx, &ch, 1U, 1000U) == 1U)
        {
            if (ch == (uint8_t)'O')
            {
                (void)io->read(io->ctx, &ch, 1U, 50U);
                break;
            }
        }
    }

    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}

/* ============================================================================
 *  发送会话(MCU 作为 sz, 主机运行 rz)
 * ========================================================================== */
int32_t lrzsz__zmodem_send(const lrzsz_io_t *io, const lrzsz_source_t *src,
                           const char *name, lrzsz_stats_t *st)
{
    uint8_t  hdr[4];
    uint32_t start_tick;
    uint32_t fsize = 0U;
    uint32_t sent = 0U;
    uint32_t buflen = lrzsz__zmax_pkt();
    uint32_t nlen;
    uint32_t errors = 0U;
    uint32_t rq_sent = 0U;
    uint32_t rq_tick = 0U;
    uint8_t  got_rinit = 0U;
    int32_t  rc;

    if (st != NULL)
    {
        memset(st, 0, sizeof(*st));
    }

    if (src->open(src->ctx, name, &fsize) != 0)
    {
        lrzsz__set_state(LRZSZ_ST_ERROR);
        return LRZSZ_IO_ERROR;
    }

    /* ---- 1. 握手 ---- */
    lrzsz__set_state(LRZSZ_ST_HANDSHAKE);
    start_tick = io->tick(io->ctx);
    while (got_rinit == 0U)
    {
        uint32_t now = io->tick(io->ctx);

        if ((now - start_tick) >= LRZSZ_ZM_WAIT_RINIT_MS)
        {
            src->close(src->ctx);
            send_cancel(io);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_TIMEOUT;
        }

        if ((rq_sent < 4U) && ((rq_sent == 0U) || ((now - rq_tick) >= 2000U)))
        {
            hdr_set_pos(hdr, 0U);
            send_hex_hdr(io, ZRQINIT, hdr);
            rq_sent++;
            rq_tick = now;
        }

        rc = recv_hdr(io, 250U, hdr);
        if (rc == ZRINIT)
        {
            uint32_t rlen = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8);

            buflen = ((rlen >= 32U) && (rlen <= lrzsz__zmax_pkt())) ? rlen : lrzsz__zmax_pkt();
            got_rinit = 1U;
            break;
        }
        if (rc == ZCHALLENGE)
        {
            send_hex_hdr(io, ZACK, hdr);
            continue;
        }
        if (rc == RD_GOTCAN)
        {
            src->close(src->ctx);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_CANCELLED;
        }
    }

    /* ---- 2. ZFILE + 文件名包 ---- */
    lrzsz__set_state(LRZSZ_ST_FILE_HDR);
    {
        const char *nm = lrzsz__basename(name);
        uint32_t nl = (uint32_t)strlen(nm);
        uint32_t k = nl + 1U;

        if ((nl + 32U) >= sizeof(s_name_buf))
        {
            src->close(src->ctx);
            send_cancel(io);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_ERR;
        }
        memcpy(s_name_buf, nm, nl);
        s_name_buf[nl] = '\0';

        k += lrzsz__fmt_u32(&s_name_buf[k], fsize);
        s_name_buf[k++] = ' ';
        s_name_buf[k++] = '0';          /* modtime */
        s_name_buf[k++] = ' ';
        s_name_buf[k++] = '0';          /* mode */
        s_name_buf[k++] = ' ';
        s_name_buf[k++] = '0';          /* serial */
        s_name_buf[k++] = ' ';
        s_name_buf[k++] = '1';          /* filesleft */
        s_name_buf[k++] = ' ';
        k += lrzsz__fmt_u32(&s_name_buf[k], fsize);   /* bytesleft */
        s_name_buf[k++] = ' ';
        s_name_buf[k++] = '0';          /* type */
        nlen = k;
    }

    for (;;)
    {
        hdr[3] = 1U;            /* ZF0 = ZCBIN */
        hdr[2] = 0U;
        hdr[1] = 0U;
        hdr[0] = 0U;
        send_bin_hdr(io, ZFILE, hdr);

        send_data(io, (const uint8_t *)s_name_buf, nlen, ZCRCW);

        rc = recv_hdr(io, LRZSZ_TMO, hdr);
        if (rc == ZRPOS)
        {
            uint32_t pos = hdr_pos(hdr);

            if (pos == 0U)
            {
                sent = 0U;
            }
            else if ((src->seek != NULL) && (src->seek(src->ctx, pos) == 0))
            {
                sent = pos;
            }
            else
            {
                sent = 0U;
                if (src->seek != NULL)
                {
                    (void)src->seek(src->ctx, 0U);
                }
            }
            break;
        }
        if (rc == ZSKIP)
        {
            src->close(src->ctx);
            lrzsz__set_state(LRZSZ_ST_IDLE);
            return LRZSZ_OK;
        }
        if (rc == RD_GOTCAN)
        {
            src->close(src->ctx);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return LRZSZ_CANCELLED;
        }
        if (++errors >= LRZSZ_MAXERR)
        {
            src->close(src->ctx);
            send_cancel(io);
            lrzsz__set_state(LRZSZ_ST_ERROR);
            return (rc < 0) ? LRZSZ_TIMEOUT : LRZSZ_ERR;
        }
    }

    /* ---- 3/4. 数据阶段 + ZEOF 确认 ---- */
    for (;;)
    {
        uint32_t chunk_cnt = 0U;
        uint8_t  eof_sent = 0U;
        uint8_t  need_ack = 0U;

        lrzsz__set_state(LRZSZ_ST_DATA);
        hdr_set_pos(hdr, sent);
        send_bin_hdr(io, ZDATA, hdr);

        while (eof_sent == 0U)
        {
            uint32_t got = 0U;
            uint32_t want = buflen;

            if ((fsize != 0U) && ((sent + want) > fsize))
            {
                want = fsize - sent;
            }

            if (want != 0U)
            {
                if (src->read(src->ctx, s_data_buf, want, &got) != 0)
                {
                    src->close(src->ctx);
                    send_cancel(io);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_IO_ERROR;
                }
            }

            if ((want == 0U) || (got == 0U))
            {
                send_data(io, s_data_buf, 0U, ZCRCE);
                eof_sent = 1U;
                break;
            }

            sent += got;
            if (st != NULL)
            {
                st->bytes += got;
            }
            if (src->progress != NULL)
            {
                src->progress(src->ctx, sent, fsize);
            }

            if (((fsize != 0U) && (sent >= fsize)) ||
                ((fsize == 0U) && (got < want)))
            {
                send_data(io, s_data_buf, got, ZCRCE);
                eof_sent = 1U;
                break;
            }

            chunk_cnt++;
            if (chunk_cnt >= 4U)
            {
                chunk_cnt = 0U;
                send_data(io, s_data_buf, got, ZCRCW);
                need_ack = 1U;
                break;
            }
            send_data(io, s_data_buf, got, ZCRCG);
        }

        if (need_ack != 0U)
        {
            lrzsz__set_state(LRZSZ_ST_WAIT_ACK);
            for (;;)
            {
                rc = recv_hdr(io, LRZSZ_TMO, hdr);
                if (rc == ZACK)
                {
                    break;
                }
                if (rc == ZRPOS)
                {
                    uint32_t pos = hdr_pos(hdr);

                    if (st != NULL)
                    {
                        st->retries++;
                    }
                    if ((src->seek != NULL) && (src->seek(src->ctx, pos) == 0))
                    {
                        sent = pos;
                        break;
                    }
                    src->close(src->ctx);
                    send_cancel(io);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_IO_ERROR;
                }
                if (rc == RD_GOTCAN)
                {
                    src->close(src->ctx);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_CANCELLED;
                }
                if ((rc == ZRINIT) || (rc == ZFIN) || (rc == ZABORT) || (rc == ZSKIP))
                {
                    src->close(src->ctx);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_ERR;
                }
                if (rc < 0)
                {
                    if (++errors >= LRZSZ_MAXERR)
                    {
                        src->close(src->ctx);
                        send_cancel(io);
                        lrzsz__set_state(LRZSZ_ST_ERROR);
                        return LRZSZ_TIMEOUT;
                    }
                    send_data(io, s_data_buf, 0U, ZCRCW);
                }
            }
            continue;
        }

        /* 文件已发完: ZEOF 请求对端确认 */
        lrzsz__set_state(LRZSZ_ST_EOF);
        hdr_set_pos(hdr, sent);
        send_bin_hdr(io, ZEOF, hdr);

        for (;;)
        {
            rc = recv_hdr(io, LRZSZ_TMO, hdr);
            if (rc == ZRINIT)
            {
                src->close(src->ctx);
                if (st != NULL)
                {
                    st->files_ok++;
                }
                goto bibi;
            }
            if (rc == ZACK)
            {
                continue;
            }
            if (rc == ZRPOS)
            {
                uint32_t pos = hdr_pos(hdr);

                if (st != NULL)
                {
                    st->retries++;
                }
                if ((src->seek != NULL) && (src->seek(src->ctx, pos) == 0))
                {
                    sent = pos;
                    break;
                }
                src->close(src->ctx);
                send_cancel(io);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_IO_ERROR;
            }
            if (rc == RD_GOTCAN)
            {
                src->close(src->ctx);
                lrzsz__set_state(LRZSZ_ST_ERROR);
                return LRZSZ_CANCELLED;
            }
            if (rc < 0)
            {
                if (++errors >= LRZSZ_MAXERR)
                {
                    src->close(src->ctx);
                    send_cancel(io);
                    lrzsz__set_state(LRZSZ_ST_ERROR);
                    return LRZSZ_TIMEOUT;
                }
                send_bin_hdr(io, ZEOF, hdr);
                continue;
            }
        }
    }

bibi:
    /* ---- 5. ZFIN 收尾 ---- */
    lrzsz__set_state(LRZSZ_ST_FIN);
    for (uint8_t i = 0U; i < 3U; i++)
    {
        uint8_t z[4] = { 0U, 0U, 0U, 0U };

        send_hex_hdr(io, ZFIN, z);
        rc = recv_hdr(io, 1000U, hdr);
        if ((rc == ZFIN) || (rc == RD_GOTCAN))
        {
            break;
        }
    }

    lrzsz__putc(io, (uint8_t)'O');
    lrzsz__putc(io, (uint8_t)'O');

    lrzsz__set_state(LRZSZ_ST_IDLE);
    return LRZSZ_OK;
}

#endif /* LRZSZ_ENABLE_ZMODEM */
