#include "tokenizer.hpp"
#include "porter.hpp"
#include "hashtable.hpp"
#include "sort.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <utility>
#include <sys/stat.h>

// ЛР3 — токенизация: STL (string/vector) разрешён заданием.
// Частоты — своя hashtable; сортировка вывода — свой quick_sort.

static bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    std::streamoff sz = in.tellg();
    in.seekg(0, std::ios::beg);
    out.resize((size_t)sz);
    i... [truncated]