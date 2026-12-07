#include "tokenizer.hpp"
#include <cctype>

bool Tokenizer::is_ascii_alpha(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
bool Tokenizer::is_ascii_digit(unsigned char c) {
    return c >= '0' && c <= '9';
}
bool Tokenizer::is_alnum(unsigned char c) {
    return is_ascii_alpha(c) || is_ascii_digit(c);
}
char Tokenizer::to_lower(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
    return (char)c;
}

void Tokenizer::tokenize(const std::string& text, std::vector<std::string>& out, TokenStats& st) {
    out.clear();
    const size_t n = text.size();
    size_t i = 0;
    std::string buf;
    buf.reserve(64);

    auto flush = [&]() {
        if (buf.empty()) return;
        // отбросить одиночные знаки, которые могли проскочить — уже не должны
        out.push_back(buf);
        st.token_count += 1;
        st.total_token_chars += buf.size();
        buf.clear();
    };

    while (i < n) {
        unsigned char c = (unsigned char)text[i];

        // начало потенциального токена: буква или цифра
        if (is_alnum(c)) {
            buf.clear();
            // число или слово
            bool saw_digit = is_ascii_digit(c);
            bool saw_alpha = is_ascii_alpha(c);
            buf.push_back(to_lower(c));
            ++i;

            while (i < n) {
                unsigned char d = (unsigned char)text[i];
                if (is_alnum(d)) {
                    if (is_ascii_digit(d)) saw_digit = true;
                    if (is_ascii_alpha(d)) saw_alpha = true;
                    buf.push_back(to_lower(d));
                    ++i;
                    continue;
                }
                // внутренний апостроф / дефис: только если дальше буква/цифра
                if ((d == '\'' || d == '-') && i + 1 < n && is_alnum((unsigned char)text[i + 1])) {
                    // для чисто числовых не берём дефис как часть (кроме 3.14 обрабатываем отдельно)
                    if (!saw_alpha && d == '-') break;
                    buf.push_back((char)d);
                    ++i;
                    continue;
                }
                // десятичная точка внутри числа: digit '.' digit
                if (d == '.' && saw_digit && !saw_alpha && i + 1 < n &&
                    is_ascii_digit((unsigned char)text[i + 1])) {
                    buf.push_back('.');
                    ++i;
                    continue;
                }
                break;
            }
            // убрать хвостовые ' или -
            while (!buf.empty() && (buf.back() == '\'' || buf.back() == '-')) buf.pop_back();
            if (!buf.empty()) flush();
            continue;
        }
        ++i; // разделитель
    }
}