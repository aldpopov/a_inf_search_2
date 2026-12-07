#pragma once
#include "dynarray.hpp"
#include <cstdint>
#include <cstring>

// string (в пуле / внешний ключ) -> u32 value. Цепочки, FNV-1a. Без STL-map.
class StrU32HashMap {
public:
    struct Entry {
        const char* key; // не владеем, либо ключ в string pool
        uint32_t value;
        Entry* next;
    };

    explicit StrU32HashMap(size_t buckets = 1u << 16)
        : n_buckets_(buckets), size_(0), buckets_(nullptr) {
        buckets_ = new Entry*[n_buckets_];
        for (size_t i = 0; i < n_buckets_; ++i) buckets_[i] = nullptr;
    }
    ~StrU32HashMap() { clear(); delete[] buckets_; }

    StrU32HashMap(const StrU32HashMap&) = delete;
    StrU32HashMap& operator=(const StrU32HashMap&) = delete;

    void clear() {
        for (size_t i = 0; i < n_buckets_; ++i) {
            Entry* e = buckets_[i];
            while (e) {
                Entry* n = e->next;
                delete e;
                e = n;
            }
            buckets_[i] = nullptr;
        }
        size_ = 0;
    }

    // Найти или вставить value=0; вернуть указатель на value.
    uint32_t* find_or_insert(const char* key) {
        maybe_rehash();
        size_t h = hash(key) % n_buckets_;
        for (Entry* e = buckets_[h]; e; e = e->next) {
            if (std::strcmp(e->key, key) == 0) return &e->value;
        }
        Entry* ne = new Entry();
        ne->key = key;
        ne->value = 0;
        ne->next = buckets_[h];
        buckets_[h] = ne;
        ++size_;
        return &ne->value;
    }

    bool get(const char* key, uint32_t& out) const {
        size_t h = hash(key) % n_buckets_;
        for (Entry* e = buckets_[h]; e; e = e->next) {
            if (std::strcmp(e->key, key) == 0) { out = e->value; return true; }
        }
        return false;
    }

    size_t size() const { return size_; }

    template <typename Fn>
    void for_each(Fn fn) const {
        for (size_t i = 0; i < n_buckets_; ++i)
            for (Entry* e = buckets_[i]; e; e = e->next)
                fn(e->key, e->value);
    }

private:
    static size_t hash(const char* s) {
        uint64_t h = 14695981039346656037ULL;
        for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
            h ^= *p;
            h *= 1099511628211ULL;
        }
        return (size_t)h;
    }

    void maybe_rehash() {
        if (size_ * 2 < n_buckets_) return;
        size_t nb = n_buckets_ * 2;
        Entry** nbuckets = new Entry*[nb];
        for (size_t i = 0; i < nb; ++i) nbuckets[i] = nullptr;
        for (size_t i = 0; i < n_buckets_; ++i) {
            Entry* e = buckets_[i];
            while (e) {
                Entry* next = e->next;
                size_t h = hash(e->key) % nb;
                e->next = nbuckets[h];
                nbuckets[h] = e;
                e = next;
            }
        }
        delete[] buckets_;
        buckets_ = nbuckets;
        n_buckets_ = nb;
    }

    size_t n_buckets_;
    size_t size_;
    Entry** buckets_;
};