#pragma once
#include <string>

// Классический Porter Stemmer (English), компактная реализация.
// Вход: lower-case ASCII слово. Выход: основа.
std::string porter_stem(const std::string& word);