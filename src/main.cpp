// 记事本风格的文本编辑器（Win32 GUI），底层用自研的 TextBuffer + edit + undo 层。
// 存储 UTF-16（wchar_t），磁盘文件用 UTF-8。构建：
//   g++ -std=c++17 -Wall -Wextra -mwindows -Iinclude src/*.cpp -o editor.exe -lcomdlg32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>

#include <cwctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "textbuffer.h"
#include "edit.h"
#include "records.h"
#include "raws.h"

// ---------- 常量 ----------
enum { IDM_NEW = 2001, IDM_OPEN, IDM_SAVE, IDM_SAVEAS, IDM_EXIT,
       IDM_UNDO, IDM_REDO, IDM_CUT, IDM_COPY, IDM_PASTE, IDM_SELECTALL,
       IDM_FIND, IDM_REPLACE };

enum { IDC_FIND_EDIT = 1001, IDC_REPL_EDIT, IDC_CASE, IDC_FIND_NEXT,
       IDC_REPLACE, IDC_REPLACE_ALL, IDC_CANCEL, IDC_LBL_FIND, IDC_LBL_REPL };

static const int X_MARGIN = 3;
static const int Y_MARGIN = 2;
static const int STATUS_H = 22;

// ---------- 全局 ----------
static HINSTANCE g_hInst;
static HWND      g_hwnd;
static HFONT     g_font;
static int       g_charW = 8, g_lineH = 16;   // ASCII 字符宽 / 行高
static int       g_lastVisRows = 1;
static int       g_lastAvailW = 1;            // 文本区可用像素宽

// ---------- 编辑器状态 ----------
struct Editor {
    TextBuffer  t;
    History     h;
    Pos         cursor{0, 0};   // 光标（选择的活动端）
    Pos         anchor{0, 0};   // 选择锚点；anchor==cursor 表示无选择
    int         scrollY = 0;
    int         scrollX = 0;    // 横向滚动：字符下标
    std::wstring filename;      // 空表示未命名
};
static Editor g_ed;

// ---------- 查找/替换对话框 ----------
static HWND g_hFindDlg;
static HWND g_hFindEdit;
static HWND g_hReplEdit;   // NULL 表示“查找”模式
static HWND g_hCaseCheck;

// ---------- 前置声明 ----------
static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK FindDlgProc(HWND, UINT, WPARAM, LPARAM);
static void createFindDialog(bool replace);
static void render(HWND, HDC, const RECT&);
static void ensureVisible(int visRows, int availW);
static void updateScrollbars(HWND, int visRows, int availW);

// ---------- 小工具 ----------
static bool posLE(Pos a, Pos b) { return a.row < b.row || (a.row == b.row && a.col <= b.col); }
static bool posEq(Pos a, Pos b) { return a.row == b.row && a.col == b.col; }
static Pos  posMin(Pos a, Pos b) { return posLE(a, b) ? a : b; }
static Pos  posMax(Pos a, Pos b) { return posLE(a, b) ? b : a; }

static void clampCursor() {
    int lc = g_ed.t.Getlinecount();
    if (lc <= 0) lc = 1;
    if (g_ed.cursor.row < 0) g_ed.cursor.row = 0;
    if (g_ed.cursor.row >= lc) g_ed.cursor.row = lc - 1;
    Line* ln = Lineat(g_ed.t, g_ed.cursor.row);
    if (g_ed.cursor.col < 0) g_ed.cursor.col = 0;
    if (g_ed.cursor.col > ln->len) g_ed.cursor.col = ln->len;
    if (g_ed.anchor.row < 0) g_ed.anchor = g_ed.cursor;
    if (g_ed.anchor.row >= lc) g_ed.anchor = g_ed.cursor;
}

static int maxLineLen() {
    int m = 0;
    for (Line* p = g_ed.t.Gethead()->next; p != g_ed.t.Gettail(); p = p->next)
        if (p->len > m) m = p->len;
    return m;
}

// 字符显示宽度（列数）：ASCII 1 列，全角（CJK/全角符号）2 列
static int charCols(wchar_t c) {
    if (c >= 0x1100 && c <= 0x115F) return 2;
    if (c >= 0x2E80 && c <= 0x303E) return 2;
    if (c >= 0x3041 && c <= 0x33FF) return 2;
    if (c >= 0x3400 && c <= 0x4DBF) return 2;
    if (c >= 0x4E00 && c <= 0x9FFF) return 2;
    if (c >= 0xA000 && c <= 0xA4CF) return 2;
    if (c >= 0xAC00 && c <= 0xD7A3) return 2;
    if (c >= 0xF900 && c <= 0xFAFF) return 2;
    if (c >= 0xFE30 && c <= 0xFE4F) return 2;
    if (c >= 0xFF00 && c <= 0xFF60) return 2;
    if (c >= 0xFFE0 && c <= 0xFFE6) return 2;
    return 1;
}

// [from, to) 的像素宽度
static int colPixels(Line* ln, int from, int to) {
    if (from < 0) from = 0;
    if (to > ln->len) to = ln->len;
    int x = 0;
    for (int i = from; i < to; ++i) x += charCols(ln->buf[i]) * g_charW;
    return x;
}

static bool wstrEqCI(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    return true;
}

// ---------- 编辑动作 ----------
static void insertAtCursor(const std::wstring& s) {
    if (!posEq(g_ed.anchor, g_ed.cursor)) {
        Pos a = posMin(g_ed.anchor, g_ed.cursor), b = posMax(g_ed.anchor, g_ed.cursor);
        Change c = replaceRange(g_ed.t, a, b, s);
        g_ed.h.record(c);
        g_ed.cursor = g_ed.anchor = c.caretAfter;
    } else {
        Change c = insertText(g_ed.t, g_ed.cursor, s);
        g_ed.h.record(c);
        g_ed.cursor = g_ed.anchor = c.caretAfter;
    }
    clampCursor();
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void deleteAtCursor(bool forward) {
    if (!posEq(g_ed.anchor, g_ed.cursor)) {
        Pos a = posMin(g_ed.anchor, g_ed.cursor), b = posMax(g_ed.anchor, g_ed.cursor);
        Change c = deleteRange(g_ed.t, a, b);
        g_ed.h.record(c);
        g_ed.cursor = g_ed.anchor = a;
    } else {
        Change c = forward ? delForward(g_ed.t, g_ed.cursor) : delBackward(g_ed.t, g_ed.cursor);
        g_ed.h.record(c);
        if (!(c.removed.empty() && c.inserted.empty())) g_ed.cursor = g_ed.anchor = c.caretAfter;
    }
    clampCursor();
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void moveCursorTo(Pos np, bool extend) {
    if (!extend) g_ed.anchor = np;
    g_ed.cursor = np;
    clampCursor();
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void undoAction() {
    Change c = g_ed.h.undo(g_ed.t);
    if (!(c.removed.empty() && c.inserted.empty())) g_ed.cursor = g_ed.anchor = c.caretBefore;
    clampCursor();
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void redoAction() {
    Change c = g_ed.h.redo(g_ed.t);
    if (!(c.removed.empty() && c.inserted.empty())) g_ed.cursor = g_ed.anchor = c.caretAfter;
    clampCursor();
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static std::wstring selectionText() {
    Pos a = posMin(g_ed.anchor, g_ed.cursor), b = posMax(g_ed.anchor, g_ed.cursor);
    return posEq(a, b) ? std::wstring() : getRaw(g_ed.t, a, b);
}

static void selectAll() {
    g_ed.anchor = Pos{0, 0};
    int lc = g_ed.t.Getlinecount();
    Line* last = Lineat(g_ed.t, lc - 1);
    g_ed.cursor = Pos{lc - 1, last->len};
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

// ---------- 剪贴板（UTF-16） ----------
static void copySelection() {
    std::wstring s = selectionText();
    if (s.empty()) return;
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
    if (hg) {
        wchar_t* p = (wchar_t*)GlobalLock(hg);
        if (p) { memcpy(p, s.data(), s.size() * sizeof(wchar_t)); p[s.size()] = 0; GlobalUnlock(hg); }
        SetClipboardData(CF_UNICODETEXT, hg);
    }
    CloseClipboard();
}

static void cutSelection() {
    copySelection();
    deleteAtCursor(true);   // 有选择时删除选择
}

static void pasteClipboard() {
    if (!OpenClipboard(g_hwnd)) return;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        wchar_t* p = (wchar_t*)GlobalLock(h);
        if (p) { std::wstring s(p); GlobalUnlock(h); insertAtCursor(s); }
    }
    CloseClipboard();
}

// ---------- 文件 I/O（磁盘 UTF-8，内存 UTF-16） ----------
static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const char* data = s.data();
    int len = (int)s.size();
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        data += 3; len -= 3;   // 去掉 UTF-8 BOM
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, data, len, NULL, 0);
    std::wstring w(n, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, data, len, &w[0], n);
    return w;
}

static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

static bool readFileW(const std::wstring& path, std::string& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.assign((size_t)sz, '\0');
    if (sz > 0) fread(&out[0], 1, (size_t)sz, f);
    fclose(f);
    return true;
}

static bool writeFileW(const std::wstring& path, const std::string& data) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return true;
}

static std::wstring bufferText() {
    std::wstring out;
    Line* p = g_ed.t.Gethead()->next;
    bool first = true;
    while (p != g_ed.t.Gettail()) {
        if (!first) out.push_back(L'\n');
        out.append(p->buf, p->len);
        first = false;
        p = p->next;
    }
    return out;
}

static void updateTitle() {
    std::wstring name = g_ed.filename.empty() ? L"未命名" : g_ed.filename;
    std::wstring title = name + L" - 记事本" + (g_ed.t.Getmodified() ? L" *" : L"");
    SetWindowTextW(g_hwnd, title.c_str());
}

static std::wstring fileDialog(bool save) {
    wchar_t buf[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    return ok ? std::wstring(buf) : std::wstring();
}

static bool saveToPath(const std::wstring& path) {
    if (!writeFileW(path, wideToUtf8(bufferText()))) {
        MessageBoxW(g_hwnd, L"保存失败", L"记事本", MB_OK | MB_ICONERROR);
        return false;
    }
    g_ed.filename = path;
    g_ed.t.MarkDirty(false);
    updateTitle();
    return true;
}

static bool doSave() {
    if (g_ed.filename.empty()) {
        std::wstring p = fileDialog(true);
        if (p.empty()) return false;
        return saveToPath(p);
    }
    return saveToPath(g_ed.filename);
}

static void doSaveAs() {
    std::wstring p = fileDialog(true);
    if (!p.empty()) saveToPath(p);
}

static bool maybeSave() {
    if (!g_ed.t.Getmodified()) return true;
    int r = MessageBoxW(g_hwnd, L"是否保存对文件的更改？", L"记事本", MB_YESNOCANCEL | MB_ICONWARNING);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return doSave();
    return true;
}

static void doNew() {
    if (!maybeSave()) return;
    g_ed.t.clear();
    g_ed.h = History();
    g_ed.cursor = g_ed.anchor = Pos{0, 0};
    g_ed.scrollX = g_ed.scrollY = 0;
    g_ed.filename.clear();
    updateTitle();
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static bool loadFileIntoEditor(const std::wstring& path) {
    std::string bytes;
    if (!readFileW(path, bytes)) return false;
    g_ed.t.clear();
    insertRaw(g_ed.t, {0, 0}, utf8ToWide(bytes));
    g_ed.t.MarkDirty(false);
    g_ed.h = History();
    g_ed.cursor = g_ed.anchor = Pos{0, 0};
    g_ed.scrollX = g_ed.scrollY = 0;
    g_ed.filename = path;
    updateTitle();
    InvalidateRect(g_hwnd, NULL, TRUE);
    return true;
}

static void doOpen() {
    if (!maybeSave()) return;
    std::wstring p = fileDialog(false);
    if (p.empty()) return;
    if (!loadFileIntoEditor(p))
        MessageBoxW(g_hwnd, L"无法打开文件", L"记事本", MB_OK | MB_ICONERROR);
}

// ---------- 查找/替换 ----------
static size_t findSubstr(const std::wstring& hay, const std::wstring& needle, size_t from, bool cs) {
    if (cs) return hay.find(needle, from);
    if (needle.empty()) return from;
    for (size_t i = from; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (size_t k = 0; k < needle.size(); ++k)
            if (std::towlower(hay[i + k]) != std::towlower(needle[k])) { ok = false; break; }
        if (ok) return i;
    }
    return std::wstring::npos;
}

static std::wstring replaceAllString(const std::wstring& text, const std::wstring& q,
                                     const std::wstring& r, bool cs, int& count) {
    std::wstring out;
    out.reserve(text.size());
    size_t i = 0;
    count = 0;
    while (i <= text.size()) {
        size_t pos = findSubstr(text, q, i, cs);
        if (pos == std::wstring::npos) { out.append(text, i, std::wstring::npos); break; }
        out.append(text, i, pos - i);
        out.append(r);
        ++count;
        i = pos + q.size();
    }
    return out;
}

static void doFind() {
    wchar_t wb[512];
    GetWindowTextW(g_hFindEdit, wb, 512);
    std::wstring q = wb;
    if (q.empty()) return;
    bool cs = SendMessageW(g_hCaseCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;

    Pos from = posMax(g_ed.anchor, g_ed.cursor);
    Pos found = findText(g_ed.t, from, q, true, cs);
    if (found.row < 0) {
        MessageBoxW(g_hFindDlg ? g_hFindDlg : g_hwnd, L"找不到", L"查找", MB_OK | MB_ICONINFORMATION);
        return;
    }
    g_ed.anchor = found;
    g_ed.cursor = advancePos(found, q);
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void doReplaceOne() {
    wchar_t wb[512], wr[512];
    GetWindowTextW(g_hFindEdit, wb, 512);
    GetWindowTextW(g_hReplEdit, wr, 512);
    std::wstring q = wb;
    std::wstring r = wr;
    if (q.empty()) return;
    bool cs = SendMessageW(g_hCaseCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;

    std::wstring sel = selectionText();
    if (!sel.empty() && (cs ? sel == q : wstrEqCI(sel, q))) {
        Pos a = posMin(g_ed.anchor, g_ed.cursor), b = posMax(g_ed.anchor, g_ed.cursor);
        Change c = replaceRange(g_ed.t, a, b, r);
        g_ed.h.record(c);
        g_ed.cursor = g_ed.anchor = c.caretAfter;
        ensureVisible(g_lastVisRows, g_lastAvailW);
        InvalidateRect(g_hwnd, NULL, TRUE);
    }
    doFind();
}

static void doReplaceAll() {
    wchar_t wb[512], wr[512];
    GetWindowTextW(g_hFindEdit, wb, 512);
    GetWindowTextW(g_hReplEdit, wr, 512);
    std::wstring q = wb;
    std::wstring r = wr;
    if (q.empty()) return;
    bool cs = SendMessageW(g_hCaseCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;

    int count = 0;
    std::wstring before = bufferText();
    std::wstring after = replaceAllString(before, q, r, cs, count);

    if (count == 0) {
        MessageBoxW(g_hFindDlg, L"未找到匹配项", L"替换", MB_OK | MB_ICONINFORMATION);
        return;
    }

    // 单个 Change 表示“整篇替换”，撤销一次即可全部还原
    int lc = g_ed.t.Getlinecount();
    Line* last = Lineat(g_ed.t, lc - 1);
    Pos endPos{lc - 1, last->len};

    Change c = replaceRange(g_ed.t, {0, 0}, endPos, after);
    c.caretBefore = g_ed.cursor;
    g_ed.h.record(c);

    g_ed.cursor = g_ed.anchor = Pos{0, 0};
    g_ed.scrollX = g_ed.scrollY = 0;
    ensureVisible(g_lastVisRows, g_lastAvailW);
    InvalidateRect(g_hwnd, NULL, TRUE);
    updateTitle();
    MessageBoxW(g_hFindDlg, (L"替换完成，共 " + std::to_wstring(count) + L" 处").c_str(),
                L"替换", MB_OK | MB_ICONINFORMATION);
}

// ---------- 滚动 / 光标定位 ----------
static void ensureVisible(int visRows, int availW) {
    if (g_ed.cursor.row < g_ed.scrollY) g_ed.scrollY = g_ed.cursor.row;
    if (g_ed.cursor.row >= g_ed.scrollY + visRows) g_ed.scrollY = g_ed.cursor.row - visRows + 1;

    Line* ln = Lineat(g_ed.t, g_ed.cursor.row);
    if (g_ed.cursor.col < g_ed.scrollX) {
        g_ed.scrollX = g_ed.cursor.col;
    } else {
        while (g_ed.scrollX < g_ed.cursor.col && colPixels(ln, g_ed.scrollX, g_ed.cursor.col) >= availW)
            ++g_ed.scrollX;
    }
    if (g_ed.scrollY < 0) g_ed.scrollY = 0;
    if (g_ed.scrollX < 0) g_ed.scrollX = 0;
}

static void updateScrollbars(HWND hwnd, int visRows, int availW) {
    int lc = g_ed.t.Getlinecount();
    int maxCol = maxLineLen();
    int visCols = availW / g_charW; if (visCols < 1) visCols = 1;

    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = lc > 0 ? lc - 1 : 0;
    si.nPage = (UINT)visRows;
    si.nPos = g_ed.scrollY;
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);

    si.nMax = maxCol;
    si.nPage = (UINT)visCols;
    si.nPos = g_ed.scrollX;
    SetScrollInfo(hwnd, SB_HORZ, &si, TRUE);

    g_lastVisRows = visRows;
    g_lastAvailW = availW;

    int maxY = lc - visRows; if (maxY < 0) maxY = 0;
    if (g_ed.scrollY > maxY) g_ed.scrollY = maxY;
    int maxX = maxCol - visCols + 1; if (maxX < 0) maxX = 0;
    if (g_ed.scrollX > maxX) g_ed.scrollX = maxX;
}

static void onScroll(int bar, WORD code) {
    int* p = (bar == SB_VERT) ? &g_ed.scrollY : &g_ed.scrollX;
    int page = (bar == SB_VERT) ? g_lastVisRows : (g_lastAvailW / g_charW);
    if (page < 1) page = 1;
    switch (code) {
        case SB_LINEUP:   *p -= 1; break;
        case SB_LINEDOWN: *p += 1; break;
        case SB_PAGEUP:   *p -= page; break;
        case SB_PAGEDOWN: *p += page; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO si = {};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            GetScrollInfo(g_hwnd, bar, &si);
            *p = si.nTrackPos;
            break;
        }
        default: return;
    }
    if (*p < 0) *p = 0;
    SetScrollPos(g_hwnd, bar, *p, TRUE);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static Pos posFromPoint(int x, int y) {
    int lc = g_ed.t.Getlinecount();
    int row = g_ed.scrollY + (y - Y_MARGIN) / g_lineH;
    if (row < 0) row = 0;
    if (row >= lc) row = lc - 1;
    Line* ln = Lineat(g_ed.t, row);

    int col = g_ed.scrollX;
    int px = X_MARGIN;
    while (col < ln->len) {
        int cw = charCols(ln->buf[col]) * g_charW;
        if (x < px + cw) {
            if (x >= px + cw / 2) ++col;   // 点在全角字符右半 → 光标在其后
            break;
        }
        px += cw;
        ++col;
    }
    return Pos{row, col};
}

// ---------- 渲染 ----------
static void render(HWND hwnd, HDC hdc, const RECT& rc) {
    SelectObject(hdc, g_font);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    g_lineH = tm.tmHeight + tm.tmExternalLeading;
    SIZE sz;
    GetTextExtentPoint32W(hdc, L"W", 1, &sz);   // ASCII 字符宽（全角按 2 倍算）
    g_charW = sz.cx; if (g_charW < 1) g_charW = 1;

    int textBottom = rc.bottom - STATUS_H;
    int visRows = (textBottom - Y_MARGIN) / g_lineH;
    int availW = rc.right - X_MARGIN;
    if (visRows < 1) visRows = 1;
    if (availW < g_charW) availW = g_charW;

    ensureVisible(visRows, availW);
    updateScrollbars(hwnd, visRows, availW);

    int lineCount = g_ed.t.Getlinecount();
    Pos selA = posMin(g_ed.anchor, g_ed.cursor);
    Pos selB = posMax(g_ed.anchor, g_ed.cursor);
    bool hasSel = !posEq(g_ed.anchor, g_ed.cursor);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));

    for (int i = 0; i < visRows; ++i) {
        int row = g_ed.scrollY + i;
        if (row >= lineCount) break;
        Line* ln = Lineat(g_ed.t, row);
        int y = Y_MARGIN + i * g_lineH;

        int vs = g_ed.scrollX; if (vs > ln->len) vs = ln->len;
        int ve = vs, w = 0;
        while (ve < ln->len) {
            int cw = charCols(ln->buf[ve]) * g_charW;
            if (w + cw > availW) break;
            w += cw;
            ++ve;
        }
        int x = X_MARGIN;
        if (ve > vs) TextOutW(hdc, x, y, ln->buf + vs, ve - vs);

        if (hasSel && row >= selA.row && row <= selB.row) {
            int cs = (row == selA.row) ? selA.col : 0;
            int ce = (row == selB.row) ? selB.col : ln->len;
            int hs = cs > vs ? cs : vs;
            int he = ce < ve ? ce : ve;
            if (he > hs) {
                int x1 = x + colPixels(ln, vs, hs);
                int x2 = x + colPixels(ln, vs, he);
                RECT hr{x1, y, x2, y + g_lineH};
                FillRect(hdc, &hr, (HBRUSH)(COLOR_HIGHLIGHT + 1));
                SetBkColor(hdc, GetSysColor(COLOR_HIGHLIGHT));
                SetTextColor(hdc, GetSysColor(COLOR_HIGHLIGHTTEXT));
                SetBkMode(hdc, OPAQUE);
                TextOutW(hdc, x1, y, ln->buf + hs, he - hs);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            }
        }
    }

    // 光标
    {
        int cy = Y_MARGIN + (g_ed.cursor.row - g_ed.scrollY) * g_lineH;
        int cx = X_MARGIN + colPixels(Lineat(g_ed.t, g_ed.cursor.row), g_ed.scrollX, g_ed.cursor.col);
        RECT cr{cx, cy, cx + 2, cy + g_lineH};
        FillRect(hdc, &cr, (HBRUSH)GetStockObject(BLACK_BRUSH));
    }

    // 状态栏
    SetBkMode(hdc, TRANSPARENT);
    RECT sr{rc.left, textBottom, rc.right, textBottom + 1};
    FillRect(hdc, &sr, (HBRUSH)GetStockObject(GRAY_BRUSH));
    SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
    std::wstring st = L"行 " + std::to_wstring(g_ed.cursor.row + 1) + L", 列 "
        + std::to_wstring(g_ed.cursor.col + 1) + L"      共 " + std::to_wstring(lineCount) + L" 行"
        + (g_ed.t.Getmodified() ? L"  [已修改]" : L"");
    TextOutW(hdc, X_MARGIN, textBottom + 4, st.c_str(), (int)st.size());
}

// ---------- 查找/替换对话框 ----------
static void createFindDialog(bool replace) {
    if (g_hFindDlg) { SetForegroundWindow(g_hFindDlg); return; }

    g_hFindDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"MiniEditorFindDlg",
        replace ? L"替换" : L"查找",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, 390, replace ? 165 : 110,
        g_hwnd, NULL, g_hInst, NULL);

    HFONT dlgFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    CreateWindowExW(0, L"STATIC", L"查找内容(&N):", WS_CHILD | WS_VISIBLE,
        10, 14, 75, 18, g_hFindDlg, (HMENU)IDC_LBL_FIND, g_hInst, NULL);
    g_hFindEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 90, 11, 200, 22, g_hFindDlg, (HMENU)IDC_FIND_EDIT, g_hInst, NULL);
    g_hCaseCheck = CreateWindowExW(0, L"BUTTON", L"区分大小写(&C)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        90, replace ? 74 : 40, 130, 18, g_hFindDlg, (HMENU)IDC_CASE, g_hInst, NULL);
    CreateWindowExW(0, L"BUTTON", L"查找下一个(&F)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        300, 10, 84, 24, g_hFindDlg, (HMENU)IDC_FIND_NEXT, g_hInst, NULL);
    CreateWindowExW(0, L"BUTTON", L"取消",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        300, 40, 84, 24, g_hFindDlg, (HMENU)IDC_CANCEL, g_hInst, NULL);

    if (replace) {
        g_hReplEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP, 90, 40, 200, 22, g_hFindDlg, (HMENU)IDC_REPL_EDIT, g_hInst, NULL);
        CreateWindowExW(0, L"STATIC", L"替换为(&P):", WS_CHILD | WS_VISIBLE,
            10, 43, 75, 18, g_hFindDlg, (HMENU)IDC_LBL_REPL, g_hInst, NULL);
        CreateWindowExW(0, L"BUTTON", L"替换(&R)",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            300, 70, 84, 24, g_hFindDlg, (HMENU)IDC_REPLACE, g_hInst, NULL);
        CreateWindowExW(0, L"BUTTON", L"全部替换(&A)",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            300, 100, 84, 24, g_hFindDlg, (HMENU)IDC_REPLACE_ALL, g_hInst, NULL);
    } else {
        g_hReplEdit = NULL;
    }

    EnumChildWindows(g_hFindDlg, [](HWND c, LPARAM lp) -> BOOL {
        SendMessageW(c, WM_SETFONT, (WPARAM)lp, TRUE);
        return TRUE;
    }, (LPARAM)dlgFont);

    ShowWindow(g_hFindDlg, SW_SHOW);
    UpdateWindow(g_hFindDlg);
    SetFocus(g_hFindEdit);
}

static LRESULT CALLBACK FindDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (msg) {
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_FIND_NEXT:   doFind(); return 0;
                case IDC_REPLACE:     doReplaceOne(); return 0;
                case IDC_REPLACE_ALL: doReplaceAll(); return 0;
                case IDC_CANCEL:      DestroyWindow(hwnd); g_hFindDlg = NULL; return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd); g_hFindDlg = NULL; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------- 主窗口过程 ----------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            render(hwnd, hdc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;

        case WM_VSCROLL: onScroll(SB_VERT, LOWORD(wp)); return 0;
        case WM_HSCROLL: onScroll(SB_HORZ, LOWORD(wp)); return 0;

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
            g_ed.scrollY -= delta * 3;
            if (g_ed.scrollY < 0) g_ed.scrollY = 0;
            SetScrollPos(hwnd, SB_VERT, g_ed.scrollY, TRUE);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            Pos p = posFromPoint((int)(short)LOWORD(lp), (int)(short)HIWORD(lp));
            g_ed.anchor = g_ed.cursor = p;
            SetCapture(hwnd);
            ensureVisible(g_lastVisRows, g_lastAvailW);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (wp & MK_LBUTTON) {
                Pos p = posFromPoint((int)(short)LOWORD(lp), (int)(short)HIWORD(lp));
                g_ed.cursor = p;
                ensureVisible(g_lastVisRows, g_lastAvailW);
                InvalidateRect(hwnd, NULL, TRUE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            ReleaseCapture();
            return 0;

        case WM_CHAR: {
            WCHAR ch = (WCHAR)wp;
            if (ch == '\t') { insertAtCursor(L"    "); return 0; }
            if (ch == '\r') return 0;            // 回车在 WM_KEYDOWN 处理
            if (ch < 0x20) return 0;             // 其它控制字符
            insertAtCursor(std::wstring(1, ch)); // 直接插入（含中文）
            return 0;
        }

        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (ctrl) {
                switch (wp) {
                    case 'Z': undoAction(); break;
                    case 'Y': redoAction(); break;
                    case 'S': doSave(); break;
                    case 'O': doOpen(); break;
                    case 'N': doNew(); break;
                    case 'F': createFindDialog(false); break;
                    case 'H': createFindDialog(true); break;
                    case 'A': selectAll(); break;
                    case 'C': copySelection(); break;
                    case 'X': cutSelection(); break;
                    case 'V': pasteClipboard(); break;
                }
                return 0;
            }

            switch (wp) {
                case VK_LEFT:   moveCursorTo(g_ed.cursor.col > 0
                                    ? Pos{g_ed.cursor.row, g_ed.cursor.col - 1}
                                    : (g_ed.cursor.row > 0 ? Pos{g_ed.cursor.row - 1, Lineat(g_ed.t, g_ed.cursor.row - 1)->len} : g_ed.cursor),
                                    shift); break;
                case VK_RIGHT:  { Line* ln = Lineat(g_ed.t, g_ed.cursor.row);
                                  moveCursorTo(g_ed.cursor.col < ln->len
                                    ? Pos{g_ed.cursor.row, g_ed.cursor.col + 1}
                                    : (g_ed.cursor.row + 1 < g_ed.t.Getlinecount() ? Pos{g_ed.cursor.row + 1, 0} : g_ed.cursor),
                                    shift); break; }
                case VK_UP:     moveCursorTo(Pos{g_ed.cursor.row - 1, g_ed.cursor.col}, shift); break;
                case VK_DOWN:   moveCursorTo(Pos{g_ed.cursor.row + 1, g_ed.cursor.col}, shift); break;
                case VK_HOME:   moveCursorTo(Pos{g_ed.cursor.row, 0}, shift); break;
                case VK_END:    moveCursorTo(Pos{g_ed.cursor.row, Lineat(g_ed.t, g_ed.cursor.row)->len}, shift); break;
                case VK_PRIOR:  moveCursorTo(Pos{g_ed.cursor.row - g_lastVisRows, g_ed.cursor.col}, shift); break;
                case VK_NEXT:   moveCursorTo(Pos{g_ed.cursor.row + g_lastVisRows, g_ed.cursor.col}, shift); break;
                case VK_BACK:   deleteAtCursor(false); break;
                case VK_DELETE: deleteAtCursor(true); break;
                case VK_RETURN: insertAtCursor(L"\n"); break;
            }
            return 0;
        }

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDM_NEW:       doNew(); break;
                case IDM_OPEN:      doOpen(); break;
                case IDM_SAVE:      doSave(); break;
                case IDM_SAVEAS:    doSaveAs(); break;
                case IDM_EXIT:      SendMessageW(hwnd, WM_CLOSE, 0, 0); break;
                case IDM_UNDO:      undoAction(); break;
                case IDM_REDO:      redoAction(); break;
                case IDM_CUT:       cutSelection(); break;
                case IDM_COPY:      copySelection(); break;
                case IDM_PASTE:     pasteClipboard(); break;
                case IDM_SELECTALL: selectAll(); break;
                case IDM_FIND:      createFindDialog(false); break;
                case IDM_REPLACE:   createFindDialog(true); break;
            }
            return 0;

        case WM_CLOSE:
            if (maybeSave()) DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (g_hFindDlg) { DestroyWindow(g_hFindDlg); g_hFindDlg = NULL; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------- 入口 ----------
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInst = hInst;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_IBEAM);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"MiniEditorMain";
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    RegisterClassExW(&wc);

    WNDCLASSEXW dc = {};
    dc.cbSize = sizeof(dc);
    dc.lpfnWndProc = FindDlgProc;
    dc.hInstance = hInst;
    dc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    dc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    dc.lpszClassName = L"MiniEditorFindDlg";
    RegisterClassExW(&dc);

    HMENU fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_STRING, IDM_NEW,    L"新建(&N)\tCtrl+N");
    AppendMenuW(fileMenu, MF_STRING, IDM_OPEN,   L"打开(&O)...\tCtrl+O");
    AppendMenuW(fileMenu, MF_STRING, IDM_SAVE,   L"保存(&S)\tCtrl+S");
    AppendMenuW(fileMenu, MF_STRING, IDM_SAVEAS, L"另存为(&A)...");
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(fileMenu, MF_STRING, IDM_EXIT,   L"退出(&X)");

    HMENU editMenu = CreatePopupMenu();
    AppendMenuW(editMenu, MF_STRING, IDM_UNDO,      L"撤销(&U)\tCtrl+Z");
    AppendMenuW(editMenu, MF_STRING, IDM_REDO,      L"重做(&R)\tCtrl+Y");
    AppendMenuW(editMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(editMenu, MF_STRING, IDM_CUT,       L"剪切(&T)\tCtrl+X");
    AppendMenuW(editMenu, MF_STRING, IDM_COPY,      L"复制(&C)\tCtrl+C");
    AppendMenuW(editMenu, MF_STRING, IDM_PASTE,     L"粘贴(&P)\tCtrl+V");
    AppendMenuW(editMenu, MF_STRING, IDM_SELECTALL, L"全选(&A)\tCtrl+A");
    AppendMenuW(editMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(editMenu, MF_STRING, IDM_FIND,    L"查找(&F)...\tCtrl+F");
    AppendMenuW(editMenu, MF_STRING, IDM_REPLACE, L"替换(&H)...\tCtrl+H");

    HMENU menu = CreateMenu();
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)fileMenu, L"文件(&F)");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)editMenu, L"编辑(&E)");

    g_hwnd = CreateWindowExW(0, L"MiniEditorMain", L"记事本 - 未命名",
        WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 600,
        NULL, menu, hInst, NULL);

    // 等宽 CJK 字体：ASCII 1 列，中文 2 列
    g_font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, L"NSimSun");

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (g_hFindDlg && IsDialogMessageW(g_hFindDlg, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
