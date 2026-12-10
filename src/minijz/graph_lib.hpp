#pragma once
// === graph_lib.hpp ========================================
// the mjz_lib import, isolated: only headers that actually need the
// graph/big-number library include this (analysis, callgraph, divmagic,
// regalloc). The rest of the compiler stays independent of it, so the
// multi-cpp build only pays for mjz_lib in the TUs that use it.

#define MJZ_WITH_iostream false
#define MJZ_TEST_MODE_ 1
#define MJZ_LOG_NEW_ALLOCATIONS_ 0
#define MJZ_aggregate_tuple_workaround false
#include "../mjz_lib/alllib_import.hpp"

// the generic-folder families live in the String repo itself ( the
// fix branch ) : mjz_lib/opt/ ( the kernel family ) rides the
// vendored clone 's own alllib chain -- the generic/ includes died
// with the flip ( the byte-identical upstream copies replaced them ;
// generic/mjz_lib/opt stays as a dead carrier for the author 's diff
// review only ) . ( the sixteen-axis inverse family and the ssa_ns
// table face RETIRED from the lib -- the canonical transpose members
// are csr.hpp 's own , the rename tables are this tree 's ssa_tables
// . )

using namespace mjz;
namespace gns = mjz::graph_ns;
// the lib 's own family now nests under graph_ns ( the 3d92d24 round )
// : the bare opt_ns reaches stay valid
using namespace mjz::graph_ns;
inline constexpr version_t V{};
using ulen = uintlen_t;
