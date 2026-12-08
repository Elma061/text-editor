#include "line.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* 扩容：cap 不足时按 max(16, cap*2) 增长，均摊 O(1) */
void lineReserve(Line* ln, int need) {
    if (need <= ln->cap) return;

    int newCap = ln->cap < 16 ? 16 : ln->cap;
    while (newCap < need) {
        if (newCap > INT_MAX / 2) { newCap = need; break; }  // 防 int 溢出
        newCap *= 2;
    }

    wchar_t* p = (wchar_t*)realloc(ln->buf, (size_t)newCap * sizeof(wchar_t));
    if (!p) return;
    ln->buf = p;
    ln->cap  = newCap;
}

/* 在 pos 处插入 n 个码元；pos 会被夹到 [0, len] */
void lineInsert(Line* ln, int pos, const wchar_t* s, int n) {
    if (n <= 0) return;
    if (pos < 0)        pos = 0;
    if (pos > ln->len)  pos = ln->len;

    /* 若 s 指向 ln->buf 内部，realloc 可能使其失效——调用方需自行拷贝 */
    lineReserve(ln, ln->len + n);
    if (ln->cap < ln->len + n) return;       // 扩容失败

    memmove(ln->buf + pos + n,
            ln->buf + pos,
            (size_t)(ln->len - pos) * sizeof(wchar_t));
    memcpy (ln->buf + pos, s, (size_t)n * sizeof(wchar_t));
    ln->len += n;
}

/* 删除 [pos, pos+n) 区间；边界自动夹紧 */
void lineErase(Line* ln, int pos, int n) {
    if (n <= 0 || pos < 0 || pos >= ln->len) return;
    if (n > ln->len - pos) n = ln->len - pos;

    memmove(ln->buf + pos,
            ln->buf + pos + n,
            (size_t)(ln->len - pos - n) * sizeof(wchar_t));
    ln->len -= n;
}

/* 新建空行 */
Line* lineNew() {
    return new Line();
}

/* 新建含 s[0..n) 的行 */
Line* lineNew(const wchar_t* s, int n) {
    Line* ln = lineNew();
    lineInsert(ln, 0, s, n);
    return ln;
}

/* 释放单行：buf 由 realloc/malloc 分配，行由 new 分配 */
void lineFree(Line* ln) {
    if (!ln) return;
    free(ln->buf);
    delete ln;
}

/* 在 col 处把 ln 拆成两行：ln 保留 [0, col)，返回后缀行 [col, len)（已链接到 ln 之后） */
Line* splitLine(Line* ln, int col) {
    if (col < 0) col = 0;
    if (col > ln->len) col = ln->len;
    int n = ln->len - col;
    Line* rest = lineNew();
    if (n > 0) lineInsert(rest, 0, ln->buf + col, n);
    ln->len = col;
    linkAfter(ln, rest);   // 把后缀行接到 ln 之后
    return rest;
}

/* 把 node 插到 ln 之后（链表中） */
void linkAfter(Line* ln, Line* node) {
    node->prev = ln;
    node->next = ln->next;
    ln->next->prev = node;
    ln->next = node;
}
