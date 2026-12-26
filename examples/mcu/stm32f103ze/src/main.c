/* ============================================================================
 *  main.c —— STM32F103ZE lrzsz 示例（USART1 + SD 卡 FatFs）
 *
 *  上电后从 USART1（115200 8N1）提供极简命令行：
 *    rz|rb|rx [options] [dir]     主机用 sz/sb/sx 发送文件到 SD 卡
 *    sz|sb|sx [options] <file>... 主机用 rz/rb/rx 从 SD 卡取文件
 *    dir / ls / rm <file>         目录与文件操作（dir 显示文件大小）
 *    format                        格式化 SD 卡为 FAT（危险：清空整卡）
 *    mount                         重新挂载 SD 卡（插拔/换卡后）
 *    help / reboot
 *
 *  传输期间主循环阻塞在 lrzsz_cmd() 内，直到会话结束。
 * ========================================================================== */
#include "stm32f1xx_hal.h"
#include "usart.h"
#include "bsp_sd.h"
#include "ff.h"
#include "lrzsz.h"
#include <string.h>

#define LINE_MAX    128U
#define ARG_MAX     10U

void SystemClock_Config(void);

static FATFS s_fs;
static uint8_t s_mounted;

/* ---------------- SD 挂载 ---------------- */
static int fs_mount(void)
{
    FRESULT fr;

    (void)f_mount(NULL, "0:", 0U);
    fr = f_mount(&s_fs, "0:", 1U);
    if (fr != FR_OK)
    {
        s_mounted = 0U;
        usart_printf("mount failed (fr=%d), no card or no FAT\r\n", (int)fr);
        return -1;
    }
    s_mounted = 1U;
    usart_printf("sd mounted: %lu sectors\r\n",
                 (unsigned long)bsp_sd_get_sector_count());
    return 0;
}

static void fs_format(void)
{
    static uint8_t work[4096];
    FRESULT fr;

    usart_puts("formatting SD card, this erases all data...\r\n");
    (void)f_mount(NULL, "0:", 0U);
    s_mounted = 0U;
    fr = f_mkfs("0:", NULL, work, sizeof(work));
    if (fr != FR_OK)
    {
        usart_printf("format failed (fr=%d)\r\n", (int)fr);
        return;
    }
    usart_puts("format ok\r\n");
    (void)fs_mount();
}

/* ---------------- 目录/文件命令 ---------------- */
static void cmd_ls(const char *dir)
{
    DIR     d;
    FILINFO fi;
    uint32_t n = 0U;

    if ((s_mounted == 0U) || (f_opendir(&d, dir) != FR_OK))
    {
        usart_puts("cannot open directory\r\n");
        return;
    }
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0] != '\0')
    {
        if ((fi.fattrib & AM_DIR) != 0U)
        {
            usart_printf("  <DIR>  %s\r\n", fi.fname);
        }
        else
        {
            usart_printf("  %7lu  %s\r\n", (unsigned long)fi.fsize, fi.fname);
        }
        n++;
    }
    (void)f_closedir(&d);
    usart_printf("%lu item(s)\r\n", (unsigned long)n);
}

/* ---------------- 极简命令行 ---------------- */
static void print_help(void)
{
    usart_puts(
        "\r\nlrzsz STM32F103ZE demo\r\n"
        "  rz|rb|rx [opts] [dir]       receive (host: sz/sb/sx <file>)\r\n"
        "  sz|sb|sx [opts] <file>...   send    (host: rz/rb/rx)\r\n"
        "  ls [dir]                    list files\r\n"
        "  rm <file>                   delete file\r\n"
        "  format                      format SD card (FAT)\r\n"
        "  mount                       (re)mount SD card\r\n"
        "  help / reboot\r\n");
}

static void handle_line(char *line)
{
    char  *argv[ARG_MAX];
    uint8_t argc = 0U;
    char  *p = line;

    while (*p != '\0')
    {
        while (*p == ' ')
        {
            p++;
        }
        if (*p == '\0')
        {
            break;
        }
        if (argc < ARG_MAX)
        {
            argv[argc++] = p;
        }
        while ((*p != '\0') && (*p != ' '))
        {
            p++;
        }
        if (*p == ' ')
        {
            *p++ = '\0';
        }
    }
    if (argc == 0U)
    {
        return;
    }

    if (strcmp(argv[0], "help") == 0)
    {
        print_help();
        return;
    }
    if (strcmp(argv[0], "reboot") == 0)
    {
        HAL_NVIC_SystemReset();
        return;
    }
    if (strcmp(argv[0], "mount") == 0)
    {
        (void)fs_mount();
        return;
    }
    if (strcmp(argv[0], "format") == 0)
    {
        fs_format();
        return;
    }
    if (strcmp(argv[0], "ls") == 0)
    {
        cmd_ls((argc > 1U) ? argv[1] : "/");
        return;
    }
    if (strcmp(argv[0], "rm") == 0)
    {
        if ((argc < 2U) || (f_unlink(argv[1]) != FR_OK))
        {
            usart_puts("rm: failed\r\n");
        }
        return;
    }

    /* rz/rb/rx/sz/sb/sx：与 lrzsz_cmd_names[] 对齐 */
    {
        uint8_t is_lrzsz = 0U;
        uint8_t i;

        for (i = 0U; lrzsz_cmd_names[i] != NULL; i++)
        {
            if (strcmp(argv[0], lrzsz_cmd_names[i]) == 0)
            {
                is_lrzsz = 1U;
                break;
            }
        }
        if (is_lrzsz == 0U)
        {
            usart_printf("unknown command '%s', type help\r\n", argv[0]);
            return;
        }
        if ((s_mounted == 0U) && (fs_mount() != 0))
        {
            return;
        }
        /* 丢掉命令行回显后的残留字节（\r 后紧跟的 \n 可能还在路上），
         * 否则会被当成协议数据 */
        HAL_Delay(10);
        usart_rx_flush();
        (void)lrzsz_cmd(argc, argv);
        usart_rx_flush();
    }
}

int main(void)
{
    char   line[LINE_MAX];
    uint32_t len = 0U;

    HAL_Init();
    SystemClock_Config();
    usart_init();

    usart_puts("\r\nlrzsz STM32F103ZE demo (115200 8N1)\r\n");
    (void)bsp_sd_init();
    (void)fs_mount();
    usart_puts("type help for commands\r\n");

    for (;;)
    {
        uint8_t ch;

        if (usart_rx_read(&ch, 1U) == 0U)
        {
            continue;
        }
        if ((ch == '\r') || (ch == '\n'))
        {
            if (len != 0U)
            {
                usart_puts("\r\n");
                line[len] = '\0';
                len = 0U;
                handle_line(line);
            }
            continue;
        }
        if ((ch == 0x08U) || (ch == 0x7FU))     /* 退格 */
        {
            if (len != 0U)
            {
                len--;
                usart_puts("\b \b");
            }
            continue;
        }
        if ((ch >= 0x20U) && (len < (LINE_MAX - 1U)))
        {
            line[len++] = (char)ch;
            usart_write(&ch, 1U);               /* 回显 */
        }
    }
}
