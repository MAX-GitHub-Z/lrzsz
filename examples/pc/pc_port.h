#ifndef PC_PORT_H
#define PC_PORT_H

/* ============================================================================
 *  pc_port.h —— PC 例程的移植层接口
 *
 *  通道: TCP 套接字（一个进程 --listen，另一个 --connect）。
 *  文件: 标准 C 库的文件接口（真实文件，工作目录下）。
 *  只给 PC 例程自己用，不属于组件本体。
 * ========================================================================== */

/* Windows 需要 WSAStartup；POSIX 下无操作。成功返回 0。 */
int pc_port_startup(void);

/* 监听并接受一个连接。成功返回 0。 */
int pc_port_listen(unsigned short port);

/* 连接到 host:port。成功返回 0。 */
int pc_port_connect(const char *host, unsigned short port);

/* 移植层契约自检（文件回调语义），在 dir 下建临时文件。
 * 通过返回 0，并打印一行结果。 */
int pc_port_selftest(const char *dir);

#endif /* PC_PORT_H */
