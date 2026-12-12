#pragma once
// === printer.hpp ========================================
// the IR printer -- the --dump-ir / --dump-final face : blocks with
// their positional successors , the phis with their N-ary entries (
// one line per ( block , var ) with the incoming slots per pred ) ,
// then the instructions ( vNN slots , the consts by content ) . the
// dump is the compiler 's own checkable artifact -- the SSA form one
// pass before destruct .

#include "ir.hpp"
#include "value.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace mjz::lox_ns {

[[nodiscard]] inline std::string const_str(const Fn &fn, uint32_t c) {
  const Cst &k = fn.consts[c];
  switch (k.k) {
  case Cst::CK::Num: return num_str(k.num);
  case Cst::CK::Bool: return k.b ? "true" : "false";
  case Cst::CK::Nil: return "nil";
  case Cst::CK::Str: return "\"" + k.s + "\"";
  }
  return "?";
}

inline void print_fn(const Fn &fn, std::FILE *out = stdout) {
  std::fprintf(out, "fn %s ( %u params , %u slots , %zu blocks , %zu "
                    "instrs , %zu captures%s )\n",
               fn.name.c_str(), fn.nparams, fn.nslots, fn.blocks.size(),
               fn.code.size(), fn.captures.size(),
               fn.uses_super ? " + super" : "");
  // the phi records grouped by block
  for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
    std::fprintf(out, "b%u:\n", b);
    for (const auto &p : fn.phis) {
      if (p.block != b)
        continue;
      std::fprintf(out, "    v%u = phi var%u [", p.dst, p.var);
      for (uint32_t j = 0; j < p.in.size(); ++j) {
        std::fprintf(out, "%s ", j ? "," : "");
        if (p.in[j] == none_v)
          std::fprintf(out, "?");
        else
          std::fprintf(out, "v%u", p.in[j]);
      }
      std::fprintf(out, " ]\n");
    }
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
      const Ins &in = fn.code[i];
      std::fprintf(out, "    %4u ", i);
      switch (in.k) {
      case K::Const:
        std::fprintf(out, "v%u = const %s", in.dst,
                     const_str(fn, in.c).c_str());
        break;
      case K::Move: std::fprintf(out, "v%u = v%u", in.dst, in.a); break;
      case K::Not: std::fprintf(out, "v%u = !v%u", in.dst, in.a); break;
      case K::Neg: std::fprintf(out, "v%u = -v%u", in.dst, in.a); break;
      case K::Add: std::fprintf(out, "v%u = v%u + v%u", in.dst, in.a, in.b); break;
      case K::Sub: std::fprintf(out, "v%u = v%u - v%u", in.dst, in.a, in.b); break;
      case K::Mul: std::fprintf(out, "v%u = v%u * v%u", in.dst, in.a, in.b); break;
      case K::Div: std::fprintf(out, "v%u = v%u / v%u", in.dst, in.a, in.b); break;
      case K::Eq: std::fprintf(out, "v%u = v%u == v%u", in.dst, in.a, in.b); break;
      case K::Ne: std::fprintf(out, "v%u = v%u != v%u", in.dst, in.a, in.b); break;
      case K::Lt: std::fprintf(out, "v%u = v%u < v%u", in.dst, in.a, in.b); break;
      case K::Le: std::fprintf(out, "v%u = v%u <= v%u", in.dst, in.a, in.b); break;
      case K::Gt: std::fprintf(out, "v%u = v%u > v%u", in.dst, in.a, in.b); break;
      case K::Ge: std::fprintf(out, "v%u = v%u >= v%u", in.dst, in.a, in.b); break;
      case K::GetGlb:
        std::fprintf(out, "v%u = glb '%s'", in.dst, fn.consts[in.c].s.c_str());
        break;
      case K::SetGlb:
        std::fprintf(out, "glb '%s' = v%u", fn.consts[in.c].s.c_str(), in.a);
        break;
      case K::MakeCell:
        std::fprintf(out, "v%u = cell(v%u)", in.dst, in.a);
        break;
      case K::GetCell:
        std::fprintf(out, "v%u = *v%u", in.dst, in.a);
        break;
      case K::SetCell:
        std::fprintf(out, "*v%u = v%u", in.a, in.b);
        break;
      case K::GetUv:
        std::fprintf(out, "v%u = uv%u", in.dst, in.c);
        break;
      case K::SetUv:
        std::fprintf(out, "uv%u = v%u", in.c, in.a);
        break;
      case K::MakeCls:
        std::fprintf(out, "v%u = fn<%u>", in.dst, in.c);
        break;
      case K::Call: {
        std::fprintf(out, "v%u = call v%u (", in.dst, in.a);
        const std::vector<uint32_t> &args = fn.pool[in.c];
        for (uint32_t j = 0; j < in.b; ++j)
          std::fprintf(out, "%s v%u", j ? "," : "", args[j]);
        std::fprintf(out, " )");
        break;
      }
      case K::CallM: {
        std::fprintf(out, "v%u = v%u . '%s' (", in.dst, in.a,
                     fn.consts[in.c].s.c_str());
        const std::vector<uint32_t> &args = fn.pool[in.d];
        for (uint32_t j = 0; j < in.b; ++j)
          std::fprintf(out, "%s v%u", j ? "," : "", args[j]);
        std::fprintf(out, " )");
        break;
      }
      case K::GetProp:
        std::fprintf(out, "v%u = v%u . '%s'", in.dst, in.a,
                     fn.consts[in.c].s.c_str());
        break;
      case K::SetProp:
        std::fprintf(out, "v%u . '%s' = v%u", in.a,
                     fn.consts[in.c].s.c_str(), in.b);
        break;
      case K::SuperGet:
        std::fprintf(out, "v%u = super . '%s' ( bound to this )", in.dst,
                     fn.consts[in.c].s.c_str());
        break;
      case K::MakeClass: {
        std::fprintf(out, "v%u = class '%s'", in.dst,
                     fn.consts[in.c].s.c_str());
        if (in.a != none_v)
          std::fprintf(out, " < v%u", in.a);
        std::fprintf(out, " {");
        const std::vector<uint32_t> &ents = fn.pool[in.d];
        for (uint32_t j = 0; j < in.b; ++j)
          std::fprintf(out, "%s '%s' fn<%u>", j ? "," : "",
                       fn.consts[ents[2 * j]].s.c_str(), ents[2 * j + 1]);
        std::fprintf(out, " }");
        break;
      }
      case K::Print: std::fprintf(out, "print v%u", in.a); break;
      case K::Br: std::fprintf(out, "br b%u", in.a); break;
      case K::Cbr:
        std::fprintf(out, "cbr v%u -> b%u : b%u", in.a, in.b, in.c);
        break;
      case K::Ret:
        if (in.a != none_v)
          std::fprintf(out, "ret v%u", in.a);
        else
          std::fprintf(out, "ret nil");
        break;
      case K::Phi: std::fprintf(out, "v%u = phi", in.dst); break;
      }
      std::fprintf(out, "\n");
    }
  }
}


} // namespace mjz::lox_ns
