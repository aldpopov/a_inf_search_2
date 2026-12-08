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
        while (q[i] && std::isspace((unsigned char)q[i])) ++i;
        if (!q[i]) break;

        QTok t;
        if (q[i] == '(') { t.kind = QK_LP; ++i; out.push_back(t); continue; }
        if (q[i] == ')') { t.kind = QK_RP; ++i; out.push_back(t); continue; }
        if (q[i] == '!') { t.kind = QK_NOT; ++i; out.push_back(t); continue; }
        if (q[i] == '&' && q[i + 1] == '&') { t.kind = QK_AND; i += 2; out.push_back(t); continue; }
        if (q[i] == '|' && q[i + 1] == '|') { t.kind = QK_OR; i += 2; out.push_back(t); continue; }
        if (q[i] == '&') { t.kind = QK_AND; ++i; out.push_back(t); continue; }
        if (q[i] == '|') { t.kind = QK_OR; ++i; out.push_back(t); continue; }

        if (is_term_char((unsigned char)q[i])) {
            size_t n = 0;
            while (q[i] && is_term_char((unsigned char)q[i]) && n + 1 < sizeof(t.text)) {
                t.text[n++] = (char)std::tolower((unsigned char)q[i++]);
            }
            t.text[n] = '\0';
            if (std::strcmp(t.text, "and") == 0) t.kind = QK_AND;
            else if (std::strcmp(t.text, "or") == 0) t.kind = QK_OR;
            else if (std::strcmp(t.text, "not") == 0) t.kind = QK_NOT;
            else t.kind = QK_TERM;
            out.push_back(t);
            continue;
        }
        ++i;
    }
    QTok end;
    end.kind = QK_END;
    out.push_back(end);
}

inline void insert_implicit_and(DynArray<QTok>& toks) {
    DynArray<QTok> n;
    for (size_t i = 0; i < toks.size(); ++i) {
        if (!n.empty()) {
            QKind prev = n[n.size() - 1].kind;
            QKind now = toks[i].kind;
            bool left = (prev == QK_TERM || prev == QK_RP);
            bool right = (now == QK_TERM || now == QK_LP || now == QK_NOT);
            if (left && right) {
                QTok a;
                a.kind = QK_AND;
                n.push_back(a);
            }
        }
        n.push_back(toks[i]);
    }
    toks = static_cast<DynArray<QTok>&&>(n);
}

inline void intersect_sorted(const DynArray<uint32_t>& a,
                             const DynArray<uint32_t>& b,
                             DynArray<uint32_t>& out) {
    out.clear();
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) { out.push_back(a[i]); ++i; ++j; }
        else if (a[i] < b[j]) ++i;
        else ++j;
    }
}

inline void unite_sorted(const DynArray<uint32_t>& a,
                         const DynArray<uint32_t>& b,
                         DynArray<uint32_t>& out) {
    out.clear();
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) { out.push_back(a[i]); ++i; ++j; }
        else if (a[i] < b[j]) out.push_back(a[i++]);
        else out.push_back(b[j++]);
    }
    while (i < a.size()) out.push_back(a[i++]);
    while (j < b.size()) out.push_back(b[j++]);
}

inline void difference_sorted(const DynArray<uint32_t>& a,
                              const DynArray<uint32_t>& b,
                              DynArray<uint32_t>& out) {
    out.clear();
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) { ++i; ++j; }
        else if (a[i] < b[j]) out.push_back(a[i++]);
        else ++j;
    }
    while (i < a.size()) out.push_back(a[i++]);
}

struct QueryEngine {
    IndexReader* idx = nullptr;
    DynArray<QTok> toks;
    size_t pos = 0;
    char err[64];

    QueryEngine() { err[0] = '\0'; }

    const QTok& cur() const { return toks[pos]; }
    void adv() { if (pos + 1 < toks.size()) ++pos; }

    void term_postings(const char* raw, DynArray<uint32_t>& out) {
        char stem[256];
        porter_stem_buf(raw, stem, sizeof(stem));
        int ti = idx->find_term(stem);
        idx->get_postings(ti, out);
    }

    bool parse_primary(DynArray<uint32_t>& out) {
        if (cur().kind == QK_LP) {
            adv();
            if (!parse_or(out)) return false;
            if (cur().kind != QK_RP) {
                std::strcpy(err, "expected ')'");
                return false;
            }
            adv();
            return true;
        }
        if (cur().kind == QK_NOT) {
            adv();
            DynArray<uint32_t> inner;
            if (!parse_primary(inner)) return false;
            DynArray<uint32_t> universe;
            universe.reserve(idx->n_docs());
            for (uint32_t d = 0; d < idx->n_docs(); ++d) universe.push_back(d);
            difference_sorted(universe, inner, out);
            return true;
        }
        if (cur().kind == QK_TERM) {
            char tbuf[128];
            std::strcpy(tbuf, cur().text);
            adv();
            term_postings(tbuf, out);
            return true;
        }
        std::strcpy(err, "expected term/!/(");
        return false;
    }

    bool parse_and(DynArray<uint32_t>& out) {
        if (!parse_primary(out)) return false;
        while (cur().kind == QK_AND) {
            adv();
            DynArray<uint32_t> rhs, tmp;
            if (!parse_primary(rhs)) return false;
            intersect_sorted(out, rhs, tmp);
            out = static_cast<DynArray<uint32_t>&&>(tmp);
        }
        return true;
    }

    bool parse_or(DynArray<uint32_t>& out) {
        if (!parse_and(out)) return false;
        while (cur().kind == QK_OR) {
            adv();
            DynArray<uint32_t> rhs, tmp;
            if (!parse_and(rhs)) return false;
            unite_sorted(out, rhs, tmp);
            out = static_cast<DynArray<uint32_t>&&>(tmp);
        }
        return true;
    }

    bool eval(const char* q, DynArray<uint32_t>& out) {
        err[0] = '\0';
        lex_query(q, toks);
        insert_implicit_and(toks);
        pos = 0;
        out.clear();
        if (cur().kind == QK_END) return true;
        if (!parse_or(out)) return false;
        if (cur().kind != QK_END) {
            std::strcpy(err, "trailing tokens");
            return false;
        }
        return true;
    }
};