# CONTINUE — next steps after checkpoint 45 (the C backend's
# structure analysis + the author's mid-session landings)

Read SUMMARY.md (same zip root) first. The repos at session close:

* minijzc/main at 7f42bec (the canonicalization round's consumer
  ports) — origin/main caught up to it (pushed by the author's
  side), and THIS round adds the AES-round vendor-sync commit
  on top. No consumer-code changes this round: the AES-256 pair
  (opt/aes.hpp) is lib-standalone (its own OpenSSL-linked test
  TU on the String side, never in the battery), the rest of the
  vendor delta is the String test tree ( the fuzz corpus edits +
  the four docs ) .
* The VENDORED String clone at mjz_lib is the fix branch @
  03ad85a ( the e22497a absorption + the constexpr AES-256 round
  : the author 's format-pass re-landing absorbed -X-theirs ,
  then opt/aes.hpp + graph/test/aes_test.hpp + the docs ) .
  All gates green on the synced vendor: units 6495/0, selftest
  208/0, demo OK, --fuzz=100 window 0 failures ( the aes.hpp
  include chain rides graph_lib.hpp 's alllib_import and
  compiles clean in the multi-TU build too — the second-
  instantiation-oracle role holds ) .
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
