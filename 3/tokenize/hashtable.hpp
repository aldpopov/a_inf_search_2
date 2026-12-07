#pragma once
// Собственная хэш-таблица string -> uint64_t (цепочки).
// Без std::unordered_map / std::map. STL: только string/vector для токенов снаружи.

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <utility>

class StringU64HashTable {
public:
    struct Entry {
        char* key;
        uint64_t value;
        Entry* next;
        Entry() : key(nullptr), value(0), next(nullptr) {}
    };

    explicit StringU64HashTable(size_t buckets = 1 << 16)
        : n_buckets_(buckets), size_(0), buckets_(nullptr) {
        buckets_ = new Entry*[n_buckets_];
        for (size_t i = 0; i < n_buckets_; ++i) buckets_[i] = nullptr;
    }

    ~StringU64HashTable() {
        clear();
        delete[] buckets_;
    }

    StringU64HashTable(const StringU64HashTable&) = delete;
    StringU64HashTable& operator=(const StringU64HashTable&) = delete;

    void clear() {
        for (size_t i = 0; i < n_buckets_; ++i) {
            Entry* e = buckets_[i];
            while (e) {
                Entry* n = e->next;
                delete[] e->key;
                delete e;
                e = n;
            }
            buckets_[i] = nullptr;
        }
        size_ = 0;
    }

    // Увеличить счётчик на 1; вернуть новое значение.
    uint64_t increment(const char* key, size_t len) {
        maybe_rehash();
        size_t h = hash(key, len) % n_buckets_;
        for (Entry* e = buckets_[h]; e; e = e->next) {
            if (std::strcmp(e->key, key) == 0) {
                e->value += 1;
                return e->value;
            }
        }
        Entry* ne = new Entry();
        ne->key = new char[len + 1];
        std::memcpy(ne->key, key, len);
        ne->key[len] = '\0';
        ne->value = 1;
        ne->next = buckets_[h];
        buckets_[h] = ne;
        ++size_;
        return 1;
    }

    uint64_t get(const char* key) const {
        size_t len = std::strlen(key);
        size_t h = hash(key, len) % n_buckets_;
        for (Entry* e = buckets_[h]; e; e = e->next) {
            if (std::strcmp(e->key, key) == 0) return e->value;
        }
        return 0;
    }

    size_t size() const { return size_; }

    // Собрать все пары (для сортировки частот снаружи).
    void collect(std::vector<std::pair<std::string, uint64_t>>& out) const {
        out.clear();
        out.reserve(size_);
        for (size_t i = 0; i < n_buckets_; ++i) {
            for (Entry* e = buckets_[i]; e; e = e->next) {
                out.emplace_back(e->key, e->value);
            }
        }
    }

private:
    static size_t hash(const char* s, size_t n) {
        // FNV-1a 64-bit
        uint64_t h = 14695981039346656037ULL;
        for (size_t i = 0; i < n; ++i) {
            h ^= (unsigned char)s[i];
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
                size_t len = std::strlen(e->key);
                size_t h = hash(e->key, len) % nb;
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