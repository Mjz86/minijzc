// the String-lib battery harness (the standing protocol's shape, see
// CONTINUE.md): the 12 suites through alllib's own driver + the graph
// fuzz round through its CLI ( --iters / --seconds / --seed / --quiet ) .
// built against the vendored clone through the scripts/mjz_lib symlink
// ( ../mjz_lib resolves through it ) .
#include "mjz_lib/graph/test/alllib.hpp"
#include "mjz_lib/graph/test/graph_fuzz.hpp"
#include <cstdio>

int main(int argc, char **argv) {
  if (int r = mjz::graph_ns::test_ns::run_all_graph_tests()) {
    std::printf("BATTERY FAILED\n");
    return r;
  }
  return mjz::graph_ns::test_ns::run_graph_fuzz(argc, argv);
}
