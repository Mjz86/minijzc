#pragma once
// === loop_shape.hpp ========================================
// shared natural-loop recognition: the scan tables (const/def maps),
// the innermost-first header order, and the canonical loop shape that
// unroll / lcf / unswitch all require:
//   pre ----> h: [phis] instrs... cbr(cond) --body--> ... --> latch
//   h --exit--> X          (the header Cbr's exit arm leaves the loop)
// Extracted from the (previously triplicated) inline scans of unroll
// and lcf; the new passes (unswitch, lsimp) build on it too.
// ---- ALGORITHM / DATA STRUCTURES --------------------------------------
// loop_scan: one pass over the fn -- defi/defb per vreg; kc/kv when
// the def is a Const (marked from the LAST def: no ndefs table);
// headers = A.inner[h]==h, sorted nest-descending so the innermost
// loops come first. in_loop_flags: inL over all blocks from
// A.loops.range()[h] plus the header. header_phis: h's phis keyed
// to (pre, latch) as HPhi {dst, pre_arg, latch_arg}; ok iff EVERY
// phi carries both keys (h has exactly the two preds). loop_shape_
// of: unique outside pred (pre), unique latch, a Cbr terminator
// with one arm staying (body) and one leaving (X) -> LoopShape
// {pre, latch, X, body, ok}.
// ---- THEORY: why one shared canonical shape ---------------------------
// The shape -- one entry, one back edge, one header exit arm -- is
// the contract every restructuring pass needs: it keys the phis by
// (pre, latch), names the zero-iteration edge (h -> X), and gives
// the versioning paths their entry-rekey target. It replaced the
// triplicated inline scans of unroll and lcf. It is deliberately
// minimal: the only-exit-edge property (no breaks) is NOT required
// here -- callers that need it (unroll, lcf) check it themselves;
// unswitch allows internal exit edges. lcf keeps its own scans on
// purpose: LoopScan marks constants from the LAST def (lcf requires
// a single def), and loop_shape_of demands exactly ONE internal
// pred while lcf tolerates several back-edges (the last is the
// latch) -- see the NOTE in lcf_impl.hpp; unroll_impl keeps a
// local twin.
// ---- WHAT IT ENABLES (the consumers) ----------------------------------
// unswitch.hpp and rotate.hpp call loop_scan / in_loop_flags /
// loop_shape_of / header_phis directly; unswitch_shape.hpp and
// unswitch_bif.hpp build on them; lcf_impl.hpp and unroll_impl.hpp
// include it for HPhi; lcf_sim/lcf_rt/lsimp take the vocabulary.

#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "../analysis/an.hpp"
#include "../opt_generic.hpp"

// ---- the lcf/unroll shared gates (the ckpt-31 dedup wave) ---------------
// These three were verbatim twins in lcf_impl and unroll_impl (the unroll
// decomposition of ckpt 25 kept them local to stay byte-identical; the
// dedup wave moved them to the family vocabulary with the same guarantee).

// headers = blocks that are their own innermost loop, sorted
// nest-descending (innermost first). The pair-swap order is behavior:
// the passes visit headers in exactly this order.
constexpr std::vector<uint32_t> innermost_headers_by_nest(const An &A) {
  std::vector<uint32_t> headers{};
  for (uint32_t h = 0; h < A.n; ++h)
    if (A.inner[h] == h)
      headers.push_back(h);
  for (size_t i = 0; i + 1 < headers.size(); ++i)
    for (size_t j = i + 1; j < headers.size(); ++j)
      if (A.nest[headers[j]] > A.nest[headers[i]])
        std::swap(headers[i], headers[j]);
  return headers;
}

// the single-exit gate: the loop's ONLY exit edge must depart the
// header itself (an inner both-arms-out cbr or a break makes the loop
// untouchable for both lcf and unroll). Returns the unique exit
// target, or NONE when the loop does not qualify.
constexpr uint32_t loop_single_exit_target(const Fn &fn, uint32_t nb,
                                           const std::vector<char> &inL,
                                           uint32_t h) {
  std::vector<std::vector<uintlen_t>> rows(nb);
  for (uint32_t b = 0; b < nb; ++b) {
    if (fn.succ0(b) != NONE)
      rows[b].push_back(fn.succ0(b));
    if (fn.succ1(b) != NONE)
      rows[b].push_back(fn.succ1(b));
  }
  const auto g = gns::make_basic_forest<V>(rows);
  uint32_t X = NONE;
  bool bad = false;
  const bool ran = opt_ns::for_each_exit_edge(
      g, inL, opt_ns::none_v, opt_ns::none_v, opt_ns::none_v,
      [&](uintlen_t from, uintlen_t, uintlen_t to) noexcept {
        if (from != h)
          bad = true; // an inner exit edge (a break)
        else if (X == NONE)
          X = uint32_t(to);
        else if (X != uint32_t(to))
          bad = true; // two different exits
      });
  if (!ran || bad)
    return NONE; // an inner both-arms-out cbr / divergent exits
  return X;      // NONE when the loop never exits
}

// K == 0 (the test provably false on entry): the header terminator
// becomes `br X` in place; the unreachable body dies in the next
// unreach/phi-degen round and the phis degenerate to their pre args.
constexpr void loop_zero_trip_exit(Fn &fn, uint32_t h, uint32_t X) {
  Instr &T = fn.code[fn.blocks[h].end - 1];
  T.k = K::Br;
  T.t = X;
  T.f = NONE;
  T.a = NONE;
  fn.succ[2 * h] = X;
  fn.succ[2 * h + 1] = NONE;
  fn.recompute_preds();
}

// ---- the scan tables (one pass over the fn) -------------------------
struct LoopScan {
  uint32_t nb{}, nv{};
  std::vector<char> kc{};               // vreg's def is a Const
  std::vector<val_t> kv{};              // ... and its value
  std::vector<uint32_t> defi{}, defb{}; // defining instr / block
  std::vector<uint32_t> headers{};      // loop headers, innermost first
};

constexpr LoopScan loop_scan(const Fn &fn, const An &A) {
  // THE S70 FLIP : the census tables are the LIB 's now (
  // opt_ns::census_ns::calculate_census_tables ) -- the client
  // supplies the site stream ( block spans + the def/const/value
  // readers , the SAME table shapes the liveness + interference
  // kernels already speak ) and the kernel states def-site /
  // def-block / const-mask / const-value ONCE . the innermost-first
  // header order is the kernel 's own too (
  // calculate_innermost_first_headers -- the pair-swap ported
  // verbatim ) . the K::Const predicate is the vocabulary , stated
  // as the reader row ( the IR stays policy ) .
  LoopScan S{};
  S.nb = fn.nblocks();
  S.nv = fn.nvars + (uint32_t)fn.version_base.size();
  const uint32_t ni = (uint32_t)fn.code.size();
  std::vector<std::pair<uintlen_t, uintlen_t>> block_sites(S.nb);
  std::vector<uintlen_t> def_of_site(ni, opt_ns::none_v);
  std::vector<char> const_of_site(ni, 0);
  std::vector<uintlen_t> value_of_site(ni, 0);
  for (uint32_t b = 0; b < S.nb; ++b)
    block_sites[b] = {(uintlen_t)fn.blocks[b].begin,
                      (uintlen_t)fn.blocks[b].end};
  for (uint32_t i = 0; i < ni; ++i) {
    const Instr &I = fn.code[i];
    if (I.dst == NONE || I.dst >= S.nv)
      continue;
    def_of_site[i] = (uintlen_t)I.dst;
    if (I.k == K::Const) {
      const_of_site[i] = 1;
      value_of_site[i] = (uintlen_t)I.c;
    }
  }
  const auto C = opt_ns::census_ns::calculate_census_tables<V>(
      block_sites, def_of_site, const_of_site, value_of_site, S.nv);
  // the TYPE BRIDGE : the census speaks uintlen_t ( the lib 's own
  // index vocabulary ) ; the LoopScan tables are the IR 's uint32 /
  // val_t -- the narrowing copy is the pass 's own ( the same
  // conversion the hand roll did implicitly at every assignment ) .
  S.kc = C.const_mask;
  S.kv.resize(C.const_value.size());
  for (uint32_t v = 0; v < S.nv; ++v)
    S.kv[v] = (val_t)C.const_value[v];
  S.defi.resize(C.def_site.size());
  S.defb.resize(C.def_block.size());
  for (uint32_t v = 0; v < S.nv; ++v) {
    S.defi[v] = (uint32_t)C.def_site[v];
    S.defb[v] = (uint32_t)C.def_block[v];
  }
  const std::vector<uintlen_t> hdrs =
      opt_ns::census_ns::calculate_innermost_first_headers<V>(A.inner, A.nest);
  S.headers.resize(hdrs.size());
  for (uintlen_t i = 0; i < hdrs.size(); ++i)
    S.headers[i] = (uint32_t)hdrs[i];
  return S;
}

// inL flags for one natural loop (header + body), sized for all blocks
constexpr void in_loop_flags(const Fn &fn, const An &A, uint32_t h,
                             std::vector<char> &inL) {
  inL.assign(fn.nblocks(), 0);
  for (ulen x : A.loops.range()[h])
    inL[(uint32_t)x] = 1;
  inL[h] = 1;
}

// one header phi, keyed to (pre, latch)
struct HPhi {
  uint32_t dst, pre_arg, latch_arg;
};

// all of h's phis keyed to (pre, latch). ok = every phi carries BOTH
// keys (the block has exactly the two preds); callers bail otherwise.
constexpr bool header_phis(const Fn &fn, uint32_t h, uint32_t pre,
                           uint32_t latch, std::vector<HPhi> &out) {
  out.clear();
  uint32_t nphi = 0;
  for (uint32_t i = fn.blocks[h].begin; i < fn.blocks[h].end; ++i) {
    const Instr &I = fn.code[i];
    if (I.k != K::Phi)
      break;
    ++nphi;
    uint32_t pa = (I.t == pre) ? I.a : ((I.f == pre) ? I.b2 : NONE);
    uint32_t la = (I.t == latch) ? I.a : ((I.f == latch) ? I.b2 : NONE);
    if (pa == NONE || la == NONE)
      continue;
    out.push_back({I.dst, pa, la});
  }
  return nphi && out.size() == nphi;
}

// the canonical loop shape around header h (see the file header).
// ok = recognized: unique outside pred (the preheader), unique latch,
// Cbr header terminator with exactly one arm leaving the loop to X and
// one arm staying inside (the body). The pred/arms CLASSIFICATION is
// the generic kernel (opt_ns::shape_ns::calculate_loop_shape -- pure
// CFG math, any pred-row shape); what stays here is the IR half: that
// the terminator IS a conditional branch, and the non-empty-block
// paranoia. The only-exit-edge property (no breaks) is NOT required
// here — callers that need it (unroll, lcf) check it themselves;
// unswitch allows internal exit edges.
struct LoopShape {
  uint32_t pre{NONE}, latch{NONE}, X{NONE}, body{NONE};
  bool ok{};
};

constexpr LoopShape loop_shape_of(const Fn &fn, const An &A,
                                  const std::vector<char> &inL, uint32_t h) {
  (void)A;
  LoopShape sh{};
  if (fn.blocks[h].begin == fn.blocks[h].end)
    return sh; // paranoia: empty blocks carry no terminator
  const Instr hterm = fn.code[fn.blocks[h].end - 1];
  if (hterm.k != K::Cbr)
    return sh; // the arms classification needs exactly two of them
  const opt_ns::loop_shape_t k = opt_ns::calculate_loop_shape(
      fn.preds[h], inL, (uintlen_t)hterm.t, (uintlen_t)hterm.f);
  if (!k.ok)
    return sh;
  sh.pre = (uint32_t)k.pre;
  sh.latch = (uint32_t)k.latch;
  sh.body = (uint32_t)k.body;
  sh.X = (uint32_t)k.X;
  sh.ok = true;
  return sh;
}
