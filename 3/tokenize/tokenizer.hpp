#pragma once
#include <string>
#include <vector>
#include <cstdint>

// Правила токенизации (см. отчёт):
// 1) нижний регистр (ASCII + базовая латиница)
// 2) токен = последовательность [a-z0-9] и внутренних апострофов/дефисов
//    вида letter('|-)*letter, без ведущих/хвостовых дефисов
// 3) числа: целые и десятичные (12, 3.14) — один токен
// 4) C++-подобные идентификаторы: vector, std, nullptr — как обычные слова
// 5) всё остальное (пунктуация, скобки, операторы) — разделители
// 6) минимальная длина токена: 1; отбрасываем чисто цифровые токены длины 1
//    по желанию (здесь оставляем все >= 1, кроме пустых)

struct TokenStats {
    uint64_t token_count = 0;
    uint64_t total_token_chars = 0;
};

class Tokenizer {
public:
    // Токенизирует текст, пишет токены в out (уже в lower-case).
    void tokenize(const std::string& text, std::vector<std::string>& out, TokenStats& st);

private:
    static bool is_ascii_alpha(unsigned char c);
    static bool is_ascii_digit(unsigned char c);
    static bool is_alnum(unsigned char c);
    static char to_lower(unsigned char c);
};