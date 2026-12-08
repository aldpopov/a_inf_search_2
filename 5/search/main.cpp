#include "index_reader.hpp"
#include "query.hpp"
#include "dynarray.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>

static void print_hits(IndexReader& idx, const DynArray<uint32_t>& hits,
                       uint32_t offset, uint32_t limit) {
    uint32_t total = (uint32_t)hits.size();
    uint32_t begin = offset > total ? total : offset;
    uint32_t end = begin + limit;
    if (end > total) end = total;
    for (uint32_t i = begin; i < end; ++i) {
        const DocRec* d = idx.doc(hits[i]);
        if (!d) continue;
        std::printf("DOC %u\t%s\t%s\n", hits[i],
                    idx.str(d->title_off), idx.str(d->url... [truncated]