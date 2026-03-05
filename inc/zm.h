#ifndef __ZM_H
#define __ZM_H


#include "zm_type.h"
/*协议 等相关内容 放到这里*/
#define ZPAD       '*'	/* 0x2a 052 Padding character begins frames */
#define ZDLE       0x18  /* 030 Ctrl-X Zmodem escape - `ala BISYNC DLE */
#define ZDLEE   	 0x58	/*(ZDLE^0100) Escaped ZDLE as transmitted */
#define ZBIN       'A'	/* 0x41 Binary frame indicator */
#define ZHEX       'B'	/* 0x42	HEX frame indicator */
#define ZBIN32     'C'	/* 0x43	Binary frame with 32 bit crc */
#define ZBINR32    'D'	/* 0x44	RLE packed binary frame with 32 bit crc */
#define ZVBIN      'a'  /* 0x61	binary frame indicator (crc16) */
#define ZVHEX      'b'  /* 0x62	HEX frame indicator */
#define ZVBIN32    'c'  /* 0x63	Binary frame indicator with 32 bit crc */
#define ZVBINR32   'd'  /* 0x64	RLE packed Binary frame indicator with 32 bit crc */
#define ZRESC     0x7e  /* RLE flag/escape character */
#define ZMAXHLEN   16   /* Max header information length */
#define ZMAXSPLEN 1024  /* Max subpacket length */

#define		ZRQINIT		0x00	/* request receive init (s->r) */								/* 请求接收初始化（s指向r） */
#define		ZRINIT		0x01	/* receive init (r->s) */												/* 接收初始化（r指向s） */
#define		ZSINIT		0x02	/* send init sequence (optional) (s->r) */			/* 发送初始化序列（可选）（s指向r） */
#define		ZACK			0x03	/* ack to ZRQINIT ZRINIT or ZSINIT (s<->r) */		/* 对于 ZRQINIT、ZRINIT 或 ZSINIT 的确认（s指向r） */
#define		ZFILE			0x04	/* file name (s->r) */													/* 文件名（s指向r） */
#define		ZSKIP			0x05	/* skip this file (r->s) */											/* 跳过此文件（r指向s） */
#define		ZNAK			0x06	/* last packet was corrupted (?) */							/* 最后一包有损坏（？） */
#define		ZABORT		0x07	/* abort batch transfers (?) */									/* 中止批量传输（？）*/
#define		ZFIN			0x08	/* finish session (s<->r) */										/* 结束会话（双向通知） */
#define		ZRPOS			0x09	/* resume data transmission here (r->s) */			/* 从此处恢复数据传输（双向通知） */
#define		ZDATA			0x0a	/* data packet(s) follow (s->r) */							/* 接着是数据包（s指向r） */
#define		ZEOF			0x0b	/* end of file reached (s->r) */								/* 已到达文件末尾（s指向r） */
#define		ZFERR			0x0c	/* fatal read or write error detected (?) */		/* 检测到致命的读取或写入错误 (?)  */
#define		ZCRC			0x0d	/* request for file CRC and response (?) */			/* 请求文件的 CRC 值及响应（？）*/
#define		ZCHALLENGE	0x0e	/* security challenge (r->s) */								/* 安全挑战（r指向s） */
#define		ZCOMPL			0x0f	/* request is complete (?) */									/* 请求已完成（？） */
#define		ZCAN			0x10	/* pseudo frame; 																/* 模拟帧；另一端与 5* CAN 会话已取消 */
							   /*other end cancelled session with 5* CAN */	
#define		ZFREECNT	0x11	/* request free bytes on file system (s->r) */	/* 请求从文件系统中释放字节（s->r） */
#define		ZCOMMAND	0x12	/* issue command (s->r) */											/* 发布命令（s->r） */
#define		ZSTDERR		0x13	/* output data to stderr (??) */								/* 将数据输出至标准错误（？？）*/

/* ZDLE sequences */
#define ZCRCE 'h'	/* 0x68	CRC next, frame ends, header packet follows */	/* 下一个为 CRC，帧结束，随后是报头数据包 */
#define ZCRCG 'i'	/* 0x69	CRC next, frame continues nonstop */						/* 下一个为 CRC，帧持续不间断 */
#define ZCRCQ 'j'	/* 0x6a	CRC next, frame continues, ZACK expected */			/* 下一个为 CRC，帧持续进行，预期收到 ZACK 响应 */
#define ZCRCW 'k'	/* 0x6b	CRC next, ZACK expected, end of frame */				/* 下一个为 CRC，预期收到 ZACK 响应，帧结束 */
#define ZRUB0 'l'	/* 0x6c	Translate to rubout 0177 */											/* 转换为擦除 0x7f */
#define ZRUB1 'm'	/* 0x6d	Translate to rubout 0377 */											/* 转换为擦除 0xff */

/* zdlread return values (internal) */
/* -1 is general error, -2 is timeout */
#define GOTOR 0400
#define GOTCRCE (ZCRCE|GOTOR)	/* ZDLE-ZCRCE received */
#define GOTCRCG (ZCRCG|GOTOR)	/* ZDLE-ZCRCG received */
#define GOTCRCQ (ZCRCQ|GOTOR)	/* ZDLE-ZCRCQ received */
#define GOTCRCW (ZCRCW|GOTOR)	/* ZDLE-ZCRCW received */
#define GOTCAN	(GOTOR|030)	/* CAN*5 seen */

/* Byte positions within header array */
#define ZF0	3	/* First flags byte */
#define ZF1	2
#define ZF2	1
#define ZF3	0
#define ZP0	0	/* Low order 8 bits of position */
#define ZP1	1
#define ZP2	2
#define ZP3	3	/* High order 8 bits of file position */

/* Parameters for ZRINIT header */
#define ZRPXWN	8	/* 9th byte in header contains window size/256 */
#define ZRPXQQ	9	/* 10th to 14th bytes contain quote mask */
/* Bit Masks for ZRINIT flags byte ZF0 */
#define CANFDX	0x01	/* Rx can send and receive true FDX */
#define CANOVIO	0x02	/* Rx can receive data during disk I/O */
#define CANBRK	0x04	/* Rx can send a break signal */
// the following once was defined, but later dropped, and the bit reused */
// #define CANCRY	0x08	/* Receiver can decrypt */
#define CANRLE	0x08	/* Receiver can decode RLE */
#define CANLZW	0x10	/* Receiver can uncompress */
#define CANFC32	0x20	/* Receiver can use 32 bit Frame Check */
#define ESCCTL  0x40	/* Receiver expects ctl chars to be escaped */
#define ESC8    0x80	/* Receiver expects 8th bit to be escaped */
/* Bit Masks for ZRINIT flags byze ZF1 */
#define ZF1_CANVHDR  0x01  /* Variable headers OK, unused in lrzsz */
#define ZF1_TIMESYNC 0x02 /* nonstandard, Receiver request timesync */
#define ZF1_ZRRQWN   0x08 /* receiver specified window size in ZRPXWN */
#define ZF1_ZRRQQQ   0x10 /* additional control chars to quote in ZRPXQQ */
#define ZF1_ZRQNVH   (ZF1_ZRRQQQ|ZF1_ZRRQWN) /* Variable len hdr reqd to access info */

/* Parameters for ZSINIT frame */
#define ZATTNLEN 32	/* Max length of attention string */
// why is this ZF1??? -- uwe
#define ALTCOFF  ZF1    /* Offset to alternate "canit" string, 0 if not used */
/* Bit Masks for ZSINIT flags byte ZF0 */
// fortunately identical to ESCCTL and ESC8.
#define TESCCTL 0x40	/* Transmitter expects ctl chars to be escaped */
#define TESC8   0x80	/* Transmitter expects 8th bit to be escaped */

/* Parameters for ZFILE frame */
/* Conversion options one of these in ZF0 */
#define ZCBIN	1	/* Binary transfer - inhibit conversion */
#define ZCNL	2	/* Convert NL to local end of line convention */
#define ZCRESUM	3	/* Resume interrupted file transfer */
/* Management include options, one of these ored in ZF1 */
#define ZF1_ZMSKNOLOC   0x80 /* Skip file if not present at rx */
/* Management options, one of these ored in ZF1 */
#define ZF1_ZMMASK 	0x1f /* Mask for the choices below */
#define ZF1_ZMNEWL         1 /* Transfer if source newer or longer */
#define ZF1_ZMCRC          2 /* Transfer if different file CRC or length */
#define ZF1_ZMAPND         3 /* Append contents to existing file (if any) */
#define ZF1_ZMCLOB         4 /* Replace existing file */
#define ZF1_ZMNEW          5 /* Transfer if source newer */
#define ZF1_ZMDIFF         6 /* Transfer if dates or lengths different */
#define ZF1_ZMPROT         7 /* Protect destination file */
#define ZF1_ZMCHNG         8 /* Change filename if destination exists */

/* Transport options, one of these in ZF2 */
#define ZTLZW	1	/* Lempel-Ziv compression */
// later dropped 
// #define ZTCRYPT	2	/* Encryption */
#define ZTRLE	3	/* Run Length encoding */
/* Extended options for ZF3, bit encoded */
#define ZXSPARS		0x40	/* Encoding for sparse file operations */
#define ZCANVHDR	0x01	/* Variable headers OK */
// Receiver window size override
// i thought that was done with ZRRQWN and ZRPXWN? -- uwe
#define ZRWOVR          0x04   /* byte position for receive window override/256 */

/* Parameters for ZCOMMAND frame ZF0 (otherwise 0) */
#define ZCACK1	1	/* Acknowledge, then do command */

/* ASCII */
#define		SOH			0x01
#define		STX			0x02
#define		EOT			0x04
#define		ENQ			0x05
#define		ACK			0x06
#define		LF			0x0a
#define		CR			0x0d
#define		XON			0x11
#define		XOFF		0x13
#define		NAK			0x15
#define		CAN			0x18

#define  Z_0XFF			0xff /*0377 */

#endif
