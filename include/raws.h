#pragma once
#include "textbuffer.h"
#include <string>
void insertRaw(TextBuffer& t, Pos p, const std::wstring& text);   // 在 p 处插入可能含 '\n' 的文本
void eraseRaw(TextBuffer& t, Pos a, Pos b);                       // 删除区间 [a, b)
std::wstring getRaw(TextBuffer& t, Pos a, Pos b);                 // 读取 [a, b) 文本（跨行含 '\n'）
