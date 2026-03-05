#ifndef __ZMODEM_H
#define __ZMODEM_H


#include "zm_type.h"

/*调用这个接口 接收zomde的数据*/
Z_INT32 zmodem_Receive( Z_UINT8* buffer,Z_UINT32 buffer_len);
/*发送一串数据 需要用户实现*/
Z_INT32 zmodem_Transmitter( Z_UINT8* buffer,Z_UINT32 buffer_len);
#endif