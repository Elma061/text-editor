#pragma once
#include "line.h"
struct Pos { int row; int col; };   // row: 0-based 行号; col: 0..len 字节偏移

//文本容器
class TextBuffer {
    Line* head_;      // 哨兵头（head_->next 为第 0 行）
    Line* tail_;      // 哨兵尾（tail_->prev 为最后一行）
    int   lineCount_ = 0;
    long long charCount_ = 0;   // 所有行 len 之和（不含换行符）
    bool  modified_ = false;
    Line* cachedLine_ = nullptr;  // 行定位缓存
    int   cachedRow_ = -1;

    public:
        TextBuffer();                                   // 建哨兵 + 一个空行
        ~TextBuffer();                                  // 释放全部行
        TextBuffer(const TextBuffer&) = delete;          // 禁止浅拷贝
        TextBuffer& operator=(const TextBuffer&) = delete;

        Line* Gethead(){
            return head_;
        }
        Line* Gettail(){
            return tail_;
        }
        int Getlinecount(){
            return lineCount_;
        }
        long long Getcharcount(){
            return charCount_;
        }
        bool Getmodified(){
            return modified_;
        }
        void MarkDirty(bool v = true){
            modified_ = v;
        }
        void AddLineCount(int d){
            lineCount_ += d;
        }
        void AddCharCount(long long d){
            charCount_ += d;
        }
        void InvalidateCache(){
            cachedLine_ = nullptr;
            cachedRow_ = -1;
        }
        void clear();                       // 清空为单个空行，重置计数与修改标记
};

Line* Lineat(TextBuffer& t,int row);
