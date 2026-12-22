#include "tokenizer.hpp"
#include "porter.hpp"
#include "dynarray.hpp"
#include "hashmap.hpp"
#include "strpool.hpp"
#include "sort.hpp"
#include "binformat.hpp"
#include "ownstr.hpp"
#include "offmap.hpp"
#include "varint.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>


struct DocMeta {
    OwnStr id, url, source, title, path;
};

static bool read_all(const char* path, DynArray<char>& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) { std::fclose(f); return false; }
    long sz = std::ftell(f);
    if (sz < 0) { std::fclose(f); return false; }
    if (std::fseek(f, 0, SEEK_SET) != 0) { std::fclose(f); return false; }
    out.resize((size_t)sz + 1);
    if (sz && std::fread(out.data(), 1, (size_t)sz, f) != (size_t)sz) {
        std::fclose(f);
        return false;
    }
    out[(size_t)sz] = '\0';
    std::fclose(f);
    return true;
}

static void json_get_string(const char* line, const char* key, OwnStr& out) {
    char pat[128];
    std::snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char* p = std::strstr(line, pat);
    if (!p) { out.assign(""); return; }
    p += std::strlen(pat);
    while (*p == ' ') ++p;
    if (*p != '"') { out.assign(""); return; }
    ++p;
    char buf[4096];
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < sizeof(buf)) {
        if (*p == '\\' && p[1]) {
            buf[n++] = p[1];
            p += 2;
        } else {
            buf[n++] = *p++;
        }
    }
    buf[n] = '\0';
    out.assign(buf, n);
}

static bool load_meta(const char* corpus_dir, DynArray<DocMeta>& docs) {
    char meta_path[1024];
    std::snprintf(meta_path, sizeof(meta_path), "%s/meta.jsonl", corpus_dir);
    FILE* in = std::fopen(meta_path, "r");
    if (!in) {
        std::fprintf(stderr, "Cannot open meta.jsonl\n");
        return false;
    }
    char line[8192];
    while (std::fgets(line, sizeof(line), in)) {
        size_t len = std::strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (!line[0]) continue;

        DocMeta m;
        json_get_string(line, "id", m.id);
        json_get_string(line, "url", m.url);
        json_get_string(line, "source", m.source);
        json_get_string(line, "title", m.title);
        if (m.id.empty()) continue;

        char pathbuf[1200];
        std::snprintf(pathbuf, sizeof(pathbuf), "%s/docs/%s.txt", corpus_dir, m.id.c_str());
        m.path.assign(pathbuf);
        docs.push_back(static_cast<DocMeta&&>(m));
    }
    std::fclose(in);
    return !docs.empty();
}

struct TermAcc {
    uint32_t term_off;
    DynArray<uint32_t> docs;
    DynArray<uint32_t> tfs;
    TermAcc() : term_off(0) {}
};

static double now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <corpus_dir> <out.bidx> [stats.json]\n", argv[0]);
        return 1;
    }
    const char* corpus = argv[1];
    const char* out_path = argv[2];
    const char* stats_path = (argc >= 4) ? argv[3] : nullptr;

    DynArray<DocMeta> metas;
    if (!load_meta(corpus, metas)) return 1;

    StringPool pool;
    U32U32HashMap term_map(1u << 18);
    DynArray<TermAcc> terms;
    DynArray<DocRec> doc_recs;
    doc_recs.resize(metas.size());

    Tokenizer tokenizer;
    TokenStats tokst{};
    std::vector<std::string> tokens;
    tokens.reserve(8192);

    uint64_t input_bytes = 0;
    double t0 = now_ms();

    for (uint32_t di = 0; di < (uint32_t)metas.size(); ++di) {
        DynArray<char> textbuf;
        if (!read_all(metas[di].path.c_str(), textbuf)) {
            textbuf.resize(std::strlen(metas[di].title.c_str()) + 1);
            std::memcpy(textbuf.data(), metas[di].title.c_str(), textbuf.size());
        }
        input_bytes += textbuf.size() ? (textbuf.size() - 1) : 0;

        doc_recs[di].title_off = pool.intern(metas[di].title.c_str());
        doc_recs[di].url_off = pool.intern(metas[di].url.c_str());
        doc_recs[di].source_off = pool.intern(metas[di].source.c_str());
        doc_recs[di].reserved = 0;

        std::string text(textbuf.data());
        tokenizer.tokenize(text, tokens, tokst);

        U32U32HashMap tf_local(2048);
        uint32_t doc_tok_count = 0;
        for (size_t ti = 0; ti < tokens.size(); ++ti) {
            char stem[256];
            porter_stem_buf(tokens[ti].c_str(), stem, sizeof(stem));
            uint32_t toff = pool.intern(stem, std::strlen(stem));
            uint32_t* c = tf_local.find_or_insert(toff);
            if (*c == 0) {
                // first time: ensure key exists; count starts at 0 then ++
            }
            (*c) += 1;
            ++doc_tok_count;
        }
        doc_recs[di].reserved = doc_tok_count ? doc_tok_count : 1u;

        // перенос локальных tf в глобальный словарь
        // Обход hashmap: используем уже известные ключи через повторный проход токенов
        // Надёжнее — второй проход по уникальным из tf_local через повтор токенов:
        U32U32HashMap emitted(2048);
        for (size_t ti = 0; ti < tokens.size(); ++ti) {
            char stem[256];
            porter_stem_buf(tokens[ti].c_str(), stem, sizeof(stem));
            uint32_t toff = pool.intern(stem, std::strlen(stem));
            uint32_t* em = emitted.find_or_insert(toff);
            if (*em) continue;
            *em = 1;

            uint32_t* tip = term_map.find_or_insert(toff);
            if (*tip == 0) {
                TermAcc ta;
                ta.term_off = toff;
                terms.push_back(static_cast<TermAcc&&>(ta));
                *tip = (uint32_t)terms.size();
            }
            uint32_t* tfp = tf_local.find_or_insert(toff);
            terms[*tip - 1].docs.push_back(di);
            terms[*tip - 1].tfs.push_back(*tfp);
        }
        if ((di + 1) % 100 == 0) {
            std::fprintf(stderr, "indexed %u/%zu terms=%zu\r",
                         di + 1, metas.size(), terms.size());
        }
    }
    std::fprintf(stderr, "\n");

    for (size_t i = 0; i < terms.size(); ++i) {
        auto& docs = terms[i].docs;
        auto& tfs = terms[i].tfs;
        // сортировка пар (doc,tf) по doc_id — индексы
        DynArray<uint32_t> order_i;
        order_i.resize(docs.size());
        for (uint32_t k = 0; k < (uint32_t)docs.size(); ++k) order_i[k] = k;
        quick_sort(order_i.data(), order_i.size(), [&](const uint32_t& a, const uint32_t& b) {
            return docs[a] < docs[b];
        });
        DynArray<uint32_t> nd, nt;
        nd.reserve(docs.size());
        nt.reserve(docs.size());
        for (size_t k = 0; k < order_i.size(); ++k) {
            uint32_t d = docs[order_i[k]];
            uint32_t t = tfs[order_i[k]];
            if (!nd.empty() && nd[nd.size() - 1] == d) {
                // слить tf (на всякий случай)
                nt[nt.size() - 1] += t;
            } else {
                nd.push_back(d);
                nt.push_back(t);
            }
        }
        docs = static_cast<DynArray<uint32_t>&&>(nd);
        tfs = static_cast<DynArray<uint32_t>&&>(nt);
    }

    DynArray<uint32_t> order;
    order.resize(terms.size());
    for (uint32_t i = 0; i < (uint32_t)terms.size(); ++i) order[i] = i;
    quick_sort(order.data(), order.size(), [&](const uint32_t& a, const uint32_t& b) {
        return std::strcmp(pool.get(terms[a].term_off), pool.get(terms[b].term_off)) < 0;
    });

    FILE* f = std::fopen(out_path, "wb");
    if (!f) {
        std::fprintf(stderr, "Cannot write %s\n", out_path);
        return 1;
    }

    BidxHeader hdr{};
    std::memcpy(hdr.magic, "BIDX", 4);
    hdr.ver_major = 1;
    hdr.ver_minor = 0;
    hdr.flags = BIDX_FLAG_STEMMED | BIDX_FLAG_GAP_VARINT | BIDX_FLAG_TF;
    hdr.n_docs = (uint32_t)metas.size();
    hdr.n_terms = (uint32_t)terms.size();
    std::fwrite(&hdr, 1, sizeof(hdr), f);

    hdr.docs_offset = (uint64_t)std::ftell(f);
    std::fwrite(doc_recs.data(), sizeof(DocRec), doc_recs.size(), f);

    DynArray<TermRec> term_recs;
    term_recs.resize(terms.size());
    DynArray<uint8_t> all_bytes;
    uint64_t raw_postings_bytes = 0;
    uint64_t compressed_postings_bytes = 0;

    for (size_t oi = 0; oi < order.size(); ++oi) {
        TermAcc& ta = terms[order[oi]];
        TermRec& tr = term_recs[oi];
        tr.term_off = ta.term_off;
        tr.df = (uint32_t)ta.docs.size();
        tr.postings_rel = (uint32_t)all_bytes.size();
        raw_postings_bytes += (uint64_t)tr.df * 8u; // doc_id + tf как «сырой» ориентир

        DynArray<uint8_t> block;
        encode_postings_gaps_tf(ta.docs.data(), ta.tfs.data(), ta.docs.size(), block);
        tr.reserved = (uint32_t)block.size();
        compressed_postings_bytes += block.size();
        for (size_t b = 0; b < block.size(); ++b)
            all_bytes.push_back(block[b]);
    }

    hdr.terms_offset = (uint64_t)std::ftell(f);
    std::fwrite(term_recs.data(), sizeof(TermRec), term_recs.size(), f);

    hdr.postings_offset = (uint64_t)std::ftell(f);
    if (!all_bytes.empty())
        std::fwrite(all_bytes.data(), 1, all_bytes.size(), f);

    hdr.strings_offset = (uint64_t)std::ftell(f);
    std::fwrite(pool.data(), 1, pool.bytes_size(), f);

    std::fseek(f, 0, SEEK_SET);
    std::fwrite(&hdr, 1, sizeof(hdr), f);
    std::fclose(f);

    double ms = now_ms() - t0;
    double sec = ms / 1000.0;

    uint64_t term_chars = 0;
    for (size_t i = 0; i < terms.size(); ++i)
        term_chars += std::strlen(pool.get(terms[i].term_off));
    double avg_term_len = terms.empty() ? 0.0 : (double)term_chars / (double)terms.size();
    double kb = input_bytes / 1024.0;
    double per_doc_ms = metas.empty() ? 0.0 : ms / (double)metas.size();
    double kb_per_sec = sec > 0 ? kb / sec : 0.0;
    double postings_ratio = (raw_postings_bytes > 0)
        ? (double)compressed_postings_bytes / (double)raw_postings_bytes
        : 0.0;

    std::printf("docs=%zu terms=%zu avg_term_len=%f input_bytes=%llu time_ms=%f per_doc_ms=%f speed_kb_s=%f\n postings_raw=%llu postings_comp=%llu ratio=%.4f time_ms=%.3f\n",
                metas.size(), terms.size(), avg_term_len,
                (unsigned long long)input_bytes, ms, per_doc_ms, kb_per_sec,
                (unsigned long long)raw_postings_bytes,
                (unsigned long long)compressed_postings_bytes,
                postings_ratio, ms);

    /*if (stats_path) {
        FILE* sf = std::fopen(stats_path, "w");
        if (sf) {
            std::fprintf(sf,
                "{\n"
                "  \"documents\": %zu,\n"
                "  \"terms\": %zu,\n"
                "  \"avg_term_length\": %.6f,\n"
                "  \"input_bytes\": %llu,\n"
                "  \"elapsed_ms\": %.6f,\n"
                "  \"ms_per_document\": %.6f,\n"
                "  \"speed_kb_per_sec\": %.6f,\n"
                "  \"index_path\": \"%s\",\n"
                "  \"flags_stemmed\": true,\n"
                "  \"sort\": \"quicksort\"\n"
                "}\n",
                metas.size(), terms.size(), avg_term_len,
                (unsigned long long)input_bytes, ms, per_doc_ms, kb_per_sec,
                out_path);
            std::fclose(sf);
        }
    }*/

    if (stats_path) {
        FILE* sf = std::fopen(stats_path, "w");
        if (sf) {
            std::fprintf(sf,
                "{\n"
                "  \"documents\": %zu,\n"
                "  \"terms\": %zu,\n"
                "  \"avg_term_length\": %.6f,\n"
                "  \"input_bytes\": %llu,\n"
                "  \"elapsed_ms\": %.6f,\n"
                "  \"ms_per_document\": %.6f,\n"
                "  \"speed_kb_per_sec\": %.6f,\n"
                "  \"index_path\": \"%s\",\n"
                "  \"flags_stemmed\": true,\n"
                "  \"flags_gap_varint\": true,\n"
                "  \"flags_tf\": true,\n"
                "  \"postings_raw_bytes\": %llu,\n"
                "  \"postings_compressed_bytes\": %llu,\n"
                "  \"postings_ratio\": %.6f,\n"
                "  \"sort\": \"quicksort\"\n"
                "}\n",
                metas.size(), terms.size(), avg_term_len,
                (unsigned long long)input_bytes, ms, per_doc_ms, kb_per_sec,
                out_path,
                (unsigned long long)raw_postings_bytes,
                (unsigned long long)compressed_postings_bytes,
                postings_ratio);
            std::fclose(sf);
        }
    }
    return 0;
}