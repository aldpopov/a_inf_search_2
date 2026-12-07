#pragma once
#include <cstddef>

// Собственный QuickSort (+ insertion для маленьких кусков).
template <typename T, typename Less>
void insertion_sort(T* a, size_t n, Less less) {
    for (size_t i = 1; i < n; ++i) {
        T x = a[i];
        size_t j = i;
        while (j > 0 && less(x, a[j - 1])) {
            a[j] = a[j - 1];
            --j;
        }
        a[j] = x;
    }
}

template <typename T, typename Less>
void quick_sort_rec(T* a, size_t n, Less less) {
    while (n > 16) {
        T pivot = a[n / 2];
        size_t i = 0, j = n - 1;
        for (;;) {
            while (less(a[i], pivot)) ++i;
            while (less(pivot, a[j])) --j;
            if (i >= j) break;
            T tmp = a[i]; a[i] = a[j]; a[j] = tmp;
            ++i; if (j == 0) break; --j;
        }
        size_t left = i;
        // recurse smaller side first
        if (left < n - left) {
            quick_sort_rec(a, left, less);
            a += left;
            n -= left;
        } else {
            quick_sort_rec(a + left, n - left, less);
            n = left;
        }
    }
    insertion_sort(a, n, less);
}

template <typename T, typename Less>
void quick_sort(T* a, size_t n, Less less) {
    if (n < 2) return;
    quick_sort_rec(a, n, less);
}