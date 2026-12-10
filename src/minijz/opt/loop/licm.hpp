#pragma once
// === licm.hpp ========================================
// loop-invariant code motion.
//
// THEORY (when hoisting one iteration's work to the preheader is
// sound):
//   Hoisting moves an instruction OUT of the loop; it then executes
//   ONCE, before the loop, even if the loop body would have run it
//   many times -- or ZERO times. That is observable unless the
//   instruction is PURE, so purity is requirement (1): no traps,
//   no memory, no stdin, no output. Hence Alloc (fresh handle per
//   execution), Load/Store (mutable memory), Len (can change when
//   an Alloc lands in between), Input (consumes the tape) and Call
//   (may print/trap/read) are never invariant; Div/Mod need the
//   CONTEXT-FREE safety (constant divisor outside {0,-1}) because
//   nt proofs are control-flow-sensitive -- see the inline note at
//   the Bin case.
//   (2) OPERANDS: each operand must be loop-invariant -- defined
//   outside the loop with its def DOMINATING the preheader (the
//   value is then available at the hoist point on every path), or
//   a Const (position-independent; if the Const is defined INSIDE
//   the loop it is duplicated into the preheader, since the
//   original would not dominate the hoist).
//   (3) PREHEADER: only loops with a unique outside pred qualify;
//   the hoist lands right before the preheader's terminator --
//   after its phis and after every operand def living in pre.
//   SCAN ORDER: the header FIRST (the while lowering computes the
//   loop condition in the header; an invariant header test is the
//   classic unswitch enabler), then the body in member-row order.
//   Rounds: up to 10 fixpoint rounds per loop, each recomputing
//   the def tables (a hoist removes a def from the loop, which can
//   make more operands invariant). The surgery is mid-vector (erase
//   at i, insert at pe, two range-fixup sweeps), unlike the
//   append-only emitters elsewhere in the tree.

#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "../analysis/an.hpp"
#include "../opt_generic.hpp"
#include "loop_shape.hpp" // the family helpers : innermost_headers_by_nest
#include <algorithm>      // the batch apply's ascending-order sort
                          // + in_loop_flags ( the dedup -- licm re-rolled
                          // both inline until this include )

// --- 9d. loop-invariant code motion
// ------------------------------------------- Uses the lib's natural loops +
// dominance intervals:
//   - loop bodies from calculate_natural_loops_with_header_...
//   - ordering by nesting depth from calculate_nesting_of_natural_loop_headers
//   - "def dominates preheader" via the dominance intervals
// Hoist pure non-trapping instrs whose operands are all defined outside the
// loop (and dominate the preheader) into the preheader. Only loops with a
// unique outside predecessor are eligible (preheader must dominate header).
constexpr bool opt_licm(Fn &fn, const An &A, OptStats &os) {
  if (A.n != fn.nblocks())
    return false;
  bool changed_any = false;
  // headers sorted innermost-first (nest count descending)
  const std::vector<uint32_t> headers = innermost_headers_by_nest(A);
  for (uint32_t h : headers) {
    auto row = A.loops.range()[h];
    if (row.empty())
      continue;
    std::vector<char> inL{};
    in_loop_flags(fn, A, h, inL); // the family helper ( loop_shape.hpp )
    // unique outside pred? (the generic rule)
    const auto [pre_k, outside_k] =
        opt_ns::find_unique_outside_pred(fn.preds[h], inL);
    const uint32_t pre = (uint32_t)pre_k;
    if (outside_k != 1 || pre == NONE)
      continue;
    // the round tables ( the build_fn 's state : the driver calls
    // build_fn before every plan , the tables are ITS output -- the
    // eligibility gate and the dup_const both read them between
    // rounds ) .
    struct LicmTables {
      std::vector<uintlen_t> defb{};
      std::vector<char> kc{};
      std::vector<val_t> kv{};
      uint32_t nv{};
    };
    LicmTables X_tables{};
    // the site stream + the eligibility mask : REBUILT by build_fn
    // every round ( the batch 's erase / insert shifts the code vector ,
    // so a site row captured before the batch would plan whatever
    // instruction now sits at a retired index -- the same per-round
    // rescan the old one-site driver carried ; the kernel reads these
    // through its const refs AFTER build_fn ran , so the mutation is
    // the refresh channel ) .
    std::vector<char> eligible{};
    std::vector<std::vector<uintlen_t>> sargs_rows{};
    std::vector<std::vector<uintlen_t>> sites_rows{};
    // the CSR faces ( the lib 's own row shape ) : REBUILT by build_fn
    // every round -- the kernel reads them through its const refs AFTER
    // build_fn ran ( the same refresh channel the rows ride )
    gns::basic_forest_t<V, std::vector<uintlen_t>> sites_f{};
    gns::basic_forest_t<V, std::vector<uintlen_t>> args_f{};
    // THE hoist_ns FLIP : the 10-round one-site-at-a-time loop is
    // the lib's hoist fixpoint driver ( opt_ns::
    // run_hoist_rounds -- the s68 batch 's kernel ) : build_fn
    // recomputes the def/const tables after every applied plan ( a
    // hoist removes a def from the loop , which can make more
    // operands invariant -- the old rescan discipline , stated once
    // in the kernel ) , the plan is the WHOLE invariant batch in
    // scan order ( header FIRST -- the unswitch enabler -- then the
    // member row ) with its const-dup list , apply_fn commits the
    // batch , and the 10 is the patience cap the pass budgeted .
    // changed_any is the driver 's own tally .
    const auto build_fn = [&]() {
      const uint32_t nv = fn.nvars + (uint32_t)fn.version_base.size();
      std::vector<uintlen_t> defb_k(nv, opt_ns::none_v);
      std::vector<char> kc(nv, 0);
      std::vector<val_t> kv_(nv, 0);
      for (uint32_t b = 0; b < fn.nblocks(); ++b)
        for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i)
          if (fn.code[i].dst != NONE) {
            defb_k[fn.code[i].dst] = (fn.code[i].dst < defb_k.size())
                                         ? (uintlen_t)b
                                         : opt_ns::none_v;
            if (fn.code[i].k == K::Const) {
              kc[fn.code[i].dst] = 1;
              kv_[fn.code[i].dst] = fn.code[i].c;
            }
          }
      X_tables.defb = std::move(defb_k);
      X_tables.kc = std::move(kc);
      X_tables.kv = std::move(kv_);
      X_tables.nv = fn.nvars + (uint32_t)fn.version_base.size();
      // ---- the eligibility mask (the POLICY half): pure instrs with a
      //      def, not control/print/phis, nt-independent div safety (a
      //      CONSTANT divisor outside {0, -1} is the one context-free
      //      safety -- nt proofs are control-flow-sensitive), no
      //      arena/stdin/call. The invariance predicate and the scan
      //      discipline are the kernel's ( opt_ns::
      //      calculate_hoist_plan -- the plan batch ) ; the round
      //      driver ( run_hoist_rounds ) recomputes the tables after
      //      every applied plan and stops at the quiet round or the
      //      10 cap .
      auto U = [](uint32_t v) {
        return v == NONE ? opt_ns::none_v : (uintlen_t)v;
      };
      const uint32_t n = (uint32_t)fn.code.size();
      eligible.assign(n, 0);
      sargs_rows.assign(n, std::vector<uintlen_t>{});
      sites_rows.assign(fn.nblocks(), std::vector<uintlen_t>{});
      for (uint32_t bb = 0; bb < fn.nblocks(); ++bb)
        for (uint32_t i = fn.blocks[bb].begin; i < fn.blocks[bb].end; ++i) {
          sites_rows[bb].push_back(i);
          const Instr &I = fn.code[i];
          if (I.dst == NONE)
            continue; // control/print: no
          if (I.k == K::Phi || I.k == K::Cbr || I.k == K::Br ||
              I.k == K::Print || I.k == K::Exit)
            continue;
          if (I.k == K::Bin && (I.b == B::Div || I.b == B::Mod)) {
            // nt proofs are CONTROL-FLOW-SENSITIVE: `z != 0 && 42 / z`
            // proves the division safe only under the guard. Hoisting
            // the div out of the guarded region breaks the proof's
            // premise and can manufacture a trap. The one context-free
            // safety is a CONSTANT divisor outside {0, -1}: no dividend
            // can trap then (INT64_MIN / -1 is the other trap source).
            const uint32_t dv = I.b2;
            const bool safe = dv != NONE && dv < X_tables.nv &&
                              X_tables.kc[dv] && X_tables.kv[dv] != 0 &&
                              X_tables.kv[dv] != (val_t)-1;
            if (!safe)
              continue;
          }
          if (I.k == K::Const)
            continue; // nothing to gain
          // arena/stdin ops are NOT loop-invariant: Alloc returns a fresh
          // handle per execution, Load/Store touch mutable memory, Len can
          // change when an Alloc lands in between, Input consumes the tape.
          if (I.k == K::Alloc || I.k == K::Load || I.k == K::Store ||
              I.k == K::Len || I.k == K::Input)
            continue;
          if (I.k == K::Call)
            continue; // callee may print/trap/read stdin: never invariant
          eligible[i] = 1;
          sargs_rows[i] = {U(I.a), U(I.b2)};
        }
      // the CSR pack ( once per round -- the count-prefix-fill )
      sites_f = gns::make_basic_forest<V>(sites_rows);
      args_f = gns::make_basic_forest<V>(sargs_rows);
      return std::pair{X_tables.defb, X_tables.kc};
    };
    // the apply : commit every planned site ( the plan is in scan
    // order ; the surgery is the old single-site commit , driven
    // from the batch )
    auto apply_fn = [&](const mjz::graph_ns::opt_ns::hoist_plan_t &P) noexcept {
      // the batch 's sites carry PRE-BATCH indices : every applied
      // site 's surgery ( erase at its index + nadd inserts at the
      // preheader , BOTH below every later site ) shifts the
      // remaining sites by ( nadd - 1 ) . ascending order makes the
      // shift cumulative + uniform ( independent single-site hoists
      // into the same preheader slot , their relative order kept by
      // the sort 's stability ) .
      std::vector<std::pair<uintlen_t, uintlen_t>> batch = P.sites;
      std::stable_sort(
          batch.begin(), batch.end(),
          [](const auto &l, const auto &r) { return l.second < r.second; });
      int64_t shift = 0;
      for (size_t pi = 0; pi < batch.size(); ++pi) {
        const uint32_t B = (uint32_t)batch[pi].first;
        const uint32_t i = (uint32_t)((int64_t)batch[pi].second + shift);
        (void)B; // the hoist site's block ( the preheader move is
                 // the same for every site )
        Instr &I = fn.code[i];
        // hoist: move to the preheader, right before its terminator.
        // The terminator is always the last instr, so this is guaranteed
        // to be after any phis AND after every operand def that lives in
        // the preheader itself.
        uint32_t pe_old = fn.blocks[pre].end - 1; // terminator, pre-erase
        Instr copy = I;
        // operands that are Consts defined INSIDE the loop (the while-
        // lowering materializes loop-test constants in the header) are
        // duplicated into the preheader: the value is the same, the
        // location is not (the original would not dominate the hoist)
        std::vector<Instr> extra{};
        auto dup_const = [&](uint32_t &v) {
          if (v == NONE || v >= X_tables.nv)
            return;
          const uintlen_t db = X_tables.defb[v];
          if (db == opt_ns::none_v || !inL[db])
            return;
          // the def is a Const INSIDE the loop : its defining instr
          // ( SSA : the one def ) is the Const to duplicate
          for (uint32_t r = 0; r < fn.code.size(); ++r)
            if (fn.code[r].dst == v && fn.code[r].k == K::Const) {
              Instr dc = fn.code[r];
              dc.dst = new_anon_vreg(fn, fn.base_of(v));
              v = dc.dst;
              extra.push_back(dc);
              return;
            }
        };
        dup_const(copy.a);
        dup_const(copy.b2);
        fn.code.erase(fn.code.begin() + (long)i); // remove from B
        // insertion index in the post-erase vector:
        uint32_t pe = (pe_old > i) ? pe_old - 1 : pe_old;
        fn.code.insert(fn.code.begin() + (long)pe, copy);
        for (size_t e = extra.size(); e-- > 0;)
          fn.code.insert(fn.code.begin() + (long)pe, extra[e]);
        const uint32_t nadd = (uint32_t)extra.size() + 1;
        // range fixup 1: everything after the erased index shifts down
        for (uint32_t x = 0; x < fn.nblocks(); ++x) {
          if (fn.blocks[x].begin > i)
            fn.blocks[x].begin--;
          if (fn.blocks[x].end > i)
            fn.blocks[x].end--;
        }
        // range fixup 2: the hoisted instr (+ duplicated consts) now
        // live inside `pre` (before its terminator); blocks after them
        // shift up
        for (uint32_t x = 0; x < fn.nblocks(); ++x) {
          if (x == pre) {
            fn.blocks[x].end += nadd;
            continue;
          }
          if (fn.blocks[x].begin >= pe + 1)
            fn.blocks[x].begin += nadd;
          if (fn.blocks[x].end >= pe + 1)
            fn.blocks[x].end += nadd;
        }
        os.hoisted++;
        // the batch 's index shift : the remaining sites ride the
        // erase ( -1 ) and the inserts ( +nadd ) of every applied
        // site below them
        shift += (int64_t)nadd - 1;
      }
    };
    // the driver : the tables rebuild + the plan + the apply , to
    // the quiet round or the 10 cap
    // the CSR canon ( the lib 's re-face ) : the block->sites and the
    // site->args rows arrive as the lib 's own forest shape ( the
    // per-round pack rides build_fn -- the refresh channel )
    const mjz::graph_ns::opt_ns::hoist_result_t HR =
        mjz::graph_ns::opt_ns::run_hoist_rounds<V>(
            row, h, pre, inL, build_fn, apply_fn, 10, A.ib, A.ie,
            sites_f, args_f, eligible);
    changed_any |= (HR.rounds != 0);
  }
  return changed_any;
}
