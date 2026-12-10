# CONTINUE — next steps after checkpoint 45 (the C backend's
# structure analysis + the author's mid-session landings)

Read SUMMARY.md (same zip root) first. The repos at session close:

* minijzc/main at this session's commit (029086b), one past
  origin/main @ c9fdfdd, unpushed (no credentials — the zip's
  .git carries it). The 883c987 graph-lib integration round:
  the consumer ports the new edge-id/callback faces demand
  (destruct's resolver/split/destroy callbacks, the route plan's
  flat born-site pair + the token-based route fuzz replica,
  run_dom_scoped_table's sites-free face, version_v templates,
  the BFS/DFS dummy callbacks, unit_tests' eight sites).
* The VENDORED String clone at mjz_lib is the fix branch @
  3041768 (5 local commits over origin/fix 883c987 — the
  re-take's build fixes, the + sweep, the s76 fuzz round, the
  ALGO re-face, the inverse half-port fix the minijzc build
  SURFACED). All gates green: units 6507/0, selftest 208/0,
  fuzz windows 0 mismatches, kernels 25000 clean, the strong
  native window (601+100 random) 0 failures, stress ALL PASS.
* THE HAND-ROLLED build/Makefile is a local artifact (gitignored
  like the author's): -j1, -DMJZ_MULTI_CPP, NO HEADER DEPS —
  `make -f build/Makefile touch` after any header edit (the
  stale-.o multiple-definition trap bit once). The unit-tests
  TU compiles HEADER-ONLY (no MJZ_MULTI_CPP — the umbrella
  defines everything inline, exactly the cmake face).

## The standing protocol

* Every session: fetch origin on both repos; if upstream moved,
  check the diff, fix, redo the batteries, RE-FETCH — the loop only
  ends when a post-correction fetch answers nothing. The Bash
  display eats literal `` (SGR reset) — never eyeball code with ``
  in it through Bash output; use the Read tool or grep -c. THE
  FETCH LINE NAMES ONLY THE TIP — always `git log OLD..origin/BRANCH`
  before judging.
* The minijzc batteries: make -f build/Makefile -j1 from the repo
  root (the hand-rolled multi-TU build for this no-cmake box; touch
  src/tu/*.cpp after header edits — the Makefile has no header
  deps), then units/selftest/demo, scripts/parity_diff.sh (needs
  build/minijz.baseline saved BEFORE touching anything),
  scripts/fuzz_parity.sh 1 300, --fuzz=300 windows, --fuzz-kernels
  30000, scripts/stress.sh with MINIJZ_BIN=build/minijz. THE STRONG
  GATE for any emitter change: `--fuzz=100 --fuzz-from=601
  --fuzz-native=100 --fuzz-cfg=random` (builds the emitted C+asm at
  -O0/-O2 and byte-compares against the oracle, tape and all — this
  is what caught all three structurer miscompiles this session).
  THE FUZZ CAP (the user's own bar): max 2 minutes per fuzz run.
* THIS BOX IS GCC-ONLY: no cmake, no clang++/clang-format. Keep the
  LLVM 80-col shape by hand when clang-format is missing. The ASAN
  route: build the TUs with -O0 -g -fsanitize=address into /tmp and
  relink (the stack-overflow hunt needed it; the box OOMs at -j4).

## What ckpt 45 shipped (see SUMMARY.md for the full record)

* back/structurize.hpp (the analysis) + the CEmit rewrite of
  emit_c_impl.hpp (the structured walk with the verbatim flat
  fallback). Corpus gotos 290 -> 159 with 79 constructs.
* THE THREE MISCOMPILE CLASSES the native gate caught (all fixed,
  all worth remembering when touching the structurer):
  1. a construct that fails mid-emission must be FATAL (verdict 2)
     — never fall back to plain emission on top of half-emitted
     text;
  2. the do-while/for walks keep the header in their set — the
     walk's banned-header parameter keeps try_loop from re-entering
     it (infinite recursion);
  3. every IMPLICIT fall (then-only ifs, dead diamonds, terminal
     arms) must be GATED BEFORE any text is written — the fall is
     only valid if the next text is the join/the other arm, and a
     bail after emit_body doubles the guard block's code.
* fuzz_run.hpp: the native gate auto-saves .mjz/.flags/.in on a
  BUILD failure now (the differential gate's behavior).

## The open threads

* The structured output leaves an ORPHAN LABEL now and then: the
  backward-edge label prepass is conservative (it labels every
  backward-in-layout target, not only the ones the walk actually
  gotos) — harmless dead labels; tighten if it bothers.
* The aa13_cipher sample structures EXACTLY like the Ghidra
  reference now — use it as the regression eyeball for any
  structurer change.

* The tce dispatch chains' shared tails still goto into other
  constructs' braces (correct, reads rough) — a follow-up could
  give shared tails their own fall-through placement.
* The structurer bails whole-fn flat on any fatal; the rare
  irreducible shapes pay for the whole function.
* The ckpt-44 threads unchanged: the s71 fuzz round (mem_ns
  collision path, the census family's site-stream oracle at larger
  shapes), the author's next re-take, the both-arms-one-target cbr
  domain, seed 153's pre-existing /0-trap miss.
