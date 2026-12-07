#include <gtest/gtest.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

std::string repo_root() {
    char buf[4096];
    if (!getcwd(buf, sizeof(buf))) return "..";
    std::string cwd = buf;
    if (cwd.size() >= 5 && cwd.substr(cwd.size() - 5) == "tests")
        return cwd.substr(0, cwd.size() - 5);
    if (access((cwd + "/5/search/boolean_search").c_str(), X_OK) == 0)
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
    char tmpl[] = "/tmp/lab5_gtest_XXXXXX";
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
            size_t t2 = (t1 == std::string::npos)
                            ? std::string::npos
                            : rest.find('\t', t1 + 1);
            if (t1 == std::string::npos) continue;
            h.id = rest.substr(0, t1);
            while (!h.id.empty() && h.id.back() == ' ') h.id.pop_back();
            if (t2 == std::string::npos) h.title = rest.substr(t1 + 1);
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

std::string build_lab5_index() {
    const std::string dir = make_tmpdir();
    if (dir.empty()) return "";

    const std::string corpus = dir + "/corpus";
    const std::string docs = corpus + "/docs";
    if (!mkdir_p(docs)) return "";

    struct Row {
        const char* id;
        const char* title;
        const char* url;
        const char* text;
    };
    const Row rows[] = {
        {"000000", "Alpha", "http://a", "Alpha\nred car automobile engine"},
        {"000001", "Beta",  "http://b", "Beta\nyellow car paint"},
        {"000002", "Gamma", "http://c", "Gamma\nred bicycle wheels"},
        {"000003", "Delta", "http://d", "Delta\ntruck engine diesel"},
    };

    {
        const std::string meta_path = corpus + "/meta.jsonl";
        std::ofstream meta(meta_path);
        if (!meta) {
            ADD_FAILURE() << "Cannot create " << meta_path
                          << " errno=" << errno << " " << std::strerror(errno)
                          << " (docs dir exists? " << exists_dir(docs) << ")";
            return "";
        }
        for (const auto& it : rows) {
            if (!write_file(docs + "/" + it.id + ".txt", it.text)) return "";
            meta << "{\"id\":\"" << it.id << "\",\"url\":\"" << it.url
                 << "\",\"source\":\"t\",\"title\":\"" << it.title << "\"}\n";
        }
    } // flush+close BEFORE indexer

    const std::string bidx = dir + "/index.bidx";
    std::string log;
    const int rc =
        run_cmd(indexer_bin() + " \"" + corpus + "\" \"" + bidx + "\"", &log);
    if (rc != 0) {
        ADD_FAILURE() << "indexer rc=" << rc << "\n" << log;
        return "";
    }
    if (!exists_file(bidx)) {
        ADD_FAILURE() << "index not created\n" << log;
        return "";
    }
    return bidx;
}

class Lab5SearchTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        ASSERT_TRUE(exists_file(indexer_bin())) << indexer_bin();
        ASSERT_TRUE(exists_file(search_bin())) << search_bin();
        g_bidx = build_lab5_index();
        ASSERT_FALSE(g_bidx.empty());
        ASSERT_TRUE(exists_file(g_bidx)) << g_bidx;
    }
};

} // namespace

TEST_F(Lab5SearchTest, ImplicitAndEqualsAmp) {
    auto a = search_q(g_bidx, "red car");
    auto b = search_q(g_bidx, "red && car");
    EXPECT_EQ(a.total, b.total);
    EXPECT_EQ(titles(a), titles(b));
    EXPECT_EQ(titles(a), std::set<std::string>{"Alpha"});
}

TEST_F(Lab5SearchTest, OrOperator) {
    auto r = search_q(g_bidx, "yellow || bicycle");
    EXPECT_EQ(r.total, 2);
    EXPECT_EQ(titles(r), (std::set<std::string>{"Beta", "Gamma"}));
}

TEST_F(Lab5SearchTest, NotOperator) {
    auto r = search_q(g_bidx, "car && !yellow");
    EXPECT_EQ(titles(r), std::set<std::string>{"Alpha"});
}

TEST_F(Lab5SearchTest, ParensAndPriority) {
    auto r = search_q(g_bidx, "(red || yellow) && car");
    EXPECT_EQ(titles(r), (std::set<std::string>{"Alpha", "Beta"}));
}

TEST_F(Lab5SearchTest, WhitespaceTolerance) {
    auto a = search_q(g_bidx, "  red   &&    car  ");
    auto b = search_q(g_bidx, "red&&car");
    EXPECT_EQ(a.total, b.total);
    EXPECT_EQ(titles(a), titles(b));
}

TEST_F(Lab5SearchTest, AndNotSelfEmpty) {
    auto r = search_q(g_bidx, "car && !car");
    EXPECT_EQ(r.total, 0);
    EXPECT_TRUE(r.hits.empty());
}

TEST_F(Lab5SearchTest, CommutativeOr) {
    auto a = search_q(g_bidx, "yellow || red");
    auto b = search_q(g_bidx, "red || yellow");
    EXPECT_EQ(titles(a), titles(b));
}

TEST_F(Lab5SearchTest, TimeMsPresent) {
    auto r = search_q(g_bidx, "engine");
    EXPECT_GE(r.time_ms, 0.0);
}

TEST_F(Lab5SearchTest, PaginationOffsetLimit) {
    auto q = std::string("car || engine || bicycle || diesel");
    auto p0 = search_q(g_bidx, q, 0, 1);
    auto p1 = search_q(g_bidx, q, 1, 1);
    EXPECT_GE(p0.total, 2);
    ASSERT_EQ(p0.hits.size(), 1u);
    ASSERT_EQ(p1.hits.size(), 1u);
    EXPECT_NE(p0.hits[0].id, p1.hits[0].id);
}

TEST_F(Lab5SearchTest, FileQueriesMode) {
    std::string dir = make_tmpdir();
    ASSERT_FALSE(dir.empty());
    std::string qf = dir + "/q.txt";
    ASSERT_TRUE(write_file(qf, "red car\nyellow\n"));
    std::string out;
    int rc = run_cmd(search_bin() + " \"" + g_bidx + "\" \"" + qf + "\"", &out);
    EXPECT_EQ(rc, 0) << out;
    int queries = 0, ends = 0;
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.rfind("QUERY ", 0) == 0) ++queries;
        if (line == "END") ++ends;
    }
    EXPECT_EQ(queries, 2);
    EXPECT_EQ(ends, 2);
}

TEST_F(Lab5SearchTest, BadParenthesesError) {
    auto r = search_q(g_bidx, "(red || yellow");
    EXPECT_EQ(r.total, 0);
    EXPECT_TRUE(r.error || r.raw.find("ERROR") != std::string::npos);
}

TEST_F(Lab5SearchTest, OutputHasTitleAndUrl) {
    auto r = search_q(g_bidx, "diesel");
    ASSERT_FALSE(r.hits.empty());
    EXPECT_EQ(r.hits[0].title, "Delta");
    EXPECT_EQ(r.hits[0].url, "http://d");
}