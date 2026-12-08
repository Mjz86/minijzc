#include "/home/z/my-project/minijzc/src/minijz/graph_lib.hpp"
#include <cstdio>
#include <vector>
using namespace mjz;
int main() {
  // the minimal shape: 2 blocks; block1 has 1 succ (block2);
  // block2 holds 2 phis; the pred edge from block1.
  // forests: succs: b0 -> (b1), b1 -> (b2), b2 -> ()
  std::vector<std::vector<uintlen_t>> succ_rows{
      {1}, {2}, {}};
  const auto succs_f = gns::make_basic_forest<V>(succ_rows);
  auto [preds_f, bij] = succs_f.make_inv_bij(3, false);
  std::vector<std::vector<uintlen_t>> phi_rows{{}, {}, {10, 11}};
  const auto phis_f = gns::make_basic_forest<V>(phi_rows);
  // vreg_count = 24 -> phi ids at source_count + instr idx
  const uint32_t vreg_count = 24;
  uint32_t phi_dst[12] = {0};
  phi_dst[10] = 24; phi_dst[11] = 25; // the phi dst vregs
  gns::destroy_ssa<V>(
      succs_f, preds_f, bij, phis_f, uintlen_t(vreg_count),
      [&](uintlen_t phi, uintlen_t) noexcept {
        return uintlen_t(-1); // both args undef
      },
      [&](uintlen_t src) noexcept {
        if (src == uintlen_t(-1)) return uintlen_t(-1);
        return src < uintlen_t(vreg_count)
                   ? src
                   : uintlen_t(phi_dst[src - uintlen_t(vreg_count)]);
      },
      [](uintlen_t, uintlen_t, uintlen_t, uintlen_t) noexcept {
        std::printf("CRITICAL fired\n");
      },
      [&](uintlen_t dst, uintlen_t src, uintlen_t, uintlen_t,
          uintlen_t, uintlen_t, uintlen_t, uintlen_t,
          uintlen_t) noexcept {
        std::printf("copy %lu <- %lu\n", (unsigned long)dst,
                    (unsigned long)src);
      },
      [](uintlen_t, uintlen_t, auto &&) noexcept { return; },
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {
        std::printf("remove phi\n");
      });
  std::printf("destroy_ssa ok\n");
  return 0;
}
