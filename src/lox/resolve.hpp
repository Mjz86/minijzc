#pragma once
// === resolve.hpp ========================================
// the resolver -- the jlox pass that decides WHERE every variable
// lives BEFORE codegen ( the two-pass shape the SSA design wants :
// a local that will be captured must live in a CELL , and the emitter
// must know that at the local 's declaration ) .
//
// every identifier use is annotated with its storage :
//   Global : the runtime global table ( any name no enclosing
//            function declares )
//   Local  : the owning function 's vreg ( captured locals live in
//            cells ; the emitter consults locals[i].captured )
//   Uv     : a capture of the nearest enclosing closure , threaded
//            through the intermediate closures ( the jlox
//            resolve_upvalue recursion -- each level mints one
//            upvalue slot per distinct captured name )
//
// the checks ( all with source-position diagnostics ) : duplicate
// names in one scope , reading a local in its own initializer ,
// returning from top level , returning a value from an initializer ,
// `this` outside a class , `super` outside a class / in a class with
// no superclass .

#include "ast.hpp"
#include "ir.hpp"
#include "source.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mjz::lox_ns {

struct VarRef {
  enum class W : uint8_t { Global, Local, Uv } w{};
  uint32_t idx{};
  bool is_local{}; // Local refs : the vreg rides idx
};

struct LocalDecl { // one declared local of one function
  uint32_t name{};
  bool defined{};  // jlox 's " declared vs initialized " distinction
  bool captured{};  // lives in a cell from its declaration on
};

struct FnSig { // the resolver 's answer per fns-table entry
  bool is_method{};  // param 0 = `this`
  bool is_init{};    // named "init" -- `this` is the return value
  uint32_t nparams{}; // INCLUDES `this` for methods
  uint32_t nlocals{}; // params + body locals ( the vreg numbering )
  bool uses_super{};  // the closure needs the appended super upvalue
  std::vector<LocalDecl> locals{};
  std::vector<Capture> captures{}; // the closure layout
};

struct ResolveInfo {
  std::vector<VarRef> refs{}; // per expr-arena index ( every use )
  std::vector<FnSig> sigs{};  // per fns-table index
  std::vector<uint32_t> stmt_local{}; // per stmt-arena index : the
  // declared local 's vreg ( none_v = a global / not a declaration )
};

struct Resolver {
  const Ast &A;
  const std::vector<std::string> &names;
  Diags &D;
  ResolveInfo R{};

  struct FnCtx {
    uint32_t fn{};             // the fns-table index ( none_v = script )
    bool is_method{};
    bool is_init{};
    bool uses_super{};
    std::vector<LocalDecl> locals{}; // params first , then declarations
    std::vector<Capture> captures{}; // uv slots in first-encounter order
  };
  std::vector<FnCtx> stack{};  // the function nesting ; back = innermost
  std::vector<bool> in_class{}; // the class nesting ( this / super )
  std::vector<bool> class_super{};
  uint32_t scope_mark{};        // one-per-block scratch for duplicates

  Resolver(const Ast &a, const std::vector<std::string> &nm, Diags &d)
      : A(a), names(nm), D(d) {
    R.refs.assign(A.es.size(), VarRef{});
    R.sigs.assign(A.fns.size(), FnSig{});
    R.stmt_local.assign(A.ss.size(), none_v);
    stack.push_back(FnCtx{}); // the script level
  }

  void err(uint32_t pos, uint32_t len, std::string what) {
    D.add(pos, len, std::move(what));
  }
  FnCtx &cur() { return stack.back(); }
  [[nodiscard]] uint32_t declare_local(uint32_t name, uint32_t pos,
                                       uint32_t len) {
    // the SCRIPT level declares nothing : top-level names are globals
    // ( the REPL 's line-to-line persistence rides the global table )
    if (stack.size() <= 1)
      return none_v;
    FnCtx &f = cur();
    // duplicates only within the CURRENT block scope ( jlox 's rule )
    const uint32_t from = scope_mark;
    for (uint32_t i = uint32_t(f.locals.size()); i-- > from;)
      if (f.locals[i].name == name) {
        err(pos, len, "already a variable named '" + names[name] +
                          "' in this scope");
        return none_v;
      }
    f.locals.push_back(LocalDecl{name, false, false});
    return uint32_t(f.locals.size() - 1);
  }

  // -- the jlox resolution --------------------------------------------------
  // resolve in the CURRENT function only ( backward : shadowing wins )
  [[nodiscard]] int32_t resolve_local(const FnCtx &f, uint32_t name) const {
    for (uint32_t i = uint32_t(f.locals.size()); i-- > 0;)
      if (f.locals[i].name == name)
        return int32_t(i);
    return -1;
  }
  // resolve a capture for the fn at stack[depth] : walk outward --
  // every intermediate level mints its OWN upvalue slot ( the jlox
  // resolveUpvalue recursion ) . depth 0 is the script level : it
  // carries NO locals ( top-level declarations are globals -- the
  // REPL 's line-to-line persistence rides them ) .
  [[nodiscard]] int32_t resolve_upvalue(uint32_t depth, uint32_t name,
                                        uint32_t pos, uint32_t len) {
    if (depth == 0)
      return -1; // past the script : a global
    FnCtx &enclosing = stack[depth - 1];
    const int32_t local = resolve_local(enclosing, name);
    if (local >= 0) {
      if (!enclosing.locals[size_t(local)].defined)
        err(pos, len, "cannot read local variable '" + names[name] +
                          "' in its own initializer");
      enclosing.locals[size_t(local)].captured = true;
      return add_upvalue(depth, Capture{true, uint32_t(local)});
    }
    const int32_t up = resolve_upvalue(depth - 1, name, pos, len);
    if (up >= 0)
      return add_upvalue(depth, Capture{false, uint32_t(up)});
    return -1;
  }
  // one uv slot per distinct capture at level `depth` ( first order )
  [[nodiscard]] int32_t add_upvalue(uint32_t depth, Capture cp) {
    FnCtx &f = stack[depth];
    for (uint32_t u = 0; u < f.captures.size(); ++u)
      if (f.captures[u].is_local == cp.is_local &&
          f.captures[u].idx == cp.idx)
        return int32_t(u);
    f.captures.push_back(cp);
    return int32_t(f.captures.size() - 1);
  }

  // the whole-variable resolution for one use
  VarRef resolve_name(uint32_t name, uint32_t pos, uint32_t len) {
    const int32_t local = resolve_local(cur(), name);
    if (local >= 0) {
      if (!cur().locals[size_t(local)].defined) // jlox 's own-init rule
        err(pos, len, "cannot read local variable '" + names[name] +
                          "' in its own initializer");
      return VarRef{VarRef::W::Local, uint32_t(local), true};
    }
    const int32_t up =
        resolve_upvalue(uint32_t(stack.size()) - 1, name, pos, len);
    if (up >= 0)
      return VarRef{VarRef::W::Uv, uint32_t(up), false};
    return VarRef{VarRef::W::Global, 0, false};
  }

  // -- the walk ---------------------------------------------------------------
  void run() { stmts_of(A.root); }

  void stmts_of(uint32_t s) {
    for (uint32_t kid : A.lists[A.ss[s].a])
      stmt(kid);
  }

  void stmt(uint32_t s) {
    const Stmt &st = A.ss[s];
    switch (st.k) {
    case Sk::Expr:
      expr(st.e);
      return;
    case Sk::Var: {
      // jlox discipline : DECLARE ( undefined ) , resolve the init ,
      // then define -- so reading the name inside its own initializer
      // is an error even when an outer variable exists
      const uint32_t local = declare_local(st.name, st.pos,
                                          A.names[st.name].size());
      R.stmt_local[s] = local;
      expr(st.e);
      if (local != none_v)
        cur().locals[local].defined = true;
      return;
    }
    case Sk::Print:
      expr(st.e);
      return;
    case Sk::Block: {
      const uint32_t save = scope_mark;
      scope_mark = uint32_t(cur().locals.size());
      stmts_of(s);
      scope_mark = save;
      return;
    }
    case Sk::If:
      expr(st.e);
      stmt(st.a);
      if (st.b)
        stmt(st.b);
      return;
    case Sk::While:
      expr(st.e);
      stmt(st.a);
      return;
    case Sk::Fun: {
      // the name is declared in the ENCLOSING scope before the body (
      // recursion stays legal ) -- the fn table entry rides st.fn
      const uint32_t local =
          declare_local(A.fns[st.fn].name, A.fns[st.fn].pos,
                        A.names[A.fns[st.fn].name].size());
      R.stmt_local[s] = local;
      if (local != none_v)
        cur().locals[local].defined = true;
      function(st.fn, false, false);
      return;
    }
    case Sk::Ret: {
      if (stack.size() == 1) {
        err(st.pos, 6, "cannot return from top-level code");
      } else if (cur().is_init && st.e) {
        err(st.pos, 6, "cannot return a value from an initializer");
      }
      expr(st.e);
      return;
    }
    case Sk::Class:
      class_decl(s);
      return;
    }
  }

  void function(uint32_t fn_idx, bool is_method, bool is_init) {
    const FunNode &f = A.fns[fn_idx];
    FnCtx ctx{};
    ctx.fn = fn_idx;
    ctx.is_method = is_method;
    ctx.is_init = is_init;
    // the params ( `this` first for methods ) -- duplicate check inside
    const uint32_t save = scope_mark;
    scope_mark = 0;
    if (is_method) {
      const uint32_t this_name = intern("this");
      ctx.locals.push_back(LocalDecl{this_name, true, false});
    }
    for (uint32_t p : f.params) {
      for (auto &l : ctx.locals)
        if (l.name == p) {
          err(f.pos, A.names[p].size(),
              "duplicate parameter '" + A.names[p] + "'");
          break;
        }
      ctx.locals.push_back(LocalDecl{p, true, false});
    }
    scope_mark = uint32_t(ctx.locals.size());
    stack.push_back(ctx);
    in_class.push_back(in_class.empty() ? false : in_class.back());
    class_super.push_back(class_super.empty() ? false : class_super.back());
    stmt(f.body);
    const FnCtx done = stack.back(); // the filled copy
    in_class.pop_back();
    class_super.pop_back();
    stack.pop_back();
    scope_mark = save;
    // publish the sig
    FnSig sig{};
    sig.is_method = is_method;
    sig.is_init = is_init;
    sig.nparams = uint32_t(f.params.size()) + (is_method ? 1 : 0);
    sig.locals = done.locals;
    sig.captures = done.captures;
    sig.uses_super = done.uses_super;
    sig.nlocals = uint32_t(done.locals.size());
    R.sigs[fn_idx] = sig;
  }

  void class_decl(uint32_t s) {
    const Stmt &st = A.ss[s];
    if (st.sup)
      expr(st.sup);
    const uint32_t local =
        declare_local(st.name, st.pos, A.names[st.name].size());
    R.stmt_local[s] = local;
    if (local != none_v)
      cur().locals[local].defined = true;
    in_class.push_back(true);
    class_super.push_back(st.sup != 0);
    for (uint32_t m : A.lists[st.kids]) {
      const FunNode &f = A.fns[m];
      const bool init = A.names[f.name] == "init";
      function(m, true, init);
    }
    class_super.pop_back();
    in_class.pop_back();
  }

  uint32_t intern(const char *nm) {
    for (uint32_t i = 0; i < A.names.size(); ++i)
      if (A.names[i] == nm)
        return i;
    // not in the source : mint it ( `this` is synthetic )
    return none_v; // ( every real use carries a source token -- the
                   // synthetic this rides the PARAM slot 0 instead )
  }

  void expr(uint32_t e) {
    if (!e)
      return;
    const Expr &ex = A.es[e];
    switch (ex.k) {
    case Ek::Lit:
      return;
    case Ek::Var:
      R.refs[e] = resolve_name(ex.name, ex.pos, ex.len);
      return;
    case Ek::LogOr:
    case Ek::LogAnd:
    case Ek::Bin:
      expr(ex.a);
      expr(ex.b);
      return;
    case Ek::Un:
      expr(ex.a);
      return;
    case Ek::Call:
      expr(ex.a);
      for (uint32_t a : A.lists[ex.args])
        expr(a);
      return;
    case Ek::Get:
      expr(ex.a);
      return;
    case Ek::Set:
      expr(ex.a);
      expr(ex.b);
      return;
    case Ek::This:
      if (in_class.empty() || !in_class.back() || !is_method_now()) {
        err(ex.pos, ex.len, "cannot use 'this' outside of a class");
        return;
      }
      R.refs[e] = VarRef{VarRef::W::Local, 0, true}; // param slot 0
      return;
    case Ek::Super:
      if (in_class.empty() || !in_class.back() || !is_method_now()) {
        err(ex.pos, ex.len, "cannot use 'super' outside of a class");
        return;
      }
      if (!class_super.back()) {
        err(ex.pos, ex.len,
            "cannot use 'super' in a class with no superclass");
        return;
      }
      cur().uses_super = true; // the method closure appends the uv
      return;
    case Ek::Assign:
      // the value resolves FIRST ( then the target annotation )
      expr(ex.b);
      R.refs[e] = resolve_name(ex.name, ex.pos, ex.len);
      return;
    }
  }
  [[nodiscard]] bool is_method_now() const {
    return !stack.empty() && stack.back().is_method;
  }
};

[[nodiscard]] inline ResolveInfo resolve(const Ast &A,
                                        const std::vector<std::string> &names,
                                        Diags &D) {
  Resolver Rv{A, names, D};
  Rv.run();
  return std::move(Rv.R);
}

} // namespace mjz::lox_ns
