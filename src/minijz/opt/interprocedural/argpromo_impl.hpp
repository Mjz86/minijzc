#pragma once
// === argpromo_impl.hpp ========================================
// the ARGUMENT-PROMOTION SUPPORT layer, split out of argpromo.hpp (the
// code-quality continuation, round twelve -- the tce_merge round-eleven
// treatment): the shared vocabulary (the ARG_* budgets + the element
// names), ApRW (a pending call-site rewrite), ApCtx (the pass context
// the former 415-line monolith held in locals), and the ap_* phase
// functions. The slim driver -- the guards, the census, and the
// per-callee walk -- stays in argpromo.hpp next to the pass contract.
//
// ALGORITHM (the phase list; every order below is the original's):
//   resolve  ap_resolve_len: caller-side resolution of one argument
//           vreg to a constant-length allocation (the Copy chain
//           walked up to 64 hops; a Phi/Load/Call def is not provably
//           one allocation).
//   gates    ap_callee_ok: the static guards (tce_sel, slot_of,
//           nparams, ARG_BODY_CAP, nblocks), then the arity gate at
//           every site (ipa_count_sites_of), then no internal K::Call
//           (the v1 envelope), then no param redefinition (the vreg
//           permutation's assumption).
//   fresh    ap_fresh_table: defiG (the def-index map) + the
//           greatest fixpoint of provably-new allocations (Alloc /
//           Copy-of-fresh / Phi-of-fresh stay fresh; params are NOT
//           fresh -- they are whatever the caller passed).
//   param    ap_param_indices: one parameter's constant-index set S --
//           every use of p must be a Load(a == p, Const index); the
//           distinct indices land in first-appearance order, and S
//           must be nonempty under ARG_ELEMS_CAP.
//   uses     ap_fresh_uses_ok: every OTHER Load/Store in the callee
//           names a provably fresh allocation (fresh handles never
//           alias the caller's array, so no aliasing mutation).
//   sort     ap_sort_indices: S sorted ascending (the original's
//           insertion sort, verbatim); S.back() is max(S).
//   sites    ap_resolve_sites: the sites whose p-argument resolves
//           through the caller's def map to a constant-length Alloc
//           with len > max(S) (the monolith's `good`, its PSite{idx}
//           wrapper flattened to the site index itself).
//   clone    ap_build_clone: the growth gate, the vreg permutation mp
//           (param p dropped, k element params at nparams-1 ..
//           nparams-2+k, everything >= nparams shifted by k-1), the
//           whole-fn copy H, the version_base remap, the names
//           (params, elements, rest), the body rewrite (p's Loads
//           become Copies of the element params), remap_stk_arrays,
//           the fns/names/ostats/src_index push, the growth
//           accounting, and the rws fill.
//   apply    ap_apply_rewrites: the pending rewrites, sorted (caller
//           ascending, instr index DESCENDING -- insertions shift the
//           tail only), each materializing 2k fresh instrs before the
//           call (k Consts + k in-bounds nt Loads), then reshaping and
//           retargeting the call itself.
//
// THE LANDMINES (preserved exactly, per the house rule):
//   * `const Fn G = fns[g];` is BY VALUE in the driver: the clone
//     push_backs reallocate fns, so a reference into it would dangle
//     for the second clone of the same round. The decide phases read
//     the SNAPSHOT; the apply phase revalidates every site (the
//     belt+braces Call/arity/callee check) because earlier rewrites
//     may have shifted it -- a changed site is skipped, never
//     re-derived.
//   * new_anon_vreg's allocation ORDER is observable (the audit table
//     keys on vreg ids): per caller f ascending, per site i
//     descending, and within a site the k [Const; nt Load] pairs with
//     cv before lv, j ascending. ap_apply_rewrites preserves exactly
//     that sequence.
//   * the growth budget is accounted at clone-commit time (the
//     clone's code size + 2k per resolved site); a callee that does
//     not fit falls through to its NEXT parameter (a smaller S may
//     still fit), not to the next callee.
//   * ONE parameter per fn (the break after the clone): no
//     combinatorial cloning.
//   * the census is taken ONCE over the original window [0,n0) -- the
//     clones appended during the round are never rescanned.
//   * Phi's stale base-var tag is intentionally untouched by the
//     permutation (unread post-ssa_construct, the deadargs policy).
//   * the promoted Load's index constant was proved at decide time;
//     the rewrite's `(void)` cast documents the invariant.
//   * ostats[r.f].argpromos++ counts on the CALLER (the clone is tiny
//     and typically inlined away right after; its own stats would die
//     with it).
//   * ApCtx has no id fields: growth counts from 0 and the vectors
//     start empty, exactly the monolith's locals (the UsCtx lesson
//     about NONE-defaulted ids cannot fire here -- there are none).
#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "ipa_sites.hpp"

#include <algorithm>
#include <utility>
#include <vector>

// --- 9e7. ARGUMENT PROMOTION (the budgets) -----------------------------------
constexpr uint32_t ARG_BODY_CAP = 600;
constexpr uint32_t ARG_ELEMS_CAP = 6;
constexpr uint32_t ARG_GROWTH_CAP = 4000;
inline constexpr const char *const ARG_EL_NAMES[ARG_ELEMS_CAP] = {
    "e0", "e1", "e2", "e3", "e4", "e5"};

// ---- a pending call-site rewrite (decide phase -> apply phase) --------------
struct ApRW {
  uint32_t f, i, g, p, clone;
  std::vector<val_t> S;
};

// ---- the pass context -----------------------------------------------------
// The monolith's locals, promoted: the census over the original window, the
// pending rewrites, and the growth budget. No id fields exist (the
// NONE-default landmine class cannot fire).
struct ApCtx {
  std::vector<IpaSite> sites; // the call census (fns[0..n0) only)
  std::vector<ApRW> rws;      // the pending call-site rewrites
  uint32_t growth = 0;        // instrs committed under ARG_GROWTH_CAP
};

// ---- phase: caller-side resolution ----------------------------------------
// an argument vreg that is (a copy chain of) a constant-length Alloc --
// returns the element count
constexpr bool ap_resolve_len(const Fn &F, const std::vector<uint32_t> &defiF,
                              uint32_t h, val_t &len) {
  const uint32_t nvF = F.nvars + (uint32_t)F.version_base.size();
  uint32_t v = h;
  for (int hop = 0; hop < 64; ++hop) { // Copy chains are short; stay safe
    if (v == NONE || v >= nvF || defiF[v] == NONE)
      return false;
    const Instr &D = F.code[defiF[v]];
    if (D.k == K::Alloc) {
      val_t L{};
      if (D.a == NONE || !ipa_def_const(F, D.a, L) || L < 1)
        return false;
      len = L;
      return true;
    }
    if (D.k == K::Copy) {
      v = D.a;
      continue;
    }
    return false; // Phi / Load / Call / ...: not provably one allocation
  }
  return false;
}

// ---- phase: the callee gates -----------------------------------------------
constexpr bool ap_callee_ok(const std::vector<Fn> &fns,
                            const std::vector<IpaSite> &sites, const Fn &G,
                            uint32_t g) {
  if (G.tce_sel != 0 || !G.slot_of.empty() || G.nparams == 0 ||
      G.code.size() > ARG_BODY_CAP || G.nblocks() == 0)
    return false;
  // arity must match at every site (inconsistent programs: skip)
  const auto [n_sites, arity_bad] =
      ipa_count_sites_of(fns, sites, g, G.nparams);
  if (arity_bad || n_sites == 0)
    return false;
  // no calls inside the callee (v1 envelope)
  for (const Instr &I : G.code)
    if (I.k == K::Call)
      return false;
  // param redefinition paranoia (would break the vreg permutation)
  for (const Instr &I : G.code)
    if (I.dst != NONE && I.dst < G.nparams)
      return false;
  return true;
}

// ---- phase: the fresh-handle map ------------------------------------------
// provably-new allocations (greatest fixpoint, so Phi-of-fresh and
// Copy-of-fresh stay fresh; everything else is not)
constexpr void ap_fresh_table(const Fn &G, std::vector<char> &fresh) {
  const uint32_t nvG = G.nvars + (uint32_t)G.version_base.size();
  std::vector<uint32_t> defiG(nvG, NONE);
  for (uint32_t i = 0; i < G.code.size(); ++i)
    if (G.code[i].dst != NONE && G.code[i].dst < nvG)
      defiG[G.code[i].dst] = i;
  fresh.assign(nvG, 1);
  for (uint32_t q = 0; q < G.nparams && q < nvG; ++q)
    fresh[q] = 0; // params are whatever the caller passed
  for (bool again = true; again;) {
    again = false;
    for (uint32_t v = 0; v < nvG; ++v) {
      if (!fresh[v] || defiG[v] == NONE)
        continue;
      const Instr &D = G.code[defiG[v]];
      bool f = false;
      if (D.k == K::Alloc)
        f = true;
      else if (D.k == K::Copy)
        f = (D.a != NONE && D.a < nvG) && fresh[D.a];
      else if (D.k == K::Phi) // both incoming values fresh -> fresh
        f = (D.a != NONE && D.a < nvG) && fresh[D.a] &&
            (D.b2 != NONE && D.b2 < nvG) && fresh[D.b2];
      if (!f) {
        fresh[v] = 0;
        again = true;
      }
    }
  }
}

// ---- phase: one parameter's constant-index set ----------------------------
// S: the constant indices read on p (each use must be such a Load); the
// distinct indices in first-appearance order, nonempty, under cap
constexpr bool ap_param_indices(const Fn &G, uint32_t p,
                                std::vector<val_t> &S) {
  bool ok = true;
  for (const Instr &I : G.code) {
    bool touches_p = (I.a == p) || (I.b2 == p) || (I.c2 == p) || (I.dst == p);
    if (!touches_p) {
      for (uint32_t v : I.args)
        if (v == p)
          touches_p = true;
      if (!touches_p)
        continue;
    }
    if (I.k == K::Load && I.a == p && I.dst != NONE &&
        I.dst != p) { // the one allowed shape
      val_t idx{};
      if (ipa_def_const(G, I.b2, idx) && idx >= 0) {
        bool seen = false;
        for (val_t s : S)
          if (s == idx)
            seen = true;
        if (!seen)
          S.push_back(idx);
        continue;
      }
    }
    ok = false; // any other use of p disqualifies the parameter
    break;
  }
  return ok && !S.empty() && S.size() <= ARG_ELEMS_CAP;
}

// ---- phase: other Load/Store must name provably fresh allocations ----------
constexpr bool ap_fresh_uses_ok(const Fn &G, uint32_t p,
                                const std::vector<char> &fresh) {
  for (const Instr &I : G.code) {
    if ((I.k == K::Load || I.k == K::Store) && I.a != p) {
      if (I.a == NONE || I.a >= fresh.size() || !fresh[I.a])
        return false;
    }
  }
  return true;
}

// ---- phase: sort S ascending (the original's insertion sort) ---------------
constexpr void ap_sort_indices(std::vector<val_t> &S) {
  for (size_t x = 1; x < S.size(); ++x)
    for (size_t y = x; y > 0 && S[y - 1] > S[y]; --y) {
      val_t t = S[y - 1];
      S[y - 1] = S[y];
      S[y] = t;
    }
}

// ---- phase: caller-side, which sites resolve to a long-enough array --------
constexpr std::vector<uint32_t>
ap_resolve_sites(const std::vector<Fn> &fns, const std::vector<IpaSite> &sites,
                 const Fn &G, uint32_t g, uint32_t p, val_t maxs) {
  std::vector<uint32_t> good{};
  // per-caller def maps, computed once per distinct caller
  std::vector<std::pair<uint32_t, std::vector<uint32_t>>> defmaps{};
  for (size_t si = 0; si < sites.size(); ++si) {
    const IpaSite &s = sites[si];
    if (s.g != g)
      continue;
    const Fn &F = fns[s.f];
    const uint32_t nvF = F.nvars + (uint32_t)F.version_base.size();
    std::vector<uint32_t> *df = nullptr;
    for (auto &dm : defmaps)
      if (dm.first == s.f) {
        df = &dm.second;
        break;
      }
    if (!df) {
      defmaps.push_back({s.f, std::vector<uint32_t>(nvF, NONE)});
      df = &defmaps.back().second;
      const Fn &F2 = fns[s.f];
      for (uint32_t i = 0; i < F2.code.size(); ++i)
        if (F2.code[i].dst != NONE && F2.code[i].dst < nvF)
          (*df)[F2.code[i].dst] = i;
    }
    const Instr &C = F.code[s.i];
    if (C.args.size() != G.nparams || p >= C.args.size())
      continue; // belt+braces
    val_t len{};
    if (ap_resolve_len(F, *df, C.args[p], len) && len > maxs)
      good.push_back((uint32_t)si);
  }
  return good;
}

// ---- phase: build the clone ------------------------------------------------
constexpr bool
ap_build_clone(std::vector<Fn> &fns, std::vector<std::string_view> &names,
               std::vector<OptStats> &ostats, std::vector<uint32_t> &src_index,
               const Fn &G, uint32_t g, uint32_t p, const std::vector<val_t> &S,
               const std::vector<uint32_t> &good, ApCtx &C) {
  const uint32_t k = (uint32_t)S.size();
  if (C.growth + (uint32_t)G.code.size() + 2 * k * (uint32_t)good.size() >
      ARG_GROWTH_CAP)
    return false;
  // vreg permutation: param p is dropped (params above it shift down),
  // k element params take ids nparams-1 .. nparams-2+k, and every vreg
  // >= nparams shifts up by k-1. version_base/version_no entries keep
  // their INDICES (temps and nvars shift by the same k-1), only the
  // base VALUES are remapped.
  auto mp = [&](uint32_t x) -> uint32_t {
    if (x == NONE || x == p)
      return NONE; // p's uses are all rewritten away; NONE stays NONE
    if (x < G.nparams)
      return (x < p) ? x : x - 1;
    return x + k - 1;
  };
  Fn H = G; // whole-fn copy (code/blocks/succ/preds/versions/arrays)
  H.nvars = G.nvars - 1 + k;
  H.nparams = G.nparams - 1 + k;
  for (uint32_t &bv : H.version_base) // SSA base tags follow the space
    if (bv != NONE)
      bv = mp(bv);
  if (G.var_names.size() == G.nvars) { // names: params, elements, rest
    std::vector<std::string_view> nn{};
    nn.reserve(G.nvars - 1 + k);
    for (uint32_t q = 0; q < G.nparams; ++q)
      if (q != p)
        nn.push_back(G.var_names[q]);
    for (uint32_t j = 0; j < k; ++j)
      nn.push_back(ARG_EL_NAMES[j]);
    for (uint32_t v = G.nparams; v < G.nvars; ++v)
      nn.push_back(G.var_names[v]);
    H.var_names = std::move(nn);
  }
  // body rewrite: p's Loads become Copies of the element params
  for (uint32_t bi = 0; bi < H.nblocks(); ++bi)
    for (uint32_t i = H.blocks[bi].begin; i < H.blocks[bi].end; ++i) {
      Instr &I = H.code[i];
      if (I.k == K::Load && I.a == p) { // the promoted read
        val_t idx{};
        (void)ipa_def_const(G, I.b2, idx); // checked above: always true
        uint32_t j = 0;                    // position in the sorted S
        while (j < S.size() && S[j] != idx)
          ++j;
        const uint32_t ep = (G.nparams - 1) + j; // element param id
        const uint32_t nd = (I.dst == NONE) ? NONE : mp(I.dst);
        const uint32_t keep_src = I.src; // keep the source annotation
        I = Instr{}; // wipe: a plain Copy of the element parameter
        I.k = K::Copy;
        I.dst = nd;
        I.a = ep;
        I.src = keep_src;
        continue;
      }
      remap_vreg_fields(I, mp); // (no calls in G; paranoia)
    }
  remap_stk_arrays(H, mp); // stk_arrays vreg ids follow the permutation
  const uint32_t h = (uint32_t)fns.size();
  fns.push_back(std::move(H));
  names.push_back(names[g]); // same source name (indices disambiguate)
  ostats.push_back(OptStats{});
  src_index.push_back(src_index[g]); // pre-opt SSA = the original's
  C.growth += (uint32_t)fns[h].code.size() + 2 * k * (uint32_t)good.size();
  for (uint32_t si : good)
    C.rws.push_back({C.sites[si].f, C.sites[si].i, g, p, h, S});
  return true;
}

// ---- phase: the per-callee parameter decision (the p-loop)
// --------------------- the fresh table, then the first promotable parameter
// whose sites resolve; ap_build_clone's false is the growth gate (the NEXT
// parameter may still fit -- a smaller S), never a whole-callee bail.
constexpr void ap_decide(std::vector<Fn> &fns,
                         std::vector<std::string_view> &names,
                         std::vector<OptStats> &ostats,
                         std::vector<uint32_t> &src_index, const Fn &G,
                         uint32_t g, ApCtx &C) {
  std::vector<char> fresh{};
  ap_fresh_table(G, fresh);
  for (uint32_t p = 0; p < G.nparams; ++p) {
    // S: the constant indices read on p (each use must be such a Load)
    std::vector<val_t> S{};
    if (!ap_param_indices(G, p, S))
      continue;
    // other Load/Store must name provably fresh allocations
    if (!ap_fresh_uses_ok(G, p, fresh))
      continue;
    ap_sort_indices(S); // sorted ascending indices + the max
    const val_t maxs = S.back();
    // ---- caller-side: which sites resolve to a long-enough array -------
    const std::vector<uint32_t> good =
        ap_resolve_sites(fns, C.sites, G, g, p, maxs);
    if (good.empty())
      continue; // nothing to promote for this parameter
    if (ap_build_clone(fns, names, ostats, src_index, G, g, p, S, good, C))
      break; // one parameter per fn: no combinatorial cloning
    // (the growth gate said no: fall through to the next parameter)
  }
}

// ---- phase: apply, per caller, descending instr index
// --------------------------- insertions shift the tail only; 2k fresh instrs
// before each call (k Consts + k nt Loads)
constexpr void ap_apply_rewrites(std::vector<Fn> &fns,
                                 std::vector<OptStats> &ostats,
                                 std::vector<ApRW> &rws) {
  std::sort(rws.begin(), rws.end(), [](const ApRW &x, const ApRW &y) {
    if (x.f != y.f)
      return x.f < y.f;
    return x.i > y.i;
  });
  for (const ApRW &r : rws) {
    Fn &F = fns[r.f];
    if (r.i >= F.code.size())
      continue;
    const uint32_t h2v = [&]() -> uint32_t {
      const Instr &C = F.code[r.i];
      if (C.k != K::Call || (uint32_t)C.c != r.g ||
          C.args.size() != fns[r.g].nparams || r.p >= C.args.size())
        return NONE; // belt+braces: the site must be unchanged
      return C.args[r.p];
    }();
    if (h2v == NONE) {
      continue;
    }
    const uint32_t k = (uint32_t)r.S.size();
    const uint32_t base = F.base_of(h2v);  // readable temp names
    const uint32_t csrc = F.code[r.i].src; // annotate with the call's site
    std::vector<Instr> ins{};
    ins.reserve(2 * k);
    std::vector<uint32_t> elems{};
    elems.reserve(k);
    for (uint32_t j = 0; j < k; ++j) {
      const uint32_t cv = new_anon_vreg(F, base);
      ins.push_back(
          {.k = K::Const, .dst = cv, .c = (int64_t)r.S[j], .src = csrc});
      const uint32_t lv = new_anon_vreg(F, base);
      // provably in bounds: one constant-length allocation + constant
      // index < len (the site-resolution precondition), so nt holds and
      // DCE may drop the load if the callee ignores the element
      ins.push_back({.k = K::Load,
                     .dst = lv,
                     .a = h2v,
                     .b2 = cv,
                     .nt = true,
                     .src = csrc});
      elems.push_back(lv);
    }
    F.code.insert(F.code.begin() + r.i, ins.begin(), ins.end());
    for (Block &B : F.blocks) { // ranges after the insertion point shift
      if (B.begin > r.i) {
        B.begin += 2 * k;
        B.end += 2 * k;
      } else if (B.end > r.i) { // the call's own block grows at the tail
        B.end += 2 * k;
      }
    }
    Instr &C2 = F.code[r.i + 2 * k]; // the call, now past the loads
    std::vector<uint32_t> keep{};
    keep.reserve(C2.args.size() - 1 + k);
    for (uint32_t q = 0; q < C2.args.size(); ++q)
      if (q != r.p)
        keep.push_back(C2.args[q]);
    for (uint32_t e : elems)
      keep.push_back(e); // element params come last in the signature
    C2.args = std::move(keep);
    C2.c = (int64_t)r.clone;
    // count on the CALLER: the clone is tiny and typically inlined away
    // right after (its own ostats would die with it)
    ostats[r.f].argpromos++;
  }
}
