CXX ?= g++
CXXFLAGS := -std=c++17 -O1 -Wall -Wextra -Istubs -I../../main

test: test_engine
	./test_engine

test_engine: test_engine.cpp ../../main/quantum_engine.cpp
	$(CXX) $(CXXFLAGS) $^ -o $@

clean:
	rm -f test_engine
.PHONY: test clean
