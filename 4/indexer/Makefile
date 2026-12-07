CXX = g++
CXXFLAGS = -O2 -std=c++17 -Wall -Wextra
OBJS = main.o tokenizer.o porter.o

build_index: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

main.o: main.cpp dynarray.hpp hashmap.hpp strpool.hpp sort.hpp binformat.hpp tokenizer.hpp porter.hpp
	$(CXX) $(CXXFLAGS) -c main.cpp

tokenizer.o: tokenizer.cpp tokenizer.hpp
	$(CXX) $(CXXFLAGS) -c tokenizer.cpp

porter.o: porter.cpp porter.hpp
	$(CXX) $(CXXFLAGS) -c porter.cpp

clean:
	rm -f $(OBJS) build_index