#pragma once
#include <string>
#include <vector>
#include <cstdint>

struct TokenStats {
    uint64_t token_count = 0;
    uint64_t total_token_chars = 0;
};

class Tokenizer {
public:
    void tokenize(const std::string& text, std::vector<std::string>& out, TokenStats& st);

private:
    static bool is_ascii_alpha(unsigned char c);
    static bool is_ascii_digit(unsigned char c);
    static bool is_alnum(unsigned char c);
    static char to_lower(unsigned char c);
};