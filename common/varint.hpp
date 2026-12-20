#pragma once
#include "dynarray.hpp"
#include <cstdint>
#include <cstddef>

// LEB128 unsigned (as in protobuf/DWARF). Без STL.
// Кодирует uint32_t: 1..5 байт.

inline void varint_encode_u32(uint32_t v, DynArray<uint8_t>& out) {
    while (v >= 0x80u) {
        out.push_back(static_cast<uint8_t>((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
    out.push_back(static_cast<uint8_t>(v));
}

// Читает varint из p, продвигает p. Возвращает false при выходе за end.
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

// Записать постинг-список как gaps: g0=d0, g_i = d_i - d_{i-1}, каждый g — varint.
inline void postings_encode_gaps(const uint32_t* docs, uint32_t df, DynArray<uint8_t>& out) {
    uint32_t prev = 0;
    for (uint32_t i = 0; i < df; ++i) {
        uint32_t d = docs[i];
        uint32_t gap = d - prev;
        prev = d;
        varint_encode_u32(gap, out);
    }
}

// Декодировать df gaps в абсолютные doc_id (по возрастанию).
inline bool postings_decode_gaps(const uint8_t* p, const uint8_t* end, uint32_t df,
                                 DynArray<uint32_t>& out) {
    out.clear();
    out.reserve(df);
    uint32_t cur = 0;
    for (uint32_t i = 0; i < df; ++i) {
        uint32_t gap = 0;
        if (!varint_decode_u32(p, end, gap)) return false;
        cur += gap;
        out.push_back(cur);
    }
    return true;
}
