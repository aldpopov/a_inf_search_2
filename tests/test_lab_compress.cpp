#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "../common/binformat.hpp"
#include "../common/dynarray.hpp"
#include "../common/index_reader.hpp"
#include "../common/varint.hpp"

namespace {

std::string repo_root() {
    char buf[4096];
    if (!getcwd(buf, sizeof(buf))) return "..";
    std::string cwd = buf;
    if (cwd.size() >= 5 && cwd.substr(cwd.size() - 5) == "tests")
        return cwd.substr(0, cwd.size() - 5);
    if (access((cwd + "/4/indexer/build_index").c_str(), X_OK) == 0)
        return cwd;
    return cwd + "/..";
}

std::string indexer_bin() { return repo_root() + "/4/indexer/build_index"; }
std::string search_bin() { return repo_root() + "/5/search/boolean_search"; }
std::string report_bin() { return repo_root() + "/4/tools/postings_report"; }

bool exists_file(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool exists_dir(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool mkdir_p(const std::string& path) {
    if (path.empty() || path == "/") return true;
    if (exists_dir(path)) return true;

    std::string cur;
    if (!path.empty() && path[0] == '/') cur = "/";

    std::stringstream ss(path);
    std::string part;
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        if (cur.empty() || cur == "/") cur += part;
        else cur += "/" + part;
        if (exists_dir(cur)) continue;
        if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
            ADD_FAILURE() << "mkdir(" << cur << ") failed: " << std::strerror(errno);
            return false;
        }
    }
    return exists_dir(path);
}

std::string make_tmpdir() {
    char tmpl[] = "/tmp/lab_compress_gtest_XXXXXX";
    char* p = mkdtemp(tmpl);
    if (!p) {
        ADD_FAILURE() << "mkdtemp failed: " << std::strerror(errno);
        return "";
    }
    return std::string(p);
}

bool write_file(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        ADD_FAILURE() << "Cannot write " << path << " errno=" << errno << " "
                      << std::strerror(errno);
        return false;
    }
    f << data;
    f.flush();
    return static_cast<bool>(f);
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int run_cmd(const std::string& cmd, std::string* out = nullptr) {
    FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
    if (!pipe) return -1;
    std::string buf;
    char b[512];
    while (fgets(b, sizeof(b), pipe)) buf += b;
    int rc = pclose(pipe);
    if (out) *out = buf;
#if defined(WIFEXITED)
    if (WIFEXITED(rc)) return WEXITSTATUS(rc);
#endif
    return rc;
}

double json_num(const std::string& js, const std::string& key) {
    auto pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return -1;
    p = js.find(':', p);
    if (p == std::string::npos) return -1;
    ++p;
    while (p < js.size() && (js[p] == ' ' || js[p] == '\t')) ++p;
    return std::strtod(js.c_str() + p, nullptr);
}

bool json_bool_true(const std::string& js, const std::string& key) {
    auto pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return false;
    p = js.find(':', p);
    if (p == std::string::npos) return false;
    ++p;
    while (p < js.size() && (js[p] == ' ' || js[p] == '\t')) ++p;
    return js.compare(p, 4, "true") == 0;
}

uint32_t read_u32_le(const std::string& raw, size_t off) {
    EXPECT_LE(off + 4, raw.size());
    if (off + 4 > raw.size()) return 0;
    const unsigned char* p =
        reinterpret_cast<const unsigned char*>(raw.data() + off);
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

// ---------------------------------------------------------------------------
// Mini-corpus: several docs share common terms → non-trivial postings / gaps.
// ---------------------------------------------------------------------------
std::string make_compress_corpus(const std::string& root) {
    const std::string corpus = root + "/corpus";
    const std::string docs = corpus + "/docs";
    if (!mkdir_p(docs)) return "";

    struct Item {
        const char* id;
        const char* title;
        const char* url;
        const char* text;
    };
    // Shared words create df > 1 so compression ratio is meaningful.
    const Item items[] = {
        {"000000", "DocZero", "http://ex/0",
         "DocZero\nalpha beta gamma shared common frequent"},
        {"000001", "DocOne", "http://ex/1",
         "DocOne\nalpha delta epsilon shared common"},
        {"000002", "DocTwo", "http://ex/2",
         "DocTwo\nbeta zeta eta shared frequent"},
        {"000003", "DocThree", "http://ex/3",
         "DocThree\ngamma theta iota common frequent"},
        {"000004", "DocFour", "http://ex/4",
         "DocFour\nalpha beta gamma delta raretermonlyhere"},
        {"000005", "DocFive", "http://ex/5",
         "DocFive\nshared common frequent omega"},
    };

    {
        std::ofstream meta(corpus + "/meta.jsonl");
        if (!meta) {
            ADD_FAILURE() << "Cannot create " << (corpus + "/meta.jsonl");
            return "";
        }
        for (const auto& it : items) {
            if (!write_file(docs + "/" + it.id + ".txt", it.text)) return "";
            meta << "{\"id\":\"" << it.id << "\",\"url\":\"" << it.url
                 << "\",\"source\":\"src\",\"title\":\"" << it.title << "\"}\n";
        }
    }
    return corpus;
}

struct IndexRun {
    std::string dir;
    std::string bidx;
    std::string stats;
    int code = -1;
    std::string log;
};

IndexRun build_compressed_index() {
    IndexRun r;
    r.dir = make_tmpdir();
    if (r.dir.empty()) return r;
    auto corpus = make_compress_corpus(r.dir);
    if (corpus.empty()) return r;
    r.bidx = r.dir + "/index.bidx";
    std::string stats_path = r.dir + "/index_stats.json";
    std::string cmd = indexer_bin() + " \"" + corpus + "\" \"" + r.bidx +
                      "\" \"" + stats_path + "\"";
    r.code = run_cmd(cmd, &r.log);
    if (exists_file(stats_path)) r.stats = read_file(stats_path);
    return r;
}

struct Hit {
    std::string id, title, url;
};

struct SearchResult {
    int total = -1;
    double time_ms = -1;
    bool error = false;
    std::vector<Hit> hits;
    std::string raw;
};

SearchResult parse_out(const std::string& out) {
    SearchResult r;
    r.raw = out;
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.rfind("HITS ", 0) == 0)
            r.total = std::atoi(line.c_str() + 5);
        else if (line.rfind("TIME_MS ", 0) == 0)
            r.time_ms = std::atof(line.c_str() + 8);
        else if (line.rfind("ERROR ", 0) == 0)
            r.error = true;
        else if (line.rfind("DOC ", 0) == 0) {
            std::string rest = line.substr(4);
            Hit h;
            size_t t1 = rest.find('\t');
            size_t t2 = (t1 == std::string::npos) ? std::string::npos
                                                  : rest.find('\t', t1 + 1);
            if (t1 == std::string::npos) continue;
            h.id = rest.substr(0, t1);
            while (!h.id.empty() && h.id.back() == ' ') h.id.pop_back();
            if (t2 == std::string::npos)
                h.title = rest.substr(t1 + 1);
            else {
                h.title = rest.substr(t1 + 1, t2 - t1 - 1);
                h.url = rest.substr(t2 + 1);
            }
            r.hits.push_back(h);
        }
    }
    return r;
}

SearchResult search_q(const std::string& bidx, const std::string& q,
                      int offset = 0, int limit = 50) {
    std::string out;
    std::ostringstream cmd;
    cmd << search_bin() << " \"" << bidx << "\" --query \"" << q
        << "\" --offset " << offset << " --limit " << limit;
    run_cmd(cmd.str(), &out);
    return parse_out(out);
}

std::set<std::string> titles(const SearchResult& r) {
    std::set<std::string> s;
    for (auto& h : r.hits) s.insert(h.title);
    return s;
}

std::string g_bidx;
std::string g_stats;

class LabCompressTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        ASSERT_TRUE(exists_file(indexer_bin())) << indexer_bin();
        ASSERT_TRUE(exists_file(search_bin())) << search_bin();
        auto r = build_compressed_index();
        ASSERT_EQ(r.code, 0) << r.log;
        ASSERT_TRUE(exists_file(r.bidx)) << r.log;
        g_bidx = r.bidx;
        g_stats = r.stats;
    }
};

}  // namespace

// =============================================================================
// Unit: LEB128 varint
// =============================================================================

TEST(VarintUnit, EncodeDecodeRoundtrip) {
    const uint32_t values[] = {
        0u, 1u, 127u, 128u, 255u, 16383u, 16384u,
        2097151u, 2097152u, 0xFFFFFFFFu / 2, 0xFFFFFFFFu};
    for (uint32_t v : values) {
        DynArray<uint8_t> buf;
        varint_encode_u32(v, buf);
        ASSERT_GT(buf.size(), 0u) << "v=" << v;
        const uint8_t* p = buf.data();
        const uint8_t* end = buf.data() + buf.size();
        uint32_t got = 0;
        ASSERT_TRUE(varint_decode_u32(p, end, got)) << "v=" << v;
        EXPECT_EQ(got, v);
        EXPECT_EQ(p, end) << "should consume whole buffer for v=" << v;
    }
}

TEST(VarintUnit, SizeBounds) {
    DynArray<uint8_t> buf;
    varint_encode_u32(0, buf);
    EXPECT_EQ(buf.size(), 1u);
    buf.clear();
    varint_encode_u32(127, buf);
    EXPECT_EQ(buf.size(), 1u);
    buf.clear();
    varint_encode_u32(128, buf);
    EXPECT_EQ(buf.size(), 2u);
    buf.clear();
    varint_encode_u32(0xFFFFFFFFu, buf);
    EXPECT_LE(buf.size(), 5u);
    EXPECT_GE(buf.size(), 5u);
}

TEST(VarintUnit, TruncatedFails) {
    DynArray<uint8_t> buf;
    varint_encode_u32(300, buf);  // needs 2 bytes
    ASSERT_GE(buf.size(), 2u);
    const uint8_t* p = buf.data();
    const uint8_t* end = buf.data() + 1;  // truncated
    uint32_t got = 0;
    EXPECT_FALSE(varint_decode_u32(p, end, got));
}

// =============================================================================
// Unit: gap encoding of posting lists
// =============================================================================

TEST(GapPostingsUnit, EmptyList) {
    DynArray<uint8_t> enc;
    encode_postings_gaps(nullptr, 0, enc);
    EXPECT_EQ(enc.size(), 0u);
    DynArray<uint32_t> out;
    EXPECT_TRUE(decode_postings_gaps(enc.data(), enc.data(), 0, out));
    EXPECT_EQ(out.size(), 0u);
}

TEST(GapPostingsUnit, SingleDoc) {
    uint32_t docs[] = {42u};
    DynArray<uint8_t> enc;
    encode_postings_gaps(docs, 1, enc);
    ASSERT_GT(enc.size(), 0u);
    DynArray<uint32_t> out;
    ASSERT_TRUE(decode_postings_gaps(enc.data(), enc.data() + enc.size(), 1, out));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0], 42u);
}

TEST(GapPostingsUnit, SequentialDocs) {
    // gaps of 1 compress well
    uint32_t docs[16];
    for (uint32_t i = 0; i < 16; ++i) docs[i] = i;
    DynArray<uint8_t> enc;
    encode_postings_gaps(docs, 16, enc);
    EXPECT_LT(enc.size(), 16u * 4u);

    DynArray<uint32_t> out;
    ASSERT_TRUE(decode_postings_gaps(enc.data(), enc.data() + enc.size(), 16, out));
    ASSERT_EQ(out.size(), 16u);
    for (uint32_t i = 0; i < 16; ++i) EXPECT_EQ(out[i], i);
}

TEST(GapPostingsUnit, SparseDocs) {
    uint32_t docs[] = {0u, 100u, 1000u, 100000u, 1000000u};
    DynArray<uint8_t> enc;
    encode_postings_gaps(docs, 5, enc);
    DynArray<uint32_t> out;
    ASSERT_TRUE(decode_postings_gaps(enc.data(), enc.data() + enc.size(), 5, out));
    ASSERT_EQ(out.size(), 5u);
    for (size_t i = 0; i < 5; ++i) EXPECT_EQ(out[i], docs[i]);
}

TEST(GapPostingsUnit, CompressesBetterThanRawU32) {
    uint32_t docs[64];
    for (uint32_t i = 0; i < 64; ++i) docs[i] = i * 2;  // even gaps
    DynArray<uint8_t> enc;
    encode_postings_gaps(docs, 64, enc);
    EXPECT_LT(enc.size(), 64u * sizeof(uint32_t));
}

// =============================================================================
// Integration: built index carries GAP_VARINT flag and readable header
// =============================================================================

TEST_F(LabCompressTest, BinariesExist) {
    EXPECT_TRUE(exists_file(indexer_bin()));
    EXPECT_TRUE(exists_file(search_bin()));
}

TEST_F(LabCompressTest, MagicVersionAndGapFlag) {
    ASSERT_FALSE(g_bidx.empty());
    std::string raw = read_file(g_bidx);
    ASSERT_GE(raw.size(), sizeof(BidxHeader));
    EXPECT_EQ(raw.substr(0, 4), "BIDX");

    uint16_t ver_major =
        (uint16_t)((unsigned char)raw[4] | ((unsigned)(unsigned char)raw[5] << 8));
    EXPECT_EQ(ver_major, 1u);

    uint32_t flags = read_u32_le(raw, 8);
    EXPECT_NE(flags & BIDX_FLAG_GAP_VARINT, 0u)
        << "flags=0x" << std::hex << flags
        << " — index must set BIDX_FLAG_GAP_VARINT (bit1)";
    EXPECT_NE(flags & BIDX_FLAG_STEMMED, 0u);
}

TEST_F(LabCompressTest, StatsReportCompression) {
    ASSERT_FALSE(g_stats.empty()) << "stats.json missing — pass stats path to indexer";
    EXPECT_EQ((long long)json_num(g_stats, "documents"), 6);
    EXPECT_GE(json_num(g_stats, "terms"), 5.0);

    // Prefer explicit fields; skip soft if indexer not yet emitting them.
    double raw_b = json_num(g_stats, "postings_raw_bytes");
    double comp_b = json_num(g_stats, "postings_compressed_bytes");
    if (raw_b >= 0 && comp_b >= 0) {
        EXPECT_GT(raw_b, 0.0);
        EXPECT_GT(comp_b, 0.0);
        EXPECT_LE(comp_b, raw_b);
        double ratio = json_num(g_stats, "postings_ratio");
        if (ratio >= 0) {
            EXPECT_GT(ratio, 0.0);
            EXPECT_LE(ratio, 1.0 + 1e-6);
        }
    }
    if (g_stats.find("flags_gap_varint") != std::string::npos) {
        EXPECT_TRUE(json_bool_true(g_stats, "flags_gap_varint"));
    }
}

TEST_F(LabCompressTest, ReaderDecodesCompressedPostings) {
    IndexReader idx;
    ASSERT_TRUE(idx.load(g_bidx.c_str()));
    EXPECT_TRUE(idx.postings_compressed());
    EXPECT_EQ(idx.n_docs(), 6u);
    EXPECT_GT(idx.n_terms(), 0u);

    // "shared" occurs in several docs after stemming/lowercasing
    char stem[256];
    // Use raw find via search path; unit: decode any term with df>=2
    bool found_multi = false;
    for (uint32_t i = 0; i < idx.n_terms(); ++i) {
        const TermRec* tr = idx.term_rec(i);
        ASSERT_NE(tr, nullptr);
        if (tr->df < 2) continue;
        DynArray<uint32_t> out;
        idx.get_postings((int)i, out);
        ASSERT_EQ(out.size(), (size_t)tr->df) << "term_idx=" << i;
        // sorted strictly increasing
        for (size_t k = 1; k < out.size(); ++k) {
            EXPECT_LT(out[k - 1], out[k]) << "postings not sorted term_idx=" << i;
        }
        // ids in range
        for (size_t k = 0; k < out.size(); ++k) {
            EXPECT_LT(out[k], idx.n_docs());
        }
        // reserved holds compressed byte length when flag set
        EXPECT_GT(tr->reserved, 0u) << "TermRec.reserved should store compressed block length";
        EXPECT_LT(tr->reserved, tr->df * 4u + 16u);
        found_multi = true;
        break;
    }
    EXPECT_TRUE(found_multi) << "expected at least one term with df>=2 in mini-corpus";
    (void)stem;
}

TEST_F(LabCompressTest, CompressedBlockSmallerThanRawForMultiDf) {
    IndexReader idx;
    ASSERT_TRUE(idx.load(g_bidx.c_str()));
    ASSERT_TRUE(idx.postings_compressed());

    uint64_t raw_sum = 0, comp_sum = 0;
    uint32_t multi = 0;
    for (uint32_t i = 0; i < idx.n_terms(); ++i) {
        const TermRec* tr = idx.term_rec(i);
        if (tr->df < 2) continue;
        ++multi;
        raw_sum += (uint64_t)tr->df * 4u;
        comp_sum += tr->reserved;
    }
    ASSERT_GT(multi, 0u);
    EXPECT_LT(comp_sum, raw_sum)
        << "gap+varint should beat raw u32 on multi-df postings; raw=" << raw_sum
        << " comp=" << comp_sum;
}

// =============================================================================
// Search correctness on compressed index
// =============================================================================

TEST_F(LabCompressTest, SearchSharedTermHits) {
    auto r = search_q(g_bidx, "shared");
    EXPECT_GE(r.total, 3);
    EXPECT_GE(r.time_ms, 0.0);
    auto t = titles(r);
    EXPECT_NE(t.count("DocZero"), 0u);
    EXPECT_NE(t.count("DocOne"), 0u);
}

TEST_F(LabCompressTest, SearchAndOrNot) {
    auto aand = search_q(g_bidx, "alpha && beta");
    EXPECT_GE(aand.total, 1);
    EXPECT_NE(titles(aand).count("DocZero"), 0u);

    auto oor = search_q(g_bidx, "raretermonlyhere || omega");
    EXPECT_EQ(oor.total, 2);
    EXPECT_EQ(titles(oor), (std::set<std::string>{"DocFour", "DocFive"}));

    auto nnot = search_q(g_bidx, "shared && !omega");
    EXPECT_GE(nnot.total, 1);
    EXPECT_EQ(titles(nnot).count("DocFive"), 0u);
}

TEST_F(LabCompressTest, ImplicitAndAndParens) {
    auto a = search_q(g_bidx, "alpha beta");
    auto b = search_q(g_bidx, "alpha && beta");
    EXPECT_EQ(a.total, b.total);
    EXPECT_EQ(titles(a), titles(b));

    auto p = search_q(g_bidx, "(alpha || omega) && shared");
    EXPECT_GE(p.total, 1);
    EXPECT_FALSE(p.error);
}

TEST_F(LabCompressTest, MissingTermZeroHits) {
    auto r = search_q(g_bidx, "zzzznotermxyz");
    EXPECT_EQ(r.total, 0);
}

TEST_F(LabCompressTest, AndNotSelfEmpty) {
    auto r = search_q(g_bidx, "shared && !shared");
    EXPECT_EQ(r.total, 0);
}

TEST_F(LabCompressTest, ForwardIndexTitleUrlPreserved) {
    auto r = search_q(g_bidx, "raretermonlyhere");
    ASSERT_EQ(r.total, 1);
    ASSERT_EQ(r.hits.size(), 1u);
    EXPECT_EQ(r.hits[0].title, "DocFour");
    EXPECT_EQ(r.hits[0].url, "http://ex/4");
}

TEST_F(LabCompressTest, HitsStableAcrossRepeatedQueries) {
    auto a = search_q(g_bidx, "common || frequent");
    auto b = search_q(g_bidx, "common || frequent");
    EXPECT_EQ(a.total, b.total);
    EXPECT_EQ(titles(a), titles(b));
}

// =============================================================================
// Optional tooling for the report (skip if binary not built yet)
// =============================================================================

TEST(LabCompressTools, PostingsReportRunsIfPresent) {
    if (!exists_file(report_bin())) {
        GTEST_SKIP() << "4/tools/postings_report not built — optional for report metrics";
    }
    // Build a tiny index then run report
    auto r = build_compressed_index();
    ASSERT_EQ(r.code, 0) << r.log;
    std::string out;
    int rc = run_cmd(report_bin() + " \"" + r.bidx + "\" 1", &out);
    EXPECT_EQ(rc, 0) << out;
    EXPECT_NE(out.find("rare_df"), std::string::npos);
    EXPECT_NE(out.find("ratio"), std::string::npos);
}

TEST(LabCompressTools, ReindexOverwriteKeepsGapFlag) {
    auto r1 = build_compressed_index();
    ASSERT_EQ(r1.code, 0) << r1.log;
    const std::string corpus2 = make_compress_corpus(r1.dir + "/corp2");
    ASSERT_FALSE(corpus2.empty());
    std::string log;
    int rc = run_cmd(indexer_bin() + " \"" + corpus2 + "\" \"" + r1.bidx + "\"", &log);
    ASSERT_EQ(rc, 0) << log;
    std::string raw = read_file(r1.bidx);
    ASSERT_GE(raw.size(), 12u);
    uint32_t flags = read_u32_le(raw, 8);
    EXPECT_NE(flags & BIDX_FLAG_GAP_VARINT, 0u);
}
