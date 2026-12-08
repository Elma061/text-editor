#include "edit.h"
#include "raws.h"
#include <cwctype>

Change insertText(TextBuffer& t, Pos pos, const std::wstring& s) {
    bool modBefore = t.Getmodified();
    Pos after = advancePos(pos, s);
    insertRaw(t, pos, s);
    return Change{pos, L"", s, pos, after, modBefore};
}

Change deleteRange(TextBuffer& t, Pos a, Pos b) {
    if (a.row > b.row || (a.row == b.row && a.col > b.col)) { Pos tmp = a; a = b; b = tmp; }
    bool modBefore = t.Getmodified();
    std::wstring removed = getRaw(t, a, b);
    eraseRaw(t, a, b);
    return Change{a, removed, L"", b, a, modBefore};
}

Change replaceRange(TextBuffer& t, Pos a, Pos b, const std::wstring& s) {
    if (a.row > b.row || (a.row == b.row && a.col > b.col)) { Pos tmp = a; a = b; b = tmp; }
    bool modBefore = t.Getmodified();
    std::wstring removed = getRaw(t, a, b);
    eraseRaw(t, a, b);
    insertRaw(t, a, s);
    Pos after = advancePos(a, s);
    return Change{a, removed, s, b, after, modBefore};
}

Change insertNewline(TextBuffer& t, Pos pos) {
    return insertText(t, pos, L"\n");
}

Change joinLines(TextBuffer& t, int row) {
    if (row < 0 || row + 1 >= t.Getlinecount())
        return Change{{row, 0}, L"", L"", {row, 0}, {row, 0}, t.Getmodified()};
    Line* ln = Lineat(t, row);
    return deleteRange(t, Pos{row, ln->len}, Pos{row + 1, 0});
}

Change delForward(TextBuffer& t, Pos pos) {
    Change c;
    Line* ln = Lineat(t, pos.row);
    if (pos.col < ln->len) {
        c = deleteRange(t, pos, Pos{pos.row, pos.col + 1});
    } else if (pos.row + 1 < t.Getlinecount()) {
        c = deleteRange(t, pos, Pos{pos.row + 1, 0});   // 删除换行（合并下一行）
    } else {
        return Change{pos, L"", L"", pos, pos, t.Getmodified()}; // 文件末尾，无操作
    }
    c.caretBefore = pos;   // Del 键：光标原本就在 pos（deleteRange 默认按选区记 b）
    return c;
}

Change delBackward(TextBuffer& t, Pos pos) {
    if (pos.col > 0) {
        return deleteRange(t, Pos{pos.row, pos.col - 1}, pos);
    } else if (pos.row > 0) {
        Line* prev = Lineat(t, pos.row - 1);
        return deleteRange(t, Pos{pos.row - 1, prev->len}, pos); // 删除上一行的换行
    }
    return Change{pos, L"", L"", pos, pos, t.Getmodified()}; // 文件开头，无操作
}

static bool eqChar(wchar_t a, wchar_t b, bool caseSensitive) {
    if (caseSensitive) return a == b;
    return std::towlower(a) == std::towlower(b);
}

Pos findText(TextBuffer& t, Pos from, const std::wstring& query, bool wrap, bool caseSensitive) {
    if (query.empty()) return Pos{-1, 0};
    int lc = t.Getlinecount();
    if (lc <= 0) return Pos{-1, 0};

    int startRow = from.row;
    for (int pass = 0; pass < (wrap ? 2 : 1); ++pass) {
        for (int r = startRow; r < lc; ++r) {
            Line* ln = Lineat(t, r);
            int startCol = (pass == 0 && r == from.row) ? from.col : 0;
            for (int c = startCol; c + (int)query.size() <= ln->len; ++c) {
                bool ok = true;
                for (size_t k = 0; k < query.size(); ++k) {
                    if (!eqChar(ln->buf[c + k], query[k], caseSensitive)) { ok = false; break; }
                }
                if (ok) return Pos{r, c};
            }
        }
        if (!wrap) break;
        startRow = 0;   // wrap：从头再来一遍
    }
    return Pos{-1, 0};
}
