#pragma once
// === structurize.hpp ========================================
// the C backend's structure analysis: the tables the structured
// emitter (emit_c_impl.hpp) needs to recognize while / do-while /
// for(;;) / if-else shapes in the destroyed block soup, computed
// once per function from the SAME mjz_lib kernels the SSA analysis
// runs (an.hpp): dominance intervals for the O(1) dominates() test
// that classifies back edges, the natural-loop member rows keyed by
// header (the loop regions), and -- the one part the SSA analysis
// never needed -- immediate POST-dominators: the join block an
// if/else region re-converges at, from the multiple-exit variant of
// the dominator kernel run on the reversed CFG.
//
// ALGORITHM (make_struct_plan, over the destroyed Fn):
//   1. the successor CSR (the count-fill build from an.hpp), preds =
//      its kernel-computed inverse;
//   2. dominators from entry 0 (Lengauer-Tarjan) -> dominator forest
//      -> DFS intervals (ib/ie): dominates(d,s) is one containment
//      test;
//   3. natural loops per header off those intervals (the kernel row
//      includes the header itself; count_zero_sized_headers keeps
//      the row table dense so is_header is just "row non-empty");
//   4. post-dominators: every block with no successors is an exit;
//      the exits root the REVERSED CFG through a virtual node and
//      the same dominator kernel answers the immediate post-
//      dominator per block. Blocks that cannot reach any exit
//      (infinite loops without a break) and blocks dominated only by
//      the virtual exit answer NONE -- their joins do not exist and
//      the emitter falls back to goto routing there.
//   5. pos[] translates EmitPlan::order positions <-> block ids: the
//      analysis is keyed by block, the emission walks the layout.
//
// DATA STRUCTURES (StructPlan fields and what each answers):
//   pos[b]      the trace-layout position of b (NONE: unreachable,
//               not in P.order -- never emitted, never structured)
//   ib/ie       dominance intervals; dominates() is the O(1) test
//   loops       the natural-loop forest: loops.range()[h] lists h
//               then its members; empty row = not a header
//   pdom[b]     the immediate post-dominator (the if/join table)
//
// THEORY: why the structurer can trust these tables. The emitter
//   never rewrites the CFG -- it restructures the TEXT, so every
//   construct it emits (while/do-while/for/if) is only a claim about
//   control flow the tables already prove: a back edge is u->h with
//   dominates(h,u) (that is what made the natural-loop row); an
//   if/else re-joins at pdom (that is the definition of the
//   immediate post-dominator); the loop members are exactly the
//   blocks the construct may claim. Whatever the tables cannot
//   express stays on the goto/label fallback -- the flat emission
//   the C backend has always had.
//
// CONSUMERS: emit_c_impl.hpp (the structured body emitter; the ONLY
//   consumer -- the x64 backend keeps its flat label/jump layout).
//   Runtime-only by construction (std::vector tables, no constexpr
//   proof ever reads them), so the bodies are plain inline.

#include "../graph_lib.hpp"
#include "emit_plan.hpp"

#include <span>
#include <vector>

struct StructPlan {
  std::vector<uint32_t> pos{}; // block -> position in P.order (NONE)
  std::vector<uint32_t> ib{}, ie{}; // dominance intervals
  gns::basic_forest_t<V, std::vector<ulen>> loops{}; // per header
  std::vector<uint32_t> pdom{};  // immediate post-dominator / NONE
  uint32_t n{};

  constexpr bool dominates(uint32_t d, uint32_t s) const {
    if (d >= n || s >= n || d == NONE || s == NONE)
      return false;
    if (ib[d] == 0 || ib[s] == 0)
      return false; // unreachable-from-entry: no dominance claim
    return ib[d] <= ib[s] && ie[d] >= ie[s];
  }
  bool is_header(uint32_t h) const {
    return h < n && !loops.range()[h].empty();
  }
};

inline StructPlan make_struct_plan(const Fn &fn, const EmitPlan &P) {
  StructPlan S{};
  const uint32_t nb = fn.nblocks();
  S.n = nb;
  S.pos.assign(nb, NONE);
  for (uint32_t p = 0; p < P.order.size(); ++p)
    if (P.order[p] < nb)
      S.pos[P.order[p]] = p;
  // -- the successor CSR, the an.hpp count-fill build verbatim ------
  gns::basic_forest_t<V, std::vector<ulen>> fs{};
  {
    std::vector<uintlen_t> end(nb + 1, 0);
    for (uint32_t b = 0; b < nb; ++b)
      end[b + 1] = end[b] + uintlen_t(fn.succ0(b) != NONE) +
                   uintlen_t(fn.succ1(b) != NONE);
    fs.edges.assign(end[nb], 0);
    fs.nodes_index.assign(nb, 0);
    for (uint32_t b = 0; b < nb; ++b) {
      fs.nodes_index[b] = end[b];
      uint32_t e = (uint32_t)end[b];
      if (fn.succ0(b) != NONE)
        fs.edges[e++] = fn.succ0(b);
      if (fn.succ1(b) != NONE)
        fs.edges[e++] = fn.succ1(b);
    }
  }
  auto fp = fs.make_inv(nb);
  const auto idom = gns::calculate_dominators_from_entry<V>(0, fs, fp);
  const auto dom_tree = gns::make_dominator_forest_given_dominators<V>(idom);
  const auto iv = gns::calculate_dominance_intervals_given_dominators_and_forest<V>(
      dom_tree, idom);
  S.ib.resize(iv.first.size());
  S.ie.resize(iv.second.size());
  for (size_t k = 0; k < iv.first.size(); ++k)
    S.ib[k] = (uint32_t)iv.first[k];
  for (size_t k = 0; k < iv.second.size(); ++k)
    S.ie[k] = (uint32_t)iv.second[k];
  S.loops =
      gns::calculate_natural_loops_with_header_given_dominance_intervals<V>(
          S.ib, S.ie, fp, true);
  // -- post-dominators: exits root the reversed CFG ------------------
  // (blocks with no successor end the function; a virtual exit node
  // makes the multiple exits one entry for the kernel)
  std::vector<uintlen_t> exits{};
  for (uint32_t b = 0; b < nb; ++b)
    if (fn.succ0(b) == NONE && fn.succ1(b) == NONE)
      exits.push_back(b);
  S.pdom.assign(nb, NONE);
  if (!exits.empty()) {
    const auto pd = gns::calculate_post_dominators_from_exits<V>(
        std::span<const uintlen_t>(exits), fs);
    for (uint32_t b = 0; b < nb && b < pd.size(); ++b)
      S.pdom[b] = pd[b] < nb ? (uint32_t)pd[b] : NONE;
  }
  return S;
}
