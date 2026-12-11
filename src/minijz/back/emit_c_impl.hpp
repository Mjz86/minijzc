#pragma once
// === emit_c_impl.hpp ========================================
// the C backend codegen body (per-fn emitter + whole-program entry).
// Included by emit_c.hpp in the header-only build (constexpr) and by
// tu/backends.cpp in the multi-TU build (external definition) — include
// it nowhere else.
//
// PHASES (CEmit::run per Fn; emit_c assembles the whole program):
//   * tables: make_emit_plan; cdefi/nuse; the xor-elision pre-pass (a
//     fused (v^INT64_MIN vs const) compare's single-use xor drops).
//   * naming: D()/SN() print r%u (slot home, regalloc on) or v%u; V()
//     inlines kc constants (UINT64_C when wide); arr_of maps vregs to
//     Fn::StkArr stack locals (mjz_s<root>).
//   * signature: int main(void) vs static int64_t mjz_fN (params are
//     the first slots); the >512 depth guard; the source-lines banner.
//   * declarations: one int64_t per slot WRITTEN by non-dead code, and
//     NO initializers -- SSA dominance plus destruction's Const-0
//     materialization of undef phi args guarantees write-before-read.
//   * body: THE STRUCTURED EMISSION FIRST (walk_structured): the
//     structure analysis (back/structurize.hpp: dominance intervals,
//     natural loops, immediate post-dominators) recognizes the loop and
//     branch shapes over the same P.order layout and emits while /
//     do-while / for(;;) / if-else with braces; break/continue map the
//     loop-exit and loop-restart edges; EVERY construct is an exact
//     claim about control flow the tables prove (a `while` only when
//     the header's pre-terminator instrs are all dead, so testing
//     first is the same program; a `do...while` only with the bottom
//     test at the header or a dead latch; an if-join is the immediate
//     post-dominator). Whatever the analysis cannot shape — irreducible
//     edges, jumps into construct middles, multi-entry loops — keeps
//     goto/label routing, and ANY anomaly (a jump whose target never
//     received a label, a block the walk could not place) aborts the
//     whole structured pass and re-runs THE FLAT BODY verbatim: the
//     pre-structuring emitter (labels only when refd, fallthrough gotos
//     elided over P.next), byte-identical to what shipped before it.
//     Const is real code only for multi-def slots; arithmetic casts
//     through uint64_t (wrap UB-free); div/mod guarded BEFORE the UB (a
//     callee trap must exit(1) -- `return` would resume the caller);
//     shifts masked &63; MulHi via unsigned __int128; Cbr fuses its
//     compare, folding the NOT in (neg_txt) and printing the unsigned
//     xor pattern readably; array ops hit the stack local
//     (bounds-checked unless nt) or the mjz_* helpers; a trailing Ret
//     suppresses the fallthrough tail.
//   * emit_c: use_arr/use_in/use_stk scan -> prelude, prototypes
//     (mutual recursion is legal), callees first, main last.
//
// THEORY: every value lives in a slot local named via slot_id -- the
//     interference coloring (disjoint live ranges share r%u) or the
//     identity map. No spill machinery exists: C locals are unbounded.
//
// CONSUMERS: emit_c.hpp (both build modes); cli_run.hpp's native -O
//     matrix builds the .c artifact.

#include "../base/srcmap.hpp"
#include "../ir/instr.hpp"
#include "emit_plan.hpp"
#include "stack_alloc.hpp"
#include "structurize.hpp"

#include <string>
#include <string_view>
#include <vector>

#define MJZ_EMIT_FN // runtime-only (string building): plain in both modes

// The per-function emitter as one object: the shared tables/naming and
// the per-instruction printer are members so the structured walk and
// the flat fallback emit IDENTICAL instruction text (the flat body is
// the pre-structuring emitter, kept verbatim as the safety net).
struct CEmit {
  const Fn &fn;
  const EmitPlan &P;
  const SrcMap &SM;
  bool is_main{}, multi_fn{};
  uint32_t nv{};
  std::vector<uint32_t> cdefi{}, nuse{};
  std::vector<char> elide{};
  std::string s{};
  char buf[192]{};
  bool ra{};
  std::vector<int32_t> arr_of{};
  uint32_t last_src{NONE}; // the running line:col comment state
  bool saw_exit{};
  uint32_t last_instr{NONE}; // last EMITTED instr (the ends_ret test)

  CEmit(const Fn &f, const EmitPlan &p, const SrcMap &sm)
      : fn(f), P(p), SM(sm) {}

  // ---------------- indentation -------------------------------------------
  // ind counts brace levels (1 = the fn body). put() prefixes one line
  // with the level's blanks; the flat body runs at ind==1, where put()
  // adds nothing and every line keeps its historical two-space shape.
  uint32_t ind{1};
  std::string pad() const { return std::string(2 * (ind - 1), ' '); }
  void put(std::string_view txt) {
    s += pad();
    s += txt;
  }

  // ---------------- the shared tables -------------------------------------
  void build_tables() {
    nv = fn.nvars + (uint32_t)fn.version_base.size();
    // def index (for the unsigned-compare pretty-printer below)
    cdefi.assign(nv, NONE);
    nuse.assign(nv, 0);
    for (uint32_t b0 = 0; b0 < fn.nblocks(); ++b0)
      for (uint32_t i0 = fn.blocks[b0].begin; i0 < fn.blocks[b0].end; ++i0)
        if (fn.code[i0].dst != NONE && fn.code[i0].dst < nv)
          cdefi[fn.code[i0].dst] = i0;
    for (uint32_t b0 = 0; b0 < fn.nblocks(); ++b0)
      for (uint32_t i0 = fn.blocks[b0].begin; i0 < fn.blocks[b0].end; ++i0) {
        for (uint32_t o : {fn.code[i0].a, fn.code[i0].b2, fn.code[i0].c2})
          if (o != NONE && o < nv)
            ++nuse[o];
        for (uint32_t o : fn.code[i0].args)
          if (o != NONE && o < nv)
            ++nuse[o];
      }
    // the (v ^ INT64_MIN) unsigned-compare base matcher (shared by the
    // elide pre-pass here and the branch pretty-printer below)
    auto xorbase = [&](uint32_t o) -> uint32_t {
      if (o == NONE || o >= nv || cdefi[o] == NONE)
        return NONE;
      const Instr &X = fn.code[cdefi[o]];
      if (X.k != K::Bin || X.b != B::Xor)
        return NONE;
      if (X.a == NONE || X.a >= nv || X.b2 == NONE || X.b2 >= nv)
        return NONE;
      if (P.kc[X.b2] && P.kv[X.b2] == INT64_MIN)
        return X.a;
      if (P.kc[X.a] && P.kv[X.a] == INT64_MIN)
        return X.b2;
      return NONE;
    };
    // pre-pass: every fused Cbr whose compare matches the (v^MIN vs const)
    // unsigned pattern and whose xor operand has this compare as its ONLY
    // use -> the xor assignment is elided (the if reads v directly)
    elide.assign(fn.code.size(), 0);
    for (uint32_t b0 = 0; b0 < fn.nblocks(); ++b0)
      for (uint32_t i0 = fn.blocks[b0].begin; i0 < fn.blocks[b0].end; ++i0) {
        const Instr &C = fn.code[i0];
        if (C.k != K::Cbr || P.fuse[i0] == NONE)
          continue;
        const Instr &D = fn.code[P.fuse[i0]];
        uint32_t xv = xorbase(D.a), yv = xorbase(D.b2);
        bool left = xv != NONE && yv == NONE && D.b2 < nv && P.kc[D.b2];
        bool right = yv != NONE && xv == NONE && D.a < nv && P.kc[D.a];
        if (!left && !right)
          continue;
        uint32_t xo = left ? D.a : D.b2;
        if (xo < nv && nuse[xo] == 1 && cdefi[xo] != NONE)
          elide[cdefi[xo]] = 1;
      }
    // home naming: r%u (allocated slot) when register allocation ran,
    // v%u (one local per vreg, "SSA-like") with --no-regalloc / -O0
    ra = !fn.slot_of.empty();
    // stack-local arrays (analysis ran on the SSA form): vreg -> entry
    arr_of.assign(nv, -1);
    for (size_t k = 0; k < fn.stk_arrays.size(); ++k)
      for (uint32_t v : fn.stk_arrays[k].vregs)
        if (v < nv)
          arr_of[v] = (int32_t)k;
  }

  // ---------------- naming ------------------------------------------------
  std::string D(uint32_t v) { // home of a DEF/write (vreg id)
    if (ra)
      std::snprintf(buf, sizeof buf, "r%u", (unsigned)slot_id(fn, v));
    else
      std::snprintf(buf, sizeof buf, "v%u", (unsigned)v);
    return std::string(buf);
  }
  std::string SN(uint32_t slot) { // name of a SLOT index
    std::snprintf(buf, sizeof buf, ra ? "r%u" : "v%u", (unsigned)slot);
    return std::string(buf);
  }
  std::string arr_name(size_t k) {
    return "mjz_s" + std::to_string(fn.stk_arrays[k].root);
  }
  // operand text: inlined literal or variable (consts are always inlined)
  std::string V(uint32_t v) {
    if (v == NONE)
      return "0";
    if (v < nv && P.kc[v]) {
      val_t c = P.kv[v];
      if (c >= -2147483647 && c <= 2147483647)
        std::snprintf(buf, sizeof buf, "%lld", (long long)c);
      else
        std::snprintf(buf, sizeof buf, "UINT64_C(0x%016llx)",
                      (unsigned long long)(uint64_t)c);
      return std::string(buf);
    }
    return D(v);
  }
  static const char *cmp_txt(B b) {
    switch (b) {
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
    default:
      return "!=";
    }
  }
  // negation of a comparison (for branches that fall through on the true
  // arm): `if (!(a < b)) goto L;` becomes `if (a >= b) goto L;` — the NOT
  // of a compare is trivially combinable into the compare itself
  static const char *neg_txt(B b) {
    switch (b) {
    case B::Lt:
      return ">=";
    case B::Le:
      return ">";
    case B::Gt:
      return "<=";
    case B::Ge:
      return "<";
    case B::Eq:
      return "!=";
    default:
      return "==";
    }
  }
  // the local-array bounds check the Load/Store arms shared verbatim
  // (the ckpt-33 dedup); nt: the alias analysis PROVED the index in
  // range, so the check is skipped
  void emit_arr_bounds(const Instr &I) {
    if (!I.nt) {
      std::snprintf(buf, sizeof buf,
                    "  if (%s < 0 || %s >= %lld) { printf(\"TRAP\\n\"); "
                    "exit(1); }\n",
                    V(I.b2).c_str(), V(I.b2).c_str(),
                    (long long)fn.stk_arrays[arr_of[I.a]].len);
      put(buf);
    }
  }

  // the line:col comment whenever the source location CHANGES (one
  // comment per run of instrs from one source statement)
  void maybe_comment(uint32_t i) {
    const Instr &I = fn.code[i];
    if (SM.ok() && I.src != NONE && I.src != last_src) {
      char lb[48];
      if (SM.at(I.src, lb, sizeof lb)) {
        std::string t = "  /* ";
        t += lb;
        t += " */\n";
        put(t);
      }
      last_src = I.src;
    }
  }

  // ---------------- the branch condition texts ----------------------------
  // Both bodies print a two-way branch the same way: the TRUE-arm text
  // (pos) and its negation (neg). Fused Cbrs read the comparison's
  // operands (with the (v^INT64_MIN)-vs-const unsigned pattern in its
  // readable signed form); unfused ones test the vreg against 0.
  // Callers handle constant conditions themselves (a static target is
  // a Br, not an if).
  struct PosNeg {
    std::string pos{}, neg{};
  };
  PosNeg branch_texts(uint32_t ci) {
    const Instr &I = fn.code[ci];
    PosNeg out{};
    if (P.fuse[ci] != NONE) { // fused: branch on the comparison itself
      const Instr &D = fn.code[P.fuse[ci]];
      // unsigned-compare pretty-printer: (v ^ INT64_MIN) < (K ^ MIN)
      // as SIGNED compare on the xor'd values is exactly the UNSIGNED
      // compare v < K — emit it in that readable form
      auto flip = [](B o) -> B {
        switch (o) {
        case B::Lt:
          return B::Gt;
        case B::Le:
          return B::Ge;
        case B::Gt:
          return B::Lt;
        case B::Ge:
          return B::Le;
        default:
          return o;
        }
      };
      uint32_t xv = NONE, yv = NONE;
      {
        auto base_of = [&](uint32_t o) -> uint32_t {
          if (o == NONE || o >= nv || cdefi[o] == NONE)
            return NONE;
          const Instr &X = fn.code[cdefi[o]];
          if (X.k != K::Bin || X.b != B::Xor)
            return NONE;
          if (X.a == NONE || X.a >= nv || X.b2 == NONE || X.b2 >= nv)
            return NONE;
          if (P.kc[X.b2] && P.kv[X.b2] == INT64_MIN)
            return X.a;
          if (P.kc[X.a] && P.kv[X.a] == INT64_MIN)
            return X.b2;
          return NONE;
        };
        xv = base_of(D.a);
        yv = base_of(D.b2);
      }
      bool left = xv != NONE && yv == NONE && D.b2 < nv && P.kc[D.b2];
      bool right = yv != NONE && xv == NONE && D.a < nv && P.kc[D.a];
      if (left || right) {
        uint32_t v = left ? xv : yv;
        val_t bound = (val_t)((uint64_t)(left ? P.kv[D.b2] : P.kv[D.a]) ^
                              (uint64_t)INT64_MIN);
        B op = left ? D.b : flip(D.b); // normalize: v on the left
        char btxt[40];
        if (bound >= 0 && bound <= 3037000499ll)
          std::snprintf(btxt, sizeof btxt, "(uint64_t)%lld", (long long)bound);
        else
          std::snprintf(btxt, sizeof btxt, "UINT64_C(0x%016llx)",
                        (unsigned long long)(uint64_t)bound);
        out.pos = "((uint64_t)" + V(v) + " " + cmp_txt(op) + " " + btxt + ")";
        out.neg = "((uint64_t)" + V(v) + " " + neg_txt(op) + " " + btxt + ")";
      } else {
        out.pos = "(" + V(D.a) + " " + cmp_txt(D.b) + " " + V(D.b2) + ")";
        out.neg = "(" + V(D.a) + " " + neg_txt(D.b) + " " + V(D.b2) + ")";
      }
      return out;
    }
    out.pos = "(" + V(I.a) + " != 0)";
    out.neg = "(!(" + V(I.a) + " != 0))";
    return out;
  }

  // ---------------- per-instruction text -----------------------------------
  // Every kind except Br/Cbr (the terminators are the two bodies' own:
  // the flat path's goto/jump lines and the structured path's routing).
  // Byte-for-byte the pre-structuring emitter.
  void emit_instr(uint32_t i) {
    const Instr &I = fn.code[i];
    if (I.k == K::Phi)
      return; // destroyed input has none
    maybe_comment(i);
    last_instr = i;
    switch (I.k) {
    case K::Const: {
      if (!P.dead[i]) { // multi-def slot: a real write of THIS constant
        val_t c = I.c;
        if (c >= -2147483647 && c <= 2147483647)
          std::snprintf(buf, sizeof buf, "  %s = %lld;\n", D(I.dst).c_str(),
                        (long long)c);
        else
          std::snprintf(buf, sizeof buf, "  %s = UINT64_C(0x%016llx);\n",
                        D(I.dst).c_str(), (unsigned long long)(uint64_t)c);
        put(buf);
      }
      break; // dead ones are inlined at their uses
    }
    case K::Copy:
      if (D(I.dst) == V(I.a))
        break; // same slot after coalescing: a no-op self-assignment
      std::snprintf(buf, sizeof buf, "  %s = %s;\n", D(I.dst).c_str(),
                    V(I.a).c_str());
      put(buf);
      break;
    case K::Bin: {
      if (I.b == B::Add || I.b == B::Sub || I.b == B::Mul) {
        const char *op = I.b == B::Add ? "+" : (I.b == B::Sub ? "-" : "*");
        std::snprintf(buf, sizeof buf,
                      "  %s = (int64_t)((uint64_t)%s %s (uint64_t)%s);\n",
                      D(I.dst).c_str(), V(I.a).c_str(), op, V(I.b2).c_str());
        put(buf);
      } else if (I.b == B::Div || I.b == B::Mod) {
        const char *op = I.b == B::Div ? "/" : "%";
        bool bc = I.b2 < nv && P.kc[I.b2];
        val_t bv = bc ? P.kv[I.b2] : 0;
        bool ac = I.a < nv && P.kc[I.a];
        val_t av = ac ? P.kv[I.a] : 0;
        bool always = bc && (bv == 0 || (bv == -1 && ac && av == INT64_MIN));
        // a trap must abort the WHOLE program. `return 1` only does that
        // from main; inside a callee it would hand control back to the
        // caller, which would keep running past the trap (the arena and
        // stack-array guards below already use exit(1) -- these three
        // div/mod sites must too)
        const std::string trap_stmt = is_main ? "return 1" : "exit(1)";
        if (always) {
          put("  printf(\"TRAP\\n\"); " + trap_stmt + ";\n");
          break;
        }
        if (I.nt) {
          // PROVEN trap-free (range/alias analysis): no guard at all --
          // this is the `h != 0` loop-divisor case, where the guard is
          // dead weight the analysis has already discharged
        } else if (bc && bv == -1)
          put("  if (" + V(I.a) + " == INT64_MIN) { printf(\"TRAP\\n\"); " +
              trap_stmt + "; }\n");
        else if (!bc)
          put("  if (" + V(I.b2) + " == 0 || (" + V(I.a) + " == INT64_MIN && " +
              V(I.b2) + " == -1)) { printf(\"TRAP\\n\"); " + trap_stmt +
              "; }\n");
        std::snprintf(buf, sizeof buf, "  %s = %s %s %s;\n", D(I.dst).c_str(),
                      V(I.a).c_str(), op, V(I.b2).c_str());
        put(buf);
      } else if (I.b == B::And || I.b == B::Or || I.b == B::Xor) {
        const char *op = I.b == B::And ? "&" : (I.b == B::Or ? "|" : "^");
        std::snprintf(buf, sizeof buf,
                      "  %s = (int64_t)((uint64_t)%s %s (uint64_t)%s);\n",
                      D(I.dst).c_str(), V(I.a).c_str(), op, V(I.b2).c_str());
        put(buf);
      } else if (I.b == B::MulHi) {
        std::snprintf(buf, sizeof buf,
                      "  %s = (int64_t)(((unsigned __int128)(uint64_t)%s * "
                      "(uint64_t)%s) >> 64);\n",
                      D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        put(buf);
      } else if (I.b == B::Shl || I.b == B::LShr || I.b == B::AShr) {
        // amounts masked to 6 bits, matching the interpreters/VM exactly
        if (I.b == B::Shl)
          std::snprintf(
              buf, sizeof buf,
              "  %s = (int64_t)((uint64_t)%s << ((uint64_t)%s & 63));\n",
              D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        else if (I.b == B::LShr)
          std::snprintf(
              buf, sizeof buf,
              "  %s = (int64_t)((uint64_t)%s >> ((uint64_t)%s & 63));\n",
              D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        else
          std::snprintf(buf, sizeof buf,
                        "  %s = %s >> (int64_t)((uint64_t)%s & 63);\n",
                        D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        put(buf);
      } else {
        std::snprintf(buf, sizeof buf, "  %s = (%s %s %s);\n", D(I.dst).c_str(),
                      V(I.a).c_str(), cmp_txt(I.b), V(I.b2).c_str());
        put(buf);
      }
      break;
    }
    case K::Print:
      std::snprintf(buf, sizeof buf, "  printf(\"%%lld\\n\", (long long)%s);\n",
                    V(I.a).c_str());
      put(buf);
      break;
    case K::Bkpt: // observation point: no code (the line:col comment
      put("  /* breakpoint */\n"); // above already locates it); observed
      break;                       // values are debug-only, not printed
    case K::Exit:
      saw_exit = true;
      put("  return 0;\n");
      break;
    case K::Alloc:
      if (I.dst < nv && arr_of[I.dst] >= 0) { // local: zero-fill a stack array
        std::snprintf(buf, sizeof buf, "  memset(%s, 0, sizeof %s);\n",
                      arr_name(arr_of[I.dst]).c_str(),
                      arr_name(arr_of[I.dst]).c_str());
        put(buf);
      } else {
        std::snprintf(buf, sizeof buf, "  %s = mjz_alloc(%s);\n",
                      D(I.dst).c_str(), V(I.a).c_str());
        put(buf);
      }
      break;
    case K::Load:
      if (I.a < nv && arr_of[I.a] >= 0) { // local array: direct + bounds check
        emit_arr_bounds(I);
        std::snprintf(buf, sizeof buf, "  %s = %s[%s];\n", D(I.dst).c_str(),
                      arr_name(arr_of[I.a]).c_str(), V(I.b2).c_str());
        put(buf);
      } else if (I.nt) { // arena, PROVEN in bounds: direct access
        std::snprintf(buf, sizeof buf, "  %s = mjz_arena[%s + %s];\n",
                      D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        put(buf);
      } else {
        std::snprintf(buf, sizeof buf, "  %s = mjz_load(%s, %s);\n",
                      D(I.dst).c_str(), V(I.a).c_str(), V(I.b2).c_str());
        put(buf);
      }
      break;
    case K::Store:
      if (I.a < nv && arr_of[I.a] >= 0) { // local array: direct + bounds check
        emit_arr_bounds(I);
        std::snprintf(buf, sizeof buf, "  %s[%s] = %s;\n",
                      arr_name(arr_of[I.a]).c_str(), V(I.b2).c_str(),
                      V(I.c2).c_str());
        put(buf);
      } else if (I.nt) { // arena, PROVEN in bounds: direct access
        std::snprintf(buf, sizeof buf, "  mjz_arena[%s + %s] = %s;\n",
                      V(I.a).c_str(), V(I.b2).c_str(), V(I.c2).c_str());
        put(buf);
      } else {
        std::snprintf(buf, sizeof buf, "  mjz_store(%s, %s, %s);\n",
                      V(I.a).c_str(), V(I.b2).c_str(), V(I.c2).c_str());
        put(buf);
      }
      break;
    case K::Len:
      if (I.a < nv && arr_of[I.a] >= 0) { // local: length is a constant
        std::snprintf(buf, sizeof buf, "  %s = %lld;\n", D(I.dst).c_str(),
                      (long long)fn.stk_arrays[arr_of[I.a]].len);
        put(buf);
      } else {
        std::snprintf(buf, sizeof buf, "  %s = mjz_len(%s);\n",
                      D(I.dst).c_str(), V(I.a).c_str());
        put(buf);
      }
      break;
    case K::Input:
      std::snprintf(buf, sizeof buf, "  %s = mjz_input();\n", D(I.dst).c_str());
      put(buf);
      break;
    case K::Depth: // frames incl. main: mjz_depth counts CALLEES (main=0),
      // so +1; in main it is provably 1 (nothing below the entry frame)
      if (is_main) {
        std::snprintf(buf, sizeof buf, "  %s = 1;\n", D(I.dst).c_str());
      } else {
        std::snprintf(buf, sizeof buf, "  %s = mjz_depth + 1;\n",
                      D(I.dst).c_str());
      }
      put(buf);
      break;
    case K::Call: {
      std::string as{};
      for (size_t k = 0; k < I.args.size(); ++k)
        as += k ? ", " + V(I.args[k]) : V(I.args[k]);
      std::snprintf(buf, sizeof buf, "  %s = mjz_f%u(%s);\n", D(I.dst).c_str(),
                    (unsigned)I.c, as.c_str());
      put(buf);
      break;
    }
    case K::Ret:
      if (multi_fn)
        put("  MJZ_RET(" + V(I.a) + ");\n");
      else // main has no Ret; this is defensive
        put("  return " + V(I.a) + ";\n");
      break;
    case K::Br:
    case K::Cbr:
      break; // the terminator policies own these
    case K::Phi:
      break;
    }
  }

  // =====================================================================
  // THE FLAT BODY — the pre-structuring emitter, verbatim (the fallback)
  // =====================================================================
  void run_flat() {
    const std::vector<char> refd = mark_referenced_blocks(fn, P);
    for (uint32_t b : P.order) {
      if (refd[b]) {
        std::snprintf(buf, sizeof buf, "L%u:;\n", (unsigned)b);
        s += buf;
      }
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
        const Instr &I = fn.code[i];
        if (P.dead[i] || elide[i])
          continue;
        if (I.k == K::Br) {
          maybe_comment(i);
          if (I.t != P.next[b]) { // else: fall through
            std::snprintf(buf, sizeof buf, "  goto L%u;\n", (unsigned)I.t);
            s += buf;
          }
          continue;
        }
        if (I.k == K::Cbr) {
          maybe_comment(i);
          if (I.a < nv && P.kc[I.a]) { // constant condition
            uint32_t tgt = (P.kv[I.a] != 0) ? I.t : I.f;
            if (tgt != P.next[b]) {
              std::snprintf(buf, sizeof buf, "  goto L%u;\n", (unsigned)tgt);
              s += buf;
            }
            continue;
          }
          PosNeg pn = branch_texts(i);
          if (I.f == P.next[b]) { // false arm falls through
            std::snprintf(buf, sizeof buf, "  if %s goto L%u;\n",
                          pn.pos.c_str(), (unsigned)I.t);
            s += buf;
          } else if (I.t == P.next[b]) { // true arm falls through: negated
            std::snprintf(buf, sizeof buf, "  if %s goto L%u;\n",
                          pn.neg.c_str(), (unsigned)I.f);
            s += buf;
          } else {
            std::snprintf(buf, sizeof buf, "  if %s goto L%u;\n",
                          pn.pos.c_str(), (unsigned)I.t);
            s += buf;
            std::snprintf(buf, sizeof buf, "  goto L%u;\n", (unsigned)I.f);
            s += buf;
          }
          continue;
        }
        emit_instr(i);
      }
    }
  }

  // =====================================================================
  // THE STRUCTURED WALK
  // =====================================================================
  // THE WALK DISCIPLINE. Constructs (if/else, while, do-while, for(;;))
  // emit synchronously: by the time one returns, its whole member set is
  // placed, so the enclosing walk only ever meets placed blocks. Every
  // construct's set is bounded by the current walk's mask (an arm or a
  // loop region inside it) -- nothing outside the walk is ever touched.
  // Every walk scans P.order
  // in layout order and emits its still-undone members; a block's
  // textual fallthrough is the walk's next pending member (or the walk's
  // `cont` when it runs out). Any construct that cannot prove its shape
  // exactly leaves the block to the plain path (label + instrs + a
  // routed terminator); any routing the text cannot express (a jump
  // whose target never receives a label) fails the whole pass and the
  // flat body re-runs.
  StructPlan SP{};
  std::vector<char> done_{}, need_lb{}, have_lb{};
  struct LoopCtx {
    uint32_t header{}; // continue target (the loop's restart)
    uint32_t after{};  // break target (the block after the construct)
  };
  std::vector<LoopCtx> ctxs{};

  uint32_t term_of(uint32_t b) const { return fn.blocks[b].end - 1; }
  const Instr &term(uint32_t b) const { return fn.code[term_of(b)]; }

  // the block the text falls to after position `from` in walk `S`
  uint32_t fall_of(const std::vector<char> &S, uint32_t from, uint32_t cont) {
    for (uint32_t q = from + 1; q < P.order.size(); ++q) {
      const uint32_t x = P.order[q];
      if (x < S.size() && S[x] && !done_[x])
        return x;
    }
    return cont;
  }
  // same, skipping a construct's own claimed set (the text AFTER it)
  uint32_t after_of(const std::vector<char> &S, uint32_t from,
                    const std::vector<char> &own, uint32_t cont) {
    for (uint32_t q = from + 1; q < P.order.size(); ++q) {
      const uint32_t x = P.order[q];
      if (x < S.size() && S[x] && !done_[x] && !own[x])
        return x;
    }
    return cont;
  }

  void emit_label(uint32_t b) {
    if (!need_lb[b] || have_lb[b])
      return;
    std::snprintf(buf, sizeof buf, "L%u:;\n", (unsigned)b);
    s += buf;
    have_lb[b] = 1;
  }

  // the jump-statement text for a branch arm ("" = T == fall: no text).
  // break/continue bind the INNERMOST loop only; everything else is a
  // labeled goto (the label prints wherever the target emits).
  bool arm_stmt(uint32_t T, uint32_t fall, std::string &out) {
    if (T == fall) {
      out.clear();
      return true;
    }
    if (!ctxs.empty() && T == ctxs.back().header) {
      out = "continue;";
      return true;
    }
    if (!ctxs.empty() && T == ctxs.back().after) {
      out = "break;";
      return true;
    }
    if (T == NONE || T >= fn.nblocks())
      return false;
    if (done_[T] && !have_lb[T])
      return false; // backward jump, target already past: unlabelable
    need_lb[T] = 1;
    std::snprintf(buf, sizeof buf, "goto L%u;", (unsigned)T);
    out = buf;
    return true;
  }

  // one routed jump (a Br, a static Cbr target, a construct exit)
  bool route1(uint32_t T, uint32_t fall) {
    if (T == fall)
      return true;
    std::string txt{};
    if (!arm_stmt(T, fall, txt))
      return false;
    if (txt.empty())
      return true;
    put("  " + txt + "\n");
    return true;
  }

  // "emits no text": Phi/dead/elided instrs, and Copies whose dst shares
  // the source's slot (the coalesced self-assignment the Copy arm skips)
  bool emits_nothing(uint32_t i) {
    const Instr &X = fn.code[i];
    return X.k == K::Phi || P.dead[i] || elide[i] ||
           (X.k == K::Copy && D(X.dst) == V(X.a));
  }

  // emit a block's non-terminator instrs ([begin, stop))
  void emit_body(uint32_t b, uint32_t stop) {
    for (uint32_t i = fn.blocks[b].begin; i < stop; ++i) {
      if (P.dead[i] || elide[i] || fn.code[i].k == K::Phi)
        continue;
      emit_instr(i);
    }
  }

  // a plain block: label, instrs, and its terminator routed as jumps.
  bool emit_plain(uint32_t b, const std::vector<char> &S, uint32_t cont,
                  bool no_term) {
    emit_label(b);
    done_[b] = 1; // the fall computation below must skip b itself
    if (fn.blocks[b].begin >= fn.blocks[b].end)
      return true; // defensive: an empty block has no text
    const uint32_t ti = term_of(b);
    const Instr &T = fn.code[ti];
    const bool has_term = !no_term && (T.k == K::Br || T.k == K::Cbr ||
                                       T.k == K::Ret || T.k == K::Exit);
    emit_body(b, has_term || no_term ? ti : ti + 1);
    if (!has_term)
      return true; // the term printed above, or a defensive fallthrough
    if (T.k == K::Ret || T.k == K::Exit) {
      emit_instr(ti);
      return true;
    }
    if (T.k == K::Br) {
      maybe_comment(ti);
      return route1(T.t, fall_of(S, SP.pos[b], cont));
    }
    if (T.a < nv && P.kc[T.a]) { // constant condition: a static Br
      maybe_comment(ti);
      return route1(P.kv[T.a] != 0 ? T.t : T.f, fall_of(S, SP.pos[b], cont));
    }
    const uint32_t fall = fall_of(S, SP.pos[b], cont);
    const PosNeg pn = branch_texts(ti);
    maybe_comment(ti);
    if (T.f == fall) // false arm falls through
      return emit_if_line(pn.pos, T.t, fall);
    if (T.t == fall) // true arm falls through: negated
      return emit_if_line(pn.neg, T.f, fall);
    std::string a1{}, a2{};
    if (!arm_stmt(T.t, fall, a1))
      return false;
    if (!arm_stmt(T.f, fall, a2))
      return false;
    put("  if " + pn.pos + " " + a1 + "\n");
    put("  else " + a2 + "\n");
    return true;
  }

  // `if (COND) <routed arm>;` (the non-fallthrough arm only)
  bool emit_if_line(const std::string &cond, uint32_t arm, uint32_t fall) {
    std::string a{};
    if (!arm_stmt(arm, fall, a))
      return false;
    if (a.empty())
      return true;
    put("  if " + cond + " " + a + "\n");
    return true;
  }

  // the text that follows a construct owning `own` (the fall for the
  // IMPLICIT arm -- the empty else of a then-only if, the deleted branch
  // of a dead diamond -- must land exactly there, so it is verified,
  // never assumed)
  uint32_t after_of_own(const std::vector<char> &S, uint32_t b,
                        const std::vector<char> &own, uint32_t cont) {
    return after_of(S, SP.pos[b], own, cont);
  }

  // forward reachability that never enters `j` (an if-arm region: the
  // join bounds it) nor any ENCLOSING loop header (the wrap-around
  // barrier: a jump back to the loop's restart is the loop's own edge,
  // not part of this arm)
  void reach_avoid(std::vector<char> &mask, uint32_t start, uint32_t j,
                   const std::vector<char> &bar) {
    if (start == j || start == NONE || start >= fn.nblocks() || bar[start])
      return;
    std::vector<uint32_t> stack{start};
    mask[start] = 1;
    while (!stack.empty()) {
      const uint32_t x = stack.back();
      stack.pop_back();
      for (uint32_t y : {fn.succ0(x), fn.succ1(x)}) {
        if (y == NONE || y >= fn.nblocks() || y == j || mask[y] || bar[y])
          continue;
        mask[y] = 1;
        stack.push_back(y);
      }
    }
  }

  // THE WALK: emit the still-undone members of S in layout order.
  // `cont` = where the text continues when S runs out; `skip` = a block
  // whose terminator a construct already consumed (emitted term-less);
  // `ban` = a loop header whose construct is already in flight (the
  // do-while/for walks keep the header in their set -- without the ban
  // they would re-enter try_loop on it forever).
  // A construct's verdict: 0 = no match (fall to plain), 1 = emitted,
  // 2 = FATAL -- it already wrote half its text, so the caller may NOT
  // fall back to plain emission on top of it; the failure propagates
  // all the way out and the whole structured pass re-runs flat.
  bool walk(const std::vector<char> &S, uint32_t cont, uint32_t skip,
            uint32_t ban = NONE, uint32_t first = NONE) {
    // one member's full treatment (empty/skip/loop/if/plain); shared
    // by the layout loop and the entry-first pre-step below.
    auto member = [&](uint32_t b) -> bool {
      if (fn.blocks[b].begin >= fn.blocks[b].end) {
        done_[b] = 1; // no text, no terminator: placed by fiat
        return true;
      }
      if (b == skip) { // a construct consumed this block's terminator
        return emit_plain(b, S, cont, true);
      }
      if (SP.is_header(b) && b != ban) {
        const int r = try_loop(b, S, cont);
        if (r == 2)
          return false; // fatal: the construct half-emitted
        if (r == 1)
          return true;
      }
      const Instr &T = term(b);
      if (T.k == K::Cbr && !(T.a < nv && P.kc[T.a])) {
        const int r = try_if(b, S, cont);
        if (r == 2)
          return false; // fatal: the construct half-emitted
        if (r == 1)
          return true;
      }
      return emit_plain(b, S, cont, false);
    };
    // the entry-first pre-step: an if-arm's head emits before the
    // layout order -- the trace layout chains the TAKEN arm's blocks
    // and can leave the other arm's entry late in the order, which
    // would otherwise print a backward goto as the arm's entry text
    // (the entry block silent, its jump the arm's first statement).
    if (first != NONE && first < S.size() && S[first] && !done_[first] &&
        fn.blocks[first].begin < fn.blocks[first].end)
      if (!member(first))
        return false;
    for (uint32_t p = 0; p < P.order.size(); ++p) {
      const uint32_t b = P.order[p];
      if (b == first)
        continue;
      if (!S[b] || done_[b])
        continue;
      if (!member(b))
        return false;
    }
    return true;
  }

  // ---- the if/else construct ----------------------------------------------
  // The guard's Cbr arms form two regions bounded by the immediate
  // post-dominator (the join): everything reachable from the arm
  // without entering the join. Both regions must sit inside the current
  // walk, be disjoint, and not wrap around to the guard itself; then
  // the construct is exact — the arms fall out to the join (or jump).
  int try_if(uint32_t b, const std::vector<char> &S, uint32_t cont) {
    const uint32_t ti = term_of(b);
    const Instr &C = fn.code[ti];
    if (C.t == C.f || C.t == NONE || C.f == NONE)
      return 0; // both arms one target: a Br, not an if
    const uint32_t j = b < SP.pdom.size() ? SP.pdom[b] : NONE;
    const uint32_t nb = fn.nblocks();
    // ---- the TERMINAL-ARM form without a join ---------------------------
    // A branch whose arms both leave for good (every path returns or
    // stays inside an arm) has pdom NONE — the bail further down used
    // to kill the terminal ladder for exactly its own shape (the
    // taildup'd both-arms-return guards: `if (c) { ...return... }`
    // needs no join, that IS its point). The floods ride the loop
    // barriers only, and the other arm must be the walk's next member
    // so the text falls straight into it.
    if (j == NONE) {
      std::vector<char> bar0(nb, 0);
      for (const LoopCtx &c : ctxs)
        bar0[c.header] = 1;
      std::vector<char> ts0(nb, 0), es0(nb, 0);
      reach_avoid(ts0, C.t, NONE, bar0);
      reach_avoid(es0, C.f, NONE, bar0);
      auto terminal = [&](const std::vector<char> &m) -> bool {
        if (m[b])
          return false;
        bool any = false;
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x]) {
            any = true;
            if (!S[x] || done_[x])
              return false; // the arm leaves this walk
            for (uint32_t y : {fn.succ0(x), fn.succ1(x)})
              if (y != NONE && y < nb && !m[y])
                return false; // an edge leaves the arm
          }
        return any; // an empty arm is NOT terminal (it is nothing)
      };
      auto cont_after = [&](const std::vector<char> &m) -> uint32_t {
        std::vector<char> own(nb, 0);
        own[b] = 1;
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x])
            own[x] = 1;
        return after_of(S, SP.pos[b], own, cont);
      };
      if (terminal(ts0) && cont_after(ts0) == C.f) {
        const PosNeg pn = branch_texts(ti);
        emit_label(b);
        done_[b] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + pn.pos + " {\n");
        ++ind;
        if (!walk(ts0, cont, NONE, NONE, C.t))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      }
      if (terminal(es0) && cont_after(es0) == C.t) {
        const PosNeg pn = branch_texts(ti);
        emit_label(b);
        done_[b] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + pn.neg + " {\n");
        ++ind;
        if (!walk(es0, cont, NONE, NONE, C.f))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      }
    }
    // ---- the SHORT-CIRCUIT recovery ( the || / && lowerings ) -----------
    // `A || B` lowers to cbr A ? merge : testB with testB: cbr B ?
    // merge : rest — the merge is reachable from BOTH guards' true
    // arms, so the plain diamond's arm floods overlap and the ladder
    // below bails on exactly the short-circuit shape. The composite is
    // exact: control reaches the merge iff A || B, the rest iff both
    // are false — `if ((A) || (B)) { merge region } else { rest
    // region }` — and the second guard's own text is nothing (its
    // fused compare rides the branch spelling; any live text in its
    // body would have to run between the two operand evaluations, and
    // there is no between). The && mirror shares the false side:
    // cbr A ? testB : skip with testB: cbr B ? body : skip —
    // `if ((A) && (B)) { body region } else { skip region }`. When
    // the join IS the second guard (its pdom was the consumed test),
    // the composite is the terminal flavor: the floods ride the loop
    // barriers only and the after-gate does not apply. A region may
    // reach past this walk's set only through blocks that belong to
    // NO loop (the loop-body walks stop at their members; the exit
    // path past a guard chain is exactly such a block — claiming it
    // inside the braces is the loop's own exit, `return` closes it).
    {
      // the loop membership census: a block in ANY cleaned loop row
      std::vector<char> in_loop(nb, 0);
      for (uint32_t h = 0; h < SP.loops.node_count(); ++h)
        for (ulen x : SP.loops.range()[h])
          in_loop[(uint32_t)x] = 1;
      auto short_circuit = [&](bool and_v) -> int {
        const uint32_t shared = and_v ? C.f : C.t; // the shared side
        const uint32_t e = and_v ? C.t : C.f;      // the second guard
        if (e == NONE || e >= nb || e == b || e == shared)
          return 0;
        if (!S[e] || done_[e] || need_lb[e])
          return 0; // not this walk's to consume (or a jump target)
        const uint32_t ei = term_of(e);
        const Instr &EC = fn.code[ei];
        if (EC.k != K::Cbr || (EC.a < nv && P.kc[EC.a]))
          return 0; // not a live second test
        if ((and_v ? EC.f : EC.t) != shared)
          return 0; // the target is not shared: not this lowering
        const uint32_t other = and_v ? EC.t : EC.f;
        if (other == NONE || other >= nb || other == shared || other == b)
          return 0;
        for (uint32_t i = fn.blocks[e].begin; i + 1 < fn.blocks[e].end; ++i)
          if (!emits_nothing(i))
            return 0; // live text between the operand evaluations
        std::vector<char> bar2(nb, 0);
        for (const LoopCtx &c : ctxs)
          bar2[c.header] = 1;
        const uint32_t jj = (j == e) ? NONE : j;
        if (jj != NONE)
          bar2[jj] = 1;
        if (bar2[shared] || bar2[other])
          return 0;
        std::vector<char> ts2(nb, 0), es2(nb, 0);
        reach_avoid(ts2, and_v ? other : shared, jj, bar2);
        reach_avoid(es2, and_v ? shared : other, jj, bar2);
        bool any_t = false, any_e = false;
        for (uint32_t x = 0; x < nb; ++x) {
          if (ts2[x] || es2[x]) {
            if ((ts2[x] && es2[x]) || done_[x] || x == b || x == e)
              return 0; // overlap / placed / the consumed guards
            if (!S[x] && in_loop[x])
              return 0; // a foreign loop's block: not ours to claim
            if (ts2[x])
              any_t = true;
            if (es2[x])
              any_e = true;
          }
        }
        if (!any_t || !any_e)
          return 0; // an empty region is the plain ladder's business
        std::vector<char> own(nb, 0);
        own[b] = 1;
        own[e] = 1;
        for (uint32_t x = 0; x < nb; ++x)
          if (ts2[x] || es2[x])
            own[x] = 1;
        if (jj != NONE && after_of_own(S, b, own, cont) != jj)
          return 0; // the join flavor must fall to the join
        const uint32_t after = after_of(S, SP.pos[b], own, cont);
        const PosNeg p1 = branch_texts(ti);
        const PosNeg p2 = branch_texts(ei);
        const std::string cond = and_v ? ("(" + p1.pos + " && " + p2.pos + ")")
                                       : ("(" + p1.pos + " || " + p2.pos + ")");
        emit_label(b);
        done_[b] = 1;
        done_[e] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + cond + " {\n");
        ++ind;
        if (!walk(ts2, after, NONE, NONE, and_v ? other : shared))
          return 2;
        --ind;
        put("  } else {\n");
        ++ind;
        if (!walk(es2, after, NONE, NONE, and_v ? shared : other))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      };
      const int r_or = short_circuit(false);
      if (r_or)
        return r_or;
      const int r_and = short_circuit(true);
      if (r_and)
        return r_and;
    }
    if (j == NONE || j == b)
      return 0; // the arms never re-join (or self-join)
    std::vector<char> bar(nb, 0);
    bar[j] = 1;
    for (const LoopCtx &c : ctxs) // the wrap-around barriers
      bar[c.header] = 1;
    std::vector<char> ts(nb, 0), es(nb, 0);
    reach_avoid(ts, C.t, j, bar);
    reach_avoid(es, C.f, j, bar);
    bool any_t = false, any_e = false, ov_any = false;
    for (uint32_t x = 0; x < nb; ++x) {
      if (ts[x] && (!S[x] || done_[x]))
        return 0; // the arm leaves this walk (or is already placed)
      if (es[x] && (!S[x] || done_[x]))
        return 0;
      if (ts[x] && es[x])
        ov_any = true; // the arms re-converge before the join
      if (ts[x])
        any_t = true;
      if (es[x])
        any_e = true;
    }
    if (ts[b] || es[b])
      return 0; // a wrap-around made the guard its own successor
    if (!any_t && !any_e)
      return 0; // both arms jump straight to the join
    // ---- the SHARED-SUFFIX CUT -------------------------------------------
    // Overlapping arms whose overlap is a common continuation: both
    // arms flow into the same region before the join (the join sits
    // deeper than the split — the guard chains the taildup pass
    // fused). Cut both floods at the shared blocks and emit the
    // diamond over the CUT parts — `if (COND) { part1 } else { part2 }`
    // — the shared region is not claimed: it stays the walk's own next
    // members and the arms' edges into it route as falls/gotos, exactly
    // the flat path's discipline. Exactness needs the parts disjoint
    // (by the cut), inside this walk, and free of CROSS edges (a part1
    // block jumping into part2 would need an arm-to-arm goto — the
    // shape the plain ladder refuses on principle).
    if (ov_any) {
      std::vector<char> tc(nb, 0), ec(nb, 0);
      bool ok = true, any_tc = false, any_ec = false;
      uint32_t ov_count = 0, part_count = 0;
      for (uint32_t x = 0; x < nb && ok; ++x) {
        if (ts[x] && es[x]) {
          ++ov_count; // the shared continuation: not ours to claim
          continue;
        }
        if (ts[x] || es[x]) {
          if (x == b) {
            ok = false;
            break;
          }
          ++part_count;
          if (ts[x]) {
            tc[x] = 1;
            any_tc = true;
          }
          if (es[x]) {
            ec[x] = 1;
            any_ec = true;
          }
        }
      }
      // the size gate: the cut is a win when the shared continuation
      // dominates the exclusive parts — a small join-pair overlap (the
      // taildup'd maxalt tails the inner ladder structures as its own
      // diamond arms) must stay INSIDE the arms, where the plain
      // refusal below sends the guard to a one-goto plain emission and
      // the inner diamond comes out clean.
      ok = ok && ov_count >= part_count;
      for (uint32_t x = 0; x < nb && ok; ++x) {
        if (!tc[x] && !ec[x])
          continue;
        for (uint32_t y : {fn.succ0(x), fn.succ1(x)}) {
          if (y == NONE || y >= nb)
            continue;
          if ((tc[x] && ec[y]) || (ec[x] && tc[y])) {
            ok = false; // a cross edge between the parts
            break;
          }
        }
      }
      if (ok && any_tc && any_ec) {
        std::vector<char> own(nb, 0);
        own[b] = 1;
        for (uint32_t x = 0; x < nb; ++x)
          if (tc[x] || ec[x])
            own[x] = 1;
        const uint32_t after = after_of(S, SP.pos[b], own, cont);
        const PosNeg pn = branch_texts(ti);
        emit_label(b);
        done_[b] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + pn.pos + " {\n");
        ++ind;
        if (!walk(tc, after, NONE, NONE, C.t))
          return 2;
        --ind;
        put("  } else {\n");
        ++ind;
        if (!walk(ec, after, NONE, NONE, C.f))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      }
      return 0; // the overlap is not a clean shared suffix
    }
    // ---- the SILENT-ARM ladder -------------------------------------------
    // an arm is SILENT when none of its members can emit text: every
    // body instr is dead/phi/elided/a self-copy and the terminator an
    // unconditional Br ( the short-circuit merge , the empty body block
    // , the materialized empty else of a then-only if -- `if (A && B)
    // {}` leaves all three in the destroyed CFG ). Entering a silent
    // arm is a fall-through to the join: the arm cannot observably
    // execute. ( A live Copy never qualifies -- phi resolution copies
    // ride the arm blocks , and emits_nothing keeps them text . )
    auto arm_silent = [&](const std::vector<char> &m) -> bool {
      for (uint32_t x = 0; x < nb; ++x) {
        if (!m[x])
          continue;
        if (fn.blocks[x].begin >= fn.blocks[x].end)
          continue; // placed by fiat: no text ever
        for (uint32_t i = fn.blocks[x].begin; i + 1 < fn.blocks[x].end; ++i)
          if (!emits_nothing(i))
            return false;
        if (fn.code[fn.blocks[x].end - 1].k != K::Br)
          return false; // a live branch shape ( Cbr/Ret/Exit ) stays
      }
      return true;
    };
    // BOTH arms silent: the branch is not code ( the dead diamond 's
    // general case -- the arms carry no text and route to the join ,
    // the guard 's reads are pure ) . Emit the guard 's body ( the
    // condition materialization ) and the labels of the members some
    // routed edge still enters -- the && left operand 's goto to the
    // merge , the label that used to squat inside the else 's braces --
    // and swallow the rest : `if (A && B) {}` becomes the two operand
    // evaluations plus a bare labeled merge .
    if (arm_silent(ts) && arm_silent(es)) {
      std::vector<char> own(nb, 0);
      own[b] = 1;
      for (uint32_t x = 0; x < nb; ++x)
        if (ts[x] || es[x])
          own[x] = 1;
      if (after_of_own(S, b, own, cont) != j)
        return 0; // the fall-through lands elsewhere: keep the branch
      // kept: the goto-entered members plus wherever a kept Br lands
      // ( they print after the construct as bare labeled falls ,
      // routed by emit_plain exactly as they were nested )
      std::vector<char> keep(nb, 0);
      for (bool grew = true; grew;) {
        grew = false;
        for (uint32_t x = 0; x < nb; ++x)
          if (own[x] && x != b && !keep[x] && need_lb[x]) {
            keep[x] = 1;
            grew = true;
          }
        for (uint32_t x = 0; x < nb; ++x)
          if (own[x] && x != b && keep[x] &&
              fn.blocks[x].begin < fn.blocks[x].end) {
            const uint32_t t = fn.code[fn.blocks[x].end - 1].t; // a Br
            if (t < nb && own[t] && t != b && !keep[t]) {
              keep[t] = 1;
              grew = true;
            }
          }
      }
      emit_label(b);
      done_[b] = 1;
      for (uint32_t x = 0; x < nb; ++x)
        if (own[x] && x != b)
          done_[x] = 1;
      emit_body(b, ti);
      maybe_comment(ti);
      for (uint32_t q = 0; q < P.order.size(); ++q) {
        const uint32_t x = P.order[q];
        if (x < nb && keep[x] && !have_lb[x])
          if (!emit_plain(x, S, cont, false))
            return 2; // fatal: the kept labels already began
      }
      return 1;
    }
    // the terminal-arm if: one arm never comes back (every path inside
    // it returns or stays -- the tce-dispatch guards: `if (sel) goto
    // next; MJZ_RET(k);`) and the OTHER arm is the walk's next member.
    // Then the join does not exist and none is needed: `if (COND) {
    // ...returning arm... }` and the text falls straight into the other
    // arm, exactly the CFG's other edge.
    {
      auto terminal = [&](const std::vector<char> &m) -> bool {
        if (m[b])
          return false;
        bool any = false;
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x]) {
            any = true;
            if (!S[x] || done_[x])
              return false; // the arm leaves this walk
            for (uint32_t y : {fn.succ0(x), fn.succ1(x)})
              if (y != NONE && y < nb && !m[y])
                return false; // an edge leaves the arm
          }
        return any; // an empty arm is NOT terminal (it is nothing)
      };
      // the terminal arms are join-bounded too when a join exists: the
      // arm's reach stops at j exactly like the diamond arms (an arm
      // that starts AT the join is empty -- not terminal)
      std::vector<char> ts0(nb, 0), es0(nb, 0);
      reach_avoid(ts0, C.t, j, bar);
      reach_avoid(es0, C.f, j, bar);
      auto cont_after = [&](const std::vector<char> &m) -> uint32_t {
        std::vector<char> own(nb, 0);
        own[b] = 1;
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x])
            own[x] = 1;
        return after_of(S, SP.pos[b], own, cont);
      };
      if (terminal(ts0) && cont_after(ts0) == C.f) {
        const PosNeg pn = branch_texts(ti);
        done_[b] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + pn.pos + " {\n");
        ++ind;
        if (!walk(ts0, cont, NONE, NONE, C.t))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      }
      if (terminal(es0) && cont_after(es0) == C.t) {
        const PosNeg pn = branch_texts(ti);
        done_[b] = 1;
        emit_body(b, ti);
        maybe_comment(ti);
        put("  if " + pn.neg + " {\n");
        ++ind;
        if (!walk(es0, cont, NONE, NONE, C.f))
          return 2;
        --ind;
        put("  }\n");
        return 1;
      }
    }
    // the construct's set (claimed implicitly: it emits synchronously)
    std::vector<char> own(nb, 0);
    own[b] = 1;
    for (uint32_t x = 0; x < nb; ++x)
      if (ts[x] || es[x])
        own[x] = 1;
    const uint32_t after = after_of(S, SP.pos[b], own, cont);
    // one live arm + one SILENT arm: the silent arm's braces drop ( a
    // then-only if 's materialized empty else , the short-circuit merge
    // behind a live branch ) -- the arm 's text never existed and its
    // branch edge is a fall-through to the join
    const bool drop_ts = any_t && arm_silent(ts);
    const bool drop_es = any_e && arm_silent(es);
    // the IMPLICIT/DROPPED-arm continuation gates run BEFORE a single
    // line is written: a then-only if falls to the join when its
    // condition is false, and that fall is only valid if the join is
    // exactly the construct's next text (a bail here must leave
    // nothing behind)
    if (drop_ts || drop_es || !any_t || !any_e) {
      if (after_of_own(S, b, own, cont) != j)
        return 0;
    }
    // swallow the dropped arm now ( the live arm 's fall computation
    // must not stop inside a swallowed block ) . Kept: the goto-entered
    // members plus wherever a kept Br lands -- they print after the
    // construct as bare labeled falls , routed as they were nested .
    std::vector<char> keep(nb, 0);
    if (drop_ts || drop_es) {
      const std::vector<char> &m = drop_ts ? ts : es;
      for (bool grew = true; grew;) {
        grew = false;
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x] && !keep[x] && need_lb[x]) {
            keep[x] = 1;
            grew = true;
          }
        for (uint32_t x = 0; x < nb; ++x)
          if (m[x] && keep[x] && fn.blocks[x].begin < fn.blocks[x].end) {
            const uint32_t t = fn.code[fn.blocks[x].end - 1].t; // a Br
            if (t < nb && m[t] && !keep[t]) {
              keep[t] = 1;
              grew = true;
            }
          }
      }
      for (uint32_t x = 0; x < nb; ++x)
        if (m[x])
          done_[x] = 1;
    }
    const PosNeg pn = branch_texts(ti);
    emit_label(b);
    done_[b] = 1;
    emit_body(b, ti);
    maybe_comment(ti);
    if (drop_ts) { // the silent then-arm: `if (!COND) { live else }`
      put("  if " + pn.neg + " {\n");
      ++ind;
      if (!walk(es, after, NONE, NONE, C.f))
        return 2;
      --ind;
      put("  }\n");
    } else if (drop_es || !any_e) { // `if (COND) { live then }`
      put("  if " + pn.pos + " {\n");
      ++ind;
      if (!walk(ts, after, NONE, NONE, C.t))
        return 2;
      --ind;
      put("  }\n");
    } else if (any_t) { // both arms live: the full diamond
      put("  if " + pn.pos + " {\n");
      ++ind;
      if (!walk(ts, after, NONE, NONE, C.t))
        return 2;
      --ind;
      put("  } else {\n");
      ++ind;
      if (!walk(es, after, NONE, NONE, C.f))
        return 2;
      --ind;
      put("  }\n");
    } else { // the live else only: `if (!COND) { live else }`
      put("  if " + pn.neg + " {\n");
      ++ind;
      if (!walk(es, after, NONE, NONE, C.f))
        return 2;
      --ind;
      put("  }\n");
    }
    if (drop_ts || drop_es) { // the swallowed arm's kept members
      for (uint32_t q = 0; q < P.order.size(); ++q) {
        const uint32_t x = P.order[q];
        if (x < nb && keep[x] && !have_lb[x])
          if (!emit_plain(x, S, cont, false))
            return 2; // fatal: the kept labels already began
      }
    }
    return 1;
  }

  // ---- the loop constructs --------------------------------------------------
  // THE LADDER (first match wins; each form is exact-text for its shape):
  //   L3 `do {...} while (c);`   the rotated loop: the test closes the
  //       HEADER (its Cbr's stay arm is the dead latch, the leave arm
  //       exits), the latch contributes no code. Iteration = the
  //       header's leading instrs then the test — exactly the CFG.
  //   L2 `do {...} while (c);`   the bottom-tested loop: the single back
  //       edge closes the LATCH (its Cbr's repeat arm), the latch is
  //       the last member in layout order. Iteration = members then the
  //       test.
  //   L1 `while (c) {...}`       the clean top-test: the header holds
  //       nothing but the (fused-away) test, so testing first is the
  //       same program — the CFG re-runs the header per back edge, the
  //       while re-tests per iteration, and with no leading instrs the
  //       two coincide. Back edges map to continue (the re-test).
  //   L4 `for (;;) {h...; if(!c) break/goto; ...}`  the guarded loop
  //       with a LIVE header: its instrs must run before the test, so
  //       the guard becomes the body's first statement.
  //   L6 `for (;;) {...}`       the unguarded loop: an unconditional
  //       back edge (or internal-only header branch), the last one
  //       consumed as the loop-back, the rest continue.
  // Anything else leaves the header to the plain path (labels + gotos).
  int try_loop(uint32_t h, const std::vector<char> &S, uint32_t cont) {
    const uint32_t nb = fn.nblocks();
    std::vector<char> L(nb, 0);
    for (ulen x : SP.loops.range()[h])
      L[(uint32_t)x] = 1;
    // G0: the loop must fit inside this walk, be unplaced, open at its
    // first layout position, and not already be a goto target
    if (need_lb[h])
      return 0;
    uint32_t maxp = 0;
    for (uint32_t x = 0; x < nb; ++x) {
      if (!L[x])
        continue;
      if (!S[x] || (x != h && done_[x]))
        return 0;
      if (SP.pos[x] == NONE || SP.pos[x] < SP.pos[h])
        return 0;
      maxp = std::max(maxp, SP.pos[x]);
    }
    const uint32_t ti = term_of(h);
    const Instr &TH = fn.code[ti];
    if (TH.k == K::Cbr && (TH.t == NONE || TH.f == NONE))
      return 0;
    // the back edges: L-members with an edge into the header
    uint32_t u = NONE, nback = 0;
    for (uint32_t x = 0; x < nb; ++x) {
      if (!L[x] || x == h || fn.blocks[x].begin >= fn.blocks[x].end)
        continue;
      const Instr &X = term(x);
      if ((X.k == K::Br && X.t == h) ||
          (X.k == K::Cbr && (X.t == h || X.f == h))) {
        ++nback;
        u = x;
      }
    }
    auto leading_dead = [&](uint32_t x) {
      for (uint32_t i = fn.blocks[x].begin; i + 1 < fn.blocks[x].end; ++i)
        if (!emits_nothing(i))
          return false;
      return true;
    };
    auto body_mask = [&](std::vector<char> &m) {
      m.assign(nb, 0);
      for (uint32_t x = 0; x < nb; ++x)
        m[x] = (char)(L[x] && x != h);
    };
    // ---- L3: rotated (dead latch, test at the header's end) ----------
    if (nback == 1 && TH.k == K::Cbr && leading_dead(u) &&
        (TH.t == u || TH.f == u)) {
      const uint32_t e = TH.t == u ? TH.f : TH.t;
      if (e != h && e != NONE && !L[e]) {
        const uint32_t after = after_of(S, SP.pos[h], L, cont);
        const PosNeg pn = branch_texts(ti);
        ctxs.push_back({h, after});
        maybe_comment(ti);
        put("  do {\n");
        ++ind;
        std::vector<char> body(nb, 0);
        for (uint32_t x = 0; x < nb; ++x)
          body[x] = (char)(L[x] && x != u); // keep h, drop the dead latch
        done_[u] = 1;
        if (!walk(body, h, h))
          return 2;
        --ind;
        put("  } while " + std::string(TH.t == u ? pn.pos : pn.neg) + ";\n");
        ctxs.pop_back();
        return route1(e, after) ? 1 : 2;
      }
    }
    // ---- L2: bottom-tested (the back edge closes the latch) ----------
    if (nback == 1 && u != NONE && term(u).k == K::Cbr) {
      const Instr &TU = term(u);
      if ((TU.t == h || TU.f == h) && SP.pos[u] == maxp) {
        const uint32_t e = TU.t == h ? TU.f : TU.t;
        if (e != h && e != NONE && !L[e]) {
          const uint32_t after = after_of(S, SP.pos[h], L, cont);
          const PosNeg pn = branch_texts(term_of(u));
          ctxs.push_back({h, after});
          maybe_comment(ti);
          put("  do {\n");
          ++ind;
          if (!walk(L, h, u, h))
            return 2;
          --ind;
          put("  } while " + std::string(TU.t == h ? pn.pos : pn.neg) + ";\n");
          ctxs.pop_back();
          return route1(e, after) ? 1 : 2;
        }
      }
    }
    // ---- L1 / L4: the guarded header (one arm stays, one leaves) -----
    if (TH.k == K::Cbr && TH.t != NONE && TH.f != NONE &&
        !L[TH.t] != !L[TH.f]) {
      const uint32_t stay = L[TH.t] ? TH.t : TH.f; // the in-loop arm
      const uint32_t e = L[TH.t] ? TH.f : TH.t;    // the leave arm
      uint32_t bm = NONE; // the body's first layout member
      for (uint32_t x = 0; x < nb; ++x)
        if (L[x] && x != h && (bm == NONE || SP.pos[x] < SP.pos[bm]))
          bm = x;
      if (stay != h && bm == stay) {
        const uint32_t after = after_of(S, SP.pos[h], L, cont);
        const PosNeg pn = branch_texts(ti);
        std::vector<char> body{};
        body_mask(body);
        if (leading_dead(h)) {
          // L1 while: nothing precedes the test, so the while IS the
          // header's Cbr — the CFG's per-back-edge re-entry and the
          // while's re-test are the same evaluation
          ctxs.push_back({h, after});
          maybe_comment(ti);
          put("  while " + std::string(TH.t == stay ? pn.pos : pn.neg) +
              " {\n");
          done_[h] = 1; // the header IS the while line: placed by fiat
          ++ind;
          if (!walk(body, h, NONE))
            return 2;
          --ind;
          put("  }\n");
          ctxs.pop_back();
          return route1(e, after) ? 1 : 2;
        }
        // L4 for(;;) + guard-break: the header's live instrs run first,
        // the guard becomes the body's opening statement
        ctxs.push_back({h, after});
        maybe_comment(ti);
        put("  for (;;) {\n");
        ++ind;
        emit_body(h, ti);
        done_[h] = 1;
        std::string a{};
        if (!arm_stmt(e, NONE, a) || a.empty())
          return 2;
        put("  if " + std::string(TH.t == stay ? pn.neg : pn.pos) + " " + a +
            "\n");
        if (!walk(body, h, NONE))
          return 2;
        --ind;
        put("  }\n");
        ctxs.pop_back();
        return 1;
      }
    }
    // ---- L6: for (;;) — the catch-all. No shape fit, so the loop
    // restarts map to `continue` (the for re-enters at its top = the
    // header), the exits to break/goto, and the body walks in layout
    // order with the header first -- exact for every remaining shape
    // (multi-back-edge loops, internal-branch headers, unguarded loops)
    {
      const uint32_t after = after_of(S, SP.pos[h], L, cont);
      ctxs.push_back({h, after});
      maybe_comment(ti);
      put("  for (;;) {\n");
      ++ind;
      if (!walk(L, h, NONE, h))
        return 2;
      --ind;
      put("  }\n");
      ctxs.pop_back();
      return 1;
    }
  }

  // the structured entry point (emit_c_fn falls back to run_flat on
  // false: every block placed AND every goto target labeled)
  bool walk_structured() {
    const uint32_t nb = fn.nblocks();
    SP = make_struct_plan(fn, P);
    done_.assign(nb, 0);
    need_lb.assign(nb, 0);
    have_lb.assign(nb, 0);
    ctxs.clear();
    ind = 1;
    if (P.order.empty())
      return true;
    // labels for the backward jumps, precomputed like the flat path's
    // mark_referenced_blocks: any edge to an EARLIER block that is not a
    // loop's own back edge (those route as continue) can only be a goto,
    // and a goto to an already-emitted block needs its label then and
    // there -- so the mask must be known before the walk starts.
    // THE ENGINE'S ADDITION: an edge on the SESE removed list
    // (SP.goto0/goto1 -- the engine's irreducible + cross rounds)
    // demands its label even when the target IS a header: a removed
    // edge into a loop header is a second entry, not the loop's own
    // restart, so it routes as a jump to the target's label (the
    // construct either provides it or the audit below falls back
    // flat -- never a misroute)
    for (uint32_t x : P.order) {
      for (int arm = 0; arm < 2; ++arm) {
        const uint32_t y = arm ? fn.succ1(x) : fn.succ0(x);
        if (y == NONE || y >= nb || SP.pos[y] == NONE)
          continue;
        const bool gone = (arm ? SP.goto1[x] : SP.goto0[x]) != 0;
        if (SP.pos[y] < SP.pos[x] && (!SP.is_header(y) || gone))
          need_lb[y] = 1;
      }
    }
    std::vector<char> all(nb, 0);
    for (uint32_t b : P.order)
      all[b] = 1;
    if (!walk(all, NONE, NONE))
      return false;
    for (uint32_t b : P.order) {
      if (!done_[b])
        return false; // a block the walk could not place
      if (need_lb[b] && !have_lb[b])
        return false; // a jump into a construct's middle
    }
    return true;
  }
};

// THE LABEL SWEEP -- two unobservable-text peepholes over the finished
// structured body :
//   1. a goto whose target label is the very next line ( only
//      whitespace/comment lines between ) is a fall-through in
//      disguise -- the back-pushed merges route to joins the walk
//      emits one step later ( `L3:; goto L4; L4:;` ) ; dropping the
//      jump can then orphan the label ,
//   2. a label line no remaining `goto L<id>;` text references is
//      unobservable C -- the structured walk's backward-edge seeding
//      is conservative ( it labels every join a layout-backward Br
//      MIGHT jump to , before knowing the shapes will elide most of
//      those Br 's as arm fall-throughs ) , so dropped jumps and
//      elided arms leave label noise .
// ( the flat path needs neither -- its refd mask mirrors its own
//   elision rules exactly ) .
static void sweep_unused_labels(std::string &s, size_t from) {
  const auto trimmed = [&](size_t ln, size_t e) -> std::string_view {
    while (ln < e && (s[ln] == ' ' || s[ln] == '\t'))
      ++ln;
    while (e > ln && (s[e - 1] == ' ' || s[e - 1] == '\t' ||
                      s[e - 1] == '\r' || s[e - 1] == '\n'))
      --e;
    return std::string_view(s).substr(ln, e - ln);
  };
  // the label id a jump line targets , NONE for non-jumps
  const auto jump_target = [&](std::string_view t) -> uint32_t {
    size_t g = t.find("goto L");
    if (g == std::string_view::npos)
      return NONE;
    g += 6;
    uint32_t id = 0;
    bool any = false;
    while (g < t.size() && t[g] >= '0' && t[g] <= '9') {
      id = id * 10 + uint32_t(t[g] - '0');
      ++g;
      any = true;
    }
    if (!any || g >= t.size() || t[g] != ';')
      return NONE; // not the line's own terminating jump
    for (size_t k = g + 1; k < t.size(); ++k)
      if (t[k] != ' ') // trailing junk: a compound line stays
        return NONE;
    return id;
  };
  // the id of a bare label line ( `L<digits>:;` ) , NONE otherwise
  const auto label_id = [&](std::string_view t) -> uint32_t {
    if (t.size() < 4 || t[0] != 'L')
      return NONE;
    size_t q = 1;
    uint32_t id = 0;
    while (q < t.size() && t[q] >= '0' && t[q] <= '9') {
      id = id * 10 + uint32_t(t[q] - '0');
      ++q;
    }
    if (q + 2 != t.size() || t[q] != ':' || t[q + 1] != ';')
      return NONE;
    return id;
  };
  // line starts : collect once , rebuild twice
  std::vector<size_t> ls{};
  for (size_t ln = from; ln <= s.size();) {
    ls.push_back(ln);
    size_t e = s.find('\n', ln);
    if (e == std::string::npos)
      break;
    ln = e + 1;
  }
  const auto line_end = [&](size_t k) -> size_t {
    return k + 1 < ls.size() ? ls[k + 1] : s.size();
  };
  // phase 1 : drop every jump whose target label is the next line
  // ( skipping blank/comment lines , and closing braces -- the jump is
  // the last statement of its block , so falling out of the braces
  // reaches exactly the next statement : a ` goto L20 ; } L20 :; ` is
  // a fall-through in disguise , the back-pushed arm merges leave one
  // behind every structured diamond )
  std::vector<char> drop(ls.size(), 0);
  for (size_t k = 0; k + 1 < ls.size(); ++k) {
    const uint32_t id = jump_target(trimmed(ls[k], line_end(k)));
    if (id == NONE)
      continue;
    for (size_t m = k + 1; m < ls.size(); ++m) {
      const std::string_view t = trimmed(ls[m], line_end(m));
      if (t.empty()) {
        if (m + 1 >= ls.size())
          break;
        continue;
      }
      if (t.front() == '/' && t.size() > 1 && t[1] == '*') // comment
        continue;
      bool only_closes = !t.empty();
      for (char ch : t)
        if (ch != '}') {
          only_closes = false;
          break;
        }
      if (only_closes)
        continue; // the fall-through passes the brace(s)
      if (label_id(t) == id)
        drop[k] = 1; // the jump falls through to its own target
      break;
    }
  }
  // phase 2 : drop every label line nothing jumps to
  std::vector<uint32_t> refd{};
  for (size_t k = 0; k < ls.size(); ++k) {
    if (drop[k])
      continue;
    const uint32_t id = jump_target(trimmed(ls[k], line_end(k)));
    if (id != NONE)
      refd.push_back(id);
  }
  for (size_t k = 0; k < ls.size(); ++k) {
    if (drop[k])
      continue;
    const uint32_t id = label_id(trimmed(ls[k], line_end(k)));
    if (id == NONE)
      continue;
    bool hit = false;
    for (uint32_t r : refd)
      if (r == id) {
        hit = true;
        break;
      }
    if (!hit)
      drop[k] = 1;
  }
  if (std::find(drop.begin(), drop.end(), 1) == drop.end())
    return; // nothing to do : the common case stays untouched
  std::string out{};
  out.reserve(s.size());
  out.append(s, 0, from); // the signature/banner/declarations stay whole
  for (size_t k = 0; k < ls.size(); ++k) {
    if (drop[k])
      continue;
    out.append(s, ls[k], line_end(k) - ls[k]);
  }
  s = std::move(out);
}

MJZ_EMIT_FN std::string emit_c_fn(const Fn &fn, uint32_t fidx, bool is_main,
                                  bool multi_fn, const SrcMap &SM,
                                  std::string_view fname,
                                  bool plain = false) {
  EmitPlan P = make_emit_plan(fn);
  CEmit E(fn, P, SM);
  E.is_main = is_main;
  E.multi_fn = multi_fn;
  E.build_tables();
  std::string &s = E.s;
  char buf[192];
  // signature (non-main: parameters are the first vregs, v0..vP-1)
  if (is_main) {
    s += "int main(void) {\n";
  } else {
    s += "static int64_t mjz_f" + std::to_string(fidx) + "(";
    for (uint32_t p = 0; p < fn.nparams; ++p)
      s += p ? ", int64_t " + E.D(p) : "int64_t " + E.D(p);
    s += ") {\n";
    if (multi_fn)
      s += "  if (++mjz_depth > 512) { printf(\"TRAP\\n\"); exit(1); }\n";
  }
  // ---- source-location banner: which source lines this fn came from ----
  append_source_range_banner(s, fn, SM, is_main, fname, "  /* ", " */\n");
  // declarations: every slot WRITTEN by a non-dead instruction needs one
  // (written-but-unread slots still exist: e.g. a kept-for-trap Alloc whose
  // handle is never used). Read-only slots cannot exist post-SSA.
  // No initializers: SSA dominance (+ the explicit `Const 0` materialization
  // of undef phi args during destruction) guarantees every slot is written
  // before any read on every path — the same property the asm backend has
  // relied on since it skipped slot zero-init. C compilers at -O2 can now
  // keep these in registers.
  {
    const uint32_t ns = slot_count(fn);
    std::vector<char> written(ns, 0);
    for (uint32_t b : P.order)
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
        if (P.dead[i])
          continue;
        uint32_t dst = fn.code[i].dst;
        if (dst != NONE && dst < E.nv)
          written[slot_id(fn, dst)] = 1;
      }
    for (uint32_t sl = fn.nparams; sl < ns; ++sl) {
      if (!written[sl])
        continue;
      std::snprintf(buf, sizeof buf, "  int64_t %s;\n", E.SN(sl).c_str());
      s += buf;
    }
  }
  for (size_t k = 0; k < fn.stk_arrays.size(); ++k) { // local arrays
    std::snprintf(buf, sizeof buf, "  int64_t mjz_s%u[%lld];\n",
                  (unsigned)fn.stk_arrays[k].root,
                  (long long)fn.stk_arrays[k].len);
    s += buf;
  }
  const size_t body_start = s.size();
  // ---- the body: structured first, the flat pre-structuring fallback ----
  // (--emit=c-plain asks for the flat face VERBATIM -- the labels-only
  // pre-structuring emitter, the differential partner of the structured
  // walk and the reference spelling of every construct the structurer
  // claims to be exact-text for)
  if (plain) {
    E.run_flat();
  } else if (!E.walk_structured()) {
    s.resize(body_start);
    E.last_src = NONE;
    E.last_instr = NONE;
    E.saw_exit = false;
    E.ind = 1;
    E.run_flat();
  } else { // the seeding's unreferenced labels are unobservable: drop them
    sweep_unused_labels(s, body_start);
  }
  // did the LAST emitted instr end in a Ret? then control can never fall
  // off the end of the function and the safety epilogue is dead text
  const bool ends_ret =
      E.last_instr != NONE && fn.code[E.last_instr].k == K::Ret;
  if (is_main)
    s += E.saw_exit ? "}\n" : "  return 0;\n}\n";
  else if (ends_ret)
    s += "}\n"; // every emitted path returned: nothing can fall through
  else          // unreachable-fallthrough safety for non-void fns
    s += "  --mjz_depth; return 0;\n}\n";
  return s;
}

// whole-program C: shared helpers, prototypes (mutual recursion is legal),
// callee bodies first, then main.
MJZ_EMIT_FN std::string emit_c(const std::vector<Fn> &fns,
                               const std::vector<std::string_view> &names,
                               std::string_view src, bool plain){
  (void)names;
  std::string s{};
  SrcMap SM{src};
  bool use_arr = false, use_in = false, use_stk = false;
  auto stk_arr_of = [](const Fn &fn, uint32_t v) -> int {
    for (size_t k = 0; k < fn.stk_arrays.size(); ++k)
      for (uint32_t u : fn.stk_arrays[k].vregs)
        if (u == v)
          return (int)k;
    return -1;
  };
  for (const Fn &fn : fns) {
    if (!fn.stk_arrays.empty())
      use_stk = true;
    for (const Instr &I : fn.code) {
      const uint32_t nv = fn.nvars + (uint32_t)fn.version_base.size();
      if (I.k == K::Alloc) {
        if (I.dst < nv && stk_arr_of(fn, I.dst) >= 0)
          continue; // stack
        use_arr = true;
      } else if (I.k == K::Load || I.k == K::Store || I.k == K::Len) {
        if (I.a < nv && stk_arr_of(fn, I.a) >= 0)
          continue; // stack
        use_arr = true;
      } else if (I.k == K::Input)
        use_in = true;
    }
  }
  const bool multi = fns.size() > 1;
  s += "/* generated by minijz */\n";
  s += "#include <stdio.h>\n#include <stdint.h>\n";
  s += "#include <stdlib.h>\n"; // exit(): div/mod traps can fire anywhere,
  //                              including single-fn programs without arrays
  if (use_stk)
    s += "#include <string.h>\n"; // memset()
  if (use_arr) {
    // bump arena, bit-identical to the interpreters/VM/asm backends:
    // handle = index of first element; len[] is 0 for non-handles
    s += "#define MJZ_ARENA_CAP 2097152\n";
    s += "static int64_t mjz_arena[MJZ_ARENA_CAP + 1];\n";
    s += "static int64_t mjz_alen[MJZ_ARENA_CAP + 1];\n";
    s += "static int64_t mjz_atop = 0;\n";
    s += "static int64_t mjz_alloc(int64_t n) {\n";
    s += "  if (n < 0 || n > MJZ_ARENA_CAP ||\n";
    s += "      mjz_atop > MJZ_ARENA_CAP - n) { printf(\"TRAP\\n\"); exit(1); "
         "}\n";
    s += "  int64_t h = mjz_atop;\n";
    s += "  mjz_atop += n;\n";
    s += "  mjz_alen[h] = n;\n";
    s += "  return h;\n";
    s += "}\n";
    s += "static int64_t mjz_len(int64_t h) {\n";
    s += "  if (h < 0 || h > MJZ_ARENA_CAP) return 0;\n";
    s += "  return mjz_alen[h];\n";
    s += "}\n";
    s += "static int64_t mjz_load(int64_t h, int64_t i) {\n";
    s += "  if (i < 0 || i >= mjz_len(h)) { printf(\"TRAP\\n\"); exit(1); }\n";
    s += "  return mjz_arena[h + i];\n";
    s += "}\n";
    s += "static void mjz_store(int64_t h, int64_t i, int64_t v) {\n";
    s += "  if (i < 0 || i >= mjz_len(h)) { printf(\"TRAP\\n\"); exit(1); }\n";
    s += "  mjz_arena[h + i] = v;\n";
    s += "}\n";
  }
  if (use_in) {
    s += "static int64_t mjz_input(void) {\n";
    s += "  long long v = 0;\n";
    s += "  if (scanf(\"%lld\", &v) != 1) return 0;\n"; // EOF/parse fail -> 0
    s += "  return (int64_t)v;\n";
    s += "}\n";
  }
  s += "\n";

  if (multi) {
    s += "static int64_t mjz_depth = 0;\n";
    s += "#define MJZ_RET(x) do { --mjz_depth; "
         "return (int64_t)(x); } while (0)\n";
  }
  s += "\n";
  for (uint32_t f = 1; f < fns.size(); ++f) { // prototypes first
    const Fn &fn = fns[f];
    const bool ra = !fn.slot_of.empty();
    s += "static int64_t mjz_f" + std::to_string(f) + "(";
    for (uint32_t p = 0; p < fn.nparams; ++p) {
      char pb[32];
      if (ra)
        std::snprintf(pb, sizeof pb, "r%u", (unsigned)slot_id(fn, p));
      else
        std::snprintf(pb, sizeof pb, "v%u", (unsigned)p);
      s += p ? ", int64_t " + std::string(pb) : "int64_t " + std::string(pb);
    }
    s += ");\n";
  }
  if (fns.size() > 1)
    s += "\n";
  for (uint32_t f = 1; f < fns.size(); ++f) // callees first, main last
    s += emit_c_fn(fns[f], f, false, multi, SM,
                   f < names.size() ? names[f] : std::string_view{}, plain);
  s += emit_c_fn(fns[0], 0, true, multi, SM,
                 names.empty() ? std::string_view{} : names[0], plain);
  return s;
}

#undef MJZ_EMIT_FN
