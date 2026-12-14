#pragma once
// === lang.hpp =============================================
// THE SANE BASIC LANG -- the qhi frontend ( the author 's " i dont
// wanna write IR by hand with basicblocks " ) . the source compiles
// to THE SAME multi-exit IR the text form spells -- the blocks are
// MINTED by the lowering , never written by hand :
//
//   fn main() {
//     var x = 7
//     var y = may_throw(x) catch e { print e  return }
//     print y + 1
//   }
//
// the surface :
//   fn NAME ( "inout"? NAME , ... ) { stmts }    the functions ( the
//     call graph must be a DAG -- recursion is rejected )
//   var x = e         the fresh init ( requires x uninitialized )
//   x = e             the assign ( requires x initialized )
//   drop(x) / init(x) THE QUALIFIER CALLS ( the spec 's ordinary
//     functions : drop requires init and uninitializes ; init requires
//     uninit and initializes )
//   print e | if e {} else {} | while e {} | return e?
//   the CALLS -- a call IS the multi-exit instruction :
//     var y = may_throw(x)                    no catch : PROPAGATES
//     var y = may_throw(x) catch e { .. }     the try : e = the
//     y = f(a , inout b) catch e { .. }       edge-defined error value
//     may_throw(x) catch e { .. }              ( the one-arg unpack )
//   the expressions : literals , vars , + - * and the comparisons
//   ( < <= > >= == != , minting 0/1 ) . uint64 wraparound . no unary
//   minus , no division ( v1 ) . ` # ` comments , newlines are
//   whitespace , ` ; ` optional .
//
// THE SEMANTIC ANALYSIS IS THE STATE WALK : the lowering tracks the
// must-init list ( the drop order 's source ) + the maybe-set per
// program point -- merges intersect , loops iterate to the fixpoint --
// and rejects what the spec rejects ( the maybe reads , init-on-init ,
// drop-on-uninit , the inout aliasing ) . the constructed IR is then
// validated by THE SAME SSA qualifier face ( the kernel uninit + the
// drop-def fixpoint ) -- the two views must agree , the tests assert .
//
// THE FUNCTIONS INLINE : the params copy into fresh slots ( the
// scoped name map keeps the caller 's and callee 's vars apart ) ,
// each return writes the RECEPTACLE ( the ordinary SSA merges the
// multiple returns -- no edge machinery needed for that ) , the inout
// slots copy back on the normal return , and the internal calls
// inherit the caller 's catch context ( the error value rides the
// throw edge as the branch outs -- the unpack at the catch , the slot
// override per origin edge , the EXISTING kernel face ) . THE INOUT
// THROW CONTRACT ( on throw the inout args uninit ) : the catch top
// materializes a REAL drop for each inout arg -- the arm 's state and
// the SSA agree ; on the uncaught path the caller 's var sits in the
// combined reverse-init order and the cleanup chain drops it exactly
// once .
//
// THE CLEANUP GENERATION ( the spec 's dominance-based unwind ) : every
// propagating call records an UNWIND POINT -- ( the call block , the
// must-init list at the call ) . the chains are built as a SUFFIX TRIE
// over the lists in INIT ORDER : the shared prefix -- the vars
// initialized before BOTH points , exactly what the dominator tree 's
// common ancestor owes -- becomes ONE shared drop block , entered from
// every unwind path that owes it : the drops run once per unwind
// regardless of the origin , the merge is the dominance-based sharing
// the spec asks for ( NOT lexical nesting , NOT post-dominance ) .
// the trie 's root is the program 's ONE unwind exit -- reaching it is
// the UNWOUND termination ( the uncaught throw ) .

#include "graph_lib.hpp"
#include "ir.hpp"
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace qhi_ns {

// ------------------------- the errors -------------------------
struct LangError {
  std::string msg;
  size_t line{}, col{};
};

// ------------------------- the AST -------------------------
struct Expr;
using ExprP = std::unique_ptr<Expr>;

struct Expr {
  enum Kind { Num, Var, Bin, Call } kind{Num};
  uint64_t num{};                    // Num
  std::string name;                  // Var | Call : the callee | Bin : the op
  std::vector<ExprP> args;           // Call
  std::vector<bool> arg_inout;       // Call : per arg
  ExprP lhs, rhs;                    // Bin
  size_t line{}, col{};
};

enum class StmtKind { VarInit, Assign, Drop, Init, Print, If, While, Return, BareCall };
struct Stmt;
using StmtP = std::unique_ptr<Stmt>;
struct Stmt {
  StmtKind kind{StmtKind::VarInit};
  std::string target;             // VarInit/Assign/Drop/Init : the var
  ExprP value;                     // the rhs / the cond / the call
  std::vector<StmtP> body;          // If : then | While : the body
  std::vector<StmtP> orelse;        // If : the else
  std::string catch_var;            // "" : unnamed catch
  bool catch_present{};
  std::vector<StmtP> catch_body;    // the arm
  size_t line{}, col{};
};

struct FnAst {
  std::string name;
  std::vector<std::pair<bool, std::string>> params; // ( inout , name )
  std::vector<StmtP> body;
  size_t line{}, col{};
};

struct LangAst {
  std::vector<std::unique_ptr<FnAst>> fns;
};

// ------------------------- the scanner -------------------------
struct LToken {
  enum Kind { Id, Num, Punc, End } kind{End};
  std::string text;
  size_t line{}, col{};
};

inline std::vector<LToken> scan_lang(const std::string &src) {
  std::vector<LToken> out;
  size_t i = 0, line = 1, col = 1;
  const size_t n = src.size();
  const auto adv = [&](size_t k) {
    for (size_t j = 0; j < k; ++j) {
      if (src[i + j] == '\n') {
        line++;
        col = 1;
      } else
        col++;
    }
    i += k;
  };
  while (i < n) {
    const char c = src[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      adv(1);
      continue;
    }
    if (c == '#') {
      while (i < n && src[i] != '\n')
        adv(1);
      continue;
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
      size_t j = 0;
      while (i + j < n && ((src[i + j] >= 'a' && src[i + j] <= 'z') ||
                           (src[i + j] >= 'A' && src[i + j] <= 'Z') ||
                           (src[i + j] >= '0' && src[i + j] <= '9') ||
                           src[i + j] == '_'))
        j++;
      out.push_back({LToken::Id, src.substr(i, j), line, col});
      adv(j);
      continue;
    }
    if (c >= '0' && c <= '9') {
      size_t j = 0;
      while (i + j < n && src[i + j] >= '0' && src[i + j] <= '9')
        j++;
      out.push_back({LToken::Num, src.substr(i, j), line, col});
      adv(j);
      continue;
    }
    if (i + 1 < n) {
      const char d = src[i + 1];
      if ((c == '<' && d == '=') || (c == '>' && d == '=') ||
          (c == '=' && d == '=') || (c == '!' && d == '=')) {
        out.push_back({LToken::Punc, src.substr(i, 2), line, col});
        adv(2);
        continue;
      }
    }
    out.push_back({LToken::Punc, std::string(1, c), line, col});
    adv(1);
  }
  out.push_back({LToken::End, "", line, col});
  return out;
}

// ------------------------- the parser -------------------------
class LangParser {
  std::vector<LToken> toks;
  size_t pos{};
  LangError &err;
  bool bad{};

  const LToken &peek(size_t k = 0) const {
    return toks[std::min(pos + k, toks.size() - 1)];
  }
  const LToken &take() { return toks[pos < toks.size() - 1 ? pos++ : pos]; }
  bool at_punc(const char *p) const {
    return peek().kind == LToken::Punc && peek().text == p;
  }
  bool at_kw(const char *k) const {
    return peek().kind == LToken::Id && peek().text == k;
  }
  bool eat_punc(const char *p) {
    if (at_punc(p)) {
      take();
      return true;
    }
    return false;
  }
  bool eat_kw(const char *k) {
    if (at_kw(k)) {
      take();
      return true;
    }
    return false;
  }
  void fail(const std::string &m, const LToken &t) {
    if (!bad) {
      err = {m, t.line, t.col};
      bad = true;
    }
  }

public:
  explicit LangParser(const std::string &src, LangError &e)
      : toks(scan_lang(src)), err(e) {}
  bool ok() const { return !bad; }

  std::unique_ptr<LangAst> parse() {
    auto ast = std::make_unique<LangAst>();
    while (peek().kind != LToken::End && !bad)
      ast->fns.push_back(parse_fn());
    return ast;
  }

private:
  std::unique_ptr<FnAst> parse_fn() {
    auto fn = std::make_unique<FnAst>();
    fn->line = peek().line;
    fn->col = peek().col;
    if (!eat_kw("fn"))
      fail("a program is a list of functions ( 'fn name(...) { ... }' )",
           peek());
    if (peek().kind != LToken::Id)
      fail("fn wants a name", peek());
    fn->name = take().text;
    if (!eat_punc("("))
      fail("fn wants '(' after the name", peek());
    while (!at_punc(")") && peek().kind != LToken::End && !bad) {
      const bool inout = eat_kw("inout");
      if (peek().kind != LToken::Id)
        fail("a parameter is a name ('inout' marks by-reference)", peek());
      fn->params.emplace_back(inout, take().text);
      if (!eat_punc(","))
        break;
    }
    if (!eat_punc(")"))
      fail("the parameter list closes with ')'", peek());
    parse_block_into(fn->body);
    return fn;
  }

  void parse_block_into(std::vector<StmtP> &out) {
    if (!eat_punc("{")) {
      fail("a block opens with '{'", peek());
      return;
    }
    while (!at_punc("}") && peek().kind != LToken::End && !bad) {
      if (eat_punc(";"))
        continue; // the optional separators
      out.push_back(parse_stmt());
    }
    if (!eat_punc("}"))
      fail("the block closes with '}'", peek());
  }

  StmtP parse_stmt() {
    auto s = std::make_unique<Stmt>();
    s->line = peek().line;
    s->col = peek().col;
    const LToken &t = peek();
    if (t.kind == LToken::Id) {
      const std::string &w = t.text;
      if (w == "var") {
        take();
        s->kind = StmtKind::VarInit;
        if (peek().kind != LToken::Id)
          fail("var wants a name", peek());
        s->target = take().text;
        if (!eat_punc("="))
          fail("var wants '= expression'", peek());
        s->value = parse_expr();
        eat_punc(";");
        maybe_catch(s);
        return s;
      }
      if (w == "drop" || w == "init") {
        take();
        s->kind = w == "drop" ? StmtKind::Drop : StmtKind::Init;
        if (!eat_punc("("))
          fail(w + " wants '('", peek());
        if (peek().kind != LToken::Id)
          fail(w + " wants a variable name", peek());
        s->target = take().text;
        if (!eat_punc(")"))
          fail(w + " closes with ')'", peek());
        eat_punc(";");
        return s;
      }
      if (w == "print") {
        take();
        s->kind = StmtKind::Print;
        s->value = parse_expr();
        eat_punc(";");
        return s;
      }
      if (w == "return") {
        take();
        s->kind = StmtKind::Return;
        if (!at_punc("}") && !at_punc(";") && peek().kind != LToken::End)
          s->value = parse_expr();
        eat_punc(";");
        return s;
      }
      if (w == "if") {
        take();
        s->kind = StmtKind::If;
        s->value = parse_expr();
        parse_block_into(s->body);
        if (eat_kw("else")) {
          if (at_kw("if")) { // the else-if sugar
            s->orelse.push_back(parse_stmt());
          } else
            parse_block_into(s->orelse);
        }
        return s;
      }
      if (w == "while") {
        take();
        s->kind = StmtKind::While;
        s->value = parse_expr();
        parse_block_into(s->body);
        return s;
      }
      if (peek(1).kind == LToken::Punc && peek(1).text == "=") {
        take(); // NAME
        take(); // =
        s->kind = StmtKind::Assign;
        s->target = t.text;
        s->value = parse_expr();
        eat_punc(";");
        maybe_catch(s);
        return s;
      }
      if (peek(1).kind == LToken::Punc && peek(1).text == "(") {
        s->kind = StmtKind::BareCall;
        s->value = parse_expr();
        eat_punc(";");
        maybe_catch(s);
        return s;
      }
      fail("cannot parse this statement ( var x = e | x = e | drop(x) | "
           "init(x) | print e | if | while | return | a call )",
           t);
      return s;
    }
    fail(t.kind == LToken::Num
             ? "an expression is not a statement here -- print it or assign it"
             : "cannot parse this statement",
         t);
    return s;
  }

  // the try face : a call followed by 'catch [name] { arm }'
  void maybe_catch(StmtP &s) {
    if (!at_kw("catch"))
      return;
    take();
    s->catch_present = true;
    if (peek().kind == LToken::Id)
      s->catch_var = take().text;
    if (!s->value || s->value->kind != Expr::Call)
      fail("catch binds to a call ( 'x = may_throw(y) catch e { ... }' )",
           peek());
    parse_block_into(s->catch_body);
  }

  ExprP parse_expr() { return parse_cmp(); }
  ExprP parse_cmp() {
    ExprP lhs = parse_add();
    while (peek().kind == LToken::Punc &&
           (peek().text == "<" || peek().text == "<=" || peek().text == ">" ||
            peek().text == ">=" || peek().text == "==" ||
            peek().text == "!=") &&
           !bad) {
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Bin;
      e->name = take().text;
      e->lhs = std::move(lhs);
      e->rhs = parse_add();
      lhs = std::move(e);
    }
    return lhs;
  }
  ExprP parse_add() {
    ExprP lhs = parse_mul();
    while ((at_punc("+") || at_punc("-")) && !bad) {
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Bin;
      e->name = take().text;
      e->lhs = std::move(lhs);
      e->rhs = parse_mul();
      lhs = std::move(e);
    }
    return lhs;
  }
  ExprP parse_mul() {
    ExprP lhs = parse_primary();
    while (at_punc("*") && !bad) {
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Bin;
      e->name = take().text;
      e->lhs = std::move(lhs);
      e->rhs = parse_primary();
      lhs = std::move(e);
    }
    return lhs;
  }
  ExprP parse_primary() {
    const LToken &t = peek();
    if (t.kind == LToken::Num) {
      take();
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Num;
      uint64_t v = 0;
      for (char c : t.text)
        v = v * 10 + uint64_t(c - '0');
      e->num = v;
      e->line = t.line;
      e->col = t.col;
      return e;
    }
    if (t.kind == LToken::Id) {
      if (peek(1).kind == LToken::Punc && peek(1).text == "(") {
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Call;
        e->name = take().text;
        e->line = t.line;
        e->col = t.col;
        take(); // (
        while (!at_punc(")") && peek().kind != LToken::End && !bad) {
          e->arg_inout.push_back(eat_kw("inout"));
          e->args.push_back(parse_expr());
          if (!eat_punc(","))
            break;
        }
        if (!eat_punc(")"))
          fail("the argument list closes with ')'", peek());
        return e;
      }
      take();
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Var;
      e->name = t.text;
      e->line = t.line;
      e->col = t.col;
      return e;
    }
    if (at_punc("(")) {
      take();
      ExprP inner = parse_expr();
      if (!eat_punc(")"))
        fail("the parenthesized expression closes with ')'", peek());
      return inner;
    }
    fail("an expression is a number , a name , a call , or a binary op", t);
    return std::make_unique<Expr>();
  }
};

// ------------------------- the state -------------------------
// THE MUST-INIT LIST : the vars initialized on EVERY path to the
// point , in INIT ORDER ( the cleanup drops them in REVERSE -- the
// most recent first ) . THE MAYBE SET : the vars initialized on SOME
// path -- the merge conflicts . a read of a maybe is an error ; an
// init of a maybe is an error ( the spec 's one-qualifier rule ) .
struct QualStateL {
  std::vector<uint32_t> must;
  std::vector<uint32_t> maybe;
  bool in_must(uint32_t v) const {
    return std::find(must.begin(), must.end(), v) != must.end();
  }
  bool in_maybe(uint32_t v) const {
    return std::find(maybe.begin(), maybe.end(), v) != maybe.end();
  }
  void init_var(uint32_t v) { // var / init / the assign : ( re ) init
    std::erase(must, v);
    std::erase(maybe, v);
    must.push_back(v);
  }
  void drop_var(uint32_t v) { // drop : the un-initialization
    std::erase(must, v);
    std::erase(maybe, v);
  }
  static QualStateL merge(const QualStateL &a, const QualStateL &b) {
    QualStateL r{};
    for (uint32_t v : a.must)
      if (b.in_must(v))
        r.must.push_back(v);
    r.maybe = a.maybe;
    for (uint32_t v : b.maybe)
      if (!r.in_maybe(v))
        r.maybe.push_back(v);
    for (uint32_t v : a.must)
      if (!b.in_must(v) && !r.in_maybe(v))
        r.maybe.push_back(v);
    for (uint32_t v : b.must)
      if (!a.in_must(v) && !r.in_maybe(v))
        r.maybe.push_back(v);
    return r;
  }
  bool operator==(const QualStateL &o) const {
    return must == o.must && maybe == o.maybe;
  }
};

// ------------------------- the lowering -------------------------
struct UnwindPoint {
  uint32_t block{};   // the call block ( its throw branch rides the
                       // -2 placeholder until the trie rewrites it )
  QualStateL state{};  // the must-init list AT THE CALL
};

struct CleanupNode { // the trie 's minted drop blocks ( the tests read )
  uint32_t block{};
  uint32_t var{};
  uint32_t parent{};  // the next block down ( the root : itself )
  uint32_t children{}; // >=2 : a MERGE point ( the dominance sharing )
};

struct LangInfo {
  std::vector<CleanupNode> cleanup;
  std::vector<uint32_t> unwind_points;
  bool has_unwind_exit{};
};

struct FnInfo {
  const FnAst *ast{};
  bool value_ret{};
};

inline bool fn_value_return_scan(const std::vector<StmtP> &body,
                                 bool &saw_value, bool &saw_bare);

inline bool stmt_value_return_scan(const Stmt &s, bool &saw_value,
                                   bool &saw_bare) {
  if (s.kind == StmtKind::Return) {
    if (s.value)
      saw_value = true;
    else
      saw_bare = true;
    return true;
  }
  if (s.kind == StmtKind::If) {
    const bool a = fn_value_return_scan(s.body, saw_value, saw_bare);
    const bool b = fn_value_return_scan(s.orelse, saw_value, saw_bare);
    return a && b; // both arms return -> the statement returns
  }
  if (s.kind == StmtKind::While) {
    // a return inside the loop body counts ( the presence scan ) but
    // the loop itself is not a return
    fn_value_return_scan(s.body, saw_value, saw_bare);
    return false;
  }
  return false;
}

inline bool fn_value_return_scan(const std::vector<StmtP> &body,
                                 bool &saw_value, bool &saw_bare) {
  for (const StmtP &s : body)
    if (stmt_value_return_scan(*s, saw_value, saw_bare))
      return true;
  return false;
}

class Lowering {
public:
  Program &p;
  LangError &err;
  const std::map<std::string, FnInfo> &fns;
  LangInfo &info;
  uint32_t temp_n{};
  uint32_t scope_n{};
  std::vector<UnwindPoint> points;

  // the lowering context : one per FUNCTION LEVEL ( main = the top )
  // + a shallow copy for each CATCH ARM ( the binding shadows ) .
  struct Ctx {
    uint32_t cont{uint32_t(-1)};   // the return target ( -1 = main )
    uint32_t catchb{uint32_t(-1)}; // the active catch block
    std::string catch_var;         // the active catch name
    uint32_t catch_var_id{uint32_t(-1)};
    std::map<std::string, uint32_t> names; // the scope 's vars
    std::string scope_tag;                   // the minting suffix
    uint32_t receptacle{uint32_t(-1)}; // the return-value target
    bool receptacle_req_init{};
    std::vector<std::pair<uint32_t, uint32_t>>
        inout_pairs; // ( the slot , the caller 's var )
    std::vector<uint32_t> param_slots; // v1 : drop/init on a param is
                                       // forbidden ( the copy-back 's
                                       // uninit-slot hole )
    std::vector<std::string> active_fns;
  };

  struct Emitter {
    uint32_t cur{};
    bool terminated{};
  };

  struct Operand {
    uint32_t var{};
    bool imm{};
    uint64_t k{};
  };

  Lowering(Program &prog, LangError &e,
           const std::map<std::string, FnInfo> &fnmap, LangInfo &inf)
      : p(prog), err(e), fns(fnmap), info(inf) {}

  // -- the minting ------------------------------------------------
  uint32_t mint() {
    p.blocks.emplace_back();
    return uint32_t(p.blocks.size() - 1);
  }
  uint32_t temp_var(const char *hint) {
    return p.var_of(std::string(hint) + "#" + std::to_string(temp_n++));
  }
  void fail(const std::string &m, size_t line, size_t col) {
    if (err.msg.empty())
      err = {m, line, col};
  }
  // the scoped name resolution : the map hit reuses , the miss mints
  // fresh ( the scope tag keeps the caller 's and callee 's vars
  // apart -- the inlined function is its own name world ) .
  uint32_t resolve(Ctx &ctx, const std::string &name) {
    auto it = ctx.names.find(name);
    if (it != ctx.names.end())
      return it->second;
    const uint32_t id =
        p.var_of(ctx.scope_tag.empty()
                     ? name
                     : name + "@" + ctx.scope_tag +
                           std::to_string(uint32_t(ctx.names.size())));
    ctx.names[name] = id;
    return id;
  }
  uint32_t mint_scoped(Ctx &ctx, const std::string &name) {
    return resolve(ctx, name);
  }

  // the read set of an expression ( the alias rule 's input )
  static void collect_reads(const Expr &e, std::vector<std::string> &out) {
    if (e.kind == Expr::Var) {
      if (std::find(out.begin(), out.end(), e.name) == out.end())
        out.push_back(e.name);
    }
    if (e.kind == Expr::Call)
      for (size_t i = 0; i < e.args.size(); ++i)
        if (!e.arg_inout[i])
          collect_reads(*e.args[i], out);
    if (e.kind == Expr::Bin) {
      collect_reads(*e.lhs, out);
      collect_reads(*e.rhs, out);
    }
  }

  // THE READ CHECK : declared + definitely-initialized .
  void check_read(const Expr &e, const QualStateL &st, Ctx &ctx) {
    if (err.msg.size())
      return;
    if (e.kind == Expr::Var) {
      auto it = ctx.names.find(e.name);
      if (it == ctx.names.end()) {
        fail("unknown variable '" + e.name + "'", e.line, e.col);
        return;
      }
      if (!st.in_must(it->second)) {
        if (st.in_maybe(it->second))
          fail("the variable '" + e.name +
                   "' may be uninitialized here ( initialized on only "
                   "some paths )",
               e.line, e.col);
        else
          fail("the variable '" + e.name + "' is not initialized", e.line,
               e.col);
      }
    } else if (e.kind == Expr::Bin) {
      check_read(*e.lhs, st, ctx);
      check_read(*e.rhs, st, ctx);
    } else if (e.kind == Expr::Call) {
      for (size_t i = 0; i < e.args.size(); ++i)
        if (!e.arg_inout[i])
          check_read(*e.args[i], st, ctx);
    }
  }

  // -- the expression lowering ------------------------------------
  // a call SPLITS the block : the continuation resumes in a fresh
  // block ( em.cur follows it ) .
  Operand eval_expr(const Expr &e, QualStateL &st, Emitter &em, Ctx &ctx) {
    check_read(e, st, ctx);
    if (err.msg.size())
      return {};
    switch (e.kind) {
    case Expr::Num:
      return {0, true, e.num};
    case Expr::Var:
      return {ctx.names.at(e.name), false, 0};
    case Expr::Bin: {
      const Operand a = eval_expr(*e.lhs, st, em, ctx);
      const Operand b = eval_expr(*e.rhs, st, em, ctx);
      if (err.msg.size())
        return {};
      Op op = Op::Add;
      if (e.name == "+") op = Op::Add;
      else if (e.name == "-") op = Op::Sub;
      else if (e.name == "*") op = Op::Mul;
      else if (e.name == "<") op = Op::Lt;
      else if (e.name == "<=") op = Op::Le;
      else if (e.name == ">") op = Op::Gt;
      else if (e.name == ">=") op = Op::Ge;
      else if (e.name == "==") op = Op::Eq;
      else op = Op::Ne;
      if (a.imm && b.imm) { // the fold
        const uint64_t v = apply_bin(op, a.k, b.k);
        const uint32_t t = temp_var("t");
        p.blocks[em.cur].body.push_back(
            Ins{Op::Const, t, 0, 0, v, false, false, false});
        return {t, false, 0};
      }
      const uint32_t t = temp_var("t");
      Ins in{};
      in.op = op;
      in.dst = t;
      in.lhs = a.var;
      in.lhs_imm = a.imm;
      in.rhs = b.var;
      in.rhs_imm = b.imm;
      in.k = a.imm ? a.k : b.k;
      p.blocks[em.cur].body.push_back(in);
      return {t, false, 0};
    }
    case Expr::Call:
      return eval_call_expr(e, st, em, ctx);
    }
    return {};
  }

  uint32_t operand_to_var(const Operand &o, Emitter &em, const char *hint) {
    if (!o.imm)
      return o.var;
    const uint32_t t = temp_var(hint);
    p.blocks[em.cur].body.push_back(
        Ins{Op::Const, t, 0, 0, o.k, false, false, false});
    return t;
  }

  static bool is_builtin(const std::string &n) {
    return n == "may_throw" || n == "add_or";
  }

  // the EXPRESSION call : the value resolves at the call 's normal
  // edge -- the receptacle temp ( the unpack at the continuation ) ;
  // the throw edge inherits the ACTIVE catch or the placeholder .
  Operand eval_call_expr(const Expr &e, QualStateL &st, Emitter &em,
                         Ctx &ctx) {
    const uint32_t t = temp_var("r");
    if (is_builtin(e.name)) {
      emit_builtin(e, t, false, ctx.catchb, ctx.catch_var_id, st, em, ctx);
      return {t, false, 0};
    }
    emit_user_call(e, t, false, ctx.catchb, ctx.catch_var_id, ctx.catch_var,
                   st, em, ctx);
    return {t, false, 0};
  }

  // the builtins : the mid-session shape -- [ normal -> cont ( t ) ,
  // throw -> the catch ( e ) or the placeholder ] .
  void emit_builtin(const Expr &e, uint32_t receptacle, bool /*req_init*/,
                    uint32_t catchb, uint32_t evar, QualStateL &st,
                    Emitter &em, Ctx &ctx) {
    if (e.args.size() != 1 || e.arg_inout[0]) {
      fail("the builtin '" + e.name + "' takes exactly one input", e.line,
           e.col);
      return;
    }
    const Operand a = eval_expr(*e.args[0], st, em, ctx);
    if (err.msg.size())
      return;
    const uint32_t input = operand_to_var(a, em, "arg");
    const uint32_t super = temp_var("s*");
    const uint32_t cont = mint();
    const uint32_t callb = em.cur;
    Block &cb = p.blocks[callb];
    cb.term = Term::QCall;
    cb.a = input;
    cb.call_name = e.name;
    cb.super_var = super;
    cb.branches.resize(2);
    cb.branches[0].target = cont;
    if (receptacle != uint32_t(-1))
      cb.branches[0].outs.push_back(receptacle);
    if (catchb != uint32_t(-1)) {
      cb.branches[1].target = catchb;
      if (evar != uint32_t(-1))
        cb.branches[1].outs.push_back(evar);
    } else {
      cb.branches[1].target = uint32_t(-2); // the placeholder
      // THE UNWIND POINT 's list : the LANG vars only -- the internal
      // param slots ride out of the state ( a slot 's drop is noise :
      // the qualifier protocol is the source level 's ) .
      QualStateL ust = st;
      for (uint32_t slot : ctx.param_slots)
        ust.drop_var(slot);
      points.push_back(UnwindPoint{callb, ust});
    }
    em.cur = cont;
    em.terminated = false;
  }

  // the user call : THE SPLICE . the params copy into scoped slots ,
  // the body lowers inline , the returns write the receptacle + the
  // copy-backs , the internal calls inherit the catch context .
  void emit_user_call(const Expr &e, uint32_t receptacle, bool req_init,
                      uint32_t catchb, uint32_t evar,
                      const std::string &catch_name, QualStateL &st,
                      Emitter &em, Ctx &ctx) {
    auto it = fns.find(e.name);
    if (it == fns.end()) {
      fail("unknown function '" + e.name + "' ( the builtins are "
           "may_throw and add_or )",
           e.line, e.col);
      return;
    }
    const FnAst &fn = *it->second.ast;
    if (e.args.size() != fn.params.size()) {
      fail("'" + e.name + "' takes " + std::to_string(fn.params.size()) +
               " argument(s)",
           e.line, e.col);
      return;
    }
    if (receptacle != uint32_t(-1) && !it->second.value_ret) {
      fail("'" + e.name + "' returns no value", e.line, e.col);
      return;
    }
    for (const std::string &a : ctx.active_fns)
      if (a == e.name) {
        fail("recursion is not supported ( the call graph must be a DAG "
             ") -- '" +
                 e.name + "' is already on the inline stack",
             e.line, e.col);
        return;
      }
    // the inout faces + THE ALIAS RULE
    for (size_t i = 0; i < e.args.size(); ++i)
      if (e.arg_inout[i]) {
        if (e.args[i]->kind != Expr::Var) {
          fail("an inout argument is a plain variable", e.args[i]->line,
               e.args[i]->col);
          return;
        }
        auto vit = ctx.names.find(e.args[i]->name);
        if (vit == ctx.names.end()) {
          fail("unknown variable '" + e.args[i]->name + "'",
               e.args[i]->line, e.args[i]->col);
          return;
        }
        if (!st.in_must(vit->second)) {
          fail("the inout argument '" + e.args[i]->name +
                   "' is not initialized",
               e.args[i]->line, e.args[i]->col);
          return;
        }
      }
    {
      std::vector<std::string> reads{};
      for (size_t i = 0; i < e.args.size(); ++i)
        if (!e.arg_inout[i])
          collect_reads(*e.args[i], reads);
      for (size_t i = 0; i < e.args.size(); ++i) {
        if (!e.arg_inout[i])
          continue;
        const std::string &n = e.args[i]->name;
        for (size_t j = i + 1; j < e.args.size(); ++j)
          if (e.arg_inout[j] && e.args[j]->name == n) {
            fail("the inout arguments must not alias ( '" + n +
                 "' passed twice )",
                 e.args[i]->line, e.args[i]->col);
            return;
          }
        if (std::find(reads.begin(), reads.end(), n) != reads.end()) {
          fail("'" + n + "' cannot be inout and also read by another "
               "argument ( the inout conflict rule )",
               e.args[i]->line, e.args[i]->col);
          return;
        }
      }
    }
    if (err.msg.size())
      return;
    const uint32_t cont = mint();
    const std::string tag = e.name + "/" + std::to_string(scope_n++) + "/";
    // the param slots + the copy-ins ( the inout args : the plain
    // caller vars -- the alias rule already vetted them )
    Ctx sub{};
    sub.cont = cont;
    sub.catchb = catchb;
    sub.catch_var = catch_name;
    sub.catch_var_id = evar;
    sub.scope_tag = tag;
    sub.receptacle = receptacle;
    sub.receptacle_req_init = req_init;
    sub.active_fns = ctx.active_fns;
    sub.active_fns.push_back(e.name);
    for (size_t i = 0; i < fn.params.size(); ++i) {
      const uint32_t slot = resolve(sub, fn.params[i].second);
      if (fn.params[i].first) {
        const uint32_t caller_var = ctx.names.at(e.args[i]->name);
        const Operand a = eval_expr(*e.args[i], st, em, ctx); // the read
        p.blocks[em.cur].body.push_back(
            Ins{Op::Copy, slot, 0, caller_var, 0, false, false, false});
        sub.inout_pairs.emplace_back(slot, caller_var);
      } else {
        const Operand a = eval_expr(*e.args[i], st, em, ctx);
        if (err.msg.size())
          return;
        const uint32_t v = operand_to_var(a, em, "arg");
        p.blocks[em.cur].body.push_back(
            Ins{Op::Copy, slot, 0, v, 0, false, false, false});
      }
      if (err.msg.size())
        return;
    }
    // the body : the state enters with EVERY param initialized ( the
    // copy-ins are the defs -- the by-value AND the inout slots ) .
    Emitter bem{em.cur, false};
    QualStateL bst = st;
    for (size_t i = 0; i < fn.params.size(); ++i) {
      const uint32_t slot = resolve(sub, fn.params[i].second);
      bst.init_var(slot);
      sub.param_slots.push_back(slot);
    }
    for (const StmtP &s : fn.body) {
      if (err.msg.size())
        return;
      lower_stmt(*s, bst, bem, sub);
    }
    if (err.msg.size())
      return;
    if (!bem.terminated) {
      if (it->second.value_ret) {
        fail("'" + e.name + "' returns a value -- not all its paths "
             "return one",
             e.line, e.col);
        return;
      }
      emit_return_flow(bem, sub); // the void fall-through
    }
    em.cur = cont;
    em.terminated = false;
  }

  // the return flow : the copy-backs + the br ( main : the plain ret )
  void emit_return_flow(Emitter &em, Ctx &ctx) {
    if (em.terminated)
      return;
    if (ctx.cont == uint32_t(-1)) { // main
      p.blocks[em.cur].term = Term::Ret;
      em.terminated = true;
      return;
    }
    for (const auto &pr : ctx.inout_pairs) // the assign face
      p.blocks[em.cur].body.push_back(Ins{Op::Copy, pr.second, 0, pr.first,
                                          0, false, false, true});
    p.blocks[em.cur].term = Term::Br;
    p.blocks[em.cur].branches.assign(1, Branch{ctx.cont, {}});
    em.terminated = true;
  }

  // -- the statement lowering --------------------------------------
  void lower_stmt(const Stmt &s, QualStateL &st, Emitter &em, Ctx &ctx) {
    if (em.terminated) { // the dead code after a return : a fresh
      em.cur = mint();    // orphan block ( the checks still apply )
      em.terminated = false;
    }
    switch (s.kind) {
    case StmtKind::VarInit:
    case StmtKind::Assign: {
      if (s.catch_present) {
        lower_try(s, st, em, ctx);
        return;
      }
      const bool assign = s.kind == StmtKind::Assign;
      const uint32_t v = mint_scoped(ctx, s.target);
      if (assign && !st.in_must(v)) {
        if (st.in_maybe(v))
          fail("the variable '" + s.target + "' may be uninitialized ( "
               "the assignment requires an initialized variable -- var "
               "or init re-initializes )",
               s.line, s.col);
        else
          fail("the variable '" + s.target + "' is not initialized ( "
               "the assignment requires an initialized variable )",
               s.line, s.col);
        return;
      }
      if (!assign && (st.in_must(v) || st.in_maybe(v))) {
        fail("var '" + s.target + "' requires an uninitialized variable "
             "( it is initialized here -- drop it first )",
             s.line, s.col);
        return;
      }
      const Operand o = eval_expr(*s.value, st, em, ctx);
      if (err.msg.size())
        return;
      const uint32_t val = operand_to_var(o, em, "v");
      p.blocks[em.cur].body.push_back(
          Ins{Op::Copy, v, 0, val, 0, false, false, assign});
      st.init_var(v);
      return;
    }
    case StmtKind::Drop:
    case StmtKind::Init: {
      const bool drop = s.kind == StmtKind::Drop;
      auto it = ctx.names.find(s.target);
      if (it == ctx.names.end()) {
        fail("unknown variable '" + s.target + "'", s.line, s.col);
        return;
      }
      const uint32_t v = it->second;
      if (std::find(ctx.param_slots.begin(), ctx.param_slots.end(), v) !=
          ctx.param_slots.end()) {
        fail((drop ? "drop(" : "init(") + s.target +
                 ") -- a parameter cannot be dropped or re-initialized "
                 "( v1 : the inout copy-back would read the uninit "
                 "slot )",
             s.line, s.col);
        return;
      }
      if (drop) {
        if (!st.in_must(v)) {
          fail("drop('" + s.target + "') requires an initialized "
               "variable" +
                   std::string(st.in_maybe(v) ? " -- it may be "
                                                 "uninitialized here"
                                             : " -- it is not initialized"),
               s.line, s.col);
          return;
        }
        p.blocks[em.cur].body.push_back(
            Ins{Op::Drop, v, 0, 0, 0, false, false, false});
        st.drop_var(v);
      } else {
        if (st.in_must(v)) {
          fail("init('" + s.target + "') requires an UNinitialized "
               "variable -- it is initialized",
               s.line, s.col);
          return;
        }
        if (st.in_maybe(v)) {
          fail("init('" + s.target + "') requires an UNinitialized "
               "variable -- it may be initialized here",
               s.line, s.col);
          return;
        }
        p.blocks[em.cur].body.push_back(
            Ins{Op::Init, v, 0, 0, 0, false, false, false});
        st.init_var(v);
      }
      return;
    }
    case StmtKind::Print: {
      const Operand o = eval_expr(*s.value, st, em, ctx);
      if (err.msg.size())
        return;
      const uint32_t v = operand_to_var(o, em, "p");
      p.blocks[em.cur].body.push_back(
          Ins{Op::Print, 0, v, 0, 0, false, false, false});
      return;
    }
    case StmtKind::Return: {
      if (ctx.cont == uint32_t(-1)) { // main
        if (s.value) {
          fail("main returns no value", s.line, s.col);
          return;
        }
        emit_return_flow(em, ctx);
        return;
      }
      if (s.value && ctx.receptacle == uint32_t(-1)) {
        // a value return at a discarding site -- allowed ( the discard
        // face ) : the value lowers , the write is skipped .
      }
      if (s.value) {
        const Operand o = eval_expr(*s.value, st, em, ctx);
        if (err.msg.size())
          return;
        if (ctx.receptacle != uint32_t(-1)) {
          const uint32_t val = operand_to_var(o, em, "rv");
          p.blocks[em.cur].body.push_back(
              Ins{Op::Copy, ctx.receptacle, 0, val, 0, false, false,
                  ctx.receptacle_req_init});
        }
      }
      emit_return_flow(em, ctx);
      return;
    }
    case StmtKind::If:
      lower_if(s, st, em, ctx);
      return;
    case StmtKind::While:
      lower_while(s, st, em, ctx);
      return;
    case StmtKind::BareCall:
      lower_try(s, st, em, ctx);
      return;
    }
  }

  void lower_if(const Stmt &s, QualStateL &st, Emitter &em, Ctx &ctx) {
    const Operand c = eval_expr(*s.value, st, em, ctx);
    if (err.msg.size())
      return;
    const uint32_t cond = operand_to_var(c, em, "c");
    const uint32_t thenb = mint();
    const uint32_t elseb = mint();
    const uint32_t join = mint();
    p.blocks[em.cur].term = Term::Cbr;
    p.blocks[em.cur].a = cond;
    // the IR 's cbr convention : take = value & 1 -- the ODD ( true )
    // value enters the THEN block , so branch 0 = the ELSE .
    p.blocks[em.cur].branches.assign({{elseb, {}}, {thenb, {}}});
    QualStateL ts = st, es = st;
    Emitter tem{thenb, false}, eem{elseb, false};
    for (const StmtP &b : s.body)
      lower_stmt(*b, ts, tem, ctx);
    if (!tem.terminated) {
      p.blocks[tem.cur].term = Term::Br;
      p.blocks[tem.cur].branches.assign(1, Branch{join, {}});
    }
    for (const StmtP &b : s.orelse)
      lower_stmt(*b, es, eem, ctx);
    if (!eem.terminated) {
      p.blocks[eem.cur].term = Term::Br;
      p.blocks[eem.cur].branches.assign(1, Branch{join, {}});
    }
    em.cur = join;
    em.terminated = false;
    if (!tem.terminated && !eem.terminated)
      st = QualStateL::merge(ts, es);
    else if (!tem.terminated)
      st = ts;
    else if (!eem.terminated)
      st = es;
    // both terminated : the join is dead -- the pre-if state rides
  }

  // THE LOOP FIXPOINT : the head state = entry n back-edge . the
  // trial passes lower into blocks that get truncated away ( the
  // scoped names stay -- the dead ids are harmless ) .
  void lower_while(const Stmt &s, QualStateL &st, Emitter &em, Ctx &ctx) {
    const uint32_t head = mint();
    const uint32_t bodyb = mint();
    const uint32_t exitb = mint();
    p.blocks[em.cur].term = Term::Br;
    p.blocks[em.cur].branches.assign(1, Branch{head, {}});
    QualStateL head_state = st;
    for (int pass = 0; pass < 8; ++pass) {
      const size_t blocks_mark = p.blocks.size();
      const size_t points_mark = points.size();
      QualStateL bst = head_state;
      Emitter bem{bodyb, false};
      lower_head_and_body(s, head, bodyb, exitb, head_state, bst, bem, ctx);
      if (err.msg.size())
        return;
      QualStateL back = bem.terminated ? st : bst;
      p.blocks.resize(blocks_mark);
      points.resize(points_mark);
      const QualStateL next = QualStateL::merge(st, back);
      if (next == head_state)
        break;
      head_state = next;
    }
    {
      QualStateL bst = head_state;
      Emitter bem{bodyb, false};
      lower_head_and_body(s, head, bodyb, exitb, head_state, bst, bem, ctx);
      if (err.msg.size())
        return;
    }
    em.cur = exitb;
    em.terminated = false;
    st = head_state; // the exit state = the head state
  }

  void lower_head_and_body(const Stmt &s, uint32_t head, uint32_t bodyb,
                           uint32_t exitb, const QualStateL &head_state,
                           QualStateL &bst, Emitter &bem, Ctx &ctx) {
    p.blocks[head].body.clear();
    p.blocks[bodyb].body.clear(); // the trial pass 's body rides away
    Emitter hem{head, false};
    const Operand c = eval_expr(*s.value, const_cast<QualStateL &>(head_state),
                                hem, ctx);
    if (err.msg.size())
      return;
    const uint32_t cond = operand_to_var(c, hem, "c");
    p.blocks[head].term = Term::Cbr;
    p.blocks[head].a = cond;
    p.blocks[head].branches.assign({{exitb, {}}, {bodyb, {}}});
    for (const StmtP &b : s.body)
      lower_stmt(*b, bst, bem, ctx);
    if (err.msg.size())
      return;
    if (!bem.terminated) {
      p.blocks[bem.cur].term = Term::Br;
      p.blocks[bem.cur].branches.assign(1, Branch{head, {}});
    }
  }

  // -- the try / bare-call statement -------------------------------
  // the statement-level call : the receptacle ( or none ) , the catch
  // arm ( or the inherited context ) , the join , the state merging .
  void lower_try(const Stmt &s, QualStateL &st, Emitter &em, Ctx &ctx) {
    if (!s.value || s.value->kind != Expr::Call) {
      fail("a call statement wants a call", s.line, s.col);
      return;
    }
    const Expr &call = *s.value;
    const bool has_receptacle = s.kind == StmtKind::VarInit ||
                                s.kind == StmtKind::Assign;
    uint32_t receptacle = uint32_t(-1);
    bool req_init = false;
    if (has_receptacle) {
      receptacle = mint_scoped(ctx, s.target);
      req_init = s.kind == StmtKind::Assign;
      if (req_init && !st.in_must(receptacle)) {
        fail("the variable '" + s.target + "' is not initialized ( the "
             "assignment requires it )",
             s.line, s.col);
        return;
      }
      if (!req_init && (st.in_must(receptacle) || st.in_maybe(receptacle))) {
        fail("var '" + s.target + "' requires an uninitialized variable "
             "( drop it first )",
             s.line, s.col);
        return;
      }
    }
    // the catch faces ( minted upfront -- the internal throw edges
    // reference them )
    const uint32_t catchb =
        s.catch_present ? mint() : ctx.catchb; // the inherited
    const uint32_t evar = s.catch_present
                              ? (s.catch_var.empty()
                                     ? uint32_t(-1)
                                     : p.var_of(s.catch_var + "$" +
                                                std::to_string(temp_n)))
                              : ctx.catch_var_id;
    const uint32_t join = s.catch_present ? mint() : uint32_t(-1);
    // the inout caller vars ( the contract 's drops + the copy-backs )
    std::vector<uint32_t> inout_vars{};
    if (!is_builtin(call.name)) {
      auto it = fns.find(call.name);
      if (it != fns.end() &&
          call.args.size() == it->second.ast->params.size())
        for (size_t i = 0; i < call.args.size(); ++i)
          if (it->second.ast->params[i].first &&
              call.args[i]->kind == Expr::Var) {
            auto nit = ctx.names.find(call.args[i]->name);
            if (nit != ctx.names.end())
              inout_vars.push_back(nit->second);
          }
    }
    // THE CALL
    if (is_builtin(call.name)) {
      emit_builtin(call, receptacle, req_init, catchb, evar, st, em, ctx);
      if (err.msg.size())
        return;
    } else {
      const std::string ename =
          s.catch_present ? s.catch_var : ctx.catch_var;
      emit_user_call(call, receptacle, req_init, catchb, evar, ename, st,
                     em, ctx);
      if (err.msg.size())
        return;
      // THE INOUT THROW CONTRACT : the catch top materializes the drops
      if (s.catch_present)
        for (uint32_t cv : inout_vars)
          p.blocks[catchb].body.push_back(
              Ins{Op::Drop, cv, 0, 0, 0, false, false, false});
    }
    if (!s.catch_present) {
      // the cont continues inline ( the receptacle + the inout vars
      // are ( re ) initialized by the normal edge / the copy-backs )
      if (receptacle != uint32_t(-1))
        st.init_var(receptacle);
      for (uint32_t cv : inout_vars)
        st.init_var(cv);
      return;
    }
    // the catch arm ( a shallow-scope copy : the binding shadows )
    Ctx actx = ctx;
    if (!s.catch_var.empty())
      actx.names[s.catch_var] = evar;
    QualStateL cst = st;
    for (uint32_t cv : inout_vars)
      cst.drop_var(cv); // the contract ( the drops are real )
    if (evar != uint32_t(-1))
      cst.init_var(evar);
    Emitter cem{catchb, false};
    for (const StmtP &b : s.catch_body)
      lower_stmt(*b, cst, cem, actx);
    if (!cem.terminated) {
      p.blocks[cem.cur].term = Term::Br;
      p.blocks[cem.cur].branches.assign(1, Branch{join, {}});
    }
    // the cont : the pass-through to the join
    p.blocks[em.cur].term = Term::Br;
    p.blocks[em.cur].branches.assign(1, Branch{join, {}});
    // the join state
    QualStateL nst = st;
    if (receptacle != uint32_t(-1))
      nst.init_var(receptacle);
    for (uint32_t cv : inout_vars)
      nst.init_var(cv);
    if (!cem.terminated)
      st = QualStateL::merge(nst, cst);
    else
      st = nst;
    em.cur = join;
    em.terminated = false;
  }

  // ------------------------- the cleanup trie -------------------
  // THE DOMINANCE-BASED CLEANUP : the suffix trie over the lists in
  // init order . the shared prefix = the vars initialized before both
  // points ( what the dominator 's common ancestor owes ) -> ONE drop
  // block shared by every unwind path that owes it . the root = the
  // unwind exit .
  void build_cleanup() {
    if (points.empty()) {
      info.has_unwind_exit = false;
      return;
    }
    const uint32_t root = mint();
    p.unwind_exit = root;
    p.blocks[root].term = Term::Ret;
    info.has_unwind_exit = true;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> trie{};
    std::map<uint32_t, uint32_t> kids{};
    for (const UnwindPoint &u : points) {
      info.unwind_points.push_back(u.block);
      uint32_t cur = root;
      for (uint32_t v : u.state.must) {
        const auto key = std::make_pair(cur, v);
        auto it = trie.find(key);
        if (it == trie.end()) {
          const uint32_t nb = mint();
          p.blocks[nb].body.push_back(
              Ins{Op::Drop, v, 0, 0, 0, false, false, false});
          p.blocks[nb].term = Term::Br;
          p.blocks[nb].branches.assign(1, Branch{cur, {}});
          trie[key] = nb;
          kids[cur]++;
          info.cleanup.push_back(CleanupNode{nb, v, cur, 0});
          cur = nb;
        } else
          cur = it->second;
      }
      // the throw branch of the call block retargets the chain head
      for (Branch &br : p.blocks[u.block].branches)
        if (br.target == uint32_t(-2))
          br.target = cur;
    }
    for (auto &n : info.cleanup)
      n.children = kids.count(n.block) ? kids[n.block] : 0;
    for (const auto &n : info.cleanup)
      p.cleanup_blocks.push_back(n.block);
  }
};

// ------------------------- the driver -------------------------
struct LangCompile {
  Program p{};
  LangInfo info{};
  LangError err{};
  bool ok{};
};

inline LangCompile compile_lang(const std::string &src) {
  LangCompile out{};
  LangError &err = out.err;
  {
    LangParser parser(src, err);
    std::unique_ptr<LangAst> ast = parser.parse();
    if (err.msg.size())
      return out;
    // the fn registry ( the duplicates + the builtin shadowing ) .
    std::map<std::string, FnInfo> fns{};
    for (const auto &fn : ast->fns) {
      if (Lowering::is_builtin(fn->name)) {
        err = {"'" + fn->name + "' is a builtin ( it cannot be redefined )",
               fn->line, fn->col};
        return out;
      }
      if (fns.count(fn->name)) {
        err = {"the function '" + fn->name + "' is defined twice", fn->line,
               fn->col};
        return out;
      }
      bool saw_value = false, saw_bare = false;
      fn_value_return_scan(fn->body, saw_value, saw_bare);
      if (saw_value && saw_bare) {
        err = {"the returns of '" + fn->name +
                   "' disagree ( value and bare )",
               fn->line, fn->col};
        return out;
      }
      fns[fn->name] = FnInfo{fn.get(), saw_value};
    }
    auto mit = fns.find("main");
    if (mit == fns.end() || !mit->second.ast->params.empty()) {
      err = {"the program wants a 'fn main()' ( no parameters )", 1, 1};
      return out;
    }
    if (mit->second.value_ret) {
      err = {"main returns no value", mit->second.ast->line,
             mit->second.ast->col};
      return out;
    }
    // the lowering
    Lowering L(out.p, err, fns, out.info);
    Lowering::Ctx ctx{}; // main : the top scope
    QualStateL st{};
    Lowering::Emitter em{L.mint(), false}; // block 0 = the entry
    for (const StmtP &s : mit->second.ast->body) {
      if (err.msg.size())
        return out;
      L.lower_stmt(*s, st, em, ctx);
    }
    if (err.msg.size())
      return out;
    if (!em.terminated) { // the implicit fall-through return
      out.p.blocks[em.cur].term = Term::Ret;
    }
    L.build_cleanup();
    if (err.msg.size())
      return out;
    out.ok = true;
    return out;
  }
}

} // namespace qhi_ns
