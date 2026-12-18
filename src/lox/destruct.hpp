#pragma once
// === destruct.hpp ========================================
// THE SSA DESTRUCTION -- the second half of the lib ride : the phi
// records become PARALLEL COPIES on the CFG edges , resolved by the
// String kernel ( gns::destroy_ssa -- the service that drives
// gns::resolve_parallel_copies per edge , breaks the copy cycles
// with fresh temps , and flags the CRITICAL EDGES for splitting ) .
//
//   gns::destroy_ssa( succs , preds , bij , phis_of_block ,
//                      phi_operand_source_of , phi_source_of ,
//                      critical_edge_callback , copy_callback ,
//                      temp_callback , remove_phi_callback )
//
// the callbacks ARE the whole contract here :
//   critical_edge_callback : this edge needs a SPLIT BLOCK ( the
//       copies must run on the edge alone -- both the from-block 's
//       branches and the to-block 's other preds would steal them )
//   copy_callback : one move of the resolved sequence ( dst , src )
//       -- recorded on the edge , emitted in the kernel 's order (
//       the cycle-breaking order is SEMANTIC , never reordered )
//   temp_callback : a fresh slot for the cycle head ( nslots++ )
//   remove_phi_callback : the phi dies in the final code
//
// THE FINAL CODE : phis gone , every SSA value owns one slot ( the
// register file = the slot space , sized nslots -- no sharing , no
// limits ) ; each non-critical edge 's moves sit at the from-block 's
// end ( before its terminator -- a from with one successor only ,
// since a two-successor block whose target has phis IS critical and
// splits ) ; each split block is [ the edge 's moves , Br( to ) ] and
// the from-block 's terminator slot retargets to it .

#include "graph_lib.hpp"
#include "ir.hpp"

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace mjz::lox_ns {

inline bool destruct_ssa(Fn &fn) {
  const uint32_t nb = uint32_t(fn.blocks.size());
  if (!nb)
    return true;

  // -- the CFG facts ( the same construction ssa_construct used )
  std::vector<std::vector<uintlen_t>> succ_rows(nb);
  for (uint32_t b = 0; b < nb; ++b) {
    const std::vector<uint32_t> s = fn.succ_of(b);
    for (uint32_t t : s)
      succ_rows[b].push_back(uintlen_t(t));
  }
  const gns::traversal_result_t<V> fs = gns::make_basic_forest<V>(succ_rows);
  auto [preds_inv, bij] = fs.make_inv_bij(nb, false);

  // -- the phis forest ( block-major rows of var ids -- the same rows
  //    the placement answered ; the global phi indexing matches
  //    fn.phis ' enumeration by construction )
  std::vector<std::vector<uintlen_t>> phis_at(nb);
  for (const auto &p : fn.phis)
    phis_at[p.block].push_back(p.var);
  const auto phis_forest = gns::make_basic_forest<V>(phis_at);

  // -- the callback bookkeeping
  using Edge = std::pair<uint32_t, uint32_t>; // ( from , to )
  std::map<Edge, std::vector<std::pair<uint32_t, uint32_t>>> moves{};
  std::vector<std::pair<Edge, uint32_t>> split_list{}; // creation order
  std::map<Edge, uint32_t> split_of{};
  const std::vector<uintlen_t> &preds_begin = preds_inv.nodes_index;

  const pair_t<uintlen_t, uintlen_t> did = gns::destroy_ssa<V>(
      fs, preds_inv, bij, phis_forest,
      /*phi_operand_source_of : the incoming slot along the edge --
        the bi edge 's pred index names the slot inside to's row*/
      [&](uintlen_t phi, gns::bi_edge_id_t<V> edge) noexcept -> uintlen_t {
        const uint32_t slot = uint32_t(
            edge.pred_index -
            preds_begin[uint32_t(edge.to)]);
        const uint32_t in =
            slot < fn.phis[phi].in.size() ? fn.phis[phi].in[slot]
                                          : uint32_t(none_v);
        return in;
      },
      /*phi_source_of*/ [&](uintlen_t phi) noexcept -> uintlen_t {
        return fn.phis[phi].dst;
      },
      /*critical_edge_callback : mint the split block id ( in
        edge-walk order -- the appended blocks must match it ) */
      [&](gns::bi_edge_id_t<V> edge) noexcept {
        const Edge key{uint32_t(edge.from), uint32_t(edge.to)};
        const uint32_t id = uint32_t(nb + split_list.size());
        split_list.emplace_back(key, id);
        split_of[key] = id;
      },
      /*copy_callback : record the move on its edge ( in order )*/
      [&](uintlen_t dst, uintlen_t src, gns::bi_edge_id_t<V> edge,
          uintlen_t, uintlen_t, uintlen_t) noexcept {
        if (src == uintlen_t(-1)) // an unseeded entry ( an unreachable
          return;                 // pred edge -- never executes )
        if (dst == src)
          return;
        moves[Edge{uint32_t(edge.from), uint32_t(edge.to)}].emplace_back(
            uint32_t(dst), uint32_t(src));
      },
      /*temp_callback : one fresh slot per cycle head*/
      [&](gns::bi_edge_id_t<V>, auto &&, uintlen_t) noexcept -> uintlen_t {
        return fn.nslots++;
      },
      /*remove_phi_callback : the rebuild drops them*/
      [](uintlen_t, uintlen_t, uintlen_t) noexcept {});

  // -- the rebuild : non-phi instrs verbatim ; the moves before the
  //    terminator ; split edges retarget their terminator slot and
  //    carry their moves in the split block ( appended at the end )
  std::vector<Ins> ncode{};
  std::vector<Blk> nblocks{};
  std::vector<uint32_t> npos{};
  ncode.reserve(fn.code.size() + did.first);
  for (uint32_t b = 0; b < nb; ++b) {
    nblocks.push_back(Blk{uint32_t(ncode.size()), 0});
    const uint32_t begin = fn.blocks[b].begin;
    const uint32_t end = fn.blocks[b].end;
    for (uint32_t i = begin; i + 1 < end; ++i) { // all but the terminator
      if (fn.code[i].k == K::Phi)
        continue; // the phis die here
      ncode.push_back(fn.code[i]);
      npos.push_back(fn.srcpos[i]);
    }
    if (begin == end) { // an empty block cannot exist ( every block
      nblocks.back().end = uint32_t(ncode.size()); // ends sealed )
      continue;
    }
    Ins term = fn.code[end - 1];
    const uint32_t tpos = fn.srcpos[end - 1];
    if (term.k == K::Br || term.k == K::Cbr) {
      // the outgoing edges in SLOT order : br [a] , cbr [b , c]
      uint32_t *fields[2] = {&term.a, &term.a};
      uint32_t nedges = 1;
      if (term.k == K::Br) {
        fields[0] = &term.a;
      } else {
        fields[0] = &term.b;
        fields[1] = &term.c;
        nedges = 2;
      }
      for (uint32_t e = 0; e < nedges; ++e) {
        const Edge key{b, *fields[e]};
        const auto sp = split_of.find(key);
        if (sp != split_of.end()) { // retarget into the split block
          *fields[e] = sp->second;
          continue;
        }
        const auto mv = moves.find(key); // the moves ride before the
        if (mv != moves.end())           // terminator ( from has ONE
          for (auto [dst, src] : mv->second) { // successor here : a
            ncode.push_back(Ins{K::Move, dst, src, 0, 0, 0}); // cbr
            npos.push_back(tpos);             // split edge would have
          }                                   // split above )
      }
      ncode.push_back(term);
      npos.push_back(tpos);
    } else { // Ret : no outgoing edges
      ncode.push_back(term);
      npos.push_back(tpos);
    }
    nblocks.back().end = uint32_t(ncode.size());
  }
  // -- the split blocks : [ the edge 's moves , Br( to ) ] -- in the
  //    CREATION order ( the ids the callback minted )
  for (const auto &[key, split] : split_list) {
    nblocks.push_back(Blk{uint32_t(ncode.size()), 0});
    const auto mv = moves.find(key);
    if (mv != moves.end())
      for (auto [dst, src] : mv->second) {
        ncode.push_back(Ins{K::Move, dst, src, 0, 0, 0});
        npos.push_back(0);
      }
    ncode.push_back(Ins{K::Br, 0, key.second, 0, 0, 0});
    npos.push_back(0);
    nblocks.back().end = uint32_t(ncode.size());
  }
  fn.code = std::move(ncode);
  fn.blocks = std::move(nblocks);
  fn.srcpos = std::move(npos);
  fn.phis.clear();
  return true;
}

} // namespace mjz::lox_ns
