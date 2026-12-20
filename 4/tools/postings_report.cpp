#include "index_reader.hpp"
#include "dynarray.hpp"
#include <cstdio>
#include <ctime>

static double now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: %s <index.bidx> [passes=3]\n", argv[0]);
        return 1;
    }
    int passes = (argc >= 3) ? std::atoi(argv[2]) : 3;
    IndexReader idx;
    if (!idx.load(argv[1])) {
        std::fprintf(stderr, "load failed\n");
        return 1;
    }

    // buckets by df: rare 1-5, mid 6-100, high 101+
    uint64_t n[3] = {}, sum_df[3] = {}, sum_raw[3] = {}, sum_comp[3] = {};
    double t_decode[3] = {};

    for (uint32_t i = 0; i < idx.n_terms(); ++i) {
        const TermRec* tr = idx.term_rec(i);
        int b = 0;
        if (tr->df >= 101) b = 2;
        else if (tr->df >= 6) b = 1;

        n[b]++;
        sum_df[b] += tr->df;
        sum_raw[b] += (uint64_t)tr->df * 4u;
        uint32_t clen = tr->reserved;
        if (!idx.postings_compressed()) clen = tr->df * 4u;
        sum_comp[b] += clen;

        DynArray<uint32_t> out;
        double t0 = now_ms();
        for (int p = 0; p < passes; ++p)
            idx.get_postings((int)i, out);
        t_decode[b] += now_ms() - t0;
    }

    const char* names[] = {"rare_df_1_5", "mid_df_6_100", "high_df_101p"};
    std::printf("{\n");
    std::printf("  \"compressed\": %s,\n", idx.postings_compressed() ? "true" : "false");
    std::printf("  \"n_docs\": %u,\n", idx.n_docs());
    std::printf("  \"n_terms\": %u,\n", idx.n_terms());
    std::printf("  \"buckets\": [\n");
    for (int b = 0; b < 3; ++b) {
        double ratio = sum_raw[b] ? (double)sum_comp[b] / (double)sum_raw[b] : 0.0;
        double ms_per_term = n[b] ? t_decode[b] / (double)(n[b] * passes) : 0.0;
        std::printf(
            "    {\"name\":\"%s\",\"terms\":%llu,\"sum_df\":%llu,"
            "\"raw_bytes\":%llu,\"comp_bytes\":%llu,\"ratio\":%.6f,"
            "\"ms_per_decode\":%.6f}%s\n",
            names[b],
            (unsigned long long)n[b],
            (unsigned long long)sum_df[b],
            (unsigned long long)sum_raw[b],
            (unsigned long long)sum_comp[b],
            ratio, ms_per_term,
            (b < 2) ? "," : "");
    }
    std::printf("  ]\n}\n");
    return 0;
}