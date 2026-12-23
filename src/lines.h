/* Sega Rally PSP - the PSP's data cache holds lines of 64 bytes, and a line that is not in it costs some hundred cycles.
 *   LINE_NEW(p): the line at p (a multiple of 64) is about to be written whole: what memory has of it need not be read first.  Until then it holds anything.
 *   LINE_SOON(p): the line that holds p is wanted soon. */
#ifndef LINES_H
#define LINES_H
#ifdef __PSP__
#define LINE_NEW(p) __asm__ volatile("cache 0x18, 0(%0)" : : "r"(p) : "memory")
#define LINE_SOON(p) __asm__ volatile("cache 0x1e, 0(%0)" : : "r"(p))
#else
#define LINE_NEW(p) ((void)(p))
#define LINE_SOON(p) ((void)(p))
#endif
#endif
