#include "index_reader.hpp"
#include "query.hpp"
#include "dynarray.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

static void print_hits(IndexReader& idx, const DynArray<uint32_t>& hits,
                       uint32_t offset, uint32_t limit) {
    uint32_t total = (uint32_t)hits.size();
    uint32_t begin = offset;
    if (begin > total) begin = total;
    uint32_t end = begin + limit;
    if (end > total) end = total;
    for (uint32_t i = begin; i < end; ++i) {
        const DocRec* d = idx.doc(hits[i]);
        if (!d) continue;
        std::cout << "DOC " << hits[i] << '\t'
                  << idx.str(d->title_off) << '\t'
                  << idx.str(d->url_off) << '\n';
    }
}

static void run_one(IndexReader& idx, QueryEngine& eng,
                    const std::string& q,
                    uint32_t offset, uint32_t limit) {
    DynArray<uint32_t> hits;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = eng.eval(q, hits);
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    std::cout << "QUERY " << q << '\n';
    std::cout << "TIME_MS " << ms << '\n';
    if (!ok) {
        std::cout << "HITS 0\nERROR " << eng.err << "\nEND\n";
        return;
    }
    std::cout << "HITS " << hits.size() << '\n';
    print_hits(idx, hits, offset, limit);
    std::cout << "END\n";
    std::cout.flush();
}

static void usage(const char* argv0) {
    std::cerr
        << "Usage:\n"
        << "  " << argv0 << " <index.bidx> [queries.txt]\n"
        << "  " << argv0 << " <index.bidx> --query '...' [--offset N] [--limit N]\n"
        << "Queries: one per line from file or stdin.\n"
        << "Ops: space/&& = AND, || = OR, ! = NOT, parentheses.\n";
}

int main(int argc, char** argv) {
    if (argc < 2) { usage(argv[0]); return 1; }

    const char* index_path = argv[1];
    std::string single_q;
    uint32_t offset = 0;
    uint32_t limit = 1000000000u; // CLI file-mode: все хиты
    const char* queries_file = nullptr;
    bool single_mode = false;

    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--query" && i + 1 < argc) {
            single_q = argv[++i];
            single_mode = true;
            limit = 50; // удобный дефолт для веба
        } else if (a == "--offset" && i + 1 < argc) {
            offset = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        } else if (a == "--limit" && i + 1 < argc) {
            limit = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        } else if (a[0] != '-') {
            queries_file = argv[i];
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    IndexReader idx;
    if (!idx.load(index_path)) {
        std::cerr << "Cannot load index: " << index_path << "\n";
        return 1;
    }
    QueryEngine eng;
    eng.idx = &idx;

    if (single_mode) {
        run_one(idx, eng, single_q, offset, limit);
        return 0;
    }

    std::ifstream file;
    std::istream* in = &std::cin;
    if (queries_file) {
        file.open(queries_file);
        if (!file) {
            std::cerr << "Cannot open " << queries_file << "\n";
            return 1;
        }
        in = &file;
        // файловый режим — печатаем все документы
        limit = 1000000000u;
        offset = 0;
    }

    std::string line;
    while (std::getline(*in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        size_t s = 0;
        while (s < line.size() && std::isspace((unsigned char)line[s])) ++s;
        if (s > 0) line = line.substr(s);
        if (line.empty() || line == "quit" || line == "exit") {
            if (line.empty()) continue;
            break;
        }
        run_one(idx, eng, line, offset, limit);
    }
    return 0;
}