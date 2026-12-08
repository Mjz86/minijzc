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
  // vreg_count = 24 ; the phi dst vregs ( keyed by the FLAT phi index
  // -- the orchestrator 's own , NOT the instr index ) .
  const uint32_t vreg_count = 24;
  const uint32_t phi_dst[2] = {24, 25};
  gns::destroy_ssa<V>(
      succs_f, preds_f, bij, phis_f, uintlen_t(vreg_count) + 2,
      /*phi_operand_source_of*/
      [&](uintlen_t, uintlen_t, uintlen_t) noexcept {
        return uintlen_t(-1); // both args undef
      },
      /*phi_source_of*/
      [&](uintlen_t phi) noexcept {
        return uintlen_t(phi < 2 ? phi_dst[phi] : uint32_t(-1));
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
      /*temp_callback -- the mint is the client 's now : the returned
         location rides the resolver 's save + restore faces */
      [](uintlen_t, uintlen_t, auto &&, uintlen_t) noexcept -> uintlen_t {
        return uintlen_t(90);
      },
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {
        std::printf("remove phi\n");
      });
  std::printf("destroy_ssa ok\n");
  return 0;
}
