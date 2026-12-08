# CONTINUE — next steps after checkpoint 43 (the round-8
# reintegration: the new fix branch in minijzc, the two-callback
# split face)

Read SUMMARY.md (same zip root) first. Both repos carry unpushed
commits: String/fix at e552f19 (29 past origin/fix), minijzc at
6429666 (two past origin/main). THE VENDORED STRING CLONE at mjz_lib
is on the fix branch at e552f19 — same commit as the main String
work tree, a clean fast-forward of its own session-5 history (no
divergence to redo; a plain re-clone lands 27 commits short and the
build dies on the two-callback split API).

## The standing protocol

* Every session: fetch origin on both repos; if upstream moved,
  check the diff, fix, redo the batteries. The Bash display eats
  literal `[m` (SGR reset) — never eyeball code with `[m` in it
  through Bash output; use the Read tool or grep -c.
* The String batteries: the 12 suites + the strict warning set
  (zero warnings at -O2) + the ~1min fuzz rounds (--iters
  100000000 --seconds 60, two seeds) + the 60s ASAN round
  (address-only, -O0; UBSAN trips the known libstdc++ constexpr
  static-data quirk). The harness lives OUTSIDE the repo:
  scripts/string_build/graph_tests_main.cpp + the scripts/mjz_lib
  symlink (../mjz_lib resolves through it).
* The minijzc batteries: make -f build/Makefile -j1 (the box OOMs
  at -j4; the makefile's wildcards need CWD = repo root), then
  units/selftest/demo, scripts/parity_diff.sh (needs a
  build/minijz.baseline saved BEFORE touching anything),
  scripts/fuzz_parity.sh 1 300, --fuzz=800 --fuzz-jobs=2,
  --fuzz-kernels=30000, scripts/stress.sh with MINIJZ_BIN=build/minijz.

## What ckpt 43 shipped (see SUMMARY.md for the full record)

* String round 8: the author's iterator style on the rmas index
  fills; THE SAVE-PATH FIX (destroy_ssa's adapter indexed
  phis[none] on the resolver's temp save — out of bounds, live for
  coalescing clients; the none phi / none var face answers now);
  the callback sweep (destroy() verifies all five streams, s57a
  gains the pair/sequence contracts, the new s57d drives destroy_ssa
  on non-strict same-block-swap shapes with the save path live, s06
  goes two-directional on all three report faces, s36e full tuples,
  s36a recorded zero-faces); the deterministic swap regression.
* minijzc: the clone FF to e552f19; destruct.hpp's
  split_critical_edges on the two-callback face (the record vector
  IS the plan, byte-identical rebuild); the kernel fuzzer's
  opt.split round two-face (271K checks, was 94K); the 17e unit
  test on the callbacks. Parity 146/146 byte-identical held.

## The open threads

* The header-order gate (scripts/header_order_test.sh) timed out
  this round (552 sequential compiles, >5min on this box) — the two
  modified headers were standalone-syntax-checked instead; run the
  full gate when the box is idle.
* The both-arms-one-target cbr into a phi block is on the record as
  a DOMAIN question (the IR hosts copies per single-succ pred; such
  a pred emits nothing today). It never fires in the corpus, but if
  the language ever grows a switch with equal arms, that is the
  first place to look.
* The lib's calculate_edge_split_graph (the APPLY face) has no
  minijzc consumer — the IR rebuild is Instr-level and mints its own
  blocks; if the IR ever gains a pure-shape CFG pass, that face is
  the one to reach for.

## The S-commit session ( 2026-12-08 ) — the destroy_ssa flip LANDED

* THE RULING ON RECORD : the author says byte parity only matters for
  the SIDE EFFECTS ( print / input / trap ) — not the binary . That
  retires ckpt-43 's basis ( " driving it wholesale moves the output "
  was a byte-parity verdict ) . The gate is now : same side effects .
* THE RECLONE : fresh from origin ( the 4 session commits were already
  upstream ) . Six build fixes landed : the cmdline bridge 's
  root-layout probe gap , licm 's orphaned brace ( shipped in
  3991070 upstream ) , the census type bridges x3 , taildup 's
  template arg .
* THE FLIP : destroy_ssa is now the gns::destroy_ssa adapter — the
  forests ( succs ; preds + spbij via make_inv_bij(nb,false) ) , the
  phi forest in THE CANONICAL ENCODING ( row targets = the phi 's DST
  VREGS — the first draft 's instr-index encoding read OOB in the
  lib 's own edges[phi]/temp-id machinery and terminated ; dense
  phi id -> instr index rides a side map ) , the six callbacks = the
  IR surgery .
* THE GATE ( pre vs post , the author 's bar ) : the full corpus
  sweep ( examples + audit + demos + tests + bugrepro , 47 programs )
  : SIDE-EFFECT ROWS IDENTICAL , 0 differ . copies 90=90 / 22=22 ,
  split-edges 25=25 / 3=3 .
* THE KNOWN DIFFS ( honest ) : destroy stats — copy-fused 0 vs the
  old 3-4 ( the lib 's emission order is not the old greedy order ;
  same emission COUNT , different sequence , so the fusion peephole
  finds fewer pairs ) ; destroyed +3/+4 instrs survive unfused .
* THE KNOWN PRE-EXISTING BUG : seed 153 — the vm misses the /0 trap
  at 38:39 and runs to the 2M-step timeout ( identical in pre and
  flip binaries ; the CLI also flags MISMATCH ) . NOT this flip 's
  doing .
* THE NEXT SESSION 'S GATES ( cut off — this box is ~10x slower ,
  4 fuzz seeds in ~9min ) : the 146-run parity harness ,
  fuzz_parity.sh windows pre-vs-post , selftest 200+400 , demo , and
  the copy-fusion question ( whether the peephole should fuse in the
  lib 's order ) .
