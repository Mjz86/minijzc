# SUMMARY — checkpoint 43: the round-8 reintegration (the new fix
# branch lands in minijzc, the split face goes two-callback)

The user's round: "instead of index_of[row[intlen_t(i)]] = i use the
iterator like author style, clear ur String repo and start from fix
branch, then extend the fuzzer to not ignore callback functionality
and reintegrate the new branch into minijzc repo, especially its ssa
destruction and optimization, try to make heavy use of the lib, and,
fuzz everything, fuzz rounds b like 1min".

## 1. The String side (the fix branch, e552f19 + the merge 71ea969)

* **The step-loop round 8**: origin/fix moved (d5817db -> 9fbce4a
  "fix" — his own pass: the dead accessors removed, the intlen_t
  casts on the rmas index fills, the s56/s57/ssa_destruct_test
  callback extensions, the ssa_rename/ directory folded into ssa/).
  Merged cleanly modulo seven files of pure line-wrap conflicts (his
  clang-format shape taken everywhere, HEAD's content kept where his
  side was empty). The phantom to keep on record: the Bash output
  pipeline EATS the literal `[m` sequence (it reads as an SGR reset),
  so `plan.redirect_pred[m]` displays as `plan.redirect_pred]` — the
  "syntax error" I chased in his diff was never there. Verify with
  grep -c or python, never with the eyes.
* **The rmas index fills take the author's own iterator walk**
  (bijective.hpp's `auto en = end; auto bg = begin; for (auto it =
  bg; it != en; ++it) { auto i = it - bg; }` shape): the three
  `index_of[row[intlen_t(i)]] = i` sites become `index_of[*it] =
  it - bg`, the sign-conversion cast diet gone. The author's own
  files (scc.hpp, dom.hpp) keep their casts — not mine to touch.
* **THE FIND — destroy_ssa's save face was out of bounds**: the
  emit_move adapter indexed `phis[pair_index]`, but the resolver's
  temp save carries the NONE pair index (it serves the whole cycle,
  not one phi) — `phis[uintlen_t(-1)]`, out of bounds. Unreachable
  through strict rename programs (same-var phis can't share a block,
  so the rename-generated operand tables never cycle), live for
  every coalescing client that swaps slots. The none phi / none var
  face now answers. minijzc's own sequentialize already special-cased
  the none pair (the compiler was never bitten); the deterministic
  swap-through-destroy_ssa regression now pins the lib's face.
* **The callback sweep — no observer left ignored**:
  - the pipeline's destroy() records and verifies ALL FIVE streams
    on every random program: the critical hint set against its
    definitional gate (phi-bearing target + fan-out source +
    multi-pred target + the multi_dest rule), the copy stream's
    invariants (the running sequence, the edge/phi/var faces, the
    identity locations, the save/restore pairing), the temp minting
    order, and the removed-phi census;
  - s57a's emit_move gains the pair/sequence contracts (the none
    pair rides ONLY the save, every other move carries its pair's
    own dst, each non-self pair exactly once);
  - the NEW 57d round drives destroy_ssa on NON-STRICT shapes —
    same-block phi swaps, the save path fires live — with the full
    callback surface, the per-edge semantic replay and the temp
    write/read pairing;
  - s06's three report faces go two-directional (no false positives
    AND no misses, the tuples against the event program and the
    forests);
  - s36e records the full trivial-phi tuple; s36a's empty-input
    callbacks record and must stay silent.
* **The batteries**: 12 suites ALL PASS; the strict warning set
  (-Wall -Wextra -Wsign-conversion -Wshadow -Wcast-qual
  -Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough) zero
  warnings at -O2; TWO 60-second fuzz rounds (5047 + 5046 iters,
  27.9M checks each, the ~1min rounds he asked for) + a 60-second
  ASAN round (226 iters, address-only -O0 — the UBSAN face still
  trips the known libstdc++ constexpr static-data quirk) — 0 fails.

## 2. The minijzc side (ckpt 43, 6429666)

* **The vendored String clone fast-forwards** b16e346 -> e552f19
  (16 files, +1522/-338: the callback sweep, the save-path fix, the
  two-callback split API, the split graph face, the s57d rounds).
  The clone's whole session-5 history is ancestral to the main fix
  branch — a clean FF, no divergence.
* **destruct.hpp rides the NEW two-face split API**: the old
  plan-returning calculate_edge_splits(rows, has_phi) is gone
  upstream; split_critical_edges now records the plan through the
  two callbacks (the split stream with its fresh ids, the plain
  stream), the slot recovered as the edge id's offset inside its own
  row (the row_start accumulation). The walk is p-ascending,
  slot-ascending — exactly the old plan vector's order — so the
  client's rebuild mints its fresh blocks in the same order and the
  gate is the lib's own has_many_valid_indexies. The record vector
  IS the plan.
* **The kernel fuzzer's opt.split round goes two-face too**: the
  plain stream verified verbatim, the next-fresh-id return, the
  every-edge-on-exactly-one-face count — 271K checks per 30K rounds
  (was 94K). The 17e unit test drives all four split shapes through
  the callbacks (fresh id, plain count, the return).
* **What stayed and why**: the SSA destruction keeps the ckpt-42
  shape the author approved — the resolver, the gate and the
  enumeration all live in the lib; the IR rebuild (block minting,
  terminator rewrites, phi rekeying, the copy fusion) stays the
  client's. Driving gns::destroy_ssa wholesale was evaluated and
  rejected on the record: the both-arms-one-target cbr domain (the
  lib emits per succ edge, the IR hosts copies per single-succ pred)
  would move the output. The optimization side already rides the
  new branch's faces: ssa_ns::rename_ssa, calculate_reflow_plan
  (three sites), calculate_merge_chain_plan, the trivial-phi pick,
  and the nine graph families from ckpt 41.

## 3. The batteries (minijzc)

units 6507/0, selftest 208/0, demo 206/0, **PARITY 146/146
BYTE-IDENTICAL vs the ckpt-42 baseline**, fuzz parity 1-300 OK,
e2e fuzz 800 (2 jobs) 0 fails, kernel fuzz 30000x2 0 fails
(ssa.rename 9.0M/0, ssa.reflow 301K/0, ssa.chain 401K/0, opt.pcopy
322K/0, opt.split 271K/0), stress ALL PASS (the new binary), the
modified headers standalone-clean, dup-scan floor held (11).

## 4. The state of the trees

String: fix at e552f19, 29 commits past origin/fix, unpushed (the
zip's .git carries it). minijzc: two commits past origin/main
(c440f7c + 6429666), unpushed per the standing rule; the vendored
clone at mjz_lib is on the fix branch at e552f19 (its own .git rides
the zip). The build/ artifacts are scratch (untracked both sides);
the graph-test harness now lives outside the String tree at
scripts/string_build/ with a mjz_lib symlink — the repo stays clean.
