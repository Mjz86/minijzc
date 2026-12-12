#pragma once
// === ir.hpp ========================================
// the IR -- one flat instruction vector per function with block
// ranges over it ( the minijz main tree 's own discipline ) . the
// instruction set is a THREE-ADDRESS machine over VREGS :
//   pre-SSA  : every local / temp / cell is a vreg ; assignments are
//              Move{dst=vreg} -- the multi-def shape the SSA pass
//              then splits into single-assignment values with phis
//   post-SSA : operands are SSA value ids ( the def sites ) , each
//              block 's phis ride fn.phis with N-ARY entries ( one per
//              positional pred slot -- no merge chains , the IR is
//              n-ary by design )
//   final    : the destructed code -- phis are GONE , each SSA value
//              owns its own slot ( the register file IS the slot
//              space , sized fn.nslots -- a fresh vector per frame ,
//              NO fixed size , no magic caps anywhere )
//
// NO MAGIC CONSTANTS ( the author 's 0a89215 ask ) : every table is
// a std::vector that grows on demand ; indices are uint32_t ; there
// is no code-size cap , no jump-distance limit , no arity limit .

#include <cstdint>
#include <string>
#include <vector>

namespace mjz::lox_ns {

inline constexpr uint32_t none_v = uint32_t(-1);

enum class K : uint8_t {
  Const,   // {dst, c}            dst = consts[c]
  Move,    // {dst, a}            dst = a
  Not,     // {dst, a}            dst = !truthy(a)
  Neg,     // {dst, a}            dst = -a ( numbers only )
  Add,     // {dst, a, b}         + ( numbers or strings )
  Sub, Mul, Div, Eq, Ne, Lt, Le, Gt, Ge,
  GetGlb,  // {dst, c}            dst = globals[name(c)]
  SetGlb,  // {a, c}              globals[name(c)] = a
  MakeCell,// {dst, a}            dst = cell(a)   ( captured locals )
  GetCell, // {dst, a}            dst = *a
  SetCell, // {a, b}              *a = b
  GetUv,   // {dst, c}            dst = *closure.uv[c]
  SetUv,   // {a, c}              *closure.uv[c] = a
  MakeCls, // {dst, c}            dst = closure(fns[c], captures)
  Call,    // {dst, a, b, c}      dst = a(pool[c][0..b)...)
  CallM,   // {dst, a, c, b, d}   dst = a.name(pool[d][0..b)...)
  GetProp, // {dst, a, c}         dst = a.name(c)
  SetProp, // {a, b, c}           a.name(c) = b  ( evaluates to b )
  SuperGet,// {dst, a, c}         dst = bind(a.name(c), this)
  MakeClass,// {dst, a, c, b, d}  dst = class name(c) < a
  Print,   // {a}                 print a
  Br,      // {a}                 goto block a
  Cbr,     // {a, b, c}           goto truthy(a) ? b : c
  Ret,     // {a}                 return a ( none_v = void / nil )
  Phi      // {dst}               SSA placeholder -- destruct removes
};

struct Cst { // the per-function constant pool
  enum class CK : uint8_t { Num, Str, Bool, Nil } k{};
  double num{};
  bool b{};
  std::string s{};
};

struct Ins {
  K k{};
  uint32_t dst{}, a{}, b{}, c{}, d{};
};

struct Blk { // a block is a half-open range of the code vector
  uint32_t begin{}, end{};
};

// one closure capture : a local of the ENCLOSING frame ( its vreg
// holds the cell ) or an enclosing closure 's own upvalue slot
struct Capture {
  bool is_local{};
  uint32_t idx{};
};

struct Fn {
  std::string name{"script"};   // for messages + printing
  uint32_t nparams{};           // vregs [0, nparams)
  uint32_t nvars{};             // pre-SSA vreg count ( locals + temps )
  bool is_method{};              // param 0 is `this`
  bool uses_super{};            // needs the appended super upvalue
  std::vector<Ins> code{};      // flat ; the last ins of a block is its
                                // terminator ( Br / Cbr / Ret )
  std::vector<Blk> blocks{};
  std::vector<Cst> consts{};    // per-function constant pool
  std::vector<std::vector<uint32_t>> pool{}; // arg lists + method lists
  std::vector<Capture> captures{};          // the closure layout
  std::vector<uint32_t> srcpos{};           // per-ins source offset
  // -- the SSA tables ( ssa_construct fills , destruct consumes ) ------
  struct PhiT {                 // one phi : a N-ary record
    uint32_t block{};
    uint32_t var{};             // the pre-SSA vreg it merges
    uint32_t dst{};             // the phi 's own SSA slot
    std::vector<uint32_t> in{}; // per POSITIONAL pred slot : the
                                // incoming SSA id ( none_v = unseeded )
  };
  std::vector<PhiT> phis{};
  uint32_t nslots{};            // SSA slot count = the VM register count
  // pre-SSA vreg -> its CELL 's final slot ( a captured local is
  // single-def : ONE MakeCell -- its def site IS the slot ) ; the
  // module-level capture rewiring ( build_ssa ) consumes it
  std::vector<uint32_t> cell_slots{};

  [[nodiscard]] uint32_t cnum(double v) {
    for (uint32_t i = 0; i < consts.size(); ++i)
      if (consts[i].k == Cst::CK::Num && consts[i].num == v)
        return i;
    consts.push_back(Cst{Cst::CK::Num, v, false, {}});
    return uint32_t(consts.size() - 1);
  }
  [[nodiscard]] uint32_t cstr(const std::string &s) {
    for (uint32_t i = 0; i < consts.size(); ++i)
      if (consts[i].k == Cst::CK::Str && consts[i].s == s)
        return i;
    consts.push_back(Cst{Cst::CK::Str, 0, false, s});
    return uint32_t(consts.size() - 1);
  }
  [[nodiscard]] uint32_t cbool(bool b) {
    for (uint32_t i = 0; i < consts.size(); ++i)
      if (consts[i].k == Cst::CK::Bool && consts[i].b == b)
        return i;
    consts.push_back(Cst{Cst::CK::Bool, 0, b, {}});
    return uint32_t(consts.size() - 1);
  }
  [[nodiscard]] uint32_t cnil() {
    for (uint32_t i = 0; i < consts.size(); ++i)
      if (consts[i].k == Cst::CK::Nil)
        return i;
    consts.push_back(Cst{Cst::CK::Nil, 0, false, {}});
    return uint32_t(consts.size() - 1);
  }
  // the positional successor slots of a block ( Br : 1 , Cbr : 2 ,
  // duplicates NEVER arise -- codegen canonicalizes cbr t==f to br )
  [[nodiscard]] std::vector<uint32_t> succ_of(uint32_t b) const {
    const Ins &t = code[blocks[b].end - 1];
    std::vector<uint32_t> s;
    if (t.k == K::Br)
      s.push_back(t.a);
    else if (t.k == K::Cbr) {
      s.push_back(t.b);
      s.push_back(t.c);
    }
    return s;
  }
};

} // namespace mjz::lox_ns
