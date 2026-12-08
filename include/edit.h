#pragma once
#include <string>
#include "change.h"

// 高层编辑操作：直接修改缓冲区，并返回对应的撤销记录 Change。
// 若 removed 与 inserted 均为空，说明是无操作（如文件末尾按 Del），调用方可据此忽略。

Change insertText   (TextBuffer& t, Pos pos, const std::wstring& s);  // 在 pos 插入 s
Change deleteRange  (TextBuffer& t, Pos a, Pos b);                   // 删除 [a, b)
Change replaceRange (TextBuffer& t, Pos a, Pos b, const std::wstring& s); // 用 s 替换 [a, b)
Change insertNewline(TextBuffer& t, Pos pos);                        // 等价 insertText(pos, "\n")
Change joinLines    (TextBuffer& t, int row);                        // 合并 row 与 row+1（删除中间换行）
Change delForward   (TextBuffer& t, Pos pos);                        // Del 键：删光标右侧一字符（行尾则删换行）
Change delBackward  (TextBuffer& t, Pos pos);                        // Backspace：删光标左侧一字符（行首则删上一换行）

// 从 from 起查找 query（不跨行）。wrap 为真时搜到末尾后从头继续。
// 找到返回匹配起点，否则返回 {-1,0}。
Pos findText(TextBuffer& t, Pos from, const std::wstring& query, bool wrap, bool caseSensitive);
