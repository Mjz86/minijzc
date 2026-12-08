// main.cpp — single-TU entry point.
//
// The compiler is a header-only constexpr library under src/minijz/:
// every header is self-contained (includes exactly what it uses — no
// include-order dependence), so this TU includes the umbrella and gets
// the whole pipeline; the multi-cpp build (CMake -DMINIJZ_MULTI_CPP=ON)
// instead compiles src/tu/*.cpp and links them (tu/main.cpp is a thin
// shell over the very same minijz_app_main).
//
// The entry takes the TYPE-SAFE mjz::cmdline_ns::main_args_t (the String
// lib's (argc, argv) replacement, fix branch): MJZ_MAIN below generates
// the real main() that builds it from the shell's argv.
#include "src/minijz.hpp"
#include "src/minijz/apps/app_main.hpp"

static int minijz_cli_main(mjz::cmdline_ns::main_args_t args) {
  Cli C{};
  if (!parse_cli(args, C))
    return 2;
  if (C.help) {
    usage();
    return 0;
  }
  return minijz_app_main(C);
}
MJZ_MAIN(minijz_cli_main)
