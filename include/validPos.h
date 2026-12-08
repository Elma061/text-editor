#pragma once
#include "textbuffer.h"
inline bool validPos(TextBuffer& t ,Pos p) {
    return p.row >= 0 && p.row < t.Getlinecount() && p.col >= 0 && p.col <= Lineat(t,p.row)->len;
}
