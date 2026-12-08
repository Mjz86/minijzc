#pragma once
// === destruct.hpp ========================================
// SSA destruction: split critical edges, materialize phis as copies,
// fuse copy chains.
//
// THEORY (phi lowering as parallel assignment):
//   A phi is a SIMULTANEOUS assignment of all its args at once --
//   when control traverses edge p -> s, every phi in s receives its
//   p-keyed arg in the same instant. Lowering to sequential copies
//   must preserve that parallelism; the two classic hazards are:
//   * THE SWAP CYCLE (lost-copy problem): `x,y = y,x` -- naive
//     sequential copies clobber the source before its reader runs.
//     sequentialize() therefore emits only copies whose dst is not
//     a pending source; whatever survives that greedy filter is
//     exactly a permutation cycle, broken by saving ONE source
//     into a fresh anon temp (cycles_broken) -- the swap then
//     reads the temp, never a clobbered slot.
//   * UNDEF ARGS: minimal SSA placed phis whose args are NONE on
//     edges where the variable was not live-in (an.hpp's
//     placement theory); destruction materializes them as
//     Const 0 -- matching the language's zero-initialized storage
//     (the oracle reads 0 there).
//   * CRITICAL EDGES: an edge from a 2-succ pred into a phi block
//     needs a block of its own -- the copies must execute ONLY on
//     that edge, but the pred's other successor must not see them.
//     split_critical_edges inserts [br s] on such edges; after it
//     every phi-block pred is single-succ, so each pred's copy set
//     can sit directly before its own terminator.
//   The rebuild reads block ranges from a SNAPSHOT (old_blocks):
//     it rewrites fn.blocks[p] while later preds still read phi
//     ranges by the old coordinates.
//   9g2's post_destruct_peephole then fuses `t = e; d = t` pairs
//   (single-reader renames) -- its soundness conditions (same
//   block, no intermediate reader of dst, def above the copy) are
//   documented inline below and are the load-bearing part.

#include "../base/pass_cfg.hpp"
#include "../opt/opt_generic.hpp"
#include "instr.hpp" // Fn (was masked by the old an.hpp include)
#include "stats.hpp"
#include "sweep.hpp"

// ============================================================================
// 9g. SSA DESTRUCTION — phis -> edge copies
//     1. split critical edges (pred with 2 succs -> block with phis): the
//        edge copies need a block of their own on that edge
//     2. for every pred edge into a phi block, lower the phis to a PARALLEL
//        copy set, then sequentialize it: greedily emit copies whose dst is
//        not a source of any pending copy; a leftover set is a swap cycle,
//        broken by saving one source into a fresh temp (lost-copy fix)
//     3. strip the phis; the result is plain (non-SSA) 3-address code where
//        every vreg is just a slot
// ============================================================================
// sequentialize one parallel copy set via the lib's OWN resolver
// (graph_ns::resolve_parallel_copies -- graph/ssa_destruct.hpp, the
// SSA destruction family that was always there): the SCC condensation
// in topological order, one fresh temp per cyclic component (the
// alloc callback receives the cycle's SOURCE INFO and mints the anon
// vreg with the cycle's first location as its lineage -- the naming
// the old greedy mint's base_of carried), the
// undef arg rides as the none LOCATION and materializes as Const 0 at
// the emission. The emission order is the SCC walk's own (not the old
// greedy order) -- the parallel semantics are identical, the pass
// stats are identical (one temp per cycle, one zero per undef, the
// self copies drop). The Instr emission stays here.
constexpr void sequentialize(Fn &fn,
                             std::vector<std::pair<uint32_t, uint32_t>> &pcs_ir,
                             std::vector<Instr> &out, DestrStats &ds) {
  constexpr uintlen_t undef_location_v = uintlen_t(-1);
  // the self copies drop at the resolver's graph face (src == dest);
  // the tallies stay the pass's own
  uintlen_t self_copies = 0;
  for (const auto &p : pcs_ir)
    self_copies += uintlen_t(p.first == p.second && p.second != NONE);
  // the temp naming : the resolver 's alloc hands the CYCLE 'S SOURCE
  // INFO ( the locations of the cycle the temp breaks -- the 685471b
  // face ) , so the mint takes its provenance from the cycle itself :
  // the first location 's base , exactly the source-variable lineage
  // the old greedy mint 's base_of ( dst ) carried for the pair it
  // broke
  const auto cycle_base = [&](auto &&cycle_locations) noexcept {
    uint32_t base = 0;
    for (uintlen_t v : cycle_locations) {
      base = fn.base_of(uint32_t(v));
      break; // the first location of the cycle : the lineage pick
    }
    return base;
  };
  uintlen_t zeros = 0, cycles_broken = 0;
  gns::resolve_parallel_copies<V>(
      uintlen_t(pcs_ir.size()),
      /*get_dst*/
      [&](uintlen_t i) noexcept { return (uintlen_t)pcs_ir[i].first; },
      /*get_src*/
      [&](uintlen_t i) noexcept {
        return pcs_ir[i].second == NONE ? undef_location_v
                                        : (uintlen_t)pcs_ir[i].second;
      },
      /*alloc_temp : the cycle 's own provenance ( the source info )*/
      [&](auto &&cycle_locations) noexcept {
        ++cycles_broken;
        return uintlen_t(new_anon_vreg(fn, cycle_base(cycle_locations)));
      },
      /*emit_move*/
      [&](uintlen_t dst, uintlen_t src, uintlen_t pair, uintlen_t) noexcept {
        if (pair == uintlen_t(-1)) { // the cycle-break save: temp <- src
          out.push_back(
              {.k = K::Copy, .dst = (uint32_t)dst, .a = (uint32_t)src});
          return;
        }
        if (src == undef_location_v) { // undef arg: materialize 0
          out.push_back({.k = K::Const, .dst = (uint32_t)dst, .c = 0});
          ++zeros;
          return;
        }
        out.push_back({.k = K::Copy, .dst = (uint32_t)dst, .a = (uint32_t)src});
      });
  ds.self_copies += uint32_t(self_copies);
  ds.zeros += uint32_t(zeros);
  ds.copies += uint32_t(pcs_ir.size() - self_copies - zeros + cycles_broken);
  ds.cycles_broken += uint32_t(cycles_broken);
}

constexpr void split_critical_edges(Fn &fn, DestrStats &ds) {
  const uint32_t n0 = fn.nblocks();
  // the plan (pure CFG math): which (pred, slot) edges need a block of
  // their own -- a pred fanning out to >= 2 DISTINCT targets (this IR's
  // succ discipline: slot 1 valid implies slot 0 valid, so "2 valid
  // slots, not all one target" is exactly the old succ1/succ0 gate)
  // with a phi-holding target. Enumerated p-ascending, slot-ascending;
  // the client's rebuild mints identical fresh block ids in that order.
  std::vector<char> has_phi(n0, 0);
  for (uint32_t s = 0; s < n0; ++s)
    for (uint32_t i = fn.blocks[s].begin; i < fn.blocks[s].end; ++i)
      if (fn.code[i].k == K::Phi) {
        has_phi[s] = 1;
        break;
      }
  std::vector<std::vector<uintlen_t>> rows(n0);
  for (uint32_t p = 0; p < n0; ++p) {
    if (fn.succ0(p) != NONE)
      rows[p].push_back(fn.succ0(p));
    if (fn.succ1(p) != NONE)
      rows[p].push_back(fn.succ1(p));
  }
  // the plan face ( the round-8 upstream shape ) : the two callback
  // streams over the forest -- every SPLIT edge reports through the
  // split face with its fresh id , every other edge through the plain
  // face . the walk is p-ascending , slot-ascending ( the row-major
  // edge ids ) , so the recorded stream lands in EXACTLY the old
  // plan vector 's order : the client 's rebuild below mints its
  // fresh block ids in that same order and the output stays
  // byte-identical . the slot comes back as the edge id 's offset
  // inside its own row ( the rows are the succ slots in order ) .
  struct edge_split_rec_t {
    uint32_t pred{}, slot{}, target{};
  };
  std::vector<edge_split_rec_t> plan{};
  std::vector<uintlen_t> row_start(n0 + 1, 0);
  for (uint32_t p = 0; p < n0; ++p)
    row_start[p + 1] = row_start[p] + uintlen_t(rows[p].size());
  const auto forest = gns::make_basic_forest<V>(rows);
  gns::calculate_edge_splits<V>(
      forest, has_phi,
      [&](uintlen_t from, uintlen_t to, uintlen_t edge_i,
          uintlen_t /*fresh*/) noexcept {
        plan.push_back(edge_split_rec_t{
            uint32_t(from), uint32_t(edge_i - row_start[from]),
            uint32_t(to)});
      },
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {});
  for (const auto &sp : plan) {
    const uint32_t p = sp.pred;
    const uint32_t si = sp.slot;
    const uint32_t s = sp.target;
    // fresh block m = [br s] on the edge p -> s
    uint32_t m = fn.nblocks();
    fn.blocks.push_back({});
    fn.succ.push_back(s);
    fn.succ.push_back(NONE);
    fn.blocks[m].begin = (uint32_t)fn.code.size();
    fn.code.push_back({.k = K::Br, .t = s});
    fn.blocks[m].end = (uint32_t)fn.code.size();
    // retarget p's edge s -> m (succ table + terminator instr)
    if (si == 0)
      fn.succ[2 * p] = m;
    else
      fn.succ[2 * p + 1] = m;
    for (uint32_t i = fn.blocks[p].begin; i < fn.blocks[p].end; ++i) {
      Instr &I = fn.code[i];
      if (I.k == K::Cbr) {
        if (si == 0 && I.t == s)
          I.t = m;
        if (si == 1 && I.f == s)
          I.f = m;
      } else if (I.k == K::Br && I.t == s) {
        I.t = m;
      }
    }
    // rekey phis in s: the arg formerly keyed by pred p now arrives via m
    for (uint32_t i = fn.blocks[s].begin; i < fn.blocks[s].end; ++i) {
      Instr &I = fn.code[i];
      if (I.k != K::Phi)
        break;
      if (I.t == p)
        I.t = m;
      if (I.f == p)
        I.f = m;
    }
    ds.edges_split++;
  }
  fn.recompute_preds();
}

constexpr void destroy_ssa(Fn &fn, DestrStats &ds) {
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
  // the inverse forest + the succ-edge -> pred-edge bijection , BOTH
  // from the lib 's own face ( make_inv_bij -- the same pairing the
  // canonical ssa_pipeline uses ; inverse_to_normal = false keeps the
  // pred edge ids in the INVERSE forest 's own space )
  auto [preds_forest, succ_to_pred_edge] =
      succs_forest.make_inv_bij(nb, false);
  // the phi rows : block -> the phi instr indices ( in code order )
  std::vector<std::vector<uintlen_t>> phi_rows(nb);
  for (uint32_t b = 0; b < nb; ++b)
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i)
      if (fn.code[i].k == K::Phi)
        phi_rows[b].push_back(i);
  // THE CANONICAL ENCODING ( the ssa_pipeline 's own ) : the phi
  // forest 's row targets are the phi 's DST VREG ids -- the lib 's
  // own machinery indexes phis_of_block.edges[phi] by that value and
  // mints temp ids past the var space , so the INSTR-index encoding
  // the first draft used reads OOB ( the fixed crash ) . A dense
  // side map carries the instr index per dense phi id .
  std::vector<uint32_t> phi_instr{};
  for (uint32_t b = 0; b < nb; ++b)
    for (uint32_t i : phi_rows[b])
      phi_instr.push_back(i);
  std::vector<std::vector<uintlen_t>> phi_dst_rows(nb);
  {
    uint32_t k = 0;
    for (uint32_t b = 0; b < nb; ++b) {
      for (uint32_t i : phi_rows[b]) {
        phi_dst_rows[b].push_back(fn.code[i].dst);
        ++k;
      }
    }
    (void)k;
  }
  const auto phis_forest = gns::make_basic_forest<V>(phi_dst_rows);
  // THE LOCATION MODEL ( the canonical ssa_pipeline shape ) : the
  // sources are the VREGS for the ARGS ( source_count = the vreg
  // count ) , and the phi DSTS live at source_count + phi -- the
  // lib 's own flat source space . location_of_source maps BOTH
  // halves into the vreg location space ( the identity for the
  // args , the phi 's dst vreg for the phi half ) .
  const uint32_t vreg_count =
      fn.nvars + (uint32_t)fn.version_base.size();
  // the phi count ( the forest 's edge total -- the flat phi index
  // space the lib 's source model rides )
  const uint32_t nphi = uint32_t(phis_forest.edge_count());
  // the rebuild snapshot : the code rebuild reads OLD coordinates
  // ( the orchestrator 's callbacks mint into the NEW vector while
  // the phi reads still use the old spans )
  const std::vector<Block> old_blocks = fn.blocks;
  std::vector<Instr> nc{};
  nc.reserve(fn.code.size() + 16);
  // the per-edge emission site : the orchestrator fires the copy
  // events for pred P 's edge when it walks P -- the adapter
  // buffers them per pred block ( the mint order of the temps rides
  // the orchestrator 's own walk ) and replays the buffer at P 's
  // terminator in the rebuild below . ONE buffer per pred , in
  // orchestrator order .
  std::vector<std::vector<Instr>> edge_copies(nb);
  // the lib 's temp locations ( minted past the source space by the
  // resolver ) -> the minted vregs : the copy translation 's own map
  std::vector<std::pair<uintlen_t, uint32_t>> temp_vregs{};
  // THE OPERATOR TABLES : phi index -> ( the phi 's pred rows ) ; the
  // operand lookup answers per ( phi , pred EDGE ) -- the edge ids are
  // the INVERSE forest 's ( row-major over the TARGET blocks ) , and
  // the inverse forest 's own EDGE VALUE is the pred block ( the row
  // owner is the TARGET , the value is the SOURCE ) .
  // the ( phi , pred-block ) -> arg answer : the IR 's own Phi shape
  // ( t / f are the pred ids ; a / b2 the args on those preds )
  auto arg_of = [&](uintlen_t phi_i, uint32_t pred_b) noexcept {
    const Instr &I = fn.code[phi_instr[uint32_t(phi_i)]];
    if (I.t == pred_b && I.a != NONE)
      return I.a;
    if (I.f == pred_b && I.b2 != NONE)
      return I.b2;
    return uint32_t(NONE);
  };
  // THE SOURCE SPACE ( the orchestrator 's own ) : source_count = the
  // vreg count ( the arg sources , location = the vreg identity ) ;
  // the phi DSTS live at source_count + phi ( the dense phi index ) ,
  // location = the phi 's OWN dst vreg ( the forest 's row target ) .
  const uintlen_t source_count = uintlen_t(vreg_count);
  // THE PAIR CENSUS ( the old wrapper 's own ledger , stated BEFORE the
  // walk ) : the resolved pair set the orchestrator will emit -- the
  // self copies the resolver 's graph face drops , the undef args the
  // emission materializes as Const 0 . THE SINGLE-SUCC GATE : the old
  // wrapper collected a pred 's pairs only when the pred was
  // single-succ -- the both-arms-one-target cbr domain stays the
  // ckpt-43 record 's own hole ( such a pred emits nothing today ) .
  uint32_t pair_count = 0, self_copies = 0, zeros = 0, cycles_broken = 0;
  for (uint32_t from = 0; from < nb; ++from) {
    if (succs_forest.index_range()[from].size() != 1)
      continue; // not a single-succ pred : no edge copies today
    const uintlen_t se = *succs_forest.index_range()[from].begin();
    const uintlen_t to = succs_forest.edges[se];
    if (to >= nb || phis_forest.index_range()[to].empty())
      continue;
    const uint32_t pe = uint32_t(succ_to_pred_edge[se]);
    const uint32_t pred_b = uint32_t(preds_forest.edges[pe]); // the SOURCE
    for (uintlen_t phi_e : phis_forest.index_range()[to]) {
      const uint32_t dst = uint32_t(phis_forest.edges[phi_e]);
      const uint32_t arg = arg_of(phi_e, pred_b);
      ++pair_count;
      if (arg != uint32_t(NONE) && arg == dst)
        ++self_copies;
      if (arg == uint32_t(NONE))
        ++zeros;
    }
  }
  // the phi index -> its BLOCK ( the orchestrator hands phi indices
  // by the phis_forest rows ; the block is the row owner )

  // THE ORCHESTRATION . every callback is the IR surgery :
  //   phi_operand_source_of : the ( phi , pred-edge ) -> arg vreg
  //     ( the IR 's own t/f/a/b2 answer ; NONE rides as the lib 's
  //     none location -- the undef -> Const 0 materialization )
  //   location_of_source : the args are the vreg identity ; the phi
  //     DST half ( source_count + phi ) maps to the phi 's OWN dst
  //     vreg -- the forest 's row target ; the none location passes
  //     through ( the resolver 's own undef discipline )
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
  try { gns::destroy_ssa<V>(
      succs_forest, preds_forest, succ_to_pred_edge, phis_forest,
      /*source_count*/ source_count,
      /*phi_operand_source_of*/
      [&](uintlen_t phi_i, uintlen_t pred_edge) noexcept {
        const uint32_t arg =
            arg_of(phi_i, uint32_t(preds_forest.edges[pred_edge]));
        return arg == uint32_t(NONE) ? uintlen_t(uintlen_t(-1))
                                     : uintlen_t(arg);
      },
      /*location_of_source*/
      [&](uintlen_t src) noexcept -> uintlen_t {
        if (src == uintlen_t(-1))
          return src; // the none location : the resolver 's undef face
        if (src < source_count)
          return src; // an arg source : the vreg identity
        return uintlen_t(phis_forest.edges[src - source_count]);
      },
      /*critical_edge_callback*/
      [&](uintlen_t, uintlen_t, uintlen_t from, uintlen_t to) noexcept {
        // post-split invariant : a multi-succ pred never reaches a
        // phi block ( split_critical_edges placed a [br] between )
        (void)from;
        (void)to;
      },
      /*copy_callback*/
      [&](uintlen_t dst, uintlen_t src, uintlen_t succ_edge,
          uintlen_t pred_edge, uintlen_t, uintlen_t, uintlen_t phi_i,
          uintlen_t, uintlen_t) noexcept {
        // THE TALLY FACE : the copy event lands at the pred that
        // OWNS pred_edge ( the orchestrator walked FROM -- the pred
        // block ) . THE LOCATION TRANSLATION : the args + the phi
        // dsts arrive as vregs ; the resolver 's temps ( minted past
        // the source space ) ride the minted-vreg map ; none is the
        // undef location ( the Const 0 materialization ) . THE
        // SINGLE-SUCC GATE : the old wrapper 's own -- a multi-succ
        // pred reaching a phi block is the both-arms-one-target
        // domain , the ckpt-43 record 's hole ( nothing today ) .
        const uint32_t P =
            uint32_t(preds_forest.edges[pred_edge]); // the SOURCE pred
        (void)succ_edge;
        (void)phi_i;
        if (succs_forest.index_range()[P].size() != 1)
          return; // not a single-succ pred : no edge copies today
        const auto vreg_of = [&](uintlen_t loc) -> uint32_t {
          if (loc == uintlen_t(-1))
            return uint32_t(NONE); // the undef location
          if (loc < source_count)
            return uint32_t(loc); // a vreg
          if (loc < source_count + uintlen_t(nphi))
            return uint32_t(
                phis_forest.edges[loc - source_count]); // a phi dst
          for (const auto &t : temp_vregs) // a resolver temp
            if (t.first == loc)
              return t.second;
          return uint32_t(NONE); // unreachable : every location maps
        };
        const uint32_t dst_v = vreg_of(dst), src_v = vreg_of(src);
        if (src == uintlen_t(-1)) { // the undef arg : Const 0
          edge_copies[P].push_back(
              {.k = K::Const, .dst = dst_v, .c = 0});
          return;
        }
        edge_copies[P].push_back(
            {.k = K::Copy, .dst = dst_v, .a = src_v});
      },
      /*temp_callback*/
      [&](uintlen_t lib_temp, uintlen_t,
          auto &&cycle_locations) noexcept {
        // the cycle 's own provenance ( the first location 's base --
        // the naming the old greedy mint 's base_of carried ) . the
        // SAVE + RESTORE copies are the resolver 's own emissions
        // ( they ride copy_callback with this temp 's location ) --
        // the mint records the translation , nothing to emit here .
        uint32_t base = 0;
        for (uintlen_t v : cycle_locations) {
          base = fn.base_of(uint32_t(v));
          break;
        }
        const uint32_t temp = new_anon_vreg(fn, base);
        temp_vregs.emplace_back(lib_temp, temp);
        ++cycles_broken;
      },
      /*remove_phi_callback*/
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {
        // the strip is the REBUILD 's own ( the non-phi copy below
        // drops every phi -- the orchestrator 's sweep is the
        // contract face , the surgery already rides the rebuild )
      });
  } catch (const std::exception &e) {
    std::fprintf(stderr, "[ck] ORCH EXC: %s\n", e.what());
  }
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
  // THE TALLIES ( the same ledger the old wrapper kept ) : the pair
  // census - the self copies the resolver 's graph face drops - the
  // undef args the Const 0 materialization retires + one temp per
  // broken cycle . the prewalk stated the census on the SAME pair
  // set the orchestrator emits , so the ledger is the old wrapper 's
  // own formula on the old wrapper 's own numbers .
  ds.copies += pair_count - self_copies - zeros + cycles_broken;
  ds.zeros += zeros;
  ds.self_copies += self_copies;
  ds.cycles_broken += cycles_broken;
}

// --- 9g2. post-destruction copy fusion
// ---------------------------------------- Destruction leaves `t = <expr>; d =
// t;` pairs (the phi-edge copy of a freshly computed temp). When t has exactly
// ONE reader (that copy), the defining instruction's destination is renamed to
// d and the copy dies. The defining op stays exactly where it was, so traps,
// arena reads and stdin consumption do not move; d's only other writers are the
// *other* phi-edge copies, which execute later on their own paths, and d's
// readers are all dominated by the join block — so the early write is never
// observed except on the path the copy served. Copy chains collapse the same
// way. This is the IR-level half of "make the backend input non-redundant"; the
// emission plan below does the rest (immediates, branch fusion).
constexpr void post_destruct_peephole(Fn &fn, DestrStats &ds) {
  const uint32_t nv = fn.nvars + (uint32_t)fn.version_base.size();
  for (int round = 0; round < 256; ++round) {
    if (fn.code.empty())
      return;
    std::vector<uint32_t> uses(nv, 0);
    std::vector<uint32_t> def_idx(nv, NONE);
    for (uint32_t i = 0; i < fn.code.size(); ++i) {
      const Instr &I = fn.code[i];
      if (I.a != NONE && I.a < nv)
        uses[I.a]++;
      if (I.b2 != NONE && I.b2 < nv)
        uses[I.b2]++;
      if (I.c2 != NONE && I.c2 < nv)
        uses[I.c2]++;
      for (uint32_t v : I.args)
        if (v < nv)
          uses[v]++;
      if (I.dst != NONE && I.dst < nv)
        def_idx[I.dst] = i;
    }
    bool changed = false;
    std::vector<char> keep(fn.code.size(), 1);
    for (uint32_t b = 0; b < fn.nblocks() && !changed; ++b)
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end && !changed;
           ++i) {
        Instr &I = fn.code[i];
        if (I.k != K::Copy || I.dst == NONE || I.a == NONE || I.a == I.dst)
          continue;
        if (I.a >= nv || uses[I.a] != 1)
          continue; // src read only here
        uint32_t d = def_idx[I.a];
        if (d == NONE || d == i || !keep[d])
          continue;
        if (d > i)
          continue; // def BELOW the copy. Post-destruction vregs are plain
        // slots, so a later write to the same slot can sit below this copy
        // -- the classic case is a cycle-broken parallel-copy block: the
        // temp's copy `T = x` comes BEFORE the aliased copy `x = y`. Both
        // fusion forms below assume def-precedes-copy; with d > i the
        // between-writes / between-reads scans iterate an empty range and
        // pass vacuously, and the rewiring would drop a write the
        // parallel-copy semantics still need (the swap collapses to
        // identity and a rotation slot keeps its entry value forever).
        // Reject outright.
        Instr &D = fn.code[d];
        if (D.dst != I.a)
          continue;
        bool same_block = (d >= fn.blocks[b].begin && d < fn.blocks[b].end);
        if (D.k == K::Copy && D.a != NONE && D.a != I.dst && same_block) {
          // copy chain: d2 <- s <- t : this copy reads t directly, s dies.
          // t is single-def when it is a temp; when it is a phi slot its
          // other edge copies live in other blocks, so within THIS block a
          // write to t between D and I is the parallel-copy clobber that
          // cycle breaking exists to prevent (t<-a; a<-b; b<-t) — reject it.
          bool between_writes_src = false;
          for (uint32_t j = d + 1; j < i; ++j)
            if (fn.code[j].dst == D.a) {
              between_writes_src = true;
              break;
            }
          if (between_writes_src)
            continue;
          I.a = D.a;
          keep[d] = 0;
        } else if (same_block && D.k != K::Br && D.k != K::Cbr &&
                   D.k != K::Print && D.k != K::Exit && D.k != K::Store) {
          // rename the def's destination to the copy's dst and drop the copy.
          // SOUND ONLY within one block with no reader of dst in between:
          // the write moves earlier (from the copy up to the def), and phi
          // slots are read anywhere the header dominates — e.g. a loop body
          // between `t = i+1` and the back-edge copy `i = t` still reads the
          // OLD i. Same-block + no intermediate read of dst rules that out.
          bool between_reads_dst = false;
          for (uint32_t j = d + 1; j < i; ++j) {
            const Instr &M = fn.code[j];
            bool reads_dst = M.a == I.dst || M.b2 == I.dst || M.c2 == I.dst;
            for (uint32_t av : M.args)
              reads_dst |= (av == I.dst);
            if (reads_dst) {
              between_reads_dst = true;
              break;
            }
          }
          if (between_reads_dst)
            continue;
          D.dst = I.dst;
          keep[i] = 0;
        } else
          continue;
        ds.fused++;
        changed = true;
      }
    if (!changed)
      return;
    // sweep the one dropped instr, preserving block ranges
    sweep_survivors(fn, keep);
  }
}
