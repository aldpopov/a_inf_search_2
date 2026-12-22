#pragma once
#include "index_reader.hpp"
#include "dynarray.hpp"
#include "porter.hpp"
#include "sort.hpp"
#include <cctype>
#include <cstring>
#include <cmath>

enum QKind { QK_TERM, QK_AND, QK_OR, QK_NOT, QK_LP, QK_RP, QK_END };

struct QTok {
    QKind kind;
    char text[128];
    QTok() : kind(QK_END) { text[0] = '\0'; }
};

struct ScoredHit {
    uint32_t doc_id;
    float score;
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

// Запрос булев, если есть явные операторы / скобки.
inline bool query_has_boolean_ops(const DynArray<QTok>& toks) {
    for (size_t i = 0; i < toks.size(); ++i) {
        QKind k = toks[i].kind;
        if (k == QK_AND || k == QK_OR || k == QK_NOT || k == QK_LP || k == QK_RP)
            return true;
    }
    return false;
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

inline float idf_weight(uint32_t N, uint32_t df) {
    // smoothed IDF
    return (float)(std::log((double)(N + 1) / (double)(df + 1)) + 1.0);
}

inline float tf_weight(uint32_t tf) {
    if (tf == 0) return 0.f;
    return 1.f + (float)std::log((double)tf);
}

struct QueryEngine {
    IndexReader* idx = nullptr;
    DynArray<QTok> toks;
    size_t pos = 0;
    char err[64];
    bool last_fuzzy = false;

    QueryEngine() { err[0] = '\0'; }

    const QTok& cur() const { return toks[pos]; }
    void adv() { if (pos + 1 < toks.size()) ++pos; }

    void term_postings(const char* raw, DynArray<uint32_t>& out) {
        char stem[256];
        porter_stem_buf(raw, stem, sizeof(stem));
        int ti = idx->find_term(stem);
        idx->get_postings(ti, out);
    }

    int term_index(const char* raw) {
        char stem[256];
        porter_stem_buf(raw, stem, sizeof(stem));
        return idx->find_term(stem);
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

    void collect_query_terms(DynArray<int>& term_idxs) {
        term_idxs.clear();
        for (size_t i = 0; i < toks.size(); ++i) {
            if (toks[i].kind != QK_TERM) continue;
            int ti = term_index(toks[i].text);
            if (ti < 0) continue;
            bool dup = false;
            for (size_t k = 0; k < term_idxs.size(); ++k) {
                if (term_idxs[k] == ti) { dup = true; break; }
            }
            if (!dup) term_idxs.push_back(ti);
        }
    }

    // TF-IDF по кандидатам; результат — doc_id по убыванию score.
    void rank_tfidf(DynArray<uint32_t>& candidates, DynArray<ScoredHit>& ranked) {
        ranked.clear();
        DynArray<int> qterms;
        collect_query_terms(qterms);
        if (candidates.empty() || qterms.empty()) {
            for (size_t i = 0; i < candidates.size(); ++i) {
                ScoredHit h;
                h.doc_id = candidates[i];
                h.score = 0.f;
                ranked.push_back(h);
            }
            return;
        }

        const uint32_t N = idx->n_docs();

        // score[doc] через разреженный проход: для каждого qterm добавляем вклад
        // карта doc_id -> накопленный score: используем временный массив по N только
        // если кандидатов много? Лучше hash по кандидатам.
        // Без STL: отсортированные candidates + параллельный float scores.
        DynArray<float> scores;
        scores.resize(candidates.size());
        for (size_t i = 0; i < scores.size(); ++i) scores[i] = 0.f;

        for (size_t qi = 0; qi < qterms.size(); ++qi) {
            int ti = qterms[qi];
            const TermRec* tr = idx->term_rec((uint32_t)ti);
            if (!tr) continue;
            float idf = idf_weight(N, tr->df);

            DynArray<uint32_t> docs, tfs;
            idx->get_postings_tf(ti, docs, tfs);

            size_t i = 0, j = 0;
            while (i < candidates.size() && j < docs.size()) {
                if (candidates[i] == docs[j]) {
                    scores[i] += tf_weight(tfs[j]) * idf;
                    ++i; ++j;
                } else if (candidates[i] < docs[j]) {
                    ++i;
                } else {
                    ++j;
                }
            }
        }

        ranked.reserve(candidates.size());
        for (size_t i = 0; i < candidates.size(); ++i) {
            ScoredHit h;
            h.doc_id = candidates[i];
            h.score = scores[i];
            ranked.push_back(h);
        }
        quick_sort(ranked.data(), ranked.size(),
                   [](const ScoredHit& a, const ScoredHit& b) {
                       if (a.score != b.score) return a.score > b.score;
                       return a.doc_id < b.doc_id;
                   });
    }

    bool eval_boolean(DynArray<uint32_t>& out) {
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

    bool eval_fuzzy(DynArray<uint32_t>& out) {
        // OR всех термов (неполное соответствие)
        out.clear();
        pos = 0;
        bool any = false;
        for (size_t i = 0; i < toks.size(); ++i) {
            if (toks[i].kind != QK_TERM) continue;
            DynArray<uint32_t> p, tmp;
            term_postings(toks[i].text, p);
            if (!any) {
                out = static_cast<DynArray<uint32_t>&&>(p);
                any = true;
            } else {
                unite_sorted(out, p, tmp);
                out = static_cast<DynArray<uint32_t>&&>(tmp);
            }
        }
        return true;
    }

    // Главный вход: кандидаты + ранжирование.
    bool eval_ranked(const char* q, DynArray<ScoredHit>& ranked) {
        err[0] = '\0';
        ranked.clear();
        lex_query(q, toks);
        last_fuzzy = !query_has_boolean_ops(toks);

        DynArray<uint32_t> cand;
        bool ok = last_fuzzy ? eval_fuzzy(cand) : eval_boolean(cand);
        if (!ok) return false;
        rank_tfidf(cand, ranked);
        return true;
    }

    // Совместимость со старым API (без скоров) — порядок уже TF-IDF.
    bool eval(const char* q, DynArray<uint32_t>& out) {
        DynArray<ScoredHit> ranked;
        if (!eval_ranked(q, ranked)) return false;
        out.clear();
        out.reserve(ranked.size());
        for (size_t i = 0; i < ranked.size(); ++i)
            out.push_back(ranked[i].doc_id);
        return true;
    }
};