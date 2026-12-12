#pragma once
// === vm.hpp ========================================
// the frame machine -- the interpreter over the FINAL destructed
// code ( phis gone , every SSA value one slot ) . ONE flat frame
// stack , no C++ recursion : Call pushes a frame ( regs sized
// fn.nslots -- a fresh vector , no fixed register count ) , Ret pops
// and writes the result into the caller 's recorded slot . the
// frame count is unbounded -- deep lox recursion grows the stack
// until the machine 's own memory answers ( NO invented depth cap ,
// the 0a89215 no-magic-constants rule ) .
//
// runtime errors are DATA ( rt_error ) : every message names what
// went wrong ( " expected 2 arguments but got 3 " , " operands must
// be numbers " , " undefined property 'x' " ) and carries the source
// position of the failing instruction -- the caller renders it with
// the same caret face the compile errors use , so a runtime fault
// points AT the source line that caused it ( better than the book 's
// bare line numbers ) .
//
// reference discipline : `Frame &fr` is re-fetched EVERY loop
// iteration ( a push reallocates the frame vector ) , and nothing
// touches `fr` after a push -- the pushed frame runs next .

#include "ir.hpp"
#include "value.hpp"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mjz::lox_ns {

struct RtErr {
  uint32_t pos{};
  std::string what{};
};

struct Vm {
  std::unordered_map<std::string, Value> globals{};
  std::optional<RtErr> err{};
  std::FILE *out{stdout}; // the Print target ( the corpus redirects )

  struct Frame {
    ClosureObj *cl{};          // retained ( the Frame 's dtor releases )
    std::vector<Value> regs{}; // sized cl->fn->nslots
    uint32_t ip{};             // the instruction cursor ( stays ON the
                               // Call while its callee runs )
    uint32_t await_dst{};      // the caller 's result slot
    bool is_ctor{};            // a class-init call : the instance wins
    Value ctor_result{};       // the instance under construction
    Frame() = default;
    // the move : the raw `cl` pointer rides the implicit move WITHOUT
    // nulling the source , and the moved-from Frame 's dtor would
    // double-release -- the explicit move takes the ownership cleanly
    Frame(Frame &&o) noexcept
        : cl(o.cl), regs(std::move(o.regs)), ip(o.ip),
          await_dst(o.await_dst), is_ctor(o.is_ctor),
          ctor_result(std::move(o.ctor_result)) {
      o.cl = nullptr;
    }
    Frame &operator=(Frame &&) = delete;
    ~Frame() {
      if (cl)
        cl->release();
    }
  };
  std::vector<Frame> frames{};

  void seed_clock() { // the one native ( the book 's )
    globals["clock"] = Value::take(new NativeObj([]() -> Value {
      return Value(double(std::clock()) / double(CLOCKS_PER_SEC));
    }));
  }

  void rt_error(uint32_t pos, std::string what) {
    if (!err)
      err = RtErr{pos, std::move(what)};
    frames.clear();
  }
  [[nodiscard]] uint32_t cur_pos() const noexcept {
    if (frames.empty())
      return 0;
    const Frame &f = frames.back();
    return f.ip < f.cl->fn->srcpos.size() ? f.cl->fn->srcpos[f.ip] : 0;
  }

  // -- the machine -----------------------------------------------------------
  [[nodiscard]] bool run(ClosureObj *entry) {
    frames.clear();
    err.reset();
    push_frame(entry, 0, nullptr, nullptr, nullptr, Value{});
    if (err)
      return false;
    return loop();
  }

  // one callee 's args : REG SLOTS in the CALLER 's file ( resolved
  // against caller_regs before the frame is built )
  void push_frame(ClosureObj *cl, uint32_t argc, const uint32_t *arg_slots,
                  const std::vector<Value> *caller_regs, Value *ctor,
                  Value this_override) {
    const Fn &f = *cl->fn;
    if (argc != f.nparams) {
      rt_error(cur_pos(), "expected " + std::to_string(f.nparams) +
                             " arguments but got " + std::to_string(argc));
      return;
    }
    cl->retain();
    Frame fr{};
    fr.cl = cl;
    fr.regs.assign(f.nslots ? f.nslots : 1, Value{});
    for (uint32_t i = 0; i < argc; ++i)
      fr.regs[i] = (*caller_regs)[arg_slots[i]];
    if (ctor) { // the instantiation call : the instance rides param 0
      fr.regs[0] = *ctor;
      fr.is_ctor = true;
      fr.ctor_result = *ctor;
    }
    if (this_override.k != Vk::Nil || this_override.obj) // a bound method
      fr.regs[0] = this_override;                        // 's receiver
    frames.push_back(std::move(fr));
  }

  [[nodiscard]] bool loop() {
    while (!frames.empty()) {
      Frame &fr = frames.back(); // re-fetched every pass ( pushes move it )
      const Fn &f = *fr.cl->fn;
      if (fr.ip >= f.code.size()) // a sealed tail : clamp to the last
        fr.ip = uint32_t(f.code.size()) - 1;
      const Ins &in = f.code[fr.ip];
      const uint32_t pos = fr.ip < f.srcpos.size() ? f.srcpos[fr.ip] : 0;
      const size_t depth = frames.size();
      switch (in.k) {
      // -- the pure shapes ------------------------------------------------
      case K::Const: {
        const Cst &c = f.consts[in.c];
        switch (c.k) {
        case Cst::CK::Num: fr.regs[in.dst] = Value(c.num); break;
        case Cst::CK::Bool: fr.regs[in.dst] = Value(c.b); break;
        case Cst::CK::Str: fr.regs[in.dst] = Value::str(c.s); break;
        case Cst::CK::Nil: fr.regs[in.dst] = Value{}; break;
        }
        ++fr.ip;
        break;
      }
      case K::Move:
        fr.regs[in.dst] = fr.regs[in.a];
        ++fr.ip;
        break;
      case K::Not:
        fr.regs[in.dst] = Value(!fr.regs[in.a].truthy());
        ++fr.ip;
        break;
      case K::Neg:
        if (fr.regs[in.a].k != Vk::Num) {
          rt_error(pos, "operand must be a number");
          return false;
        }
        fr.regs[in.dst] = Value(-fr.regs[in.a].num);
        ++fr.ip;
        break;
      case K::Add: {
        const Value &x = fr.regs[in.a], &y = fr.regs[in.b];
        if (x.k == Vk::Num && y.k == Vk::Num) {
          fr.regs[in.dst] = Value(x.num + y.num);
        } else if (x.k == Vk::Obj && x.obj->kind == Obj::OK::Str &&
                   y.k == Vk::Obj && y.obj->kind == Obj::OK::Str) {
          fr.regs[in.dst] =
              Value::str(static_cast<StrObj *>(x.obj)->s +
                         static_cast<StrObj *>(y.obj)->s);
        } else {
          rt_error(pos, "operands must be two numbers or two strings");
          return false;
        }
        ++fr.ip;
        break;
      }
      case K::Sub:
      case K::Mul:
      case K::Div:
      case K::Lt:
      case K::Le:
      case K::Gt:
      case K::Ge: {
        const Value &x = fr.regs[in.a], &y = fr.regs[in.b];
        if (x.k != Vk::Num || y.k != Vk::Num) {
          rt_error(pos, "operands must be numbers");
          return false;
        }
        Value r{};
        switch (in.k) {
        case K::Sub: r = Value(x.num - y.num); break;
        case K::Mul: r = Value(x.num * y.num); break;
        case K::Div: r = Value(x.num / y.num); break; // IEEE division
        case K::Lt: r = Value(x.num < y.num); break;   // ( 0 -> inf )
        case K::Le: r = Value(x.num <= y.num); break;
        case K::Gt: r = Value(x.num > y.num); break;
        default: r = Value(x.num >= y.num); break;
        }
        fr.regs[in.dst] = r;
        ++fr.ip;
        break;
      }
      case K::Eq:
        fr.regs[in.dst] = Value(fr.regs[in.a].equals(fr.regs[in.b]));
        ++fr.ip;
        break;
      case K::Ne:
        fr.regs[in.dst] = Value(!fr.regs[in.a].equals(fr.regs[in.b]));
        ++fr.ip;
        break;
      // -- the storage shapes ----------------------------------------------
      case K::GetGlb: {
        const std::string &nm = f.consts[in.c].s;
        const auto it = globals.find(nm);
        if (it == globals.end()) {
          rt_error(pos, "undefined variable '" + nm + "'");
          return false;
        }
        fr.regs[in.dst] = it->second;
        ++fr.ip;
        break;
      }
      case K::SetGlb:
        globals[f.consts[in.c].s] = fr.regs[in.a];
        ++fr.ip;
        break;
      case K::MakeCell: {
        CellObj *cell = new CellObj();
        *cell->box = fr.regs[in.a];
        fr.regs[in.dst] = Value::take(cell);
        ++fr.ip;
        break;
      }
      case K::GetCell: {
        CellObj *cell = as_cell(fr.regs[in.a], pos);
        if (!cell)
          return false;
        fr.regs[in.dst] = *cell->box;
        ++fr.ip;
        break;
      }
      case K::SetCell: {
        CellObj *cell = as_cell(fr.regs[in.a], pos);
        if (!cell)
          return false;
        *cell->box = fr.regs[in.b];
        ++fr.ip;
        break;
      }
      case K::GetUv: {
        CellObj *cell = uv(fr.cl, in.c);
        if (!cell) {
          rt_error(pos, "internal : missing upvalue slot");
          return false;
        }
        fr.regs[in.dst] = *cell->box;
        ++fr.ip;
        break;
      }
      case K::SetUv: {
        CellObj *cell = uv(fr.cl, in.c);
        if (!cell) {
          rt_error(pos, "internal : missing upvalue slot");
          return false;
        }
        *cell->box = fr.regs[in.a];
        ++fr.ip;
        break;
      }
      case K::MakeCls: {
        ClosureObj *cl = make_closure(fr, (*fr.cl->fns)[in.c], pos);
        if (!cl)
          return false;
        fr.regs[in.dst] = Value::take(cl);
        ++fr.ip;
        break;
      }
      // -- the calls ---------------------------------------------------------
      case K::Call: {
        const Value callee = fr.regs[in.a];
        if (!call_value(callee, in.b, f.pool[in.c].data(), fr, in.dst,
                        pos))
          return false;
        if (err)
          return false;
        if (frames.size() > depth) // a frame pushed : it runs next
          break;
        ++fr.ip; // the native / bare-class path answered inline
        break;
      }
      case K::CallM: {
        const std::string &nm = f.consts[in.c].s;
        const std::vector<uint32_t> &args = f.pool[in.d];
        if (fr.regs[in.a].k != Vk::Obj ||
            fr.regs[in.a].obj->kind != Obj::OK::Instance) {
          rt_error(pos, "only instances have methods");
          return false;
        }
        auto *inst = static_cast<InstanceObj *>(fr.regs[in.a].obj);
        ClosureObj *m = inst->cls->find(nm);
        if (m) { // the method arm : bind + call
          fr.await_dst = in.dst;
          // the receiver rides param 0 ( the override ) ; the pool
          // args ride after it
          std::vector<uint32_t> full{0};
          for (uint32_t j = 0; j < in.b; ++j)
            full.push_back(args[j]);
          push_frame(m, in.b + 1, full.data(), &fr.regs, nullptr,
                     Value::take(inst));
          if (err)
            return false;
          break; // the method 's frame runs next
        }
        // the field arm : a field may hold the callable
        const auto it = inst->fields.find(nm);
        if (it == inst->fields.end()) {
          rt_error(pos, "undefined property '" + nm + "'");
          return false;
        }
        if (!call_value(it->second, in.b, args.data(), fr, in.dst, pos))
          return false;
        if (err)
          return false;
        if (frames.size() > depth)
          break;
        ++fr.ip;
        break;
      }
      case K::GetProp: {
        const std::string &nm = f.consts[in.c].s;
        if (fr.regs[in.a].k != Vk::Obj ||
            fr.regs[in.a].obj->kind != Obj::OK::Instance) {
          rt_error(pos, "only instances have properties");
          return false;
        }
        auto *inst = static_cast<InstanceObj *>(fr.regs[in.a].obj);
        const auto it = inst->fields.find(nm);
        if (it != inst->fields.end())
          fr.regs[in.dst] = it->second; // fields shadow methods
        else if (ClosureObj *m = inst->cls->find(nm)) {
          BoundObj *b = new BoundObj(Value(fr.regs[in.a]), m);
          fr.regs[in.dst] = Value::take(b);
        } else {
          rt_error(pos, "undefined property '" + nm + "'");
          return false;
        }
        ++fr.ip;
        break;
      }
      case K::SetProp: {
        const std::string &nm = f.consts[in.c].s;
        if (fr.regs[in.a].k != Vk::Obj ||
            fr.regs[in.a].obj->kind != Obj::OK::Instance) {
          rt_error(pos, "only instances have properties");
          return false;
        }
        static_cast<InstanceObj *>(fr.regs[in.a].obj)->fields[nm] =
            fr.regs[in.b];
        ++fr.ip;
        break;
      }
      case K::SuperGet: {
        const std::string &nm = f.consts[in.c].s;
        if (fr.regs[in.a].k != Vk::Obj ||
            fr.regs[in.a].obj->kind != Obj::OK::Class) {
          rt_error(pos, "superclass must be a class");
          return false;
        }
        ClosureObj *m = static_cast<ClassObj *>(fr.regs[in.a].obj)->find(nm);
        if (!m) {
          rt_error(pos, "undefined property '" + nm + "'");
          return false;
        }
        // the receiver : the CURRENT method 's `this` ( param slot 0 )
        BoundObj *b = new BoundObj(Value(fr.regs[0]), m);
        fr.regs[in.dst] = Value::take(b);
        ++fr.ip;
        break;
      }
      case K::MakeClass: {
        const std::string &nm = f.consts[in.c].s;
        ClassObj *cls = new ClassObj(nm);
        if (in.a != none_v) {
          if (fr.regs[in.a].k != Vk::Obj ||
              fr.regs[in.a].obj->kind != Obj::OK::Class) {
            cls->release();
            rt_error(pos, "superclass must be a class");
            return false;
          }
          cls->superclass = static_cast<ClassObj *>(fr.regs[in.a].obj);
          cls->superclass->retain();
        }
        // the methods : closures created in THIS frame ( their
        // captures walk the current closure 's cells ) ; a method
        // that uses `super` gets the appended super cell ( the
        // superclass value , bound at the class declaration )
        const std::vector<uint32_t> &ents = f.pool[in.d];
        for (uint32_t j = 0; j < in.b; ++j) {
          const std::string &mname = f.consts[ents[2 * j]].s;
          const Fn *mfn = &(*fr.cl->fns)[ents[2 * j + 1]];
          ClosureObj *cl = make_closure(fr, *mfn, pos);
          if (!cl) {
            cls->release();
            return false;
          }
          if (mfn->uses_super) {
            CellObj *sc = new CellObj();
            *sc->box = in.a != none_v ? Value(fr.regs[in.a]) : Value{};
            sc->retain();
            cl->cells.push_back(sc);
          }
          cls->methods[mname] = Value::take(cl);
        }
        fr.regs[in.dst] = Value::take(cls);
        ++fr.ip;
        break;
      }
      // -- the visible side ---------------------------------------------------
      case K::Print: {
        std::string s = fr.regs[in.a].format();
        s += '\n';
        std::fwrite(s.data(), 1, s.size(), out);
        ++fr.ip;
        break;
      }
      // -- the terminators ---------------------------------------------------
      case K::Br:
        fr.ip = f.blocks[in.a].begin;
        break;
      case K::Cbr: {
        const uint32_t t = fr.regs[in.a].truthy() ? in.b : in.c;
        fr.ip = f.blocks[t].begin;
        break;
      }
      case K::Ret: {
        Value result = in.a != none_v ? Value(fr.regs[in.a]) : Value{};
        if (fr.is_ctor) // whatever init returned , the instance wins
          result = Value(fr.ctor_result);
        frames.pop_back();
        if (frames.empty())
          return true; // the script 's own return
        Frame &caller = frames.back();
        caller.regs[caller.await_dst] = result;
        ++caller.ip; // past the Call that started this frame
        break;
      }
      case K::Phi: // the SSA placeholder -- never in the final code
        ++fr.ip;
        break;
      }
    }
    return true;
  }

  // -- the call plumbing ------------------------------------------------------
  // one general callee : a closure , a class ( an instantiation ) , a
  // bound method , or a native . a pushed frame means " it runs next "
  // ( the caller 's ip stays ON its Call instr ; Ret advances it ) .
  [[nodiscard]] bool call_value(const Value &callee, uint32_t argc,
                                const uint32_t *arg_slots, Frame &caller,
                                uint32_t dst, uint32_t pos) {
    if (callee.k != Vk::Obj) {
      rt_error(pos, "can only call functions and classes");
      return false;
    }
    switch (callee.obj->kind) {
    case Obj::OK::Closure: {
      auto *cl = static_cast<ClosureObj *>(callee.obj);
      caller.await_dst = dst;
      push_frame(cl, argc, arg_slots, &caller.regs, nullptr, Value{});
      return true;
    }
    case Obj::OK::Class: {
      auto *cls = static_cast<ClassObj *>(callee.obj);
      InstanceObj *inst = new InstanceObj(cls);
      Value inst_v = Value::take(inst);
      if (ClosureObj *init = cls->find("init")) {
        caller.await_dst = dst;
        // the receiver rides as the first argument ( param slot 0 )
        std::vector<uint32_t> full{0};
        for (uint32_t i = 0; i < argc; ++i)
          full.push_back(arg_slots[i]);
        push_frame(init, argc + 1, full.data(), &caller.regs, &inst_v,
                   Value{});
        return true;
      }
      if (argc != 0) {
        rt_error(pos, "expected 0 arguments but got " +
                          std::to_string(argc));
        return false;
      }
      caller.regs[dst] = inst_v; // the bare instance
      return true;
    }
    case Obj::OK::BoundM: {
      auto *b = static_cast<BoundObj *>(callee.obj);
      caller.await_dst = dst;
      std::vector<uint32_t> full{0};
      for (uint32_t i = 0; i < argc; ++i)
        full.push_back(arg_slots[i]);
      push_frame(b->method, argc + 1, full.data(), &caller.regs,
                  nullptr, b->receiver);
      return true;
    }
    case Obj::OK::Native: {
      caller.regs[dst] = static_cast<NativeObj *>(callee.obj)->fn();
      return true;
    }
    default:
      rt_error(pos, "can only call functions and classes");
      return false;
    }
  }

  // one closure 's cells from the CURRENT frame 's view ( the capture
  // spec : a local 's cell , or the parent closure 's own uv )
  [[nodiscard]] ClosureObj *make_closure(const Frame &fr, const Fn &g,
                                         uint32_t pos) {
    ClosureObj *cl = new ClosureObj(&g, fr.cl->fns);
    for (const Capture &cp : g.captures) {
      if (cp.is_local) {
        CellObj *cell = as_cell(fr.regs[cp.idx], pos);
        if (!cell) {
          cl->release();
          return nullptr;
        }
        cell->retain();
        cl->cells.push_back(cell);
      } else {
        if (cp.idx >= fr.cl->cells.size()) {
          cl->release();
          rt_error(pos, "internal : missing upvalue slot");
          return nullptr;
        }
        Obj *cell = fr.cl->cells[cp.idx];
        cell->retain();
        cl->cells.push_back(cell);
      }
    }
    return cl;
  }
  [[nodiscard]] CellObj *as_cell(const Value &v, uint32_t pos) {
    if (v.k == Vk::Obj && v.obj->kind == Obj::OK::Cell)
      return static_cast<CellObj *>(v.obj);
    rt_error(pos, "internal : expected a captured-local cell");
    return nullptr;
  }
  [[nodiscard]] static CellObj *uv(ClosureObj *cl, uint32_t idx) noexcept {
    return idx < cl->cells.size() ? static_cast<CellObj *>(cl->cells[idx])
                                  : nullptr;
  }
};

} // namespace mjz::lox_ns
