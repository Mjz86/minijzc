#pragma once
// === instr.hpp ========================================
// IR core: vregs, versions, Instr/Block/Fn, enums K/B, helpers.
//
// REPRESENTATION THEORY (why the IR looks like this):
//   * FLAT CODE VECTOR + BLOCK RANGES, not linked blocks. fn.code is
//     one vector; a Block is just [begin,end) into it. Passes that
//     rewrite the graph EMIT by appending (unroll's copies, licm's
//     preheader inserts, lcf's closed forms): existing ranges stay
//     valid, so a pass never has to renumber anything mid-flight.
//     The scan tables in the loop passes are keyed by instr index
//     into this vector (defi[dst] = i).
//   * TWO-TIER SSA NAMING. vregs 0..nvars-1 are the SOURCE
//     variables (0..nparams-1 are the parameters). ssa_construct
//     then gives every new definition its own vreg id >= nvars and
//     records its provenance: version_base[v-nvars] = the source
//     variable (base_of(v), used to name it "x3") and version_no =
//     the version subscript. Pass-introduced temps (unroll copies,
//     inlining, destruction moves) get "anonymous" versions via
//     new_anon_vreg (version_no carries the 0x10000+ marker) --
//     they are ordinary SSA values, just not user-named.
//   * PHIS ARE PRED-KEYD IN t/f, NOT POSITIONAL. A Phi names the
//     predecessor BLOCK id each arg arrives from (t/f reuse the
//     branch-target fields). CFG edits can therefore prune/rekey
//     phi args by pred identity alone (destruct, splice, unroll's
//     rekey) -- positions would have to be renumbered on every
//     edge change. Phis also sit at the HEAD of their block (the
//     phis-first invariant, checked by every `if (k != Phi) break`
//     scan in the tree).
//   * MEMORY IS AN ARENA OF ARRAYS. Alloc/Load/Store/Len/Input
//     operate on handles; mem2reg promotes the provably-local
//     arrays into SSA vregs and deletes the arena traffic.
//   * nt = "no trap PROVEN" is a proof-carrying purity marker: a
//     range/alias analysis (trapelim) proved this Div/Mod/Load/
//     Store cannot trap, so backends skip the guard and the
//     pipeline may treat the op as pure/hoistable.
//   * DUAL GRAPH BOOKKEEPING. succ holds TWO slots per block (the
//     Br/Cbr targets); preds is the reverse adjacency rebuilt by
//     recompute_preds in ascending source order. Passes mutate
//     succ + code, then call recompute_preds once at the end.

#include "../config.hpp"

#include <span>
#include <vector>

// ============================================================================
// 5. IR: three-address code in basic blocks
// ============================================================================
enum class K : uint8_t {
  Const,
  Copy,
  Bin,
  Br,
  Cbr,
  Print,
  Phi,
  Exit,
  Alloc,
  Load,
  Store,
  Len,
  Input, // arrays + stdin (arena handles)
  Depth, // dst = current call depth (frames incl
         // main: 1 in main, k+1 in the k-th
         // callee) — created by tail-call
         // elimination to materialize the exact
         // recursion budget; pure within a fn
  Call,
  Ret, // functions: c = callee fn index (args in
       // Instr::args); Ret never appears in main
  Bkpt // `breakpoint x, y;` — a debugging observation point. args = the
       // observed vregs (scalars or array handles): real USES, so the
       // optimizer keeps the values alive (DCE roots; observed arrays stay
       // in the arena, un-promoted by mem2reg). Executing it is a NO-OP for
       // program output in every runner (parity unchanged); the debugger
       // VM stops there and shows the observed values. dst is always NONE
       // and src carries the statement's source offset
};
enum class B : uint8_t {
  Add,
  Sub,
  Mul,
  Div,
  Mod,
  Lt,
  Le,
  Gt,
  Ge,
  Eq,
  Ne,
  And,
  Or,
  Xor,
  Shl,
  LShr,
  AShr,
  MulHi // bitwise/shift/mulhi: created by
        // the optimizer (div-by-const magic);
        // the surface language has no syntax
        // for them (yet)
};
constexpr const char *bname(B b) {
  switch (b) {
  case B::Add:
    return "+";
  case B::Sub:
    return "-";
  case B::Mul:
    return "*";
  case B::Div:
    return "/";
  case B::Mod:
    return "%";
  case B::Lt:
    return "<";
  case B::Le:
    return "<=";
  case B::Gt:
    return ">";
  case B::Ge:
    return ">=";
  case B::Eq:
    return "==";
  case B::Ne:
    return "!=";
  case B::And:
    return "&";
  case B::Or:
    return "|";
  case B::Xor:
    return "^";
  case B::Shl:
    return "shl";
  case B::LShr:
    return "lshr";
  case B::AShr:
    return "ashr";
  case B::MulHi:
    return "mulhi";
  }
  return "?";
}

// one B op on values (used by the compile-time loop simulator)
constexpr Rv w_bin(B b, val_t x, val_t y) {
  switch (b) {
  case B::Add:
    return w_add(x, y);
  case B::Sub:
    return w_sub(x, y);
  case B::Mul:
    return w_mul(x, y);
  case B::Div:
    return w_div(x, y);
  case B::Mod:
    return w_mod(x, y);
  case B::Lt:
    return {x < y, false};
  case B::Le:
    return {x <= y, false};
  case B::Gt:
    return {x > y, false};
  case B::Ge:
    return {x >= y, false};
  case B::Eq:
    return {x == y, false};
  case B::Ne:
    return {x != y, false};
  case B::And:
    return w_and(x, y);
  case B::Or:
    return w_or(x, y);
  case B::Xor:
    return w_xor(x, y);
  case B::Shl:
    return w_shl(x, y);
  case B::LShr:
    return w_lshr(x, y);
  case B::AShr:
    return w_ashr(x, y);
  case B::MulHi:
    return w_mulhi(x, y);
  }
  return {0, true};
}

struct Instr {
  K k{};
  B b{};                      // Bin opcode
  uint32_t dst{NONE};         // defined vreg (NONE if none)
  uint32_t a{NONE}, b2{NONE}; // operands (NONE = unused; 0 is a VALID vreg!)
  uint32_t t{NONE}, f{NONE};  // Br target / Cbr targets; Phi: pred ids of args
  int64_t c{};       // Const value; Phi: base var id; Call: callee fn idx
  uint32_t c2{NONE}; // third operand (Store: the stored value vreg)
  // nt = "no trap PROVEN": a range/alias analysis proved this Div/Mod
  // cannot trap (divisor excludes 0, and excludes -1 or the dividend
  // excludes INT64_MIN) or this Load/Store is provably in bounds (handle
  // provably one allocation + constant index in range). Backends may then
  // skip the guard; the pass pipeline may treat the op as pure/hoistable.
  bool nt{};
  std::vector<uint32_t> args{}; // Call: argument vregs, parameter order
  // source location: byte offset of the AST token that produced this
  // instruction (NONE = synthesized by a pass or a builder helper).
  // Survives every in-place rewrite (passes copy Instr wholesale);
  // instructions CREATED by passes keep NONE. The C/asm backends and the
  // IR printers translate it into line:col comments via SrcMap.
  uint32_t src{NONE};
};
struct Block {
  uint32_t begin{}, end{}; // instrs [begin,end)
};
struct Fn {
  std::vector<Instr> code{};
  std::vector<Block> blocks{};
  std::vector<uint32_t> succ{};               // 2 per block
  std::vector<std::vector<uint32_t>> preds{}; // ascending source order
  uint32_t nvars{};                           // original (pre-SSA) vregs
  uint32_t nparams{};                         // vregs 0..nparams-1 = params
  std::vector<std::string_view> var_names{};  // base names per vreg
  std::vector<uint32_t> version_base{};       // SSA versions: base(v)
  std::vector<uint32_t> version_no{};         // SSA versions: subscript
  // Arrays provably local to this function (C backend): one entry per
  // non-escaping constant-length Alloc — `root` is the Alloc's dst (the C
  // array is named after it), `len` the element count, `vregs` every vreg
  // holding that handle (the Alloc dst + transitive Copies; destruction's
  // copy fusion may rename the defining instr to any of them). Filled by
  // analyze_stack_allocs on the SSA form; vreg ids survive destruction.
  struct StkArr {
    uint32_t root{};
    val_t len{};
    std::vector<uint32_t> vregs{};
  };
  std::vector<StkArr> stk_arrays{};

  // set by tail-call elimination when THIS fn is a merged pure-tail SCC:
  // the number of merged members. Param 0 (sel) then provably holds a
  // member index in [0, tce_sel) at every call site (tailrec rewrites them
  // all itself), which is what lets the countdown fold prove sel in {0,1}
  // for two members. 0 = not a tailrec product.
  uint32_t tce_sel{};

  // ---- register allocation (C + bytecode backends) ------------------
  // Physical home of each vreg AFTER SSA destruction. Empty = identity
  // (one slot per vreg, the "SSA-like" emission). When register allocation
  // is on, slot_of maps every vreg to a color of the interference graph
  // (vregs with disjoint live ranges share a slot), nslots is the color
  // count, and the first nparams slots are the parameters (the VM writes
  // call arguments into slots 0..nargs-1). No spilling is ever needed:
  // the C backend has unlimited locals and the VM has unlimited slots.
  std::vector<uint32_t> slot_of{};
  uint32_t nslots{};

  constexpr uint32_t nblocks() const { return (uint32_t)blocks.size(); }
  constexpr uint32_t succ0(uint32_t b) const { return succ[2 * b]; }
  constexpr uint32_t succ1(uint32_t b) const { return succ[2 * b + 1]; }
  constexpr uint32_t base_of(uint32_t v) const {
    return v < nvars ? v : version_base[v - nvars];
  }
  constexpr uint32_t vern_of(uint32_t v) const {
    return v < nvars ? 0 : version_no[v - nvars];
  }
  constexpr void recompute_preds() {
    preds.assign(nblocks(), {});
    for (uint32_t b = 0; b < nblocks(); ++b) {
      if (succ0(b) != NONE)
        preds[succ0(b)].push_back(b);
      if (succ1(b) != NONE)
        preds[succ1(b)].push_back(b);
    }
  }
  // rebuild succ WHOLESALE from the terminators, then preds. For pass
  // commit tails that rewrite blocks faster than they can keep succ in
  // lockstep (the wholesale code/blocks swap of scctco/tailrec). Empty
  // or tombstone blocks stay isolated: their range is [x,x), and
  // reading code[x-1] would steal the PREVIOUS block's terminator and
  // forge ghost edges. (Surgical single-edge retargets -- unreach's
  // isolation, breq's fold, jthread's retarget -- do NOT go through
  // here: they keep succ current per edge and call recompute_preds
  // alone.)
  constexpr void resucc() {
    succ.assign(2 * nblocks(), NONE);
    for (uint32_t b = 0; b < nblocks(); ++b) {
      if (blocks[b].begin >= blocks[b].end)
        continue; // empty range
      const Instr &T = code[blocks[b].end - 1];
      if (T.k == K::Br) {
        succ[2 * b] = T.t;
      } else if (T.k == K::Cbr) {
        succ[2 * b] = T.t;
        succ[2 * b + 1] = T.f;
      }
    }
    recompute_preds();
  }
};

// Slot view used by the C + bytecode backends. Identity (empty slot_of,
// i.e. --no-regalloc or a never-run allocator) keeps one named local per
// vreg; a filled slot_of is the interference-coloring home (see 11z).
constexpr uint32_t slot_id(const Fn &fn, uint32_t v) {
  if (v == NONE)
    return 0;
  if (fn.slot_of.empty())
    return v;
  return v < fn.slot_of.size() ? fn.slot_of[v] : 0;
}
constexpr uint32_t slot_count(const Fn &fn) {
  if (fn.slot_of.empty())
    return fn.nvars + (uint32_t)fn.version_base.size();
  return fn.nslots ? fn.nslots : (fn.nvars + (uint32_t)fn.version_base.size());
}

// fresh anonymous vreg (used by destruction temps, unroll copies, inlining)
constexpr uint32_t new_anon_vreg(Fn &fn, uint32_t base) {
  uint32_t v = fn.nvars + (uint32_t)fn.version_base.size();
  fn.version_base.push_back(base);
  fn.version_no.push_back(0x10000 + (uint32_t)fn.version_base.size());
  return v;
}

// ---- the known-constant tables (kc/kv), seeded once, shared everywhere ----
// TWELVE passes used to hand-roll one of the two disciplines below (the
// dedup wave of ckpt 31 collapsed them; the sync hazard -- two copies
// drifting apart -- is why they live next to Fn instead of in each pass):
//   * seed_consts: ANY Const def keys the vreg, the LAST def wins. Under
//     SSA (pre-destruction) each vreg has one def, so "any" and "last"
//     coincide; post-destruction callers use it when only the latest
//     Const matters (loop scans).
//   * seed_single_def_consts: only vregs with EXACTLY ONE def total. The
//     post-destruction phi slots hold one def per incoming edge -- a slot
//     whose edge-1 def is `c3 = 5` and edge-2 def is `c3 = t` must NOT be
//     inlined as the constant 5 (that freezes the other path's value and
//     miscompiles the loop test). emit_plan's kc/kv rule; the same gate
//     guards divmagic, reassoc, lcf's mark, stack_alloc and mem2reg.
constexpr void seed_consts(const Fn &fn, uint32_t nv, std::vector<char> &kc,
                           std::vector<val_t> &kv) {
  kc.assign(nv, 0);
  kv.assign(nv, 0);
  for (const Instr &I : fn.code)
    if (I.k == K::Const && I.dst != NONE && I.dst < nv) {
      kc[I.dst] = 1;
      kv[I.dst] = I.c;
    }
}

constexpr void seed_single_def_consts(const Fn &fn, uint32_t nv,
                                      std::vector<char> &kc,
                                      std::vector<val_t> &kv) {
  std::vector<uint32_t> ndefs(nv, 0);
  for (const Instr &I : fn.code)
    if (I.dst != NONE && I.dst < nv)
      ++ndefs[I.dst];
  kc.assign(nv, 0);
  kv.assign(nv, 0);
  for (const Instr &I : fn.code)
    if (I.k == K::Const && I.dst != NONE && I.dst < nv && ndefs[I.dst] == 1) {
      kc[I.dst] = 1;
      kv[I.dst] = I.c;
    }
}

// ---- the vreg permutation rewrite, shared by every cloning pass ----------
// Apply mp() to every vreg field of an instr (dst + operands + args).
// The identical five-field rewrite was hand-rolled in argpromo, fnspec
// and deadargs until the ckpt-31 dedup wave; callgraph's and tailrec's
// inline copies (a/b2 unguarded there -- their mapv maps NONE to NONE,
// so the guards are vacuous) joined in ckpt 33. It is the "clone under
// a vreg permutation" primitive. Phi's c (the stale base-var tag) and
// Call's c (a fn index, not a vreg) are intentionally NOT remapped --
// unread post-ssa_construct, the deadargs policy. NOTE the asymmetry:
// dst/a/b2/c2 are remapped only when != NONE, args row entries
// UNCONDITIONALLY -- the original contract, preserved exactly.
template <class Map> constexpr void remap_vreg_fields(Instr &I, Map &&mp) {
  if (I.dst != NONE)
    I.dst = mp(I.dst);
  if (I.a != NONE)
    I.a = mp(I.a);
  if (I.b2 != NONE)
    I.b2 = mp(I.b2);
  if (I.c2 != NONE)
    I.c2 = mp(I.c2);
  for (uint32_t &av : I.args)
    av = mp(av);
}

// the same permutation over the stack-array bookkeeping (root + members)
template <class Map> constexpr void remap_stk_arrays(Fn &H, Map &&mp) {
  std::vector<uint32_t> nb{};
  for (auto &sa : H.stk_arrays) {
    sa.root = mp(sa.root);
    nb.clear();
    for (uint32_t u : sa.vregs)
      nb.push_back(mp(u));
    sa.vregs = std::move(nb);
  }
}

// ---- the operand enumeration ----------------------------------------------
// EVERY operand-use field of I, in the fixed order (a, b2, c2, then the
// args row) -- the traversal half of the counters below. The POLICY
// (guards, masks, marking, remapping) stays with the caller; the field
// set and its order are IR knowledge and live here exactly once. The
// mark/chk/one/rw enumerations once hand-rolled in rotate_impl,
// unswitch, lcf_impl, lcf_rt, lcf_sim, regalloc, astrun and vn_sites
// were the inline twins (collapsed in the ckpt-33 dedup wave).
template <class F> constexpr void for_each_operand(const Instr &I, F &&f) {
  f(I.a);
  f(I.b2);
  f(I.c2);
  for (uint32_t v : I.args)
    f(v);
}

// the REWRITE variant: f takes the field by reference and may replace
// it in place (clone-under-permutation, resolve-through-ren)
template <class F> constexpr void rewrite_operands(Instr &I, F &&f) {
  f(I.a);
  f(I.b2);
  f(I.c2);
  for (uint32_t &av : I.args)
    f(av);
}

// ---- the textual-use counters ---------------------------------------------
// count uses of every vreg in a/b2/c2/args (the NONE-guarded operand
// fields, Phi edge args included). The bump lambda was hand-rolled in
// six files (emit_x64, tailrec x2, lcf, canon, reassoc) until the
// ckpt-31 dedup wave; sccp's site-index variant stays local (it pushes
// instr indices, not counts).
constexpr void bump_uses_of(const Instr &I, uint32_t nv,
                            std::vector<uint32_t> &uses) {
  for_each_operand(I, [&](uint32_t v) {
    if (v != NONE && v < nv)
      ++uses[v];
  });
}

constexpr void count_operand_uses(const Fn &fn, uint32_t nv,
                                  std::vector<uint32_t> &uses) {
  uses.assign(nv, 0);
  for (const Instr &I : fn.code)
    bump_uses_of(I, nv, uses);
}

// ---- the flat rows store --------------------------------------------------
// ONE BIG ARRAY instead of n little ones (the round-thirteen discipline):
// the per-block event rows every SSA-shaped pass gathers (ssa_construct's
// and mem2reg's rename streams, dse's and ldelim's memory events) are
// pushed into a single arena, each row's BEGIN recorded at its walk head,
// then re-rooted as spans once at the end -- O(total) pushes and three
// allocations regardless of the row count, versus one growing little
// vector per row (and the gather walks keep their exact program order,
// which is what keeps the tables byte-identical). The rows ALIAS the
// arena: keep both alive as long as the rows are read (they travel
// together here).
template <class T> struct flat_rows_t {
  // THE ROW CONTRACT (the round-thirteen landmine, made structural):
  // begin_row() marks the START of row i -- call it at the TOP of the
  // block's loop, before that row's pushes; row i spans
  // [begins[i], begins[i+1]) and the LAST row runs to the arena's end
  // (the lazy terminator -- no end-of-loop bookkeeping to forget, and
  // a store that gathered nothing reports zero rows, not one empty
  // one). The original design kept an initial {0} offset, which paired
  // with the call sites' top-of-loop begin_row() marks shifted every
  // row by one and silently DROPPED the last row's events entirely
  // (each row read the PREVIOUS row's extent; the last read empty)
  // -- the whole battery segfaulted at startup until the store was
  // re-cut to the one convention every call site already used.
  std::vector<T> arena{};
  std::vector<size_t> begins{}; // per-row BEGIN offsets

  constexpr void begin_row() { begins.push_back(arena.size()); }
  constexpr void push(const T &e) { arena.push_back(e); }
  constexpr size_t size() const noexcept { return begins.size(); }
  constexpr size_t row_end(size_t i) const noexcept {
    return i + 1 < begins.size() ? begins[i + 1] : arena.size();
  }
  constexpr std::span<const T> row(size_t i) const noexcept {
    return std::span<const T>(arena.data() + begins[i], row_end(i) - begins[i]);
  }
  // the span-vector materialization for the `const auto &` kernels and
  // table-driven walks (rename_ssa's events_of_block, dse's and mem's
  // rows): one small vector of views, still zero little arrays
  constexpr std::vector<std::span<const T>> rows() const {
    std::vector<std::span<const T>> out(size());
    for (size_t i = 0; i < size(); ++i)
      out[i] = row(i);
    return out;
  }
};
