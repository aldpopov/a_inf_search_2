#pragma once
#include "index_reader.hpp"
#include "dynarray.hpp"
#include "porter.hpp"
#include <cctype>
#include <cstring>

// Синтаксис ЛР5: пробел/&& = AND, || = OR, ! = NOT, скобки.
// Без STL: постинги и лексемы — DynArray / char[].

enum QKind { QK_TERM, QK_AND, QK_OR, QK_NOT, QK_LP, QK_RP, QK_END };

struct QTok {
    QKind kind;
    char text[128];
    QTok() : kind(QK_END) { text[0] = '\0'; }
};

inline bool is_term_char(unsigned char c) {
    return std::isalnum(c) || c == '\'' || c == '-' || c == '_' || c == '.';
}

inline void lex_query(const char* q, DynArray<QTok>& out) {
    out.clear();
    if (!q) q = "";
    size_t i = 0;
    while (q[i]) {
  ... [truncated]