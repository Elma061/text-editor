#include "records.h"
#include "raws.h"

static Change emptyChange() {
    return Change{{0, 0}, L"", L"", {0, 0}, {0, 0}, false};
}

void History::record(Change c) {
    if (c.removed.empty() && c.inserted.empty()) return;  // 忽略无操作
    undo_.push(c);
    redo_ = std::stack<Change>();   // 新编辑使重做栈失效，清空
}

bool History::canUndo() const { return !undo_.empty(); }
bool History::canRedo() const { return !redo_.empty(); }

Change History::undo(TextBuffer& t) {
    if (undo_.empty()) return emptyChange();
    Change c = undo_.top();
    undo_.pop();

    // 删除本次插入的文本：[start, caretAfter) 正是 inserted
    if (!c.inserted.empty()) eraseRaw(t, c.start, c.caretAfter);
    // 恢复本次删除的文本
    if (!c.removed.empty()) insertRaw(t, c.start, c.removed);

    t.MarkDirty(c.modifiedBefore);
    t.InvalidateCache();
    redo_.push(c);   // 撤销后把该编辑压入重做栈
    return c;
}

Change History::redo(TextBuffer& t) {
    if (redo_.empty()) return emptyChange();
    Change c = redo_.top();
    redo_.pop();

    // 重新删除 removed：[start, start+removed)
    if (!c.removed.empty()) eraseRaw(t, c.start, advancePos(c.start, c.removed));
    // 重新插入 inserted
    if (!c.inserted.empty()) insertRaw(t, c.start, c.inserted);

    t.MarkDirty(true);   // 重做后必然回到"已修改"状态
    t.InvalidateCache();
    undo_.push(c);       // 重做后把该编辑压回撤销栈
    return c;
}
