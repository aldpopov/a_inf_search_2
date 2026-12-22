#include <gtest/gtest.h>

#include <cerrno>
#include <cmath>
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
    char tmpl[] = "/tmp/lab_tfidf_gtest_XXXXXX";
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
        ADD_FAILURE() << "Cannot write " << path;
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
    if (off + 4 > raw.size()) return 0;
    const unsigned char* p =
        reinterpret_cast<const unsigned char*>(raw.data() + off);
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

bool looks_like_float(const std::string& s) {
    if (s.empty()) return false;
    size_t i = 0;
    if (s[0] == '+' || s[0] == '-') ++i;
    bool dig = false, dot = false;
    for (; i < s.size(); ++i) {
        if (s[i] >= '0' && s[i] <= '9') dig = true;
        else if (s[i] == '.' && !dot) dot = true;
        else return false;
    }
    return dig;
}

// ---------------------------------------------------------------------------
// Mini-corpus tuned for TF-IDF / fuzzy / boolean checks.
// ---------------------------------------------------------------------------
// D0: many "apple"  → high TF for apple
// D1: one apple + banana
// D2: only banana (many)
// D3: cherry only
// D4: apple banana cherry (balanced, longer)
std::string make_tfidf_corpus(const std::string& root) {
    const std::string corpus = root + "/corpus";
    const std::string docs = corpus + "/docs";
    if (!mkdir_p(docs)) return "";

    struct Item {
        const char* id;
        const char* title;
        const char* url;
        const char* text;
    };
    const Item items[] = {
        {"000000", "Apple Heavy", "http://ex/apple-heavy",
         "Apple Heavy\napple apple apple apple apple banana"},
        {"000001", "Apple Banana", "http://ex/apple-banana",
         "Apple Banana\napple banana"},
        {"000002", "Banana Only", "http://ex/banana",
         "Banana Only\nbanana banana banana banana"},
        {"000003", "Cherry Solo", "http://ex/cherry",
         "Cherry Solo\ncherry"},
        {"000004", "Fruit Mix", "http://ex/mix",
         "Fruit Mix\napple banana cherry fruit salad mix"},
        {"000005", "Unrelated Zinc", "http://ex/zinc",
         "Unrelated Zinc\nzinc metal element"},
    };

    {
        std::ofstream meta(corpus + "/meta.jsonl");
        if (!meta) {
            ADD_FAILURE() << "Cannot create meta.jsonl";
            return "";
        }
        for (const auto& it : items) {
            if (!write_file(docs + "/" + it.id + ".txt", it.text)) return "";
            meta << "{\"id\":\"" << it.id << "\",\"url\":\"" << it.url
                 << "\",\"source\":\"t\",\"title\":\"" << it.title << "\"}\n";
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

IndexRun build_tfidf_index() {
    IndexRun r;
    r.dir = make_tmpdir();
    if (r.dir.empty()) return r;
    auto corpus = make_tfidf_corpus(r.dir);
    if (corpus.empty()) return r;
    r.bidx = r.dir + "/index.bidx";
    std::string stats_path = r.dir + "/stats.json";
    std::string cmd = indexer_bin() + " \"" + corpus + "\" \"" + r.bidx +
                      "\" \"" + stats_path + "\"";
    r.code = run_cmd(cmd, &r.log);
    if (exists_file(stats_path)) r.stats = read_file(stats_path);
    return r;
}

struct Hit {
    std::string id;
    double score = 0.0;
    std::string title;
    std::string url;
};

struct SearchResult {
    int total = -1;
    double time_ms = -1;
    std::string mode;  // "fuzzy" | "boolean" | ""
    bool error = false;
    std::vector<Hit> hits;
    std::string raw;
};

// DOC id \t score \t title \t url  (current TF-IDF CLI)
// also tolerates legacy DOC id \t title \t url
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
        else if (line.rfind("MODE ", 0) == 0)
            r.mode = line.substr(5);
        else if (line.rfind("ERROR ", 0) == 0)
            r.error = true;
        else if (line.rfind("DOC ", 0) == 0) {
            std::string rest = line.substr(4);
            std::vector<std::string> parts;
            size_t start = 0;
            while (start <= rest.size()) {
                size_t t = rest.find('\t', start);
                if (t == std::string::npos) {
                    parts.push_back(rest.substr(start));
                    break;
                }
                parts.push_back(rest.substr(start, t - start));
                start = t + 1;
            }
            Hit h;
            if (parts.size() >= 4 && looks_like_float(parts[1])) {
                h.id = parts[0];
                h.score = std::atof(parts[1].c_str());
                h.title = parts[2];
                h.url = parts[3];
            } else if (parts.size() >= 3) {
                h.id = parts[0];
                h.title = parts[1];
                h.url = parts[2];
            } else {
                continue;
            }
            while (!h.id.empty() && h.id.back() == ' ') h.id.pop_back();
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

bool scores_nonincreasing(const SearchResult& r) {
    for (size_t i = 1; i < r.hits.size(); ++i) {
        if (r.hits[i].score > r.hits[i - 1].score + 1e-5f) return false;
    }
    return true;
}

std::string g_bidx;
std::string g_stats;

class LabTfidfTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        ASSERT_TRUE(exists_file(indexer_bin())) << indexer_bin();
        ASSERT_TRUE(exists_file(search_bin())) << search_bin();
        auto r = build_tfidf_index();
        ASSERT_EQ(r.code, 0) << r.log;
        ASSERT_TRUE(exists_file(r.bidx)) << r.log;
        g_bidx = r.bidx;
        g_stats = r.stats;
    }
};

}  // namespace

// =============================================================================
// Unit: TF encode/decode roundtrip
// =============================================================================

TEST(TfidfVarintUnit, GapsTfRoundtrip) {
    uint32_t docs[] = {0u, 3u, 10u, 11u};
    uint32_t tfs[] = {5u, 1u, 2u, 9u};
    DynArray<uint8_t> enc;
    encode_postings_gaps_tf(docs, tfs, 4, enc);
    ASSERT_GT(enc.size(), 0u);

    DynArray<uint32_t> od, ot;
    ASSERT_TRUE(decode_postings_gaps_tf(enc.data(), enc.data() + enc.size(), 4, od, ot));
    ASSERT_EQ(od.size(), 4u);
    ASSERT_EQ(ot.size(), 4u);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(od[i], docs[i]);
        EXPECT_EQ(ot[i], tfs[i]);
    }
}

TEST(TfidfVarintUnit, TfDefaultOneOnZero) {
    uint32_t docs[] = {7u};
    uint32_t tfs[] = {0u};
    DynArray<uint8_t> enc;
    encode_postings_gaps_tf(docs, tfs, 1, enc);
    DynArray<uint32_t> od, ot;
    ASSERT_TRUE(decode_postings_gaps_tf(enc.data(), enc.data() + enc.size(), 1, od, ot));
    ASSERT_EQ(od.size(), 1u);
    EXPECT_EQ(od[0], 7u);
    EXPECT_EQ(ot[0], 1u);
}

TEST(TfidfIdfUnit, SmoothedIdfPositive) {
    // same formula as query.hpp: log((N+1)/(df+1)) + 1
    auto idf = [](uint32_t N, uint32_t df) {
        return (float)(std::log((double)(N + 1) / (double)(df + 1)) + 1.0);
    };
    EXPECT_GT(idf(6, 1), idf(6, 5));
    EXPECT_GT(idf(6, 1), 1.0f);
}

// =============================================================================
// Index format: flags TF + GAP + STEM, doc lengths, postings with tf
// =============================================================================

TEST_F(LabTfidfTest, MagicAndFlagsTfGapStem) {
    std::string raw = read_file(g_bidx);
    ASSERT_GE(raw.size(), sizeof(BidxHeader));
    EXPECT_EQ(raw.substr(0, 4), "BIDX");
    uint32_t flags = read_u32_le(raw, 8);
    EXPECT_NE(flags & BIDX_FLAG_STEMMED, 0u);
    EXPECT_NE(flags & BIDX_FLAG_GAP_VARINT, 0u);
    EXPECT_NE(flags & BIDX_FLAG_TF, 0u)
        << "flags=0x" << std::hex << flags << " need BIDX_FLAG_TF (bit2)";
}

TEST_F(LabTfidfTest, StatsFlagsTf) {
    ASSERT_FALSE(g_stats.empty());
    EXPECT_EQ((long long)json_num(g_stats, "documents"), 6);
    if (g_stats.find("flags_tf") != std::string::npos) {
        EXPECT_TRUE(json_bool_true(g_stats, "flags_tf"));
    }
    if (g_stats.find("flags_gap_varint") != std::string::npos) {
        EXPECT_TRUE(json_bool_true(g_stats, "flags_gap_varint"));
    }
    double raw_b = json_num(g_stats, "postings_raw_bytes");
    double comp_b = json_num(g_stats, "postings_compressed_bytes");
    if (raw_b > 0 && comp_b > 0) {
        EXPECT_LE(comp_b, raw_b);
    }
}

TEST_F(LabTfidfTest, ReaderHasTfAndDocLen) {
    IndexReader idx;
    ASSERT_TRUE(idx.load(g_bidx.c_str()));
    EXPECT_TRUE(idx.has_tf());
    EXPECT_TRUE(idx.postings_compressed());
    EXPECT_EQ(idx.n_docs(), 6u);

    // Doc 0 has many "apple" tokens → length > 1
    EXPECT_GT(idx.doc_len(0), 1u);
    EXPECT_GT(idx.doc_len(4), 1u);
}

TEST_F(LabTfidfTest, PostingsTfDecodedAndSorted) {
    IndexReader idx;
    ASSERT_TRUE(idx.load(g_bidx.c_str()));

    bool found = false;
    for (uint32_t i = 0; i < idx.n_terms(); ++i) {
        const TermRec* tr = idx.term_rec(i);
        if (!tr || tr->df < 2) continue;
        DynArray<uint32_t> docs, tfs;
        idx.get_postings_tf((int)i, docs, tfs);
        ASSERT_EQ(docs.size(), (size_t)tr->df);
        ASSERT_EQ(tfs.size(), docs.size());
        for (size_t k = 0; k < docs.size(); ++k) {
            EXPECT_LT(docs[k], idx.n_docs());
            EXPECT_GE(tfs[k], 1u);
        }
        for (size_t k = 1; k < docs.size(); ++k) {
            EXPECT_LT(docs[k - 1], docs[k]);
        }
        // apple should have tf>=5 on doc 0 if this is the apple stem
        const char* term = idx.str(tr->term_off);
        if (std::strcmp(term, "appl") == 0 || std::strcmp(term, "apple") == 0) {
            // find doc 0
            for (size_t k = 0; k < docs.size(); ++k) {
                if (docs[k] == 0) {
                    EXPECT_GE(tfs[k], 5u) << "Apple Heavy should have high TF";
                }
            }
            found = true;
        }
        if (found) break;
    }
    // stemming may yield "appl"; still require some multi-df term with tf>1
    if (!found) {
        for (uint32_t i = 0; i < idx.n_terms(); ++i) {
            DynArray<uint32_t> docs, tfs;
            idx.get_postings_tf((int)i, docs, tfs);
            for (size_t k = 0; k < tfs.size(); ++k) {
                if (tfs[k] > 1) {
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }
    EXPECT_TRUE(found) << "expected at least one posting with tf>1";
}

// =============================================================================
// Query mode: fuzzy vs boolean
// =============================================================================

TEST_F(LabTfidfTest, SpaceOnlyIsFuzzyMode) {
    auto r = search_q(g_bidx, "apple banana");
    EXPECT_EQ(r.mode, "fuzzy");
    EXPECT_FALSE(r.error);
    EXPECT_GT(r.total, 0);
}

TEST_F(LabTfidfTest, ExplicitAndIsBooleanMode) {
    auto r = search_q(g_bidx, "apple && banana");
    EXPECT_EQ(r.mode, "boolean");
    EXPECT_GT(r.total, 0);
}

TEST_F(LabTfidfTest, OrNotParensAreBoolean) {
    EXPECT_EQ(search_q(g_bidx, "apple || cherry").mode, "boolean");
    EXPECT_EQ(search_q(g_bidx, "apple && !cherry").mode, "boolean");
    EXPECT_EQ(search_q(g_bidx, "(apple || banana) && cherry").mode, "boolean");
}

TEST_F(LabTfidfTest, FuzzyAllowsPartialMatch) {
    // "apple cherry" as fuzzy = OR → docs with either term
    auto fuzzy = search_q(g_bidx, "apple cherry");
    ASSERT_EQ(fuzzy.mode, "fuzzy");
    auto t = titles(fuzzy);
    EXPECT_NE(t.count("Apple Heavy"), 0u);
    EXPECT_NE(t.count("Cherry Solo"), 0u);
    EXPECT_NE(t.count("Fruit Mix"), 0u);
    // zinc only should not match
    EXPECT_EQ(t.count("Unrelated Zinc"), 0u);
}

TEST_F(LabTfidfTest, BooleanAndIsStrict) {
    auto band = search_q(g_bidx, "apple && cherry");
    ASSERT_EQ(band.mode, "boolean");
    auto t = titles(band);
    // only docs with BOTH
    EXPECT_NE(t.count("Fruit Mix"), 0u);
    EXPECT_EQ(t.count("Apple Heavy"), 0u);
    EXPECT_EQ(t.count("Cherry Solo"), 0u);
}

TEST_F(LabTfidfTest, FuzzyHasMoreOrEqualHitsThanBooleanAnd) {
    auto fuzzy = search_q(g_bidx, "apple banana");
    auto band = search_q(g_bidx, "apple && banana");
    ASSERT_EQ(fuzzy.mode, "fuzzy");
    ASSERT_EQ(band.mode, "boolean");
    EXPECT_GE(fuzzy.total, band.total);
    // AND result titles ⊆ fuzzy titles
    auto tf = titles(fuzzy);
    for (const auto& title : titles(band)) {
        EXPECT_NE(tf.count(title), 0u) << title;
    }
}

// =============================================================================
// Ranking TF-IDF
// =============================================================================

TEST_F(LabTfidfTest, OutputHasScoreColumn) {
    auto r = search_q(g_bidx, "apple");
    ASSERT_GE(r.total, 1);
    ASSERT_FALSE(r.hits.empty());
    EXPECT_GT(r.hits[0].score, 0.0);
    EXPECT_FALSE(r.hits[0].title.empty());
    EXPECT_FALSE(r.hits[0].url.empty());
}

TEST_F(LabTfidfTest, ScoresSortedDescending) {
    auto r = search_q(g_bidx, "apple banana cherry");
    ASSERT_GE(r.hits.size(), 2u);
    EXPECT_TRUE(scores_nonincreasing(r)) << r.raw;
}

TEST_F(LabTfidfTest, HigherTfRanksHigherForSingleTerm) {
    // Doc "Apple Heavy" has many apples → should beat "Apple Banana" for query apple
    auto r = search_q(g_bidx, "apple");
    ASSERT_GE(r.hits.size(), 2u);
    auto t = titles(r);
    EXPECT_NE(t.count("Apple Heavy"), 0u);
    EXPECT_NE(t.count("Apple Banana"), 0u);

    int pos_heavy = -1, pos_light = -1;
    for (size_t i = 0; i < r.hits.size(); ++i) {
        if (r.hits[i].title == "Apple Heavy") pos_heavy = (int)i;
        if (r.hits[i].title == "Apple Banana") pos_light = (int)i;
    }
    ASSERT_GE(pos_heavy, 0);
    ASSERT_GE(pos_light, 0);
    EXPECT_LT(pos_heavy, pos_light)
        << "higher TF(apple) should rank Apple Heavy above Apple Banana\n"
        << r.raw;
    EXPECT_GT(r.hits[pos_heavy].score, r.hits[pos_light].score);
}

TEST_F(LabTfidfTest, BooleanResultsAlsoRankedByTfidf) {
    auto r = search_q(g_bidx, "apple && banana");
    ASSERT_EQ(r.mode, "boolean");
    ASSERT_GE(r.hits.size(), 2u);
    EXPECT_TRUE(scores_nonincreasing(r));
    // Apple Heavy has more apple tf among apple∩banana docs
    int pos_heavy = -1, pos_mix = -1;
    for (size_t i = 0; i < r.hits.size(); ++i) {
        if (r.hits[i].title == "Apple Heavy") pos_heavy = (int)i;
        if (r.hits[i].title == "Fruit Mix") pos_mix = (int)i;
    }
    if (pos_heavy >= 0 && pos_mix >= 0) {
        EXPECT_LT(pos_heavy, pos_mix);
    }
}

TEST_F(LabTfidfTest, MultiTermFuzzyPrefersDocsMatchingMoreTerms) {
    // Fruit Mix has apple+banana+cherry; Cherry Solo only cherry
    auto r = search_q(g_bidx, "apple banana cherry");
    ASSERT_EQ(r.mode, "fuzzy");
    int pos_mix = -1, pos_cherry = -1;
    for (size_t i = 0; i < r.hits.size(); ++i) {
        if (r.hits[i].title == "Fruit Mix") pos_mix = (int)i;
        if (r.hits[i].title == "Cherry Solo") pos_cherry = (int)i;
    }
    ASSERT_GE(pos_mix, 0);
    ASSERT_GE(pos_cherry, 0);
    EXPECT_LT(pos_mix, pos_cherry)
        << "doc matching more query terms should rank higher\n" << r.raw;
}

// =============================================================================
// Boolean algebra still correct under ranking
// =============================================================================

TEST_F(LabTfidfTest, OrOperator) {
    auto r = search_q(g_bidx, "cherry || zinc");
    EXPECT_EQ(r.mode, "boolean");
    EXPECT_EQ(titles(r), (std::set<std::string>{"Cherry Solo", "Fruit Mix", "Unrelated Zinc"}));
}

TEST_F(LabTfidfTest, NotOperator) {
    auto r = search_q(g_bidx, "apple && !banana");
    auto t = titles(r);
    // docs with apple without banana: none in our corpus if Apple Heavy has banana...
    // Apple Heavy text includes banana! Apple Banana has both. Fruit Mix has both.
    // So apple && !banana may be empty OR only if some apple-only doc exists.
    // Our corpus: no apple-only doc. Expect 0 hits.
    EXPECT_EQ(r.total, 0);
}

TEST_F(LabTfidfTest, AndNotSelfEmpty) {
    auto r = search_q(g_bidx, "apple && !apple");
    EXPECT_EQ(r.total, 0);
}

TEST_F(LabTfidfTest, MissingTermZero) {
    auto r = search_q(g_bidx, "zzzznoterm");
    EXPECT_EQ(r.total, 0);
    EXPECT_EQ(r.mode, "fuzzy");
}

TEST_F(LabTfidfTest, BooleanMissingTermAnd) {
    auto r = search_q(g_bidx, "apple && zzzznoterm");
    EXPECT_EQ(r.mode, "boolean");
    EXPECT_EQ(r.total, 0);
}

TEST_F(LabTfidfTest, BadParenthesesError) {
    auto r = search_q(g_bidx, "(apple || banana");
    EXPECT_TRUE(r.error || r.raw.find("ERROR") != std::string::npos);
}

TEST_F(LabTfidfTest, ForwardIndexTitleUrl) {
    auto r = search_q(g_bidx, "zinc");
    ASSERT_GE(r.total, 1);
    ASSERT_FALSE(r.hits.empty());
    EXPECT_EQ(r.hits[0].title, "Unrelated Zinc");
    EXPECT_EQ(r.hits[0].url, "http://ex/zinc");
}

TEST_F(LabTfidfTest, TimeMsPresent) {
    auto r = search_q(g_bidx, "banana");
    EXPECT_GE(r.time_ms, 0.0);
}

TEST_F(LabTfidfTest, PaginationPreservesOrder) {
    auto q = std::string("apple || banana || cherry || zinc");
    auto all = search_q(g_bidx, q, 0, 50);
    auto p0 = search_q(g_bidx, q, 0, 1);
    auto p1 = search_q(g_bidx, q, 1, 1);
    ASSERT_GE(all.total, 2);
    ASSERT_EQ(p0.hits.size(), 1u);
    ASSERT_EQ(p1.hits.size(), 1u);
    EXPECT_EQ(p0.hits[0].id, all.hits[0].id);
    EXPECT_EQ(p1.hits[0].id, all.hits[1].id);
    EXPECT_GE(p0.hits[0].score, p1.hits[0].score);
}

TEST_F(LabTfidfTest, StableRepeatedQuery) {
    auto a = search_q(g_bidx, "apple banana");
    auto b = search_q(g_bidx, "apple banana");
    EXPECT_EQ(a.total, b.total);
    ASSERT_EQ(a.hits.size(), b.hits.size());
    for (size_t i = 0; i < a.hits.size(); ++i) {
        EXPECT_EQ(a.hits[i].id, b.hits[i].id);
        EXPECT_NEAR(a.hits[i].score, b.hits[i].score, 1e-4);
    }
}

TEST_F(LabTfidfTest, FileQueriesModeEmitsModeAndScores) {
    std::string dir = make_tmpdir();
    ASSERT_FALSE(dir.empty());
    std::string qf = dir + "/q.txt";
    ASSERT_TRUE(write_file(qf, "apple\napple && banana\n"));
    std::string out;
    int rc = run_cmd(search_bin() + " \"" + g_bidx + "\" \"" + qf + "\"", &out);
    EXPECT_EQ(rc, 0) << out;
    EXPECT_NE(out.find("MODE fuzzy"), std::string::npos);
    EXPECT_NE(out.find("MODE boolean"), std::string::npos);
    // score column: number between tabs after DOC id
    EXPECT_NE(out.find("DOC "), std::string::npos);
}

// =============================================================================
// Optional: full-corpus smoke if index_tfidf.bidx present
// =============================================================================

TEST(LabTfidfCorpusSmoke, FullIndexExamplesIfPresent) {
    std::string idx = repo_root() + "/4/results/index_tfidf.bidx";
    if (!exists_file(idx)) {
        GTEST_SKIP() << "4/results/index_tfidf.bidx not found — skip full-corpus smoke";
    }
    auto fuzzy = search_q(idx, "binary search", 0, 5);
    EXPECT_EQ(fuzzy.mode, "fuzzy");
    EXPECT_GT(fuzzy.total, 100);
    ASSERT_FALSE(fuzzy.hits.empty());
    EXPECT_TRUE(scores_nonincreasing(fuzzy));
    // top hit should mention binary or search in title (soft)
    std::string top = fuzzy.hits[0].title;
    bool ok_title = top.find("Binary") != std::string::npos ||
                    top.find("binary") != std::string::npos ||
                    top.find("Search") != std::string::npos ||
                    top.find("search") != std::string::npos;
    EXPECT_TRUE(ok_title) << "unexpected top title: " << top;

    auto band = search_q(idx, "binary && search", 0, 5);
    EXPECT_EQ(band.mode, "boolean");
    EXPECT_LE(band.total, fuzzy.total);
    EXPECT_GT(band.total, 0);
    EXPECT_TRUE(scores_nonincreasing(band));
}
