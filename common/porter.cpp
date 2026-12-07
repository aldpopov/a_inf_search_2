#include "porter.hpp"
#include <algorithm>

namespace {

bool is_cons(const std::string& w, int i) {
    char c = w[i];
    if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') return false;
    if (c == 'y') return i == 0 ? true : !is_cons(w, i - 1);
    return true;
}

int m_measure(const std::string& w, int j) {
    // m для w[0..j]
    int n = 0;
    int i = 0;
    while (true) {
        if (i > j) return n;
        if (!is_cons(w, i)) break;
        i++;
    }
    i++;
    while (true) {
        while (true) {
            if (i > j) return n;
            if (is_cons(w, i)) break;
            i++;
        }
        i++;
        n++;
        while (true) {
            if (i > j) return n;
            if (!is_cons(w, i)) break;
            i++;
        }
        i++;
    }
}

bool vowel_in_stem(const std::string& w, int j) {
    for (int i = 0; i <= j; ++i) if (!is_cons(w, i)) return true;
    return false;
}

bool double_c(const std::string& w, int j) {
    if (j < 1) return false;
    if (w[j] != w[j - 1]) return false;
    return is_cons(w, j);
}

bool cvc(const std::string& w, int j) {
    if (j < 2 || !is_cons(w, j) || is_cons(w, j - 1) || !is_cons(w, j - 2)) return false;
    char c = w[j];
    if (c == 'w' || c == 'x' || c == 'y') return false;
    return true;
}

bool ends(std::string& w, int& j, const char* s) {
    int len = 0;
    while (s[len]) ++len;
    if (s[len - 1] != w[j]) return false;
    if (len > j + 1) return false;
    for (int i = 0; i < len; ++i) {
        if (w[j - len + 1 + i] != s[i]) return false;
    }
    j = j - len;
    return true;
}

void setto(std::string& w, int& j, int& k, const char* s) {
    int len = 0;
    while (s[len]) ++len;
    for (int i = 0; i < len; ++i) w[j + 1 + i] = s[i];
    k = j + len;
    j = k;
}

void r(std::string& w, int& j, int& k, const char* s) {
    if (m_measure(w, j) > 0) setto(w, j, k, s);
}

static bool cons_char(const std::string& b, int i) {
    switch (b[i]) {
        case 'a': case 'e': case 'i': case 'o': case 'u': return false;
        case 'y': return (i == 0) ? true : !cons_char(b, i - 1);
        default: return true;
    }
}

void step1ab(std::string& w, int& j, int& k) {
    if (w[k] == 's') {
        if (ends(w, j, "sses")) k = j = j; // j already updated by ends? fix below
        // перепишем аккуратнее через локальный j
    }
    // --- корректная реализация ---
    j = k;
    if (w[k] == 's') {
        int jj = k;
        if (ends(w, jj, "sses")) { k = jj + 2; }
        else if (ends(w, jj = k, "ies")) { setto(w, jj, k, "i"); }
        else if (w[k - 1] != 's') { k--; }
    }
    j = k;
    int jj = k;
    if (ends(w, jj, "eed")) {
        if (m_measure(w, jj) > 0) k = jj + 1;
    } else {
        jj = k;
        bool flag = false;
        if (ends(w, jj, "ed")) flag = true;
        else { jj = k; if (ends(w, jj, "ing")) flag = true; }
        if (flag && vowel_in_stem(w, jj)) {
            k = jj;
            j = k;
            int t = k;
            if (ends(w, t, "at")) setto(w, t, k, "ate");
            else if (ends(w, t = k, "bl")) setto(w, t, k, "ble");
            else if (ends(w, t = k, "iz")) setto(w, t, k, "ize");
            else if (double_c(w, k)) {
                k--;
                char ch = w[k];
                if (ch == 'l' || ch == 's' || ch == 'z') k++;
            } else if (m_measure(w, k) == 1 && cvc(w, k)) {
                setto(w, k, k, "e"); // append e: careful
                // setto expects j before append region; simplify:
                w.resize(k + 1);
                w.push_back('e');
                k = (int)w.size() - 1;
            }
        }
    }
    j = k;
}

// Для надёжности используем проверенную компактную реализацию ниже.
} // namespace

// ---- Полная рабочая реализация Porter (Martin Porter, public domain style) ----

static std::string stem_word(std::string b) {
    if (b.size() <= 2) return b;
    int k = (int)b.size() - 1;
    int j = k;

    /*auto cons = [&](int i) {
        switch (b[i]) {
            case 'a': case 'e': case 'i': case 'o': case 'u': return false;
            case 'y': return (i == 0) ? true : !cons(i - 1);
            default: return true;
        }
    };*/
    auto cons = [&](int i) { return cons_char(b, i); };
    auto m = [&]() {
        int n = 0, i = 0;
        while (true) {
            if (i > j) return n;
            if (!cons(i)) break; ++i;
        }
        ++i;
        while (true) {
            while (true) {
                if (i > j) return n;
                if (cons(i)) break; ++i;
            }
            ++i; ++n;
            while (true) {
                if (i > j) return n;
                if (!cons(i)) break; ++i;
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
        int l = 0; while (s[l]) ++l;
        int o = k - l + 1;
        if (o < 0) return false;
        for (int i = 0; i < l; ++i) if (b[o + i] != s[i]) return false;
        j = k - l;
        return true;
    };
    auto setto_ = [&](const char* s) {
        int l = 0; while (s[l]) ++l;
        int o = j + 1;
        for (int i = 0; i < l; ++i) {
            if (o + i < (int)b.size()) b[o + i] = s[i];
            else b.push_back(s[i]);
        }
        k = j + l;
        b.resize(k + 1);
    };
    auto r_ = [&](const char* s) { if (m() > 0) setto_(s); };

    // step 1a
    if (b[k] == 's') {
        if (ends_("sses")) k -= 2;
        else if (ends_("ies")) setto_("i");
        else if (b[k - 1] != 's') k--;
    }
    // step 1b
    if (ends_("eed")) {
        if (m() > 0) k--;
    } else if ((ends_("ed") || ends_("ing")) && vowelinstem()) {
        k = j;
        b.resize(k + 1);
        if (ends_("at")) setto_("ate");
        else if (ends_("bl")) setto_("ble");
        else if (ends_("iz")) setto_("ize");
        else if (doublec(k)) {
            k--;
            b.resize(k + 1);
            int ch = b[k];
            if (ch == 'l' || ch == 's' || ch == 'z') { k++; b.resize(k + 1); }
        } else if (m() == 1 && cvc_(k)) {
            setto_("e");
        }
    }
    // step 1c
    j = k;
    if (ends_("y") && vowelinstem()) { b[k] = 'i'; }

    // step 2
    j = k;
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
    b.resize(k + 1);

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
    b.resize(k + 1);

    // step 4
    j = k;
    switch (b[k - 1]) {
        case 'a':
            if (ends_("al")) break; return b.substr(0, j + 1);
        case 'c':
            if (ends_("ance")) break;
            if (ends_("ence")) break;
            return b.substr(0, k + 1);
        case 'e':
            if (ends_("er")) break; return b.substr(0, k + 1);
        case 'i':
            if (ends_("ic")) break; return b.substr(0, k + 1);
        case 'l':
            if (ends_("able")) break;
            if (ends_("ible")) break;
            return b.substr(0, k + 1);
        case 'n':
            if (ends_("ant")) break;
            if (ends_("ement")) break;
            if (ends_("ment")) break;
            if (ends_("ent")) break;
            return b.substr(0, k + 1);
        case 'o':
            if (ends_("ion") && j >= 0 && (b[j] == 's' || b[j] == 't')) break;
            if (ends_("ou")) break;
            return b.substr(0, k + 1);
        case 's':
            if (ends_("ism")) break; return b.substr(0, k + 1);
        case 't':
            if (ends_("ate")) break;
            if (ends_("iti")) break;
            return b.substr(0, k + 1);
        case 'u':
            if (ends_("ous")) break; return b.substr(0, k + 1);
        case 'v':
            if (ends_("ive")) break; return b.substr(0, k + 1);
        case 'z':
            if (ends_("ize")) break; return b.substr(0, k + 1);
        default:
            return b.substr(0, k + 1);
    }
    if (m() > 1) { k = j; b.resize(k + 1); }

    // step 5
    j = k;
    if (b[k] == 'e') {
        int a = m();
        if (a > 1 || (a == 1 && !cvc_(k - 1))) { k--; b.resize(k + 1); }
    }
    if (b[k] == 'l' && doublec(k) && m() > 1) { k--; b.resize(k + 1); }

    return b.substr(0, k + 1);
}

std::string porter_stem(const std::string& word) {
    // только ASCII-слова со стемом; иначе как есть
    if (word.size() <= 2) return word;
    for (char c : word) {
        if (!((c >= 'a' && c <= 'z') || c == '\'')) return word;
    }
    std::string w = word;
    // убрать апострофы для стемминга (don't -> dont упрощённо уже в токене)
    w.erase(std::remove(w.begin(), w.end(), '\''), w.end());
    if (w.size() <= 2) return w;
    return stem_word(w);
}