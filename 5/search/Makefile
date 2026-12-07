CXX = g++
CXXFLAGS = -O2 -std=c++17 -Wall -Wextra
OBJS = main.o tokenizer.o porter.o

boolean_search: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

main.o: main.cpp index_reader.hpp query.hpp binformat.hpp dynarray.hpp sort.hpp tokenizer.hpp porter.hpp
	$(CXX) $(CXXFLAGS) -c main.cpp

tokenizer.o: tokenizer.cpp tokenizer.hpp
	$(CXX) $(CXXFLAGS) -c tokenizer.cpp

porter.o: porter.cpp porter.hpp
	$(CXX) $(CXXFLAGS) -c porter.cpp

clean:
	rm -f $(OBJS) boolean_search