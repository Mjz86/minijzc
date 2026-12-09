# SUMMARY — checkpoint 45: the C backend's structure analysis (the
# while / do-while / for(;;) / if-else emitter, with the flat fallback)

The user's ask this session: comparing the emitted C against the
Ghidra decompilation of its own compiled binary — "can u make minijzc
do a better job st structuring its blocks". Delivered: the C backend
now STRUCTURES the destroyed CFG instead of flattening it to a
label/goto soup. The showcase sample (the digit-fold loop) went from

    if (0 >= r0) goto L5; ... L1:; body; if (r3 >= r0) goto L7;
    goto L1; L5:; ... L3:; ... L7:; r0 = r1; goto L3;

to the Ghidra shape:

    if (0 < r0) { inits; do { body } while ((r3 < r0)); tail
    } else { inits }
    prints...

and across the 37-file committed corpus the goto-label jumps drop
290 -> 159 (45%), with 79 structured constructs emitted (13 while,
17 do-while, 14 for(;;), 35 if-blocks). Every battery is green.

## 1. What shipped

* **back/structurize.hpp** (NEW): the structure analysis — the
  successor/CSR build, dominators (Lengauer-Tarjan) -> DFS intervals
  (the O(1) dominates), the natural-loop member rows per header, and
  the one part the SSA analysis never needed: immediate
  POST-dominators (every block with no successor roots the reversed
  CFG through a virtual exit, the same dominator kernel answers the
  if/join table). Everything from the same mjz_lib kernels an.hpp
  runs; nothing IR-shaped.
* **emit_c_impl.hpp** (rewritten around a CEmit struct): the shared
  tables/naming and the per-instruction printer are members so the
  structured walk and the flat fallback emit IDENTICAL instruction
  text. The body now runs THE STRUCTURED WALK first: constructs claim
  block sets and emit synchronously; every walk scans the layout in
  order and a block's textual fallthrough is the walk's next pending
  member. The shapes, each an EXACT-TEXT claim about control flow:
  - L3 `do..while` — the rotated loop (the test closes the header,
    the stay arm is the dead latch; "dead" includes the coalesced
    self-copy).
  - L2 `do..while` — the bottom-tested loop (the single back edge
    closes the latch, the latch is last in layout order).
  - L1 `while` — only when the header's pre-terminator instrs are
    all dead (testing first is then the same program; the fused
    compare is the only instr and it IS the branch text).
  - L4 `for(;;) { h..; if (!c) break/goto; }` — the guarded loop
    with a LIVE header (its instrs must run before the test).
  - L6 `for(;;)` — the catch-all: restart edges map to `continue`,
    exits to `break`/goto.
  - the if/else diamond — the arms are the forward reachability from
    each branch target bounded by the immediate post-dominator (the
    join) and the ENCLOSING loop headers (the wrap-around barrier);
  - the dead diamond — both arms one all-dead Br-to-the-join block
    (the unrolled-test shape): the branch is not code, nothing emits;
  - the terminal-arm if — one arm never comes back (the tce
    sel-dispatch guards, `if (sel) goto next; MJZ_RET(k);`): the
    other arm must be the construct's next text.
  Loop-exit and loop-restart edges map to `break` and `continue`
  (innermost only — that is what C can express); everything else
  keeps goto/label routing. Backward-in-layout goto targets get
  their labels precomputed (the flat path's mark_referenced_blocks
  discipline), excluding the loop back edges (those are continue).

## 2. The correctness spine (what the fuzzing proved)

Three miscompile classes were caught by the native gate
(--fuzz-native builds the .c at -O0/-O2 and byte-compares against
the oracle) and fixed before landing:

1. **The half-emitted construct**: a construct whose inner walk
   failed left its text half-out and the walk fell back to plain
   emission ON TOP of it (unbalanced braces, seed 625). Constructs
   now return a three-way verdict (0 no-match / 1 emitted / 2
   FATAL) and a fatal propagates all the way out — the whole fn
   re-runs flat.
2. **The re-entered header**: the do-while/for forms keep the
   header inside their walk set; the walk re-ran try_loop on it
   forever (stack overflow, seed 641). The walk takes a banned-
   header parameter for exactly those.
3. **The implicit fall**: any construct whose OTHER arm is empty
   (then-only ifs, dead diamonds) "falls out" to whatever text comes
   next — which is only valid if that text is the join, never the
   loop-back (seed 607's double print: the continuation gate sat
   AFTER the emission, bailed with the guard's text already out,
   and the walk re-emitted it). Every implicit-fall gate now runs
   BEFORE a single line is written; a bail leaves nothing behind.
   The same session fixed the terminal-arm reach (a join-bounded
   start that begins AT the join is empty — not terminal — the
   vacuous arm swallowed a loop exit, seed 641 again).

Also: fuzz_run.hpp's native gate now auto-saves its repro
(.mjz/.flags/.in) on a BUILD failure exactly like the differential
gate — the native-gate repros that found all three bugs needed it.

## 3. The batteries (all green, final tree)

units 6507/0; parity 146/146 byte-identical vs the pre-change
baseline (the committed corpus x 3 flag variants + the debugger
tours + --demo + the report); selftest 208/0 (demos + fuzz 200);
differential fuzz 1-300 and 301-600 0 mismatches; fuzz parity 1-300
OK (old vs new, modulo timing); THREE random-pass-config native
windows (601-700, 701-800, 801-900, 100 seeds each, C+asm at
-O0/-O2 against the oracle, tape and all) 0 mismatches after the
fixes; kernel fuzz 30000 seeds 0 failures; stress ALL PASS. The
committed examples/general.c + showcase.c artifacts are regenerated
(their old text predated the current vendored-String regalloc too —
the slot renumbering in the diff is that, the construct shapes are
this session).

## 4. The state of the trees (pre-loop; see 5 for the round)

minijzc: main at this session's commit on top of the author's
17a42af (unpushed, no credentials; the zip's .git carries it). The
vendored String clone at mjz_lib is origin/fix @ 53fd856 (the
author's re-land base — the API the current upstream compiles
against; the local String tip 5c71cc9 with the canon fixes RETIRES
collect_exit_edges and does NOT build this tree). String: fix at
5c71cc9 locally, NOT touched this session (the task was minijzc
only). This box is GCC-only (no cmake/clang): the multi-TU build
runs from the hand-rolled build/Makefile (-j1, the OOM trap), the
cx proofs were compile-checked in the single-TU form.

## 5. The step-loop round (the author landed WHILE we worked)

The post-commit fetch answered with TWO new upstream commits, both
incorporated:

* bcf2e4f: the task spec for this very work ("implement the
  structuring algo ... add it to the algo.md catalog with honesty,
  fuzz it ... detecting ifs ekses whiles do whiles irriducible
  gotoes fors") plus "use the latest fix branch as the lib" -- the
  vendored mjz_lib now rides origin/fix @ 33a7e42 (the canon
  re-faces: collect_exit_edges -> for_each_exit_edge with the CSR
  edge-id identity, refine_by_keys -> the scalar-key span face).
  The minijzc consumers were ported: loop_shape's loop_exit_target
  and unswitch_shape's exit sweep to the callback face (the
  (primary,X) pair skip became the arc's own id -- the degeneracy
  guard makes them the same); icf's class refinement went icf-LOCAL
  (the signatures are variable-length vectors and the kernel now
  takes SCALAR keys -- hashing a signature to one uint64 could
  collide two different signatures into one fold, an unsound
  merge; the local grouping is the same stable-sort
  rep-of-first-equal contract over the exact vectors); the fuzz
  kernels (exits, equi) and the unit tests ride the new contract
  with fresh oracles.
* 87d29e5: the REAL sample program -- examples/audit/aa13_cipher.mjz
  is "the thing i compiled to show" (the digit-stream Caesar; the
  session's reconstructed sample produced byte-identical emitted C).
  It structures exactly like the Ghidra reference: if (0 < r0) { do
  { ... } while (r3 < r0); } else { ... }.

The whole battery re-ran green on the merged tree (units 6507/0,
parity 146/146, selftest 208/0, fuzz 1-300 + 301-600 0, fuzz parity
1-300 OK, kernel fuzz 30000 0 -- now exercising the NEW kernel
oracles, stress ALL PASS, the native random window 601-700 0 with
100 C/asm builds).

## 6. Open threads

* The tce dispatch chains keep goto-exits for the shared tails
  (a jump into another construct's braces works but reads rough);
  a follow-up could give shared tails their own fall-through.
* The structurer bails whole-fn flat on any fatal — the rarer
  irreducible shapes pay for the whole function. Fine for now
  (correct output, just unstructured).
* The standing ckpt-44 threads (the s71 fuzz round, the author's
  next re-take, the both-arms-one-target cbr domain) unchanged.

## 6. The aa11 round ( the author 's 22e25b0 question , answered )

The author pushed our commits upstream and asked why aa11_collatz
still compiles to a label/goto soup -- " is the structurizer just for
1 source ??!! " . The answer : it was ONE unlabelable jump away from
structure . The OR-chain 's two guards share their arm entry ; the
first guard 's then-only if claimed it and emitted it inside its
braces ; the second guard 's plain branch then could not route into
that already-emitted text ( arm_stmt 's done-but-unlabeled bail -- a
forward-LAYOUT target never labeled by the prepass ) , the fatal
propagated , and the whole function fell back flat . Two try_if
gates fix it :
1. the OUTSIDE-ENTRY LABEL gate -- a claimed block entered from
   outside the construct must carry a label ( the emission order is
   not the layout order ) ;
2. the ARM-ENTRY POSITION gate ( the one the first gate exposed ) --
   an arm 's first layout member must be its own entry : the
   shared-tail pairs sit tail-before-head in the flat layout , so the
   arm walk would open on the wrong block ( the second and third
   seeds never updated -- caught by --run , all four backends
   compared ) .
aa11 now emits the for ( ;; ) with break / continue , the OR-chain
diamond and 18 real constructs ( 34 -> 30 gotos , the remainder the
shared tails ) ; the 47-file corpus drops 501 -> 299 gotos ( -40 % ) .
Batteries : units 6507/0 , parity 146/146 , selftest 208/0 ,
differential fuzz 1-300 0 , FOUR native random windows ( 601-1000 )
0 mismatches at -O0/-O2 C+asm vs the oracle , kernel fuzz 30000 0 ,
stress ALL PASS , fuzz parity 1-300 OK .
