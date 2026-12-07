#pragma once
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <new>

// Динамический массив без std::vector (для индексных структур).
template <typename T>
class DynArray {
public:
    DynArray() : data_(nullptr), size_(0), cap_(0) {}
    ~DynArray() { clear_free(); }

    DynArray(const DynArray&) = delete;
    DynArray& operator=(const DynArray&) = delete;

    DynArray(DynArray&& o) noexcept : data_(o.data_), size_(o.size_), cap_(o.cap_) {
        o.data_ = nullptr; o.size_ = o.cap_ = 0;
    }
    DynArray& operator=(DynArray&& o) noexcept {
        if (this != &o) {
            clear_free();
            data_ = o.data_; size_ = o.size_; cap_ = o.cap_;
            o.data_ = nullptr; o.size_ = o.cap_ = 0;
        }
        return *this;
    }

    void clear() { size_ = 0; }
    void clear_free() {
        if (data_) {
            for (size_t i = 0; i < size_; ++i) data_[i].~T();
            ::operator delete(data_);
            data_ = nullptr;
        }
        size_ = cap_ = 0;
    }

    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    T& operator[](size_t i) { return data_[i]; }
    const T& operator[](size_t i) const { return data_[i]; }
    T* data() { return data_; }
    const T* data() const { return data_; }

    void push_back(const T& v) {
        ensure(size_ + 1);
        new (data_ + size_) T(v);
        ++size_;
    }
    void push_back(T&& v) {
        ensure(size_ + 1);
        new (data_ + size_) T(static_cast<T&&>(v));
        ++size_;
    }

    void reserve(size_t n) { ensure(n); }

    void resize(size_t n) {
        ensure(n);
        if (n > size_) {
            for (size_t i = size_; i < n; ++i) new (data_ + i) T();
        } else {
            for (size_t i = n; i < size_; ++i) data_[i].~T();
        }
        size_ = n;
    }

private:
    void ensure(size_t need) {
        if (need <= cap_) return;
        size_t nc = cap_ ? cap_ * 2 : 8;
        while (nc < need) nc *= 2;
        T* nd = static_cast<T*>(::operator new(nc * sizeof(T)));
        for (size_t i = 0; i < size_; ++i) {
            new (nd + i) T(static_cast<T&&>(data_[i]));
            data_[i].~T();
        }
        ::operator delete(data_);
        data_ = nd;
        cap_ = nc;
    }

    T* data_;
    size_t size_;
    size_t cap_;
};