#ifndef __ZM_TYPE_H
#define __ZM_TYPE_H


/*统一定义  变量*/
#include <stdint.h>
#include <string.h>
typedef unsigned int	Z_UINT;	/* int must be 16-bit or 32-bit */
typedef unsigned char	Z_BYTE;	/* char must be 8-bit */
typedef unsigned char	Z_UINT8;	/* char must be 8-bit */
typedef char					Z_INT8;	/* char must be 8-bit */
typedef uint16_t			Z_UINT16;	/* 16-bit unsigned */
typedef int16_t				Z_INT16;	/* 16-bit unsigned */
typedef uint32_t			Z_UINT32;	/* 32-bit unsigned */
typedef int32_t				Z_INT32;	/* 16-bit unsigned */
typedef uint64_t			Z_UINT64;	/* 64-bit unsigned */
typedef int64_t				Z_INT64;	/* 16-bit unsigned */


#if defined (__ARMCC_VERSION) && (__ARMCC_VERSION >= 6010050) /* ARM Compiler V6 */
#ifndef __weak
#define __weak  __attribute__((weak))
#endif
#ifndef __packed
#define __packed  __attribute__((packed))
#endif
#elif defined ( __GNUC__ ) && !defined (__CC_ARM) /* GNU Compiler */
#ifndef __weak
#define __weak   __attribute__((weak))
#endif /* __weak */
#ifndef __packed
#define __packed __attribute__((__packed__))
#endif /* __packed */
#endif /* __GNUC__ */

#endif
