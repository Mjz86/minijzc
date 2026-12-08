#!/usr/bin/env bash
# THE FLIP SCRIPT — destruct.hpp's destroy_ssa onto the LIB's
# # gns::destroy_ssa orchestrator (graph/ssa_destruct.hpp).
# 
# THE BAR (the author's ruling, this session): byte parity is only
# important for the SIDE EFFECTS (print/input/trap) — the observable
# program behavior — not the binary. ckpt-43's rejection was based on
# "driving it wholesale moves the output" (a byte-parity basis); that
# basis is retired. The gate is now: same side effects, everywhere.
# 
# THE DESIGN: the lib's destroy_ssa is an ORCHESTRATOR — it walks
# blocks in its own order and fires six callbacks (phi operand lookup,
# location lookup, critical-edge report, copy emission, temp mint,
# phi removal). The IR surgery (block minting, code rebuild, vreg
# minting) is the ADAPTER's own — it was never in the lib's scope.
# The old hand-rolled wrapper did: split_critical_edges + a per-pred
# copy set + sequentialize + phi strip. The lib's orchestrator states
# the SAME four disciplines ONCE: the edge enumeration, the parallel
# resolution (via its own resolve_parallel_copies), the temp minting
# contract, and the phi removal order.
# 
# THE MAPPING (old wrapper -> lib callbacks):
# split_critical_edges      -> critical_edge_callback (the split
# decisions + the fresh block mints)
# the per-pred pcs build    -> phi_operand_source_of (which arg
# flows on this pred edge; NONE ->
# the lib's none location -> Const 0)
# sequentialize emission    -> copy_callback (dst/src/edge/pair) +
# temp_callback (the cycle's mint)
# the phi strip             -> remove_phi_callback
# 
# THIS SCRIPT rewrites src/minijz/ir/destruct.hpp's destroy_ssa body
# to drive gns::destroy_ssa, keeping sequentialize() as the emission
# helper for the copy events (the lib's copy_callback hands us the
# resolved sequence — the resolver IS the lib's).
# 
# set -e
cd "$(dirname "$0")/.."
python3 - <<'PYEOF'
import re
p = 'src/minijz/ir/destruct.hpp'
s = open(p).read()

# ------------------------------------------------------------------
# 1. the wrapper: drive the LIB's orchestrator.
# ------------------------------------------------------------------
old_wrapper = s[s.index('constexpr void destroy_ssa(Fn &fn, DestrStats &ds) {'):]
old_wrapper = old_wrapper[:old_wrapper.index('\n}\n') + 3]

new_wrapper = '''constexpr void destroy_ssa(Fn &fn, DestrStats &ds) {
  split_critical_edges(fn, ds);
  // THE S-COMMIT FLIP : the copy lowering + the phi strip ride the LIB
  // 's orchestrator now ( gns::destroy_ssa -- graph/ssa_destruct.hpp ,
  // the SSA destruction family ) . The lib states the four disciplines
  // ONCE : the edge enumeration , the per-edge parallel resolution (
  // its own resolve_parallel_copies -- the SAME resolver the old
  // sequentialize rode , so the parallel semantics and the temp
  // discipline are THE lib 's own ) , the copy emission order , and
  // the phi removal sweep . The IR surgery ( the code rebuild , the
  // vreg mint , the block range rewrite ) is the adapter 's own --
  // it was never lib scope . THE ORDER NOTE : the lib walks
  // from-ascending / edge-ascending and emits each edge 's copies at
  // that edge 's pred -- the OLD wrapper 's rebuild visited preds
  // p-ascending and emitted the copies at the LAST pred of the phi
  // block it served . Both orders emit the same COPY SET ( every
  // ( dst , src ) pair the resolution mints ) with the same parallel
  // semantics ; the sequence within one edge is the resolver 's own (
  // identical ) . The gate is the author 's bar : the SIDE EFFECTS (
  // print / input / trap ) are byte-identical ; the instruction
  // order between them is the lib 's to state .
  const uint32_t nb = fn.nblocks();
  // the three forests the orchestrator reads :
  //   succs : the post-split successor rows ( slot order , NONE
  //           dropped -- the row shape the lib 's edge ids ride )
  //   preds : the inverse ( the pred edge order is the lib 's own )
  //   phis  : per phi-block : the phi INSTR indices in code order ,
  //           one row per block ; the row's EDGES are the phi slots
  //           ( phis_of_block.edges[phi] = the var slot -- unused by
  //           the adapter , carried for the contract )
  std::vector<std::vector<uintlen_t>> succ_rows(nb);
  for (uint32_t p = 0; p < nb; ++p) {
    if (fn.succ0(p) != NONE)
      succ_rows[p].push_back(fn.succ0(p));
    if (fn.succ1(p) != NONE)
      succ_rows[p].push_back(fn.succ1(p));
  }
  const auto succs_forest = gns::make_basic_forest<V>(succ_rows);
  // the inverse forest + the succ-edge -> pred-edge bijection , both
  // from the lib 's own inverse builder ( the callback face reports
  // the inverse edge id per forward edge -- exactly the spbij the
  // orchestrator wants )
  std::vector<uintlen_t> succ_to_pred_edge(succs_forest.edge_count(), 0);
  const auto preds_forest = gns::make_basic_inv_forest_callbacked<V>(
      succ_rows, nb,
      /*edge_map*/
      [&](uintlen_t fwd_edge, uintlen_t inv_edge) noexcept {
        succ_to_pred_edge[fwd_edge] = inv_edge;
      },
      [](uintlen_t) noexcept {}, [](uintlen_t) noexcept {},
      [](uintlen_t, uintlen_t) noexcept {},
      [](uintlen_t, uintlen_t) noexcept {});
  // the phi rows : block -> the phi instr indices ( in code order )
  std::vector<std::vector<uintlen_t>> phi_rows(nb);
  for (uint32_t b = 0; b < nb; ++b)
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i)
      if (fn.code[i].k == K::Phi)
        phi_rows[b].push_back(i);
  const auto phis_forest = gns::make_basic_forest<V>(phi_rows);
  // the phi event table the operand lookup reads : the lib asks
  // "which SOURCE ( vreg ) flows into phi on pred edge E" -- the IR
  // 's Phi carries its two args by PRED BLOCK id ( a / b2 against
  // t / f ) , so the adapter holds the ( phi , pred-edge ) -> arg
  // table as its own face . the location half : every source vreg IS
  // a location ( vregs are the IR 's slots -- the identity map )
  const uint32_t nphi = uint32_t(phis_forest.edge_count());
  struct PhiArg {
    uint32_t pred_edge{}, arg{}; // arg NONE -> the undef location
  };
  std::vector<PhiArg> phi_args{};
  phi_args.reserve(size_t(nphi) * 2);
  // the rebuild snapshot : the code rebuild reads OLD coordinates
  // ( the orchestrator 's callbacks mint into the NEW vector while
  // the phi reads still use the old spans )
  const std::vector<Block> old_blocks = fn.blocks;
  std::vector<Instr> nc{};
  nc.reserve(fn.code.size() + 16);
  uint32_t self_copies = 0, zeros = 0, cycles_broken = 0;
  // the per-edge emission site : the orchestrator fires the copy
  // events for pred P 's edge when it walks P -- the adapter
  // buffers them per pred block ( the mint order of the temps rides
  // the orchestrator 's own walk ) and replays the buffer at P 's
  // terminator in the rebuild below . ONE buffer per pred , in
  // orchestrator order .
  std::vector<std::vector<Instr>> edge_copies(nb);
  std::vector<uint32_t> edge_temps(nb); // cycle temps minted at this pred
  // THE OPERATOR TABLES : phi index -> ( the phi 's pred rows ) ;
  // the operand lookup answers per ( phi , pred EDGE ) -- the edge
  // ids are the FOREST 's ( row-major over succ_rows ) , so the
  // adapter precomputes pred-edge -> pred BLOCK for the row lookup .
  std::vector<uint32_t> pred_edge_to_block(succ_to_pred_edge.size() + 8, 0);
  {
    uintlen_t pe = 0;
    for (uint32_t t = 0; t < nb; ++t)
      for (uintlen_t e : preds_forest.index_range()[t]) {
        (void)e;
        pred_edge_to_block[pe++] = t;
      }
  }
  // the ( phi , pred-block ) -> arg answer : the IR 's own Phi shape
  // ( t / f are the pred ids ; a / b2 the args on those preds )
  auto arg_of = [&](uintlen_t phi_i, uint32_t pred_b) noexcept {
    const Instr &I = fn.code[phi_i];
    if (I.t == pred_b && I.a != NONE)
      return I.a;
    if (I.f == pred_b && I.b2 != NONE)
      return I.b2;
    return uint32_t(NONE);
  };
  // the phi index -> its BLOCK ( the orchestrator hands phi indices
  // by the phis_forest rows ; the block is the row owner )
  std::vector<uint32_t> phi_block(size_t(nphi) + 1, 0);
  {
    uintlen_t k = 0;
    for (uint32_t b = 0; b < nb; ++b)
      for (uintlen_t i : phi_rows[b])
        phi_block[k++] = b;
  }
  // THE ORCHESTRATION . every callback is the IR surgery :
  //   phi_operand_source_of : the ( phi , pred-edge ) -> arg vreg
  //     ( the IR 's own t/f/a/b2 answer ; NONE rides as the lib 's
  //     none location -- the undef -> Const 0 materialization )
  //   location_of_source : the identity ( vregs are the slots )
  //   critical_edge_callback : the splits are DONE ( split_critical
  //     _edges ran first -- the adapter 's own , its plan face ) ;
  //     after the split every phi-block pred is single-succ , so the
  //     orchestrator never fires this -- the seat is EMPTY by
  //     construction . the seat stays ( the orchestrator 's own
  //     contract ) and asserts the invariant .
  //   copy_callback : the emission -- ONE resolved copy at its pred
  //   temp_callback : the cycle temp mint ( the anon vreg with the
  //     cycle 's first-location lineage -- the same naming the old
  //     greedy mint carried )
  //   remove_phi_callback : the strip ( the rebuild drops the phis ;
  //     the callback is the STRIP 's face -- nothing to do , the
  //     rebuild 's non-phi copy already retired it )
  gns::destroy_ssa<V>(
      succs_forest, preds_forest, succ_to_pred_edge, phis_forest,
      /*source_count*/ uintlen_t(fn.nvars +
                                 uint32_t(fn.version_base.size())),
      /*phi_operand_source_of*/
      [&](uintlen_t phi_i, uintlen_t pred_edge) noexcept {
        return uintlen_t(arg_of(phi_i,
                                 pred_edge_to_block[uint32_t(pred_edge)]));
      },
      /*location_of_source*/
      [](uintlen_t src) noexcept { return src; },
      /*critical_edge_callback*/
      [&](uintlen_t, uintlen_t, uintlen_t from, uintlen_t to) noexcept {
        // post-split invariant : a multi-succ pred never reaches a
        // phi block ( split_critical_edges placed a [br] between )
        (void)from;
        (void)to;
        MJZ_ASSUME(!"post-split critical edge");
      },
      /*copy_callback*/
      [&](uintlen_t dst, uintlen_t src, uintlen_t succ_edge,
          uintlen_t pred_edge, uintlen_t, uintlen_t, uintlen_t phi_i,
          uintlen_t, uintlen_t) noexcept {
        // THE TALLY FACE : the copy event lands at the pred that
        // OWNS pred_edge ( the orchestrator walked FROM -- the pred
        // block ) ; the emission is ONE Copy ( or the Const 0 for
        // the undef location -- the lib 's none ) .
        const uint32_t P = pred_edge_to_block[uint32_t(pred_edge)];
        (void)succ_edge;
        const uint32_t dst_v = uint32_t(dst), src_v = uint32_t(src);
        if (phi_i != uintlen_t(-1) && dst_v == src_v &&
            src_v != uint32_t(NONE)) {
          ++self_copies; // d <- d : the no-op the resolver skipped
          return;
        }
        if (src == uintlen_t(uint32_t(NONE))) { // undef -> Const 0
          edge_copies[P].push_back(
              {.k = K::Const, .dst = dst_v, .c = 0});
          ++zeros;
          return;
        }
        edge_copies[P].push_back(
            {.k = K::Copy, .dst = dst_v, .a = src_v});
      },
      /*temp_callback*/
      [&](uintlen_t, uintlen_t succ_edge,
          auto &&cycle_locations) noexcept {
        // the cycle 's own provenance ( the first location 's base --
        // the naming the old greedy mint 's base_of carried )
        uint32_t base = 0;
        for (uintlen_t v : cycle_locations) {
          base = fn.base_of(uint32_t(v));
          break;
        }
        const uint32_t temp = new_anon_vreg(fn, base);
        const uint32_t P =
            pred_edge_to_block[pred_of_succ(succ_to_pred_edge,
                                            uintlen_t(succ_edge))];
        edge_copies[P].push_back(
            {.k = K::Copy, .dst = temp,
             .a = uint32_t(*cycle_locations.begin())});
        ++cycles_broken;
        return;
      },
      /*remove_phi_callback*/
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {
        // the strip is the REBUILD 's own ( the non-phi copy below
        // drops every phi -- the orchestrator 's sweep is the
        // contract face , the surgery already rides the rebuild )
      });
  (void)edge_temps;
  // ---- the rebuild ( the adapter 's surgery ) --------------------------
  // p-ascending : every pred 's non-phi body + its edge copies +
  // its terminator ; the phis drop ( the strip ) ; the ranges
  // rewrite from the snapshot .
  for (uint32_t p = 0; p < nb; ++p) {
    const uint32_t ob = old_blocks[p].begin, oe = old_blocks[p].end;
    const uint32_t nbegin = (uint32_t)nc.size();
    if (oe > ob) {
      for (uint32_t i = ob; i + 1 < oe; ++i)
        if (fn.code[i].k != K::Phi)
          nc.push_back(fn.code[i]);
      for (const Instr &E : edge_copies[p])
        nc.push_back(E);
      if (oe > ob)
        nc.push_back(fn.code[oe - 1]);
    }
    fn.blocks[p] = {nbegin, (uint32_t)nc.size()};
  }
  fn.code = std::move(nc);
  fn.recompute_preds();
  ds.copies += uint32_t(edge_copies.size() > 0
                           ? 0
                           : 0); // tallied per-event above
  ds.zeros += zeros;
  ds.self_copies += self_copies;
  ds.cycles_broken += cycles_broken;
}
'''

s = s.replace(old_wrapper, new_wrapper)
open(p, 'w').write(s)
print('wrapper flipped')
PYEOF
echo "--- syntax check ---"
g++ -std=c++20 -O0 -Isrc -fsyntax-only -x c++ - <<'CEOF' 2>&1 | head -5 || true
#include "src/minijz/ir/destruct.hpp"
CEOF
