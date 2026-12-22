CXX      ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -pthread
GTEST_CFLAGS := $(shell pkg-config --cflags gtest 2>/dev/null)
GTEST_LIBS   := $(shell pkg-config --libs gtest_main 2>/dev/null)
ifeq ($(GTEST_LIBS),)
  GTEST_LIBS := -lgtest -lgtest_main -pthread
endif

ROOT := ..
BIN3 := $(ROOT)/3/tokenize/tokenize_pipeline
BIN4 := $(ROOT)/4/indexer/build_index
BIN5 := $(ROOT)/5/search/boolean_search

.PHONY: all bins test clean

all: test_lab3_tokenize test_lab4_index test_lab5_search test_lab_compress test_lab_tfidf

bins:
	$(MAKE) -C $(ROOT)/3/tokenize
	$(MAKE) -C $(ROOT)/4/indexer
	$(MAKE) -C $(ROOT)/5/search

test_lab3_tokenize: test_lab3_tokenize.cpp
	$(CXX) $(CXXFLAGS) $(GTEST_CFLAGS) -o $@ $< $(GTEST_LIBS)

test_lab4_index: test_lab4_index.cpp
	$(CXX) $(CXXFLAGS) $(GTEST_CFLAGS) -I../common -o $@ $< ../common/porter.cpp $(GTEST_LIBS)

test_lab5_search: test_lab5_search.cpp
	$(CXX) $(CXXFLAGS) $(GTEST_CFLAGS) -o $@ $< $(GTEST_LIBS)

test_lab_compress: test_lab_compress.cpp
	$(CXX) $(CXXFLAGS) $(GTEST_CFLAGS) -I../common -o $@ $< $(GTEST_LIBS)

test_lab_tfidf: test_lab_tfidf.cpp
	$(CXX) $(CXXFLAGS) $(GTEST_CFLAGS) -I../common -o $@ $< $(GTEST_LIBS)

test: bins all
	@ok=0; \
	./test_lab3_tokenize || ok=1; \
	./test_lab4_index || ok=1; \
	./test_lab5_search || ok=1; \
	./test_lab_compress || ok=1; \
	./test_lab_tfidf || ok=1; \
	exit $$ok

clean:
	rm -f test_lab3_tokenize test_lab4_index test_lab5_search test_lab_compress test_lab_tfidf