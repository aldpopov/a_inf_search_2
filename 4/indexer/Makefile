CXX = g++
CXXFLAGS = -O2 -std=c++17 -Wall -Wextra -I../../common
VPATH = ../../common
OBJS = main.o tokenizer.o porter.o

build_index: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

main.o: main.cpp tokenizer.hpp porter.hpp hashmap.hpp strpool.hpp binformat.hpp
tokenizer.o: tokenizer.cpp tokenizer.hpp
porter.o: porter.cpp porter.hpp

clean:
	rm -f $(OBJS) build_index