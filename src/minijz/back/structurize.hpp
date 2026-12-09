#pragma once
// === structurize.hpp ========================================
// the C backend's structure analysis, now ON THE STRUCTURE ENGINE :
// every table the structured emitter (emit_c_impl.hpp) reads is
// answered by mjz_lib's SESE kernel family -- calculate_sese_structure
// (graph/opt/structure.hpp), the five-step non-SESE edge removal --
// instead of the hand-rolled dominator/loop/pdom pipeline. What the
// swap adds over the old plan:
//
//   * the REMOVED-EDGE LIST -- the goto territory. Step 1 removes
//     every irreducible back edge (the second entry into a cycle),
//     step 4 removes every cross edge (an edge answering NONE of the
//     three relations: a dom b / b dom a / b pdom a), both re-added
//     by the client as gotos. The masks land on the plan as
//     goto0/goto1 -- one per block terminator arm -- so the emitter
//     routes exactly those edges as jumps and never wastes a
//     construct claim on them.
//   * the tables are the CLEANED graph's truth: the dominance and
//     the natural-loop rows of the graph minus the irreducibles (a
//     two-entry cycle repairs into a reducible loop once its second
//     entry leaves as a goto -- loops the raw tables could not see
//     at all), and the post-dominators rooted at the CLEANED exits
//     (a row emptied by the removals is a new exit, the goto
//     re-attaches it).
//   * the SUBGRAPH STACK of nesting SESE regions (a dom b, b pdom
//     a -- fully structured subgraphs, outermost first, parent
//     links) rides on the plan (S.sese) for the consumers that want
//     the region view; the emitter's ladder keeps its own walk.
//
// THE PORT FACE: StructPlan keeps the emitter's field names verbatim
// (pos/ib/ie/loops/pdom, dominates(), is_header()), so emit_c_impl
// needs no table changes -- the ladder is self-verifying (its claims
// are checked against the RAW edges before any text is written, the
// fallback is the flat emission), and the cleaned tables only GROW
// what can be structured: an irreducible graph that forced the flat
// path before now structures, with the removed edges as its gotos.
//
// ALGORITHM (make_struct_plan, over the destroyed Fn):
//   1. the successor CSR (the count-fill build from an.hpp: succ0
//      rides slot 0, succ1 slot 1 when succ0 is valid, junk skipped
//      -- the clean-rows contract the engine holds);
//   2. calculate_sese_structure(fs, entry 0): the five steps --
//      irreducible removal, the cleaned dom/pdom tables, the loop
//      stack, the cross-edge removal, the SESE region stack -- all
//      inside the engine ( see structure.hpp 's own banner ) ;
//   3. the goto masks: the removed list walked once in flat id
//      order ( the rows own their `from` -- no get_edge_from walks )
//      , each removed id marked on its ( block , arm ) pair ;
//   4. pos[] translates EmitPlan::order positions <-> block ids: the
//      analysis is keyed by block, the emission walks the layout.
//
// DATA STRUCTURES (StructPlan fields and what each answers):
//   pos[b]      the trace-layout position of b (NONE: unreachable,
//               not in P.order -- never emitted, never structured)
//   ib/ie       the CLEANED dominance intervals; dominates() is the
//               O(1) containment test
//   loops       the CLEANED natural-loop forest: loops.range()[h]
//               lists h then its members; empty row = not a header
//   pdom[b]     the CLEANED immediate post-dominator (the if/join
//               table; NONE = reaches no cleaned exit)
//   goto0/1[b]  the terminator arm's edge is on the removed list --
//               route it as a jump, no construct owns it
//   sese        the engine's whole answer (moved in, no copies):
//               the sorted removed list + reason row, the frontiers,
//               the SESE region stack with the member rows, the
//               cleaned graph + its id trace
//
// THEORY: why the structurer can trust these tables. The emitter
//   never rewrites the CFG -- it restructures the TEXT, so every
//   construct it emits (while/do-while/for/if) is only a claim about
//   control flow the tables already prove: a back edge is u->h with
//   dominates(h,u) (that is what made the natural-loop row); an
//   if/else re-joins at pdom (that is the definition of the
//   immediate post-dominator); the loop members are exactly the
//   blocks the construct may claim. Whatever the tables cannot
//   express is the removed list -- and the emitter routes exactly
//   that as goto/label (the flat emission the C backend has always
//   had remains the final fallback).
//
// CONSUMERS: emit_c_impl.hpp (the structured body emitter; the ONLY
//   consumer -- the x64 backend keeps its flat label/jump layout).
//   Runtime-only by construction (std::vector tables, no constexpr
//   proof ever reads them), so the bodies are plain inline.

#include "../graph_lib.hpp"
#include "emit_plan.hpp"

#include <span>
#include <utility>
#include <vector>

struct StructPlan {
  std::vector<uint32_t> pos{};      // block -> position in P.order (NONE)
  std::vector<uint32_t> ib{}, ie{}; // CLEANED dominance intervals
  gns::basic_forest_t<V, std::vector<ulen>> loops{}; // CLEANED, per header
  std::vector<uint32_t> pdom{};       // CLEANED immediate post-dominator / NONE
  std::vector<char> goto0{}, goto1{}; // the removed-list arm masks
  // the engine's whole answer, moved in ( the removed list + reason
  // row , the frontiers , the region stack + member rows , the
  // cleaned graph + id trace -- zero copies , zero extra allocations )
  mjz::opt_ns::structure_ns::sese_structure_t<V> sese{};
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
  // the removed-edge census : the goto territory's size ( the
  // emitter 's diagnostics read it )
  uint32_t n_removed() const { return uint32_t(sese.removed_edges.size()); }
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
  // (succ0 rides slot 0, succ1 slot 1 when succ0 is valid -- the arm
  // masks below read that layout back; junk = NONE, never an edge)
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
  // -- THE ENGINE ROUND : the five-step SESE core answers everything -
  // (the entry is block 0 -- the destroyed Fn's single entry; the
  // tables are the CLEANED graph's truth, the removed list is the
  // goto territory, the region stack rides along)
  S.sese = mjz::opt_ns::structure_ns::calculate_sese_structure<V>(fs, 0);
  auto &se = S.sese;
  S.ib.resize(se.interval_begin.size());
  S.ie.resize(se.interval_end.size());
  for (size_t k = 0; k < se.interval_begin.size(); ++k)
    S.ib[k] = (uint32_t)se.interval_begin[k];
  for (size_t k = 0; k < se.interval_end.size(); ++k)
    S.ie[k] = (uint32_t)se.interval_end[k];
  S.loops = std::move(se.loops);
  S.pdom.assign(nb, NONE);
  for (uint32_t b = 0; b < nb && b < se.pdom.size(); ++b)
    S.pdom[b] = se.pdom[b] < nb ? (uint32_t)se.pdom[b] : NONE;
  // -- the goto masks : the removed list walked once in flat id order
  // ( = row order , the rows own their `from` -- no get_edge_from
  // binary searches ) , each id marked on its ( block , arm ) pair .
  // succ0 rides slot 0 , succ1 slot 1 when succ0 is valid -- the
  // count-fill build 's own layout read back .
  {
    std::vector<char> edge_goto(fs.edge_count(), 0);
    for (uintlen_t e : se.removed_edges)
      if (e < fs.edge_count())
        edge_goto[e] = 1;
    S.goto0.assign(nb, 0);
    S.goto1.assign(nb, 0);
    for (uint32_t b = 0; b < nb; ++b) {
      const bool has0 = fn.succ0(b) != NONE;
      const uintlen_t base = fs.nodes_index[b];
      S.goto0[b] = has0 && edge_goto[base] ? 1 : 0;
      S.goto1[b] = fn.succ1(b) != NONE && edge_goto[base + has0] ? 1 : 0;
    }
  }
  return S;
}
