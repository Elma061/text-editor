#include "raws.h"

void insertRaw(TextBuffer& t, Pos p, const std::wstring& text) {
    if (text.empty()) return;

    Line* cur = Lineat(t, p.row);

    // 无换行：直接行内插入，不拆行
    if (text.find(L'\n') == std::wstring::npos) {
        lineInsert(cur, p.col, text.data(), (int)text.size());
        t.AddCharCount((long long)text.size());
        t.MarkDirty();
        t.InvalidateCache();
        return;
    }

    // 含换行：先在 p.col 处拆行，cur 只剩前缀，rest 为原后缀
    Line* rest = splitLine(cur, p.col);

    int newlineCount = 0;
    size_t start = 0;
    Line* prev = cur;
    bool first = true;

    for (;;) {
        size_t pos = text.find(L'\n', start);
        bool last = (pos == std::wstring::npos);
        size_t end = last ? text.size() : pos;
        int n = (int)(end - start);

        if (first) {
            lineInsert(cur, cur->len, text.data() + start, n);   // 首段并入 cur
            first = false;
        } else if (last) {
            lineInsert(rest, 0, text.data() + start, n);         // 末段前置到 rest
        } else {
            Line* nl = lineNew(text.data() + start, n);          // 中间段建新行
            linkAfter(prev, nl);
            prev = nl;
        }

        if (last) break;
        ++newlineCount;
        start = pos + 1;
    }

    t.AddLineCount(newlineCount);                                // 拆行 1 + 中间行 (k-1) = k
    t.AddCharCount((long long)text.size() - newlineCount);       // '\n' 不计入 charCount
    t.MarkDirty();
    t.InvalidateCache();
}

void eraseRaw(TextBuffer& t, Pos a, Pos b) {
    // 归一化：保证 a <= b
    if (a.row > b.row || (a.row == b.row && a.col > b.col)) {
        Pos tmp = a; a = b; b = tmp;
    }

    if (a.row == b.row) {
        int n = b.col - a.col;
        if (n <= 0) return;
        Line* ln = Lineat(t, a.row);
        lineErase(ln, a.col, n);
        t.AddCharCount(-(long long)n);
        t.MarkDirty();
        t.InvalidateCache();
        return;
    }

    Line* first = Lineat(t, a.row);
    Line* last  = Lineat(t, b.row);
    Line* after = last->next;

    // 首行删 [a.col, len)
    int firstErase = first->len - a.col;
    lineErase(first, a.col, firstErase);

    // 末行剩余 [b.col, len) 拼到首行尾部
    int tailLen = last->len - b.col;
    if (tailLen > 0) lineInsert(first, first->len, last->buf + b.col, tailLen);

    // 累计被删字符（不含换行）
    long long removed = firstErase + b.col;
    int removedLines = 0;

    // 删除中间完整行 first->next .. last->prev
    Line* p = first->next;
    while (p != last) {
        removed += p->len;
        ++removedLines;
        Line* nxt = p->next;
        lineFree(p);
        p = nxt;
    }
    lineFree(last);                 // 末行已合并进 first
    ++removedLines;

    first->next = after;
    after->prev = first;

    t.AddLineCount(-removedLines);
    t.AddCharCount(-removed);
    t.MarkDirty();
    t.InvalidateCache();
}

/* 读取区间 [a, b) 的文本，跨行时以 '\n' 连接 */
std::wstring getRaw(TextBuffer& t, Pos a, Pos b) {
    if (a.row > b.row || (a.row == b.row && a.col > b.col)) { Pos tmp = a; a = b; b = tmp; }

    if (a.row == b.row) {
        int n = b.col - a.col;
        if (n <= 0) return std::wstring();
        Line* ln = Lineat(t, a.row);
        return std::wstring(ln->buf + a.col, (size_t)n);
    }

    std::wstring out;
    Line* first = Lineat(t, a.row);
    int firstLen = first->len - a.col;
    if (firstLen > 0) out.append(first->buf + a.col, (size_t)firstLen);

    Line* last = Lineat(t, b.row);
    for (Line* p = first->next; p != last; p = p->next) {
        out.push_back(L'\n');
        if (p->len > 0) out.append(p->buf, (size_t)p->len);
    }
    out.push_back(L'\n');
    if (b.col > 0) out.append(last->buf, (size_t)b.col);
    return out;
}
