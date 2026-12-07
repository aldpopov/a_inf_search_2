#include "index_reader.hpp"
#include "tokenizer.hpp"
#include "porter.hpp"
#include "dynarray.hpp"
#include "sort.hpp"

#include <iostream>
#include <string>
#include <vector>
#include <cctype>

// Булев парсер: OR < AND < NOT, скобки. Термы стеммятся как при индексации.

enum TokKind { TK_TERM, TK_AND, TK_OR, TK_NOT, TK_LP, TK_RP, TK_END };

struct QTok {
    TokKind kind;
    std::string text;
};

static void lex(const std::string& q, std::vector<QTok>& out) {
    out.clear();
    size_t i = 0, n = q.size();
    auto is_word = [](unsigned char c) {
        return std::isalnum(c) || c == '\'' || c == '-' || c == '_' || c == '.';
    };
    while (i < n) {
        while (i < n && std::isspace((unsigned char)q[i])) ++i;
        if (i >= n) break;
        if (q[i] == '(') { out.push_back({TK_LP, "("}); ++i; continue; }
        if (q[i] == ')') { out.push_back({TK_RP, ")"}); ++i; continue; }
        size_t j = i;
        while (j < n && is_word((unsigned char)q[j])) ++j;
        std::string w = q.substr(i, j - i);
        i = j;
        std::string low;
        low.reserve(w.size());
        for (char c : w) low.push_back((char)std::tolower((unsigned char)c));
        if (low == "and") out.push_back({TK_AND, low});
        else if (low == "or") out.push_back({TK_OR, low});
        else if (low == "not") out.push_back({TK_NOT, low});
        else out.push_back({TK_TERM, low});
    }
    out.push_back({TK_END, ""});
}

static void sort_unique(DynArray<uint32_t>& a) {
    quick_sort(a.data(), a.size(),
               [](const uint32_t& x, const uint32_t& y) { return x < y; });
    if (a.size() < 2) return;
    size_t w = 1;
    DynArray<uint32_t> b;
    b.push_back(a[0]);
    for (size_t i = 1; i < a.size(); ++i)
        if (a[i] != a[i - 1]) b.push_back(a[i]);
    a = static_cast<DynArray<uint32_t>&&>(b);
    (void)w;
}

static void intersect(const DynArray<uint32_t>& a, const DynArray<uint32_t>& b,
                      DynArray<uint32_t>& out) {
    out.clear();
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) { out.push_back(a[i]); ++i; ++j; }
        else if (a[i] < b[j]) ++i;
        else ++j;
    }
}

static void unite(const DynArray<uint32_t>& a, const DynArray<uint32_t>& b,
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

static void difference(const DynArray<uint32_t>& a, const DynArray<uint32_t>& b,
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

struct Parser {
    IndexReader* idx;
    std::vector<QTok> toks;
    size_t pos = 0;

    const QTok& cur() const { return toks[pos]; }
    void adv() { if (pos + 1 < toks.size()) ++pos; }

    bool term_postings(const std::string& raw, DynArray<uint32_t>& out) {
        std::string stem = porter_stem(raw);
        int ti = idx->find_term(stem.c_str());
        idx->get_postings(ti, out);
        return ti >= 0;
    }

    bool parse_primary(DynArray<uint32_t>& out) {
        if (cur().kind == TK_LP) {
            adv();
            if (!parse_or(out)) return false;
            if (cur().kind != TK_RP) return false;
            adv();
            return true;
        }
        if (cur().kind == TK_NOT) {
            adv();
            DynArray<uint32_t> inner;
            if (!parse_primary(inner)) return false;
            DynArray<uint32_t> universe;
            universe.reserve(idx->n_docs());
            for (uint32_t i = 0; i < idx->n_docs(); ++i) universe.push_back(i);
            difference(universe, inner, out);
            return true;
        }
        if (cur().kind == TK_TERM) {
            std::string t = cur().text;
            adv();
            term_postings(t, out);
            return true;
        }
        return false;
    }

    bool parse_and(DynArray<uint32_t>& out) {
        if (!parse_primary(out)) return false;
        while (cur().kind == TK_AND) {
            adv();
            DynArray<uint32_t> rhs, tmp;
            if (!parse_primary(rhs)) return false;
            intersect(out, rhs, tmp);
            out = static_cast<DynArray<uint32_t>&&>(tmp);
        }
        return true;
    }

    bool parse_or(DynArray<uint32_t>& out) {
        if (!parse_and(out)) return false;
        while (cur().kind == TK_OR) {
            adv();
            DynArray<uint32_t> rhs, tmp;
            if (!parse_and(rhs)) return false;
            unite(out, rhs, tmp);
            out = static_cast<DynArray<uint32_t>&&>(tmp);
        }
        return true;
    }

    bool eval(const std::string& q, DynArray<uint32_t>& out) {
        lex(q, toks);
        pos = 0;
        // неявный AND: если подряд TERM TERM — вставим AND
        std::vector<QTok> norm;
        for (size_t i = 0; i < toks.size(); ++i) {
            if (i > 0 && !norm.empty()) {
                TokKind prev = norm.back().kind;
                TokKind now = toks[i].kind;
                bool prev_val = (prev == TK_TERM || prev == TK_RP);
                bool now_val = (now == TK_TERM || now == TK_LP || now == TK_NOT);
                if (prev_val && now_val) norm.push_back({TK_AND, "and"});
            }
            norm.push_back(toks[i]);
        }
        toks.swap(norm);
        pos = 0;
        if (cur().kind == TK_END) { out.clear(); return true; }
        if (!parse_or(out)) return false;
        return cur().kind == TK_END;
    }
};

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <index.bidx>\n";
        return 1;
    }
    IndexReader idx;
    if (!idx.load(argv[1])) {
        std::cerr << "Cannot load index\n";
        return 1;
    }

    Parser p;
    p.idx = &idx;
    std::string line;
    while (std::getline(std::cin, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty() || line == "quit" || line == "exit") break;

        DynArray<uint32_t> hits;
        if (!p.eval(line, hits)) {
            std::cout << "HITS 0\nERROR parse\n";
            continue;
        }
        std::cout << "HITS " << hits.size() << "\n";
        for (size_t i = 0; i < hits.size(); ++i) {
            const DocRec* d = idx.doc(hits[i]);
            if (!d) continue;
            std::cout << "DOC " << hits[i] << "\t"
                      << idx.str(d->title_off) << "\t"
                      << idx.str(d->url_off) << "\n";
        }
        std::cout.flush();
    }
    return 0;
}