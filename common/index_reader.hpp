#pragma once
#include "binformat.hpp"
#include "dynarray.hpp"
#include "varint.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>

class IndexReader {
public:
    IndexReader() : data_(nullptr), size_(0) {}
    ~IndexReader() { clear(); }

    IndexReader(const IndexReader&) = delete;
    IndexReader& operator=(const IndexReader&) = delete;

    bool load(const char* path) {
        clear();
        FILE* f = std::fopen(path, "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz < (long)sizeof(BidxHeader)) { std::fclose(f); return false; }
        data_ = new char[(size_t)sz];
        size_ = (size_t)sz;
        if (std::fread(data_, 1, size_, f) != size_) {
            std::fclose(f); clear(); return false;
        }
        std::fclose(f);
        std::memcpy(&hdr_, data_, sizeof(hdr_));
        if (std::memcmp(hdr_.magic, "BIDX", 4) != 0) { clear(); return false; }
        return true;
    }

    void clear() {
        delete[] data_;
        data_ = nullptr;
        size_ = 0;
    }

    uint32_t n_docs() const { return hdr_.n_docs; }
    uint32_t n_terms() const { return hdr_.n_terms; }
    uint32_t flags() const { return hdr_.flags; }
    bool postings_compressed() const {
        return (hdr_.flags & BIDX_FLAG_GAP_VARINT) != 0;
    }
    bool has_tf() const { return (hdr_.flags & BIDX_FLAG_TF) != 0; }

    const char* str(uint32_t off) const {
        if (hdr_.strings_offset + off >= size_) return "";
        return data_ + hdr_.strings_offset + off;
    }

    const DocRec* doc(uint32_t id) const {
        if (id >= hdr_.n_docs) return nullptr;
        return reinterpret_cast<const DocRec*>(data_ + hdr_.docs_offset) + id;
    }

    uint32_t doc_len(uint32_t id) const {
        const DocRec* d = doc(id);
        if (!d) return 0;
        return d->reserved ? d->reserved : 1u;
    }

    const TermRec* term_rec(uint32_t i) const {
        if (i >= hdr_.n_terms) return nullptr;
        return reinterpret_cast<const TermRec*>(data_ + hdr_.terms_offset) + i;
    }

    int find_term(const char* term) const {
        const TermRec* tr =
            reinterpret_cast<const TermRec*>(data_ + hdr_.terms_offset);
        int lo = 0, hi = (int)hdr_.n_terms - 1;
        while (lo <= hi) {
            int mid = lo + (hi - lo) / 2;
            int c = std::strcmp(term, str(tr[mid].term_off));
            if (c == 0) return mid;
            if (c < 0) hi = mid - 1;
            else lo = mid + 1;
        }
        return -1;
    }

    // Только doc_id (для булевой алгебры).
    void get_postings(int term_idx, DynArray<uint32_t>& out) const {
        DynArray<uint32_t> tfs;
        get_postings_tf(term_idx, out, tfs);
    }

    // doc_id + tf. Если индекса без TF — tf=1.
    void get_postings_tf(int term_idx, DynArray<uint32_t>& docs,
                         DynArray<uint32_t>& tfs) const {
        docs.clear();
        tfs.clear();
        if (term_idx < 0 || (uint32_t)term_idx >= hdr_.n_terms) return;
        const TermRec& tr =
            reinterpret_cast<const TermRec*>(data_ + hdr_.terms_offset)[term_idx];
        const uint8_t* base = reinterpret_cast<const uint8_t*>(
            data_ + hdr_.postings_offset + tr.postings_rel);
        size_t len = tr.reserved;
        const uint8_t* end = base + (len ? len
            : (size_ - (hdr_.postings_offset + tr.postings_rel)));

        if (postings_compressed() && has_tf()) {
            decode_postings_gaps_tf(base, end, tr.df, docs, tfs);
            return;
        }
        if (postings_compressed()) {
            decode_postings_gaps(base, end, tr.df, docs);
            tfs.reserve(docs.size());
            for (size_t i = 0; i < docs.size(); ++i) tfs.push_back(1u);
            return;
        }
        // uncompressed u32 doc_ids
        const uint32_t* p = reinterpret_cast<const uint32_t*>(base);
        docs.reserve(tr.df);
        tfs.reserve(tr.df);
        for (uint32_t i = 0; i < tr.df; ++i) {
            docs.push_back(p[i]);
            tfs.push_back(1u);
        }
    }

private:
    char* data_;
    size_t size_;
    BidxHeader hdr_{};
};