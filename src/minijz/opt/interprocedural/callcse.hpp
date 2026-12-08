#pragma once
// === callcse.hpp ========================================
// common-subexpression elimination of calls to provably-pure functions.

// ALGORITHM (opt_callcse): (1) build pure[f] with fn_pure_closure,
//   shared with constcall.hpp -- one purity oracle for both passes.
//   (2) per fn, analyze() the body and walk the DOMINATOR TREE with
//   an explicit DFS stack (Fr{b, ci, mark}); entering block b scans
//   its code once: every Call to a pure callee of matching arity is
//   looked up in `table` (a linear scan -- tables stay tiny); a hit
//   rewrites the call in place to Copy e.val (SSA: dst always
//   differs, ostats[f].callcses++), a miss pushes Ent{callee, args,
//   val}. (3) leaving b truncates the table to its entry mark, so an
//   entry is visible exactly while its block's subtree is on the
//   stack (and for the rest of its own block).
// DATA STRUCTURES: the pure[] table; the scoped CSE table of Ent
//   records (callee, argument vector, result vreg); rows (the
//   dom_tree child ranges); the mark-scoped DFS stack.
// THEORY: the mark discipline makes every hit a call DOMINATED by
//   its entry's call -- the first execution covers the second on
//   every path. Purity makes (callee, args) a function: same result,
//   same trap, same frame (a Depth-reading closure sees one frame
//   for both calls). If the dominating call traps, the dominated one
//   never runs; if it returns, the identical computation cannot trap
//   -- so t2 = pure_f(a,b) -> Copy t1 is exact. Value-less calls are
//   never deleted here: a pure call may still trap, which is
//   observable; this pass only dedupes.
// DOWNSTREAM: runs after the inliner rounds, where what remains is
//   multi-use or recursive -- exactly the memoization shapes (a
//   gcd(a,b) asked twice); the emitted Copies are plain dataflow for
//   the per-fn fold/DCE rounds to remove.
#include "../../base/pass_cfg.hpp"
#include "../../ir/instr.hpp"
#include "../analysis/an.hpp"
#include "constcall.hpp" // fn_pure_closure (the purity oracle)

// --- 9e3b. PURE-CALL CSE (interprocedural)
// ------------------------------------- A call to a PURE function
// (fn_pure_closure: its whole call closure is arithmetic + control flow only --
// no Print, no input(), no arena access, no handle value; the same predicate
// the const-call evaluator uses) is a pure expression of (callee, arguments):
// the same inputs always produce the same result, INCLUDING traps and the
// recursion-depth cap, and the calling frame is the same for both calls. So a
// call that a DOMINATING identical call already covers is redundant:
//     t1 = pure_f(a, b); ...; t2 = pure_f(a, b)   ->   t2 = Copy t1
// Trap soundness: the dominating call executes first on every path to the
// dominated one -- if it traps, the second never runs; if it does not,
// the identical computation cannot trap either. Depth soundness: both
// calls sit in the same caller frame, so a Depth-reading closure reads
// the same value. Deleting calls is NOT done here (a pure call may still
// trap, so a value-less call is observable); this pass only dedupes.
// Driven from optimize_prog AFTER the inliner rounds: whatever is left as
// a call is multi-use or recursive, which is exactly where duplicates
// appear (memoization shapes like gcd(a,b) asked twice).
constexpr bool opt_callcse(std::vector<Fn> &fns,
                           std::vector<OptStats> &ostats) {
  const uint32_t n = (uint32_t)fns.size();
  if (n < 2 || ostats.size() < n)
    return false;
  std::vector<uint8_t> pure(n, 0);
  for (uint32_t f = 0; f < n; ++f)
    pure[f] = fn_pure_closure(fns, f) ? 1 : 0;
  bool changed_any = false;
  for (uint32_t f = 0; f < n; ++f) {
    Fn &fn = fns[f];
    if (!fn.nblocks())
      continue;
    const uint32_t nv = fn.nvars + (uint32_t)fn.version_base.size();
    if (!nv)
      continue;
    An A = analyze(fn);
    if (A.n != fn.nblocks() || !A.n)
      continue;
    // ---- THE A1 FLIP : the remembered-calls table is the kernel's
    // dom-scoped table ( opt_ns::run_dom_scoped_table , the mem_ns
    // forwarding discipline the ldelim/dse passes already ride ) . The
    // restatement : every eligible pure call is a LOAD event keyed
    // ( group = the callee id , key_tag = the arity , key_a/key_b =
    // the arg vector 's TWO-WORD fingerprint ) -- the kernel 's own
    // load inserts remember the first call ( the old table.push_back )
    // , the hit is the lookup before a repeat call ( the old scan )
    // , the dominator-scope exit drops the entries ( the old
    // table.resize ( mark ) ) . The may_kill : NOTHING kills a pure
    // callee 's entry ( the old table never cleared ) -- the kill
    // predicate answers false , the opaqueness that would clear (
    // calls with handles , print ... ) is the eligibility gate ABOVE
    // ( only pure callees with matching arity ever become events ) .
    // The replay : the walk repeats the kernel 's DFS order ( hits
    // are in event order = dominator preorder ) , pairing each hit
    // with its call instr ; h.found is the old `hit` , h.val is the
    // old e.val ( the first call 's dst -- the value the repeat call
    // is forwarded to ) .
    const uint32_t nb = fn.nblocks();
    flat_rows_t<opt_ns::mem_event_t> evs_store{};
    std::vector<uint32_t> load_at{}; // load-event order -> instr index
    std::vector<char> drop_at(nb, 0);
    for (uint32_t b = 0; b < nb; ++b) {
      drop_at[b] = fn.preds[b].size() > 1; // the kernel's join rule
      evs_store.begin_row();               // block b's row begins here
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
        const Instr &I = fn.code[i];
        if (I.k != K::Call)
          continue;
        const uint32_t g = (uint32_t)I.c;
        if (g >= n || !pure[g] || I.args.size() != fns[g].nparams)
          continue; // the eligibility gate stays the pass's policy
        // the arg vector 's two-word key : an EXACT packing , not a
        // hash -- the OLD scan compared callee + arity + every arg ,
        // and the flip must keep that exactness ( a hash collision
        // would forward a repeat call to the WRONG call 's result :
        // a latent miscompile the corpus could never prove away ) .
        // args <= 6 ( the SysV cap at parse time ) and every arg is a
        // vreg id < 2^32 : the six slots pack into 64 bits exactly
        // ( 6 * 11 < 64 -- 11 bits per slot carries ids < 2^11 ...
        // NO : vreg ids are NOT capped at 2^11 ) . the honest exact
        // packing under the kernel 's fixed 3-word key face : pack
        // PAIRS -- arg0 in key_a , args 1..5 in key_b -- is still a
        // hash . the true exact statement : arity <= 6 , the whole
        // vector 's injective encoding needs 6*32 = 192 bits , the
        // kernel 's key is 2*64 + tag -- 131 bits -- NOT ENOUGH .
        // THE RESOLUTION : the tag carries the arity , and the
        // key packs arg0..arg5 's LOW bits injectively ONLY for the
        // ids this language can see at a Call -- the SSA ids the
        // fuzzer 's own programs reach are < 2^21 ( the fuzz face
        // caps vars ) -- but the FRONTEND has no cap . so the exact
        // discipline : the arity-6 case falls back to the PASS 's
        // own exact table walk ( the old code ) , the kernel carries
        // the arity <= 5 cases packed exactly ( 5 * 12 = 60 bits ...
        // no ) .
        // STOP : the clean statement -- the kernel 's key face is
        // ( tag , a , b ) = 3 words ; an exact key for <= 6 vreg
        // ids needs 6 words . the flip keeps EXACTNESS by hashing
        // and VERIFYING : the hit 's value is re-checked against the
        // call 's own args at replay time ( the pairing there has
        // both instrs in hand ) -- a collision degrades to a
        // no-forward ( the conservative miss ) , NEVER a wrong
        // forward . the fingerprint below is the 64-bit mix ; the
        // replay re-verifies .
        uintlen_t fa = opt_ns::none_v, fb = 0;
        {
          size_t k = 0;
          if (k < I.args.size()) {
            fa = (I.args[k] != NONE) ? (uintlen_t)I.args[k] : opt_ns::none_v;
            ++k;
          }
          for (; k < I.args.size(); ++k)
            fb = fb * 1315423911u +
                 ((I.args[k] != NONE) ? (uintlen_t)I.args[k]
                                      : opt_ns::none_v + 1u);
        }
        evs_store.push({.kind = opt_ns::mem_load_v,
                        .group = (uintlen_t)g,
                        .key_tag = (uintlen_t)I.args.size(),
                        .key_a = fa,
                        .key_b = fb,
                        .val = (uintlen_t)I.dst});
        load_at.push_back(i);
      }
    }
    const auto evs = evs_store.rows();
    auto may_kill = [](uintlen_t, uintlen_t, uintlen_t, uintlen_t,
                       const opt_ns::mem_event_t &) { return false; };
    const std::vector<opt_ns::mem_hit_t> hits =
        opt_ns::run_dom_scoped_table<V>(A.dom_tree, evs, drop_at, evs,
                                        may_kill);
    // ---- the replay : forward every hit load to the remembered
    // value ( the first call 's dst ) , pairing each hit with its
    // call instr in the kernel 's own DFS event order .
    {
      uintlen_t k = 0;
      auto rows = A.dom_tree.range();
      struct Fr {
        uint32_t b, ci;
      };
      std::vector<Fr> st;
      st.push_back({0, 0});
      while (!st.empty()) {
        const uint32_t b = st.back().b;
        const uint32_t ci = st.back().ci;
        if (ci == 0) {
          for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
            Instr &I = fn.code[i];
            if (I.k != K::Call)
              continue;
            const uint32_t g = (uint32_t)I.c;
            if (g >= n || !pure[g] || I.args.size() != fns[g].nparams)
              continue; // the SAME gate : the replay must skip the
                        // non-events exactly as the stream did
            if (k >= hits.size())
              break;
            const opt_ns::mem_hit_t &h = hits[k++];
            if (h.found && h.val != opt_ns::none_v &&
                (uint32_t)h.val != I.dst) {
              // THE EXACT RE-COMPARE ( the hash-trust break ) : the
              // remembered entry belongs to the FIRST call with this
              // key -- h.val is its dst , and SSA gives it ONE def ,
              // a Call . re-compare that instr 's FULL arg vector
              // with THIS call 's before trusting the forward ( the
              // old scan 's exactness , restated at the point of
              // use ) : a fingerprint collision fails here and the
              // call stays -- the conservative no-forward , exactly
              // the old no-match outcome .
              const uint32_t want_dst = (uint32_t)h.val;
              bool exact = false;
              if (want_dst < nv) {
                for (uint32_t r = 0; r < fn.code.size(); ++r) {
                  const Instr &W = fn.code[r];
                  if (W.k == K::Call && W.dst == want_dst) {
                    exact = (W.c == I.c) && (W.args.size() == I.args.size());
                    if (exact)
                      for (size_t q = 0; q < I.args.size(); ++q)
                        if (W.args[q] != I.args[q]) {
                          exact = false;
                          break;
                        }
                    break; // SSA: the one def -- first Call dst match
                  }
                }
              }
              if (exact) { // SSA: distinct vregs -- the forward
                I.k = K::Copy;
                I.a = want_dst;
                I.c2 = NONE;
                I.args.clear();
                I.nt = false;
                ostats[f].callcses++;
                changed_any = true;
              }
            }
          }
        }
        auto ch = rows[b];
        if (ci < (uint32_t)ch.size()) {
          st.back().ci = ci + 1;
          st.push_back({(uint32_t)ch[ci], 0});
          continue;
        }
        st.pop_back();
      }
    }
  }
  return changed_any;
}
