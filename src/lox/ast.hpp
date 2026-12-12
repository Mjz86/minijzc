#pragma once
// === ast.hpp ========================================
// the AST -- an arena of flat nodes with indices instead of pointers
// ( the minijz main tree 's own discipline : constexpr friendly ,
// cache dense , one flat struct per node family with fields reused
// per kind ) . every node carries a source span ( pos / len ) so the
// resolver 's and codegen 's diagnostics point at real source bytes .
//
// pools ( no node copies its own storage unless it must ) :
//   names : the interned identifier spellings ( source order )
//   lits  : the literal payloads ( number values + the scanner 's
//           already-unescaped string texts )
//   lists : the list pool -- argument lists , statement lists , the
//           method table -- one growing vector of vectors , the
//           statements reference their list by index
//   fns   : the function table ( hoist order ) -- every ` fun ` and
//           every class method lands here exactly once

#include "token.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mjz::lox_ns {

// -- expressions ----------------------------------------------------------
enum class Ek : uint8_t {
  Lit,    // a literal : the payload pool index rides .lit
  Var,    // an identifier use : .name
  LogOr,  // a || b  -- CFG branches ; the VALUE is an operand 's
  LogAnd, // a && b
  Bin,    // + - * / == != < <= > >= : .a .b with .b ALSO the operator
  Un,     // ! - : .a with .b the operator ( Ne = ! , Sub = - )
  Call,   // callee .a , args list .args
  Get,    // obj.name : .a .name
  Set,    // obj.name = value : .a .name .b
  This,   // this
  Super,  // super.name : .name ( a Call on it binds the method )
  Assign  // target-name = value : .name .b
};

enum class Bk : uint8_t {
  Add, Sub, Mul, Div, Eq, Ne, Lt, Le, Gt, Ge
};

enum class Lit : uint8_t { Nil, False, True, Num, Str };

struct LitV { // one literal payload
  Lit k{};
  double num{};
  std::string s{};
};

struct Expr {
  Ek k{};
  Bk op{};      // Bin / Un : the operator
  uint32_t a{}, b{};    // children
  uint32_t lit{};       // Lit : the payload pool index
  uint32_t name{};      // Var / Get / Set / Super / Assign : names index
  uint32_t args{};      // Call : the argument list index
  uint32_t pos{};      // byte offset of the expression 's first token
  uint32_t len{1};     // byte length ( the diagnostics ' caret span )
};

// -- statements -----------------------------------------------------------
enum class Sk : uint8_t {
  Expr,   // expression ;
  Var,    // var name = init ;
  Print,  // print expr ;
  Block,  // { stmts }  -- the kid list rides .a
  If,     // if ( cond ) then .a  [ else .b ]
  While,  // while ( cond ) body .a
  Fun,    // fun ... : the fns-table index .fn
  Ret,    // return [ expr ] ;
  Class   // class name [ < super ] { methods } : .sup the superclass
          // expr ( 0 = none ) , .kids the method list ( fns indices )
};

struct Stmt {
  Sk k{};
  uint32_t name{};   // Var / Class : the declared name
  uint32_t e{};      // the primary expression ( 0 = none )
  uint32_t a{}, b{}; // Block : kids list ; If : then / else ; While : body
  uint32_t fn{};     // Fun : the fns index
  uint32_t sup{};    // Class : the superclass expr ( 0 = none )
  uint32_t kids{};   // Class : the method list index ( fns indices )
  uint32_t pos{};    // byte offset of the statement 's first token
};

struct FunNode { // one parsed ` fun ` / method -- a function table entry
  uint32_t name{};                // names index
  std::vector<uint32_t> params{}; // names indices
  uint32_t body{};                // the Block stmt ( ss index )
  uint32_t pos{};                 // the keyword 's offset
};

struct Ast {
  std::vector<Expr> es{};   // expression arena ( 0 = the reserved nil )
  std::vector<Stmt> ss{};   // statement arena ( 0 = the reserved none )
  std::vector<FunNode> fns{};        // function table ( hoist order )
  std::vector<std::string> names{}; // the interned identifier pool
  std::vector<LitV> lits{};          // the literal payload pool
  std::vector<std::vector<uint32_t>> lists{}; // the list pool
  uint32_t root{}; // the top Block stmt

  uint32_t intern_name(std::string_view src, uint32_t pos, uint32_t len) {
    std::string s{src.substr(pos, len)};
    for (uint32_t i = 0; i < names.size(); ++i)
      if (names[i] == s)
        return i;
    names.push_back(std::move(s));
    return uint32_t(names.size() - 1);
  }
  uint32_t push_list(std::vector<uint32_t> l) {
    lists.push_back(std::move(l));
    return uint32_t(lists.size() - 1);
  }
};

} // namespace mjz::lox_ns
