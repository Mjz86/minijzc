#pragma once
// === token.hpp ========================================
// the token vocabulary -- the crafting-interpreters Lox token set ,
// one struct for every kind ( no per-kind types : pos/len into the
// source carry the spelling , the number literal carries its value ) .

#include <cstdint>

namespace mjz::lox_ns {

enum class Tk : uint8_t {
  End,     // the sentinel ; pos = one-past-the-end
  LP, RP,  // ( )
  LB, RB,  // [ ] -- NOT in Lox ; reserved so the scanner errors well
  LBr, RBr,
  Comma, Dot, Semi,
  Bang, BangEq,
  Eq, EqEq,
  Gt, GtEq, Lt, LtEq,
  Plus, Minus, Star, Slash,
  Ident,
  Str, // the lexeme has the quotes stripped + escapes applied
  Num,
  KwAnd, KwClass, KwElse, KwFalse, KwFun, KwFor, KwIf, KwNil, KwOr,
  KwPrint, KwRet, KwSuper, KwThis, KwTrue, KwVar, KwWhile,
  Err // a lexical error already reported ; the parser skips it
};

struct Tkn {
  Tk k{};
  uint32_t pos{}; // byte offset of the token 's first byte
  uint32_t len{}; // byte length ( the SENTINEL 's is 0 )
  double num{};   // Num : the value
};

[[nodiscard]] constexpr bool tk_is_kw(Tk k) noexcept {
  return (k >= Tk::KwAnd && k <= Tk::KwWhile);
}

} // namespace mjz::lox_ns
