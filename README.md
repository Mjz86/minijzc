# qhi -- the multi-exit instruction language ( the design made real , the lang made sane )

the branch for the new-language compiler the chat rounds minted :
SSA inside the semantic analysis , the ONE instruction shape --
` input , action , branch [ outputs for each branch ] ` -- and the
values DEFINED AT EDGES . NOT lox , NOT minijzc main ( the lox
tree 's own words ) ; the vendored String clone ( ` mjz_lib/` ,
gitignored -- rides the archive , or a sibling clone next to
minijzc -- the include adapts to both ) provides every CFG fact .

## the lang ( the author 's " i dont wanna write IR by hand with
## basicblocks " -- the blocks are MINTED , never hand-written )

```
fn main() {
  var x = 7
  var y = may_throw(x) catch e { print e  return }
  print y + 1
}
```

the surface : ` fn NAME ( "inout"? NAME , ... ) { stmts } ` ,
` var x = e ` ( the fresh init -- requires x UNinitialized ) ,
` x = e ` ( the assign -- requires x initialized ) , ` drop(x) ` /
` init(x) ` ( THE QUALIFIER CALLS -- the spec 's ordinary
functions : drop requires init and uninitializes , init requires
uninit and initializes ) , ` print e ` , ` if e {} else {} ` ,
` while e {} ` , ` return e? ` , and the calls :

- ` var y = may_throw(x) ` -- no catch : the throw PROPAGATES ( the
  cleanup chain , below ) .
- ` var y = may_throw(x) catch e { arm } ` -- the try : ` e ` is the
  EDGE-DEFINED error value ( a one-arg unpack phi at the arm 's
  entry -- the superposition resolved by the phi 's own override ) .
  the arm falls through to the join ; without a ` return ` in it ,
  ` y ` is only MAYBE initialized after ( both views report it ) .
- ` var r = f(a , inout b) catch e { arm } ` -- the user call : the
  params copy into fresh slots ( the scoped name map ) , every
  ` return ` writes the receptacle ( the ORDINARY SSA merges the
  multiple returns ) , the inout slots copy back on the normal
  return , and THE THROW CONTRACT drops ` b ` on the exceptional
  path -- a REAL drop at the catch top , so the arm 's state ( uninit
  ) and the SSA ( the drop-def reach ) agree . ` init(b) ` in the
  arm is legal ( the contract made b definitely-uninitialized ) .
- the internal calls of an inlined ` f ` inherit the caller 's catch
  context -- the error value rides the throw edge as the branch
  outs ( each origin edge its own slot override -- the existing
  kernel face , nothing new ) .

the expressions : literals , vars , ` + - * ` and the comparisons
( ` < <= > >= == != ` , minting 0/1 ) ; uint64 wraparound ; no
unary minus , no division ( v1 ) . ` # ` comments ; newlines are
whitespace , ` ; ` optional . RECURSION IS REJECTED ( the call
graph must be a DAG -- the author 's " comfortable rejecting "
ruling ) . drop/init on a PARAMETER is rejected ( v1 : the inout
copy-back would read the uninit slot -- the README 's honest list ) .

## the qualifier state ( the spec 's per-expression qualifiers )

THE SEMANTIC ANALYSIS IS THE STATE WALK : the lowering tracks the
must-init list ( the drop order 's source ) + the maybe-set per
program point -- merges intersect ( a var init on one path only
becomes MAYBE , and a maybe is UNPICKABLE : reading it , assigning
it , or init 'ing it are all errors -- the one-qualifier rule ) ,
loops iterate to the fixpoint ( the head state = entry n
back-edge , the trial passes discarded ) . the constructed IR is
then validated by THE SAME SSA face -- the kernel 's uninit engine
+ the drop-def fixpoint ( a Drop writes a real SSA source whose
VALUE is the undefined one ; maybe = a phi with SOME uninit operand
, def-uninit = ALL ) -- and the two views must agree : every valid
program checks clean ( kinds 0/3 -- the reads and the inits ) ,
the tests assert it , the fuzzer proves it on thousands of
programs . the phi operand/entry reports ( kinds 1/2 ) stay
informational ( the merge-state view , the ` :check ` display ) .

## the cleanup generation ( the dominance-based unwind )

every propagating call records an UNWIND POINT -- ( the call block
, the must-init list AT THE CALL ) . the chains are built as a
SUFFIX TRIE over the lists in INIT ORDER : two unwind points share
the chain prefix -- the vars initialized before BOTH -- as ONE
sequence of drop blocks entered from every path that owes it ( the
merge node has 2+ children -- ` :list ` shows it ) . the sharing is
exactly the spec 's ask : based on ACTUAL CONTROL-FLOW DOMINANCE (
the shared prefix = what the dominators below the origin points
still owe ) , not lexical nesting , not post-dominance . the trie '
s root is the program 's ONE unwind exit -- reaching it is the
UNWOUND termination ( ` ./build/qhi file.ql ` prints the UNWOUND
marker ) . SOUNDNESS : every drop 's var is must-init at every
origin whose chain passes through the node ( the must-list IS the
all-paths-initialized set ) -- the qualifier check sees the
cleanup drops as ordinary Drop reads , so a clean check PROVES the
whole cleanup region valid on every path . the inout contract
falls out the same way : the caller 's inout var sits in the
combined reverse-init order of any unwind inside the callee , so
it drops exactly once on the uncaught path -- and the CAUGHT path
materializes the drop at the catch top instead ( the two faces of
the same contract ) .

## the block-args question ( the spec 's section 5 , answered )

can block arguments ( the MLIR shape -- the edge carries the values
the destination receives ) express all the semantics ? YES -- they
are the SAME machinery at a different spelling : the edge-carried
value IS the edge-defined var ( the branch outs + the one-arg
unpack phi at the head ) , and the per-branch outputs of the
multi-exit instruction are exactly the block arguments the edge
would carry . this repo keeps the PHI spelling because the kernels
already provide the whole chain for it -- the two-range placement (
IDF ( D u U ) u U -- the ` u U ` term forces the single-pred homes
no iterated frontier ever reaches ) , the rename with the slot
override ( the unpack phi 's defining-edge operand = the
supervar 's source -- the edge value ) , and the destruct with the
to-head home ( a single-pred target 's per-edge copies live at the
target 's top -- the block-argument move , already placed ) . an
edge-splitting pre-pass would not change anything the engine sees
-- the critical edges the kernel splits are the same ones a
block-args lowering would need , and the to-head home is where a
block argument would materialize anyway .

## how it rides the String kernels ( nothing hand-rolled )

- the CSR pair + the bijection : ` make_basic_forest ` +
  ` make_inv_bij `
- the dominators + the frontiers : ` calculate_dominators_from_entries `
  + ` calculate_dominance_frontiers_given_dominators `
- the writes : ` calculate_write_blocks_of_var `
- **THE PLACEMENT** : ` calculate_phis_of_block ( df , writes ,
  unpacks ) ` -- the TWO-RANGE face ` IDF ( D u U ) u U `
- **THE RENAME + THE SLOT OVERRIDE** : ` rename_ssa ` -- the tables
  adapter 's ` set_phi_slot ` overrides the unpack phi 's
  defining-edge operand to the SUPERVAR 's source
- **THE QUALIFIER CHECK** : ` for_each_maybe_uninitialized_read ` +
  the unpack filter + the qhi-side drop-def fixpoint
- **THE DESTRUCT** : ` destroy_ssa ` with the TO-HEAD adapter

## the state

- [x] the IR + the parser ( the text grammar , ` .qhi ` files )
- [x] the full SSA ride ( placement + rename + the slot override )
- [x] the qualifier check ( the uninit face + the unpack filter )
- [x] the destruct ( the per-edge copy programs + the to-head home )
- [x] three interpreters : the SSA form , the destructed form , the
      naive non-SSA oracle
- [x] the IR tests : 57 checks ( ` --test ` ) + the fuzz ( ` --fuzz ` )
- [x] THE LANG : the scanner/parser/lowering ( ` lang.hpp ` ) -- the
      functions ( the DAG inlining , the scoped names ) , the inout
      ( the copy-backs + the throw contract ) , the try-catch , the
      init/drop qualifier calls , the loops ( the state fixpoint ) ,
      the error carets
- [x] THE QUALIFIER STATE machinery : the two-lattice check ( maybe
      + def-uninit ) , the assign/init/drop requirements , the inout
      aliasing rule -- the lowering 's walk and the SSA face agree (
      the fuzzer 's standing gate )
- [x] THE DOMINANCE-BASED CLEANUP : the unwind-point suffix trie ,
      the shared drop blocks , the single unwind exit , the UNWOUND
      termination
- [x] THE LANG GATES : ` --ltest ` ( 127 checks : the mid-session
      example , the throw path , the uncaught + the propagating-fn
      cleanup chains , the inout normal/throw paths , the
      dominance-merge shape , the drop/init cycles , the loops + the
      loop-carried unpack , the 16 reject faces ) + ` --lfuzz ` (
      5000 programs x the two-views agreement + the three-way oracle
      + the broken twins , 57804 checks / 0 fails )
- [x] the TUI : the REPL takes BOTH faces ( ` :lang ` ... ` :end `
      compiles the lang buffer , then ` :list / :ssa / :final /
      :check / :run ` show the minted IR , the phi tables , the copy
      programs , the qualifier reports , the paths ) ; a ` .ql ` file
      argument runs the lang one-shot
- [ ] the value-returning fns in the FUZZER ( the deterministic tests
      pin them ; the fuzz generates the void shape only )
- [ ] the error value THROUGH a merged cleanup chain ( v1 : the
      caught error rides the DIRECT edge from the origin -- a
      rethrow-with-cleanup model would need the merge phis )
- [ ] the non-throwing destructors / the resource model ( the ints '
      drop is a qualifier op only -- the spec 's " destructors "
      want a value with a drop METHOD ) , division , unary minus ,
      the bool type

## the build

```
make -f build/Makefile          # g++ -std=c++20 -O0 -w -I src
./build/qhi --test              # the IR checks ( 57 )
./build/qhi --ltest             # the lang checks ( 127 )
./build/qhi --fuzz 500          # the IR fuzz
./build/qhi --lfuzz 500         # the lang fuzz
./build/qhi                     # the REPL ( :lang / :ir / :end )
./build/qhi tests/lang_demo.ql  # run a lang program
./build/qhi tests/qhi_demo.qhi  # run an IR-form program
```
the vendored String clone : a sibling ` mjz_lib/ ` next to minijzc
OR inside it ( the ` __has_include ` chain in ` graph_lib.hpp `
takes both homes and both layouts -- the author 's 741e232 edit
rode one level short of the nested layout , fixed style-faithfully
) . no header deps in the makefile -- ` make -f build/Makefile
touch ` after header edits ( the house pitfall ) .

## the REPL

the IR face ( the original -- one line per program line ) :

```
qhi> b0: x = 7
qhi> b0: br -> 1
qhi> b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]
qhi> b2: z = y + 1
...
qhi> :run
```

the LANG face ( the sane one -- no blocks , no IR ) :

```
qhi> :lang
qhi> fn main() {
qhi>   var x = 7
qhi>   var y = may_throw(x) catch e { print e  return }
qhi>   print y + 1
qhi> }
qhi> :end
compiled : 4 blocks ...
qhi> :list          # the MINTED IR ( the call + the cleanup blocks )
qhi> :ssa           # the phi tables ( the unpacks marked )
qhi> :final         # the destructed copy programs + their homes
qhi> :check         # the qualifier reports
qhi> :run           # every feasible path 's prints
```

the commands : ` :lang :ir :end :new :list :ssa :final :check :run
:fuzz [N] :lfuzz [N] :help :quit ` .
