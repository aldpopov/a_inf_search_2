#include "tokenizer.hpp"
#include "porter.hpp"
#include "hashtable.hpp"
#include "sort.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <utility>
#include <sys/stat.h>

// ЛР3 — токенизация: STL (string/vector) разрешён заданием.
// Частоты — своя hashtable; сортировка вывода — свой quick_sort.

static bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    std::streamoff sz = in.tellg();
    in.seekg(0, std::ios::beg);
    out.resize((size_t)sz);
    if (sz) in.read(&out[0], sz);
    return true;
}

static void ensure_dir(const std::string& path) {
#if defined(_WIN32)
    _mkdir(path.c_str());
#else
    mkdir(path.c_str(), 0755);
#endif
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <corpus/texts.txt> [--out results/]\n";
        return 1;
    }
    std::string input = argv[1];
    std::string outdir = "results";
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--out" && i + 1 < argc) outdir = argv[++i];
    }
    ensure_dir(outdir);

    std::string text;
    if (!read_file(input, text)) {
        std::cerr << "Cannot read " << input << "\n";
        return 1;
    }

    const std::string sep = "\n<<<DOC_END>>>\n";
    Tokenizer tok;
    StringU64HashTable raw_freq(1 << 18);
    StringU64HashTable stem_freq(1 << 18);
    TokenStats st{};
    uint64_t docs = 0;

    auto t0 = std::chrono::steady_clock::now();

    size_t pos = 0;
    std::vector<std::string> tokens;
    tokens.reserve(4096);
    while (pos < text.size()) {
        size_t p = text.find(sep, pos);
        std::string doc = (p == std::string::npos)
            ? text.substr(pos)
            : text.substr(pos, p - pos);
        if (p == std::string::npos) pos = text.size();
        else pos = p + sep.size();

        if (doc.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        ++docs;

        tok.tokenize(doc, tokens, st);
        for (const auto& t : tokens) {
            raw_freq.increment(t.c_str(), t.size());
            char stem[256];
            porter_stem_buf(t.c_str(), stem, sizeof(stem));
            stem_freq.increment(stem, std::strlen(stem));
        }
    }

    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double sec = ms / 1000.0;
    double kb = text.size() / 1024.0;
    double speed = (sec > 0) ? (kb / sec) : 0.0;

    std::vector<std::pair<std::string, uint64_t>> items;
    raw_freq.collect(items);
    quick_sort(items.data(), items.size(),
               [](const std::pair<std::string, uint64_t>& a,
                  const std::pair<std::string, uint64_t>& b) {
                   if (a.second != b.second) return a.second > b.second;
                   return a.first < b.first;
               });

    {
        std::ofstream f(outdir + "/term_freq.tsv");
        f << "term\tfreq\trank\n";
        for (size_t i = 0; i < items.size(); ++i) {
            f << items[i].first << '\t' << items[i].second << '\t' << (i + 1) << '\n';
        }
    }

    std::vector<std::pair<std::string, uint64_t>> stems;
    stem_freq.collect(stems);
    quick_sort(stems.data(), stems.size(),
               [](const std::pair<std::string, uint64_t>& a,
                  const std::pair<std::string, uint64_t>& b) {
                   if (a.second != b.second) return a.second > b.second;
                   return a.first < b.first;
               });
    {
        std::ofstream f(outdir + "/stem_freq.tsv");
        f << "stem\tfreq\trank\n";
        for (size_t i = 0; i < stems.size(); ++i) {
            f << stems[i].first << '\t' << stems[i].second << '\t' << (i + 1) << '\n';
        }
    }

    double avg_len = st.token_count
        ? (double)st.total_token_chars / (double)st.token_count
        : 0.0;

    {
        std::ofstream f(outdir + "/stats.json");
        f << "{\n";
        f << "  \"documents\": " << docs << ",\n";
        f << "  \"input_bytes\": " << text.size() << ",\n";
        f << "  \"token_count\": " << st.token_count << ",\n";
        f << "  \"avg_token_length\": " << avg_len << ",\n";
        f << "  \"unique_terms\": " << raw_freq.size() << ",\n";
        f << "  \"unique_stems\": " << stem_freq.size() << ",\n";
        f << "  \"elapsed_ms\": " << ms << ",\n";
        f << "  \"speed_kb_per_sec\": " << speed << "\n";
        f << "}\n";
    }

    {
        std::ofstream f(outdir + "/sample_tokens.txt");
        size_t n = items.size() < 50 ? items.size() : 50;
        for (size_t i = 0; i < n; ++i) {
            f << items[i].first << '\t' << items[i].second << '\n';
        }
        f << "--- rare / suspicious ---\n";
        for (size_t i = 0; i < items.size() && i < 5000; ++i) {
            const auto& t = items[items.size() - 1 - i];
            if (t.first.find('-') != std::string::npos ||
                t.first.find('\'') != std::string::npos ||
                t.first.size() >= 20) {
                f << t.first << '\t' << t.second << '\n';
            }
        }
    }

    std::cout << "docs=" << docs
              << " tokens=" << st.token_count
              << " unique=" << raw_freq.size()
              << " stems=" << stem_freq.size()
              << " avg_len=" << avg_len
              << " time_ms=" << ms
              << " speed_kb/s=" << speed << "\n";
    return 0;
}