# SUMMARY — checkpoint 44: the destroy_ssa API-break port (every
# site rewritten, the history rebuilt on the newly re-created
# minijzc upstream)

The user's ask this session: "rewrite all destroy ssa sites, zip
the two repos, the history only on the newly minijzc". Delivered:
the author's destroy_ssa API break (3f9f12d + his fix round
9d35f98) is merged, EVERY consumer site in both trees is rewritten
onto the published contract, the batteries are green on both repos,
and the minijzc history is cut fresh on the new upstream root.

## 1. The API break (what changed upstream)

origin/fix moved b1df1e5 → 3f9f12d ("destroy_ssa API break") and
then → 9d35f98 ("fix"). The new contract of gns::destroy_ssa:

* phi_source_of(phi) → the phi's OWN location (was: location_of_
  source(source_count + phi) — the flat-addressing translation layer
  is GONE from the client face).
* phi_operand_source_of(phi, succ_edge, pred_edge) → the operand's
  LOCATION, directly (was: a source id fed through location_of_
  source; now takes both edges of the bijection pair).
* temp_callback(succ_edge, pred_edge, cycle, mint_ordinal) → the
  minted temp location: the CLIENT mints now (was: the kernel minted
  lib-space ids past source_count*2+edges and the client translated
  them — the whole translation layer retired).
* The return: {copies, temps: the COUNT} (was: the end of the
  kernel's temp id space).

The author's 3f9f12d tree DID NOT COMPILE (the re-take pattern,
round ten): phi_row declared after phi_fn used it; the braced
return no lambda can deduce; emit_move's phi_i/phi_slot undeclared
after the phi_fn refactor; the body's 3-arg temp call contradicting
his own 4-arg requires. His 9d35f98 fixed it HIS way (phi_fn
retired, the pair inline, temp_count++ as the ordinal). Per the
recipe HIS kernel rides verbatim; we add exactly ONE correction:
MJZ_UNUSED on source_and_phi_count (the strict -O2 face fires
-Wunused-parameter otherwise — the parameter is the client's
bookkeeping face, nothing in the kernel reads it).

## 2. The rewritten sites (all of them)

String (fix @ c035349): ssa_pipeline.hpp destroy() — the shared
harness (identity model: phi_source_of = source_count + phi, the
client mint reproduces the old kernel id space first_temp + i, the
temps_ret count check); ssa_destruct_test.hpp — the swap-cycle
round (save/restore/plain 2/2/2 on the same minted ids, temps_end
== 2 the count); s57_parallel_copies.hpp 57d (the fuzzer's own
mint + the count check); s61_main_gaps.hpp (the phi-pair cycle
speaks locations 10/11 natively, the mint answers a fresh slot);
instantiate_check.hpp (the no-op gate temp answers uintlen_t).

minijzc (main @ 60063bf): src/minijz/ir/destruct.hpp — the adapter
(the phi forest's row targets ARE the locations; the operand
callback answers the arg vregs directly; the temp mint RETURNS the
fresh anon vreg with the cycle's first-location lineage — the
temp_vregs map + the three-way vreg_of translation are RETIRED
whole). scripts/repro_ds.cpp (ported; the old sketch's instr-index
keying fixed to the flat phi index).

## 3. The history rebuild (the user's own bar)

The minijzc GitHub repo was orphaned and re-created (60c3444
"Initial commit" + df48e19 ".gitignore"). The author re-took the
round-9 session himself (cf693a2 — blob-identical to our 37cfad9
tree). The local main was RE-CUT at origin/main: the history is now
Initial → .gitignore → cf693a2 → 60063bf (the port) + the
session-wrap docs on top — NOTHING of the old
orphaned 175-commit line is reachable, and nothing was pushed (no
credentials). The zip's .git carries exactly the new line.

## 4. The batteries (both repos, on the author's final kernel)

String: 12 suites 0 failed (destruction paths 63), graph fuzz 60s
rounds seeds 1/4 ~2.28M checks each 0 fails, the 60s ASAN round
clean, the strict warning face ZERO at -O2 (-Werror, the full
recipe set). minijzc: build clean, units 6507/0, selftest 208/0,
demo 206/0, PARITY 146/146 BYTE-IDENTICAL vs the pre-merge baseline
(the corpus + debugger tours + --demo + the pass-statistics
report), fuzz 300 seeds (1–300) + 300 (301–600) 0 mismatches,
kernel fuzz 30000 0 fails, fuzz parity 1–300 OK, stress ALL PASS.

The step-loop converged: the post-correction fetch answered no new
upstream commits on either repo.

This box is GCC-only (no clang++/clang-format): all builds ran g++
-std=c++2a; the LLVM 80-col shape was kept by hand where the
formatter was unavailable.

## 5. The state of the trees

String: fix at ec521bd, seven commits past origin/fix @ 9d35f98,
unpushed (the zip's .git carries it). minijzc: main at the session
wrap, two commits past origin/main @ cf693a2 (the port 60063bf + the
docs), on the NEW root only.
own .git rides the minijzc zip). build/ artifacts are scratch
(untracked); build/minijz.baseline_prebreak is the parity baseline
saved BEFORE the port — keep it for the next session's parity runs.
