
/*ZM文件 计划是通用的  进行协议解析与处理相关的*/
#include "zm.h"


Z_UINT8 Rxhdr[4];		/* Received header */
Z_UINT8 Txhdr[4];		/* Transmitted header */

Z_UINT8 RxData[ZMAXSPLEN];
Z_UINT8 TxData[ZMAXSPLEN];
volatile Z_UINT32 readline_left=0;
Z_UINT32 RxData_index=0;

///*超时处理 获取字符*/
//#define READLINE_PF(timeout) \
//    (--readline_left >= 0? (*readline_ptr++ & Z_0XFF) : readline_internal(timeout))
		
Z_UINT8 READLINE_PF(Z_UINT32 timeout)
{
	if(RxData_index  < readline_left)
	{
		return  (RxData[RxData_index++]& Z_0XFF);
	}
	else
	{
		RxData_index=0;
		/*等待接收数据*/
		while(1)
		{
			if(readline_left!=0)
			{
					return (RxData[RxData_index++]& Z_0XFF);
			}
		}
	}
}

Z_INT32 zmodem_Receive( Z_UINT8* buffer,Z_UINT32 buffer_len)
{
	if(readline_left  + buffer_len < ZMAXSPLEN)
	{
		memcpy(RxData+readline_left,buffer,buffer_len);
		readline_left = readline_left+buffer_len;
	}
}
		
		