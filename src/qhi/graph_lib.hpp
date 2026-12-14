#pragma once
// === graph_lib.hpp ========================================
// the mjz_lib import, isolated ( the lox branch 's own bridge ,
// carried onto the qhi branch -- the same mechanism ) : only the qhi
// headers that need the graph kernels include this . the vendored
// String clone provides :
//   gns::make_basic_forest / make_inv_bij                ( CSR pair )
//   gns::calculate_dominators_from_entries                ( LT idoms )
//   gns::calculate_dominance_frontiers_given_dominators   ( DF )
//   gns::calculate_write_blocks_of_var                    ( writes )
//   gns::calculate_phis_of_block                          ( the TWO-RANGE
//     placement -- the optional unpack forest rides the u U term )
//   gns::rename_ssa                                       ( Cytron )
//   gns::destroy_ssa                                      ( per-edge copies )

#define MJZ_WITH_iostream false
#define MJZ_TEST_MODE_ 1
#define MJZ_LOG_NEW_ALLOCATIONS_ 0
#define MJZ_aggregate_tuple_workaround false
// the author 's 741e232 spelling missed the nested-layout clone by a
// level ( the 909c66d lesson AGAIN -- a draft that did not compile ) :
// fixed style-faithfully -- the __has_include chain takes BOTH clone
// layouts at BOTH homes , the workspace-level sibling ( the author 's
// own edit -- a String clone named mjz_lib next to minijzc ) FIRST ,
// then the repo-root vendored clone ( gitignored -- rides the archive ) .
#if __has_include("../../../mjz_lib/alllib_import.hpp")
#include "../../../mjz_lib/alllib_import.hpp"
#elif __has_include("../../../mjz_lib/mjz_lib/alllib_import.hpp")
#include "../../../mjz_lib/mjz_lib/alllib_import.hpp"
#elif __has_include("../../mjz_lib/alllib_import.hpp")
#include "../../mjz_lib/alllib_import.hpp"
#elif __has_include("../../mjz_lib/mjz_lib/alllib_import.hpp")
#include "../../mjz_lib/mjz_lib/alllib_import.hpp"
#else
#error                                                                         \
    "mjz_lib (the String clone) not found: clone it next to minijzc (git clone https://github.com/Mjz86/String mjz_lib) or inside this repo -- see README.md"
#endif
using namespace mjz;
namespace gns = mjz::graph_ns;
inline constexpr version_t V{};
using ulen = uintlen_t;
