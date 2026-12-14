#pragma once
// === graph_lib.hpp ========================================
// the mjz_lib import, isolated ( the minijzc main tree 's own shim ,
// carried onto the fresh lox branch ) : only the lox headers that need
// the graph kernels include this . The lib import knobs ride the same
// defines minijzc uses -- the vendored clone then provides :
//   mjz::graph_ns::make_basic_forest / make_basic_inv_forest    ( CSR )
//   mjz::graph_ns::calculate_dominators_from_entry              ( LT )
//   mjz::graph_ns::make_dominator_forest_given_dominators
//   mjz::graph_ns::calculate_dominance_frontiers_given_dominators ( DF )
//   mjz::graph_ns::calculate_blocks_of_phis[_scc_condenced]     ( placement )
//   mjz::graph_ns::rename_ssa                                   ( Cytron )
//   mjz::graph_ns::destroy_ssa / resolve_parallel_copies        ( destruct )

#define MJZ_WITH_iostream false
#define MJZ_TEST_MODE_ 1
#define MJZ_LOG_NEW_ALLOCATIONS_ 0
#define MJZ_aggregate_tuple_workaround false
// via the bridge ( src/mjz_lib/alllib_import.hpp ) : it carries the
// libc++ atomic_ref shim and adapts to BOTH clone layouts ( the
// direct "../../mjz_lib/alllib_import.hpp" spelling only resolves
// against the old flat clone layout -- the nested one misses by a
// level and the build dies at the include ) .
#include "../mjz_lib/alllib_import.hpp"

using namespace mjz;
namespace gns = mjz::graph_ns;
inline constexpr version_t V{};
using ulen = uintlen_t;
