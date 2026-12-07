#pragma once
#include "dynarray.hpp"
#include <cstdint>
#include <cstring>

// Пул строк + открытая адресация offset по содержимому (без STL).
class StringPool {
public:
    struct Slot {
        uint32_t off;
        uint32_t hash;
        bool used;
    };

    StringPool() : n_(0), slots_(nullptr), nslots_(0) {
        bytes_.push_back('\0'); // offset 0 = ""
        rehash(1u << 16);
    }
    ~StringPool() { delete[] slots_; }

    StringPool(const StringPool&) = delete;
    StringPool& operator=(const StringPool&) = delete;

    uint32_t intern(const char* s) {
        if (!s) s = "";
        size_t len = std::strlen(s);
        return intern(s, len);
    }

    uint32_t intern(const char* s, size_t len) {
        uint32_t h = hash(s, len);
        if (n_ * 2 >= nslots_) rehash(nslots_ ? nslots_ * 2 : 1024);
        size_t i = h % nslots_;
        for (;;) {
            Slot& sl = slots_[i];
            if (!sl.used) {
                uint32_t off = (uint32_t)bytes_.size();
                for (size_t k = 0; k < len; ++k) bytes_.push_back(s[k]);
                bytes_.push_back('\0');
                sl.used = true;
                sl.off = off;
                sl.hash = h;
                ++n_;
                return off;
            }
            if (sl.hash == h && std::strcmp(bytes_.data() + sl.off, s) == 0)
                return sl.off;
            i = (i + 1) % nslots_;
        }
    }

    const char* get(uint32_t off) const {
        if (off >= bytes_.size()) return "";
        return bytes_.data() + off;
    }
    const char* data() const { return bytes_.data(); }
    size_t bytes_size() const { return bytes_.size(); }

private:
    static uint32_t hash(const char* s, size_t n) {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; ++i) {
            h ^= (unsigned char)s[i];
            h *= 16777619u;
        }
        return h;
    }

    void rehash(size_t ns) {
        Slot* old = slots_;
        size_t oldn = nslots_;
        slots_ = new Slot[ns];
        nslots_ = ns;
        for (size_t i = 0; i < ns; ++i) {
            slots_[i].used = false;
            slots_[i].off = 0;
            slots_[i].hash = 0;
        }
        n_ = 0;
        for (size_t i = 0; i < oldn; ++i) {
            if (!old[i].used) continue;
            const char* s = bytes_.data() + old[i].off;
            uint32_t h = old[i].hash;
            size_t j = h % nslots_;
            for (;;) {
                if (!slots_[j].used) {
                    slots_[j] = old[i];
                    ++n_;
                    break;
                }
                j = (j + 1) % nslots_;
            }
        }
        delete[] old;
    }

    DynArray<char> bytes_;
    Slot* slots_;
    size_t nslots_;
    size_t n_;
};