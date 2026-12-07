#pragma once
#include "index_reader.hpp"
#include "dynarray.hpp"
#include "sort.hpp"
#include "porter.hpp"
#include <string>
#include <vector>
#include <cctype>

// Синтаксис ЛР5: пробел/&& = AND, || = OR, ! = NOT, скобки.
// Без STL-контейнеров для постингов (DynArray). std::string/vector — только лексер.

enum QKind { QK_TERM, QK_AND, QK_OR, QK_NOT, QK_LP, QK_RP, QK_END };

struct QTok {
    QKind kind;
    std::string text;
};

inline bool is_term_char(unsigned char c) {
    return std::isalnum(c) || c == '\'' || c == '-' || c == '_' || c == '.';
}

inline void lex_query(const std::string& q, std::vector<QTok>& out) {
    out.clear();
    size_t i = 0, n = q.size();
    while (i < n) {
        while (i < n && std::isspace((unsigned char)q[i])) ++i;
        if (i >= n) break;

        if (q[i] == '(') { out.push_back({QK_LP, "("}); ++i; continue; }
        if (q[i] == ')') { out.push_back({QK_RP, ")"}); ++i; continue; }
        if (q[i] == '!') { out.push_back({QK_NOT, "!"}); ++i; continue; }

        // &&
        if (q[i] == '&' && i + 1 < n && q[i + 1] == '&') {
            out.push_back({QK_AND, "&&"});
            i += 2;
            continue;
        }
        // ||
        if (q[i] == '|' && i + 1 < n && q[i + 1] == '|') {
            out.push_back({QK_OR, "||"});
            i += 2;
            continue;
        }

        // одиночный & или | — тоже AND/OR (толерантность)
        if (q[i] == '&') { out.push_back({QK_AND, "&"}); ++i; continue; }
        if (q[i] == '|') { out.push_back({QK_OR, "|"}); ++i; continue; }

        if (is_term_char((unsigned char)q[i])) {
            size_t j = i;
            while (j < n && is_term_char((unsigned char)q[j])) ++j;
            std::string w = q.substr(i, j - i);
            i = j;
            for (char& c : w) c = (char)std::tolower((unsigned char)c);
            // слова-операторы на английском — на всякий случай
            if (w == "and") out.push_back({QK_AND, w});
            else if (w == "or") out.push_back({QK_OR, w});
            else if (w == "not") out.push_back({QK_NOT, w});
            else out.push_back({QK_TERM, w});
            continue;
        }
        // неизвестный символ — пропускаем (толерантность)
        ++i;
    }
    out.push_back({QK_END, ""});
}

// Вставить неявный AND между «значимыми» кусками: TERM/RP и TERM/LP/NOT
inline void insert_implicit_and(std::vector<QTok>& toks) {
    std::vector<QTok> n;
    n.reserve(toks.size() * 2);
    for (size_t i = 0; i < toks.size(); ++i) {
        if (!n.empty()) {
            QKind prev = n.back().kind;
            QKind now = toks[i].kind;
            bool left = (prev == QK_TERM || prev == QK_RP);
            bool right = (now == QK_TERM || now == QK_LP || now == QK_NOT);
            if (left && right) n.push_back({QK_AND, "&&"});
        }
        n.push_back(toks[i]);
    }
    toks.swap(n);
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
    std::vector<QTok> toks;
    size_t pos = 0;
    std::string err;

    const QTok& cur() const { return toks[pos]; }
    void adv() { if (pos + 1 < toks.size()) ++pos; }

    void term_postings(const std::string& raw, DynArray<uint32_t>& out) {
        std::string stem = porter_stem(raw);
        int ti = idx->find_term(stem.c_str());
        idx->get_postings(ti, out);
    }

    bool parse_primary(DynArray<uint32_t>& out) {
        if (cur().kind == QK_LP) {
            adv();
            if (!parse_or(out)) return false;
            if (cur().kind != QK_RP) { err = "expected ')'"; return false; }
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
            std::string t = cur().text;
            adv();
            term_postings(t, out);
            return true;
        }
        err = "expected term, '!' or '('";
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

    bool eval(const std::string& q, DynArray<uint32_t>& out) {
        err.clear();
        lex_query(q, toks);
        insert_implicit_and(toks);
        pos = 0;
        out.clear();
        if (cur().kind == QK_END) return true;
        if (!parse_or(out)) return false;
        if (cur().kind != QK_END) { err = "trailing tokens"; return false; }
        return true;
    }
};