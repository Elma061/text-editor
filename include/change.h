#pragma once
#include <string>
#include "textbuffer.h"

struct Change {
    Pos          start;          // 变更起点（撤销时仍有效）
    std::wstring removed;        // 原文本（可能含 '\n'）→ 撤销时重新插入
    std::wstring inserted;       // 新文本（可能含 '\n'）→ 撤销时删除
    Pos          caretBefore, caretAfter;  // 光标恢复
    bool         modifiedBefore; // 恢复"修改标记"到历史值
};

// 从 p 出发，按 s（可能含 '\n'）前进，得到 p 之后的位置
inline Pos advancePos(Pos p, const std::wstring& s) {
    for (wchar_t c : s) {
        if (c == L'\n') { ++p.row; p.col = 0; }
        else            { ++p.col; }
    }
    return p;
}
