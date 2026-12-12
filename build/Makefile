# build/Makefile -- the hand-rolled build ( tabs , -j1 , NO header
# deps : ` make -f build/Makefile touch ` after any header edit -- the
# stale-binary pitfall the minijzc main tree 's own Makefile carries )
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O0 -g -w -I src
BIN     := build/lox
UNITS   := build/units

all: $(BIN) $(UNITS)

touch:
	touch src/tu/main.cpp src/tu/units.cpp

$(BIN): src/tu/main.cpp $(wildcard src/lox/*.hpp) src/lox.hpp
	$(CXX) $(CXXFLAGS) src/tu/main.cpp -o $(BIN)

$(UNITS): src/tu/units.cpp $(wildcard src/lox/*.hpp) src/lox.hpp
	$(CXX) $(CXXFLAGS) src/tu/units.cpp -o $(UNITS)

.PHONY: all touch clean
clean:
	rm -f $(BIN) $(UNITS)
