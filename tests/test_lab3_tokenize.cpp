#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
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
    return cwd + "/..";
}

std::string tokenize_bin() {
    return repo_root() + "/3/tokenize/tokenize_pipeline";
}

bool exists_file(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string make_tmpdir() {
    char tmpl[] = "/tmp/lab3_gtest_XXXXXX";
    char* p = mkdtemp(tmpl);
    if (!p) throw std::runtime_error("mkdtemp failed");
    return std::string(p);
}

void write_file(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    ASSERT_TRUE(f.good()) << path;
    f << data;
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int run_cmd(const std::string& cmd, std::string* out = nullptr) {
    std::string full = cmd + " 2>&1";
    FILE* pipe = popen(full.c_str(), "r");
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
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return -1;
    p = js.find(':', p);
    if (p == std::string::npos) return -1;
    ++p;
    while (p < js.size() && (js[p] == ' ' || js[p] == '\t')) ++p;
    return std::strtod(js.c_str() + p, nullptr);
}

long long json_int(const std::string& js, const std::string& key) {
    return (long long)json_num(js, key);
}

struct TokRun {
    std::string dir;
    std::string stdout_text;
    std::string stats;
    int code = 0;
};

TokRun run_tokenize(const std::string& text) {
    TokRun r;
    r.dir = make_tmpdir();
    std::string inp = r.dir + "/texts.txt";
    std::string out = r.dir + "/results";
    mkdir(out.c_str(), 0755);
    write_file(inp, text);
    std::string cmd = tokenize_bin() + " \"" + inp + "\" --out \"" + out + "\"";
    r.code = run_cmd(cmd, &r.stdout_text);
    r.stats = read_file(out + "/stats.json");
    return r;
}

}

TEST(Lab3CLI, BinaryExists) {
    ASSERT_TRUE(exists_file(tokenize_bin()))
        << "Build first: make -C 3/tokenize";
}

TEST(Lab3CLI, UsageOnNoArgs) {
    std::string out;
    int rc = run_cmd(tokenize_bin(), &out);
    EXPECT_NE(rc, 0);
}

TEST(Lab3CLI, LowercaseAndDocumentStats) {
    auto r = run_tokenize(
        "Hello HELLO World\n<<<DOC_END>>>\nFoo bar\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0) << r.stdout_text;
    EXPECT_EQ(json_int(r.stats, "documents"), 2);
    EXPECT_GE(json_int(r.stats, "token_count"), 4);
    EXPECT_GT(json_num(r.stats, "avg_token_length"), 0.0);
    EXPECT_GE(json_int(r.stats, "unique_terms"), 1);
    EXPECT_GE(json_int(r.stats, "unique_stems"), 1);
    EXPECT_GE(json_num(r.stats, "elapsed_ms"), 0.0);

    std::string tsv = read_file(r.dir + "/results/term_freq.tsv");
    EXPECT_NE(tsv.find("hello"), std::string::npos);
    bool has_upper_hello = false;
    std::istringstream iss(tsv);
    std::string line;
    std::getline(iss, line);
    while (std::getline(iss, line)) {
        if (line.rfind("HELLO\t", 0) == 0) has_upper_hello = true;
    }
    EXPECT_FALSE(has_upper_hello);
}

TEST(Lab3CLI, HyphenApostropheNumbers) {
    auto r = run_tokenize(
        "state-of-the-art don't 3.14 algorithms\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0) << r.stdout_text;
    std::string tsv = read_file(r.dir + "/results/term_freq.tsv");
    EXPECT_TRUE(tsv.find("3.14") != std::string::npos ||
                tsv.find("3\t") != std::string::npos);
    EXPECT_GE(json_int(r.stats, "token_count"), 3);
}

TEST(Lab3CLI, PunctuationIsSeparator) {
    auto r = run_tokenize("one, two; three!\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0);
    std::string tsv = read_file(r.dir + "/results/term_freq.tsv");
    EXPECT_NE(tsv.find("one\t"), std::string::npos);
    EXPECT_NE(tsv.find("two\t"), std::string::npos);
    EXPECT_NE(tsv.find("three\t"), std::string::npos);
    EXPECT_EQ(tsv.find(",\t"), std::string::npos);
}

TEST(Lab3CLI, StemCountNotGreaterThanTerms) {
    auto r = run_tokenize(
        "connecting connected connection connections\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0);
    EXPECT_LE(json_int(r.stats, "unique_stems"),
              json_int(r.stats, "unique_terms"));
}

TEST(Lab3CLI, SpeedPositive) {
    std::string body;
    for (int i = 0; i < 500; ++i) body += "algorithm data structure ";
    body += "\n<<<DOC_END>>>\n";
    auto r = run_tokenize(body);
    ASSERT_EQ(r.code, 0);
    EXPECT_GT(json_num(r.stats, "speed_kb_per_sec"), 0.0);
}

TEST(Lab3CLI, WritesFreqTables) {
    auto r = run_tokenize("alpha beta alpha\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0);
    EXPECT_TRUE(exists_file(r.dir + "/results/term_freq.tsv"));
    EXPECT_TRUE(exists_file(r.dir + "/results/stem_freq.tsv"));
}

TEST(Lab3CLI, DocumentOnlyPunctuation) {
    auto r = run_tokenize(",.;!?()[]{}<>\"'`~@#$%^&*+=|\\/ \n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0) << r.stdout_text;
    
    EXPECT_EQ(json_int(r.stats, "documents"), 1);
    
    EXPECT_EQ(json_int(r.stats, "token_count"), 0);
    
    EXPECT_EQ(json_int(r.stats, "unique_terms"), 0);
    EXPECT_EQ(json_int(r.stats, "unique_stems"), 0);
    
    std::string tsv = read_file(r.dir + "/results/term_freq.tsv");
    EXPECT_NE(tsv.find("term\tfreq\trank"), std::string::npos);
    
    std::istringstream iss(tsv);
    std::string line;
    std::getline(iss, line);
    EXPECT_FALSE(std::getline(iss, line)) << "Ожидался пустой TSV, но есть: " << line;
}

TEST(Lab3CLI, VeryLongToken) {
    std::string long_word(1000, 'a');
    auto r = run_tokenize(long_word + "\n<<<DOC_END>>>\n");
    ASSERT_EQ(r.code, 0) << r.stdout_text;
    
    EXPECT_EQ(json_int(r.stats, "documents"), 1);
    
    EXPECT_GE(json_int(r.stats, "token_count"), 1);
    
    std::string tsv = read_file(r.dir + "/results/term_freq.tsv");
    EXPECT_NE(tsv.find(long_word), std::string::npos);
}