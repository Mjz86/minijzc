#pragma once
// === program.hpp ========================================
// the pipeline driver -- source to executed program in one call :
//
//   scan -> parse -> resolve -> emit ( pre-SSA )
//   -> ssa_construct   ( the String kernels : idom , DF , the
//      condensed phi placement , the Cytron rename -- ssa.hpp )
//   -> destruct_ssa    ( the kernel 's parallel-copy resolution ,
//      the critical-edge splits -- destruct.hpp )
//   -> the frame machine ( vm.hpp )
//
// the compile diagnostics render ALL at once ( multi-error scan /
// parse / resolve ) ; a runtime error renders through the same caret
// face ( the failing instruction 's source position ) . the exit
// codes are the book 's : 65 compile errors , 70 runtime errors .
//
// the REPL reuses one Vm ( the globals persist line to line -- the
// top-level declarations are globals by the resolver 's design ) and
// ECHOES a lone expression statement 's value ( the REPL nicety ,
// documented here so it is no surprise ) . the corpus runner
// executes tests/*.lox with the print stream captured and compared
// against the .out files .

#include "codegen.hpp"
#include "parser.hpp"
#include "destruct.hpp"
#include "printer.hpp"
#include "resolve.hpp"
#include "scanner.hpp"
#include "ssa.hpp"
#include "value.hpp"
#include "vm.hpp"

#include <algorithm>
#include <deque>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace mjz::lox_ns {

struct Flags {
  bool dump_ast{false};
  bool dump_ir{false};   // the SSA form ( pre-destruct )
  bool dump_final{false};
};

struct CompileOut {
  bool ok{};
  Module mod{};
  Diags diags{};
};

[[nodiscard]] inline CompileOut compile(const Source &src) {
  CompileOut out{};
  Diags &D = out.diags;
  const ScanResult sr = scan(src.text);
  const ParseResult pr = parse(sr, src.text);
  if (!pr.diags.ok()) { // parse errors rule the run
    out.diags.list.insert(out.diags.list.end(),
                          pr.diags.list.begin(),
                          pr.diags.list.end());
    return out;
  }
  if (!sr.diags.ok()) {
    out.diags.list.insert(out.diags.list.end(), sr.diags.list.begin(),
                          sr.diags.list.end());
  }
  const ResolveInfo ri = resolve(pr.ast, pr.ast.names, D);
  if (!D.ok()) {
    out.ok = false;
    out.mod = emit_module(pr.ast, ri, pr.ast.names, D); // ( still
    return out;                                          // consistent )
  }
  out.mod = emit_module(pr.ast, ri, pr.ast.names, D);
  out.ok = true;
  return out;
}

// the SSA + destruct stages ( --dump-ir stops between them )
// the module-level CAPTURE REWIRING : every closure 's capture spec
// names a VREG of its lexically enclosing fn -- after SSA the vreg
// id is stale , the cell 's SLOT is the truth ( the MakeCell 's def
// site , recorded in cell_slots ) . one pass over every MakeCls /
// MakeClass site re-points every referenced fn 's captures .
inline void rewire_captures(Module &mod) {
  for (Fn &f : mod.fns) {
    for (const Ins &in : f.code) {
      if (in.k == K::MakeCls) {
        for (Capture &cp : mod.fns[in.c].captures)
          if (cp.is_local)
            cp.idx = f.cell_slots[cp.idx];
      } else if (in.k == K::MakeClass) {
        const std::vector<uint32_t> &ents = f.pool[in.d];
        for (uint32_t j = 0; j < in.b; ++j) {
          Fn &g = mod.fns[ents[2 * j + 1]];
          for (Capture &cp : g.captures)
            if (cp.is_local)
              cp.idx = f.cell_slots[cp.idx];
        }
      }
    }
  }
}

inline void build_ssa(Module &mod, const Flags &fl) {
  for (Fn &f : mod.fns) {
    if (f.blocks.empty())
      continue;
    ssa_construct(f);
    if (fl.dump_ir) {
      std::printf("== fn '%s' : the SSA form\n", f.name.c_str());
      print_fn(f, stdout);
    }
  }
  rewire_captures(mod);
  for (Fn &f : mod.fns) {
    if (f.blocks.empty())
      continue;
    destruct_ssa(f);
    if (fl.dump_final) {
      std::printf("== fn '%s' : the final ( destructed ) form\n",
                  f.name.c_str());
      print_fn(f, stdout);
    }
  }
}

// compile + run one source against a ( possibly persistent ) Vm .
// returns the process exit code ( 0 ok / 65 compile / 70 runtime ) .
inline int run_source(const Source &src, Vm &vm, const Flags &fl) {
  const CompileOut co = compile(src);
  if (!co.ok || !co.diags.ok()) {
    std::fputs(co.diags.render(src).c_str(), stderr);
    std::fprintf(stderr, "%s : %zu errors\n", src.name.c_str(),
                 co.diags.list.size());
    return 65;
  }
  Module mod = co.mod;
  build_ssa(mod, fl);
  ClosureObj entry{&mod.fns[0], &mod.fns}; // the script 's closure
  // value -- the frames ' retains balance it back to one )
  const bool ok = vm.run(&entry);
  if (!ok) {
    const RtErr &e = *vm.err;
    std::fputs(render_diag(src, Diag{e.pos, 1, e.what}).c_str(), stderr);
    std::fprintf(stderr, "runtime error ( exit code 70 )\n");
    return 70;
  }
  return 0;
}

// the REPL : one Vm ( the globals persist ) , the per-line MODULES
// kept alive in a deque ( every closure 's Fn table lives in its
// module -- a later line 's call into an earlier line 's closure
// stays valid ) , and a lone expression statement echoed ( the
// Print-statement wrap ) .
[[nodiscard]] inline ParseResult echo_wrap(const ParseResult &in,
                                          bool &echoed) {
  ParseResult R = in;
  echoed = false;
  const std::vector<uint32_t> &kids = R.ast.lists[R.ast.ss[R.ast.root].a];
  if (kids.size() != 1)
    return R;
  const Stmt &st = R.ast.ss[kids[0]];
  if (st.k != Sk::Expr || !st.e)
    return R;
  Stmt p{};
  p.k = Sk::Print;
  p.e = st.e;
  p.pos = st.pos;
  R.ast.ss.push_back(p);
  R.ast.lists[R.ast.ss[R.ast.root].a] = {uint32_t(R.ast.ss.size() - 1)};
  echoed = true;
  return R;
}

inline int repl_loop() {
  Vm vm{};
  vm.seed_clock();
  std::printf("lox ( the SSA compiler ) -- ctrl-D to exit\n");
  std::deque<Module> mods{};
  std::string line;
  std::size_t n = 0;
  while (true) {
    std::printf("%zu> ", n);
    std::fflush(stdout);
    if (!std::getline(std::cin, line))
      break;
    ++n;
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' ||
                              line.back() == '\r'))
      line.pop_back();
    if (line.empty())
      continue;
    if (line.back() != ';' && line.back() != '}' && line.back() != '{')
      line += ';'; // the interactive nicety
    Source src{"<repl>", line};
    const ScanResult sr = scan(src.text);
    ParseResult pr = parse(sr, src.text);
    if (!pr.diags.ok()) {
      std::fputs(pr.diags.render(src).c_str(), stderr);
      continue;
    }
    bool echoed = false;
    pr = echo_wrap(pr, echoed);
    Diags D;
    const ResolveInfo ri = resolve(pr.ast, pr.ast.names, D);
    if (!D.ok()) {
      std::fputs(D.render(src).c_str(), stderr);
      continue;
    }
    mods.emplace_back(emit_module(pr.ast, ri, pr.ast.names, D));
    build_ssa(mods.back(), Flags{});
    ClosureObj entry{&mods.back().fns[0], &mods.back().fns};
    if (!vm.run(&entry)) {
      const RtErr &e = *vm.err;
      std::fputs(render_diag(src, Diag{e.pos, 1, e.what}).c_str(), stderr);
    }
  }
  return 0;
}

// the REPL 's line : a lone expression statement is echoed -- wrap it
// as a Print statement at the AST level before compiling

// one REPL line against the persistent Vm . the expression echo
// reuses run_source with a patched AST -- so this is compile + a
// small transform of the same pipeline .

// the corpus runner : every tests/*.lox against its .out ( stdout )
// -- returns the failing count ( 0 = clean )
inline int run_corpus(const std::string &dir) {
  std::vector<std::string> names;
  for (const auto &ent : std::filesystem::directory_iterator(dir))
    if (ent.path().extension() == ".lox")
      names.push_back(ent.path().stem().string());
  std::sort(names.begin(), names.end());
  int failed = 0;
  for (const std::string &n : names) {
    Source src{n + ".lox"};
    {
      std::ifstream f{dir + "/" + n + ".lox"};
      std::stringstream ss;
      ss << f.rdbuf();
      src.text = ss.str();
    }
    std::string want;
    {
      std::ifstream f{dir + "/" + n + ".out"};
      std::stringstream ss;
      ss << f.rdbuf();
      want = ss.str();
    }
    // the run : the print stream captured into a tmpfile
    std::string got;
    {
      Vm vm{};
      vm.seed_clock();
      std::FILE *cap = std::tmpfile();
      vm.out = cap;
      const int code = run_source(src, vm, Flags{});
      std::rewind(cap);
      char buf[4096];
      size_t r = 0;
      while ((r = std::fread(buf, 1, sizeof buf, cap)) > 0)
        got.append(buf, r);
      std::fclose(cap);
      if (code != 0) // a corpus file must run clean
        got += "<< exit code " + std::to_string(code) + " >>";
    }
    if (got != want) {
      ++failed;
      std::printf("corpus %s : FAIL\n  want : %s\n  got  : %s\n",
                  n.c_str(), want.c_str(), got.c_str());
    } else
      std::printf("corpus %s : ok\n", n.c_str());
  }
  std::printf("corpus : %zu files , %d failing\n", names.size(), failed);
  return failed;
}

} // namespace mjz::lox_ns
