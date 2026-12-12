#pragma once
// === lox.hpp ==============================================
// THE LOX COMPILER -- the b8f2b92 ask , the 86e380d ruling , this
// session 's build ( the crafting-interpreters language , C++20 ,
// the author 's 0a89215 directive ) :
//
//   " btw dont forget to make a lox copiler , preferably in c++20 and
//     with good writing , and good error massages and no magic
//     constraint constants like code size or jump limit "
//
// USING SSA ( the ask 's whole point ) and in the mjz_lib style :
// every CFG fact rides the String graph kernels ( ssa.hpp 's banner
// names them ) , the IR / the AST / the pools follow the minijzc
// main tree 's arena discipline , and the no-magic-constants rule
// holds end to end ( vectors everywhere -- no code caps , no jump
// limits , no arity limits , no fixed frames , no interned-string
// ceiling ) .
//
// the tree :
//   source.hpp    the diagnostics face ( the caret renderer )
//   token.hpp     the token vocabulary
//   scanner.hpp   the lexer ( multi-error )
//   ast.hpp       the arena AST
//   parser.hpp    recursive descent + the Pratt ladder ( panic-mode )
//   resolve.hpp    the jlox resolver ( locals / cells / upvalue chains )
//   ir.hpp        the three-address IR + the pools
//   codegen.hpp    the AST -> pre-SSA CFG emitter
//   ssa.hpp       THE SSA RIDE ON THE STRING KERNELS ( placement +
//                 rename -- the condensed phi-placement twin )
//   destruct.hpp   THE DESTRUCT RIDE ( destroy_ssa 's parallel-copy
//                 resolution + the critical-edge splits )
//   value.hpp      the runtime values ( refcounted objects )
//   vm.hpp         the frame machine over the final code
//   printer.hpp    the IR dumps
//   program.hpp    the pipeline driver ( run / REPL / corpus )
//
// include order does not matter -- every header includes what it uses.

#include "lox/ast.hpp"
#include "lox/codegen.hpp"
#include "lox/destruct.hpp"
#include "lox/ir.hpp"
#include "lox/parser.hpp"
#include "lox/printer.hpp"
#include "lox/program.hpp"
#include "lox/resolve.hpp"
#include "lox/scanner.hpp"
#include "lox/source.hpp"
#include "lox/ssa.hpp"
#include "lox/token.hpp"
#include "lox/value.hpp"
#include "lox/vm.hpp"
