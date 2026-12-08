#pragma once
// === argpromo.hpp ========================================
// interprocedural argument promotion (array params -> scalar elements).

// ALGORITHM (opt_argpromo): (1) scan every K::Call into `sites`
//   ({f, i, g}). (2) decide, per callee g ascending under the growth
//   cap -- guards (tce_sel, slot_of, nparams, ARG_BODY_CAP, no
//   internal K::Call, no param redefinition, arity match), then
//   defiG (def-index map), the `fresh` greatest-fixpoint table of
//   provably-new allocations, and the first param p used ONLY by
//   Load(a == p, Const index) with sorted index set S (bounded by
//   ARG_ELEMS_CAP); other Load/Store must name fresh allocations;
//   `good` holds the sites whose argument resolves (resolve_len over
//   per-caller defmaps) to a constant-length Alloc with len > max(S).
//   (3) ONE clone: permutation mp drops p, adds k element params,
//   turns p's Loads into Copies of them (unresolved sites keep the
//   generic). (4) apply per caller in DESCENDING i order: 2k instrs
//   (Const + nt Load pairs) precede each reshaped, retargeted call.
// DATA STRUCTURES: the sites/PSite/RW vectors, defiG, the `fresh`
//   table, per-caller defmaps, and the ARG_BODY_CAP / ARG_ELEMS_CAP /
//   ARG_GROWTH_CAP budgets.
// THEORY: the materialized pre-call loads must equal what the callee
//   would have read: p is never stored through, every other Load/
//   Store in the callee names a provably fresh (non-aliasing)
//   allocation, and the callee makes no calls, so nothing can change
//   the array between call and read. len > max(S) makes each insert
//   provably in bounds (nt holds), and SSA dominance puts the Alloc
//   before the call -- values and trap order match. The caller
//   rewrite and the callee signature change are two halves of one
//   site-atomic edit: each call is reshaped and retargeted together,
//   so no mixed calling convention is ever observable.
// DOWNSTREAM: an array that stops escaping lifts in mem2reg; constant
//   element stores let constcall fold the promoted call; with every
//   site resolved the dead-fn sweep drops the uncalled generic.
#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "argpromo_impl.hpp"
#include "ipa_sites.hpp"

// --- 9e7. ARGUMENT PROMOTION ----------------------------------------------
// A function whose array parameter is only READ at constant indices can
// take those elements as scalars instead: the callee's Loads become plain
// uses of the new element parameters, and every call site materializes
// the element loads right before the call. An array that stops escaping
// the caller's frame then lifts (mem2reg), and with constant element
// stores the promoted call itself folds at compile time (constcall) --
// the fuzzer's aread bait exercises exactly that chain.
//
// Soundness envelope (v1 -- deliberately narrow, airtight):
// * the promoted parameter's ONLY uses are Load.a with a Const-defined
//   index: anything else (Store/Len/Phi-arg/reassignment/arithmetic)
//   disqualifies, because the pre-call loads must equal what the callee
//   would have read -- the array must provably never CHANGE inside the
//   callee between the call and each read;
// * every OTHER Load/Store in the callee names a provably FRESH
//   allocation (Alloc / Copy chain / Phi of fresh handles): fresh
//   bump-arena slots never alias the caller's array, so no aliasing
//   mutation is possible. This also covers accidental int-as-handle
//   collisions, which this dynamically-typed surface language allows
//   (x[3] on an int is legal syntax);
// * the callee contains NO calls: a foreign handle reaching a call
//   argument could be stored through by the callee-of-the-callee (the
//   conservative v1 cut; the fixpoint extension is a known follow-up);
// * at EVERY promoted call site the argument resolves to a
//   constant-length allocation with len > max index (so the materialized
//   loads are provably in bounds: marked nt, and the trap ORDER is
//   preserved -- the original could not have trapped on these reads
//   either, wherever inside the callee they sat);
// * SSA dominance makes the resolution sound: the argument vreg's Alloc
//   dominates the call, so the allocation has executed and is live.
// One parameter per function (the first promotable one); ONE clone serves
// every resolvable site (the others keep calling the generic; when all
// sites resolve, the generic becomes uncalled and the dead-fn sweep right
// after drops it).

// ---- the pass driver (the phase list) ------------------------------------
// The machinery (the budgets, ApRW, ApCtx, and the landmine ledger) lives
// in argpromo_impl.hpp; every phase runs in exactly the monolith's order:
//   the census -> per callee g ascending under the growth cap: the gates
//   (ap_callee_ok) -> the parameter decision (ap_decide: the fresh
//   table, the per-param index set + the fresh-use gates, the caller-side
//   site resolution, the clone + the rws fill) -> the apply phase (the
//   pending rewrites materialized at the callers, descending i).
constexpr bool opt_argpromo(std::vector<Fn> &fns,
                            std::vector<std::string_view> &names,
                            std::vector<OptStats> &ostats,
                            std::vector<uint32_t> &src_index) {
  const uint32_t n0 = (uint32_t)fns.size();
  if (n0 < 2 || names.size() < n0 || ostats.size() < n0 ||
      src_index.size() < n0)
    return false;
  // ---- the call sites: the shared census ----------------------------------
  ApCtx C{};
  C.sites = ipa_collect_call_sites(fns, n0);
  for (uint32_t g = 1; g < n0 && C.growth < ARG_GROWTH_CAP; ++g) {
    const Fn G = fns[g]; // BY VALUE: the clone push_backs below reallocate
    if (!ap_callee_ok(fns, C.sites, G, g))
      continue;
    ap_decide(fns, names, ostats, src_index, G, g, C);
  }
  if (C.rws.empty())
    return false;
  ap_apply_rewrites(fns, ostats, C.rws);
  return true;
}
