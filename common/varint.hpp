#pragma once
#include "dynarray.hpp"
#include <cstdint>
#include <cstddef>

// LEB128 unsigned. Без STL.

inline void varint_encode_u32(uint32_t v, DynArray<uint8_t>& out) {
    while (v >= 0x80u) {
        out.push_back(static_cast<uint8_t>((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
    out.push_back(static_cast<uint8_t>(v));
}

inline bool varint_decode_u32(const uint8_t*& p, const uint8_t* end, uint32_t& out) {
    uint32_t result = 0;
    int shift = 0;
    while (p < end && shift <= 28) {
        uint8_t b = *p++;
        result |= static_cast<uint32_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) {
            out = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

// sorted doc_ids -> gap+varint bytes
inline void encode_postings_gaps(const uint32_t* docs, size_t n, DynArray<uint8_t>& out) {
    out.clear();
    if (n == 0) return;
    uint32_t prev = 0;
    for (size_t i = 0; i < n; ++i) {
        uint32_t d = docs[i];
        uint32_t gap = (i == 0) ? d : (d - prev);
        varint_encode_u32(gap, out);
        prev = d;
    }
}

inline bool decode_postings_gaps(const uint8_t* p, const uint8_t* end, uint32_t df,
                                 DynArray<uint32_t>& out) {
    out.clear();
    if (df == 0) return true;
    out.reserve(df);
    uint32_t prev = 0;
    for (uint32_t i = 0; i < df; ++i) {
        uint32_t gap = 0;
        if (!varint_decode_u32(p, end, gap)) return false;
        uint32_t d = (i == 0) ? gap : prev + gap;
        out.push_back(d);
        prev = d;
    }
    return true;
}

// Постинги с TF: для каждого вхождения — varint(gap), varint(tf)
inline void encode_postings_gaps_tf(const uint32_t* docs, const uint32_t* tfs, size_t n,
                                    DynArray<uint8_t>& out) {
    out.clear();
    if (n == 0) return;
    uint32_t prev = 0;
    for (size_t i = 0; i < n; ++i) {
        uint32_t d = docs[i];
        uint32_t gap = (i == 0) ? d : (d - prev);
        varint_encode_u32(gap, out);
        varint_encode_u32(tfs[i] ? tfs[i] : 1u, out);
        prev = d;
    }
}

inline bool decode_postings_gaps_tf(const uint8_t* p, const uint8_t* end, uint32_t df,
                                    DynArray<uint32_t>& docs,
                                    DynArray<uint32_t>& tfs) {
    docs.clear();
    tfs.clear();
    if (df == 0) return true;
    docs.reserve(df);
    tfs.reserve(df);
    uint32_t prev = 0;
    for (uint32_t i = 0; i < df; ++i) {
        uint32_t gap = 0, tf = 0;
        if (!varint_decode_u32(p, end, gap)) return false;
        if (!varint_decode_u32(p, end, tf)) return false;
        uint32_t d = (i == 0) ? gap : prev + gap;
        docs.push_back(d);
        tfs.push_back(tf ? tf : 1u);
        prev = d;
    }
    return true;
}