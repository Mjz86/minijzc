// tu/main.cpp (multi-cpp mode) — the THIN entry: option parsing only
// (cli_parse.hpp is light), then dispatch into minijz_app_main(), which
// lives in tu/cli_app.cpp. This TU also defines the process-wide CHECK
// counters (config.hpp declares them extern under MJZ_MULTI_CPP), so
// every TU's checks are counted by the final report.
//
// The entry takes the TYPE-SAFE mjz::cmdline_ns::main_args_t (the String
// lib's (argc, argv) replacement, fix branch): MJZ_MAIN below generates
// the real main() that builds it from the shell's argv.
#include "../minijz/apps/app_api.hpp"

int g_checks = 0, g_fails = 0;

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
