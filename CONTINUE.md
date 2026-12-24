# CONTINUE -- next steps after the rating-round vendor re-sync ( the vendor re-synced to String fix @ 3156775 , the ssa-fix + the cmd.py protocol rounds )

## The rating-round vendor re-sync ( this round , 2026-12-25 -- the String fix tip 3156775 re-synced )

* THE VENDOR : the nested clone at mjz_lib/ re-synced to the String fix
  tip 3156775 ( the 24th String session -- the rating ask ( main 6/10 ,
  cmd.py 9/10 , the fix-vs-main shape ) + the author 's 02187c0 / 62a49c4
  " ssa fix " ( graph/ssa.hpp DROPS the opt include -- the umbrella goes
  OPT-FREE , main 's own tip-break healed by the same drop ; the two
  consumers that fed on the old transitive pull -- the s101 fuzz section
  + the minijz compiler -- carry their OWN true-relative includes now )
  + THE cmd.py protocol rounds ( the generalization : REPO_NAME rides the
  directory -- cmd.py serves minijzc directly , the auto-archives answer
  minijzc_main_<sha>_backup.zip ; THE UNION DELIVERY : the one 7z/zip
  over the sibling repos ' newest backups ; the short flags + the TUI +
  the JSON log header + the todo/task/notes/bg seats + the
  cmd.context.json / cmd.session.context.json stores ) .
* ZERO CONSUMER CHANGES : the C++ deltas between the last vendor
  ( 4094f24-era content ) and this one ride the String side 's own
  commits -- the ssa.hpp include drop is invisible to minijzc ( the
  bridges pull alllib_import directly , never ssa.hpp ) , and the
  linear-analysis consumers that needed the fix live on the String side
  .
* GATES ( this box , g++ 14.2 routes , the built binary + the units TU )
  : the single-TU build ( g++ -std=c++2a -O0 main.cpp ) clean ;
  units 6497/0 ; --selftest 208/0 ( the demos + the fuzz window ) .
* THE DELIVERY : this box has NO push credentials -- the branch commit
  + the vendor ride minijzc_main_<sha>_backup.zip in download/ ( the
  author pushes ; the content-diff check then fast-forwards ) .

## The version_v-default round ( this round , 2026-12-19 -- the String fix tip 4094f24 re-synced at both seats )

* THE VENDOR : the nested gitignored clone at mjz_lib/ ( + the flat
  src/mjz_lib/ mirror ) re-synced to the String fix tip 4094f24 ( the
  version_v-default round : the author 's e906867 + a700ac9 asks ,
  " try to reduce the complaints in UX , especially the opt header " --
  `= version_t{}` landed on 266 of the 317 non-defaulted version_v
  seats across 53 headers , 120 root + 146 opt ) . the seats
  classified mechanically before the mutation ( function templates ,
  single-param class templates , 1-param aliases ; the trailing-rule /
  concept / member-restatement seats honestly skipped ; the fwd-decl +
  definition pairs defaulted exactly once ) ; the graph trees at all
  three seats byte-synced .
* ZERO CONSUMER CHANGES : the compiler 's call sites ride explicit
  version args or deduction -- the defaults change nothing for them ;
  the one ambiguity the sweep could have introduced ( opt/apply.hpp 's
  versioned twin vs its unversioned abbreviated twin ) was caught at
  the first aggregate build on the String side and REVERTED there --
  the vendored copy carries the by-design non-defaulted twin , and
  every minijzc TU compiled clean on the first rebuild .
* GATES ( all against the vendored 4094f24 , the box 's g++ routes --
  cmake is gone again -- the 11-TU multi build + the header-only units
  TU ) : units 6497/0 + selftest 208/0 + demo 206/0 + --fuzz=200 0 +
  --fuzz=200 --fuzz-cfg=random 0 + --fuzz-kernels=30000 ( 59
  components , 39,789,258 checks , 0 fails ) + the strong native gate
  --fuzz=100 --fuzz-from=601 --fuzz-native=100 --fuzz-cfg=random 0
  failures + the vendored-copy AES battery ( seed 42 x 3000 = 54,028
  checks , 0 fails ) + the stress battery ALL PASS .
* THE UX RE-RATE ( the ask 's second half ) : the String side 's 17th
  ux program ( the plain-call probe , 13 families , zero version
  spellings , 15/15 ) + the per-family re-rating live in the vendored
  copy at src/mjz_lib/graph/test/test_users/ux/ ( the report :
  reports/version_v_defaults_round.md ) -- the version_v dimension
  drops from every-agent #1 pain to free at 266/317 seats .

# the prior round 's record ( for the archive ) -- the order-flip round ( the vendor @ 9826c01 )


## The order-flip round ( this round , 2026-12-19 -- the String forward-pass review tip 9826c01 re-synced at both seats )

* THE VENDOR : the nested gitignored clone at mjz_lib/ ( + the flat
  src/mjz_lib/ mirror ) re-synced to the String fix tip 9826c01 ( the
  forward-pass review round : make_forest_given_parents_includes fills
  children rows ASCENDING now -- the forward fill -- where the old
  face pre-decremented into DESCENDING order ; the inclusive-scan bug
  under the new fill caught + fixed ; compress_nodes keep-none = 0
  nodes ; the inversion kernel 's junk targets burn an edge id but
  skip ; the ssa.hpp callback concept 's edge parameter re-named
  succ_edge -- signature-identical ) .
* ZERO COMPILE BREAKS ( the hand-check + the full rebuild ) : main 's
  call sites were already riding the c0d955e faces ( 7b341d0 's
  gns::make_copy_rename migration , the _includes spelling , the
  canon face ) -- nothing stale referenced the retired faces , and no
  consumer pinned a dom-row order that the flip would break ( the
  unit tests ' walk pins 16j/16k are position-safe : the pinned
  positions hold under both sibling orders ) .
* THE ORDER-CONTRACT RE-PIN ( ir/ssa_tables.hpp ) : the visit_order
  CONTRACT comments named the OLD order source ( " descending child
  id , make_forest_given_parents ' backward fill " + the typo 'd
  inluses spelling ) -- re-pinned to the new source : roots
  ascending , children ASCENDING in the derived forest 's row order
  ( make_forest_given_parents_includes ' forward fill , the String
  fix @ 9826c01 flip ) . the walk order is the order-OBSERVABLE
  output ( the vreg minting replay ) , so the comment is the
  contract 's own documentation -- the code needed nothing ( the
  forest derives the order , the walk follows the rows ) .
* THE VENDORED FUZZ CORPUS rides the archive self-consistent ( the
  s45a/s56 oracles flipped to ascending with the vendor -- the
  kernel fuzz 's 59 components answer 0 fails at the full 30000
  window , 39,789,257 checks ) .
* THE AUDIT TABLE REFRESH ( examples/audit/RESULTS.md + the regen
  script 's INTRO/prose ) : the committed table had drifted behind
  the compiler BY THE PRIOR vendor tip ( c0d955e ) -- proven by
  building against c0d955e and regenerating : the two tips answer
  IDENTICALLY , so the child-order flip does NOT move these numbers
  ( the emitted C artifacts for general/showcase are byte-identical
  too ) -- the drift rode the earlier rounds ' allocation moves
  ( the copy-rename migration era ) . the table now carries the
  compiler 's real numbers ( 227 blocks / 708 vregs / 516 housed /
  192 spill slots , traffic 305 rd + 241 wr -- housed 573 -> 516 vs
  the stale table , the allocation-quality drop that rode those
  rounds , outputs unchanged ) with the one-line provenance note in
  the intro .
* GATES ( all against the vendored 9826c01 ) : units 6497/0 ,
  selftest 208/0 , demo 206/0 , --fuzz=200 0 , --fuzz=200
  --fuzz-cfg=random 0 , --fuzz-kernels=30000 ( 59 components ,
  39,789,257 checks , 0 fails -- the FULL window , no shortening
  needed , 1.1s wall ) , the vendored-copy AES battery ( seed 42 x
  3000 iterations = 54,028 checks , 0 fails ) , the strong native
  gate --fuzz=100 --fuzz-from=601 --fuzz-native=100
  --fuzz-cfg=random 0 failures , the stress battery ALL PASS . ( the
  build : the box 's cmake is gone again -- the README 's own
  g++ routes , the 11-TU multi build + the header-only units TU . )
* STILL OPEN : the allocation-quality drop the refreshed table now
  documents ( 573 -> 516 housed ) is the copy-rename migration era
  's honest cost -- a coalescing/regalloc-quality follow-up , not a
  correctness one ( every differential gate is green ) .

# the prior round 's record ( for the archive ) -- the broken-face migration round ( the vendor @ c0d955e )

## The broken-face migration round ( 2026-12-19 -- the String author 's 2d806e3 ask : " maybe remove the broken one , fix all call sites in minijzc and give the fixed minijzc repo in a 7z " + his 4eb19b6 confirmation : the broken one is in opt , it does not handle its supposedly-supported non-SSA )

* THE VENDOR : the nested gitignored clone at mjz_lib/ re-synced to
  the String fix tip c0d955e ( the fix tip that retired opt/ren.hpp 's
  build_copy_rename + resolve_capped -- the version-conflating face ,
  the one the s94 value-table fuzz pinned as the dishonest rename ;
  the sole rename face is graph/ssa.hpp 's make_copy_rename ) .
* THE CALL-SITE MIGRATION ( main ) :
  - opt/scalar/copyprop.hpp : the copy-prop pass now rides
    gns::make_copy_rename -- the version-honest capture-time tops ( the
    -1 kill keeps the original name , the crossed-cycle knot resolves
    structurally inside the kernel : the seed-7406 hang class is gone
    by construction , the walk is bounded + path-compressed ) ; the
    drop check keys on top[dst] ( != -1 && != dst ) instead of the old
    none_v map entry .
  - apps/fuzz_kernels.hpp fz_ren : the value-table oracle now ( the
    capture-time anchoring by construction -- junk sources kill ,
    junk dests skip ) ; 165864 checks 0 fails at the 30000-seed
    window .
  - tests/unit_tests.cpp 17h : re-pinned to the new contract ( chains
    collapse , the swap answers b for both sides , the crossed
    3-cycle answers per-capture [1,2,1] , kills answer -1 and
    PROPAGATE , junk dests skip , the redefinition-honesty shape
    [1,2,2] where the old face rewired to [2,2,2] ) .
  - ir/ssa_generic.hpp : the canon-prepass comment re-seated ( the
    String-side cacon -> canon typo rename rode the vendor ; zero
    minijzc call sites referenced the renamed faces ) .
* THE SIBLING BRANCHES : zero code changes needed ( no old-face call
  sites on lox or qhi ) -- the shared vendor re-sync carries the fix ;
  gates re-run per branch : lox units 46/0 + corpus 10/0 + the REPL
  smoke + the book 's exit codes 65/70 ; qhi --test 57/0 + --ltest
  127/0 + --fuzz 2958/0 + --lfuzz 4370/0 .
* GATES ( all against the vendored c0d955e ) : units 6497/0 ,
  selftest 208/0 , demo 206/0 , --fuzz=200 0 , --fuzz=200
  --fuzz-cfg=random 0 , --fuzz-kernels=30000 ( 59 components , 0
  fails ) , the vendored-copy AES battery ( 1000 iterations , 18028
  checks , 0 fails ) .
* the delivery : the whole repo ( incl .git + the vendored clone ) as
  the 7z in the String delivery dir .

# the prior round 's record ( for the archive ) after the fix-tip realign round ( the vendored lib re-synced to String fix @ f9ce4fe , the consumer call sites riding the Dec-17 collect 's new faces )

## The fix-tip realign round ( this round , 2026-12-17 -- the author 's " realign minijzc with the latest fix br " )

* The ask ( verbatim ) : " now realign minijzc with the latest fix br "
  -- the String fix branch had absorbed the Dec-17 collect ( idfscc
  REMOVED with its four faces reallocated into idf.hpp / ssa.hpp , the
  idf/ssa ABI round , the 20 kernel files MOVED to graph/opt/ under
  graph_ns::opt_ns , the secondary edgeless graph view ) plus the
  author 's adoption rounds ; minijzc 's vendor sat two rounds behind
  ( 3ccd54c-era ) .
* THE VENDOR : the nested gitignored clone at mjz_lib/ re-synced to
  the String fix tip f9ce4fe ( the u128 std::ranges::size casts + the
  protocol line ) -- all three consumer trees ride the SAME tip now
  ( main 's clone at mjz_lib/ , lox 's flat copy at src/mjz_lib/ ,
  qhi 's clone at mjz_lib/ -- the fresh-clone re-vendor stays the
  first task of a fresh box ) .
* THE CONSUMER REALIGN ( main , zero-breakage held ) :
  - the 43 gns::-qualified reaches on the MOVED kernels re-seated
    opt_ns::-qualified ( fuzz_graphs.hpp -- matching / flow / cut /
    mst / euler / distances / biconnect / rmas families ; the lib 's
    opt_ns IS this compiler 's own opt family 's namespace , the same
    reach spelling the tree already uses ) .
  - the phis family 's REQUIRED third forest ( the two-forest
    forwarding faces are GONE upstream ) : ssa_generic 's condensed
    ride + the fuzz_kernels differential seats + the units TU 's
    seven seats all pass the ABSENT unpack seat as
    gns::make_edgeless_view_of ( the secondary edgeless view , the
    non-owning zero-arc CSR -- no allocation , the pre-unpack
    behavior byte-identical ) .
  - graph_lib.hpp 's import comment re-anchored ( the kernel family
    's new home + the one-family note ) ; ssa_generic 's stale
    idfscc.hpp refs re-seated to ssa.hpp .
* GATES ( all against the vendored f9ce4fe ) : units 6495/0 ,
  selftest 208/0 , demo 206/0 , --fuzz=100 0 , --fuzz=100
  --fuzz-cfg=random 0 , --fuzz-kernels=8000 clean , the vendored-copy
  AES battery ( seed 42 x 3000 = 54,028 checks , 0 fails ) .
* the sibling branches : lox @ the same tip ( the three two-arg
  seats re-seated the same way , units 46/0 + corpus 10/0 + the REPL
  smoke + the book 's exit codes 64/65/70/0 ) ; qhi @ the same tip (
  ZERO consumer changes -- the lang already rides the two-range
  faces , --test 57/0 + --ltest 127/0 + --lfuzz 57804/0 + --fuzz
  2958/0 + the REPL both faces + the file modes ) .

## The idfscc round ( prior , 2026-12-12 -- the String fix-branch pipeline round 's minijzc ride )

* The ask ( the String author 's 158f1cc re-read , verbatim ) : " use
  idfscc in the minijzc " -- the condensed iterated-df family the
  String round landed as graph/idfscc.hpp ( the pq dropped , the
  _scc_condenced names ) .
* WHAT SHIPPED ( ONE ride + the vendor ) : the vendored mjz_lib re
  -synced to the String round 's tip ( the local clone at mjz_lib/ ,
  gitignored as always -- the fresh-clone re-vendor stays the first
  task of a fresh box ) ; ir/ssa_generic.hpp 's calculate_phi_placements
  now rides gns::calculate_blocks_of_phis_scc_condenced -- the cacon
  prepass ONCE per df graph ( the amortized caller the idfscc verdict
  named : ONE prepass , MANY rows -- a compiler places for every var )
  , the per-row fifo walk over the condensation dag . the plain twin
  ( calculate_blocks_of_phis ) stays the String-side oracle ( the s87
  differential rides both ) . THE BYTE-IDENTITY PROOF : the wrapper 's
  count-then-fill policy ( the var-ascending outer loop ) consumes the
  SET the condensed rows answer -- the emission rows come out
  identical , the condensed row 's internal order never reaching the
  output ( the gates confirm : the native parity clean ) .
* GATES ( the ported tree , the hand-rolled build/Makefile -j1 ) :
  units 6495/0 , selftest 208/0 , demo 206/0 , --fuzz=100 0 , --
  fuzz=100 --fuzz-cfg=random 0 , --fuzz-kernels=8000 clean , THE
  STRONG GATE --fuzz=100 --fuzz-from=601 --fuzz-native=100 --fuzz-
  cfg=random : 0 failures ( the C+asm x -O0/-O2 byte-compare against
  the oracle -- the condensed ride changes NOTHING observable ) .
* the box notes : -j4 OOMs ( -j1 rides ) , the Makefile is the
  hand-rolled one ( tabs , no header deps -- TOUCH src/tu/*.cpp after
  header edits , the stale-binary pitfall ) .

## The goto-minimization round ( this round , 2026-12-11 -- fb112e3 's ask )

* The author 's task commits : 5c3969b pasted the emitted
  aa11_collatz.c ( the reference target ) , fb112e3 removed it with
  the line " the string upstream has tasks to do , such as AES , but
  this upstream also has task of minimizing gotos in emitted C " ,
  and f5175aa carried the GHIDRA decompilation of the compiled
  collatz binary ( g++ O0 -- one do-while ( true ) , a big if/else ,
  a compound ` ( !bVar1 ) && ( local_18 == 1 ) ` exit test , six
  gotos left ) as the quality bar .
* WHAT SHIPPED ( emit_c_impl.hpp , four moves on try_if 's ladder ) :
  1. THE SHORT-CIRCUIT RECOVERY -- the || / && lowerings : ` A || B `
     lowers to cbr A ? merge : testB with testB: cbr B ? merge : rest
     , the merge reachable from BOTH guards ( the plain diamond 's
     floods overlap there and always refused ) . The composite
     ` if ( ( A ) || ( B ) ) { merge region } else { rest region } `
     is exact , the second guard 's body must be textless ( the fused
     compare rides the branch spelling ) , and when the join IS the
     second guard ( pdom was the consumed test ) the composite is the
     terminal flavor . The && mirror shares the false side . A region
     may reach past the walk 's set only through blocks in NO loop (
     the exit path past a guard chain -- claiming it inside the
     braces is the loop 's own exit , ` return ` closes it ) .
  2. THE TERMINAL-ARM FORM WITHOUT A JOIN -- the open thread from the
     silent-arm round , PAID : a branch whose arms both leave for
     good has pdom NONE , and the old ` j == NONE ` bail sat IN FRONT
     of the terminal ladder , killing it for exactly its own shape (
     the taildup 'd both-arms-return guards -- the form needs no join
     , that IS its point ) . The floods now ride the loop barriers
     only when the join does not exist .
  3. THE ENTRY-FIRST ARM WALKS -- walk() gained a ` first ` member :
     the trace layout chains the TAKEN arm 's blocks and can leave
     the other arm 's entry late in the order , which used to print a
     backward goto as the arm 's entry text ( the silent entry block
     jumping back to its own successor ) . Every if-arm walk now
     passes its head .
  4. THE LABEL SWEEP 's brace pass -- a goto whose target label sits
     past only blank/comment/CLOSING-BRACE lines is a fall-through in
     disguise ( the jump is the last statement of its block ) ; the
     sweep used to stop at the first ` } ` , leaving a ` goto L20 ; }
     L20 :; ` behind every structured diamond .
  AND the fifth , the guarded one : THE SHARED-SUFFIX CUT -- when the
  arms ' overlap is a common continuation ( both flow into the same
  region before the join , the guard chains the taildup pass fused )
  , cut both floods at the shared blocks , emit the diamond over the
  CUT parts , and let the shared region follow as the walk 's own
  next members -- gated by SIZE ( the overlap must dominate the
  exclusive parts ) : the ungated cut also fires on small join-pair
  overlaps ( the maxalt tails ) where the inner ladder structures
  them better INSIDE the arms ( the collatz measured 31 gotos
  ungated vs 22 gated ) . corpus-wide the gated cut is a clear win :
  142 gotos / 112 labels with it vs 150 / 120 without ( the collatz
  is the one file that pays a goto for the s1 if/else shape -- kept
  , the structural fidelity is the point ) .
* THE NUMBERS : the collatz audit 34 -> 22 gotos ( 32 -> 20 labels ,
  the guard ladder now ` if ( ( r8 != 0 ) || ( r4 != 1 ) ) { r9 = 1 ;
  } else { r9 = 0 ; } if ( ( r9 != 0 ) || ( r3 != 1 ) ) { <body> }
  else { prints ; return 0 ; } ` -- the Ghidra shape ) ; the corpus
  37 files 159 -> 142 gotos , 128 -> 112 labels ; the maxalt repro 's
  dead-text else ( ` goto L9 ; r4 = r5 ; goto L8 ; ` ) is now the
  clean ` else { r4 = r5 ; L8 :; } ` .
* THE GATES : units 6495/0 , selftest 208/0 , demo 206/0 ,
  --fuzz=100 window 0 failures , --fuzz=100 --fuzz-cfg=random 0 ,
  --fuzz-kernels=8000 clean , THE STRONG GATE --fuzz=100
  --fuzz-from=601 --fuzz-native=100 --fuzz-cfg=random 0 failures .
* STILL OPEN ( the goto remainder , all taildup artifacts ) : the
  fused even/odd + maxalt diamonds ( b12 's shape -- both paths '
  tails cbr into the SAME join pair ; the textbook answer is region
  duplication , emitting the shared pair once per arm -- Ghidra does
  exactly this ) ; the DUPLICATED s-active tests ( b13/b20 -- the
  source 's ` if ( s2 != 1 ) ` duplicated into both arms of the
  s1-diamond ; the emitted text carries two tests of the same
  predicate , exactly like Ghidra 's output ) ; the cross-edge gotos
  into the first maxalt diamond 's arms ( L44 -> L19 ) .

## The CLI round ( this round , 2026-12-11 -- 624b91c 's ask + 798e060 's note )

* 624b91c asked for the command line option to emit plain
  unstructured C and the option to create and fuzz test the C
  emitter . DELIVERED :
  - ` --emit=c-plain ` -- the .c artifact in the FLAT
    pre-structuring spelling ( labels + gotos , the structurer
    bypassed ) : emit_c gained the ` plain ` face ( emit_c_fn skips
    walk_structured and runs the flat emitter verbatim ) , the CLI
    grammar ( c , c-plain , asm , bc , exe ) , both artifact writes
    ( the --emit path and the --run matrix ) . the collatz : 34
    gotos / 32 labels / no constructs ( the structured face : 22 /
    20 / 16 braces ) .
  - ` --fuzz-c-emitter[=K] ` ( bare = 20 ) -- the differential fuzz
    of the C emitter itself : for the first K fuzz programs , BOTH
    faces are emitted ( fz<seed>.sc.c + fz<seed>.pc.c ) , built at
    -O0 and -O2 , run on the seed 's tape , and byte-compared
    against the oracle -- the faces are differential partners ( a
    misshaped construct fails the structured face only , a plan bug
    fails both -- exactly the split that pins whose bug it is ) .
    failures auto-save the repro ( fuzz_fail_<seed>.mjz / .flags /
    .in ) like the native gate . the selftest now carries K=4 of it
    ( next to the native gate 's 6 ) .
  - TWO of my own bugs on the way ( the sweep 's first draft ) : the
    .sc/.pc artifact extensions are not C to the driver ( ld read
    them as linker scripts -- the faces now spell .sc.c/.pc.c ) and
    the tape was never written ( every face mismatched on empty
    stdin ) -- both caught by the mode 's own first run .
* 798e060 's note ( " idk how gcc+ghidra O3 produced so much less
  gotoes " ) -- the answer logged as the next round 's direction :
  the O3 dump 's maxalt tests carry NO copy chains ( ` if ( max < v
  ) { max = v ; } ` clean ) because gcc-O3 COALESCES the
  phi-resolution copies away -- our destroy phase materializes 76
  copies ( 5 fused ) and the emitter prints them as arm text . the
  two levers : ( 1 ) the coalescing in regalloc ( the phi copies
  with equal-value sources are the same class the copy-fuser eats ,
  the taildup 'd chains are the leftover ) ; ( 2 ) region
  duplication in the emitter for the fused even/odd + maxalt
  diamonds ( the shared join pair , Ghidra duplicates it too ) .
* THE GATES ( the CLI round ) : units 6495/0 , selftest 208/0 ( the
  selftest now rides the c-emitter gate ) , demo 206/0 ,
  --fuzz=100 0 , --fuzz=100 --fuzz-cfg=random 0 , --fuzz-kernels=8000
  clean , --fuzz=30 --fuzz-c-emitter=30 ( 120 face-builds ) 0 ,
  THE COMBINED STRONG GATE --fuzz=100 --fuzz-from=601
  --fuzz-native=100 --fuzz-c-emitter=100 --fuzz-cfg=random 0
  failures .

## The vendor re-sync ( this round , 2026-12-11 )

* The author landed the vendor-sync + absorption rounds himself
  ( 8edb1e7 / 5a64a48 / 26ab350 -- origin/main == main @ 26ab350 )
  . the 0a90f1d String anchor 26ab350 cites is a rebuilt-history
  hash : classify the vendor by CONTENT ( the u128 block&ret AES
  face ) , never by hashes .
* THIS round re-vendored mjz_lib/ ( gitignored , rides the zip )
  as the byte-mirror of the RESTORED String fix tree : upstream 's
  635b3d6 re-land moved the cipher OUT of graph/opt/ to the
  mjz_lib ROOT ( mjz_lib/aes.hpp , the root umbrella 's own
  include ) but dropped the file itself -- the String side
  restored it ( u128 face , namespace stays graph_ns::opt_ns ) ,
  and the vendor mirrors that restored tree .
* Gates on the re-vendored tree ( cmake from the pip venv -- the
  box now HAS cmake ; ` cmake -S . -B build
  -DCMAKE_CXX_COMPILER=g++ ` + ` cmake --build build ` ) :
  units 6495/0 , selftest 208/0 , demo 206/0 , --fuzz=100 window
  0 mismatches , --fuzz-kernels=8000 clean , and the AES battery
  against the VENDORED copy ( seed 42 x 3000 = 18,028 checks , 0
  fails -- the vendor is the face minijzc compiles ) .
* No consumer-code changes this round ( the vendor is gitignored ;
  docs only ) .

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

## The vendor sync ( this round )

* The upstream e7b88a6 absorbed ( the author's AES-round vendor-sync
  notes ) -- merged clean with our local rounds. OUR vendored
  mjz_lib now mirrors the String fix branch @ 0a90f1d ( the u128
  block&ret face : the two cipher faces take the block as
  uintN_t<version_v,128> and answer a u128 -- upstream's own sync
  sat at the u256 AES-round state ; ours is the byte-identical
  mirror of String's mjz_lib , the author's anchor moves to his
  next re-land ) . gates on the synced vendor : units 6495/0 ,
  demo 206/0 , selftest 208/0 , --fuzz=100 window 0 mismatches ,
  --fuzz-kernels=8000 clean .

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

## The silent-arm round (the fz3.c ask: `if (c) {} else { L:; }`)

The author showed a fuzz-emitted main with three noise shapes -- the
empty else hosting the short-circuit merge's label, then-only ifs
with `else {}` braces, join labels nothing jumps to. NONE of it was
structure.hpp (the SESE engine only answers the tables; the shaping
is emit_c_impl's own ladder). The anatomy: `if (A && B) {}` lowers to
guard/operand branches + an empty body block + an empty merge; the
trace layout back-pushes the merges, the walk's backward-edge seeding
labels their join targets conservatively, and try_if counted REGION
BLOCKS (non-empty sets) not TEXT -- the empty braces printed to host
a label a routed goto needed. The round:

* try_if's dead-diamond case generalized to the SILENT-ARM ladder:
  an arm whose every member's body is dead/phi/elided and whose
  terminators are all unconditional Br cannot observably execute --
  its braces drop; BOTH arms silent collapses the whole branch to
  the guard's body plus bare labeled falls for the members a routed
  edge still enters (the kept fixpoint: goto-entered members plus
  wherever a kept Br lands, emitted via emit_plain after the
  construct). A live Copy never qualifies (phi resolution rides the
  arms) -- emits_nothing already knew.
* the unified implicit/dropped-arm gate: after_of_own over the FULL
  own set must be the join before any text is written (the ckpt-45
  lesson extended to dropped arms).
* the LABEL SWEEP (emit_c_fn, structured path only): phase 1 drops a
  jump whose target label is the next line (the back-pushed merges
  route to joins the walk emits one step later: `L3:; goto L4;
  L4:;`), phase 2 drops every label no remaining jump references --
  THE ORPHAN-LABEL THREAD BELOW IS CLOSED.
* bugrepro/empty_if.mjz is the repro ( `if (input() && len(t)) {}`
  etc ); -O1 now emits the two operand evaluations + a bare `L3:;`.
  Gates: units 6495/0, demo 206/0, selftest 208/0, --fuzz=100,
  --fuzz=200 --fuzz-cfg=random, parity 149 runs OK (real baseline --
  TOUCH+REBUILD for it, the stale-minijz trap is the Makefile's no-
  header-deps lesson), THE STRONG GATE --fuzz=100 --fuzz-from=601
  --fuzz-native=100 --fuzz-cfg=random: native-checked (C+asm x
  -O0/-O2): 100, 0 failures. aa13_cipher still exact (0 labels, 0
  gotos).

## The open threads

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
* THE TERMINAL-ARM-BEHIND-THE-JOIN-BAIL gap (the theory round's
  verified find): try_if's terminal-arm ladder (~line 964) sits
  BEHIND the `j == NONE` bail (~line 856) -- a branch whose arms
  BOTH return (the taildup'd guard shape, fz3's L73 / the sc7
  repro `if (0 > w) { w = w + 3 }` + a small tail) can never take
  the terminal then-only form even when it exists, because pdom
  is NONE (nothing post-dominates a both-arms-return branch) and
  the bail fires first. `if (r1 >= 0) goto L6;` could be
  `if (r1 < 0) { ... }`. The fix: run the terminal-arm checks
  BEFORE the join requirement (the form needs no join at all --
  that's its point). The verified anatomy alongside it: the &&
  lowering is a double test with a shared false-merge (left-test
  b0 / right-test b1 -> merge b3 -> join b4) -- try_if(b0)
  refuses on arm OVERLAP (the true-arm flood runs through the
  merge), the right-test's false edge b1->b3 is a genuine step-4
  cross edge, and with the result dead the merge is phi-DCE'd
  empty (the bare labeled block). A structured-condition recovery
  pass (re-synthesize `if (A && B)` from the two-guard pattern,
  the No-More-Gotos lineage) is the textbook answer if fewer
  corpus gotos are ever wanted.
