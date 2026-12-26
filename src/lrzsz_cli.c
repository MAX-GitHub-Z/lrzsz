/* ============================================================================
 *  lrzsz_cli.c —— rz/sz 命令层(与具体 shell 无关)
 *
 *  平台差异全部经移植表(lrzsz_port.h), 本文件不 include 任何工程头。
 *
 *  用法:
 *    rz|rb|rx [options] [dir]
 *    sz|sb|sx [options] <file>...
 *    -h / --help, --version
 * ========================================================================== */
#include "lrzsz.h"
#include "lrzsz_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LRZSZ_PATH_MAX
#define LRZSZ_PATH_MAX   128
#endif

/* shell 命令名表: 按协议裁剪 */
const char *const lrzsz_cmd_names[] =
{
#if LRZSZ_ENABLE_ZMODEM
    "rz", "sz",
#endif
#if LRZSZ_ENABLE_YMODEM
    "rb", "sb",
#endif
#if LRZSZ_ENABLE_XMODEM
    "rx", "sx",
#endif
    NULL
};

#define VER_STR "lrzsz 0.12.21rc (port)"

/* ---------------- 选项表 ---------------- */
typedef struct
{
    const char *lname;   /* 长选项(不带 --), NULL = 仅短选项 */
    char        sname;   /* 短选项, 0 = 仅长选项 */
    uint8_t     has_arg; /* 1 = 需要参数 */
    uint32_t    bit;     /* 置位标志 */
} opt_def_t;

static const opt_def_t k_opts[] =
{
    { "append",        '+', 0, LRZSZ_OPT_APPEND       },
    { "binary",        'b', 0, LRZSZ_OPT_BINARY       },
    { "ascii",         'a', 0, LRZSZ_OPT_ASCII        },
    { "with-crc",      'c', 0, LRZSZ_OPT_USE_CRC      },
    { "escape",        'e', 0, LRZSZ_OPT_ESCAPE       },
    { "rename",        'E', 0, LRZSZ_OPT_RENAME       },
    { "crc-check",     'H', 0, LRZSZ_OPT_CRC_CHECK    },
    { "junk-path",     'j', 0, LRZSZ_OPT_JUNK_PATH    },
    { "newer",         'n', 0, LRZSZ_OPT_NEWER        },
    { "newer-or-longer", 'N', 0, LRZSZ_OPT_NEWER_LONGER },
    { "overwrite",     'y', 0, LRZSZ_OPT_OVERWRITE    },
    { "protect",       'p', 0, LRZSZ_OPT_PROTECT      },
    { "quiet",         'q', 0, LRZSZ_OPT_QUIET        },
    { "resume",        'r', 0, 0U },               /* 协议层不用已有偏移: 解析后忽略 */
    { "unrestrict",    'U', 0, LRZSZ_OPT_UNRESTRICT   },
    { "restricted",    'R', 0, 0U },
    { "unlink",        'u', 0, LRZSZ_OPT_UNLINK       },
    { "null",          'D', 0, LRZSZ_OPT_NULL_DEV     },
    { "disable-timeout", 'O', 0, LRZSZ_OPT_NO_TIMEOUT },
    { "disable-timeouts", 'O', 0, LRZSZ_OPT_NO_TIMEOUT },
    { "verbose",       'v', 0, LRZSZ_OPT_VERBOSE      },
    { "full-path",     'f', 0, LRZSZ_OPT_FULL_PATH    },
    { "turbo",         'T', 0, LRZSZ_OPT_TURBO        },
    { "zmodem",        'Z', 0, 0U },
    { "ymodem",        0,   0, 0U },
    { "xmodem",        'X', 0, 0U },
    { "overwrite-or-skip", 'Y', 0, LRZSZ_OPT_PROTECT  },
    { "1024",          'k', 0, 0U },
    { "1k",            'k', 0, 0U },
    { "try-8k",        '8', 0, 0U },
    { "start-8k",      '9', 0, 0U },
    { "try-4k",        '4', 0, 0U },
    { "start-4k",      '5', 0, 0U },
    { "twostop",       '2', 0, 0U },
    { "dot-to-slash",  'd', 0, 0U },
    { "16-bit-crc",    'o', 0, 0U },
    { "timesync",      'S', 0, 0U },
    { NULL, 0, 0, 0U }
};

static const char *k_needs_arg = "BmMstCLlw";

static uint8_t needs_arg(char c)
{
    return (uint8_t)((c != 0) && (strchr(k_needs_arg, c) != NULL));
}

/* 选项是否适用于本命令: 几项对方向/协议敏感, 别的场合忽略 */
static void opt_filter(const char *cmd, lrzsz_opts_t *o)
{
    uint8_t recv = (uint8_t)(cmd[0] == 'r');

    if (!recv)
    {
        o->flags &= ~(LRZSZ_OPT_PROTECT | LRZSZ_OPT_RENAME | LRZSZ_OPT_NULL_DEV |
                      LRZSZ_OPT_JUNK_PATH | LRZSZ_OPT_NEWER | LRZSZ_OPT_NEWER_LONGER);
    }
    if (cmd[1] != 'z')
    {
        o->flags &= ~LRZSZ_OPT_ESCAPE;
    }
    if (cmd[1] != 'x')
    {
        o->flags &= ~LRZSZ_OPT_USE_CRC;
    }
}

/* 长选项: 返回 1=识别并处理, 0=未知 */
static uint8_t apply_long(const char *name, const char *val, lrzsz_opts_t *o)
{
    uint32_t i;

    /* 带值的选项: 与短选项走同一套处理 */
    if (strcmp(name, "bufsize") == 0)
    {
        if ((val != NULL) && (strcmp(val, "auto") != 0))
        {
            o->buf_size = (uint32_t)atoi(val);
        }
        return 1U;
    }
    if (strcmp(name, "timeout") == 0)
    {
        if (val != NULL)
        {
            o->timeout_ms = (uint32_t)atoi(val) * 100U;
        }
        return 1U;
    }
    if (strcmp(name, "stop-at") == 0)
    {
        if ((val != NULL) && (val[0] == '+'))
        {
            o->stop_at_s = (uint32_t)atoi(&val[1]);
        }
        return 1U;
    }
    if (strcmp(name, "min-bps") == 0)
    {
        if (val != NULL)
        {
            o->min_bps = (uint32_t)atoi(val);
        }
        return 1U;
    }
    if (strcmp(name, "errors") == 0)
    {
        if (val != NULL)
        {
            o->max_errors = (uint32_t)atoi(val);
        }
        return 1U;
    }
    /* 接受但本组件不处理的带值选项 */
    if ((strcmp(name, "min-bps-time") == 0) || (strcmp(name, "packetlen") == 0) ||
        (strcmp(name, "framelen") == 0) || (strcmp(name, "windowsize") == 0) ||
        (strcmp(name, "cmdtries") == 0) || (strcmp(name, "command") == 0) ||
        (strcmp(name, "immediate-command") == 0) || (strcmp(name, "delay-startup") == 0))
    {
        return 1U;
    }

    for (i = 0U; k_opts[i].lname != NULL; i++)
    {
        if (strcmp(name, k_opts[i].lname) == 0)
        {
            o->flags |= k_opts[i].bit;
            return 1U;
        }
    }
    return 0U;
}

/* 短选项: 返回 1=识别并处理(参数已消费), 0=未知 */
static uint8_t apply_short(char c, const char *val, lrzsz_opts_t *o)
{
    switch (c)
    {
        case '+': o->flags |= LRZSZ_OPT_APPEND;      break;
        case 'b': o->flags |= LRZSZ_OPT_BINARY;      break;
        case 'a': o->flags |= LRZSZ_OPT_ASCII;       break;
        case 'c': o->flags |= LRZSZ_OPT_USE_CRC;     break;
        case 'e': o->flags |= LRZSZ_OPT_ESCAPE;      break;
        case 'E': o->flags |= LRZSZ_OPT_RENAME;      break;
        case 'H': o->flags |= LRZSZ_OPT_CRC_CHECK;   break;
        case 'j': o->flags |= LRZSZ_OPT_JUNK_PATH;   break;
        case 'n': o->flags |= LRZSZ_OPT_NEWER;       break;
        case 'N': o->flags |= LRZSZ_OPT_NEWER_LONGER;break;
        case 'p': o->flags |= LRZSZ_OPT_PROTECT;     break;
        case 'q': o->flags |= LRZSZ_OPT_QUIET;       break;
        case 'r': break;                        /* 续传: 见 lrzsz_port.h 的说明, 忽略 */
        case 'u': o->flags |= LRZSZ_OPT_UNLINK;      break;
        case 'U': o->flags |= LRZSZ_OPT_UNRESTRICT;  break;
        case 'R': break;                        /* 限制模式: 板端无路径穿越面, 忽略 */
        case 'D': o->flags |= LRZSZ_OPT_NULL_DEV;    break;
        case 'O': o->flags |= LRZSZ_OPT_NO_TIMEOUT;  break;
        case 'v': o->flags |= LRZSZ_OPT_VERBOSE;     break;
        case 'f': o->flags |= LRZSZ_OPT_FULL_PATH;   break;
        case 'T': o->flags |= LRZSZ_OPT_TURBO;       break;
        case 'y': case 'Y': o->flags |= LRZSZ_OPT_OVERWRITE; break;
        case 'k': case '8': case '9': o->blk_len = 1024U; break;
        case '4': case '5': o->blk_len = 128U; break;
        case 't': if (val) o->timeout_ms = (uint32_t)atoi(val) * 100U; break;
        case 'B':
            if (val && (strcmp(val, "auto") != 0))
            {
                o->buf_size = (uint32_t)atoi(val);
            }
            break;
        case 'm': if (val) o->min_bps = (uint32_t)atoi(val); break;
        case 'M': break;                       /* 只与 -m 配合, 本实现忽略 */
        case 's':
            if (val && (val[0] == '+'))
            {
                o->stop_at_s = (uint32_t)atoi(&val[1]);
            }
            break;
        case 'L': case 'l': case 'w':          /* 包长/帧长/窗口: 由 -k 与对端协商决定 */
            break;
        case 'C': case 'i': case 'S': case 'd': case 'o':
        case '2': case 'Z': case 'X':
            break;                              /* 解析但不影响板端行为 */
        default:
            return 0U;
    }
    return 1U;
}

static void usage(const char *cmd, uint8_t recv)
{
    char b[128];

    (void)snprintf(b, sizeof(b), "Usage: %s [options] %s", cmd,
                   recv ? "[dir]" : "<file>...");
    lrzsz_cli_puts(b);
    lrzsz_cli_puts("  -a binary/ascii: -b binary, -a ascii, -y overwrite, -p protect, -E rename");
#if LRZSZ_ENABLE_DEBUG
    lrzsz_cli_puts("  -q quiet, -v verbose, -e escape(Z), -c CRC(X), -j junk-path");
#else
    lrzsz_cli_puts("  -q quiet, -e escape(Z), -c CRC(X), -j junk-path");
#endif
    lrzsz_cli_puts("  -k/--1k 1024-byte blocks, -t N timeout(0.1s), -O no timeout");
    lrzsz_cli_puts("  -B N bufsize, -m N min-bps, -s +N stop after N seconds, -u unlink source");
    lrzsz_cli_puts("  -h/--help, --version");
}

int32_t lrzsz_cmd(uint8_t argc, char **argv)
{
    const char *cmd;
    lrzsz_opts_t opt;
    const char *files[8];
    uint8_t nfiles = 0U;
    uint8_t recv;
    uint8_t i;
    lrzsz_proto_t proto;
    int32_t rc;

    memset(&opt, 0, sizeof(opt));
    if ((argc == 0U) || (argv == NULL) || (argv[0] == NULL))
    {
        lrzsz_cli_puts("rz|rb|rx / sz|sb|sx -- see -h");
        return LRZSZ_INVALID_ARG;
    }
    cmd  = argv[0];
    recv = (uint8_t)(cmd[0] == 'r');

    /* 命令名: 后缀 z/b/x 决定协议 */
    if ((strcmp(cmd, "rz") == 0) || (strcmp(cmd, "sz") == 0))
    {
        proto = LRZSZ_PROTO_ZMODEM;
    }
    else if ((strcmp(cmd, "rb") == 0) || (strcmp(cmd, "sb") == 0))
    {
        proto = LRZSZ_PROTO_YMODEM;
    }
    else if ((strcmp(cmd, "rx") == 0) || (strcmp(cmd, "sx") == 0))
    {
        proto = LRZSZ_PROTO_XMODEM;
    }
    else
    {
        lrzsz_cli_puts("lrzsz: unknown command");
        return LRZSZ_INVALID_ARG;
    }

    /* ---- 参数解析 ---- */
    for (i = 1U; i < argc; i++)
    {
        const char *a = argv[i];

        if ((a == NULL) || (a[0] == '\0'))
        {
            continue;
        }
        if ((strcmp(a, "-h") == 0) || (strcmp(a, "--help") == 0))
        {
            usage(cmd, recv);
            return LRZSZ_OK;
        }
        if (strcmp(a, "--version") == 0)
        {
            lrzsz_cli_puts(VER_STR);
            return LRZSZ_OK;
        }
        if ((a[0] == '-') && (a[1] == '-'))
        {
            const char *name = &a[2];
            char buf[24];
            const char *eq = strchr(name, '=');
            uint32_t n = (eq != NULL) ? (uint32_t)(eq - name) : (uint32_t)strlen(name);

            if (n >= sizeof(buf))
            {
                n = sizeof(buf) - 1U;
            }
            memcpy(buf, name, n);
            buf[n] = '\0';
            if (apply_long(buf, (eq != NULL) ? eq + 1 : NULL, &opt) == 0U)
            {
                char line[96];

                (void)snprintf(line, sizeof(line), "%s: unknown option '%s'", cmd, a);
                lrzsz_cli_puts(line);
                usage(cmd, recv);
                return LRZSZ_INVALID_ARG;
            }
            continue;
        }
        if ((a[0] == '-') && (a[1] != '\0'))
        {
            /* 组合短选项: -qyy / -t 30 / -t30 */
            const char *p = &a[1];

            while (*p != '\0')
            {
                char c = *p++;
                const char *val = NULL;

                if (needs_arg(c) != 0U)
                {
                    if (*p != '\0')
                    {
                        val = p;
                        p += strlen(p);
                    }
                    else if ((i + 1U) < argc)
                    {
                        val = argv[++i];
                    }
                    else
                    {
                        char line[96];

                        (void)snprintf(line, sizeof(line), "%s: option '-%c' needs a value", cmd, c);
                        lrzsz_cli_puts(line);
                        return LRZSZ_INVALID_ARG;
                    }
                }
                if (apply_short(c, val, &opt) == 0U)
                {
                    char line[96];

                    (void)snprintf(line, sizeof(line), "%s: unknown option '-%c'", cmd, c);
                    lrzsz_cli_puts(line);
                    usage(cmd, recv);
                    return LRZSZ_INVALID_ARG;
                }
            }
            continue;
        }
        if (nfiles >= (uint8_t)(sizeof(files) / sizeof(files[0])))
        {
            lrzsz_cli_puts("lrzsz: too many files");
            return LRZSZ_INVALID_ARG;
        }
        files[nfiles++] = a;
    }

    opt_filter(cmd, &opt);

    /* ---- 协议是否编入 ---- */
    if (((proto == LRZSZ_PROTO_ZMODEM) && (LRZSZ_ENABLE_ZMODEM == 0)) ||
        ((proto == LRZSZ_PROTO_YMODEM) && (LRZSZ_ENABLE_YMODEM == 0)) ||
        ((proto == LRZSZ_PROTO_XMODEM) && (LRZSZ_ENABLE_XMODEM == 0)))
    {
        lrzsz_cli_puts("lrzsz: protocol not built (see lrzsz_conf.h)");
        return LRZSZ_INVALID_ARG;
    }

    if (recv != 0U)
    {
        if (nfiles > 1U)
        {
            lrzsz_cli_puts("lrzsz: receive takes at most one directory");
            return LRZSZ_INVALID_ARG;
        }
        lrzsz_cli_printf("%s: waiting for sender (host: sz/sb/sx <file>)", cmd);
        rc = lrzsz_cli_rx(proto, &opt, (nfiles != 0U) ? files[0] : NULL);
    }
    else
    {
        if (nfiles == 0U)
        {
            lrzsz_cli_puts("lrzsz: missing file name");
            usage(cmd, recv);
            return LRZSZ_INVALID_ARG;
        }
        lrzsz_cli_printf("%s: waiting for receiver (host: rz/rb/rx)", cmd);
        rc = lrzsz_cli_tx(proto, &opt, files, nfiles);
    }
    if (rc == LRZSZ_OK)
    {
        lrzsz_cli_printf("%s: finished (ok)", cmd);
    }
    else
    {
        lrzsz_cli_printf("%s: failed (%s)", cmd, lrzsz_strerror(rc));
    }
    return rc;
}


/* ---------------- 弱符号输出: shell 侧可接管 ---------------- */
#if defined(__CC_ARM) || defined(__ARMCC_VERSION) || defined(__GNUC__)
#define LRZSZ_WEAK  __attribute__((weak))
#else
#define LRZSZ_WEAK
#endif

static void emit(const char *text)
{
    const lrzsz_port_t *p = lrzsz__port();

    if ((p != NULL) && (p->puts != NULL))
    {
        p->puts(p->ctx, text);
    }
}

LRZSZ_WEAK void lrzsz_cli_puts(const char *line)
{
    /* 行尾在这里统一补 \r\n; 移植表的 puts 只负责把字符串送到线上 */
    char buf[160];

    (void)snprintf(buf, sizeof(buf), "%s\r\n", line);
    emit(buf);
}

LRZSZ_WEAK void lrzsz_cli_printf(const char *fmt, ...)
{
    va_list ap;
    char buf[160];
    size_t n;

    va_start(ap, fmt);
    (void)vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    n = strlen(buf);
    if ((n + 2U) < sizeof(buf))
    {
        buf[n]     = '\r';
        buf[n + 1] = '\n';
        buf[n + 2] = '\0';
    }
    emit(buf);
}

/* ---------------- 会话上下文 ---------------- */
typedef struct
{
    void     *fh;
    char      path[LRZSZ_PATH_MAX];
    const char *dir;
    uint32_t  written;
    uint8_t   discard;      /* -D: 收完删除 */
} rx_ctx_t;

/* 移植表没有 unlink, 失败清理走 file_close 契约(ok=0 由实现方删残缺文件) */

typedef struct
{
    void    *fh;
    char     path[LRZSZ_PATH_MAX];
    uint8_t  unlink;        /* -u: 发完删除 */
} tx_ctx_t;

static rx_ctx_t s_rx;
static tx_ctx_t s_tx;

/* 会话层的传输回调: 全部转发给移植表(组件不感知通道是谁) */
static uint32_t io_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t tmo)
{
    const lrzsz_port_t *p = lrzsz__port();

    (void)ctx;
    return p->io_read(p->ctx, buf, len, tmo);
}

static void io_write(void *ctx, const uint8_t *buf, uint32_t len)
{
    const lrzsz_port_t *p = lrzsz__port();

    (void)ctx;
    p->io_write(p->ctx, buf, len);
}

static uint32_t io_tick(void *ctx)
{
    const lrzsz_port_t *p = lrzsz__port();

    (void)ctx;
    return p->tick(p->ctx);
}

/* 命令回显后的残留字节由 shell 侧在进入命令前清; 这里不再重复 */

static void io_make(lrzsz_io_t *io)
{
    io->ctx   = NULL;
    io->read  = io_read;
    io->write = io_write;
    io->tick  = io_tick;
}

static int32_t join(char *dst, uint32_t cap, const char *dir, const char *name)
{
    uint32_t dl = (dir != NULL) ? (uint32_t)strlen(dir) : 0U;
    uint32_t nl = (uint32_t)strlen(name);

    if ((dl + nl + 2U) > cap)
    {
        return -1;
    }
    if (dl != 0U)
    {
        memcpy(dst, dir, dl);
        if ((dir[dl - 1U] != '/') && (dir[dl - 1U] != '\\'))
        {
            dst[dl++] = '/';
        }
    }
    memcpy(&dst[dl], name, nl + 1U);
    return 0;
}

/* ---------------- 接收回调 ---------------- */
static int32_t cb_rx_open(void *ctx, const char *name, uint32_t size)
{
    rx_ctx_t *c = (rx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();
    uint8_t mode = LRZSZ_FILE_WRITE;
    uint32_t pos = 0U;

    (void)size;
    if (LRZSZ_OPT(LRZSZ_OPT_JUNK_PATH))
    {
        name = lrzsz__basename(name);
    }
    if (join(c->path, sizeof(c->path), c->dir, name) != 0)
    {
        lrzsz_cli_printf("lrzsz: path too long (%s/%s)", (c->dir != NULL) ? c->dir : "", name);
        return -1;
    }
    if (LRZSZ_OPT(LRZSZ_OPT_APPEND))
    {
        mode = (uint8_t)(LRZSZ_FILE_WRITE | LRZSZ_FILE_APPEND);
    }
    if (LRZSZ_OPT(LRZSZ_OPT_PROTECT) || LRZSZ_OPT(LRZSZ_OPT_RENAME))
    {
        /* -p: 已存在就换名保存(-E 同义); 10 个备用名全被占则放弃 */
        uint8_t i;
        int32_t ok = -1;

        for (i = 0U; (i < 10U) && (ok != 0); i++)
        {
            char alt[LRZSZ_PATH_MAX];

            if (i == 0U)
            {
                (void)snprintf(alt, sizeof(alt), "%s", name);
            }
            else
            {
                (void)snprintf(alt, sizeof(alt), "%s.%u", name, (unsigned)i);
            }
            if (join(c->path, sizeof(c->path), c->dir, alt) == 0)
            {
                ok = p->file_open(p->ctx, c->path,
                                  (uint8_t)(LRZSZ_FILE_WRITE | LRZSZ_FILE_EXCL),
                                  &c->fh, &pos);
            }
        }
        if (ok != 0)
        {
            lrzsz_cli_printf("lrzsz: %s exists, skip", name);
            return -1;
        }
    }
    else
    {
        /* -n/-N 需要文件时间与长度, 移植表没有统一的 stat, 按覆盖处理 */
        if (p->file_open(p->ctx, c->path, mode, &c->fh, &pos) != 0)
        {
            lrzsz_cli_printf("lrzsz: cannot create %s", c->path);
            return -1;
        }
    }
    c->written = pos;
    c->discard = (LRZSZ_OPT(LRZSZ_OPT_NULL_DEV)) ? 1U : 0U;
    lrzsz_cli_printf("lrzsz: receiving %s (%lu bytes%s)", c->path,
                     (unsigned long)size, (pos != 0U) ? ", append" : "");
    return 0;
}

static int32_t cb_rx_write(void *ctx, const uint8_t *data, uint32_t len)
{
    rx_ctx_t *c = (rx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();

    if (p->file_write(p->ctx, c->fh, data, len) != 0)
    {
        return -1;
    }
    c->written += len;
    return 0;
}

static int32_t cb_rx_close(void *ctx, uint8_t ok)
{
    rx_ctx_t *c = (rx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();

    p->file_close(p->ctx, c->fh, ok);
    c->fh = NULL;
    if (ok != 0U)
    {
        if ((c->discard != 0U) && (p->file_remove != NULL))
        {
            (void)p->file_remove(p->ctx, c->path);   /* -D: 收完即删 */
        }
        lrzsz_cli_printf("lrzsz: done %lu bytes", (unsigned long)c->written);
        return 0;
    }
    lrzsz_cli_printf("lrzsz: transfer failed");
    return -1;
}

#if LRZSZ_ENABLE_DEBUG
static void cb_rx_progress(void *ctx, uint32_t got, uint32_t total)
{
    (void)ctx;
    if (!LRZSZ_OPT(LRZSZ_OPT_QUIET) && LRZSZ_OPT(LRZSZ_OPT_VERBOSE))
    {
        lrzsz_cli_printf("lrzsz: %lu/%lu", (unsigned long)got, (unsigned long)total);
    }
}
#endif

/* ---------------- 发送回调 ---------------- */
static int32_t cb_tx_open(void *ctx, const char *name, uint32_t *size)
{
    tx_ctx_t *c = (tx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();
    uint32_t pos = 0U;

    c->unlink = (LRZSZ_OPT(LRZSZ_OPT_UNLINK)) ? 1U : 0U;
    (void)snprintf(c->path, sizeof(c->path), "%s", name);
    if (p->file_open(p->ctx, name, LRZSZ_FILE_READ, &c->fh, &pos) != 0)
    {
        lrzsz_cli_printf("lrzsz: cannot open %s", name);
        return -1;
    }
    *size = pos;    /* READ 模式下 file_open 用 *pos 回传文件长度 */
    lrzsz_cli_printf("lrzsz: sending %s", name);
    return 0;
}

static int32_t cb_tx_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t *got)
{
    tx_ctx_t *c = (tx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();

    return p->file_read(p->ctx, c->fh, buf, len, got);
}

static int32_t cb_tx_seek(void *ctx, uint32_t pos)
{
    tx_ctx_t *c = (tx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();

    if (p->file_seek == NULL)
    {
        return -1;
    }
    return p->file_seek(p->ctx, c->fh, pos);
}

static void cb_tx_close(void *ctx)
{
    tx_ctx_t *c = (tx_ctx_t *)ctx;
    const lrzsz_port_t *p = lrzsz__port();

    p->file_close(p->ctx, c->fh, 1U);
    c->fh = NULL;
    if ((c->unlink != 0U) && (p->file_remove != NULL))
    {
        (void)p->file_remove(p->ctx, c->path);   /* -u: 发完删源文件 */
    }
}

/* ============================================================================
 *  对外会话接口
 * ========================================================================== */
int32_t lrzsz_cli_rx(lrzsz_proto_t proto, const lrzsz_opts_t *opt, const char *dir)
{
    lrzsz_io_t io;
    lrzsz_sink_t sink;
    lrzsz_stats_t st;

    memset(&s_rx, 0, sizeof(s_rx));
    memset(&st, 0, sizeof(st));
    s_rx.dir = (dir != NULL) ? dir : "";
    io_make(&io);
    sink.ctx      = &s_rx;
    sink.open     = cb_rx_open;
    sink.write    = cb_rx_write;
    sink.close    = cb_rx_close;
#if LRZSZ_ENABLE_DEBUG
    sink.progress = cb_rx_progress;
#else
    sink.progress = NULL;
#endif

    {
        int32_t rc = lrzsz_receive(&io, &sink, proto, &st, opt);

        if (!LRZSZ_OPT(LRZSZ_OPT_QUIET))
        {
            lrzsz_cli_printf("lrzsz: files ok=%lu failed=%lu bytes=%lu retries=%lu",
                             (unsigned long)st.files_ok, (unsigned long)st.files_failed,
                             (unsigned long)st.bytes, (unsigned long)st.retries);
        }
        return rc;
    }
}

int32_t lrzsz_cli_tx(lrzsz_proto_t proto, const lrzsz_opts_t *opt,
                     const char *const *files, uint8_t nfiles)
{
    lrzsz_io_t     io;
    lrzsz_source_t src;
    lrzsz_stats_t  st;
    uint8_t        i;
    int32_t        rc = LRZSZ_OK;

    memset(&st, 0, sizeof(st));
    io_make(&io);
    src.ctx      = &s_tx;
    src.open     = cb_tx_open;
    src.read     = cb_tx_read;
    src.seek     = cb_tx_seek;
    src.close    = cb_tx_close;
    src.progress = NULL;

    for (i = 0U; i < nfiles; i++)
    {
        rc = lrzsz_send(&io, &src, files[i], proto, &st, opt);
        if (rc != LRZSZ_OK)
        {
            break;
        }
    }
    if (!LRZSZ_OPT(LRZSZ_OPT_QUIET))
    {
        lrzsz_cli_printf("lrzsz: files ok=%lu failed=%lu bytes=%lu retries=%lu",
                         (unsigned long)st.files_ok, (unsigned long)st.files_failed,
                         (unsigned long)st.bytes, (unsigned long)st.retries);
    }
    return rc;
}
