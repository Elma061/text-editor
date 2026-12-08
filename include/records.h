#pragma once
#include <stack>
#include "change.h"

// 撤销/重做历史：双栈实现（undo_ + redo_）。
// 编辑函数返回 Change，调用方用 record() 登记。
class History {
    std::stack<Change> undo_;   // 撤销栈
    std::stack<Change> redo_;   // 重做栈
public:
    void record(Change c);              // 入 undo 栈（无操作忽略），清空 redo 栈
    bool canUndo() const;
    bool canRedo() const;
    Change undo(TextBuffer& t);         // 撤销并返回被撤销的编辑；栈空返回空 Change
    Change redo(TextBuffer& t);         // 重做并返回该编辑；栈空返回空 Change
};
