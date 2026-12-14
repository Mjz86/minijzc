# qhi -- the multi-exit instruction language ( the design made real )

the branch for the new-language compiler the chat rounds minted :
SSA inside the semantic analysis , the ONE instruction shape --
` input , action , branch [ outputs for each branch ] ` -- and the
values DEFINED AT EDGES . NOT lox , NOT minijzc main ( the lox
tree 's own words ) ; the vendored String clone ( ` mjz_lib/` ,
gitignored -- rides the archive ) provides every CFG fact .

## the instruction ( the whole IR is this one shape )

a block is a short body of ordinary instructions , then ONE
terminator that IS the design 's multi-exit instruction :

```
b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]
```

- the **inputs** : ` ( x ) ` -- the call 's arguments .
- the **action** : ` may_throw ` -- the builtin whose OUTCOME picks
  the branch ( ` may_throw` : v >= 90 throws , normal = v + 1 ;
  ` add_or ` : v >= 50 throws , normal = v + 10 , throw = v + 100 ) .
- the **branches** : one per exit , each `[ target ( out vars ) ]` --
  the ` ( y ) ` vars are **DEFINED AT THE EDGE** : their def is a
  ONE-ARG UNPACK PHI at the branch 's target ( a dummy phi -- the
  inverse of the phi the design named " qhi " ) . the ` s* ` is the
  compile-time SUPERPOSITION ( the " dummy write of control " ) : it
  is written at the call 's block and is never readable -- the
  per-branch out vars are the readable values .
- ` cbr x -> 1, 2 ` is the same shape with no outputs ( the if ) ;
  ` br -> 1 ` the single-branch case ( the " noexcept call " -- no
  new block ) ; ` ret ` the exit .

## how it rides the String kernels ( nothing hand-rolled )

- the CSR pair + the bijection : ` make_basic_forest ` +
  ` make_inv_bij `
- the dominators + the frontiers : ` calculate_dominators_from_entries `
  + ` calculate_dominance_frontiers_given_dominators `
- the writes : ` calculate_write_blocks_of_var `
- **THE PLACEMENT** : ` calculate_phis_of_block ( df , writes ,
  unpacks ) ` -- the TWO-RANGE face ` IDF ( D u U ) u U ` : the
  unpack homes are forced in FIRST ( a single-pred block is in NO
  block 's dominance frontier -- ` X dom the only pred => X strictly
  dom the block ` -- so without the ` u U ` term the homes are
  unreachable to placement ; the term is load-bearing ) .
- **THE RENAME + THE SLOT OVERRIDE** : ` rename_ssa ` -- the tables
  adapter 's ` set_phi_slot ` overrides the unpack phi 's
  defining-edge operand to the SUPERVAR 's source ( the edge
  value ) ; every other arc records the ordinary reach . the merge
  phis then select between the unpack phis ' own sources ( the
  chain ` write -> unpack -> merge ` ) .
- **THE QUALIFIER CHECK** : ` for_each_maybe_uninitialized_read ` --
  the uninit face IS the qualifier validation 's primitive ( the
  state as SSA ) , with the unpack filter : the edge-defined vars
  are closed by their unpacks , so the unpack phis ' own entry
  reports and their defining-edge operand reports are filtered .
- **THE DESTRUCT** : ` destroy_ssa ` with the TO-HEAD adapter -- the
  kernel 's critical gate stays silent on the unpack edges ( a
  single-pred target has the safe to-head home ) , so this adapter
  places the fan-out-into-single-pred moves at the TOP of the
  target block instead of the from 's end ( the discipline the
  String round pinned -- the lox tree never needed it , the qhi
  frontend does ) .

## the answers ( the author 's f0fe882 question , lived here )

**how can phi qualifier validation work** : the qualifier state IS
the SSA -- a var 's " initialized " qualifier is exactly the
maybe-uninitialized analysis over the constructed form ( this
repo 's ` :check ` ) . at each phi the engine reports the
idom-side entry state and every undefined operand ; a conflict at
a phi ( initialized on one path , not the other ) is exactly the
merge-time diagnostic the design wanted -- and it falls out of
the rename for free .

**how helpful is it** : very -- the same tables drive the
diagnostics and the destruct ( one construction , three consumers
: the interpreter , the check , the destruct ) .

**are the one-qualifier-per-expression errors easy or hard** :
the MECHANISM is easy ( the uninit face + the unpack filter , both
already riding the kernels -- ` :check ` is the whole thing ) ;
the POLICY ( per-expression qualifiers , ` init ( x ) ` requiring
the uninit state , ` drop ( x ) ` the opposite , the throw
contract turning the inout args uninit on the throw edge ) is the
frontend work of the next round -- the edges and the per-branch
out vars are already the right substrate for it .

## the state ( this round )

- [x] the IR + the parser ( the text grammar below ) , the multi-exit
      call with per-branch out vars
- [x] the full SSA ride ( placement + rename + the slot override )
- [x] the qualifier check ( the uninit face + the unpack filter )
- [x] the destruct ( the per-edge copy programs + the to-head home )
- [x] three interpreters : the SSA form , the destructed form , the
      naive non-SSA oracle
- [x] the tests : 57 checks ( the mid-session example , the throw
      path , the loop-carried unpack through both branches of one
      call , the parse errors ) -- ` ./build/qhi --test `
- [x] the fuzz : random programs x the three-way oracle ( the SSA ==
      destructed == naive print equality on every feasible path ) --
      ` ./build/qhi --fuzz 500 ` ( 4026 checks / 0 fails )
- [x] THE TUI : the REPL below -- ` ./build/qhi `
- [ ] the language surface ( expressions , functions ) -- the next
      round 's frontend
- [ ] the qualifier STATE machinery ( init / drop as ordinary calls ,
      the throw contract on the inout args , the dominance-keyed
      cleanup chains , the try 's armed variable ) -- the design is
      in the git history 's e542631 message + the mid-session brief

## the build

```
make -f build/Makefile          # g++ -std=c++20 -O0 -w -I src
./build/qhi --test              # the deterministic checks
./build/qhi --fuzz 200          # the fuzz
./build/qhi                     # the REPL
./build/qhi tests/qhi_demo.qhi  # run a program file
```
no header deps in the makefile -- ` make -f build/Makefile touch `
after header edits ( the house pitfall ) .

## the REPL

```
qhi> b0: x = 7
qhi> b0: br -> 1
qhi> b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]
qhi> b2: z = y + 1
qhi> b2: print z
qhi> b2: br -> 4
qhi> b3: print x
qhi> b3: br -> 4
qhi> b4: print x
qhi> b4: ret
qhi> :run
1 feasible path(s)
path 0 :  b0 b1 b2 b4   prints : 9 7
```

the commands : ` :new :list :ssa :final :check :run :fuzz [N] :help
:quit ` . ` :ssa ` shows the phi tables ( the unpack phis marked ,
the overridden operands visible ) ; ` :final ` shows the destructed
copy programs and their homes ( the TO-HEAD placement on the
unpack edges ) ; ` :check ` the qualifier reports .

the grammar : ` bN: x = 7 | x = y | x = a + b | print x ` for the
body ; ` bN: br -> M | cbr x -> M, K | ret | s* = call NAME ( x )
[ normal -> M ( outs ) , throw -> K ( ) ] ` for the terminators .
` # ` starts a comment .
