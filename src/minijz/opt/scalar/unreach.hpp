#pragma once
// === unreach.hpp ========================================
// unreachable-block removal + phi arg pruning.
//
// ALGORITHM: opt_remove_unreachable runs three steps. (1) Mark: a
//   worklist from block 0 floods reach[] through fn.succ0/succ1. (2)
//   Sweep: if some unreachable block is genuinely new (not already
//   isolated -- empty range, NONE succs -- which is old news), the
//   reachable code is compacted per block; unreachable blocks are
//   emptied, their succs set to NONE (isolate: no stale edges into
//   analyses), counted in os.blocks_gone only if they died this round.
//   (3) Prune: recompute_preds() always runs (succ may have changed
//   via Cbr folds with no dead blocks); each leading Phi is checked
//   pred by pred -- both live -> unchanged; one live -> K::Copy of
//   that edge's arg; none live -> K::Const 0 undef (DCE food).
// DATA STRUCTURES:
//   * reach + wl: the per-block mark bytes and the flood worklist.
//   * nc: the compacted instr vector, fn.blocks ranges updated.
//   * I.t/I.f + fn.preds: phi pred ids vs the live pred list -- the
//     pruning key, checked by is_live_pred.
// THEORY: unreachable code can never execute, so deleting and
//   isolating it preserves semantics; the sweep keeps per-block ranges
//   valid. Phi pruning is exact because phi args carry their pred ids
//   (t/f, set during SSA construction): with one pred left the phi
//   always takes that edge's argument (-> copy), and with none it is
//   undef -> K::Const 0 (cannot happen in a live block, but be safe).
// ENABLES: degenerated phis become plain copies for copyprop and
//   Const-0 undefs for dce; isolated blocks leave no stale edges for
//   the analyses and scans that run later.

#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "../analysis/an.hpp"
#include "../opt_generic.hpp"

// --- 9b. unreachable block removal + phi arg pruning -------------------------
// Phi instrs carry their pred block ids in t/f (set during SSA construction),
// so pruning is by pred identity — no guesswork. The flood is the String
// lib's BFS since the fix branch (search.hpp's levels; the compiler-side
// opt_ns::calculate_reachable_mask is the thin adapter over it); the
// isolation policy (what "dead" means for the sweep) stays here.
constexpr bool opt_remove_unreachable(Fn &fn, OptStats &os) {
  const uint32_t nb = fn.nblocks();
  std::vector<std::vector<uintlen_t>> rows(nb);
  for (uint32_t b = 0; b < nb; ++b) {
    if (fn.succ0(b) != NONE)
      rows[b].push_back(fn.succ0(b));
    if (fn.succ1(b) != NONE)
      rows[b].push_back(fn.succ1(b));
  }
  const std::vector<char> reach = opt_ns::calculate_reachable_mask(rows, 0);
  bool any = false;
  for (uint32_t b = 0; b < nb; ++b) {
    if (reach[b])
      continue;
    if (b != 0 && fn.blocks[b].begin == fn.blocks[b].end &&
        fn.succ0(b) == NONE && fn.succ1(b) == NONE)
      continue; // isolated by an earlier round: old news, not a change
    any = true; // genuinely new dead code (or a newly-folded edge)
    break;
  }
  if (any) {
    // compact code of reachable blocks; isolate unreachable ones
    std::vector<Instr> nc{};
    uint32_t gone = 0;
    for (uint32_t b = 0; b < nb; ++b) {
      uint32_t ob = fn.blocks[b].begin, oe = fn.blocks[b].end;
      fn.blocks[b].begin = (uint32_t)nc.size();
      if (reach[b]) {
        for (uint32_t i = ob; i < oe; ++i)
          nc.push_back(fn.code[i]);
      } else {
        if (oe > ob || fn.succ[2 * b] != NONE || fn.succ[2 * b + 1] != NONE)
          ++gone; // only count blocks that actually died THIS round
        fn.succ[2 * b] = NONE; // isolate: no stale edges into analyses
        fn.succ[2 * b + 1] = NONE;
      }
      fn.blocks[b].end = (uint32_t)nc.size();
    }
    fn.code = std::move(nc);
    os.blocks_gone += gone;
  }
  // succ may have changed (Cbr folds) even without dead blocks: always
  // refresh preds, then prune phi args by pred identity
  fn.recompute_preds();
  bool degenerated = false;
  for (uint32_t b = 0; b < nb; ++b) {
    if (fn.preds[b].empty())
      continue;
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
      Instr &I = fn.code[i];
      if (I.k != K::Phi)
        break;
      auto is_live_pred = [&](uint32_t p) {
        for (uint32_t q : fn.preds[b])
          if (q == p)
            return true;
        return false;
      };
      bool l0 = (I.a != NONE) && is_live_pred(I.t);
      bool l1 = (I.b2 != NONE) && is_live_pred(I.f);
      uint32_t keep = l0 ? I.a : (l1 ? I.b2 : NONE);
      if (l0 && l1)
        continue; // both preds live: phi unchanged
      if (I.k != K::Phi)
        continue;         // already degenerated on an earlier visit
      if (keep == NONE) { // no live pred (cannot happen in a live
        I.k = K::Const;
        I.c = 0; // block, but be safe) -> undef, DCE food
        os.folds++;
      } else { // one pred left: phi degenerates to copy
        I.k = K::Copy;
        I.a = keep;
        I.b2 = NONE;
        os.copies++;
      }
      os.phi_degens++;
      degenerated = true;
      I.t = I.f = NONE;
    }
  }
  return any || degenerated;
}

// --- 9b2. block splicing
// ------------------------------------------------------
