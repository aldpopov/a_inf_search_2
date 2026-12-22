#include "index_reader.hpp"
#include "query.hpp"
#include "dynarray.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>

static void print_hits(IndexReader& idx, const DynArray<ScoredHit>& hits,
                       uint32_t offset, uint32_t limit) {
    uint32_t total = (uint32_t)hits.size();
    uint32_t begin = offset > total ? total : offset;
    uint32_t end = begin + limit;
    if (end > total) end = total;
    for (uint32_t i = begin; i < end; ++i) {
        const DocRec* d = idx.doc(hits[i].doc_id);
        if (!d) continue;
        std::printf("DOC %u\t%.6f\t%s\t%s\n", hits[i].doc_id, hits[i].score,
                    idx.str(d->title_off), idx.str(d->url_off));
    }
}

static double now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void run_one(IndexReader& idx, QueryEngine& eng, const char* q,
                    uint32_t offset, uint32_t limit) {
    DynArray<ScoredHit> hits;
    double t0 = now_ms();
    bool ok = eng.eval_ranked(q, hits);
    double ms = now_ms() - t0;

    std::printf("QUERY %s\n", q);
    std::printf("MODE %s\n", eng.last_fuzzy ? "fuzzy" : "boolean");
    std::printf("TIME_MS %.3f\n", ms);
    if (!ok) {
        std::printf("HITS 0\nERROR %s\nEND\n", eng.err);
        return;
    }
    std::printf("HITS %zu\n", hits.size());
    print_hits(idx, hits, offset, limit);
    std::printf("END\n");
    std::fflush(stdout);
}

static void trim_inplace(char* s) {
    size_t n = std::strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' '))
        s[--n] = '\0';
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t') ++i;
    if (i) std::memmove(s, s + i, std::strlen(s + i) + 1);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
            "Usage:\n  %s <index.bidx> [queries.txt]\n"
            "  %s <index.bidx> --query '...' [--offset N] [--limit N]\n"
            "Queries: one per line from file or stdin.\n"
            "Ops: space/&& = AND, || = OR, ! = NOT, parentheses.\n"
            "space-only = fuzzy TF-IDF; &&/||/!/() = boolean + TF-IDF rank.\n",
            argv[0], argv[0]);
        return 1;
    }

    const char* index_path = argv[1];
    const char* single_q = nullptr;
    const char* queries_file = nullptr;
    uint32_t offset = 0;
    uint32_t limit = 1000000000u;
    bool single_mode = false;

    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--query") == 0 && i + 1 < argc) {
            single_q = argv[++i];
            single_mode = true;
            limit = 50;
        } else if (std::strcmp(argv[i], "--offset") == 0 && i + 1 < argc) {
            offset = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        } else if (std::strcmp(argv[i], "--limit") == 0 && i + 1 < argc) {
            limit = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        } else if (argv[i][0] != '-') {
            queries_file = argv[i];
        } else {
            return 1;
        }
    }

    IndexReader idx;
    if (!idx.load(index_path)) {
        std::fprintf(stderr, "Cannot load index: %s\n", index_path);
        return 1;
    }
    QueryEngine eng;
    eng.idx = &idx;

    if (single_mode) {
        run_one(idx, eng, single_q, offset, limit);
        return 0;
    }

    FILE* in = stdin;
    if (queries_file) {
        in = std::fopen(queries_file, "r");
        if (!in) {
            std::fprintf(stderr, "Cannot open %s\n", queries_file);
            return 1;
        }
        limit = 1000000000u;
        offset = 0;
    }

    char line[4096];
    while (std::fgets(line, sizeof(line), in)) {
        trim_inplace(line);
        if (!line[0]) continue;
        if (std::strcmp(line, "quit") == 0 || std::strcmp(line, "exit") == 0) break;
        run_one(idx, eng, line, offset, limit);
    }
    if (in != stdin) std::fclose(in);
    return 0;
}