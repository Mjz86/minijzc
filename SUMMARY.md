# SUMMARY -- the fix-tip realign round ( 2026-12-17 , the " realign
# minijzc with the latest fix br " ask : the vendor re-synced to String
# fix @ f9ce4fe , the consumer call sites riding the Dec-17 collect )

## The fix-tip realign round (2026-12-17)

The ask: "now realign minijzc with the latest fix br". The String fix
branch had moved twice past minijzc's vendor (the 3ccd54c-era): the
Dec-17 collect (idfscc.hpp REMOVED with its four faces reallocated
into idf.hpp + ssa.hpp; the idf/ssa ABI round -- the third unpack
forest REQUIRED at every face, the two-forest forwarding faces GONE;
the 20 kernel files MOVED to graph/opt/ under mjz::graph_ns::opt_ns)
and the secondary edgeless graph view round (zero_of_t renamed
zero_transform_of_t and moved to base.hpp, make_edgeless_view /
make_edgeless_view_of in csr.hpp) -- plus the author's u128 fix
(std::ranges::size results now cast to uintlen_t at every CSR seat)
at f9ce4fe. Delivered, all three consumer trees on ONE tip:

* THE VENDOR: main's nested clone at mjz_lib/ (gitignored, rides the
  archive) reset to f9ce4fe; lox's flat copy at src/mjz_lib/
  re-copied; qhi's clone at mjz_lib/ reset. The fresh-clone re-vendor
  stays the first task of a fresh box.
* MAIN's consumer realign, zero-breakage held: the 43 gns::-qualified
  reaches on the moved kernel families (matching/flow/cut/mst/euler/
  distances/biconnect/rmas, fuzz_graphs.hpp) re-seated
  opt_ns::-qualified -- the lib's opt_ns is the SAME namespace this
  compiler's own opt layer opens (opt_generic.hpp), so the moved
  kernels and the local ones are one family and the reach spelling
  matches the tree's existing opt_ns:: style. The phis family's
  REQUIRED third forest: ssa_generic's condensed ride, fuzz_kernels'
  differential seats (fz_phis, fz_rename) and the units TU's seven
  seats all pass the ABSENT unpack seat as
  gns::make_edgeless_view_of(def_forest) -- the secondary edgeless
  view (the non-owning zero-arc CSR, zero allocation): the pre-unpack
  behavior byte-identical, exactly the absent-seat spelling the view
  was built to serve. graph_lib.hpp's import comment re-anchored to
  the kernel family's new home; ssa_generic's stale idfscc.hpp refs
  re-seated to ssa.hpp (the faces' reallocated home).
* lox: the same three two-arg seats re-seated the same way (ssa.hpp's
  placement + units.cpp's condensed/plain pair) -- the lox IR has no
  unpack phis, the edgeless view is its absent seat.
* qhi: ZERO consumer changes -- the lang frontend already rides the
  two-range faces (calculate_phis_of_block(df, writes, unpacks)) and
  every other face it touches survived the collect unchanged.
* GATES (all against the vendored f9ce4fe; the long runners
  backgrounded per the author's f9ce4fe protocol line): main units
  6495/0, selftest 208/0, demo 206/0, --fuzz=100 0,
  --fuzz=100 --fuzz-cfg=random 0, --fuzz-kernels=8000 clean, the
  vendored-copy AES battery seed 42 x 3000 = 54,028 checks / 0 fails;
  lox units 46/0, corpus 10/0, the REPL smoke, the book's exit codes
  (64 unknown flag / 65 compile / 70 runtime / 0 clean); qhi --test
  57/0, --ltest 127/0, --lfuzz 5000 = 57,804 checks / 0 fails,
  --fuzz 400 = 2958/0, the REPL both faces + the file modes.
* THE STALE-BINARY TRAP fired once, as the lessons predicted: the
  lox/qhi hand-rolled Makefiles track NO vendor deps -- the first
  post-swap make answered "nothing to be done" with the old binaries;
  `make -f build/Makefile touch` + rebuild is the cure (the
  lessons.md entry already says exactly this).

# SUMMARY -- the idfscc round: the condensed phi placement (2026-12-12,
# the String pipeline round's minijzc ride)

## The idfscc round (2026-12-12, the String round's ride)

The String fix branch landed graph/idfscc.hpp (the author's collect of
the idf experiment: the DF-graph-condensed iterated-dominance-frontier
family, the priority queue dropped on the measured verdict that the
fifo already sits on the read lower bound) -- and its author asked
for the minijzc ride ("use idfscc in the minijzc"). Delivered: the
vendored mjz_lib re-synced to the String tip (the aggregate now
carries idfscc.hpp -- the lib's alllib.hpp registered it this round)
and ir/ssa_generic.hpp's calculate_phi_placements now rides
gns::calculate_blocks_of_phis_scc_condenced -- the cacon condensation
prepass ONCE per dominance-frontier graph, then per def row a single
-buffer fifo walk over the condensation dag: exactly the amortized
caller the idfscc verdict named (ONE prepass, MANY rows -- a compiler
places phis for every variable). The plain twin stays the String-side
oracle (the s87 fuzz round rides both as a differential). The
wrapper's count-then-fill policy (the var-ascending outer loop)
consumes the SET the condensed rows answer, so the emission rows come
out IDENTICAL -- the gates prove it: units 6495/0, selftest 208/0,
demo 206/0, --fuzz=100 and --fuzz-cfg=random windows clean,
--fuzz-kernels=8000 clean, and THE STRONG GATE (--fuzz=100
--fuzz-from=601 --fuzz-native=100 --fuzz-cfg=random) zero failures --
the native C+asm byte-compare against the oracle rides the condensed
path and answers bit-identically. (The build: the hand-rolled
build/Makefile at -j1 -- the box OOMs at -j4; the vendor clone at
mjz_lib/ is gitignored as always.)

# SUMMARY — checkpoint 45: the C backend's structure analysis (the
# while / do-while / for(;;) / if-else emitter, with the flat fallback)

## The goto-minimization round ( 2026-12-11 , fb112e3 + f5175aa 's ask )

The author pasted the emitted collatz audit C as the reference target
, removed it with " this upstream also has task of minimizing gotos
in emitted C " , and landed the Ghidra decompilation of the compiled
binary as the quality bar ( one do-while , a big if/else , a compound
exit test , six gotos left ) . Delivered , all in emit_c_impl.hpp 's
try_if ladder : THE SHORT-CIRCUIT RECOVERY ( the || / && lowerings --
the shared-merge composites the plain diamond always refused on the
arm overlap : ` if ( ( A ) || ( B ) ) { merge } else { rest } ` , the
second guard textless , the terminal flavor when the join IS the
consumed guard , loop-external blocks claimable past the walk 's set )
; THE TERMINAL-ARM FORM WITHOUT A JOIN ( the silent-arm round 's open
thread -- the pdom-NONE bail sat in front of the terminal ladder ,
killing it for exactly the both-arms-return shape it was written for )
; THE ENTRY-FIRST ARM WALKS ( the trace layout chains the taken arm
and left the other arm 's entry late -- a backward goto as the arm 's
entry text ; every if-arm walk now passes its head ) ; THE LABEL
SWEEP 's brace pass ( ` goto L20 ; } L20 :; ` is a fall-through in
disguise ) ; and THE SHARED-SUFFIX CUT with a size gate ( overlapping
arms whose overlap is a common continuation : cut at the shared
blocks , diamond over the parts , the shared region follows -- the
ungated cut also fires on small join pairs the inner ladder handles
better , so the overlap must dominate the parts ) . Numbers : the
collatz 34 -> 22 gotos ( 32 -> 20 labels , the guard ladder is now
the compound-test Ghidra shape ) , the 37-file corpus 159 -> 142
gotos / 128 -> 112 labels ( the gated cut vs no cut : 142 vs 150 ) .
Gates : units 6495/0 , selftest 208/0 , demo 206/0 , --fuzz=100
window 0 , --fuzz=100 --fuzz-cfg=random 0 , --fuzz-kernels=8000
clean , THE STRONG GATE --fuzz=100 --fuzz-from=601 --fuzz-native=100
--fuzz-cfg=random 0 failures . Open threads : the fused even/odd +
maxalt diamonds need region duplication ( the shared join pair ,
b12 's shape -- Ghidra duplicates it too ) ; the duplicated s-active
tests are taildup 's own artifact ( two tests of the same predicate ,
exactly like Ghidra 's output ) .

## The CLI round ( 2026-12-11 , 624b91c 's ask )

Delivered the two CLI options : ` --emit=c-plain ` ( the flat
pre-structuring .c face -- emit_c 's new plain parameter bypasses
walk_structured , the grammar gained c-plain , both artifact writes
thread the flag ) and ` --fuzz-c-emitter[=K] ` ( the differential
fuzz of the C emitter : both faces emitted , built at -O0/-O2 , run
on the tape , byte-compared against the oracle -- structured-only
failures pin structurer bugs , both-face failures pin plan bugs ;
repros auto-save like the native gate ; the selftest carries K=4 ) .
798e060 's Ghidra-O3 note logged as the next direction ( the O3
output 's clean maxalt tests = the coalesced phi copies -- the
regalloc coalescing and the emitter 's region duplication are the
two levers ) . Gates : units 6495/0 , selftest 208/0 , demo 206/0 ,
the fuzz windows clean , --fuzz=30 --fuzz-c-emitter=30 ( 120
face-builds ) 0 failures , the combined strong gate ( native 100 +
c-emitter 100 on random configs ) 0 failures .

## The vendor re-sync round ( 2026-12-11 , the short round )

The ask: pull both repos and test the new AES. Upstream ( the
author ) had landed the absorption + vendor-sync rounds himself (
main @ 26ab350 ); his String re-land moved the AES cipher to the
mjz_lib ROOT but dropped the file -- the String side restored
mjz_lib/aes.hpp ( the u128 block&ret face ) and THIS repo 's
gitignored vendored mjz_lib/ was rebuilt as the byte-mirror of that
restored tree . Gates on the vendor : the full cmake build green ,
units 6495/0 , selftest 208/0 , demo 206/0 , --fuzz=100 window 0
mismatches , --fuzz-kernels=8000 clean , the AES battery against
the vendored copy 18,028 checks 0 fails ( compile-time KATs both
word orders + the live OpenSSL differential + roundtrips ) . No
consumer-code changes ( the vendor rides the zip , docs only ) .
The collatz audit terminal the session opened with (
examples/audit/aa11_collatz.mjz : oracle 118 9232 305643 ==
compiled ) is the standing green state this round preserved .

---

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
