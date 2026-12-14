#pragma once
// === ir.hpp ===============================================
// THE QHI IR -- the multi-exit instruction made real .
//
// every block ends with ONE terminator , and a terminator IS the
// design 's single instruction shape : INPUTS , ACTION , BRANCHES
// [ OUTPUTS for each branch ] :
//   ret                        -- zero branches ( the exit )
//   br    -> T                 -- one branch , no outputs ( the
//                                 " noexcept " shape -- no new block )
//   cbr   c -> T1 , T2         -- the cond input , two branches , no
//                                 output vars ( the if )
//   x* = call NAME ( a )       -- the MULTI-EXIT call : one input ,
//        [ normal -> T1 ( v1 v2 ) , throw -> T2 ( ) ]  the action ,
//        and PER-BRANCH OUTPUTS -- the values DEFINED AT THE EDGES .
//
// the supervar x* is the compile-time superposition ( the " dummy
// write of control " ) : it is written by the call event at the call
// 's block and is NEVER readable -- the per-branch out vars ( v1 v2
// ... ) are the readable ones , and each of them is DEFINED AT THE
// EDGE : its def IS a one-arg unpack phi at the branch 's target (
// the two-range placement 's u U term forces it -- no ordinary
// iterated frontier ever reaches a single-pred home ) .
//
// the builtin actions ( the interpreter 's own semantics ) :
//   may_throw ( v ) : the branch is ( v >= 90 ? throw : normal ) ,
//     the value on normal = v + 1 , on throw = v ( the error keeps
//     the input ) .
//   add_or    ( v ) : the branch is ( v >= 50 ? throw : normal ) ,
//     normal = v + 10 , throw = v + 100 .
//
// the text form ( the parser below , the REPL 's own language ) :
//   b 2: x = 7                    -- a const ( block 2 )
//   b 2: y = x + 1                -- add ( the operands : a var or an int )
//   b 2: t = y                    -- copy
//   b 2: print y                  -- the observable
//   b 2: br -> 3
//   b 2: cbr x -> 3, 4
//   b 2: ret
//   b 1: s* = call may_throw(x) [ normal -> 3 ( y_n ) , throw -> 4 ( y_t ) ]
// the block id on each line declares ( or continues ) the block ; the
// body lines precede the terminator line ; ` # ` starts a comment .

#include "graph_lib.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace qhi_ns {

using ulen = mjz::uintlen_t;

// ------------------------- the events -------------------------
// the LANG rides the same four-shape event discipline : every body
// instruction contributes its operand READ events then its WRITE
// event ; Drop / Init are the QUALIFIER ops ( the state transitions
// -- drop : a read + a write of the UNDEFINED value , init : a read
// ( the requires-uninit query ) + a write of an arbitrary value ) ;
// the comparisons mint 0/1 for the conditions .
enum class Op : uint32_t {
  Const, Copy, Add, Sub, Mul,
  Lt, Le, Gt, Ge, Eq, Ne,
  Print, Drop, Init
};
enum class Term : uint32_t { Ret, Br, Cbr, QCall };

struct Ins { // one body instruction
  Op op{};
  uint32_t dst{};   // the var written ( Print : unused )
  uint32_t lhs{};   // the read var ( Const : unused )
  uint32_t rhs{};   // Add 's second operand var ( or the imm when
                    // rhs_imm ) / Copy 's source
  uint64_t k{};     // Const 's value / Add 's immediate
  bool lhs_imm{}, rhs_imm{};
  bool req_init{};  // the ASSIGN face : the write requires its dst
                    // initialized -- the event walk emits a qualifier
                    // READ of dst first ( the lang 's x = e ) . the
                    // fresh-init and the Init-op faces leave it off .
};

struct Branch { // one exit of a terminator
  uint32_t target{};
  std::vector<uint32_t> outs; // the vars DEFINED AT THIS EDGE ( the
                              // unpack homes ' out vars )
};

struct Block {
  std::vector<Ins> body;
  Term term{Term::Ret};
  uint32_t a{};            // Br : the target -- Cbr : the cond var
                           // QCall : the input var
  std::vector<Branch> branches;
  std::string call_name;  // QCall : the builtin action
  uint32_t super_var{};   // QCall : the supervar id
};

struct Program {
  std::vector<Block> blocks;
  std::vector<std::string> var_names;
  std::map<std::string, uint32_t> var_ids;
  // THE LANG 'S OWN MARKS ( the IR text path leaves them zero ) :
  // the cleanup chains end at ONE unwind exit -- its ret is the
  // program 's UNWOUND termination ( the uncaught throw ) , every
  // other ret is the clean exit .
  uint32_t unwind_exit{uint32_t(-1)};
  // the cleanup chain 's drop blocks ( the suffix trie 's mints ) :
  // the runner prints them in :list as the cleanup region .
  std::vector<uint32_t> cleanup_blocks;

  uint32_t var_of(const std::string &n) {
    if (auto it = var_ids.find(n); it != var_ids.end())
      return it->second;
    const uint32_t id = uint32_t(var_names.size());
    var_ids[n] = id;
    var_names.push_back(n);
    return id;
  }
  const std::string &name_of(uint32_t v) const { return var_names[v]; }
};

// the op semantics shared by every face ( uint64 wraparound , the
// comparisons mint 0/1 ) -- lives with the IR because the lowering
// 's constant folding rides it too .
inline uint64_t apply_bin(Op op, uint64_t a, uint64_t b) {
  switch (op) {
  case Op::Add:
    return a + b;
  case Op::Sub:
    return a - b;
  case Op::Mul:
    return a * b;
  case Op::Lt:
    return a < b ? 1 : 0;
  case Op::Le:
    return a <= b ? 1 : 0;
  case Op::Gt:
    return a > b ? 1 : 0;
  case Op::Ge:
    return a >= b ? 1 : 0;
  case Op::Eq:
    return a == b ? 1 : 0;
  case Op::Ne:
    return a != b ? 1 : 0;
  default:
    return 0;
  }
}

// ------------------------- the parser -------------------------
struct ParseError {
  std::string msg;
  size_t line{};
  size_t col{};
};

struct Token {
  enum Kind { Id, Num, Punc, End } kind{End};
  std::string text;
  size_t col{};
};

// one line -> the tokens ( comments strip at ' #' -- a lone ' # ' is
// the .gitignore-style filler line the author uses ; a comment marker
// needs the leading space so ids may legally contain letters only ) .
inline std::vector<Token> lex_line(const std::string &line) {
  std::vector<Token> out;
  size_t i = 0;
  const size_t n = line.size();
  while (i < n) {
    const char c = line[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      i++;
      continue;
    }
    if (c == '#' && (out.empty() || line[i - 1] == ' ' || line[i - 1] == '\t'))
      break; // the comment
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
      size_t j = i;
      while (j < n && ((line[j] >= 'a' && line[j] <= 'z') ||
                       (line[j] >= 'A' && line[j] <= 'Z') ||
                       (line[j] >= '0' && line[j] <= '9') || line[j] == '_' ||
                       line[j] == '*' || line[j] == '-' || line[j] == '.'))
        j++;
      out.push_back({Token::Id, line.substr(i, j - i), i});
      i = j;
      continue;
    }
    if (c >= '0' && c <= '9') {
      size_t j = i;
      while (j < n && line[j] >= '0' && line[j] <= '9')
        j++;
      out.push_back({Token::Num, line.substr(i, j - i), i});
      i = j;
      continue;
    }
    if (c == '-' && i + 1 < n && line[i + 1] == '>') {
      out.push_back({Token::Punc, "->", i});
      i += 2;
      continue;
    }
    out.push_back({Token::Punc, std::string(1, c), i});
    i++;
  }
  return out;
}

// the per-line parse result : ( block , the body instruction , the
// terminator ) -- exactly one of instruction/terminator set .
struct LineParsed {
  size_t block{};
  Ins ins;
  Term term{Term::Ret};
  bool is_term{};
  Branch q_branch;              // QCall : branch under construction
  std::vector<Branch> branches; // QCall : all branches ( final line )
  uint32_t super_var{};
  std::string call_name;
  uint32_t input_var{};
};

// a checked block-target parse : the token must be a Num ( the block
// ids are numeric ) -- a clear error beats a thrown stoull .
inline bool parse_target_tok(const Token &t, size_t line_no, uint32_t &out,
                             ParseError &err, Program &p) {
  if (t.kind != Token::Num) {
    err = {"a block id is a number ( b0 , b1 , ... )", line_no, t.col};
    return false;
  }
  size_t id = 0;
  try {
    id = size_t(std::stoull(t.text));
  } catch (...) {
    err = {"a block id is a number", line_no, t.col};
    return false;
  }
  if (id >= 4096) {
    err = {"block id too large", line_no, t.col};
    return false;
  }
  while (p.blocks.size() <= id)
    p.blocks.emplace_back();
  out = uint32_t(id);
  return true;
}

inline uint32_t parse_block_tok(const Token &t, Program &p,
                                const std::string &line, ParseError &err) {
  if (t.kind != Token::Id || t.text.size() < 2 || t.text[0] != 'b' ||
      !(t.text[1] >= '0' && t.text[1] <= '9')) {
    err = {"expected a block id like 'b2'", 0, t.col};
    return 0;
  }
  const size_t id = size_t(std::stoull(t.text.substr(1)));
  if (id >= 4096) {
    err = {"block id too large", 0, t.col};
    return 0;
  }
  while (p.blocks.size() <= id)
    p.blocks.emplace_back();
  return uint32_t(id);
}

inline uint32_t parse_var_tok(const Token &t, Program &p, bool *imm,
                              uint64_t *k, const ParseError & /*unused*/) {
  if (t.kind == Token::Num) {
    if (imm)
      *imm = true;
    if (k)
      *k = std::stoull(t.text);
    return 0;
  }
  if (imm)
    *imm = false;
  return p.var_of(t.text);
}

inline bool parse_line(const std::string &line, size_t line_no, Program &p,
                       LineParsed &out, ParseError &err) {
  const std::vector<Token> toks = lex_line(line);
  if (toks.empty())
    return true; // blank / comment
  // b N : ...
  out = LineParsed{};
  if (toks[0].kind != Token::Id) {
    err = {"lines open with a block id like 'b2:'", line_no, toks[0].col};
    return false;
  }
  out.block = parse_block_tok(toks[0], p, line, err);
  if (err.msg.size())
    return false;
  size_t i = 1;
  bool colon = false;
  if (i < toks.size() && toks[i].kind == Token::Punc && toks[i].text == ":") {
    colon = true;
    i++;
  } else if (i < toks.size() && !toks[i].text.empty() &&
             toks[i].text[0] == 'b') {
    // allow " b2 x = 7 " ( the colon optional )
  } else if (i >= toks.size()) {
    err = {"nothing after the block id", line_no, toks[0].col};
    return false;
  }
  if (i >= toks.size()) {
    err = {"nothing after the block id", line_no, toks[0].col};
    return false;
  }
  const Token &head = toks[i];
  // NOTE : no Block& may live across the growth below ( the target
  // parsing emplaces blocks -- a held reference dangles , the ASan
  // catch of the first draft ) . every branch takes its own reference
  // AFTER all its growth .
  // -- the terminators --------------------------------------
  if (head.kind == Token::Id && head.text == "br") {
    // br -> T
    if (i + 2 >= toks.size() || toks[i + 1].text != "->") {
      err = {"br wants '-> target'", line_no, head.col};
      return false;
    }
    uint32_t id = 0;
    if (!parse_target_tok(toks[i + 2], line_no, id, err, p))
      return false;
    out.is_term = true;
    out.term = Term::Br;
    out.q_branch.target = id;
    Block &blk = p.blocks[out.block];
    blk.term = Term::Br;
    blk.a = id;
    blk.branches.assign(1, {id, {}});
    return true;
  }
  if (head.kind == Token::Id && head.text == "ret") {
    out.is_term = true;
    out.term = Term::Ret;
    p.blocks[out.block].term = Term::Ret;
    p.blocks[out.block].branches.clear();
    return true;
  }
  if (head.kind == Token::Id && head.text == "cbr") {
    // cbr c -> T1 , T2
    if (i + 5 >= toks.size() || toks[i + 2].text != "->") {
      err = {"cbr wants 'cond -> t1, t2'", line_no, head.col};
      return false;
    }
    out.is_term = true;
    out.term = Term::Cbr;
    bool imm = false;
    out.input_var = parse_var_tok(toks[i + 1], p, &imm, nullptr, err);
    if (imm) {
      err = {"the cbr condition must be a var", line_no, toks[i + 1].col};
      return false;
    }
    uint32_t t1 = 0, t2 = 0;
    if (!parse_target_tok(toks[i + 3], line_no, t1, err, p) ||
        !parse_target_tok(toks[i + 5], line_no, t2, err, p))
      return false;
    Block &blk = p.blocks[out.block];
    blk.term = Term::Cbr;
    blk.a = out.input_var;
    blk.branches.assign({{t1, {}}, {t2, {}}});
    return true;
  }
  // -- the multi-exit call ----------------------------------
  // s* = call NAME ( a ) [ normal -> T ( v ... ) , throw -> T2 ( ) ]
  if (head.kind == Token::Id && head.text.size() >= 2 &&
      head.text[head.text.size() - 1] == '*') {
    if (i + 1 >= toks.size() || toks[i + 1].text != "=" ||
        i + 3 >= toks.size() || toks[i + 2].text != "call") {
      err = {"the super call wants: s* = call name ( input ) [ branches ]",
             line_no, head.col};
      return false;
    }
    const std::string name = toks[i + 3].text;
    if (name != "may_throw" && name != "add_or") {
      err = {"unknown action '" + name + "' ( may_throw | add_or )",
             line_no, toks[i + 3].col};
      return false;
    }
    size_t j = i + 4;
    if (j >= toks.size() || toks[j].text != "(" || j + 2 >= toks.size() ||
        toks[j + 2].text != ")") {
      err = {"the action wants exactly one ( var ) input", line_no,
             (j < toks.size() ? toks[j].col : head.col)};
      return false;
    }
    const uint32_t input = parse_var_tok(toks[j + 1], p, nullptr, nullptr, err);
    j += 3;
    if (j >= toks.size() || toks[j].text != "[") {
      err = {"the branches open with '['", line_no,
             (j < toks.size() ? toks[j].col : head.col)};
      return false;
    }
    j++;
    std::vector<Branch> branches;
    while (j < toks.size()) {
      if (toks[j].kind != Token::Id ||
          (toks[j].text != "normal" && toks[j].text != "throw")) {
        err = {"a branch opens with 'normal' or 'throw'", line_no,
               toks[j].col};
        return false;
      }
      if (j + 2 >= toks.size() || toks[j + 1].text != "->") {
        err = {"a branch wants '-> target'", line_no, toks[j].col};
        return false;
      }
      Branch b{};
      if (!parse_target_tok(toks[j + 2], line_no, b.target, err, p))
        return false;
      j += 3;
      if (j < toks.size() && toks[j].text == "(") {
        j++;
        while (j < toks.size() && toks[j].text != ")") {
          if (toks[j].kind != Token::Id) {
            err = {"an out var is a name", line_no, toks[j].col};
            return false;
          }
          b.outs.push_back(p.var_of(toks[j].text));
          j++;
        }
        if (j >= toks.size()) {
          err = {"the out list misses ')'", line_no, toks.back().col};
          return false;
        }
        j++;
      }
      branches.push_back(b);
      if (j < toks.size() && toks[j].text == ",") {
        j++;
        continue;
      }
      break;
    }
    if (j >= toks.size() || toks[j].text != "]") {
      err = {"the branches close with ']'", line_no,
             (j < toks.size() ? toks[j].col : toks.back().col)};
      return false;
    }
    if (branches.empty()) {
      err = {"a call needs at least one branch", line_no, head.col};
      return false;
    }
    out.is_term = true;
    out.term = Term::QCall;
    out.super_var = p.var_of(head.text); // the supervar ( the trailing *
                                         // makes it a fresh name )
    out.call_name = name;
    out.input_var = input;
    out.branches = std::move(branches);
    Block &blk = p.blocks[out.block];
    blk.term = Term::QCall;
    blk.a = input;
    blk.call_name = name;
    blk.super_var = out.super_var;
    blk.branches = out.branches;
    return true;
  }
  // -- the body instructions -------------------------------
  if (head.kind == Token::Id && head.text == "print") {
    if (i + 1 >= toks.size()) {
      err = {"print wants a var", line_no, head.col};
      return false;
    }
    uint64_t k = 0;
    bool limm = false;
    const uint32_t v =
        parse_var_tok(toks[i + 1], p, &limm, &k, err);
    if (limm) {
      err = {"print wants a var ( wrap it: x = 7 ; print x )", line_no,
             toks[i + 1].col};
      return false;
    }
    Ins in{};
    in.op = Op::Print;
    in.lhs = v;
    p.blocks[out.block].body.push_back(in);
    return true;
  }
  // name = ... / name = a + b
  if (head.kind == Token::Id && i + 1 < toks.size() &&
      toks[i + 1].text == "=") {
    if (i + 2 >= toks.size()) {
      err = {"nothing after '='", line_no, toks[i + 1].col};
      return false;
    }
    Ins in{};
    in.dst = p.var_of(head.text);
    const Token &e1 = toks[i + 2];
    if (i + 3 >= toks.size() || toks[i + 3].text != "+") {
      // copy or const
      if (e1.kind == Token::Num) {
        in.op = Op::Const;
        in.k = std::stoull(e1.text);
      } else {
        in.op = Op::Copy;
        in.rhs = p.var_of(e1.text);
      }
      p.blocks[out.block].body.push_back(in);
      return true;
    }
    if (i + 4 >= toks.size()) {
      err = {"the add wants its second operand", line_no, toks[i + 3].col};
      return false;
    }
    in.op = Op::Add;
    uint64_t k = 0;
    in.lhs = parse_var_tok(e1, p, &in.lhs_imm, &k, err);
    if (in.lhs_imm)
      in.k = k;
    in.rhs = parse_var_tok(toks[i + 4], p, &in.rhs_imm, &k, err);
    if (in.rhs_imm)
      in.k = k;
    p.blocks[out.block].body.push_back(in);
    return true;
  }
  err = {"cannot parse this line ( body : x = 7 | x = a + b | x = y | print x ;"
         " terminators : br / cbr / ret / s* = call ... )",
         line_no, head.col};
  return false;
}

// the per-block event model for the SSA engines : each instruction
// contributes its operand READ events then its WRITE event ( the
// tuple protocol binds source / var / reads / writes ) ; the super
// write event ( the call 's dummy write of control ) is the block 's
// LAST event .
struct qhi_event_t {
  uint32_t source{}; // the event 's own ordinal ( the write 's value
                     // lives at its own source id )
  uint32_t var{};   // the read / written var
  bool reads{};
  bool writes{};
};

} // namespace qhi_ns
