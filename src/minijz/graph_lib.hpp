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

// the kernel family lives in the String repo's graph/opt/ ( the
// Dec-17 collect 's home ) under mjz::graph_ns::opt_ns -- the SAME
// namespace this compiler's own opt layer opens ( opt_generic.hpp ) ,
// so the lib kernels and the local kernels are one family : the
// lib's moved faces are reached opt_ns::-qualified ( fuzz_graphs ) ,
// the rooted faces ( csr / dom / idf / ssa / search / sequence ... )
// gns::-qualified . ( the sixteen-axis inverse family and the ssa_ns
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
