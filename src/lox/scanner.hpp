#pragma once
// === scanner.hpp ========================================
// the lexer -- multi-error ( the author 's good-error ask ) : a bad
// char is reported AND skipped , an unterminated string is reported at
// the line 's end and scanning resumes there , so one pass reports
// every lexical fault a source carries . string literals unescape
// \n \t \\ \" \r ; every other escape is an error ( " unknown escape
// sequence '\q' " ) . numbers are Lox 's : digits + optional fraction
// ( a leading dot or a trailing dot is NOT a Lox number -- it errors
// as an unexpected '.' , pointing at the dot ) . comments // to the
// line 's end ; the / * block * / nest .

#include "source.hpp"
#include "token.hpp"

#include <charconv>
#include <string>
#include <string_view>
#include <vector>

namespace mjz::lox_ns {

struct ScanResult {
  std::vector<Tkn> toks{};
  std::vector<std::string> strs{}; // the unescaped text of each Str token
  Diags diags{};
};

[[nodiscard]] inline ScanResult scan(std::string_view src) {
  ScanResult R{};
  const uint32_t n = uint32_t(src.size());
  uint32_t i = 0;
  auto bad = [&](uint32_t pos, uint32_t len, std::string what) {
    R.diags.add(pos, len, std::move(what));
    R.toks.push_back(Tkn{Tk::Err, pos, len, 0.0});
  };
  while (i < n) {
    const char c = src[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      ++i;
      continue;
    }
    if (c == '/' && i + 1 < n && src[i + 1] == '/') { // line comment
      while (i < n && src[i] != '\n')
        ++i;
      continue;
    }
    if (c == '/' && i + 1 < n && src[i + 1] == '*') { // block comment
      const uint32_t open = i;
      uint32_t depth = 1;
      i += 2;
      while (i < n && depth) {
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') {
          ++depth;
          i += 2;
        } else if (src[i] == '*' && i + 1 < n && src[i + 1] == '/') {
          --depth;
          i += 2;
        } else
          ++i;
      }
      if (depth) // unterminated : report at the OPENING slash
        bad(open, 2, "unterminated block comment");
      continue;
    }
    const uint32_t p = i;
    if (c == '"') { // string literal
      ++i;
      std::string s;
      bool closed = false;
      while (i < n) {
        if (src[i] == '"') {
          ++i;
          closed = true;
          break;
        }
        if (src[i] == '\n')
          break; // strings are single-line ( the book 's rule )
        if (src[i] == '\\') {
          ++i;
          if (i >= n)
            break;
          const char e = src[i];
          if (e == 'n') {
            s += '\n';
            ++i;
          } else if (e == 't') {
            s += '\t';
            ++i;
          } else if (e == 'r') {
            s += '\r';
            ++i;
          } else if (e == '\\') {
            s += '\\';
            ++i;
          } else if (e == '"') {
            s += '"';
            ++i;
          } else {
            // point AT the bad escape char , name it exactly
            bad(i, 1, std::string("unknown escape sequence '") + (e ? e : '?') +
                             "'");
            ++i;
          }
          continue;
        }
        s += src[i];
        ++i;
      }
      if (!closed)
        bad(p, i - p > 1 ? i - p : 1, "unterminated string ( strings end "
                                      "before the line 's newline )");
      R.strs.push_back(std::move(s));
      R.toks.push_back(Tkn{Tk::Str, p, i - p, 0.0});
      continue;
    }
    if ((c >= '0' && c <= '9')) { // number
      while (i < n && src[i] >= '0' && src[i] <= '9')
        ++i;
      if (i < n && src[i] == '.' && i + 1 < n && src[i + 1] >= '0' &&
          src[i + 1] <= '9') {
        ++i; // the fraction rides only onto a digit
        while (i < n && src[i] >= '0' && src[i] <= '9')
          ++i;
      }
      double v = 0.0;
      std::from_chars(const_cast<char *>(src.data() + p),
                      const_cast<char *>(src.data() + i), v);
      R.toks.push_back(Tkn{Tk::Num, p, i - p, v});
      continue;
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
      while (i < n && ((src[i] >= 'a' && src[i] <= 'z') ||
                       (src[i] >= 'A' && src[i] <= 'Z') ||
                       (src[i] >= '0' && src[i] <= '9') || src[i] == '_'))
        ++i;
      const std::string_view w = src.substr(p, i - p);
      Tk k = Tk::Ident;
      auto is = [&](std::string_view kw) { return w == kw; };
      if (is("and")) k = Tk::KwAnd;
      else if (is("class")) k = Tk::KwClass;
      else if (is("else")) k = Tk::KwElse;
      else if (is("false")) k = Tk::KwFalse;
      else if (is("fun")) k = Tk::KwFun;
      else if (is("for")) k = Tk::KwFor;
      else if (is("if")) k = Tk::KwIf;
      else if (is("nil")) k = Tk::KwNil;
      else if (is("or")) k = Tk::KwOr;
      else if (is("print")) k = Tk::KwPrint;
      else if (is("return")) k = Tk::KwRet;
      else if (is("super")) k = Tk::KwSuper;
      else if (is("this")) k = Tk::KwThis;
      else if (is("true")) k = Tk::KwTrue;
      else if (is("var")) k = Tk::KwVar;
      else if (is("while")) k = Tk::KwWhile;
      R.toks.push_back(Tkn{k, p, i - p, 0.0});
      continue;
    }
    // the single / double char operators
    ++i;
    Tk k{};
    switch (c) {
    case '(': k = Tk::LP; break;
    case ')': k = Tk::RP; break;
    case '{': k = Tk::LBr; break;
    case '}': k = Tk::RBr; break;
    case ',': k = Tk::Comma; break;
    case '.': k = Tk::Dot; break;
    case ';': k = Tk::Semi; break;
    case '+': k = Tk::Plus; break;
    case '-': k = Tk::Minus; break;
    case '*': k = Tk::Star; break;
    case '/': k = Tk::Slash; break;
    case '!': {
      if (i < n && src[i] == '=') { ++i; k = Tk::BangEq; } else k = Tk::Bang;
      break;
    }
    case '=': {
      if (i < n && src[i] == '=') { ++i; k = Tk::EqEq; } else k = Tk::Eq;
      break;
    }
    case '>': {
      if (i < n && src[i] == '=') { ++i; k = Tk::GtEq; } else k = Tk::Gt;
      break;
    }
    case '<': {
      if (i < n && src[i] == '=') { ++i; k = Tk::LtEq; } else k = Tk::Lt;
      break;
    }
    default: {
      std::string what = "unexpected character '";
      what += c;
      what += "'";
      bad(p, 1, std::move(what));
      continue;
    }
    }
    R.toks.push_back(Tkn{k, p, i - p, 0.0});
  }
  R.toks.push_back(Tkn{Tk::End, n, 0, 0.0});
  return R;
}

} // namespace mjz::lox_ns
