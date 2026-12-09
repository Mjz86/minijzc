# CONTINUE — next steps after checkpoint 45 (the C backend's
# structure analysis + the author's mid-session landings)

Read SUMMARY.md (same zip root) first. The repos at session close:

* minijzc/main at this session's commit, two past origin/main @
  87d29e5 (the author's task-spec + the real sample landed mid-
  session; the step-loop round consumed both), unpushed (no
  credentials — the zip's .git carries it).
* The VENDORED String clone at mjz_lib is the LATEST fix branch,
  origin/fix @ 33a7e42 (per the author's instruction in bcf2e4f).
  All the canon re-face consumers in minijzc are ported (see
  SUMMARY.md 5); a fresh clone must be at least 33a7e42.
* String/fix: origin @ 33a7e42 now (the author re-landed the ALGO
  corrections his way); the local String clone at /home/z/my-project/
  String is STALE (still 5c71cc9) — fetch before any String work.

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

## The aa11 round ( checkpoint 46 )

* The author's 22e25b0 ( " why is this not compiled well " ) answered
  and fixed at 5e0e1cf: the outside-entry label gate + the arm-entry
  position gate in try_if ( see SUMMARY.md 6 ) . aa11 structures now
  ( for(;;) + 18 constructs ) , the corpus 501 -> 299 gotos , every
  battery green .
* The vendored mjz_lib rides origin/fix @ 33a7e42 -- the String fix
  branch is now AHEAD by bf8f19d ( the lib-side structuring algo ,
  opt/structure.hpp + the s72 fuzz round + the ALGO.md corrections )
  ; a follow-up should bump the vendored clone and consider porting
  the structurize tables onto calculate_structure_plan .

## The author 's next direction ( ee05c9d , landed while we worked )

" i think we can use dominance frontiers and idf to see where merge
of 2 locations existing and imply that they r exists of if-else or
entry of do-while " -- the shape detection could ride the FORWARD
dominance frontiers ( cd.hpp / idf.hpp , the lib kernels ) instead
of the post-dominator join table : DF[guard] answers the merge block
directly , the do-while entry = the preheader / back-edge merge .
The current pdom-based tables and the two new try_if gates stand
verified ( see above ) ; the DF / IDF rebase is the design thread to
pick up next -- worth doing against the lib 's own cd.hpp kernels
and the new opt/structure.hpp plan rider .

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
