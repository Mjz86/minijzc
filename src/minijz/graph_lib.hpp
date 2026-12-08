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

// the generic-folder families now live in the String repo itself ( the
// fix branch , port commit c573826 ) : mjz_lib/opt/ ( the 20-header
// kernel family ) and mjz_lib/graph/inverse.hpp ( the sixteen-axis
// inverse family ) ride the vendored clone 's own alllib chain -- the
// two generic/ includes below DIED with the flip ( the byte-identical
// upstream copies replaced them ; generic/mjz_lib/opt + inverse stay
// as dead carriers for the author 's diff review only ) .
// ( historical note , ckpt 41 : the nine graph families flow / cut /
// matching / mst / biconnect / euler / distances / rmas / ssa_rename
// moved INTO the lib at 21f400e . )

using namespace mjz;
namespace gns = mjz::graph_ns;
inline constexpr version_t V{};
using ulen = uintlen_t;

