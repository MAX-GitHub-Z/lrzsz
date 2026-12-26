/* ============================================================================
 *  syscalls.c —— newlib 最小系统调用桩（只给 vsnprintf/标准库链接用）
 *
 *  本示例不做文件 I/O 走 stdio（文件全部走 FatFs 移植回调）；stdout 转发到
 *  USART1，便于调试打印。
 * ========================================================================== */
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "usart.h"

char *__env[1] = { 0 };
char **environ = __env;

void _exit(int status)
{
    (void)status;
    while (1)
    {
    }
}

int _close(int file)
{
    (void)file;
    return -1;
}

int _lseek(int file, int ptr, int dir)
{
    (void)file;
    (void)ptr;
    (void)dir;
    return 0;
}

int _read(int file, char *ptr, int len)
{
    (void)file;
    (void)ptr;
    (void)len;
    return 0;
}

int _write(int file, char *ptr, int len)
{
    if ((ptr == NULL) || (len <= 0))
    {
        return 0;
    }
    if ((file == 1) || (file == 2))
    {
        usart_write((const uint8_t *)ptr, (uint32_t)len);
    }
    return len;
}

int _fstat(int file, struct stat *st)
{
    (void)file;
    st->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int file)
{
    (void)file;
    return 1;
}

int _getpid(void)
{
    return 1;
}

int _kill(int pid, int sig)
{
    (void)pid;
    (void)sig;
    errno = EINVAL;
    return -1;
}

extern char end;
static char *s_heap_end;

void *_sbrk(int incr)
{
    char *prev;

    if (s_heap_end == NULL)
    {
        s_heap_end = &end;
    }
    prev = s_heap_end;
    s_heap_end += incr;
    return (void *)prev;
}
