/* ============================================================================
 *  ffunicode.c —— FatFs 长文件名(LFN)所需的代码页转换函数
 *
 *  为什么只有 CP437:
 *    ChaN 原版 ffunicode.c 把 CP932/936/949/950 等所有代码页的表全带进来,
 *    编译后约 30 KB Flash。本工程 ffconf.h 固定 FF_CODE_PAGE = 437
 *    (美国 OEM 代码页), 里面对 DBCS 的引用在预处理阶段就被裁掉, 所以这里
 *    只实现 437 一张 SBCS 表即可, 体积约 0.5 KB。
 *
 *  三个函数的用途(全部来自 ff.c):
 *    ff_oem2uni()  — 磁盘上的 OEM 字节 -> Unicode, 用于把 API 传入的
 *                    ANSI/OEM 路径名解析成 Unicode 再与目录项比对。
 *    ff_uni2oem()  — Unicode -> OEM 字节, 用于把目录项里的 UTF-16 长名
 *                    转回 API 输出编码(本工程 FF_LFN_UNICODE = 0, 即 OEM)。
 *    ff_wtoupper() — Unicode 大写, 用于不区分大小写的名字比较。
 *
 *  若要支持中文文件名: 把 ffconf.h 的 FF_CODE_PAGE 改成 936, 并把本文件
 *  换成 ChaN 的原版(需要 936 的 DBCS 表), 两个文件的接口完全一致。
 * ========================================================================== */
#include "ff.h"

#if FF_USE_LFN

/* CP437 高半区(0x80..0xFF)到 Unicode 的映射表, 索引 = OEM 字节 - 0x80。
 * 低半区 0x00..0x7F 与 ASCII 一一对应, 不占表。 */
static const WCHAR cp437_to_uni[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, /* 80-87 */
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5, /* 88-8F */
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, /* 90-97 */
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, /* 98-9F */
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, /* A0-A7 */
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB, /* A8-AF */
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, /* B0-B7 */
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510, /* B8-BF */
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, /* C0-C7 */
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, /* C8-CF */
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, /* D0-D7 */
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580, /* D8-DF */
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, /* E0-E7 */
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229, /* E8-EF */
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, /* F0-F7 */
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0  /* F8-FF */
};

/* OEM -> Unicode。本工程只有 SBCS, 双字节编码直接判为非法(返回 0)。 */
WCHAR ff_oem2uni(WCHAR oem, WORD cp)
{
    (void)cp;                       /* 只有 437 一张表, 参数仅为对齐 ChaN 接口 */

    if (oem < 0x80)
    {
        return oem;                 /* ASCII 区恒等 */
    }
    if (oem <= 0xFF)
    {
        return cp437_to_uni[oem - 0x80U];
    }
    return 0;                       /* 非法字符 */
}

/* Unicode -> OEM。表中找不到就返回 0, 调用方(put_utf/create_name)据此判错,
 * 表现为该文件名"不可表示", 而不是静默截断。 */
WCHAR ff_uni2oem(DWORD uni, WORD cp)
{
    WCHAR i;

    (void)cp;

    if (uni < 0x80)
    {
        return (WCHAR)uni;          /* ASCII 区恒等 */
    }
    for (i = 0U; i < 128U; i++)
    {
        if ((DWORD)cp437_to_uni[i] == uni)
        {
            return (WCHAR)(0x80U + i);
        }
    }
    return 0;                       /* 当前代码页无法表示 */
}

/* Unicode 大写。只覆盖本代码页可能出现的字符:
 *   ASCII a-z、Latin-1 的 U+00E0..U+00FE(除 U+00F7 除号)减 0x20、
 *   U+00FF -> U+0178。
 * 其余字符(希腊字母/制表符/数学符号)大小写不敏感或本就大写, 原样返回。 */
DWORD ff_wtoupper(DWORD uni)
{
    if (uni < 0x80)
    {
        if ((uni >= 'a') && (uni <= 'z'))
        {
            uni -= 0x20;
        }
        return uni;
    }

    if ((uni >= 0xE0U) && (uni <= 0xFEU) && (uni != 0xF7U))
    {
        uni -= 0x20U;
    }
    else if (uni == 0xFFU)
    {
        uni = 0x178U;               /* ÿ -> Ÿ */
    }
    return uni;
}

#endif /* FF_USE_LFN */
