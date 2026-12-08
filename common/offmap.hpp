#pragma once
#include <cstdint>
#include <cstring>

// Hash map: uint32_t key -> uint32_t value. Без STL, без указателей в StringPool.
class U32U32HashMap {
public:
    struct Entry {
        uint32_t key;
        uint32_t value;
        Entry* next;
    };

    explicit U32U32HashMap(size_t buckets = 1u << 16)
        : n_buckets_(buckets), size_(0), buckets_(nullptr) {
        buckets_ = new Entry*[n_buckets_];
        for (size_t i = 0; i < n_buckets_; ++i) buckets_[i] = nullptr;
    }

    ~U32U32HashMap() {
        clear();
        delete[] buckets_;
    }

    U32U32HashMap(const U32U32HashMap&) = delete;
    U32U32HashMap& operator=(const U32U32HashMap&) = delete;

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
    uint32_t* find_or_insert(uint32_t key) {
        maybe_rehash();
        size_t h = key % n_buckets_;
        for (Entry* e = buckets_[h]; e; e = e->next) {
            if (e->key == key) return &e->value;
        }
        Entry* ne = new Entry();
        ne->key = key;
        ne->value = 0;
        ne->next = buckets_[h];
        buckets_[h] = ne;
        ++size_;
        return &ne->value;
    }

    size_t size() const { return size_; }

private:
    void maybe_rehash() {
        if (size_ * 2 < n_buckets_) return;
        size_t nb = n_buckets_ * 2;
        Entry** nbuckets = new Entry*[nb];
        for (size_t i = 0; i < nb; ++i) nbuckets[i] = nullptr;
        for (size_t i = 0; i < n_buckets_; ++i) {
            Entry* e = buckets_[i];
            while (e) {
                Entry* next = e->next;
                size_t h = e->key % nb;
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