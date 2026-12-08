#include "tokenizer.hpp"
#include "porter.hpp"
#include "dynarray.hpp"
#include "hashmap.hpp"
#include "strpool.hpp"
#include "sort.hpp"
#include "binformat.hpp"
#include "ownstr.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

// STL (string/vector) — только на границе Tokenizer (допустимо по заданию).

struct DocMeta {
    OwnStr id, url, source, title, path;
};

static bool read_all(const char* path, DynArray<char>& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) { std::fclose(f); return false; }
    long sz = std::ftell(f);
 ... [truncated]