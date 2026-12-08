#pragma once

// 一行文本：存储 UTF-16 码元（Windows wchar_t），不含 '\n'
struct Line {
    wchar_t* buf = nullptr;   // 字符缓冲区（不含 '\n'）
    int      len = 0;         // 有效长度（wchar_t 个数）
    int      cap = 0;         // 容量（wchar_t 个数）
    Line*    prev = nullptr;
    Line*    next = nullptr;
};

// 扩容策略：cap 不足时按 max(16, cap*2) 增长，均摊 O(1)
void lineReserve(Line* ln, int need);
void lineInsert(Line* ln, int pos, const wchar_t* s, int n); // 内部 memmove
void lineErase (Line* ln, int pos, int n);

Line* lineNew();                          // 新建空行
Line* lineNew(const wchar_t* s, int n);   // 新建含 s[0..n) 的行
void  lineFree(Line* ln);                 // 释放单行（含 buf）
Line* splitLine(Line* ln, int col);       // 在 col 处拆成两行，返回后缀行
void  linkAfter(Line* ln, Line* node);    // 把 node 插到 ln 之后
