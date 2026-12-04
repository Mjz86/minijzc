#generic / — the mjz_lib additions, localized

Every change this compiler repo carries FOR mjz_lib (the String repo,
vendored as a clone at `../mjz_lib`) lives in THIS folder, written as
if it was in mjz_lib: the same MIT headers, the same
`MJZ_SRC_GRAPH_*_FILE_` / opt-family guards, the same `MJZ_EXPORT` +
`namespace mjz::graph_ns` / `mjz::opt_ns`, the same THE MODEL / THE
FIXPOINT / THE ROWS contract style. Since ckpt 39 the vendored clone
sits on the String repo's FIX branch (unmodified — the requirement
still holds, just against `fix` instead of `main`: a fresh
`git clone https://github.com/Mjz86/String mjz_lib && git -C mjz_lib
checkout fix` yields a working tree), so the author can merge this
folder whenever the design is agreed — every change is localized
here.

## What is here

- `mjz_lib/opt/` — the optimization-kernel family (21 headers: ai,
  alias, base, cfg, dse, equi, escape, interval, inv, ipa, layout,
  liveness, mark, mem, pcopy, ren, route, sccp, shape, vn,
  plus the `alllib.hpp` aggregate). Lifted from the compiler's passes
  and made generic: the back end (regalloc's liveness / interference
  / coloring chain) and the opt drivers call them through `opt_ns::`.
- `mjz_lib/graph/` — the graph-algorithm family (biconnect, cut,
  distances, euler, flow, inverse, matching, mst, rmas, ssa_rename)
  — see "the two deltas" below. NOTE (ckpt 39): the ssa
  file is `ssa_rename.hpp` now (guard `MJZ_SRC_GRAPH_ssa_rename_FILE_`)
  — the String fix branch took the plain `ssa.hpp` name for its own
  graph_ns phi-placement module, and the shared include guard would
  have silently skipped this repo's ssa_ns renaming kernel (fix's
  module is included first via alllib_import). Post-merge, if upstream
  ever adopts this family, the two coexist under their own names; the
  pre-rename `ssa.hpp` spelling lives in the ckpt-38 zips.
- `merge-patches/` — the four changes that a plain file copy cannot
  express, because they MODIFY files upstream already ships.

## What is NOT here anymore (ckpt 40: the lib's own algos won)

The fix branch of the String repo ships generic graph algorithms this
  folder used to carry as local twins; per the round's directive
  ("use the lib's generic algos in graph, and remove them from
  minijzc") the compiler now CALLS the lib's versions and the local
  files died:
- `graph/phis.hpp` (REMOVED) — the pure Cytron phi placement. The
  lib's `graph/ssa.hpp` ships the same relation since the fix branch:
  `calculate_blocks_of_phis` is the var-major form (the local
  `calculate_phi_placements`, provably the same loop: IDF per def
  row, one row per var) and `calculate_phis_of_block` the block-major
  transpose (the local `calculate_inv_phi_placements` — the same
  forward-fill universe transpose, ascending var order). Consumers:
  the compiler's IR policy wrapper (ir/ssa_generic.hpp, now packing
  the def set into a forest for the lib's input contract), the kernel
  fuzz table's phis/rename components, and unit test 16.
- `opt/trivphi.hpp` (REMOVED) — the trivial-phi pick. The lib's
  `graph/ssa.hpp` ships `calculate_trivial_phi_picked` (the identical
  pick rule, arguments-first signature). Consumers: dce's phi
  collapse, the fuzz table's trivphi component, unit test 17i.
- `opt/cfg.hpp`'s reachability flood (MEMBER REMOVED; the file stays
  for the splice plan + region-uses-escape) — the lib's
  `graph/search.hpp` BFS (`calculate_breadth_first_levels_no_parent`;
  level != 0 IS the mask) is the kernel now; the compiler-side
  `calculate_reachable_mask` lives in opt/opt_generic.hpp as the thin
  adapter (junk-entry tolerance is client glue the lib's forest BFS
  does not promise).

The same content also rides the String clone's local branch
`graph-opt-kernels` (tip `2cb6c7d`) for diff-based review; this
folder is the canonical in-tree carrier.

## The two deltas vs that branch

Every file is a verbatim copy of the branch's file except:

1. `graph/phis.hpp` no longer exists on this side (the ckpt-40
   removal above); the branch's copy is superseded by the fix branch's
   own `graph/ssa.hpp`, so a merge that takes that branch's phis.hpp
   would RE-INTRODUCE a twin of the lib's own module — do not.
2. `graph/inverse.hpp` is new AS A FILE: the SEVENTEEN NET-NEW members
   of the inverse family (the square forward quartet + the both-payload
   backward sibling, the universe octet, the graph-taking quartet),
   over ONE core (inv_forest_open_ + inv_forest_fill_ + a per-slot
   place callback — every member is open, size its outputs, fill with
   a lambda naming what its slots carry; no payload has a walk of its
   own, and row-major payloads flatten once into one big array in walk
   order). The three historical members stay in upstream `csr.hpp`
   with names and byte behavior intact — nothing is shadowed, and the
   backward graph-taking member is not a twin at all: it is ONE
   DELEGATION, a call of csr.hpp's own
   map_make_basic_inv_forest_edges_bijection over (the forest's rows,
   the forest's node count).

## Merging upstream (for the author)

Route A (mechanical): copy `generic/mjz_lib/*` into String's
`mjz_lib/`, then apply patches `0001` (`alllib.hpp`'s opt-family
hook), `0002` (`graph/algo.hpp`'s family includes) and `0003`
(`byte_str/implace_string.hpp`'s missing `template` keyword — a
conformance fix g++ 14 requires). Patch `0004` is the OPTIONAL
design alternative: it appends the whole family (the one core + the
seventeen net-new members, verbatim from `inverse.hpp`) into
`csr.hpp`. The three historical members are NOT rewritten by it
(they keep their inlined bodies; folding each onto the shared core
is a one-body-each rewrite upstream may take at merge time — the
net-new members never touch them: the backward graph-taking member
CALLS the historical bijection function as-is). If you take `0004`,
do NOT copy `graph/inverse.hpp` and drop phis.hpp's include of it —
the family needs exactly one carrier, not both.

## The in-tree plumbing (stays here, does not ride along)

- `src/minijz/graph_lib.hpp` imports the families right after the
  String bridge — the compiler keeps its single mjz_lib import point,
  and no consumer changed.
- The generic headers include their String dependencies in upstream
  form (`#include "csr.hpp"`, `#include "../graph/csr.hpp"`) — quoted
  includes that resolve from the includer's own directory once
  merged. In-tree they resolve through two extra include paths (both
  clone layouts covered) added to every CMake target and to the
  header-order gate: `mjz_lib/mjz_lib/graph` and `mjz_lib/graph`.
- `scripts/include_portability_test.sh` deliberately scans only
  `src/`, `tests/` and `main.cpp`: inside `generic/` those same
  quoted includes are upstream-form (rule-#1-true post-merge); the
  include paths above are the in-tree stand-in for the merge.

## The standing quality gates (CONTINUE.md, checkpoint 31)

Every component here carries its contract comment, its fuzzer entry
in the fuzz-kernel table (`apps/fuzz_kernels.hpp`, each kernel
differentially fuzzed against an independent reference
implementation), and rides the full battery before any commit; the
code-bloat / deduplication pass ran over these families before the
folder was cut (CONTINUE.md keeps the ledger and the rejected dedups
on record).
