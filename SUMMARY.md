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
