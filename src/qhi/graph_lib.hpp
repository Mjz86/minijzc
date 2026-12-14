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
// via the clone 's own alllib_import.hpp : it carries the libc++
// atomic_ref shim and adapts to the clone 's internal layout ( the
// nested checkout rides the repo root , gitignored -- the lib dir one
// level in : mjz_lib/mjz_lib/ -- the 909c66d lesson , one level more
// than the flat layout ) .
#include "../../mjz_lib/mjz_lib/alllib_import.hpp"

using namespace mjz;
namespace gns = mjz::graph_ns;
inline constexpr version_t V{};
using ulen = uintlen_t;
