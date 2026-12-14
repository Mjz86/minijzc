# the qhi build ( the lox tree 's own no-header-deps discipline --
# ` make -f build/Makefile touch ` after header edits ) .
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O0 -w -I src

all: build/qhi

build/qhi: src/tu/main.cpp src/qhi/*.hpp mjz_lib/mjz_lib/graph/alllib.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o build/qhi src/tu/main.cpp

touch:
	@touch src/tu/main.cpp src/qhi/*.hpp

clean:
	rm -f build/qhi

.PHONY: all touch clean
