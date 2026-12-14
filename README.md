# lox -- the SSA compiler for the crafting-interpreters language

The `b8f2b92` ask (the `86e380d` ruling): a compiler for Lox, **using
SSA**, in the mjz_lib style. The author's `0a89215` directive rides
every file:

> " btw dont forget to make a lox copiler , preferably in c++20 and
> with good writing , and good error massages and no magic constraint
> constants like code size or jump limit "

- **C++20** (g++ 14.2 here; the minijzc main tree's `-std=c++20` face)
- **good writing** -- the arena AST / flat code vector / index
  discipline of the minijz main tree, banners per file, pools for the
  lists, every header includes what it uses
- **good error messages** -- multi-error scan/parse/resolve with
  `name:line:col:` + the offending line + a caret span under the bad
  bytes; runtime errors carry the FAILING INSTRUCTION's source
  position and render through the same caret face
- **no magic constants** -- vectors everywhere: no code-size cap, no
  jump-distance limit (the flat code vector is jumped by index), no
  arity cap, no fixed frame count, no interned-string ceiling; the
  only limits are the machine's

## the pipeline

```
source -> scan -> parse -> resolve -> emit ( pre-SSA vregs )
       -> ssa_construct   -- THE STRING KERNELS RIDE ( ssa.hpp )
       -> destruct_ssa    -- the kernel 's parallel-copy resolution
       -> the frame machine ( vm.hpp )
```

Every CFG fact rides the vendored String repo (`mjz_lib/`, the
gitignored clone -- see the build note below):

| the fact | the kernel |
| --- | --- |
| the CFG CSR | `make_basic_forest` / `make_inv_bij` |
| dominators | `calculate_dominators_from_entry` (Lengauer-Tarjan) |
| the dominator tree | `make_dominator_forest_given_dominators` |
| dominance frontiers | `calculate_dominance_frontiers_given_dominators` |
| **phi placement** | `calculate_blocks_of_phis_scc_condenced` -- the *condensed* twin (the idfscc round's amortized caller: ONE cacon prepass per df graph, a fifo walk over the condensation dag per var row -- a compiler IS the many-rows caller) |
| **rename** | `rename_ssa` -- the Cytron dominator-tree walk, the callback engine; this tree is one adapter over it (the ssa_tables discipline: the walk exists ONCE, the tables are the adapter) |
| **destruct** | `destroy_ssa` -- the parallel-copy resolution per edge (`resolve_parallel_copies`, the cycle-breaking temps) + the critical-edge splits |

The model: the IR's vregs are the "source variables"; a def event per
assignment, a use event per operand occurrence, each occurrence a
SITE id; the rebuild mints SSA values as the def sites themselves
(params are the first sites -- vreg 0 == SSA value 0). The IR is
**N-ary-phi by design** -- no merge chains: a 3-pred join gets a
3-entry phi record as naturally as a 2-pred one. The destruct's final
code gives every SSA value its own slot (the register file IS the slot
space, sized `fn.nslots`); phis are gone, edge moves sit before the
terminators, critical edges split.

## the tree

```
src/lox.hpp            the umbrella
src/lox/graph_lib.hpp  the vendored-lib import (the defines + gns/V/ulen)
src/mjz_lib/           the vendor bridge (the __has_include cascade)
src/lox/source.hpp     the source + THE DIAGNOSTICS (the caret renderer)
src/lox/token.hpp      the token vocabulary
src/lox/scanner.hpp    the lexer (multi-error, unescaping)
src/lox/ast.hpp        the arena AST (pools: names / lits / lists / fns)
src/lox/parser.hpp     recursive descent + the Pratt ladder (panic-mode)
src/lox/resolve.hpp    the jlox resolver (locals / cells / upvalue chains)
src/lox/ir.hpp        the three-address IR + the constant/arg pools
src/lox/codegen.hpp   AST -> pre-SSA CFG emitter
src/lox/ssa.hpp       THE SSA RIDE (placement + rename + the rebuild)
src/lox/destruct.hpp  THE DESTRUCT RIDE (destroy_ssa's callbacks)
src/lox/value.hpp     the runtime values (refcounted objects)
src/lox/vm.hpp        the frame machine (flat stack, no C++ recursion)
src/lox/printer.hpp   the --dump-ir / --dump-final faces
src/lox/program.hpp   the pipeline driver (run / REPL / corpus)
src/tu/main.cpp       the CLI
src/tu/units.cpp       the unit tests
tests/*.lox + .out     the corpus (10 files)
build/Makefile        the hand-rolled build (tabs, -j1, no header deps)
```

## the language

The book's Lox, chapters 4-13 complete: var/fun/class declarations,
blocks, if/while/for (desugared), print, return; the expression
ladder with assignment / `or`/`and` (short-circuit VALUES -- CFG
branches with a phi at the join) / equality / comparison / term /
factor / unary / call / `.` ; strings (content equality, `+` concat),
numbers (doubles, IEEE division), `nil`/`true`/`false`; closures via
CELLS (a captured local's vreg holds one mutable box -- the
SSA-compatible design: the single-assignment analysis never sees
through it); classes with `init`, inheritance, `super` (the method
closures get ONE appended upvalue holding the superclass, bound at
class-load), `this` (param slot 0), fields, methods as values
(bound-method objects). `clock` is the one native.

## build + gates

```
make -f build/Makefile          # g++ -std=c++20 -O0 -g -w -I src -j1
./build/units                   # 46 checks , 0 failing
./build/lox --corpus            # 10 files , 0 failing
./build/lox tests/06_closures.lox
./build/lox file.lox --dump-ir  # the SSA form ( the phis + the kernel 's tables )
./build/lox                     # the REPL ( globals persist , echoes
                                #   a lone expression statement 's value )
```

The vendor: `git clone https://github.com/Mjz86/String mjz_lib` inside
this repo (the `src/mjz_lib/alllib_import.hpp` bridge finds it either
way it is laid out). The Makefile has NO header deps -- `make -f
build/Makefile touch` after a header edit (the stale-binary pitfall).

Exit codes: 0 clean / 65 compile errors / 70 runtime error (the book's).

## the rounds ( the latest first )

- the 15e2a59 round ( this round ) : the vendored clone re-synced to
  the String tip 15e2a59 ( the author 's " pull all repos and all
  branches " ) . zero lox-side diffs -- the lib tip 's changes ( the
  two-range IDF faces , the unpack battery , the ssa_unpack_test
  suite ) are all String-side ; the lox tree 's three call sites
  compile and behave identically . gates : units 46/0 , corpus 10/0 ,
  the REPL smoke clean , the book 's exit codes -- all against the
  new tip . THE SIBLING qhi BRANCH carries the lang round ( the
  author 's same-day ask : the sane basic lang + the new spec ) .

## known limits (the honest list)

- cycles are NOT collected (intrusive refcounts only) -- a class
  holding itself leaks; a mark-sweep collector is the follow-up
- no `import`/native-API surface beyond `clock` (the book's own scope)
- the REPL re-runs each line's whole pipeline (correct, simple; a
  line-AST cache would be the optimization if it ever matters)
