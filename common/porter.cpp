#include "porter.hpp"
#include <cstring>

namespace {

bool cons_char(const char* b, int i) {
    switch (b[i]) {
        case 'a': case 'e': case 'i': case 'o': case 'u': return false;
        case 'y': return (i == 0) ? true : !cons_char(b, i - 1);
        default: return true;
    }
}

// In-place Porter on mutable buffer b[0..n); returns new length.
size_t stem_word_c(char* b, size_t n) {
    if (n <= 2) return n;
    int k = (int)n - 1;
    int j = k;

    auto cons = [&](int i) { return cons_char(b, i); };
    auto m = [&]() {
        int cnt = 0, i = 0;
        while (true) {
            if (i > j) return cnt;
            if (!cons(i)) break;
            ++i;
        }
        ++i;
        while (true) {
            while (true) {
                if (i > j) return cnt;
                if (cons(i)) break;
                ++i;
            }
            ++i;
            ++cnt;
            while (true) {
                if (i > j) return cnt;
                if (!cons(i)) break;
                ++i;
            }
            ++i;
        }
    };
    auto vowelinstem = [&]() {
        for (int i = 0; i <= j; ++i) if (!cons(i)) return true;
        return false;
    };
    auto doublec = [&](int i) {
        if (i < 1) return false;
        if (b[i] != b[i - 1]) return false;
        return cons(i);
    };
    auto cvc_ = [&](int i) {
        if (i < 2 || !cons(i) || cons(i - 1) || !cons(i - 2)) return false;
        int ch = b[i];
        if (ch == 'w' || ch == 'x' || ch == 'y') return false;
        return true;
    };
    auto ends_ = [&](const char* s) {
        int l = 0;
        while (s[l]) ++l;
        int o = k - l + 1;
        if (o < 0) return false;
        for (int i = 0; i < l; ++i) if (b[o + i] != s[i]) return false;
        j = k - l;
        return true;
    };
    auto setto_ = [&](const char* s) {
        int l = 0;
        while (s[l]) ++l;
        int o = j + 1;
        for (int i = 0; i < l; ++i) b[o + i] = s[i];
        k = j + l;
        b[k + 1] = '\0';
    };
    auto r_ = [&](const char* s) { if (m() > 0) setto_(s); };

    // step 1a
    if (b[k] == 's') {
        if (ends_("sses")) k -= 2;
        else if (ends_("ies")) setto_("i");
        else if (k >= 1 && b[k - 1] != 's') k--;
    }
    // step 1b
    if (ends_("eed")) {
        if (m() > 0) k--;
    } else if ((ends_("ed") || ends_("ing")) && vowelinstem()) {
        k = j;
        b[k + 1] = '\0';
        if (ends_("at")) setto_("ate");
        else if (ends_("bl")) setto_("ble");
        else if (ends_("iz")) setto_("ize");
        else if (doublec(k)) {
            k--;
            b[k + 1] = '\0';
            int ch = b[k];
            if (ch == 'l' || ch == 's' || ch == 'z') {
                k++;
                b[k + 1] = '\0';
            }
        } else if (m() == 1 && cvc_(k)) {
            setto_("e");
        }
    }
    // step 1c
    j = k;
    if (ends_("y") && vowelinstem()) b[k] = 'i';

    // step 2
    j = k;
    if (k >= 1) {
        switch (b[k - 1]) {
            case 'a':
                if (ends_("ational")) { r_("ate"); break; }
                if (ends_("tional")) { r_("tion"); break; }
                break;
            case 'c':
                if (ends_("enci")) { r_("ence"); break; }
                if (ends_("anci")) { r_("ance"); break; }
                break;
            case 'e':
                if (ends_("izer")) { r_("ize"); break; }
                break;
            case 'l':
                if (ends_("bli")) { r_("ble"); break; }
                if (ends_("alli")) { r_("al"); break; }
                if (ends_("entli")) { r_("ent"); break; }
                if (ends_("eli")) { r_("e"); break; }
                if (ends_("ousli")) { r_("ous"); break; }
                break;
            case 'o':
                if (ends_("ization")) { r_("ize"); break; }
                if (ends_("ation")) { r_("ate"); break; }
                if (ends_("ator")) { r_("ate"); break; }
                break;
            case 's':
                if (ends_("alism")) { r_("al"); break; }
                if (ends_("iveness")) { r_("ive"); break; }
                if (ends_("fulness")) { r_("ful"); break; }
                if (ends_("ousness")) { r_("ous"); break; }
                break;
            case 't':
                if (ends_("aliti")) { r_("al"); break; }
                if (ends_("iviti")) { r_("ive"); break; }
                if (ends_("biliti")) { r_("ble"); break; }
                break;
            case 'g':
                if (ends_("logi")) { r_("log"); break; }
                break;
        }
    }
    b[k + 1] = '\0';

    // step 3
    j = k;
    switch (b[k]) {
        case 'e':
            if (ends_("icate")) { r_("ic"); break; }
            if (ends_("ative")) { r_(""); break; }
            if (ends_("alize")) { r_("al"); break; }
            break;
        case 'i':
            if (ends_("iciti")) { r_("ic"); break; }
            break;
        case 'l':
            if (ends_("ical")) { r_("ic"); break; }
            if (ends_("ful")) { r_(""); break; }
            break;
        case 's':
            if (ends_("ness")) { r_(""); break; }
            break;
    }
    b[k + 1] = '\0';

    // step 4
    j = k;
    if (k >= 1) {
        switch (b[k - 1]) {
            case 'a':
                if (ends_("al")) break;
                return (size_t)(j + 1);
            case 'c':
                if (ends_("ance")) break;
                if (ends_("ence")) break;
                return (size_t)(k + 1);
            case 'e':
                if (ends_("er")) break;
                return (size_t)(k + 1);
            case 'i':
                if (ends_("ic")) break;
                return (size_t)(k + 1);
            case 'l':
                if (ends_("able")) break;
                if (ends_("ible")) break;
                return (size_t)(k + 1);
            case 'n':
                if (ends_("ant")) break;
                if (ends_("ement")) break;
                if (ends_("ment")) break;
                if (ends_("ent")) break;
                return (size_t)(k + 1);
            case 'o':
                if (ends_("ion") && j >= 0 && (b[j] == 's' || b[j] == 't')) break;
                if (ends_("ou")) break;
                return (size_t)(k + 1);
            case 's':
                if (ends_("ism")) break;
                return (size_t)(k + 1);
            case 't':
                if (ends_("ate")) break;
                if (ends_("iti")) break;
                return (size_t)(k + 1);
            case 'u':
                if (ends_("ous")) break;
                return (size_t)(k + 1);
            case 'v':
                if (ends_("ive")) break;
                return (size_t)(k + 1);
            case 'z':
                if (ends_("ize")) break;
                return (size_t)(k + 1);
            default:
                return (size_t)(k + 1);
        }
        if (m() > 1) {
            k = j;
            b[k + 1] = '\0';
        }
    }

    // step 5
    j = k;
    if (b[k] == 'e') {
        int a = m();
        if (a > 1 || (a == 1 && !cvc_(k - 1))) {
            k--;
            b[k + 1] = '\0';
        }
    }
    if (b[k] == 'l' && doublec(k) && m() > 1) {
        k--;
        b[k + 1] = '\0';
    }

    return (size_t)(k + 1);
}

} // namespace

size_t porter_stem_to(const char* in, size_t in_len, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    if (!in) in = "";

    auto copy_out = [&](const char* src, size_t n) -> size_t {
        size_t m = n;
        if (m + 1 > out_cap) m = out_cap - 1;
        if (m) std::memcpy(out, src, m);
        out[m] = '\0';
        return m;
    };

    if (in_len <= 2) return copy_out(in, in_len);

    for (size_t i = 0; i < in_len; ++i) {
        char c = in[i];
        if (!((c >= 'a' && c <= 'z') || c == '\'')) return copy_out(in, in_len);
    }

    char tmp[512];
    size_t w = 0;
    for (size_t i = 0; i < in_len && w + 1 < sizeof(tmp); ++i) {
        if (in[i] != '\'') tmp[w++] = in[i];
    }
    tmp[w] = '\0';
    if (w <= 2) return copy_out(tmp, w);

    size_t nn = stem_word_c(tmp, w);
    tmp[nn] = '\0';
    return copy_out(tmp, nn);
}