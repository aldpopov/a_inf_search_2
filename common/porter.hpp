#pragma once
#include <cstddef>

size_t porter_stem_to(const char* in, size_t in_len, char* out, size_t out_cap);

inline const char* porter_stem_buf(const char* in, char* out, size_t out_cap) {
    size_t n = 0;
    if (in) while (in[n]) ++n;
    porter_stem_to(in ? in : "", n, out, out_cap);
    return out;
}