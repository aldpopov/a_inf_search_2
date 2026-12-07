#include "tokenizer.hpp"
#include "porter.hpp"
#include "dynarray.hpp"
#include "hashmap.hpp"
#include "strpool.hpp"
#include "sort.hpp"
#include "binformat.hpp"

#include <cstdio>
#include <cstring>
#include <chrono>
#include <string>
#include <fstream>
#include <iostream>
#include <vector>

struct DocMeta {
    std::string id, url, source, title, path;
};

static bool read_all(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    auto sz = in.tellg();
    in.seekg(0, std::ios::beg);
    out.resize((size_t)sz);
    if (sz) in.read(&out[0], sz);
    return true;
}

static std::string json_get_string(const std::string& line, const char* key) {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    while (p < line.size() && line[p] == ' ') ++p;
    if (p >= line.size() || line[p] != '"') return "";
    ++p;
    std::string r;
    while (p < line.size() && line[p] != '"') {
        if (line[p] == '\\' && p + 1 < line.size()) { r.push_back(line[p + 1]); p += 2; }
        else r.push_back(line[p++]);
    }
    return r;
}

static bool load_meta(const std::string& corpus_dir, DynArray<DocMeta>& docs) {
    std::ifstream in(corpus_dir + "/meta.jsonl");
    if (!in) { std::cerr << "Cannot open meta.jsonl\n"; return false; }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        DocMeta m;
        m.id = json_get_string(line, "id");
        m.url = json_get_string(line, "url");
        m.source = json_get_string(line, "source");
        m.title = json_get_string(line, "title");
        if (m.id.empty()) continue;
        m.path = corpus_dir + "/docs/" + m.id + ".txt";
        docs.push_back(m);
    }
    return !docs.empty();
}

struct TermAcc {
    uint32_t term_off;
    DynArray<uint32_t> postings;
};

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <corpus_dir> <out.bidx> [stats.json]\n";
        return 1;
    }
    const std::string corpus = argv[1];
    const std::string out_path = argv[2];
    const std::string stats_path = (argc >= 4) ? argv[3] : "";

    DynArray<DocMeta> metas;
    if (!load_meta(corpus, metas)) return 1;

    StringPool pool;
    StrU32HashMap term_map(1u << 18); // key=pool.c_str -> index+1 in terms
    DynArray<TermAcc> terms;
    DynArray<DocRec> doc_recs;
    doc_recs.resize(metas.size());

    Tokenizer tokenizer;
    TokenStats tokst{};
    std::vector<std::string> tokens;
    tokens.reserve(8192);

    uint64_t input_bytes = 0;
    auto t0 = std::chrono::steady_clock::now();

    for (uint32_t di = 0; di < (uint32_t)metas.size(); ++di) {
        std::string text;
        if (!read_all(metas[di].path, text)) text = metas[di].title;
        input_bytes += text.size();

        doc_recs[di].title_off = pool.intern(metas[di].title.c_str());
        doc_recs[di].url_off = pool.intern(metas[di].url.c_str());
        doc_recs[di].source_off = pool.intern(metas[di].source.c_str());
        doc_recs[di].reserved = 0;

        tokenizer.tokenize(text, tokens, tokst);

        StrU32HashMap seen(2048);
        for (const auto& tok : tokens) {
            std::string stem = porter_stem(tok);
            uint32_t toff = pool.intern(stem.c_str(), stem.size());
            const char* key = pool.get(toff);

            uint32_t* saw = seen.find_or_insert(key);
            if (*saw) continue;
            *saw = 1;

            uint32_t* tip = term_map.find_or_insert(key);
            if (*tip == 0) {
                TermAcc ta;
                ta.term_off = toff;
                terms.push_back(static_cast<TermAcc&&>(ta));
                *tip = (uint32_t)terms.size(); // 1-based
            }
            terms[*tip - 1].postings.push_back(di);
        }
        if ((di + 1) % 100 == 0) {
            std::cerr << "indexed " << (di + 1) << "/" << metas.size()
                      << " terms=" << terms.size() << "\r";
        }
    }
    std::cerr << "\n";

    // Сортировка doc_id в каждом постинге + сортировка словаря по строке терма
    for (size_t i = 0; i < terms.size(); ++i) {
        auto& p = terms[i].postings;
        quick_sort(p.data(), p.size(),
                   [](const uint32_t& a, const uint32_t& b) { return a < b; });
        // уникализация (на всякий случай)
        size_t w = 0;
        for (size_t r = 0; r < p.size(); ++r) {
            if (w == 0 || p[r] != p[w - 1]) p[w++] = p[r];
        }
        // truncate
        while (p.size() > w) {
            // DynArray не имеет pop; пересоберём
            break;
        }
        if (w < p.size()) {
            DynArray<uint32_t> np;
            np.reserve(w);
            for (size_t k = 0; k < w; ++k) np.push_back(p[k]);
            p = static_cast<DynArray<uint32_t>&&>(np);
        }
    }

    DynArray<uint32_t> order;
    order.resize(terms.size());
    for (uint32_t i = 0; i < (uint32_t)terms.size(); ++i) order[i] = i;
    quick_sort(order.data(), order.size(), [&](const uint32_t& a, const uint32_t& b) {
        return std::strcmp(pool.get(terms[a].term_off), pool.get(terms[b].term_off)) < 0;
    });

    // Запись файла
    FILE* f = std::fopen(out_path.c_str(), "wb");
    if (!f) { std::cerr << "Cannot write " << out_path << "\n"; return 1; }

    BidxHeader hdr{};
    std::memcpy(hdr.magic, "BIDX", 4);
    hdr.ver_major = 1;
    hdr.ver_minor = 0;
    hdr.flags = BIDX_FLAG_STEMMED;
    hdr.n_docs = (uint32_t)metas.size();
    hdr.n_terms = (uint32_t)terms.size();
    // placeholder
    std::fwrite(&hdr, 1, sizeof(hdr), f);

    hdr.docs_offset = (uint64_t)std::ftell(f);
    std::fwrite(doc_recs.data(), sizeof(DocRec), doc_recs.size(), f);

    // terms + postings: сначала посчитаем postings
    DynArray<TermRec> term_recs;
    term_recs.resize(terms.size());
    DynArray<uint32_t> all_postings;
    for (size_t oi = 0; oi < order.size(); ++oi) {
        TermAcc& ta = terms[order[oi]];
        TermRec& tr = term_recs[oi];
        tr.term_off = ta.term_off;
        tr.df = (uint32_t)ta.postings.size();
        tr.postings_rel = (uint32_t)(all_postings.size() * sizeof(uint32_t));
        tr.reserved = 0;
        for (size_t k = 0; k < ta.postings.size(); ++k)
            all_postings.push_back(ta.postings[k]);
    }

    hdr.terms_offset = (uint64_t)std::ftell(f);
    std::fwrite(term_recs.data(), sizeof(TermRec), term_recs.size(), f);

    hdr.postings_offset = (uint64_t)std::ftell(f);
    if (!all_postings.empty())
        std::fwrite(all_postings.data(), sizeof(uint32_t), all_postings.size(), f);

    hdr.strings_offset = (uint64_t)std::ftell(f);
    std::fwrite(pool.data(), 1, pool.bytes_size(), f);

    // переписать заголовок
    std::fseek(f, 0, SEEK_SET);
    std::fwrite(&hdr, 1, sizeof(hdr), f);
    std::fclose(f);

    auto t1 = std::chrono::steady_clock::now();
    double sec = std::chrono::duration<double>(t1 - t0).count();
    double ms = sec * 1000.0;

    // статистика термов
    uint64_t term_chars = 0;
    for (size_t i = 0; i < terms.size(); ++i)
        term_chars += std::strlen(pool.get(terms[i].term_off));
    double avg_term_len = terms.empty() ? 0.0 : (double)term_chars / (double)terms.size();
    double kb = input_bytes / 1024.0;
    double per_doc_ms = metas.empty() ? 0.0 : ms / (double)metas.size();
    double kb_per_sec = sec > 0 ? kb / sec : 0.0;

    std::cout << "docs=" << metas.size()
              << " terms=" << terms.size()
              << " avg_term_len=" << avg_term_len
              << " input_bytes=" << input_bytes
              << " time_ms=" << ms
              << " per_doc_ms=" << per_doc_ms
              << " speed_kb_s=" << kb_per_sec << "\n";

    if (!stats_path.empty()) {
        std::ofstream sf(stats_path);
        sf << "{\n"
           << "  \"documents\": " << metas.size() << ",\n"
           << "  \"terms\": " << terms.size() << ",\n"
           << "  \"avg_term_length\": " << avg_term_len << ",\n"
           << "  \"input_bytes\": " << input_bytes << ",\n"
           << "  \"elapsed_ms\": " << ms << ",\n"
           << "  \"ms_per_document\": " << per_doc_ms << ",\n"
           << "  \"speed_kb_per_sec\": " << kb_per_sec << ",\n"
           << "  \"index_path\": \"" << out_path << "\",\n"
           << "  \"flags_stemmed\": true,\n"
           << "  \"sort\": \"quicksort\"\n"
           << "}\n";
    }
    return 0;
}