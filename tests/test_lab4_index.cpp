#include <gtest/gtest.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include "../common/porter.hpp"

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
std::string search_bin()  { return repo_root() + "/5/search/boolean_search"; }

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
    char tmpl[] = "/tmp/lab4_gtest_XXXXXX";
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
        ADD_FAILURE() << "Cannot write " << path
                      << " errno=" << errno << " " << std::strerror(errno);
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

std::string make_corpus(const std::string& root) {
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
        {"000000", "Binary Search", "http://ex/bin",
         "Binary Search\nBinary search finds an element in a sorted array."},
        {"000001", "AVL Tree", "http://ex/avl",
         "AVL Tree\nBalanced binary search tree with rotations."},
        {"000002", "Hash Table", "http://ex/hash",
         "Hash Table\nHashing maps keys to buckets. Collision handling."},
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

IndexRun build_index() {
    IndexRun r;
    r.dir = make_tmpdir();
    if (r.dir.empty()) return r;
    auto corpus = make_corpus(r.dir);
    if (corpus.empty()) return r;
    r.bidx = r.dir + "/index.bidx";
    std::string stats_path = r.dir + "/index_stats.json";
    std::string cmd = indexer_bin() + " \"" + corpus + "\" \"" + r.bidx +
                      "\" \"" + stats_path + "\"";
    r.code = run_cmd(cmd, &r.log);
    if (exists_file(stats_path)) r.stats = read_file(stats_path);
    return r;
}

std::string search_query(const std::string& bidx, const std::string& q) {
    std::string out;
    run_cmd(search_bin() + " \"" + bidx + "\" --query \"" + q + "\" --limit 50",
            &out);
    return out;
}

}

TEST(Lab4CLI, BinariesExist) {
    ASSERT_TRUE(exists_file(indexer_bin())) << indexer_bin();
    ASSERT_TRUE(exists_file(search_bin())) << search_bin();
}

TEST(Lab4CLI, MagicAndStats) {
    auto r = build_index();
    ASSERT_EQ(r.code, 0) << r.log;
    ASSERT_TRUE(exists_file(r.bidx));
    std::string raw = read_file(r.bidx);
    ASSERT_GE(raw.size(), 4u);
    EXPECT_EQ(raw.substr(0, 4), "BIDX");
    unsigned ver = (unsigned char)raw[4] | ((unsigned)(unsigned char)raw[5] << 8);
    EXPECT_EQ(ver, 1u);
    EXPECT_EQ((long long)json_num(r.stats, "documents"), 3);
    EXPECT_GE(json_num(r.stats, "terms"), 5.0);
    EXPECT_GT(json_num(r.stats, "avg_term_length"), 0.0);
}

TEST(Lab4CLI, ForwardIndexTitleUrl) {
    auto r = build_index();
    ASSERT_EQ(r.code, 0) << r.log;
    auto out = search_query(r.bidx, "hash");
    EXPECT_NE(out.find("Hash Table"), std::string::npos);
    EXPECT_NE(out.find("http://ex/hash"), std::string::npos);
}

TEST(Lab4CLI, StemmingLowercase) {
    auto r = build_index();
    ASSERT_EQ(r.code, 0);
    auto out = search_query(r.bidx, "Searching");
    EXPECT_TRUE(out.find("Binary Search") != std::string::npos ||
                out.find("AVL Tree") != std::string::npos);
}

TEST(Lab4CLI, MissingTermZeroHits) {
    auto r = build_index();
    ASSERT_EQ(r.code, 0);
    auto out = search_query(r.bidx, "zzzznoterm");
    EXPECT_NE(out.find("HITS 0"), std::string::npos);
}

TEST(PorterUnit, BasicWords) {
    char buf[256];
    porter_stem_buf("connecting", buf, sizeof(buf));
    EXPECT_STREQ(buf, "connect");
    porter_stem_buf("connection", buf, sizeof(buf));
    EXPECT_STREQ(buf, "connect");
    porter_stem_buf("university", buf, sizeof(buf));
    EXPECT_STREQ(buf, "univers");
}

TEST(Lab4CLI, ReindexOverwrite) {
    auto r1 = build_index();
    ASSERT_EQ(r1.code, 0) << r1.log;
    ASSERT_TRUE(exists_file(r1.bidx));
    const auto sz1 = read_file(r1.bidx).size();

    const std::string corpus2 = make_corpus(r1.dir + "/corp2");
    ASSERT_FALSE(corpus2.empty());
    ASSERT_TRUE(exists_file(corpus2 + "/meta.jsonl"));
    ASSERT_TRUE(exists_file(corpus2 + "/docs/000000.txt"));

    std::string log;
    const int rc = run_cmd(
        indexer_bin() + " \"" + corpus2 + "\" \"" + r1.bidx + "\"", &log);
    ASSERT_EQ(rc, 0) << log;
    ASSERT_TRUE(exists_file(r1.bidx));
    EXPECT_EQ(read_file(r1.bidx).size(), sz1);
}