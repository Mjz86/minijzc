#pragma once
// === copyprop.hpp ========================================
// copy propagation.
//
// ALGORITHM: opt_copyprop makes two sweeps. (1) Recording: every
//   eligible K::Copy `d = s` (a != dst) becomes a pair; the graph-side
//   rename builder (gns::make_copy_rename) walks them in code order,
//   minting a fresh def slot per pair anchored to the source's top AT
//   CAPTURE TIME (the version-honest discipline; a re-defined source
//   answers per-capture, kills answer -1). (2) Applying: self-copies
//   (a == dst) and propagated copies (top[dst] set to a var other than
//   dst) are dropped; every other operand -- I.a, I.b2, I.c2 (a
//   Store's stored value), I.args (Call arguments) -- is rewritten
//   through the resolved top (a kill, -1, keeps the original name).
//   The sweep then rebuilds fn.code per block range.
// DATA STRUCTURES:
//   * the kernel's top map (nv wide, each entry the resolved root var
//     or the kill); the DSU root finder inside the kernel keeps the
//     walk O(alpha) with path compression, the cycle guard answers the
//     dest slot itself (the kill clamp).
//   * drop: per-instr bytes selecting the copies the sweep omits.
// THEORY: SSA gives each vreg exactly one def, and a copy's source
//   dominates the copy (it must run first), hence the source dominates
//   every replaced use -- always sound. The exception: CROSSED
//   phi-degenerate copies around a loop (`t473 = t496` + `t496 = t521`
//   + `t521 = t473`) -- the capture-time anchoring resolves the cycle
//   structurally (each dest answers its per-capture root, the walk's
//   cycle guard breaks the knot); crossed copies that previously
//   stayed unpropagated under the old face's closing-pair refusal now
//   answer their capture-time roots (fuzz seed 7406's hang class is
//   gone -- the kernel cannot loop).
// ENABLES: this is the pass that cleans up phi-to-copy degenerations
//   (unreach and dce both emit such copies) and lets CSE see canonical
//   names; the dropped copies leave fewer instrs for later sweeps.

#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "../../ir/sweep.hpp"
#include "../analysis/an.hpp"
#include "../opt_generic.hpp"

// --- 9a2. copy propagation
// ---------------------------------------------------- `d = s` (Copy): every
// use of d becomes s and the copy dies. SSA gives each vreg exactly one def,
// and the copy's source dominates the copy, hence the source dominates every
// replaced use — always sound. This is the pass that cleans up phi-to-copy
// degenerations and lets CSE see canonical names.
//
// The rename is the graph kernel's answer (gns::make_copy_rename): the
// version-honest capture-time anchoring over the ordered pairs, every var
// resolving to the root whose value it holds (or -1, the kill). The kernel's
// cycle guard answers the crossed phi-degenerate knot structurally, so the
// old closing-copy refusal (the self-loop hang, fuzz seed 7406) cannot
// happen — the walk is bounded and path-compressed inside the kernel.
constexpr bool opt_copyprop(Fn &fn, OptStats &os) {
  const uint32_t nv = fn.nvars + (uint32_t)fn.version_base.size();
  // the recording sweep: eligible copies as (dst, src) pairs in code
  // order (the whole IR knowledge the kernel needs)
  std::vector<std::pair<uintlen_t, uintlen_t>> pairs{};
  bool had = false;
  for (uint32_t b = 0; b < fn.nblocks(); ++b)
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
      const Instr &I = fn.code[i];
      if (I.k == K::Copy && I.dst != NONE && I.a != NONE && I.a != I.dst) {
        pairs.push_back({(uintlen_t)I.dst, (uintlen_t)I.a});
        had = true;
      }
    }
  if (!had)
    return false;
  // the rename tops: every var resolves to the root var whose value it
  // holds (or -1, the kill -- keep the original name)
  const std::vector<uintlen_t> top =
      gns::make_copy_rename(nv, pairs);
  auto resolve = [&](uint32_t v) -> uint32_t {
    if (v == NONE || v >= nv)
      return v;
    const uintlen_t t = top[v];
    return (uint32_t)(t == uintlen_t(-1) ? v : t);
  };
  bool changed = false;
  std::vector<char> keep(fn.code.size(), 1);
  for (uint32_t b = 0; b < fn.nblocks(); ++b)
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
      Instr &I = fn.code[i];
      if (I.k == K::Copy && I.dst != NONE &&
          (I.a == I.dst ||
           (I.dst < nv && top[I.dst] != uintlen_t(-1) &&
            top[I.dst] != I.dst))) { // self/propagated
        keep[i] = 0;
        if (I.a != I.dst)
          os.copyprops++;
        changed = true;
        continue;
      }
      if (I.a != NONE) {
        uint32_t r = resolve(I.a);
        changed |= (r != I.a);
        I.a = r;
      }
      if (I.b2 != NONE) {
        uint32_t r = resolve(I.b2);
        changed |= (r != I.b2);
        I.b2 = r;
      }
      if (I.c2 != NONE) { // Store: the stored value
        uint32_t r = resolve(I.c2);
        changed |= (r != I.c2);
        I.c2 = r;
      }
      for (uint32_t &av : I.args) { // Call arguments
        uint32_t r = resolve(av);
        changed |= (r != av);
        av = r;
      }
    }
  if (changed) // sweep dropped copies, preserving block ranges
    sweep_survivors(fn, keep);
  return changed;
}

// --- 9a4. canonicalization
// ----------------------------------------------------
