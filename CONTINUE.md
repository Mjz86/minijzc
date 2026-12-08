# CONTINUE — next steps after checkpoint 44 (the destroy_ssa
# API-break port, the history rebuilt on the newly re-created
# upstream)

Read SUMMARY.md (same zip root) first. The repos at session close:

* String/fix at ec521bd, seven past origin/fix @ 9d35f98, unpushed
  (no credentials — the zip's .git carries it). THE VENDORED STRING
  CLONE at mjz_lib is the same fix branch (the session tip, ec521bd).
* minijzc/main at the session wrap (the port 60063bf + the docs
  on top) — THE HISTORY IS REBUILT ON THE NEW
  UPSTREAM: the author re-created the GitHub repo (60c3444 "Initial
  commit" + df48e19), re-took the round-9 session himself
  (cf693a2, blob-identical to our 37cfad9 tree), and OUR new commit
  rides on top. NOTHING of the old orphaned 175-commit line is
  reachable (the branch was cut at origin/main and the old line
  dropped). Do NOT re-graft the old history onto the new upstream.

## The standing protocol

* Every session: fetch origin on both repos; if upstream moved,
  check the diff, fix, redo the batteries, RE-FETCH — the loop only
  ends when a post-correction fetch answers nothing (this session it
  converged after the 9d35f98/cf693a2 round). The Bash display eats
  literal `` (SGR reset) — never eyeball code with `` in it
  through Bash output; use the Read tool or grep -c. THE FETCH LINE
  NAMES ONLY THE TIP — always `git log OLD..origin/BRANCH` before
  judging.
* The String batteries: the 12 suites + the strict warning set (zero
  warnings at -O2, -fsyntax-only per the OOM trap) + the ~1min fuzz
  rounds (--iters 100000000 --seconds 60, two seeds) + the 60s ASAN
  round (address-only, -O0; UBSAN trips the known libstdc++
  constexpr static-data quirk). The harness lives OUTSIDE the repo:
  scripts/string_build/graph_tests_main.cpp, built with -Iscripts/
  mjz_lib (the symlink resolves to the vendored clone).
* The minijzc batteries: make -f build/Makefile -j1 from the repo
  root (the box OOMs at -j4), then units/selftest/demo,
  scripts/parity_diff.sh (needs a build/minijz.baseline saved BEFORE
  touching anything), scripts/fuzz_parity.sh 1 300, --fuzz=300
  windows, --fuzz-kernels=30000, scripts/stress.sh with
  MINIJZ_BIN=build/minijz. THE FUZZ CAP (the user's own bar): max 2
  minutes per fuzz run.
* THIS BOX IS GCC-ONLY: no clang++/clang-format in the sandbox. Use
  g++ -std=c++2a (GCC ASAN+UBSAN breaks the constexpr pointer math —
  ASAN alone at -O0 is fine). Keep the LLVM 80-col shape by hand
  when clang-format is missing.

## What ckpt 44 shipped (see SUMMARY.md for the full record)

* THE API BREAK PORT: the author's 3f9f12d changed destroy_ssa's
  contract wholesale (locations native, the client mint, the count
  return). His tree was broken in four spots; his own 9d35f98 fixed
  it his way. ALL sites rewritten: the String test harness + both
  fuzzers + the gate, and the minijzc destruct adapter (the
  temp_vregs translation layer RETIRED — the minted vreg IS the
  temp's location now).
* THE HISTORY REBUILD: minijzc/main re-cut at origin/main (cf693a2);
  the session commit 60063bf rides the new root only.
* Parity 146/146 BYTE-IDENTICAL held through the whole port (the
  same pair set, the same resolver, the same emission — the API
  change moved the translation, not the semantics).

## The open threads

* The s71 fuzz round: mem_ns collision path (callcse's event face);
  the census family's site-stream oracle at larger shapes.
* The author's next re-take: his 9d35f98 kernel is now the base;
  our c035349 adds only the MJZ_UNUSED strict-face correction — if
  he re-lands differently, re-audit the four compile spots before
  choosing.
* The both-arms-one-target cbr domain, the header-order gate's full
  idle-box run, the copy-fusion order question (the known honest
  diff from the S-commit flip), seed 153's pre-existing /0-trap
  miss (identical in both binaries — NOT ours).
