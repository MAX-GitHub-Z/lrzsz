/* ============================================================================
 *  pc_demo.c —— PC 端 rz/sz 例程（TCP 通道 + 本机文件）
 *
 *  用途：在没有 MCU 的情况下验证组件与移植契约。组件不可重入，
 *  所以收、发各开一个进程，用 TCP 当"串口线"：
 *
 *    终端 A:  lrzsz_demo --listen 7000 rz ./recv_dir     # 接收
 *    终端 B:  lrzsz_demo --connect 127.0.0.1:7000 sz a.bin b.bin
 *
 *  自检（构建系统里当测试跑）：
 *    lrzsz_demo --selftest [dir]
 *
 *  接入自己的 MCU 工程时，把 pc_port.c 换成 UART/USB + 文件系统实现即可，
 *  这个 main 只是"调用 lrzsz_cmd()"的示范。
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lrzsz.h"
#include "pc_port.h"

static void usage(void)
{
    (void)printf(
        "usage:\n"
        "  lrzsz_demo --listen <port> <cmd> [args...]     accept then run cmd\n"
        "  lrzsz_demo --connect <host:port> <cmd> [args...]\n"
        "  lrzsz_demo --selftest [dir]\n"
        "  cmd = rz/rb/rx [options] [dir] | sz/sb/sx [options] <file>...\n");
}

int main(int argc, char **argv)
{
    const char *mode;
    char       *cmd_argv[16];
    unsigned short port = 7000;
    uint8_t    ncmd;
    int32_t    rc;

    if (argc < 2)
    {
        usage();
        return 2;
    }
    if (pc_port_startup() != 0)
    {
        (void)printf("socket init failed\n");
        return 2;
    }
    mode = argv[1];

    if (strcmp(mode, "--selftest") == 0)
    {
        return pc_port_selftest((argc > 2) ? argv[2] : ".");
    }
    if ((strcmp(mode, "--listen") != 0) && (strcmp(mode, "--connect") != 0))
    {
        usage();
        return 2;
    }
    if (argc < 4)
    {
        usage();
        return 2;
    }

    ncmd = 0U;
    if (strcmp(mode, "--listen") == 0)
    {
        port = (unsigned short)atoi(argv[2]);
        if (pc_port_listen(port) != 0)
        {
            (void)printf("listen on %u failed\n", (unsigned)port);
            return 2;
        }
        ncmd = (uint8_t)(argc - 3);
        for (uint8_t i = 0U; i < ncmd; i++)
        {
            cmd_argv[i] = argv[i + 3U];
        }
    }
    else
    {
        char host[64];
        const char *colon = strchr(argv[2], ':');

        if (colon == NULL)
        {
            usage();
            return 2;
        }
        if ((uint32_t)(colon - argv[2]) >= sizeof(host))
        {
            return 2;
        }
        (void)memcpy(host, argv[2], (size_t)(colon - argv[2]));
        host[colon - argv[2]] = '\0';
        port = (unsigned short)atoi(colon + 1);
        if (pc_port_connect(host, port) != 0)
        {
            (void)printf("connect %s:%u failed\n", host, (unsigned)port);
            return 2;
        }
        ncmd = (uint8_t)(argc - 3);
        for (uint8_t i = 0U; i < ncmd; i++)
        {
            cmd_argv[i] = argv[i + 3U];
        }
    }

    if ((ncmd == 0U) || (ncmd > (uint8_t)(sizeof(cmd_argv) / sizeof(cmd_argv[0]))))
    {
        usage();
        return 2;
    }

    rc = lrzsz_cmd(ncmd, cmd_argv);
    return (rc == LRZSZ_OK) ? 0 : 1;
}
