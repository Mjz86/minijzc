// === main.cpp -- the lox CLI ========================================
// usage :
//   lox [file.lox] [flags]      run a script ( no file : the REPL )
//     --dump-ir                 print every fn 's SSA form
//     --dump-final              print every fn 's final ( destructed ) form
//     --corpus[=dir]            run the tests/ corpus ( default dir )
// the exit codes are the book 's : 0 clean , 65 compile errors ,
// 70 a runtime error .

#include "../lox.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

int main(int argc, char **argv) {
  using namespace mjz::lox_ns;
  Flags fl{};
  std::string file{};
  std::string corpus{};
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--dump-ir")
      fl.dump_ir = true;
    else if (a == "--dump-final")
      fl.dump_final = true;
    else if (a == "--corpus" || a.rfind("--corpus=", 0) == 0)
      corpus = a == "--corpus" ? "tests" : a.substr(9);
    else if (!a.empty() && a[0] == '-' && a != "-") {
      std::fprintf(stderr, "lox : unknown flag '%s'\n", a.c_str());
      return 64;
    } else
      file = a;
  }
  if (!corpus.empty())
    return run_corpus(corpus) ? 1 : 0;

  Vm vm{};
  vm.seed_clock();
  if (file.empty())
    return repl_loop();
  Source src{file};
  {
    std::ifstream f{file};
    if (!f) {
      std::fprintf(stderr, "lox : cannot open '%s'\n", file.c_str());
      return 66;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    src.text = ss.str();
  }
  return run_source(src, vm, fl);
}
