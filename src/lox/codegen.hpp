#pragma once
// === codegen.hpp ========================================
// the codegen -- the AST to PRE-SSA CFG emitter . every function of
// the source ( the script included ) lowers to one Fn : a flat code
// vector of three-address instructions over VREGS with block ranges
// over it . locals are vregs ( the resolver 's numbering , params
// first ) ; assignments are Move{dst} -- the multi-def shape the SSA
// pass splits into single-assignment values with N-ary phis .
//
// the closure / class model ( the SSA-compatible one -- a captured
// local is a CELL , an opaque value like any other , so single-
// assignment analysis never sees through it ) :
//   plain local   : vreg holds the value
//   captured local: vreg holds the CELL ; MakeCell at the decl ,
//                   GetCell / SetCell at every use
//   upvalue       : GetUv / SetUv on the closure 's own uv table
//   global        : GetGlb / SetGlb by interned name
//   method        : param 0 is `this` ; a `super` method gets ONE
//                   appended uv ( the superclass cell , created at
//                   class-load -- the class 's own super expr )
//
// CFG discipline : every block ends with exactly ONE terminator
// ( Br / Cbr / Ret ) ; ` cbr ` with equal arms canonicalizes to ` br `
// ( the positional-pred machinery stays duplicate-free by construction )
// ; statements after a terminator in the same block are unreachable
// and never emit .

#include "ast.hpp"
#include "ir.hpp"
#include "resolve.hpp"
#include "source.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mjz::lox_ns {

struct Module {
  std::vector<Fn> fns{}; // fns[0] = the script ( created first )
};

struct Emitter {
  const Ast &A;
  const ResolveInfo &R;
  const std::vector<std::string> &names;
  Diags &D;
  Module &M;

  Fn cur{};            // the function being built ( a LOCAL :
                       // M.fns reallocates when a nested fn is built )
  uint32_t cur_fn_idx{0};
  uint32_t cur_blk{};
  bool reachable{};

  Emitter(const Ast &a, const ResolveInfo &r,
          const std::vector<std::string> &nm, Diags &d, Module &m)
      : A(a), R(r), names(nm), D(d), M(m) {}

  // -- the block / instruction plumbing -------------------------------------
  [[nodiscard]] uint32_t new_blk() {
    cur.blocks.push_back(Blk{uint32_t(cur.code.size()),
                             uint32_t(cur.code.size())});
    return uint32_t(cur.blocks.size() - 1);
  }
  [[nodiscard]] uint32_t temp() { return cur.nvars++; }
  void emit(Ins i, uint32_t pos) {
    cur.code.push_back(i);
    cur.srcpos.push_back(pos);
  }
  // seal the current block with a terminator ( the ONLY exits )
  void seal_br(uint32_t target, uint32_t pos) {
    emit(Ins{K::Br, 0, target, 0, 0, 0}, pos);
    cur.blocks[cur_blk].end = uint32_t(cur.code.size());
    reachable = false;
  }
  void seal_cbr(uint32_t cond, uint32_t t, uint32_t f, uint32_t pos) {
    if (t == f) { // canonicalize : one target , one slot
      seal_br(t, pos);
      return;
    }
    emit(Ins{K::Cbr, 0, cond, t, f, 0}, pos);
    cur.blocks[cur_blk].end = uint32_t(cur.code.size());
    reachable = false;
  }
  void seal_ret(uint32_t val, uint32_t pos) {
    emit(Ins{K::Ret, 0, val, 0, 0, 0}, pos);
    cur.blocks[cur_blk].end = uint32_t(cur.code.size());
    reachable = false;
  }
  void goto_blk(uint32_t b, uint32_t pos) { // seal + continue there
    if (reachable)
      seal_br(b, pos);
    cur_blk = b;
    reachable = true;
    // the block 's BEGIN lands at ENTRY : a block created as a future
    // target ( a join , a then-arm ) must not claim the code that
    // other blocks emitted between its creation and its entry --
    // new_blk() only reserves the INDEX
    cur.blocks[b].begin = uint32_t(cur.code.size());
  }
  [[nodiscard]] uint32_t fresh_join() { // a new open block
    cur_blk = new_blk();
    reachable = true;
    return cur_blk;
  }

  // -- the driver ------------------------------------------------------------
  void run() {
    build_fn(0, A.root, /*name*/ "script", /*fn sig*/ script_sig());
  }
  [[nodiscard]] const FnSig &script_sig() const {
    static FnSig s{};
    return s; // no params , no locals : top level is all globals
  }

  // build one function ( M.fns[fn_idx] ) from a Block statement .
  // `cur` is a LOCAL VALUE : building a nested fn ( which resizes
  // M.fns ) cannot dangle it -- the parent 's half-built fn and the
  // emitter 's block state ride the save/restore below .
  void build_fn(uint32_t fn_idx, uint32_t body, const std::string &name,
                const FnSig &sig) {
    const Fn savef = std::move(cur);
    const uint32_t save_fn_idx = cur_fn_idx;
    const uint32_t save_blk = cur_blk;
    const bool save_reach = reachable;
    cur = Fn{};
    cur.name = name;
    cur.nparams = sig.nparams;
    cur.nvars = sig.nlocals; // locals are vregs [0, sig.nlocals)
    cur.is_method = sig.is_method;
    cur.uses_super = sig.uses_super;
    cur.captures = sig.captures;
    cur_fn_idx = fn_idx;
    cur_blk = new_blk();
    reachable = true;
    stmts(body);
    if (reachable) { // the implicit tail return
      if (sig.is_init)
        seal_ret(0, 0); // `this` ( param slot 0 )
      else
        seal_ret(none_v, 0); // nil
    }
    // park the finished fn , then restore the parent 's emission state
    if (M.fns.size() <= fn_idx)
      M.fns.resize(fn_idx + 1);
    M.fns[fn_idx] = std::move(cur);
    cur = std::move(savef);
    cur_fn_idx = save_fn_idx;
    cur_blk = save_blk;
    reachable = save_reach;
  }

  void stmts(uint32_t block_stmt) {
    for (uint32_t kid : A.lists[A.ss[block_stmt].a])
      stmt(kid);
  }

  // -- statements ------------------------------------------------------------
  void stmt(uint32_t s) {
    if (!reachable)
      return; // past a terminator in this block : dead , never emits
    const Stmt &st = A.ss[s];
    switch (st.k) {
    case Sk::Expr:
      expr(st.e);
      return;
    case Sk::Var:
      var_decl(s);
      return;
    case Sk::Print: {
      const uint32_t v = expr(st.e);
      emit(Ins{K::Print, 0, v, 0, 0, 0}, A.ss[s].pos);
      return;
    }
    case Sk::Block:
      stmts(s);
      return;
    case Sk::If: {
      const uint32_t c = expr(st.e);
      const uint32_t then_blk = new_blk();
      const uint32_t els_blk = st.b ? new_blk() : new_blk();
      const uint32_t join = new_blk();
      seal_cbr(c, then_blk, els_blk, st.pos);
      goto_blk(then_blk, st.pos);
      stmt(st.a);
      if (reachable)
        seal_br(join, st.pos);
      goto_blk(els_blk, st.pos);
      if (st.b)
        stmt(st.b);
      if (reachable)
        seal_br(join, st.pos);
      goto_blk(join, st.pos);
      return;
    }
    case Sk::While: {
      const uint32_t head = new_blk();
      seal_br(head, st.pos); // enter the header
      goto_blk(head, st.pos);
      const uint32_t c = expr(st.e);
      const uint32_t body_blk = new_blk();
      const uint32_t exit_blk = new_blk();
      if (c == none_v) // no condition : the infinite loop
        seal_br(body_blk, st.pos);
      else
        seal_cbr(c, body_blk, exit_blk, st.pos);
      goto_blk(body_blk, st.pos);
      stmt(st.a);
      if (reachable)
        seal_br(head, st.pos); // the back edge
      goto_blk(exit_blk, st.pos);
      return;
    }
    case Sk::Fun: {
      // the nested function 's body first ( the fn table order )
      const FunNode &node = A.fns[st.fn];
      build_fn(st.fn, node.body, names[node.name], R.sigs[st.fn]);
      // then the closure value into its declared slot
      const uint32_t t = temp();
      emit(Ins{K::MakeCls, t, 0, 0, st.fn, 0}, A.ss[s].pos);
      const uint32_t local = R.stmt_local[s];
      if (local == none_v) { // a global
        emit(Ins{K::SetGlb, 0, t, 0, cur.cstr(names[node.name]), 0},
             st.pos);
        return;
      }
      const bool captured = R.sigs[fn_of()].locals[local].captured;
      if (captured)
        emit(Ins{K::SetCell, 0, local, t, 0, 0}, st.pos);
      else
        emit(Ins{K::Move, local, t, 0, 0, 0}, st.pos);
      return;
    }
    case Sk::Ret: {
      const uint32_t v = expr(st.e);
      seal_ret(v, st.pos);
      return;
    }
    case Sk::Class:
      class_decl(s);
      return;
    }
  }

  void var_decl(uint32_t s) {
    const Stmt &st = A.ss[s];
    const uint32_t local = R.stmt_local[s];
    const bool captured =
        local != none_v && R.sigs[fn_of()].locals[local].captured;
    // the initializer ( nil when absent )
    uint32_t init = st.e ? expr(st.e) : none_v;
    if (init == none_v) {
      const uint32_t t = temp();
      emit(Ins{K::Const, t, 0, 0, cur.cnil(), 0}, st.pos);
      init = t;
    }
    if (local == none_v) { // a global ( script level )
      emit(Ins{K::SetGlb, 0, init, 0, cur.cstr(names[st.name]), 0},
           st.pos);
      return;
    }
    if (captured) { // the captured local : its vreg holds the cell
      emit(Ins{K::MakeCell, local, init, 0, 0, 0}, st.pos);
      return;
    }
    emit(Ins{K::Move, local, init, 0, 0, 0}, st.pos);
  }

  [[nodiscard]] uint32_t fn_of() const { return cur_fn_idx; }

  void class_decl(uint32_t s) {
    const Stmt &st = A.ss[s];
    // the method bodies ( the fn table order , same as the resolver )
    const std::vector<uint32_t> &methods = A.lists[st.kids];
    for (uint32_t m : methods) {
      const FunNode &node = A.fns[m];
      build_fn(m, node.body, names[node.name], R.sigs[m]);
    }
    // the superclass value ( or none )
    uint32_t sup = none_v;
    if (st.sup)
      sup = expr(st.sup);
    // the method table : pairs of ( name const , fn idx ) in cur.pool
    std::vector<uint32_t> entries;
    for (uint32_t m : methods)
      entries.push_back(cur.cstr(names[A.fns[m].name])), entries.push_back(m);
    cur.pool.push_back(std::move(entries));
    const uint32_t pool_idx = uint32_t(cur.pool.size() - 1);
    const uint32_t t = temp();
    emit(Ins{K::MakeClass, t, sup, uint32_t(methods.size()),
             cur.cstr(names[st.name]), pool_idx},
         st.pos);
    // the class value into its declared slot ( global or local / cell )
    if (R.stmt_local[s] == none_v) {
      emit(Ins{K::SetGlb, 0, t, 0, cur.cstr(names[st.name]), 0}, st.pos);
      return;
    }
    const uint32_t local = R.stmt_local[s];
    const bool captured = R.sigs[fn_of()].locals[local].captured;
    if (captured)
      emit(Ins{K::SetCell, 0, local, t, 0, 0}, st.pos);
    else
      emit(Ins{K::Move, local, t, 0, 0, 0}, st.pos);
  }

  // -- expressions ------------------------------------------------------------
  // emit one expression ; answers the vreg holding its value
  uint32_t expr(uint32_t e) {
    const Expr &ex = A.es[e];
    switch (ex.k) {
    case Ek::Lit: {
      const LitV &v = A.lits[ex.lit];
      if (v.k == Lit::Nil) {
        const uint32_t t = temp();
        emit(Ins{K::Const, t, 0, 0, cur.cnil(), 0}, ex.pos);
        return t;
      }
      if (v.k == Lit::True || v.k == Lit::False) {
        const uint32_t t = temp();
        emit(Ins{K::Const, t, 0, 0, cur.cbool(v.k == Lit::True), 0}, ex.pos);
        return t;
      }
      if (v.k == Lit::Num) {
        const uint32_t t = temp();
        emit(Ins{K::Const, t, 0, 0, cur.cnum(v.num), 0}, ex.pos);
        return t;
      }
      const uint32_t t = temp();
      emit(Ins{K::Const, t, 0, 0, cur.cstr(v.s), 0}, ex.pos);
      return t;
    }
    case Ek::Var:
      return read_var(e);
    case Ek::LogOr:
    case Ek::LogAnd:
      return logical(e);
    case Ek::Bin:
      return binary(e);
    case Ek::Un: {
      const uint32_t a = expr(ex.a);
      const uint32_t t = temp();
      emit(Ins{ex.op == Bk::Ne ? K::Not : K::Neg, t, a, 0, 0, 0}, ex.pos);
      return t;
    }
    case Ek::Call: {
      const uint32_t callee = expr(ex.a);
      const std::vector<uint32_t> &args = A.lists[ex.args];
      std::vector<uint32_t> arg_regs;
      for (uint32_t a : args)
        arg_regs.push_back(expr(a));
      cur.pool.push_back(std::move(arg_regs));
      const uint32_t t = temp();
      emit(Ins{K::Call, t, callee, uint32_t(args.size()),
               uint32_t(cur.pool.size() - 1), 0},
           ex.pos);
      return t;
    }
    case Ek::Get: {
      const uint32_t o = expr(ex.a);
      const uint32_t t = temp();
      emit(Ins{K::GetProp, t, o, 0, cur.cstr(names[ex.name]), 0}, ex.pos);
      return t;
    }
    case Ek::Set: {
      const uint32_t o = expr(ex.a);
      const uint32_t v = expr(ex.b);
      emit(Ins{K::SetProp, 0, o, v, cur.cstr(names[ex.name]), 0}, ex.pos);
      return v; // the assignment 's value
    }
    case Ek::This:
      return 0; // param slot 0
    case Ek::Super: {
      // the superclass rides the closure 's appended uv
      const uint32_t uv = uint32_t(R.sigs[fn_of()].captures.size());
      const uint32_t cls = temp();
      emit(Ins{K::GetUv, cls, 0, 0, uv, 0}, ex.pos);
      const uint32_t t = temp();
      emit(Ins{K::SuperGet, t, cls, 0, cur.cstr(names[ex.name]), 0},
           ex.pos);
      return t; // the bound method ; a Call on it invokes it
    }
    case Ek::Assign:
      return assign(e);
    }
    return none_v;
  }

  // a variable READ by its resolved storage
  uint32_t read_var(uint32_t e) {
    const Expr &ex = A.es[e];
    const VarRef &r = R.refs[e];
    switch (r.w) {
    case VarRef::W::Local:
      if (R.sigs[fn_of()].locals[r.idx].captured) { // through the cell
        const uint32_t t = temp();
        emit(Ins{K::GetCell, t, r.idx, 0, 0, 0}, ex.pos);
        return t;
      }
      return r.idx; // the vreg IS the value
    case VarRef::W::Uv: {
      const uint32_t t = temp();
      emit(Ins{K::GetUv, t, 0, 0, r.idx, 0}, ex.pos);
      return t;
    }
    case VarRef::W::Global: {
      const uint32_t t = temp();
      emit(Ins{K::GetGlb, t, 0, 0, cur.cstr(names[ex.name]), 0}, ex.pos);
      return t;
    }
    }
    return none_v;
  }

  // an ASSIGNMENT by its resolved storage ; answers the value 's reg
  uint32_t assign(uint32_t e) {
    const Expr &ex = A.es[e];
    const uint32_t v = expr(ex.b);
    const VarRef &r = R.refs[e];
    switch (r.w) {
    case VarRef::W::Local:
      if (R.sigs[fn_of()].locals[r.idx].captured)
        emit(Ins{K::SetCell, 0, r.idx, v, 0, 0}, ex.pos);
      else
        emit(Ins{K::Move, r.idx, v, 0, 0, 0}, ex.pos);
      return v;
    case VarRef::W::Uv:
      emit(Ins{K::SetUv, 0, v, 0, r.idx, 0}, ex.pos);
      return v;
    case VarRef::W::Global:
      emit(Ins{K::SetGlb, 0, v, 0, cur.cstr(names[ex.name]), 0}, ex.pos);
      return v;
    }
    return v;
  }

  // the short-circuit pair -- the CFG lowering the SSA machinery feeds
  // on : the temp is DEFINED in both arms ( the pre-SSA multi-def
  // shape ) , the phi lands at the join by placement
  uint32_t logical(uint32_t e) {
    const Expr &ex = A.es[e];
    const bool is_or = ex.k == Ek::LogOr;
    const uint32_t a = expr(ex.a);
    const uint32_t t = temp();
    emit(Ins{K::Move, t, a, 0, 0, 0}, ex.pos); // t = a ( always )
    const uint32_t rhs_blk = new_blk();
    const uint32_t join = new_blk();
    // or : truthy(a) short-circuits to the join ; and : falsy(a) does
    seal_cbr(a, is_or ? join : rhs_blk, is_or ? rhs_blk : join, ex.pos);
    goto_blk(rhs_blk, ex.pos);
    const uint32_t b = expr(ex.b);
    emit(Ins{K::Move, t, b, 0, 0, 0}, ex.pos); // t = b
    if (reachable)
      seal_br(join, ex.pos);
    goto_blk(join, ex.pos);
    return t;
  }

  uint32_t binary(uint32_t e) {
    const Expr &ex = A.es[e];
    const uint32_t a = expr(ex.a);
    const uint32_t b = expr(ex.b);
    const uint32_t t = temp();
    const K k = K(uint8_t(ex.op == Bk::Add   ? K::Add
                          : ex.op == Bk::Sub ? K::Sub
                          : ex.op == Bk::Mul ? K::Mul
                          : ex.op == Bk::Div ? K::Div
                          : ex.op == Bk::Eq  ? K::Eq
                          : ex.op == Bk::Ne  ? K::Ne
                          : ex.op == Bk::Lt  ? K::Lt
                          : ex.op == Bk::Le  ? K::Le
                          : ex.op == Bk::Gt  ? K::Gt
                                             : K::Ge));
    emit(Ins{k, t, a, b, 0, 0}, ex.pos);
    return t;
  }
};

[[nodiscard]] inline Module emit_module(const Ast &A, const ResolveInfo &R,
                                       const std::vector<std::string> &names,
                                       Diags &D) {
  Module M{};
  Emitter E{A, R, names, D, M};
  E.run();
  return M;
}

} // namespace mjz::lox_ns
