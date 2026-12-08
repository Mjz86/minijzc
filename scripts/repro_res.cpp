#include "/home/z/my-project/minijzc/src/minijz/graph_lib.hpp"
#include <cstdio>
int main() {
  using namespace mjz;
  const uintlen_t N = 2;
  uint32_t emitted = 0;
  gns::resolve_parallel_copies<V>(
      N,
      [&](uintlen_t i) noexcept {
        return i == 0 ? uintlen_t(24) : uintlen_t(25);
      },
      [](uintlen_t) noexcept { return uintlen_t(-1); },
      [&](auto &&) noexcept { return uintlen_t(99); },
      [&](uintlen_t, uintlen_t, uintlen_t, uintlen_t) noexcept {
        std::printf("emit\n");
      });
  std::printf("resolver ok\n");
  return 0;
}
