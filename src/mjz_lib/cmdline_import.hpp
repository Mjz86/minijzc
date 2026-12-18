// === src/mjz_lib/cmdline_import.hpp ======================================
// The bridge to the String clone's command-line parser (cmdline.hpp) —
// the TYPE-SAFE (argc, argv) replacement the fix branch added. Same
// two-homes / two-layouts probe as alllib_import.hpp (checked in on
// purpose: no configure-time generation, no symlinks), so the CLI front
// (cli_parse.hpp) can take mjz::cmdline_ns::main_args_t without paying
// for the graph/big-number half of the library:
//
//   in-repo, old:  mjz_lib/cmdline.hpp           (clone root)
//   in-repo, new:  mjz_lib/mjz_lib/cmdline.hpp   (nested one level)
//   sibling, old:  ../mjz_lib/cmdline.hpp        (clone next to this repo)
//   sibling, new:  ../mjz_lib/mjz_lib/cmdline.hpp
//   the fuzz-refactor move (fix branch, post-a9015d1): cmdline.hpp
//   now lives under the graph test dir -- mjz_lib/graph/test/ -- so
//   the probe grew the two graph-test homes (in-repo + sibling)
//
// cli_parse.hpp reaches this file with the quoted include
// "../mjz_lib/cmdline_import.hpp", which standard search rule #1 resolves
// from the INCLUDER'S directory (src/minijz/). The self-adapting
// __has_include below then picks whichever clone actually exists.
#pragma once
// cmdline.hpp's chain (tuple/versions/asserts/traits) reaches no threads
// module, so no atomic_ref shim is needed here (unlike alllib_import.hpp,
// whose graph->byte_str->threads chain does on libc++ toolchains).
#if __has_include("../../mjz_lib/cmdline.hpp")
#include "../../mjz_lib/cmdline.hpp"
#elif __has_include("../../mjz_lib/mjz_lib/cmdline.hpp")
#include "../../mjz_lib/mjz_lib/cmdline.hpp"
#elif __has_include("../../../mjz_lib/cmdline.hpp")
#include "../../../mjz_lib/cmdline.hpp"
#elif __has_include("../../../mjz_lib/mjz_lib/cmdline.hpp")
#include "../../../mjz_lib/mjz_lib/cmdline.hpp"
#elif __has_include("../../mjz_lib/mjz_lib/graph/test/cmdline.hpp")
#include "../../mjz_lib/mjz_lib/graph/test/cmdline.hpp"
#elif __has_include("../../../mjz_lib/mjz_lib/graph/test/cmdline.hpp")
#include "../../../mjz_lib/mjz_lib/graph/test/cmdline.hpp"
// the ROOT-layout twins ( the graph-test homes had only the nested
// probes -- a root-layout clone ( the historical `mjz_lib/...` shape )
// fell through to the #error despite cmdline.hpp being present at
// mjz_lib/graph/test/cmdline.hpp . the pair the probe SHOULD have
// carried since the move landed . )
#elif __has_include("../../mjz_lib/graph/test/cmdline.hpp")
#include "../../mjz_lib/graph/test/cmdline.hpp"
#elif __has_include("../../../mjz_lib/graph/test/cmdline.hpp")
#include "../../../mjz_lib/graph/test/cmdline.hpp"
#else
#error                                                                         \
    "mjz_lib's cmdline.hpp not found: clone the String repo (the fix branch) either inside this repo (git clone https://github.com/Mjz86/String mjz_lib) or as a sibling next to it -- see README.md"
#endif
