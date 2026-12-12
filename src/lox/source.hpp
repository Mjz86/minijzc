#pragma once
// === source.hpp ========================================
// the source text + THE DIAGNOSTIC RENDERER -- the author 's 0a89215
// ask ( " good error massages " ) lives here : every phase ( scan ,
// parse , resolve , codegen , runtime ) reports a Diag , and ONE
// renderer prints them all the same way :
//
//   <name>:<line>:<col>: error: <what>
//     <the offending source line>
//     <spaces>^~~~   ( one ^ per bad byte , at least one )
//
// line / col are 1-based ; the caret spans the token 's bytes so the
// message points AT the thing that is wrong , not merely near it .

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mjz::lox_ns {

inline constexpr uint32_t no_pos_v = uint32_t(-1);

struct Source {
  std::string name{"<script>"};
  std::string text{};

  // the 1-based ( line , col ) of a byte offset -- byte cols , the
  // caret renders under the exact bytes . tabs count as one byte .
  [[nodiscard]] std::pair<uint32_t, uint32_t>
  line_col(uint32_t pos) const noexcept {
    uint32_t line = 1, col = 1;
    const uint32_t n = uint32_t(text.size());
    for (uint32_t i = 0; i < pos && i < n; ++i) {
      if (text[i] == '\n') {
        ++line;
        col = 1;
      } else
        ++col;
    }
    return {line, col};
  }
  // the full text of the line containing pos , without the newline
  [[nodiscard]] std::string_view line_of(uint32_t pos) const noexcept {
    const uint32_t n = uint32_t(text.size());
    uint32_t beg = pos < n ? pos : n;
    while (beg > 0 && text[beg - 1] != '\n')
      --beg;
    uint32_t end = pos < n ? pos : n;
    while (end < n && text[end] != '\n')
      ++end;
    return std::string_view(text).substr(beg, end - beg);
  }
};

struct Diag {
  uint32_t pos{};  // byte offset of the bad token / char
  uint32_t len{1}; // its byte length ( >= 1 so the caret always shows )
  std::string what{}; // full sentence , e.g. "expected ';' after expression"
};

// the one renderer every phase feeds . carets beyond the line 's end (
// an EOF token ) clamp to the line 's length + 1 .
[[nodiscard]] inline std::string render_diag(const Source &src,
                                            const Diag &d) {
  std::string out;
  const auto [line, col] = src.line_col(d.pos);
  out += src.name;
  out += ':' + std::to_string(line);
  out += ':' + std::to_string(col);
  out += ": error: ";
  out += d.what;
  out += '\n';
  const std::string_view ln = src.line_of(d.pos);
  out += "    ";
  out += ln;
  out += '\n';
  out += "    ";
  // the caret starts at the token 's column ; EOF ( pos past the line )
  // clamps so the caret still shows on the line 's last cell
  uint32_t caret_at = col - 1;
  if (caret_at > ln.size())
    caret_at = uint32_t(ln.size());
  uint32_t span = d.len;
  if (caret_at + span > ln.size() + 1)
    span = ln.size() + 1 - caret_at;
  if (span == 0)
    span = 1;
  out.append(caret_at, ' ');
  out.append(span, '^');
  out += '\n';
  return out;
}

// the phase results all answer the same pair : the payload or the list
// of diagnostics ( multi-error -- the scanner and the parser keep going
// after a bad token / statement , so one run reports everything it saw )
struct Diags {
  std::vector<Diag> list{};

  void add(uint32_t pos, uint32_t len, std::string what) {
    list.push_back(Diag{pos, len, std::move(what)});
  }
  [[nodiscard]] bool ok() const noexcept { return list.empty(); }
  // render every diagnostic , in source order
  [[nodiscard]] std::string render(const Source &src) const {
    std::string out;
    for (const Diag &d : list)
      out += render_diag(src, d);
    return out;
  }
};

} // namespace mjz::lox_ns
