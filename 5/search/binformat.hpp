#pragma once
#include <cstdint>

#pragma pack(push, 1)
struct BidxHeader {
    char magic[4];       // BIDX
    uint16_t ver_major;  // 1
    uint16_t ver_minor;  // 0
    uint32_t flags;      // bit0 = stemmed
    uint32_t n_docs;
    uint32_t n_terms;
    uint64_t docs_offset;
    uint64_t terms_offset;
    uint64_t postings_offset;
    uint64_t strings_offset;
    uint64_t reserved0;
    uint32_t reserved1;
};

struct DocRec {
    uint32_t title_off;
    uint32_t url_off;
    uint32_t source_off;
    uint32_t reserved;
};

struct TermRec {
    uint32_t term_off;
    uint32_t df;
    uint32_t postings_rel;
    uint32_t reserved;
};
#pragma pack(pop)

static const uint32_t BIDX_FLAG_STEMMED = 1u;