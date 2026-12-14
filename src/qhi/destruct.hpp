#pragma once
// === destruct.hpp =========================================
// THE DESTRUCT -- gns::destroy_ssa with the TO-HEAD adapter : the
// discipline the String round pinned . the kernel 's critical gate
// is the classical rule ( fan-out source AND multi-pred target ) ,
// which stays SILENT on an unpack home ( a single-pred target --
// its copies have the safe TO-HEAD home , nothing else enters ) .
// so THIS adapter places the per-edge moves :
//   - a split edge ( the kernel 's critical fire ) : the move block
//     ( the from 's terminator retargets into it , it ends with br )
//   - a from with ONE out edge : the moves ride the from 's end ,
//     before its terminator
//   - OTHERWISE ( the fan-out from into a single-pred target -- the
//     unpack home ) : THE TO-HEAD placement -- the moves ride the
//     TOP of the target block ( the only home nothing else steals )
// THE CYCLE-BREAKING TEMPS are the kernel 's own ( a fresh slot per
// cycle head , the copy stream 's order is semantic -- never
// reordered ) .

#include "graph_lib.hpp"
#include "ssa.hpp"
#include <map>
#include <utility>
#include <vector>

namespace qhi_ns {

struct Move {
  uint32_t dst{}, src{}; // the slots ( -1 : the undefined source )
};

struct Destructed {
  // per SUCC edge : the sequential copy program ( the taken edge 's
  // program runs between the blocks -- where it PHYSICALLY lives is
  // the placement map below , the semantics are the edge 's own )
  std::vector<std::vector<Move>> edge_copies;
  // per SUCC edge : the physical home . 0 : the from 's end ; 1 : a
  // split block ( id in split_ids ) ; 2 : THE TO 'S HEAD .
  std::vector<uint8_t> home;
  std::map<uint32_t, uint32_t> split_ids; // succ edge -> the split block
  uint32_t first_temp{};
  uint32_t temp_count{};
};

inline Destructed destruct(const SsaTables &t) {
  Destructed d{};
  const uint32_t ne = uint32_t(t.succs_f.edge_count());
  d.edge_copies.assign(ne, {});
  d.home.assign(ne, 0);
  d.first_temp = t.source_count + uint32_t(t.recs.size());
  auto [copies, temps] = gns::destroy_ssa<V>(
      t.succs_f, t.preds_f, t.succ_to_pred, t.phis_f,
      /*phi_operand_source_of*/
      [&](uintlen_t phi, gns::bi_edge_id_t<V> edge) noexcept -> uintlen_t {
        return t.phi_operand_of(uint32_t(phi),
                                uint32_t(edge.pred_index));
      },
      /*phi_source_of*/
      [&](uintlen_t phi) noexcept -> uintlen_t {
        return t.source_count + phi;
      },
      /*critical_edge_callback : mint the split block ids ( the
        creation order -- the appended blocks must match it )*/
      [&](gns::bi_edge_id_t<V> edge) noexcept {
        d.split_ids[uint32_t(edge.succ_index)] =
            uint32_t(d.split_ids.size());
      },
      /*copy_callback*/
      [&](uintlen_t dst, uintlen_t src, gns::bi_edge_id_t<V> edge,
          uintlen_t, uintlen_t, uintlen_t) noexcept {
        if (src == uintlen_t(-1))
          return; // an unseeded entry : never executes
        if (dst == src)
          return;
        d.edge_copies[uint32_t(edge.succ_index)].push_back(
            {uint32_t(dst), uint32_t(src)});
      },
      /*temp_callback*/
      [&](gns::bi_edge_id_t<V>, auto &&, uintlen_t) noexcept -> uintlen_t {
        return d.first_temp + d.temp_count++;
      },
      /*remove_phi_callback*/
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {});
  std::ignore = copies;
  // the placement decision per edge ( the pinned discipline ) :
  for (uint32_t b = 0; b < t.succs_f.node_count(); ++b) {
    const uintlen_t begin = t.succs_f.basic_index_range()[b].i;
    const uintlen_t n = t.succs_f.basic_index_range()[b].n;
    for (uintlen_t k = 0; k < n; ++k) {
      const uint32_t se = uint32_t(begin + k);
      if (d.edge_copies[se].empty())
        continue;
      if (d.split_ids.count(se)) {
        d.home[se] = 1;
        continue;
      }
      if (n == 1) {
        d.home[se] = 0; // the from 's end ( one out edge -- safe )
        continue;
      }
      // the fan-out from : the target 's head ( the unpack home --
      // the kernel 's gate is correctly silent , the copies have no
      // other home ) .
      d.home[se] = 2;
    }
  }
  return d;
}

} // namespace qhi_ns
