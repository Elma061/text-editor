#include "textbuffer.h"

TextBuffer::TextBuffer() {
    head_ = lineNew();
    tail_ = lineNew();
    Line* first = lineNew();          // 第 0 行（初始为空）
    head_->next = first;  first->prev = head_;
    first->next = tail_;  tail_->prev = first;
    lineCount_ = 1;
    charCount_ = 0;
}

TextBuffer::~TextBuffer() {
    Line* p = head_;
    while (p) {
        Line* nxt = p->next;
        lineFree(p);
        p = nxt;
    }
}

Line* Lineat(TextBuffer& t,int row){
    Line* p = t.Gethead()->next;      // 第 0 行
    for (int i = 0; i < row; ++i) p = p->next;
    return p;
}

void TextBuffer::clear() {
    Line* p = head_->next;
    while (p != tail_) {
        Line* nxt = p->next;
        lineFree(p);
        p = nxt;
    }
    Line* first = lineNew();          // 重建第 0 行（空）
    head_->next = first;  first->prev = head_;
    first->next = tail_;  tail_->prev = first;
    lineCount_ = 1;
    charCount_ = 0;
    modified_ = false;
    InvalidateCache();
}
