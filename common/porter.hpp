#pragma once
#include <cstddef>

// Классический Porter Stemmer (English) без STL.
// out — буфер не короче out_cap; результат NUL-терминирован.
// Возвращает длину основы (без NUL).
size_t porter_stem_to(const char* in, size_t in_len, char* out, size_t out_cap);

// Стеммит C-строку in в out (обычно out_cap >= 256).
inline const char* porter_stem_buf(const char* in, char* out, size_t out_cap) {
    size_t n = 0;
    if (in) while (in[n]) ++n;
    porter_stem_to(in ? in : "", n, out, out_cap);
    return out;
}