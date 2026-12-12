#pragma once
// === parser.hpp ========================================
// the parser -- recursive descent for statements , precedence-climbing
// ( the classic Pratt ladder ) for expressions , PANIC-MODE recovery
// for good multi-error reporting : on a bad statement the parser
// synchronizes ( consumes tokens until a statement boundary ) and
// keeps parsing , so one run reports every syntax fault . every
// " expected X " message names BOTH what it wanted and what it found ;
// every diagnostic points at the offending bytes with a caret span .
//
// the grammar is the book 's Lox ( chapters 4-13 complete ) :
//   program     -> declaration* EOF
//   declaration -> funDecl | classDecl | varDecl | statement
//   statement   -> exprStmt | printStmt | ifStmt | whileStmt | forStmt
//                | returnStmt | block
//   forStmt     -> desugars on the AST ( var? ; cond? ; incr? + while )
//   classDecl   -> "class" IDENT ( "<" IDENT )? "{" method* "}"
//   expr ladder -> assign < or < and < eq < cmp < term < factor < unary
//                < postfix ( . name , ( args ) ) < primary
// assignment is right-associative and target-checked ( a Var / a Get ) .

#include "ast.hpp"
#include "scanner.hpp"
#include "source.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mjz::lox_ns {

struct ParseResult {
  Ast ast{};
  Diags diags{};
};

struct Parser {
  const ScanResult &scan;
  const std::string_view src;
  Ast &A;
  Diags &D;
  uint32_t ti{0}; // the token cursor

  Parser(const ScanResult &s, std::string_view v, Ast &a, Diags &d)
      : scan(s), src(v), A(a), D(d) {}

  [[nodiscard]] const Tkn &tok() const noexcept { return scan.toks[ti]; }
  [[nodiscard]] const Tkn &adv() noexcept { return scan.toks[ti++]; }
  [[nodiscard]] bool at(Tk k) const noexcept { return tok().k == k; }
  bool eat(Tk k) noexcept {
    if (at(k)) {
      ++ti;
      return true;
    }
    return false;
  }
  [[nodiscard]] uint32_t intern_here() {
    const Tkn &t = tok();
    return A.intern_name(src, t.pos, t.len);
  }

  // the source span helpers -- every node 's [ pos , pos+len )
  [[nodiscard]] uint32_t pos_of(uint32_t e) const noexcept {
    return e < A.es.size() ? A.es[e].pos : tok().pos;
  }
  [[nodiscard]] uint32_t end_of(uint32_t e) const noexcept {
    return e < A.es.size() ? A.es[e].pos + A.es[e].len : tok().pos;
  }
  void span_of(Expr &e, uint32_t lhs, uint32_t rhs) noexcept {
    const uint32_t lo = pos_of(lhs), hi = end_of(rhs);
    e.pos = lo;
    e.len = hi > lo ? hi - lo : 1;
  }

  // -- diagnostics ----------------------------------------------------------
  void err(uint32_t pos, uint32_t len, std::string what) {
    D.add(pos, len, std::move(what));
  }
  [[nodiscard]] std::string found_of(const Tkn &t) const {
    if (t.k == Tk::End)
      return "end of file";
    if (t.k == Tk::Num)
      return "number '" + std::string(src.substr(t.pos, t.len)) + "'";
    if (t.k == Tk::Str)
      return "a string literal";
    return "'" + std::string(src.substr(t.pos, t.len)) + "'";
  }
  void want(std::string_view want) { // " expected X but found Y "
    const Tkn &t = tok();
    std::string what = "expected ";
    what += want;
    what += " but found ";
    what += found_of(t);
    err(t.pos, t.len ? t.len : 1, std::move(what));
  }
  void demand(Tk k, std::string_view spelling) {
    if (!eat(k))
      want(spelling);
  }
  // panic-mode ( the book 's synchronize ) : skip to a statement boundary
  void sync() noexcept {
    while (!at(Tk::End)) {
      if (ti && (scan.toks[ti - 1].k == Tk::Semi ||
                 scan.toks[ti - 1].k == Tk::RBr))
        return;
      switch (tok().k) {
      case Tk::KwClass:
      case Tk::KwFun:
      case Tk::KwVar:
      case Tk::KwFor:
      case Tk::KwIf:
      case Tk::KwPrint:
      case Tk::KwRet:
      case Tk::KwWhile:
        return;
      default:
        ++ti;
      }
    }
  }

  // -- the expression ladder ------------------------------------------------
  enum class Prec : uint8_t {
    None, Assign, Or, And, Eq, Cmp, Term, Factor, Unary, Call, Primary
  };
  [[nodiscard]] static Prec prec_of(Tk k) noexcept {
    switch (k) {
    case Tk::Eq: return Prec::Assign;
    case Tk::KwOr: return Prec::Or;
    case Tk::KwAnd: return Prec::And;
    case Tk::EqEq: case Tk::BangEq: return Prec::Eq;
    case Tk::Gt: case Tk::GtEq: case Tk::Lt: case Tk::LtEq: return Prec::Cmp;
    case Tk::Plus: case Tk::Minus: return Prec::Term;
    case Tk::Star: case Tk::Slash: return Prec::Factor;
    default: return Prec::None;
    }
  }
  static Prec up(Prec p) noexcept { return Prec(uint8_t(p) + 1); }

  uint32_t expr(Prec min) {
    // ( no End guard : the trailing-operator case must reach primary ,
    //   which reports " expected an expression but found end of file " )
    uint32_t lhs = unary();
    for (;;) {
      const Tk op = tok().k;
      const Prec p = prec_of(op);
      if (p == Prec::None || p < min)
        return lhs;
      ++ti; // consume the operator
      // assignment is RIGHT-associative : the rhs re-enters at the SAME
      // level ( a = b = c ) ; every other operator is left-associative
      const uint32_t rhs =
          op == Tk::Eq ? expr(Prec::Assign) : expr(up(p));
      Expr e{};
      if (op == Tk::Eq) { // assignment : target-checked , value = rhs
        const Ek tk = A.es[lhs].k;
        if (tk != Ek::Var && tk != Ek::Get) {
          err(pos_of(lhs), A.es[lhs].len,
              "invalid assignment target ( a variable or a property )");
          lhs = rhs;
          continue;
        }
        e.k = tk == Ek::Var ? Ek::Assign : Ek::Set;
        e.a = A.es[lhs].a; // Set : the object expr
        e.name = A.es[lhs].name;
        e.b = rhs;
        span_of(e, lhs, rhs);
      } else if (op == Tk::KwOr || op == Tk::KwAnd) {
        e.k = op == Tk::KwOr ? Ek::LogOr : Ek::LogAnd;
        e.a = lhs;
        e.b = rhs;
        span_of(e, lhs, rhs);
      } else {
        e.k = Ek::Bin;
        e.op = Bk(uint8_t(op == Tk::Plus      ? Bk::Add
                       : op == Tk::Minus   ? Bk::Sub
                       : op == Tk::Star    ? Bk::Mul
                       : op == Tk::Slash  ? Bk::Div
                       : op == Tk::EqEq   ? Bk::Eq
                       : op == Tk::BangEq ? Bk::Ne
                       : op == Tk::Lt     ? Bk::Lt
                       : op == Tk::LtEq   ? Bk::Le
                       : op == Tk::Gt     ? Bk::Gt
                                          : Bk::Ge));
        e.a = lhs;
        e.b = rhs;
        span_of(e, lhs, rhs);
      }
      A.es.push_back(e);
      lhs = uint32_t(A.es.size() - 1);
    }
  }

  uint32_t unary() {
    const Tkn t = tok();
    if (t.k == Tk::Bang || t.k == Tk::Minus) {
      ++ti;
      const uint32_t a = expr(Prec::Unary);
      Expr e{};
      e.k = Ek::Un;
      e.op = t.k == Tk::Bang ? Bk::Ne : Bk::Sub;
      e.a = a;
      e.pos = t.pos;
      e.len = (end_of(a) > t.pos ? end_of(a) - t.pos : 1);
      A.es.push_back(e);
      return uint32_t(A.es.size() - 1);
    }
    return postfix(primary());
  }

  uint32_t postfix(uint32_t base) {
    for (;;) {
      if (at(Tk::LP)) {
        ++ti;
        std::vector<uint32_t> args;
        if (!at(Tk::RP))
          for (;;) {
            if (at(Tk::End)) {
              want("')' after the argument list");
              break;
            }
            args.push_back(expr(Prec::None));
            if (!eat(Tk::Comma))
              break;
          }
        demand(Tk::RP, "')' after the argument list");
        Expr e{};
        e.k = Ek::Call;
        e.a = base;
        e.args = A.push_list(std::move(args));
        span_of(e, base, base);
        A.es.push_back(e);
        base = uint32_t(A.es.size() - 1);
        continue;
      }
      if (at(Tk::Dot)) {
        ++ti;
        if (!at(Tk::Ident)) {
          want("a property name after '.'");
          return base;
        }
        Expr e{};
        e.k = Ek::Get;
        e.a = base;
        e.name = intern_here();
        span_of(e, base, base);
        A.es.push_back(e);
        ++ti;
        base = uint32_t(A.es.size() - 1);
        continue;
      }
      return base;
    }
  }

  uint32_t primary() {
    const Tkn t = tok();
    switch (t.k) {
    case Tk::Num: {
      LitV v{};
      v.k = Lit::Num;
      v.num = t.num;
      A.lits.push_back(v);
      Expr e{};
      e.k = Ek::Lit;
      e.lit = uint32_t(A.lits.size() - 1);
      e.pos = t.pos;
      e.len = t.len;
      A.es.push_back(e);
      ++ti;
      return uint32_t(A.es.size() - 1);
    }
    case Tk::Str: {
      LitV v{};
      v.k = Lit::Str;
      v.s = str_payload(t);
      A.lits.push_back(v);
      Expr e{};
      e.k = Ek::Lit;
      e.lit = uint32_t(A.lits.size() - 1);
      e.pos = t.pos;
      e.len = t.len;
      A.es.push_back(e);
      ++ti;
      return uint32_t(A.es.size() - 1);
    }
    case Tk::KwTrue:
    case Tk::KwFalse:
    case Tk::KwNil: {
      LitV v{};
      v.k = t.k == Tk::KwTrue ? Lit::True
            : t.k == Tk::KwFalse ? Lit::False : Lit::Nil;
      A.lits.push_back(v);
      Expr e{};
      e.k = Ek::Lit;
      e.lit = uint32_t(A.lits.size() - 1);
      e.pos = t.pos;
      e.len = t.len;
      A.es.push_back(e);
      ++ti;
      return uint32_t(A.es.size() - 1);
    }
    case Tk::Ident: {
      Expr e{};
      e.k = Ek::Var;
      e.name = intern_here();
      e.pos = t.pos;
      e.len = t.len;
      A.es.push_back(e);
      ++ti;
      return uint32_t(A.es.size() - 1);
    }
    case Tk::KwThis: {
      Expr e{};
      e.k = Ek::This;
      e.pos = t.pos;
      e.len = t.len;
      A.es.push_back(e);
      ++ti;
      return uint32_t(A.es.size() - 1);
    }
    case Tk::KwSuper: {
      Expr e{};
      e.k = Ek::Super;
      e.pos = t.pos;
      e.len = t.len;
      ++ti;
      demand(Tk::Dot, "'.' after 'super'");
      if (!at(Tk::Ident)) {
        want("a method name after 'super.'");
        e.name = 0;
      } else {
        e.name = intern_here();
        ++ti;
        e.len = tok().pos - e.pos + tok().len; // the span grows to the name
      }
      A.es.push_back(e);
      return uint32_t(A.es.size() - 1);
    }
    case Tk::LP: {
      ++ti;
      const uint32_t in = expr(Prec::None);
      demand(Tk::RP, "')' after the expression");
      if (in) { // the grouping node carries the parens ' span
        const uint32_t l = t.pos;
        const uint32_t r = tok().pos + (tok().len ? tok().len : 1);
        A.es[in].pos = l;
        A.es[in].len = r > l ? r - l : 1;
      }
      return in; // grouping adds no node of its own
    }
    case Tk::End:
      want("an expression"); // the EOF wants an expression too ( the
      return 0;               // trailing-operator case reports itself )
    default:
      want("an expression");
      if (!at(Tk::End))
        ++ti; // consume the bad token so recovery makes progress
      return 0;
    }
  }

  // the Str token 's already-unescaped text : the scanner 's strs pool
  // is in Str-token order ; count the Str tokens before this one
  [[nodiscard]] std::string str_payload(const Tkn &t) const {
    uint32_t idx = 0;
    bool hit = false;
    for (const Tkn &x : scan.toks) {
      if (x.k == Tk::Str) {
        if (x.pos == t.pos) {
          hit = true;
          break;
        }
        ++idx;
      }
    }
    return hit ? scan.strs[idx] : std::string{};
  }

  // -- statements ------------------------------------------------------------
  uint32_t statement() {
    switch (tok().k) {
    case Tk::KwPrint: {
      const uint32_t pos = adv().pos;
      const uint32_t e = expr(Prec::None);
      demand(Tk::Semi, "';' after the value");
      Stmt s{};
      s.k = Sk::Print;
      s.e = e;
      s.pos = pos;
      A.ss.push_back(s);
      return uint32_t(A.ss.size() - 1);
    }
    case Tk::LBr:
      return block();
    case Tk::KwIf: {
      const uint32_t pos = adv().pos;
      demand(Tk::LP, "'(' after 'if'");
      const uint32_t cond = expr(Prec::None);
      demand(Tk::RP, "')' after the if condition");
      const uint32_t then = statement();
      uint32_t els = 0;
      if (eat(Tk::KwElse))
        els = statement();
      Stmt s{};
      s.k = Sk::If;
      s.e = cond;
      s.a = then;
      s.b = els;
      s.pos = pos;
      A.ss.push_back(s);
      return uint32_t(A.ss.size() - 1);
    }
    case Tk::KwWhile: {
      const uint32_t pos = adv().pos;
      demand(Tk::LP, "'(' after 'while'");
      const uint32_t cond = expr(Prec::None);
      demand(Tk::RP, "')' after the while condition");
      const uint32_t body = statement();
      Stmt s{};
      s.k = Sk::While;
      s.e = cond;
      s.a = body;
      s.pos = pos;
      A.ss.push_back(s);
      return uint32_t(A.ss.size() - 1);
    }
    case Tk::KwFor: { // desugar : var? ; cond? ; incr?  ->  while
      const uint32_t pos = adv().pos;
      demand(Tk::LP, "'(' after 'for'");
      std::vector<uint32_t> kids;
      if (eat(Tk::Semi)) {
        // no initializer
      } else if (at(Tk::KwVar)) {
        kids.push_back(var_decl()); // consumes its own ';'
      } else {
        const uint32_t e = expr(Prec::None);
        demand(Tk::Semi, "';' after the loop initializer");
        Stmt s{};
        s.k = Sk::Expr;
        s.e = e;
        s.pos = e ? A.es[e].pos : pos;
        A.ss.push_back(s);
        kids.push_back(uint32_t(A.ss.size() - 1));
      }
      uint32_t cond = 0;
      if (!at(Tk::Semi))
        cond = expr(Prec::None);
      demand(Tk::Semi, "';' after the loop condition");
      uint32_t incr = 0;
      if (!at(Tk::RP))
        incr = expr(Prec::None);
      demand(Tk::RP, "')' after the for clauses");
      const uint32_t body = statement();
      std::vector<uint32_t> wk{body};
      if (incr) {
        Stmt s{};
        s.k = Sk::Expr;
        s.e = incr;
        s.pos = A.es[incr].pos;
        A.ss.push_back(s);
        wk.push_back(uint32_t(A.ss.size() - 1));
      }
      const uint32_t wbody = emit_block(A.push_list(std::move(wk)));
      Stmt w{};
      w.k = Sk::While;
      w.e = cond; // 0 = no condition : the loop runs until return
      w.a = wbody;
      w.pos = pos;
      A.ss.push_back(w);
      kids.push_back(uint32_t(A.ss.size() - 1));
      return emit_block(A.push_list(std::move(kids)));
    }
    case Tk::KwRet: {
      const uint32_t pos = adv().pos;
      uint32_t e = 0;
      if (!at(Tk::Semi))
        e = expr(Prec::None);
      demand(Tk::Semi, "';' after the return value");
      Stmt s{};
      s.k = Sk::Ret;
      s.e = e;
      s.pos = pos;
      A.ss.push_back(s);
      return uint32_t(A.ss.size() - 1);
    }
    default: {
      if (at(Tk::End))
        return 0;
      const uint32_t before = uint32_t(D.list.size());
      const uint32_t e = expr(Prec::None);
      demand(Tk::Semi, "';' after the expression");
      if (D.list.size() != before)
        sync();
      Stmt s{};
      s.k = Sk::Expr;
      s.e = e;
      s.pos = e ? A.es[e].pos : tok().pos;
      A.ss.push_back(s);
      return uint32_t(A.ss.size() - 1);
    }
    }
  }

  uint32_t block() {
    const uint32_t pos = adv().pos; // the '{'
    std::vector<uint32_t> kids;
    while (!at(Tk::RBr) && !at(Tk::End))
      kids.push_back(declaration());
    demand(Tk::RBr, "'}' at the end of the block");
    return emit_block(A.push_list(std::move(kids)), pos);
  }

  uint32_t emit_block(uint32_t list, uint32_t pos = 0) {
    Stmt s{};
    s.k = Sk::Block;
    s.a = list;
    s.pos = pos;
    A.ss.push_back(s);
    return uint32_t(A.ss.size() - 1);
  }

  uint32_t var_decl() { // at 'var'
    const uint32_t pos = adv().pos;
    if (!at(Tk::Ident)) {
      want("a variable name after 'var'");
      return 0;
    }
    const uint32_t name = intern_here();
    ++ti;
    uint32_t init = 0;
    if (eat(Tk::Eq))
      init = expr(Prec::Assign);
    demand(Tk::Semi, "';' after the variable declaration");
    Stmt s{};
    s.k = Sk::Var;
    s.name = name;
    s.e = init;
    s.pos = pos;
    A.ss.push_back(s);
    return uint32_t(A.ss.size() - 1);
  }

  uint32_t fun_decl() { // at 'fun'
    const uint32_t pos = adv().pos;
    if (!at(Tk::Ident)) {
      want("a function name after 'fun'");
      return 0;
    }
    const uint32_t fn = fun_body("function", pos);
    Stmt s{};
    s.k = Sk::Fun;
    s.fn = fn;
    s.pos = pos;
    A.ss.push_back(s);
    return uint32_t(A.ss.size() - 1);
  }

  // the shared function shape : name ( params? ) { body }
  uint32_t fun_body(const char *kind, uint32_t pos) {
    FunNode f{};
    f.pos = pos;
    f.name = intern_here();
    ++ti;
    demand(Tk::LP, std::string("'(' after the ") + kind + " name");
    std::vector<uint32_t> params;
    if (!at(Tk::RP))
      for (;;) {
        if (!at(Tk::Ident)) {
          want("a parameter name");
          break;
        }
        params.push_back(intern_here());
        ++ti;
        if (!eat(Tk::Comma))
          break;
      }
    demand(Tk::RP, "')' after the parameters");
    if (!at(Tk::LBr)) {
      want(std::string("'{' before the ") + kind + " body");
      return 0;
    }
    const uint32_t body = block();
    f.params = std::move(params);
    f.body = body;
    A.fns.push_back(std::move(f));
    return uint32_t(A.fns.size() - 1);
  }

  uint32_t class_decl() { // at 'class'
    const uint32_t pos = adv().pos;
    if (!at(Tk::Ident)) {
      want("a class name after 'class'");
      return 0;
    }
    const uint32_t name = intern_here();
    ++ti;
    uint32_t sup = 0;
    if (eat(Tk::Lt)) {
      if (!at(Tk::Ident)) {
        want("a superclass name after '<'");
      } else {
        Expr e{};
        e.k = Ek::Var;
        e.name = intern_here();
        e.pos = tok().pos;
        e.len = tok().len;
        A.es.push_back(e);
        sup = uint32_t(A.es.size() - 1);
        ++ti;
      }
    }
    demand(Tk::LBr, "'{' before the class body");
    std::vector<uint32_t> methods;
    while (!at(Tk::RBr) && !at(Tk::End))
      methods.push_back(method_decl());
    demand(Tk::RBr, "'}' at the end of the class body");
    Stmt s{};
    s.k = Sk::Class;
    s.name = name;
    s.sup = sup;
    s.kids = A.push_list(std::move(methods));
    s.pos = pos;
    A.ss.push_back(s);
    return uint32_t(A.ss.size() - 1);
  }

  uint32_t method_decl() {
    const uint32_t pos = tok().pos;
    if (!at(Tk::Ident)) {
      want("a method name");
      if (!at(Tk::End) && !at(Tk::RBr))
        ++ti;
      return 0;
    }
    return fun_body("method", pos);
  }

  uint32_t declaration() {
    if (at(Tk::KwVar))
      return var_decl();
    if (at(Tk::KwFun))
      return fun_decl();
    if (at(Tk::KwClass))
      return class_decl();
    return statement();
  }
};

[[nodiscard]] inline ParseResult parse(const ScanResult &scan,
                                       std::string_view src) {
  ParseResult R{};
  // node 0 of both arenas : the reserved " nothing " ( Class sup 0 = no
  // superclass ; Ret e 0 = void return ; expr 0 = the nil placeholder )
  {
    LitV v{};
    v.k = Lit::Nil;
    R.ast.lits.push_back(v);
    Expr nil{};
    nil.k = Ek::Lit;
    nil.lit = 0;
    nil.len = 1;
    R.ast.es.push_back(nil);
    Stmt none{};
    R.ast.ss.push_back(none);
    FunNode dummy{}; // fns[0] is RESERVED ( the script owns M.fns[0] ;
    R.ast.fns.push_back(dummy); // user functions start at 1 )
  }
  Ast &A = R.ast;
  Diags &D = R.diags;
  Parser P{scan, src, A, D};
  std::vector<uint32_t> kids;
  while (!P.at(Tk::End))
    kids.push_back(P.declaration());
  R.ast.root = [&]() {
    Stmt s{};
    s.k = Sk::Block;
    s.a = A.push_list(std::move(kids));
    A.ss.push_back(s);
    return uint32_t(A.ss.size() - 1);
  }();
  return R;
}

} // namespace mjz::lox_ns
