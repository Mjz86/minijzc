# CONTINUE — next steps after checkpoint 38 (the inverse-family
# delegation refactor)

Read SUMMARY.md (same zip root) first. The main repo is THREE
commits ahead of origin/main (round twelve + thirteen + this round's
tip; GitHub main
already carries the full checkpoint-35 history; the local round commits
stay unpushed, the standing rule); the vendored String clone sits
PRISTINE on upstream `main` (fresh clone at cf19e10, three commits
past the ce6ea95 the ckpt-35 ledger recorded — upstream moved; the
clone itself is unmodified, which is the requirement), and every
mjz_lib addition this repo carries lives in `generic/`
written-as-if-in-mjz_lib (merge route: `generic/README.md`). This
file is the resume manual.

## THE PER-ROUND PROTOCOL (the user's directive, ckpt 33)

EVERY round that updates the codebase runs the dedup pass and records
it here — not just before commits:
1. **Scan**: `python3 /home/z/my-project/scripts/dup_scan.py 8` (and
   10/12 for the big twins) over src/. Copy the tool in if the sandbox
   recycled; it is ~95 lines of python (recreated ckpt 36 —
   normalization: whitespace-stripped, blank lines and full-line `//`
   comments dropped, md5 over the joined window).
2. **Triage every hit**: read BOTH sites in full. A twin is removable
   ONLY if provably identical on every reachable input (guard
   equivalence incl. NONE handling, allocation order, filter
   strictness, traversal order when observable). Look-alikes around
   different inner logic are REJECTED with the reason recorded below.
3. **Reuse first**: before writing new code, check instr.hpp (the IR
   knowledge hub: enumerations, counters, seeders, remap) and the
   mjz_lib kernel inventory for what the new code needs.
4. **Record**: the round's accepted + rejected dedups land in this
   file's ledger (the section below) with the verification numbers.

## What checkpoint 38 shipped: the inverse-family delegation refactor (round fifteen)

The user's review of round thirteen/fourteen, verbatim grievances:
inverse.hpp was "still full of stuff that's in csr", the rename
loop "DID NOT use the bijective edge mapping" (it hand-rolled its own
per-target occurrence cursors — a re-derivation OF the bijection,
the twist), and the site/var reason was never ANSWERED. Three fixes:

* **ONE CORE, ONE DELEGATION (graph/inverse.hpp)**: the engine is
  now inv_forest_open_ (count → offsets → sizing, BEGIN for the
  forward fill / END for the backward) + inv_forest_fill_ (the one
  walk + a per-slot place(rindex, node_index, edge_index) callback)
  + flatten_edge_datas_ (row-major payloads become one big array in
  walk order). Every member is open, size its outputs, fill with a
  lambda naming what its slots carry — plain = the empty lambda,
  data = dret[rindex] = flat[e], bijection = bij[rindex] = e, both =
  both lines; the four payload impl layers and the data-fill walk
  died (no payload owns a walk). make_inv_edges_bijection is NOT a
  twin at all: it DELEGATES — one call of csr.hpp's own
  map_make_basic_inv_forest_edges_bijection over (the forest's rows,
  the forest's node count) — so the backward square axis runs
  upstream's byte-intact code, never a re-implementation. The two
  dead graph-taking data members (make_inv_edges_data{,_bijection},
  zero in-tree users) were cut: 17 net-new members, one core.
* **THE BIJECTION, USED AS A MAP (graph/ssa.hpp, rename_ssa)**: the
  hand-rolled slot_entry/entry_of cursor fill is GONE; the kernel
  CALLS the graph-taking family member
  (make_finv_edges_bijection(succs_of_block)) and inverts the
  returned bij once into slot_of_edge (one big array, one pass), so
  the succ-slot → pred-entry question is entry = slot_of_edge[e] −
  the target's row begin — a pure lookup per slot. The call also
  hands back the positional pred rows, so the preds_of_block
  PARAMETER DIED: the kernel derives the rows from the succ forest
  itself (fn.preds' discipline, by construction — the parameter's
  consistency demand became a construction). Callers simplified:
  an.hpp / mem2reg_impl / fuzz_kernels / unit tests drop the arg
  (their fn.preds rows still feed the PLACEMENT policy). Targets
  must name blocks below nb (the family engine's own assert; every
  in-tree succ forest is NONE-gated clean).
* **0004 REGENERATED (merge-patches)**: the old patch (four payload
  cores, historical members rewritten) is stale; the new one is
  ADDITIVE — upstream csr.hpp + the one core + the seventeen
  net-new members verbatim from inverse.hpp; the three historical
  members keep their inlined bodies (folding each onto the core is
  upstream's call). Verified: dry-run applies clean on the pristine
  clone AND the folded file compiles standalone in a full String-lib
  copy with backward == historical.

Dedup pass (protocol step): dup_scan.py recreated after the sandbox
recycle (the ckpt-36 spec) and run at windows 8/10/12 over src/ —
every hit re-triaged against the standing record: fuzz_graphs' 8/12
windows are the corpus's per-entry templates (template cost), the
divmagic/reassoc 8/10-12 windows are the rejected rebuild-tail twin,
emit_c cmp_txt vs instr bname and the cx_tours tour templates are
rejected on the standing record; NO new twins (the round's code
lives in generic/, and its 17 members are open/size/fill-with-a-
lambda over one core — the shape that cannot self-duplicate).

Verification: units 6507 (same count, byte-identical outputs — the
family fuzz kernel pins backward == the historical member's forest,
forward == the ascending discipline, payload follow, dup-slot
ownership; the rename kernel pins tables vs the recursive reference
under both placements, the synthetic multi-root, and the random-path
semantic walk), selftest 208, demo 206, e2e fuzz 200 mismatches 0,
kernel fuzz 400 fails 0, header order 125 + umbrella, includes
561/561, smoke_inv recompiled against the bridge (the nested clone is
pristine upstream, so the String-only alllib_import include can no
longer see the family — smoke now rides graph_lib.hpp like every
other in-tree consumer).

## What checkpoint 37 shipped: the table-driven SSA complexity sweep (round thirteen)

The user's directive: in the generic SSA's rename function, precompute
THE BIJECTION of the inverse-graph edges to the edges so the rename
loop never SEARCHES, making duplicate edges deterministic — then sweep
the same style (one big reserved array instead of many little ones)
through the other parts to cut algorithmic complexity. Five files plus
the shared store:

* **THE EDGE BIJECTION (graph/ssa.hpp, rename_ssa)**: one big array,
  slot_entry[e] = the pred-row entry succ slot e OWNS in its target's
  positional row, built by one fill pass (b ascending, slots in slot
  order — the forward-fill inverse discipline). The seeding walk's
  per-succ-slot pred-row scan — O(pred-row) per edge — becomes O(1)
  per slot. DUPLICATE EDGES ARE NOW DETERMINISTIC: the i-th repeated
  edge seeds the i-th dup slot (the old last-match search seeded only
  the LAST match and left the earlier dup slots unseeded — so the
  2-slot Phi lowering wrote only b2/f and left a/t at the
  placeholder's NONE/0: a half-seeded phi). Unit test 16e and the
  kernel fuzz now pin the every-dup-slot rule; the fuzz reference
  walk spells the same bijection occurrence-wise.
* **THE VERSION-STACK ARENA (graph/ssa.hpp, rename_ssa)**: one big
  array of pushes {var, site, prev} with head[v]/depth[v] tables; the
  arena IS the undo log (a pop restores head from the popped slot's
  prev), so the var_count per-var stack vectors AND the separate undo
  vector die — one exact allocation instead of var_count + 1 growing
  ones, sized by the up-front count (every phi def + every def event).
* **The flat placement rows (ir/ssa_generic.hpp)**: the policy
  wrapper's nb little rows + the make_basic_forest copy step die for a
  count-prefix-fill build straight into the CSR, and the per-(block,
  var) duplicate scan dies by a STAMP (an O(1) reset between vars that
  clears nothing; pass two consumes the stamp so a repeated block in
  one pure row emits once). Output contract unchanged (ascending
  variable order).
* **The An hub goes flat (opt/analysis/an.hpp)**: analyze()'s
  adjs/prs (2*nb little vectors, rebuilt between EVERY driver round)
  die — fs is the count-fill CSR straight from fn's succ slots (layout
  identical by construction), fp is the kernel's own fs.make_inv(), and
  ssa_construct's positional pred_rows are built directly from
  fn.preds (the A.prs re-copy dies). ssa_construct's event stream is
  ONE flat arena instead of nb little vectors.
* **mem2reg + dse + ldelim, the same store**: mem2reg's X.evs and
  X.sdefs (count-fill from (slot, block) pairs) go flat; m2r_place's
  prs/scs die (X.succ_rows = A.fs — the analysis's own CSR, provably
  the same construction the pass once hand-rolled; X.pred_rows =
  make_basic_forest(fn.preds)); dse's and ldelim's event rows go
  flat. The shared gather store is `flat_rows_t` in ir/instr.hpp (one
  arena + row begins + spans over it — the knowledge hub, per
  reuse-first).

THE PARITY NOTE (read before re-baselining): if a baseline program
ever places a phi at a cbr-both-arms join (pred row [p,p] from
cbr(c,X,X)), the new code writes BOTH phi arms where the old wrote
only the last slot's (a was the placeholder NONE). The audit corpus
never hit the case in 146 runs (parity held byte-identical); the unit
test and the kernel fuzz pin the new rule either way.

The round's dedup pass (windows 8/10/12 over src/): every cross-file
hit re-triaged and REJECTED on the standing record (bc_defs/instr
opcode mirror; emit_c cmp_txt vs instr bname; deadargs/icf walk
openings; divmagic/ifconv seeding; divmagic/reassoc rebuild tails;
the fuzz corpus's per-entry templates). NEW on record:
ssa_generic's 161-168 == 185-192 same-file pair at window 8 — the two
passes of the count-then-fill discipline (the fill re-walks the exact
enumeration the count measured; the parallel openings are the
pattern's own proof, not a hoistable twin) — dissolves at window 10
anyway. Floor held.

THE FLAT-ROWS BACKLOG (this round's audit, the next rounds' queue —
each a many-little-vectors site, ordered by driver-round frequency):
sccp.hpp uses(nv); dce.hpp args_of(code.size()) — PER-INSTRUCTION
rows; jthread.hpp args_of(n0); splice.hpp srows/prows;
vn_sites.hpp sargs/spreds/sites_of_block; licm.hpp
sargs/sites_of_block; unreach.hpp rows; loop_shape.hpp +
unswitch_shape.hpp rows; regalloc.hpp succ_rows/args_of_site;
emit_plan_impl.hpp succ_rows; icf keys; deadargs alive/softs; taildup
need/bvals/bphi; unroll bmap/fresh/entry; unswitch_bif vm_vals/
vm_phi/dcache; tce_merge vmap/Mp; tailrec Mp; callgraph adj;
vm_impl off; astrun lin/adj; stack_alloc operands/safe. Same recipe
per site: one arena + begins (+ spans for the kernel rows), gather
order byte-identical, parity the gate.

## What checkpoint 36 shipped: argpromo decomposed + one accepted dedup (round twelve)

opt_argpromo 415 lines -> 51-line driver + argpromo_impl.hpp (the
support layer: the ARG_* budgets + ARG_EL_NAMES, ApRW, ApCtx, and the
ap_* phases in the monolith's exact order — resolve_len, callee_ok,
fresh_table, param_indices, fresh_uses_ok, sort_indices,
resolve_sites, build_clone, decide, apply_rewrites). argpromo.hpp:
415 -> 106 lines. The monolith's def_const forwarding lambda died in
the split (direct ipa_def_const calls). Parity held on the first try
(146 runs + both fuzz windows) — but the round STILL hit a landmine,
below.

THE LANDMINE (record for every future split; it cost the round its
clean-parity bragging rights): ProgTotals — the round's new shared
type — initially sat in program.hpp BELOW the compile_impl include.
The header-only build's include circle (program.hpp ->
compile_impl.hpp -> printers.hpp -> printers_impl.hpp -> back into
the still-incomplete program.hpp) means every name printers_impl.hpp
uses must exist BEFORE the compile_impl include point. sum_ostats
survived the circle by accident (its printers_impl definition
doubles as its first declaration, and OptStats comes from
pass_cfg.hpp at the top); a new TYPE cannot. The ENTIRE multi-TU
battery (parity, selftest, units, fuzz, stress) was green while
every standalone-header compile failed — the header-order gate
caught it. THE RULE: new names for printers_impl.hpp go in
program.hpp's light section (above the compile_impl include), never
below it.

The round's dedup pass (windows 8/10/12 over src/):
* ACCEPTED: cli_run/demo's verbatim 14-line report-totals fold ->
  ProgTotals + sum_prog_totals (program.hpp/printers_impl.hpp, the
  sum_ostats treatment); the printf REPORTS stay at the sites (their
  counter lists differ).
* REJECTED, re-confirmed on record: the six cross-file stragglers are
  all prior rejections (bc_defs/instr opcode mirror; emit_c cmp_txt
  vs instr bname; deadargs/icf walk openings; divmagic/ifconv
  seeding prologue; divmagic/reassoc rebuild tails).
* REJECTED (new, on record): the same-file regions in fuzz_graphs
  (12), fuzz_kernels (2), fuzz_run (2), cx_tours (3) — the fuzz
  corpus's per-entry template blocks: each kernel entry shares the
  check-template shape by construction. Template cost, not
  algorithmic twins.
* Side effect: the argpromo/fnspec driver-prologue twin dissolved at
  window 8 (the split rephrased the driver's census lines). Nothing
  was shared deliberately.
Post-split scan: the accepted twin is gone; every remaining
cross-file hit is an on-record rejection. The floor held.

## What checkpoint 35 shipped: tce_merge decomposed (round eleven)

tce_merge 357 lines -> 35-line driver + tce_merge_impl.hpp. The
UsCtx lesson applied proactively (TmCtx's id fields default to
NONE); no landmine fired. The two preserved asymmetries: siteSEL is
NOT pre-created, and site args are PADDED in place during member
emission. new_anon_vreg's allocation ORDER is observable (the audit
table keys on vreg ids) — the phase list and tm_alloc's nesting are
load-bearing.

## What checkpoint 34 shipped: unswitch decomposed (round ten)

THE LESSON of the round (record for every future decomposition): the
first draft zero-initialized UsCtx's guard-block ids; the monolith
initialized them to NONE. The && compound shape never allocates t1,
so `if (U.t1 != NONE)` fell through and emitted the ||-only
`t1: br H' into BLOCK 0 — seed 20029's -O3 build looped forever.
The 146-run parity did NOT catch it (the audit programs never hit
compound-&&); the committed differential fuzz window did, on the
first try. Two rules: (1) a context struct replacing function locals
must copy the locals' INITIALIZERS exactly; (2) the wide fuzz
windows are part of every decomposition's gate, not optional.

## What checkpoint 33 shipped: the dedup campaign, round two

for_each_operand + rewrite_operands (ir/instr.hpp) collapsed eleven
hand-rolled mark/chk/one/rw enumerations; vn_run (cse/gvn's shared
driver); remap_vreg_fields adoption; any_fn_in_closure; the in-file
twins (trap_out, one-arm-polarity, emit_arr_bounds, line_of,
paren_expr). Net -60 lines.

## STANDING REQUIREMENTS (the user's directive, ckpt 31+)

1. **The code-bloat cleanup / deduplication pass runs BEFORE every
   finalized commit** (now the per-round protocol above): diff-scan
   the touched files for inline twins (the dup_scan.py pattern) and
   for hand-rolled copies of mjz_lib kernels / instr.hpp helpers;
   reuse FIRST, then write new code. Byte-identical parity is the
   gate — a shared function must be provably identical to every twin
   it replaces, or it stays local with the difference documented.
2. **Code quality and fuzz testing for EVERY component.** No new
   kernel, pass, or helper ships without: (a) the THE MODEL / THE
   FIXPOINT / THE ROWS-style contract comment, (b) its own fuzzer
   entry when it is a kernel, or a differential fuzz window when it
   is a pass, (c) the full battery green (selftest, units, header
   order, include portability, parity, stress, audit regen). ckpt
   36 addition: the header-order gate is what catches the
   header-only include circle — never skip it on a split that
   touches program.hpp/printers.hpp.

## Rejected dedups (the reasons on record)

- **the fuzz corpus's per-entry templates** (ckpt 36): the same-file
  regions in fuzz_graphs/fuzz_kernels/fuzz_run/cx_tours are the
  corpus generators' entry blocks sharing the check-template shape by
  construction. Template cost, not algorithmic twins.
- **argpromo/fnspec's driver prologue** (ckpt 35; dissolved at
  window 8 by the ckpt-36 split): the 8-line arity gate +
  `ipa_collect_call_sites` opening is the shared helper's CALL SITE
  in both passes — the ckpt-33 seed-decl-prologue precedent.
- **divmagic/ifconv's seeding prologue** (ckpt 35): the nb/nv guards
  + kc/kv decls around the `seed_consts` call — the same precedent.
- **intervals.hpp's raw use census** (ckpt 33): deliberately EXCLUDES
  Phi edge args — bump_uses_of would change the single-use gate.
- **emit_c's cmp_txt vs instr.hpp's bname** (ckpt 33): a 6-case
  emission subset whose `default: "!="` is load-bearing vs the full
  diagnostic table.
- **deadargs/icf's Call-walk openings** (ckpt 33): 5-line traversal
  skeletons around different inner logic.
- **the seed_consts decl prologue** (ckpt 33): the call cost of the
  shared primitive stays at the sites.
- assign_slots' liveness/interference/coloring stay local in
  astrun.hpp (the unconditional pairwise entry-def edges and the
  CONSTEXPR-budget site tables); the fuse gate (make_fuse_table) IS
  shared.
- divmagic/reassoc's rebuild tails are look-alikes around DIFFERENT
  inner logic.
- bc_defs.hpp vs instr.hpp opcode tables: the bytecode/IR mirror is
  by design (two layers, one mapping).
- sccp's uses[] pushes site INDICES, not counts — stays local.

## Where the next work is (priority order)

1. **OPT_CHECKLIST queue** (re-measured after ckpt 36):
   unswitch_shape.hpp (433 lines; the biggest functions are
   compound_shape_of ~160 lines and the emit_loop_clone clone
   machinery; all three unswitch paths call it). REUSE FIRST (the
   per-round protocol above); the UsCtx lesson (NONE-defaulted ids)
   and the ckpt-36 program.hpp circle lesson apply.
2. **mjz_lib extraction candidates**: the loop-family gates
   (loop_single_exit_target et al.) are candidates for
   generic/mjz_lib/opt/shape.hpp once a second consumer exists.
3. **The LLVM-gap backlog** (OPT_CHECKLIST section A/B): PRE/LCM,
   loop-access/dependence, SCEV unification; DSE's chains are DONE.
   Machine layer: block placement, peephole, spill splitting,
   shrink-wrapping.
4. **Widen the fuzz window**: windows 1-300 + 20000-20300 verified
   this checkpoint; re-baseline the committed fuzz_parity.sh windows
   after any new pass fires.

## Build in a recycled sandbox (the ckpt-36 fresh-clone recipe)

This session started from a FRESH GitHub clone (no build tree, no
cmake on PATH, no scripts/ outside the repo, no mjz_lib):
1) clone both repos and put the String clone IN-REPO (the zip
   protocol wants its .git in the archive; /mjz_lib is gitignored so
   status stays clean):
   git clone https://github.com/Mjz86/minijzc .
   git clone https://github.com/Mjz86/String mjz_lib
   (the nested layout mjz_lib/mjz_lib/graph/csr.hpp is what the
   CMake probe and the bridge header find)
2) NO cmake? build/Makefile was hand-written for the multi-TU build
   (kept in the working tree, gitignored): 11 TUs
   (src/tu/{main,cli_app,debugger,demo,shrink,cxtours,fuzz,
   fuzz_kernels,prog,backends,runners}.cpp) with -DMJZ_MULTI_CPP,
   plus tests/unit_tests.cpp; flags: g++ -std=c++20 -O2 -DNDEBUG
   -fconstexpr-depth=81920 -fconstexpr-ops-limit=4294967295; include
   dirs: -I.. -I../src -I../mjz_lib -I../mjz_lib/mjz_lib/graph. A
   full build is ~2 min on 2 cores. Touch all TUs before rebuilding
   after header edits (the Makefile has no header depfiles).
3) the battery (all gates run green on exactly this recipe in
   ckpt 36):
   ./build/minijz --selftest          # 208
   ./build/minijz --demo              # 206
   ./build/minijz_unit_tests          # 6482
   ./build/minijz --fuzz-kernels=30000   # all 60 components
   ./build/minijz --fuzz=800              # e2e window
   MINIJZ_BIN=./build/minijz bash scripts/stress.sh
   bugrepros: each bugrepro/*.mjz under --check-all (-O3 and
   --disable=scctco)
   plus the gates below; parity needs a baseline binary FIRST
   (cp build/minijz /home/z/my-project/baseline/minijz before any
   source change).
4) dup_scan.py is NOT in the repo — recreate at
   /home/z/my-project/scripts/dup_scan.py (the normalization is
   documented in step 1 of the per-round protocol above).
5) clang-format 16.0.6 IS obtainable: pip install
   clang-format==16.0.6 (worked this session; run
   `clang-format --dry-run --Werror` tree-wide).

## The gates that protect the tree

bash scripts/include_portability_test.sh    # 561/561 (clean ckpt-35
                                           # tree measures 557; the
                                           # older 538 ledger number
                                           # does not reproduce on
                                           # the fresh clone)
bash scripts/header_order_test.sh           # 125 + umbrella (clean
                                           # tree: 124; ditto the
                                           # older 118 record)
python3 scripts/regen_audit_results.py      # identical unless a new
                                           # pass fires on the audit
                                           # programs
bash scripts/parity_diff.sh /home/z/my-project/baseline/minijz \
                           ./build/minijz
                                           # 146 runs, byte-identical
                                           # (rebuild the baseline
                                           # from a clean HEAD first)
bash scripts/fuzz_parity.sh <old> <new> 1 300          # both windows
bash scripts/fuzz_parity.sh <old> <new> 20000 20300
clang-format --dry-run --Werror <file>      # 16.0.6, tree-wide clean

## Protocol (updated ckpt 36)

README task-list ledger update -> THE DEDUP PASS over the touched
files (standing requirement 1) -> full battery green (standing
requirement 2, the header-order gate included) -> commit ->
`download/NN-*.zip` with fresh SUMMARY.md + CONTINUE.md -> archive
excluding `./build`, `./build-ho`, and the `./fuzz_native` ARTIFACTS
only (the untracked `fz*.exe` / `fz*.out` logs; the 828-file tracked
corpus rides along -- with .git shipping, the unpacked tree must be
a CLEAN checkout, `git status` empty at HEAD) -> do NOT push origin.

BOTH .git directories RIDE IN the zip (the user's directive, ckpt
35): the top-level `./.git` (the full branch history + the working
tree state ships — `git status` in the unpacked tree reproduces this
checkpoint exactly) AND `./mjz_lib/.git` (the vendored clone's
upstream tracking). Never exclude either.

TRAPS: background processes die with the shell session (run
synchronously, never `| tail` a build); the `continue`-vs-fall-
through discipline is behavior; the allocation order of
new_anon_vreg calls is observable (the audit table keys on vreg
ids); formatting is clang-format 16.0.6 exactly (pip-installable);
the kernel fuzzer's component table is ORDER-COUPLED (KZ_NAMES ==
KZ_FNS == fuzz_base's counter arrays); sharing a look-alike between
passes REQUIRES proved identical semantics — the lcf precedent, now
the standing rule; NEW NAMES for printers_impl.hpp go in
program.hpp ABOVE the compile_impl include (the ckpt-36 circle).
