#pragma once
#include <cstring>
#include <cstdlib>

// Владеющая NUL-строка без std::string (для индексатора/меты).
class OwnStr {
public:
    OwnStr() : p_(nullptr) {}
    explicit OwnStr(const char* s) : p_(nullptr) { assign(s); }
    OwnStr(const OwnStr& o) : p_(nullptr) { assign(o.p_); }
    OwnStr& operator=(const OwnStr& o) {
        if (this != &o) assign(o.p_);
        return *this;
    }
    OwnStr(OwnStr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    OwnStr& operator=(OwnStr&& o) noexcept {
        if (this != &o) {
            clear();
            p_ = o.p_;
            o.p_ = nullptr;
        }
        return *this;
    }
    ~OwnStr() { clear(); }

    void clear() {
        std::free(p_);
        p_ = nullptr;
    }

    void assign(const char* s) {
        clear();
        if (!s) s = "";
        size_t n = std::strlen(s);
        p_ = static_cast<char*>(std::malloc(n + 1));
        if (p_) std::memcpy(p_, s, n + 1);
    }

    void assign(const char* s, size_t n) {
        clear();
        p_ = static_cast<char*>(std::malloc(n + 1));
        if (p_) {
            if (n && s) std::memcpy(p_, s, n);
            p_[n] = '\0';
        }
    }

    const char* c_str() const { return p_ ? p_ : ""; }
    bool empty() const { return !p_ || !p_[0]; }

private:
    char* p_;
};