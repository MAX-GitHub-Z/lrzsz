/* ============================================================================
 *  pc_port.c —— PC 例程的移植层：TCP 通道 + 标准 C 库文件
 *
 *  这一份是"能跑通"的参考移植，不是组件本体：
 *    · 通道用阻塞套接字 + select 等超时，任何 BSD socket 平台都类似；
 *    · 文件用 fopen/fread/fwrite，换成 FatFs/LittleFS 时照着改 4 个函数即可。
 *
 *  组件契约见 port/lrzsz_port.h。
 * ========================================================================== */
#if defined(_MSC_VER)
#define _CRT_SECURE_NO_WARNINGS   /* 例程用 fopen，避免 MSVC 弃用告警 */
#endif

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close   closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close   close
#endif

#include "lrzsz_port.h"
#include "pc_port.h"

static sock_t g_sock = SOCK_INVALID;

/* ============================================================================
 *  通道
 * ========================================================================== */

static uint32_t io_read(void *ctx, uint8_t *buf, uint32_t len, uint32_t timeout_ms)
{
    fd_set         rfds;
    struct timeval tv;
    int            n;

    (void)ctx;
    if (g_sock == SOCK_INVALID)
    {
        return 0U;
    }
    FD_ZERO(&rfds);
    FD_SET(g_sock, &rfds);
    tv.tv_sec  = (long)(timeout_ms / 1000U);
    tv.tv_usec = (long)((timeout_ms % 1000U) * 1000U);
    n = select((int)(g_sock + 1), &rfds, NULL, NULL, &tv);
    if (n <= 0)
    {
        return 0U;                     /* 超时或无事件 */
    }
#if defined(_WIN32)
    n = recv(g_sock, (char *)buf, (int)len, 0);
#else
    n = (int)recv(g_sock, buf, len, 0);
#endif
    if (n <= 0)
    {
        return 0U;                     /* 对端关闭按"暂无数据"处理 */
    }
    return (uint32_t)n;
}

static void io_write(void *ctx, const uint8_t *buf, uint32_t len)
{
    uint32_t sent = 0U;

    (void)ctx;
    while ((sent < len) && (g_sock != SOCK_INVALID))
    {
#if defined(_WIN32)
        int n = send(g_sock, (const char *)buf + sent, (int)(len - sent), 0);
#else
        int n = (int)send(g_sock, buf + sent, len - sent, 0);
#endif
        if (n <= 0)
        {
            return;
        }
        sent += (uint32_t)n;
    }
}

static uint32_t tick(void *ctx)
{
    (void)ctx;
#if defined(_WIN32)
    return (uint32_t)GetTickCount64();
#else
    {
        struct timespec ts;

        (void)clock_gettime(CLOCK_MONOTONIC, &ts);
        return (uint32_t)((uint64_t)ts.tv_sec * 1000U + (uint64_t)(ts.tv_nsec / 1000000));
    }
#endif
}

static void yield(void *ctx)
{
    (void)ctx;
#if defined(_WIN32)
    Sleep(1);
#else
    {
        struct timespec ts = { 0, 1000000L };

        (void)nanosleep(&ts, NULL);
    }
#endif
}

static void puts_line(void *ctx, const char *line)
{
    (void)ctx;
    (void)fputs(line, stdout);
    (void)fflush(stdout);
}

/* ============================================================================
 *  文件：标准 C 库
 * ========================================================================== */

typedef struct
{
    FILE *fp;
} file_h_t;

static file_h_t g_rx_file;
static file_h_t g_tx_file;

static int32_t file_open(void *ctx, const char *path, uint8_t mode,
                         void **h, uint32_t *pos)
{
    file_h_t *f;
    FILE     *fp;
    const char *flags;
    long      size;

    (void)ctx;
    if ((path == NULL) || (pos == NULL))
    {
        return -1;
    }
    *pos = 0U;
    if ((mode & LRZSZ_FILE_WRITE) != 0U)
    {
        if ((mode & LRZSZ_FILE_APPEND) != 0U)
        {
            flags = "r+b";
            if (fopen(path, flags) == NULL)
            {
                flags = "wb";          /* 不存在则新建 */
            }
        }
        else if ((mode & LRZSZ_FILE_EXCL) != 0U)
        {
            /* C11 'x' 模式并非所有 C 库都支持，用"先试读"判断已存在 */
            FILE *probe = fopen(path, "rb");

            if (probe != NULL)
            {
                (void)fclose(probe);
                return -1;
            }
            flags = "wb";
        }
        else
        {
            flags = "wb";
        }
        fp = fopen(path, flags);
        if (fp == NULL)
        {
            return -1;
        }
        if (((mode & LRZSZ_FILE_APPEND) != 0U) &&
            (fseek(fp, 0L, SEEK_END) == 0) && ((size = ftell(fp)) >= 0L))
        {
            *pos = (uint32_t)size;
        }
        f = &g_rx_file;
    }
    else
    {
        fp = fopen(path, "rb");
        if (fp == NULL)
        {
            return -1;
        }
        if ((fseek(fp, 0L, SEEK_END) == 0) && ((size = ftell(fp)) >= 0L))
        {
            *pos = (uint32_t)size;
        }
        (void)fseek(fp, 0L, SEEK_SET);
        f = &g_tx_file;
    }
    f->fp = fp;
    *h = f;
    return 0;
}

static int32_t file_read(void *ctx, void *h, uint8_t *buf, uint32_t len, uint32_t *got)
{
    file_h_t *f = (file_h_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->fp == NULL))
    {
        return -1;
    }
    *got = (uint32_t)fread(buf, 1U, len, f->fp);
    return 0;                          /* fread 在文件尾才短读 */
}

static int32_t file_write(void *ctx, void *h, const uint8_t *buf, uint32_t len)
{
    file_h_t *f = (file_h_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->fp == NULL))
    {
        return -1;
    }
    return (fwrite(buf, 1U, len, f->fp) == len) ? 0 : -1;
}

static void file_close(void *ctx, void *h, uint8_t ok)
{
    file_h_t *f = (file_h_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->fp == NULL))
    {
        return;
    }
    (void)fclose(f->fp);
    f->fp = NULL;
    (void)ok;                          /* 失败时由 -D / file_close 调用方清理 */
}

static int32_t file_seek(void *ctx, void *h, uint32_t pos)
{
    file_h_t *f = (file_h_t *)h;

    (void)ctx;
    if ((f == NULL) || (f->fp == NULL))
    {
        return -1;
    }
    return (fseek(f->fp, (long)pos, SEEK_SET) == 0) ? 0 : -1;
}

static int32_t file_remove(void *ctx, const char *path)
{
    (void)ctx;
    return (remove(path) == 0) ? 0 : -1;
}

/* ============================================================================
 *  移植表
 * ========================================================================== */
/* 顺序与 lrzsz_port_t 一致; 这里用位置初始化是为了 MSVC(C89) 也能编。 */
static const lrzsz_port_t k_port =
{
    NULL,
    io_read, io_write, tick,
    file_open, file_read, file_write, file_close,
    file_seek, file_remove, yield, puts_line
};

const lrzsz_port_t *lrzsz_port_get(void)
{
    return &k_port;
}

/* ============================================================================
 *  套接字
 * ========================================================================== */
int pc_port_startup(void)
{
#if defined(_WIN32)
    WSADATA wsa;

    return (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ? 0 : -1;
#else
    return 0;
#endif
}

static void set_nodelay(sock_t s)
{
    int one = 1;

    (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
}

int pc_port_listen(unsigned short port)
{
    struct sockaddr_in addr;
    sock_t ls;

    ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls == SOCK_INVALID)
    {
        return -1;
    }
    (void)memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons(port);
    if ((bind(ls, (const struct sockaddr *)&addr, sizeof(addr)) != 0) ||
        (listen(ls, 1) != 0))
    {
        (void)sock_close(ls);
        return -1;
    }
    (void)printf("waiting for connection on 127.0.0.1:%u ...\n", (unsigned)port);
    (void)fflush(stdout);
    g_sock = accept(ls, NULL, NULL);
    (void)sock_close(ls);
    if (g_sock == SOCK_INVALID)
    {
        return -1;
    }
    set_nodelay(g_sock);
    return 0;
}

int pc_port_connect(const char *host, unsigned short port)
{
    struct sockaddr_in addr;

    g_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (g_sock == SOCK_INVALID)
    {
        return -1;
    }
    (void)memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
#if defined(_WIN32)
    if ((InetPtonA(AF_INET, host, &addr.sin_addr) != 1) ||
#else
    if ((inet_pton(AF_INET, host, &addr.sin_addr) != 1) ||
#endif
        (connect(g_sock, (const struct sockaddr *)&addr, sizeof(addr)) != 0))
    {
        (void)sock_close(g_sock);
        g_sock = SOCK_INVALID;
        return -1;
    }
    set_nodelay(g_sock);
    return 0;
}

/* ============================================================================
 *  契约自检
 * ========================================================================== */
int pc_port_selftest(const char *dir)
{
    char     path[256];
    uint8_t  data[16];
    uint32_t got = 0U;
    uint32_t pos = 0U;
    void    *h = NULL;
    int      fails = 0;

    (void)snprintf(path, sizeof(path), "%s/lrzsz_port_selftest.tmp", (dir != NULL) ? dir : ".");
    (void)remove(path);                /* 上一次可能的残留 */

    /* 新建 + 写 + 关闭，再以 READ 打开核对内容与长度 */
    if ((file_open(NULL, path, (uint8_t)(LRZSZ_FILE_WRITE | LRZSZ_FILE_EXCL), &h, &pos) != 0) ||
        (pos != 0U) ||
        (file_write(NULL, h, (const uint8_t *)"0123456789", 10U) != 0))
    {
        fails++;
    }
    file_close(NULL, h, 1U);

    if ((file_open(NULL, path, LRZSZ_FILE_READ, &h, &pos) != 0) || (pos != 10U) ||
        (file_read(NULL, h, data, sizeof(data), &got) != 0) || (got != 10U) ||
        (memcmp(data, "0123456789", 10U) != 0))
    {
        fails++;
    }
    file_close(NULL, h, 1U);

    /* EXCL 必须拒绝已存在 */
    if (file_open(NULL, path, (uint8_t)(LRZSZ_FILE_WRITE | LRZSZ_FILE_EXCL), &h, &pos) == 0)
    {
        file_close(NULL, h, 1U);
        fails++;
    }

    /* APPEND 必须回已有长度并从末尾写 */
    if ((file_open(NULL, path, (uint8_t)(LRZSZ_FILE_WRITE | LRZSZ_FILE_APPEND), &h, &pos) != 0) ||
        (pos != 10U) || (file_write(NULL, h, (const uint8_t *)"AB", 2U) != 0))
    {
        fails++;
    }
    file_close(NULL, h, 1U);

    if ((file_open(NULL, path, LRZSZ_FILE_READ, &h, &pos) != 0) || (pos != 12U))
    {
        fails++;
    }
    file_close(NULL, h, 1U);
    (void)file_remove(NULL, path);

    (void)printf("selftest: %s\n", (fails == 0) ? "ok" : "FAILED");
    return (fails == 0) ? 0 : 1;
}
