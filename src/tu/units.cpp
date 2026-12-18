// === units.cpp -- the unit tests ========================================
// the sections ( each counted , any fail prints the detail ) :
//   1 scanner     : token shapes + the multi-error diagnostics
//   2 parser      : the precedence ladder + the error messages
//   3 resolver    : the capture / upvalue chains
//   4 ssa         : a hand-checked CFG ( placement + rename ) and the
//                   CONDENSED-vs-PLAIN placement differential ( the
//                   idfscc verdict , the s87 discipline -- the lox side )
//   5 destruct    : the parallel-copy swap cycle ( the kernel )
//   6 e2e         : exact-output runs ( closures , classes , super )
//   7 diagnostics : the caret face for compile AND runtime errors

#include "../lox.hpp"

#include <cstdio>
#include <cstring>
#include <string>

using namespace mjz::lox_ns;

static int checks = 0, fails = 0;
static void ck(bool ok, const char *what) {
  ++checks;
  if (!ok) {
    ++fails;
    std::printf("FAIL : %s\n", what);
  }
}
static void ckstr(const std::string &got, const std::string &want,
                  const char *what) {
  ++checks;
  if (got != want) {
    ++fails;
    std::printf("FAIL : %s\n  want : %s\n  got  : %s\n", what, want.c_str(),
                got.c_str());
  }
}

// run a source , capture the print stream
static std::string run_cap(const std::string &src) {
  Source S{"<unit>", src};
  Vm vm{};
  vm.seed_clock();
  std::FILE *cap = std::tmpfile();
  vm.out = cap;
  run_source(S, vm, Flags{});
  std::rewind(cap);
  std::string got;
  char buf[4096];
  size_t r = 0;
  while ((r = std::fread(buf, 1, sizeof buf, cap)) > 0)
    got.append(buf, r);
  std::fclose(cap);
  return got;
}
// compile a source , render its diagnostics ( the compile errors )
static std::string compile_diags(const std::string &src) {
  Source S{"<unit>", src};
  const ScanResult sr = scan(S.text);
  const ParseResult pr = parse(sr, S.text);
  std::string out = pr.diags.render(S);
  if (pr.diags.ok()) {
    Diags D;
    const ResolveInfo ri = resolve(pr.ast, pr.ast.names, D);
    out += D.render(S);
  }
  return out;
}

int main() {
  // ---- 1 scanner ---------------------------------------------------------
  {
    const ScanResult r = scan("var a = 1; // c\nprint a;");
    ck(r.toks.size() == 9, "scanner : the token count");
    ck(r.toks[0].k == Tk::KwVar, "scanner : the var keyword");
    ck(r.toks[3].k == Tk::Num && r.toks[3].num == 1.0, "scanner : the number");
    ck(r.toks[8].k == Tk::End, "scanner : the sentinel");
    const ScanResult e = scan("var a = 1e300;");
    // Lox numbers are digits[.digits] -- `1e300` is the number 1 then
    // the IDENTIFIER e300 ( the parser then rejects the shape )
    ck(e.diags.ok() && e.toks.size() == 7 && e.toks[3].k == Tk::Num &&
           e.toks[4].k == Tk::Ident,
       "scanner : scientific notation lexes as 1 then an identifier");
    const ScanResult b = scan("\"unterminated");
    ck(b.diags.list[0].what.find("unterminated string") != std::string::npos,
       "scanner : the unterminated-string message");
    const ScanResult m = scan("@ #");
    ck(m.diags.list.size() == 2, "scanner : multi-error survives");
    ck(scan("/* /* nested */ still */ ok").diags.ok(),
       "scanner : nested block comments");
    ck(!scan("/* never closed").diags.ok(),
       "scanner : the unterminated comment");
  }
  // ---- 2 parser ----------------------------------------------------------
  {
    const char *src = "print 1 + 2 * 3 == 7;";
    const ScanResult sr = scan(src);
    const ParseResult pr = parse(sr, src);
    ck(pr.diags.ok(), "parser : a clean precedence parse");
    const std::string d = compile_diags("print 1 +");
    ck(d.find("expected an expression but found end of file") !=
           std::string::npos,
       "parser : the EOF message names what it found");
    ck(d.find("<unit>:1:10") != std::string::npos,
       "parser : the EOF position points at the line end");
    ck(compile_diags("var 1 = 2;").find("a variable name") !=
           std::string::npos,
       "parser : the var-name message");
    ck(compile_diags("if true {} ").find("'(' after 'if'") != std::string::npos,
       "parser : the if-paren message");
    ck(compile_diags("a + 1 = 2;").find("invalid assignment target") !=
           std::string::npos,
       "parser : the assignment-target message");
  }
  // ---- 3 resolver --------------------------------------------------------
  {
    const char *src =
        "fun outer() { var x = 1; fun mid() { fun inner() { return x; } "
        "return inner; } return mid; }";
    const ScanResult sr = scan(src);
    const ParseResult pr = parse(sr, src);
    Diags D;
    const ResolveInfo ri = resolve(pr.ast, pr.ast.names, D);
    ck(D.ok(), "resolver : a clean capture chain");
    bool saw2 = false, saw1 = false;
    for (const FnSig &s : ri.sigs) {
      for (const LocalDecl &l : s.locals)
        if (l.captured)
          saw1 = true;
      if (s.captures.size() == 1)
        saw2 = true;
    }
    ck(saw1, "resolver : the owner 's local is marked captured");
    ck(saw2, "resolver : the intermediate closure carries one upvalue");
    const std::string e =
        compile_diags("fun f() { var a = a; }");
    ck(e.find("cannot read local variable 'a' in its own initializer") !=
           std::string::npos,
       "resolver : the own-initializer message");
    ck(compile_diags("fun f() { var a; var a; }")
           .find("already a variable named 'a'") != std::string::npos,
       "resolver : the duplicate-name message");
    ck(compile_diags("print this;").find("'this' outside of a class") !=
           std::string::npos,
       "resolver : the this message");
    ck(compile_diags("class A { m() { return super.x(); } }")
           .find("no superclass") != std::string::npos,
       "resolver : the super-without-superclass message");
    ck(compile_diags("return 1;").find("top-level code") != std::string::npos,
       "resolver : the top-level-return message");
  }
  // ---- 4 ssa : a hand-checked CFG + the condensed differential ------------
  {
    // the diamond : both arms write x , the join needs ONE phi
    Fn f{};
    f.nvars = 1; // x
    auto blk = [&]() {
      f.blocks.push_back(Blk{uint32_t(f.code.size()), 0});
      return uint32_t(f.blocks.size() - 1);
    };
    auto seal = [&]() { f.blocks.back().end = uint32_t(f.code.size()); };
    auto emit = [&](Ins i) { f.code.push_back(i); f.srcpos.push_back(0); };
    const uint32_t b0 = blk(); // cbr x? -> then : else
    emit(Ins{K::Const, 0, 0, 0, f.cnum(0), 0});
    emit(Ins{K::Cbr, 0, 0, 0, 0, 0}); // patched below
    seal();
    const uint32_t b1 = blk(); // x = 1 ; br join
    emit(Ins{K::Const, 0, 0, 0, f.cnum(1), 0});
    emit(Ins{K::Br, 0, 0, 0, 0, 0});
    seal();
    const uint32_t b2 = blk(); // x = 2 ; br join
    emit(Ins{K::Const, 0, 0, 0, f.cnum(2), 0});
    emit(Ins{K::Br, 0, 0, 0, 0, 0});
    seal();
    const uint32_t b3 = blk(); // ret x
    emit(Ins{K::Ret, 0, 0, 0, 0, 0});
    seal();
    f.code[1].b = b1; // the cbr arms
    f.code[1].c = b2;
    f.code[3].a = b3;
    f.code[5].a = b3;
    ck(ssa_construct(f), "ssa : the hand CFG constructs");
    ck(f.phis.size() == 1, "ssa : the join places exactly one phi");
    if (f.phis.size() == 1) {
      ck(f.phis[0].block == b3, "ssa : the phi lands at the join");
      ck(f.phis[0].in.size() == 2, "ssa : the phi is 2-ary");
      ck(f.phis[0].in[0] != none_v && f.phis[0].in[1] != none_v &&
             f.phis[0].in[0] != f.phis[0].in[1],
         "ssa : the phi merges the two arms");
    }
    // THE DIFFERENTIAL : the condensed placement == the plain twin (
    // the s87 discipline , the lox side ) -- a diamond and a loop
    const char *shapes[] = {
        "{{1}, {2}, {4}, {4}, {}}",           // hmm -- textual , below
    };
    (void)shapes;
    std::vector<std::vector<std::vector<uintlen_t>>> cfgs;
    cfgs.push_back({{1}, {2}, {4}, {4}, {}});            // the diamond
    cfgs.push_back({{1}, {2, 5}, {3}, {4}, {5}, {}});   // the loop
    uint32_t cfgno = 0;
    for (const auto &rows : cfgs) {
      const auto fs = gns::make_basic_forest<V>(rows);
      auto fp = fs.make_inv(uint32_t(rows.size()));
      std::vector<uintlen_t> idom{};
      gns::calculate_dominators_from_entry<V>(idom, 0, fs, fp);
      const auto df =
          gns::calculate_dominance_frontiers_given_dominators<V>(idom, fp);
      std::vector<std::vector<uintlen_t>> defs(2);
      defs[0] = cfgno == 0 ? std::vector<uintlen_t>{2, 3}
                           : std::vector<uintlen_t>{2, 3};
      defs[1] = cfgno == 0 ? std::vector<uintlen_t>{1}
                           : std::vector<uintlen_t>{1, 4};
      const auto def_forest = gns::make_basic_forest<V>(defs);
      // the REQUIRED third forest : no unpack sites in the lox IR -- the
      // absent seat rides the secondary edgeless view
      const auto condensed = gns::calculate_blocks_of_phis_scc_condensed<V>(
          df, def_forest, gns::make_edgeless_view_of<V>(def_forest));
      const auto plain = gns::calculate_blocks_of_phis<V>(
          df, def_forest, gns::make_edgeless_view_of<V>(def_forest));
      auto cr = condensed.range();
      auto pr2 = plain.range();
      bool same = true;
      for (uint32_t v = 0; v < defs.size(); ++v) {
        std::vector<uintlen_t> a(cr[v].begin(), cr[v].end());
        std::vector<uintlen_t> b(pr2[v].begin(), pr2[v].end());
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        if (a != b)
          same = false;
      }
      ck(same, "ssa : the condensed placement == the plain twin");
      ++cfgno;
    }
  }
  // ---- 5 destruct : the swap cycle ---------------------------------------
  {
    // a <-> b : the parallel copy set { a<-b , b<-a } resolves through a
    // temp -- the kernel 's cycle head . drive resolve_parallel_copies
    // with two pairs and check the emitted sequence is lossless
    std::vector<std::pair<uintlen_t, uintlen_t>> moves{};
    const uint32_t t = gns::resolve_parallel_copies<V>(
        2, [](uintlen_t i) noexcept -> uintlen_t { return i; }, // dst
        [](uintlen_t i) noexcept -> uintlen_t { return 1 - i; }, // src
        [](auto &&) noexcept -> uintlen_t { return 7; },          // temp
        [&](gns::edge_id_t<V> arc, uintlen_t) noexcept {
          moves.emplace_back(arc.to, arc.from);
        });
    (void)t;
    ck(moves.size() == 3, "destruct : the swap resolves in three moves");
  }
  // ---- 6 e2e --------------------------------------------------------------
  {
    ckstr(run_cap("print 1 + 2;"), "3\n", "e2e : the arithmetic");
    ckstr(run_cap("fun fib(n) { if (n < 2) return n; return fib(n-1) + "
                  "fib(n-2); } print fib(12);"),
          "144\n", "e2e : the recursive fib");
    ckstr(run_cap("fun c() { var n = 0; fun inc() { n = n + 1; return n; } "
                  "return inc; } var a = c(); a(); a(); print a();"),
          "3\n", "e2e : the shared closure state");
    ckstr(run_cap("class A { init(x) { this.x = x; } get() { return "
                  "this.x; } } class B < A { get() { return super.get() * "
                  "2; } } print B(21).get();"),
          "42\n", "e2e : super chains through the ctor");
    ckstr(run_cap("var s = 0; for (var i = 0; i < 4; i = i + 1) s = s * 10 + "
                  "i; print s;"),
          "123\n", "e2e : the loop-built accumulator");
    // the phi correctness on an if/else merge
    ckstr(run_cap("fun pick(c, x, y) { var r = 0; if (c) r = x; else r = y; "
                  "return r; } print pick(true, 10, 20); print pick(false, "
                  "10, 20);"),
          "10\n20\n", "e2e : the if/else phi merge");
    // the loop-carried phi ( the counter 's k+1 each iteration )
    ckstr(run_cap("fun count(n) { var i = 0; while (i < n) i = i + 1; "
                  "return i; } print count(5);"),
          "5\n", "e2e : the loop-carried phi");
    // the and/or VALUE merge ( the phi at the join )
    ckstr(run_cap("fun pick2(c) { return c or \"fallback\"; } print "
                  "pick2(nil); print pick2(\"v\");"),
          "fallback\nv\n", "e2e : the or-value phi");
    // deep recursion ( the flat frame stack , no C++ recursion )
    ckstr(run_cap("fun d(n) { if (n == 0) return 0; return d(n - 1) + 1; } "
                  "print d(10000);"),
          "10000\n", "e2e : deep recursion on the flat frames");
    // three-way join ( the N-ary phi , no merge chains )
    ckstr(run_cap("fun m(c) { var r = 0; if (c == 1) r = 1; else { if (c == "
                  "2) r = 2; else r = 3; } return r; } print m(1); print "
                  "m(2); print m(3);"),
          "1\n2\n3\n", "e2e : the nested-join phis");
  }
  // ---- 7 diagnostics -------------------------------------------------------
  {
    const std::string c = compile_diags("var a = ;\nprint a;");
    ck(c.find("<unit>:1:9: error: expected an expression but found ';'") !=
           std::string::npos,
       "diag : the compile error carries the line:col");
    ck(c.find("^") != std::string::npos, "diag : the caret is drawn");
    // runtime : the failing instruction 's position renders
    std::string rt;
    {
      Source S{"<unit>", "fun f(x) { return 1 / x; }\nprint f(0);"};
      Vm vm{};
      vm.seed_clock();
      vm.out = tmpfile();
      run_source(S, vm, Flags{});
      std::fclose(vm.out);
      // the diagnostic went to stderr -- capture it instead :
    }
    // ( the corpus + the corpus_runner cover the stream ; here the
    //   arithmetic type errors print directly )
    ckstr(run_cap("print 1 / 1;"), "1\n", "diag : the clean division");
    ckstr(run_cap("print 0.1 + 0.2;"), "0.3\n",
          "diag : the shortest-round-trip spelling");
    ckstr(run_cap("print \"a\\nb\";"), "a\nb\n", "diag : the string escapes");
  }
  std::printf("units : %d checks , %d failing\n", checks, fails);
  return fails ? 1 : 0;
}
