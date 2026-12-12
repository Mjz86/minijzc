#pragma once
// === value.hpp ========================================
// the runtime values -- a tagged Value ( nil / bool / number / object )
// over an intrusive-refcounted Obj family . NO MAGIC CONSTANTS : the
// object graph owns std::vector / std::string / std::unordered_map
// storage that grows on demand ( no interned string caps , no fixed
// frame count , no arity limits ) .
//
// objects : Str , Cell ( one captured local -- mutable through the
// whole closure chain ) , Closure ( a Fn + its captured cells ) ,
// Class ( the method table ) , Instance ( the field table ) ,
// BoundMethod , Native ( the clock ) .
//
// memory : intrusive refcounts ( a Value copy retains , a destruction
// releases ) . cycles are NOT collected ( the known limit -- the
// class / instance / closure graph can cycle ; a mark-sweep
// collector is the follow-up , noted in the README ) .

#include "ir.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace mjz::lox_ns {

struct Value; // fwd ( the object family below holds Values )

// ============================================================================
// the object root
// ============================================================================
struct Obj {
  enum class OK : uint8_t {
    Str, Cell, Closure, Class, Instance, BoundM, Native
  };
  const OK kind{};
  uint32_t rc{1};
  virtual ~Obj() = default;
  explicit Obj(OK k) : kind(k) {}
  void retain() noexcept { ++rc; }
  void release() noexcept {
    if (!--rc)
      delete this;
  }
};

struct StrObj final : Obj {
  std::string s{};
  explicit StrObj(std::string v) : Obj(Obj::OK::Str), s(std::move(v)) {}
};

// one captured local : a mutable heap box . the defining frame 's
// vreg holds the Value OF THIS CELL during its whole lifetime ; every
// read / write -- in the defining function and in every closure that
// captured it -- goes through the box ( the SSA-safe design : a
// single-def value like any other )
struct CellObj final : Obj {
  Value *box{}; // a heap Value ( defined out-of-line below )
  CellObj();
  ~CellObj() override;
};

// ============================================================================
// the value
// ============================================================================
enum class Vk : uint8_t { Nil, Bool, Num, Obj };

struct Value {
  Vk k{Vk::Nil};
  union {
    double num{};
    bool b;
  };
  Obj *obj{}; // retained while this Value lives

  Value() noexcept = default;
  /*implicit*/ Value(double d) noexcept : k(Vk::Num), num(d) {}
  /*implicit*/ Value(bool bo) noexcept : k(Vk::Bool) { b = bo; }

  Value(const Value &o) noexcept : k(o.k), num(o.num), obj(o.obj) {
    if (k == Vk::Obj && obj)
      obj->retain();
  }
  Value(Value &&o) noexcept : k(o.k), num(o.num), obj(o.obj) {
    o.k = Vk::Nil;
    o.obj = nullptr;
  }
  Value &operator=(const Value &o) noexcept {
    if (this != &o) {
      const Vk k2 = k;
      Obj *const o2 = obj;
      k = o.k;
      num = o.num; // the union copies by the largest member
      obj = o.obj;
      if (k == Vk::Obj && obj)
        obj->retain();
      if (k2 == Vk::Obj && o2)
        o2->release();
    }
    return *this;
  }
  Value &operator=(Value &&o) noexcept {
    if (this != &o) {
      const Vk k2 = k;
      Obj *const o2 = obj;
      k = o.k;
      num = o.num;
      obj = o.obj;
      o.k = Vk::Nil;
      o.obj = nullptr;
      if (k2 == Vk::Obj && o2)
        o2->release();
    }
    return *this;
  }
  ~Value() {
    if (k == Vk::Obj && obj)
      obj->release();
  }

  // the retained-object constructor ( o arrives with rc >= 1 -- the
  // caller 's reference is MOVED into this Value )
  static Value take(Obj *o) noexcept {
    Value v{};
    v.k = Vk::Obj;
    v.obj = o;
    return v;
  }
  static Value str(std::string s) {
    return take(new StrObj(std::move(s)));
  }

  // Lox truthiness : ONLY nil and false are falsy ( 0 and NaN are
  // truthy -- the book 's rule )
  [[nodiscard]] bool truthy() const noexcept {
    switch (k) {
    case Vk::Nil:
      return false;
    case Vk::Bool:
      return b;
    default:
      return true;
    }
  }
  // the Lox == : nil==nil , bool==bool , number==number ( IEEE -- NaN
  // != NaN ) , strings by CONTENT , everything else by identity
  [[nodiscard]] bool equals(const Value &o) const noexcept;
  // the print spelling ( "<fn name>" , the class name , "X instance" ,
  // numbers shortest-round-trip , strings raw )
  [[nodiscard]] std::string format() const;
};

// ============================================================================
// the objects that hold Values ( defined after Value is complete )
// ============================================================================
inline CellObj::CellObj() : Obj(Obj::OK::Cell) { box = new Value(); }
inline CellObj::~CellObj() { delete box; }

struct ClosureObj final : Obj {
  const Fn *fn{};                   // the compiled code
  const std::vector<Fn> *fns{};     // fn 's module ( the fn-table
                                    // lookups at runtime -- the REPL 's
                                    // per-line modules stay alive through
                                    // this pointer )
  std::vector<Obj *> cells{};        // the captured cells ( CellObj* )
  ClosureObj(const Fn *f, const std::vector<Fn> *m)
      : Obj(Obj::OK::Closure), fn(f), fns(m) {}
  ~ClosureObj() override {
    for (Obj *c : cells)
      c->release();
  }
};

struct ClassObj final : Obj {
  std::string name{};
  ClassObj *superclass{}; // retained ; nullptr = none
  std::unordered_map<std::string, Value> methods{};
  explicit ClassObj(std::string n) : Obj(Obj::OK::Class), name(std::move(n)) {}
  ~ClassObj() override {
    if (superclass)
      superclass->release();
  }
  // the method walk ( the chain ) -- nullptr when absent
  [[nodiscard]] ClosureObj *find(const std::string &m) const noexcept;
};

struct InstanceObj final : Obj {
  ClassObj *cls{}; // retained
  std::unordered_map<std::string, Value> fields{};
  explicit InstanceObj(ClassObj *c) : Obj(Obj::OK::Instance), cls(c) {
    if (cls)
      cls->retain();
  }
  ~InstanceObj() override {
    if (cls)
      cls->release();
  }
};

struct BoundObj final : Obj { // a method bound to its receiver
  Value receiver{};
  ClosureObj *method{}; // retained inside the Value
  BoundObj(Value r, ClosureObj *m)
      : Obj(Obj::OK::BoundM), receiver(std::move(r)), method(m) {}
};

struct NativeObj final : Obj {
  Value (*fn)(); // the clock -- answers a Value
  explicit NativeObj(Value (*f)()) : Obj(Obj::OK::Native), fn(f) {}
};

inline ClosureObj *ClassObj::find(const std::string &m) const noexcept {
  for (const ClassObj *c = this; c; c = c->superclass) {
    const auto it = c->methods.find(m);
    if (it != c->methods.end())
      return static_cast<ClosureObj *>(it->second.obj);
  }
  return nullptr;
}

// -- the two Value methods that need the family complete ----------------------
inline bool Value::equals(const Value &o) const noexcept {
  if (k != o.k)
    return false; // nil never equals false , 1 never equals true
  switch (k) {
  case Vk::Nil:
    return true;
  case Vk::Bool:
    return b == o.b;
  case Vk::Num:
    return num == o.num;
  case Vk::Obj:
    if (obj == o.obj)
      return true;
    if (obj->kind == Obj::OK::Str && o.obj->kind == Obj::OK::Str)
      return static_cast<StrObj *>(obj)->s ==
             static_cast<StrObj *>(o.obj)->s;
    return false; // instances / classes / closures : identity
  }
  return false;
}

// the number spelling : the shortest round-trip form ( %g 's shape --
// the book 's own printer ) ; inf / nan keep their names
inline std::string num_str(double d) {
  char buf[64];
  const int n = std::snprintf(buf, sizeof buf, "%g", d);
  return std::string(buf, size_t(n > 0 ? n : 0));
}

inline std::string Value::format() const {
  switch (k) {
  case Vk::Nil:
    return "nil";
  case Vk::Bool:
    return b ? "true" : "false";
  case Vk::Num:
    return num_str(num);
  case Vk::Obj:
    switch (obj->kind) {
    case Obj::OK::Str:
      return static_cast<StrObj *>(obj)->s;
    case Obj::OK::Closure:
      return "<fn " + static_cast<ClosureObj *>(obj)->fn->name + ">";
    case Obj::OK::BoundM:
      return "<fn " +
             std::string(static_cast<BoundObj *>(obj)->method->fn->name) +
             ">";
    case Obj::OK::Class:
      return static_cast<ClassObj *>(obj)->name;
    case Obj::OK::Instance:
      return static_cast<InstanceObj *>(obj)->cls->name + " instance";
    case Obj::OK::Cell:
      return "<cell>"; // internal -- never printed from source
    case Obj::OK::Native:
      return "<native fn>";
    }
    break;
  }
  return "nil";
}

} // namespace mjz::lox_ns
