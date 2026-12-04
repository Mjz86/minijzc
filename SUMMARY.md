# SUMMARY — checkpoint 40: the lib's generic graph algos adopted, the
# local twins removed

The user's directive: "...AND TRY TO USE THE LIBS GENERIC ALGOS IN
GRAPH, and remove them from minijzc". One commit, one theme: every
algorithm the String fix branch ships that this repo also carried
locally now has exactly ONE home — the lib. Three provable swaps
landed (files and members deleted, consumers re-pointed, PARITY
BYTE-IDENTICAL across the whole battery), and the seven investigated
swaps that could NOT be proven identical are recorded below with the
reasons (the "TRY TO" part — the attempt is the record). The zip
protocol is unchanged (BOTH .git directories ride in the archive).

## 1. The three adopted twins (the local code is GONE)

* **graph/phis.hpp (DELETED, 93 lines)** — the pure Cytron phi
  placement. The lib's own graph/ssa.hpp (fix branch) ships the same
  relation: `calculate_blocks_of_phis` is the var-major form (the
  identical loop — IDF per def row, one row per var, the same
  reserves) and `calculate_phis_of_block` the block-major transpose
  (`.make_inv(df.node_count())` = the same forward-fill universe
  transpose, ascending var order, that the local
  calculate_inv_phi_placements hand-rolled). The output-identity
  proof: the lib takes the def rows as a basic_forest_t, so the
  IR policy wrapper (ir/ssa_generic.hpp) packs the vector-of-vectors
  def set ONCE into the CSR copy (rows and row order identical by
  construction) — the wrapper's two policy passes (the <2-defs skip,
  the >=2-pred-slot rule) read the FOREST's rows now. Consumers:
  an.hpp/mem2reg (via the wrapper, unchanged signatures), the kernel
  fuzz table's phis + rename components (now differentially fuzzing
  THE LIB's functions against the reference walks), unit test 16
  (re-pointed, same assertions). graph_lib.hpp drops the include;
  merge-patch 0002 drops its phis.hpp line; generic/README.md records
  the removal (taking the branch's phis.hpp at merge time would
  re-introduce the twin — do not).
* **opt/trivphi.hpp (DELETED, 55 lines)** — the trivial-phi pick.
  The lib's `calculate_trivial_phi_picked` (graph/ssa.hpp) is the
  identical pick rule (skip none/self, disagree -> none, arguments-
  first signature, uintlen_t(-1) == none_v). Consumers: dce's phi
  collapse, the fuzz table's trivphi component, unit test 17i — all
  re-pointed, same assertions.
* **opt/cfg.hpp's reachability flood (MEMBER DELETED; the file stays
  for the splice plan + region-uses-escape)** — the lib's
  graph/search.hpp BFS is the kernel now: `calculate_breadth_first_
  levels_no_parent` fills levels where level != 0 IS the mask. The
  compiler-side `opt_ns::calculate_reachable_mask` survives as a
  THIN ADAPTER in opt/opt_generic.hpp (the shared vocabulary home,
  included by all three consumers) holding exactly the client glue
  the lib's forest BFS does not promise: a JUNK entry tolerated
  (entry >= node count reads as an empty mask, not an assert — the
  fuzz entry's "sometimes junk" case) and JUNK TARGETS tolerated
  (none_v holes / out-of-range ids skipped, the retired flood's own
  `t < nb` guard; the rows pack into the forest by count-prefix-fill
  in SLOT order over the valid targets only). The fuzz table's
  opt.reach component still pins the defensiveness, now through the
  lib's BFS.

## 2. The investigated-and-REJECTED swaps (the reasons on record)

* **rename_ssa**: the lib's version (graph/ssa.hpp) is a DIFFERENT
  DESIGN — callback-driven (set_phi_source/set_phi_slot/set_read_
  source/...), an explicit word_call_stack machine over one scratch
  buffer, sources = site ids. The compiler's ssa_ns kernel
  (generic/mjz_lib/graph/ssa_rename.hpp) is the table-replay form
  (ssa_renaming_t: reaching_def/def_ordinal/phi_entry arrays/
  visit_order) whose contract the byte-identical parity rides
  (the ckpt-39 rename_ssa landmine: the vreg-minting REPLAY depends
  on visit_order exactly). Swapping would rewrite an.hpp/mem2reg's
  table consumers for zero dedup — the two designs are complements,
  not twins.
* **calculate_reflow_plan / calculate_merge_chain_plan**: the lib's
  reflow (ssa.hpp) is the flat-vector design (one array, a forest of
  after-counts, the deleted-marker convention); the generic family's
  is the struct design (reflow_plan_t/merge_chain_plan_t) with three
  consumers (ssa_construct, mem2reg's rebuild, sweep/pred_norm).
  Different output contracts; the consumers' rebuild loops read the
  struct fields.
* **sequentialize_pcopy vs resolve_parallel_copies** (ssa_destruct
  .hpp): both are CORRECT parallel-copy sequentializations, but the
  op ORDERS differ observably — the local kernel is greedy
  emit-when-dst-not-a-pending-source (cycle broken at pcs[0] by a
  temp), the lib's is SCC-based (Tarjan on the assignment graph,
  cycles emitted in reverse-SCC order with the temp save). The ops
  feed ir/destruct.hpp's INSTRUCTION EMISSION — the order is the
  emitted program text, so a swap fails the byte-identical gate.
  Also: the local undef-arg op (materialize Const 0, deferred until
  the dst stops being a pending source) has no lib equivalent (the
  lib's kernel is defined over defined SSA vars). The local kernel
  stays; the lib's serves the lib's own destroy_ssa.
* **the sccp engine vs run_constant_propagation** (ssa_opt.hpp): the
  lib's event model is SINGLE-OPERAND — interpret_event receives
  exactly ONE read value and has NO access to other sources (only
  interpret_branch gets value_of_source); the compiler's transfers
  read TWO vregs (Bin's a AND b). The engine cannot express the
  pass's transfer functions without contortion, so the sparse
  opt_ns::sccp_engine_t (generic) stays. (For the record: the
  lattice, the executable-edge phi merge, and the fixpoint ARE the
  same semantics — only the event expressiveness falls short.)
* **liveness/interference vs pressure.hpp**: different models —
  backward block-liveness dataflow + interference rows (the
  coloring graph, entry-def pairwise rule, fuzz seed 804) vs the
  lib's point-pressure profile + linear-scan live-range splits.
  Complements, not twins.
* **calculate_trace_layout vs calculate_block_layout** (layout.hpp):
  different disciplines — RPO seeds + smallest-score successor +
  earliest-slot ties (the trace chains the text backends lay out)
  vs weight-descending seeds + heaviest-edge extension. Both stay.
* **shape.hpp vs loop.hpp**: different granularity — the loop-branch
  shape (pre/latch/body/X arms, exit-edge census with the
  degeneracy rules) vs natural-loop membership via dominance
  intervals. No overlap in what they compute.

## 3. Verification (the full battery, byte-identical)

selftest 208/0 · demo 206/0 · units 6507/0 (16 and 17i re-pointed,
same assertions) · kernel fuzz 30000x60 0 fails (the phis/rename/
trivphi/reach components now fuzz THE LIB's functions) · e2e fuzz
800, 0 mismatches · stress ALL PASS · bugrepros all pass (-O3 and
--disable=scctco) · header order 125 + umbrella · include
portability 561/561 (one fewer checked include: graph_lib.hpp's
phis.hpp line is gone) · audit regen IDENTICAL · parity vs the
pre-round binary BYTE-IDENTICAL (146 runs, 0 mismatches) · fuzz
parity windows 1-300 + 20000-20300 OK · the 7 constexpr proof
checks compile (the whole pipeline stays constexpr through the
lib-backed algos) · single-TU header-only build green · clang-format
16.0.6 clean · dup_scan 8/10/12 over src/ and generic/: ZERO hits
in the touched files, every remaining hit a standing rejection
re-confirmed (the fuzz corpus's per-entry templates, the license
headers in generic/, bc_defs/emit_c mirror, divmagic/reassoc tails,
deadargs/icf openings).

Upstream: NEITHER repo moved this round (String origin/fix still at
a9015d1 + our unpushed de0db4f/aa76cab; minijzc origin/main
unchanged) — no integration work. The vendored clone is bit-clean
(git status empty), so the String-side test suite needs no re-run:
it measured green on exactly this tree at ckpt 39.

## Commits

* (this round) "use the String lib's generic graph algos, remove the
  local twins" — the three swaps + the records above

---

# SUMMARY — checkpoint 39: the String fix branch vendored, everything
# refactored onto the new lib

The user's directive: "pull mjz86/minijzc and use the string fix branch
and refactor everything to use new lib". Four commits, one theme: the
vendored String clone moves from upstream main to the FIX branch
(the graph kernel families, the ssa opt/destruct modules, the renamed
division-magic API, the constexpr cmdline parser), and every consumer
adopts the new contracts. The zip protocol is unchanged (BOTH .git
directories ride in the archive).

## 0. The landmine this round opened with: the baseline was NOT green

A fresh clone + hand-written Makefile + selftest FAILED out of the box:
ssa.rename seed 235 fails AND the process corrupts the heap at exit
("free(): invalid next size"). ASAN pinned it: a heap-buffer-overflow
WRITE in generic/mjz_lib/graph/ssa.hpp:283 — commit 559b857's
bijection rewrite seeded the CURRENT block's phis
(phis_block_ord[b]) instead of the SUCCESSOR's (phis_block_ord[s]) —
so phi entries were never seeded for their own block, and the writes
landed at wrong phis' slots (in-bounds corruption) or past the arrays.
The compiler's phi lowering (an.hpp / mem2reg_impl) reads those tables,
so the corruption rode into real pipelines: the pre-fix binary FAILS
its own cx checks (FAIL[56], the full-pipeline check) that the fixed
binary passes. The one-token fix (b → s) turned the whole battery
green (selftest 208, units 6507, e2e fuzz 0, stress, kernel fuzz
600x60). PARITY NOTE: the ckpt-38 "146 byte-identical" was
bug-vs-bug — both sides equally corrupted; the fix re-baselines (89
of 146 corpus runs change, all toward the correct tables). Commit
6dd9cc9.

## 1. The vendored clone moves to the fix branch (commit d40d267)

* **the ssa.hpp NAME COLLISION**: the fix branch took the "ssa.hpp"
  name for its own graph_ns phi-placement module, so this repo's
  ssa_ns renaming kernel (a DIFFERENT, complementary module) would be
  silently SKIPPED by the shared MJZ_SRC_GRAPH_ssa_FILE_ guard (fix's
  module comes in first via alllib_import). Renamed
  generic/mjz_lib/graph/ssa.hpp → **ssa_rename.hpp** (guard renamed,
  merge-patch 0002 + graph_lib.hpp follow).
* **the csr.hpp contract change**: the fix branch's historical inverse
  members fill FORWARD now (ascending rows; main's pre-decrement fill
  produced descending) and map_make_basic_inv_forest_edges_bijection's
  default map is EDGE-INDEXED (bij[edge] = the slot it owns; the
  slot-indexed form is the same function's inverse_to_normal=true
  mode). The generic family's delegation inherits upstream's
  contract; its doc comment spells it. The kernel fuzz + unit checks
  that pinned main's discipline now pin the fix branch's.
* **PARITY HELD BYTE-IDENTICAL** across the switch (146 runs, 0
  mismatches): the pipeline's own pred rows come from the generic
  family's forward members, so upstream's discipline change never
  reaches the compiler's outputs.

## 2. The refactor onto the new lib's APIs (commit 0fe385d)

* **THE MAINS TAKE main_args_t** (the fix branch's (argc, argv)
  replacement, mjz_lib/cmdline.hpp): tu/main.cpp and main.cpp now
  write int minijz_cli_main(mjz::cmdline_ns::main_args_t) and MJZ_MAIN
  generates the real main(). A second bridge joins alllib_import.hpp:
  src/mjz_lib/cmdline_import.hpp probes the same four clone
  homes/layouts, so the CLI front gets the parser without paying for
  the graph/big-number half (the chain reaches no threads module, so
  no atomic_ref shim).
* **parse_cli walks the type-safe token stream**: string_view tokens
  via main_args_t::operator[], and every numeric option converts
  through mjz::cmdline_ns::try_from_ascii — checked: overflow, trailing
  junk and '-' on unsigned are REPORTED errors now ("--fuzz=abc: bad
  value", exit 2) where atol silently gave 0 and strtoull wrapped
  around. --opt-diff=FN[:PASS] splits its own grammar first (the
  FN:PASS form keeps working, FN checked). The walk mirrors the old
  argv loop exactly — options and the input file still interleave (the
  stress battery runs 'minijz f.mjz --check-all -O3', the saved repro
  flags put the file first), so the lib's typed-spec parse() engine (a
  bare token ENDS the options) deliberately does NOT drive this
  grammar; -O0..3/-h/-e/-o keep their short forms, every error message
  and exit code is byte-for-byte the old ones.
* **divmagic_of calls make_division_magic** (the fix branch's
  named-struct api) instead of the historical
  get_devide_inverse_and_shift tuple: magic_multiplier /
  fraction_shift by name; the Granlund-Montgomery certificate math is
  unchanged.

## 3. Upstream integration, BOTH repos

String's origin/fix moved mid-session (the owner pushed our
session-2 cmdline work back, reformatted: b116376 + a9015d1). Merged
in the String repo (de0db4f — upstream's formatting wins; uintN
auto-merged to upstream layout + our additive tuple protocol), then
pulled into the vendored clone (aa76cab after the String session
docs). minijzc's own upstream did not move. The battery re-verified
green on the merged clone (selftest 208/0, kernel fuzz 0 fails,
parity 146/146 byte-identical) — and the String repo's own tests too
(main2 exit 0, graph_tests 10 suites + fuzz 0 fails, div_magic_main
ALL PROBES PASSED).

## Verification (the full battery, on the final merged tree)

selftest 208/0 · demo 206/0 · units 6507/0 · e2e fuzz 200 0
mismatches · kernel fuzz 300x60 0 fails · stress ALL PASS · bugrepros
all pass (-O3 and --disable=scctco) · header order 125 + umbrella ·
include portability 562/562 (+ the new bridge) · audit regen identical
· fuzz parity windows 1-300 + 20000-20300 OK · parity vs the
pre-refactor binary BYTE-IDENTICAL (146 runs) · single-TU build green
· clang-format 16.0.6 clean · dup_scan 8/10/12: no new twins (the two
bridge ladders = the include-probe pattern's own shape, rejected on
record).

## Commits

* 6dd9cc9 "fix rename_ssa's successor-phi seeding" (the b → s typo
  from 559b857 + the OOB proof)
* d40d267 "vendor the String FIX branch" (the ssa_rename rename, the
  csr contract adoption, the check updates)
* 0fe385d "refactor onto the new lib's apis" (main_args_t mains,
  cmdline_import.hpp, try_from_ascii CLI, make_division_magic)

---

# SUMMARY — checkpoint 38: the inverse-family delegation refactor

One theme this session, the user's review of the last round: the
inverse family was "still full of stuff that's in csr" (its own
skeleton alongside the three csr.hpp already ships), the rename loop
"did NOT use the bijective edge mapping" (it hand-rolled its own
re-derivation of the bijection — the twist), and the site-vs-var
reason was never answered. Three fixes, one theme: USE the map, don't
re-derive it. The zip protocol is unchanged (BOTH .git directories
ride in the archive).

## 0. This round (see CONTINUE.md ckpt-38 for the full record)

* **ONE CORE + ONE DELEGATION (graph/inverse.hpp)**: the engine is
  inv_forest_open_ + inv_forest_fill_ (the one walk with a per-slot
  place(rindex, node_index, edge_index) callback) + flatten_edge_datas_
  (row-major payloads → one big array in walk order); every member is
  open, size, fill-with-a-lambda — the four payload impl layers and
  the data-fill walk died. make_inv_edges_bijection DELEGATES to
  csr.hpp's own map_make_basic_inv_forest_edges_bijection (the
  backward square axis is upstream's byte-intact code, called — not
  re-implemented); the two dead backward graph-taking data members
  were cut. 17 net-new members, one core, zero re-implementation of
  what csr.hpp ships.
* **THE BIJECTION, USED AS A MAP (graph/ssa.hpp, rename_ssa)**: the
  hand-rolled slot_entry cursor fill is gone; the kernel CALLS
  make_finv_edges_bijection(succs_of_block) and inverts the returned
  bijection once into slot_of_edge — every succ-slot → pred-entry
  question is then a pure lookup (entry = slot_of_edge[e] − the
  target's row begin). The call also hands back the positional pred
  rows, so the preds_of_block PARAMETER died (the kernel derives the
  rows from the succ forest — fn.preds' discipline, by construction);
  an.hpp / mem2reg_impl / fuzz_kernels / unit tests drop the arg.
* **0004 REGENERATED**: additive now — upstream csr.hpp + the one
  core + the seventeen members verbatim; the three historical members
  keep their bodies. Verified: applies clean on the pristine clone,
  and the folded file compiles standalone with backward ==
  historical.

## 1. The edge bijection (graph/ssa.hpp, rename_ssa)

(Round thirteen's record — superseded this round by the family-call
form above: the array is now slot_of_edge, the inverted bijection of
make_finv_edges_bijection, not a private fill. Kept for the history.)

The seeding walk's inner search — for every successor slot of every
visited block, a linear scan of the target's pred row to find "the
entry this edge owns" — is now ONE precomputed array: slot_entry[e] =
the pred-row entry succ slot e owns in its target's positional row,
built by one fill pass (b ascending, slots in slot order: the i-th
occurrence of b's slots targeting s takes the i-th b-slot of s's pred
row — the forward-fill inverse discipline the positional pred rows
themselves are built by). The loop is O(1) per slot; the search was
O(pred-row) per slot.

Duplicate edges are now DETERMINISTIC: the i-th repeated edge seeds
the i-th duplicate slot. The old last-match search seeded only the
LAST match and left earlier dup slots unseeded, so the 2-slot Phi
lowering wrote only b2/f and left a/t at the placeholder's NONE/0 —
a half-seeded phi. Unit test 16e and the kernel fuzz's reference
walk + semantic verifier pin the every-dup-slot rule (the reference
spells the same bijection occurrence-wise: counting b-slots in the
pred row left-to-right).

## 2. The version-stack arena (graph/ssa.hpp, rename_ssa)

The per-var version stacks (var_count little vectors) plus the
separate undo log die for ONE big array of pushes {var, site, prev}
with head[v]/depth[v] tables — the arena doubles as the undo log (a
pop restores head from the popped slot's prev), sized by an up-front
count (every phi def + every def event; an unvisited block only
overcounts). One exact allocation instead of var_count + 1 growing
ones, and no allocator churn inside the dominator walk.

## 3. The flat placement rows + the stamp (ir/ssa_generic.hpp)

The IR policy wrapper's nb little rows and its make_basic_forest
copy step die for a count-prefix-fill build straight into the CSR
(the forest IS {edges, nodes_index}); the per-(block, var)
duplicate scan dies by a STAMP — stamp[blk] != v means "not yet
emitted for var v", an O(1) reset between vars that clears nothing;
pass two fills through a cursor copy and CONSUMES the stamp so a
repeated block in one pure row emits once. Output contract unchanged
(ascending variable order).

## 4. The An hub goes flat (opt/analysis/an.hpp)

analyze() ran between EVERY driver round, and rebuilt 2*nb little
adjacency vectors each time. Now: fs is the count-fill CSR straight
from fn's succ slots (count, prefix, fill in the same
succ0-then-succ1 order — layout identical to make_basic_forest's by
construction); fp is the kernel's own fs.make_inv(); A.adjs/A.prs
die. ssa_construct builds its positional pred_rows directly from
fn.preds (the A.prs re-copy dies) and gathers its event stream into
ONE flat arena instead of nb little vectors.

## 5. The shared gather store + the mem2reg/dse/ldelim adoption

flat_rows_t (ir/instr.hpp, the knowledge hub): one arena, one row
BEGIN per row recorded at its walk head, spans re-rooted once at the
end — O(total) pushes and three allocations regardless of the row
count. Adopted by: ssa_construct's event streams, mem2reg's X.evs
(and X.sdefs, count-filled from (slot, block) pairs in the old
emission order), dse's event rows, ldelim's memory-event rows —
gather walks and site/ordinal orders byte-identical, only the
storage changed. m2r_place's prs/scs (2*nb more little vectors)
die: X.succ_rows = A.fs (the analysis's own CSR, provably the same
construction), X.pred_rows = make_basic_forest(fn.preds).

## 6. The round's dedup pass

Windows 8/10/12 over src/ (dup_scan.py, the ckpt-36 recipe): every
cross-file hit re-triaged and rejected on the standing record
(bc_defs/instr opcode mirror; emit_c cmp_txt vs instr bname;
deadargs/icf walk openings; divmagic/ifconv seeding;
divmagic/reassoc rebuild tails; the fuzz corpus's per-entry
templates). NEW on record: ssa_generic's 161-168 == 185-192
same-file pair at window 8 — the two passes of the count-then-fill
discipline, parallel openings by construction (the fill re-walks the
exact enumeration the count measured) — dissolves at window 10.
Floor held. The round's own audit produced THE FLAT-ROWS BACKLOG
(20+ remaining many-little-vectors sites, ordered by driver-round
frequency) — recorded in CONTINUE.md as the next rounds' queue.

## 7. Verification

Parity 146/146 byte-identical against the pre-round baseline (the
audit corpus never places a phi at a cbr-both-arms join — the one
observable difference the edge bijection can make; the unit test and
the kernel fuzz pin the new dup rule either way), fuzz windows
1-300 + 20000-20300 identical modulo timing, selftest 208/208,
units 6482/6482 (16e re-pins the first dup slot: same two
assertions, the every-dup-slot rule), demo 206/206, header order + umbrella, includes, audit table
regenerated identically, kernel fuzz 30000 all 60 components
0 fails (the reference walk and the path verifier now demand every
dup slot carry the end-of-pred value), e2e fuzz 800 clean, stress
ALL PASS, bugrepros 10/10, cx check compiled, format clean
tree-wide (clang-format 16.0.6, pip).

The String clone: pristine `main` (unchanged this round). The queue
after this (CONTINUE.md): the flat-rows backlog, sccp/dce first;
the OPT_CHECKLIST monolith queue (unswitch_shape 433) still open —
the per-round dedup protocol and both standing requirements in
force.
