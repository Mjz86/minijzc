#pragma once
// === ssa.hpp ==============================================
// THE SSA RIDE -- every CFG fact on the vendored String kernels ,
// with THE SLOT OVERRIDE : the design 's own move ( " the unpack phi 's
// defining-edge slot gets the edge value inside set_phi_slot -- the
// seat already carries edge + reach , the tables are the adapter " ) .
//
//   the CSR pair        : make_basic_forest + make_inv_bij
//   the dominators      : calculate_dominators_from_entries ( LT )
//   the frontiers       : calculate_dominance_frontiers_given_dominators
//   the writes          : calculate_write_blocks_of_var
//   THE UNPACKS         : the frontend 's own forest ( each call
//                         branch 's out vars unpack at their target )
//   THE PLACEMENT       : calculate_phis_of_block ( df , writes ,
//                         unpacks ) -- the TWO-RANGE face , IDF ( D u
//                         U ) u U : the unpack homes forced in FIRST
//                         ( the u U term -- a single-pred block is in
//                         NO block 's DF , without the U range the
//                         homes are unreachable to placement ) .
//   the rename          : gns::rename_ssa -- the Cytron walk ; the
//                         tables adapter records the phi operands ,
//                         and the UNPACK phi 's defining-edge slot is
//                         OVERRIDDEN to the supervar 's source ( the
//                         edge value -- not the ordinary reach ) .
//   the qualifier check : gns::for_each_maybe_uninitialized_read --
//                         the reads / the phi operands report the
//                         maybe-uninitialized state ( the qualifier
//                         validation 's primitive ) ; the unpack-phi
//                         ENTRY reports are filtered ( an edge-defined
//                         var is closed by its unpack -- the engine 's
//                         idom-side entry reach is the documented
//                         conservatism , same as any merge phi ) .

#include "graph_lib.hpp"
#include "ir.hpp"
#include <map>
#include <utility>
#include <vector>

namespace std {
template <> struct tuple_size<qhi_ns::qhi_event_t> : std::integral_constant<size_t, 4> {};
template <size_t I> struct tuple_element<I, qhi_ns::qhi_event_t> {
  using type = mjz::uintlen_t;
};
} // namespace std

namespace qhi_ns {

template <size_t I>
requires(I < 4) constexpr uintlen_t get(const qhi_event_t &e) noexcept {
  if constexpr (I == 0) {
    return e.source;
  } else if constexpr (I == 1) {
    return e.var;
  } else if constexpr (I == 2) {
    return e.reads ? 1u : 0u;
  } else {
    return e.writes ? 1u : 0u;
  }
}

// the phi record : the var , the per-pred-slot operands ( the bi arc
// 's pred index names the slot inside the block 's pred row ) , and
// the unpack bookkeeping .
struct PhiRec {
  uint32_t var{};
  std::vector<uint32_t> in; // per pred slot : the operand source ( -1 :
                            // undefined on that path )
  bool unpack{};            // an unpack phi ( an edge-defined def )
};

struct SsaTables {
  // the event model ( block-major , source ids assigned in walk order )
  std::vector<std::vector<qhi_event_t>> events;
  uint32_t source_count{};
  std::vector<uint32_t> event_begin; // block -> first event ordinal

  // the CFG facts
  gns::treversal_result_t<V> succs_f{}, preds_f{}, dom_forest_{}, df_{};
  std::vector<uintlen_t> succ_to_pred{}, idoms_{};

  // the placement + the rename
  gns::treversal_result_t<V> phis_f{};
  std::vector<PhiRec> recs;
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> read_reach;   // ( block , event ) -> reach
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> phi_operand;  // ( phi , pred edge ) -> src
  std::map<uint32_t, uint32_t> phi_entry;                          // phi -> entry reach
  std::map<std::pair<uint32_t, uint32_t>, uint32_t>
      defvar; // ( var , pred edge ) -> the supervar 's source ( THE
              // SLOT OVERRIDE 's own table )

  uint32_t var_count{};
  uint32_t phi_source(uint32_t phi) const { return source_count + phi; }
  uint32_t phi_var(uint32_t phi) const {
    return uint32_t(phis_f.edges[phi]);
  }
  uint32_t block_of_phi(uint32_t phi) const {
    for (uint32_t b = 0; b < phis_f.node_count(); ++b)
      for (uintlen_t p : phis_f.index_range()[b])
        if (p == phi)
          return b;
    return uint32_t(-1);
  }
  uint32_t phi_operand_of(uint32_t phi, uint32_t pred_edge) const {
    auto it = phi_operand.find({phi, pred_edge});
    return it == phi_operand.end() ? uint32_t(-1) : it->second;
  }
  uint32_t read_reach_of(uint32_t block, uint32_t event) const {
    auto it = read_reach.find({block, event});
    return it == read_reach.end() ? uint32_t(-1) : it->second;
  }
};

// build the event rows : each instruction 's operand reads + its
// write , the super write last ( the call is the block 's end ) .
inline void build_events(const Program &p, SsaTables &t) {
  const uint32_t nb = uint32_t(p.blocks.size());
  t.events.assign(nb, {});
  uint32_t ordinal = 0;
  t.event_begin.assign(nb + 1, 0);
  for (uint32_t b = 0; b < nb; ++b) {
    t.event_begin[b] = ordinal;
    const Block &blk = p.blocks[b];
    for (size_t e = 0; e < blk.body.size(); ++e) {
      const Ins &in = blk.body[e];
      const auto reads_var = [&](uint32_t v, bool imm) {
        if (!imm && v != uint32_t(-1)) {
          t.events[b].push_back(
              qhi_event_t{ordinal++, v, true, false});
        }
      };
      switch (in.op) {
      case Op::Print:
        reads_var(in.lhs, false);
        break;
      case Op::Const:
        break;
      case Op::Copy:
        reads_var(in.rhs, false);
        break;
      case Op::Add:
        reads_var(in.lhs, in.lhs_imm);
        reads_var(in.rhs, in.rhs_imm);
        break;
      }
      if (in.op != Op::Print)
        t.events[b].push_back(
            qhi_event_t{ordinal++, in.dst, false, true});
    }
    if (blk.term == Term::QCall) {
      // the call 's INPUT read , then the SUPER write ( the dummy write
      // of control -- the resolved superposition lives at its source ) .
      t.events[b].push_back(
          qhi_event_t{ordinal++, blk.a, true, false});
      t.events[b].push_back(
          qhi_event_t{ordinal++, blk.super_var, false, true});
    }
  }
  t.event_begin[nb] = ordinal;
  t.source_count = ordinal;
}

// build everything : the forests , the placement , the rename with
// the slot override , the tables .
inline bool build_ssa(const Program &p, SsaTables &t) {
  const uint32_t nb = uint32_t(p.blocks.size());
  if (!nb)
    return false;
  t.var_count = uint32_t(p.var_names.size());

  build_events(p, t);

  // -- the CSR pair
  std::vector<std::vector<uintlen_t>> succ_rows(nb);
  for (uint32_t b = 0; b < nb; ++b) {
    const Block &blk = p.blocks[b];
    switch (blk.term) {
    case Term::Ret:
      break;
    case Term::Br:
      succ_rows[b] = {uintlen_t(blk.branches[0].target)};
      break;
    case Term::Cbr:
      succ_rows[b] = {uintlen_t(blk.branches[0].target),
                      uintlen_t(blk.branches[1].target)};
      break;
    case Term::QCall:
      for (const Branch &br : blk.branches)
        succ_rows[b].push_back(uintlen_t(br.target));
      break;
    }
  }
  t.succs_f = gns::make_basic_forest<V>(succ_rows);
  auto [preds, bij] = t.succs_f.make_inv_bij(nb, false);
  t.preds_f = preds;
  t.succ_to_pred = bij;

  // -- the dominators + the DF
  t.idoms_ = gns::calculate_dominators_from_entries<V>(
      std::vector<uintlen_t>{0}, t.succs_f);
  t.idoms_.resize(nb);
  t.dom_forest_ = gns::make_dominator_forest_given_dominators<V>(t.idoms_);
  t.df_ = gns::calculate_dominance_frontiers_given_dominators<V>(t.idoms_,
                                                                  t.preds_f);

  // -- the write forest ( the lib 's own face ) + THE UNPACK FOREST
  const auto writes_f =
      gns::calculate_write_blocks_of_var<V>(t.var_count, t.events);
  std::vector<std::vector<uintlen_t>> unpack_rows(t.var_count);
  // THE SLOT OVERRIDE 's table : ( var , pred edge ) -> the super 's
  // source . the super 's source = the write event 's ordinal at the
  // call block -- the LAST event of that block .
  for (uint32_t b = 0; b < nb; ++b) {
    const Block &blk = p.blocks[b];
    if (blk.term != Term::QCall)
      continue;
    const uint32_t super_src =
        t.event_begin[b] + uint32_t(t.events[b].size()) - 1;
    for (const Branch &br : blk.branches)
      for (uint32_t v : br.outs)
        unpack_rows[v].push_back(uintlen_t(br.target));
    // map the edges after the forests exist : record ( call , target )
    // -> ( out vars ) now , resolve the pred ids below .
  }
  const auto unpacks_f = gns::make_basic_forest<V>(unpack_rows);
  t.phis_f = gns::calculate_phis_of_block<V>(t.df_, writes_f, unpacks_f);

  // the phi records : per block row order ( the forest enumeration ) .
  // NOTE : a row 's index_range yields the EDGE IDS ( the running
  // positions ) -- the var lives in edges[phi] ( the CSR discipline :
  // the value IS the target ) .
  t.recs.assign(t.phis_f.edge_count(), PhiRec{});
  {
    uint32_t phi = 0;
    for (uint32_t b = 0; b < nb; ++b)
      for (uintlen_t pv : t.phis_f.index_range()[b]) {
        std::ignore = pv;
        t.recs[phi].var = uint32_t(t.phis_f.edges[phi]);
        t.recs[phi].in.assign(
            uint32_t(std::ranges::size(t.preds_f.index_range()[b])),
            uint32_t(-1));
        phi++;
      }
  }

  // the unpack bookkeeping : a phi at block T for var v is an unpack
  // phi iff the unpack row of v contains T . THE OVERRIDE table : (
  // v , pred edge of the defining branch ) -> the super 's source .
  std::map<std::pair<uint32_t, uint32_t>, bool> unpack_at;
  for (uint32_t v = 0; v < t.var_count; ++v)
    for (uintlen_t bt : unpack_rows[v])
      unpack_at[{uint32_t(bt), v}] = true;
  for (uint32_t phi = 0; phi < t.recs.size(); ++phi) {
    const uint32_t b = t.block_of_phi(phi);
    t.recs[phi].unpack =
        unpack_at.count({b, t.recs[phi].var}) > 0;
  }
  for (uint32_t b = 0; b < nb; ++b) {
    const Block &blk = p.blocks[b];
    if (blk.term != Term::QCall)
      continue;
    const uint32_t super_src =
        t.event_begin[b] + uint32_t(t.events[b].size()) - 1;
    // the succ edges of b , row order == the branches ' order
    uintlen_t se = t.succs_f.basic_index_range()[b].i;
    for (const Branch &br : blk.branches) {
      const uint32_t T = br.target;
      // the pred edge of T coming from b
      for (uintlen_t pe : t.preds_f.index_range()[T])
        if (t.preds_f.edges[pe] == b)
          for (uint32_t v : br.outs)
            t.defvar[{v, uint32_t(pe)}] = super_src;
      se++;
    }
  }

  // -- the rename ( the tables ARE the adapter )
  std::vector<uintlen_t> scratch{};
  gns::rename_ssa<V>(
      scratch, t.var_count, t.source_count, t.source_count, t.idoms_,
      t.dom_forest_, t.succs_f, t.preds_f, t.succ_to_pred, t.phis_f,
      t.events,
      /*set_phi_source ( view , src , phi , block , reach , var )*/
      [&](auto &&, uintlen_t, uintlen_t phi, uintlen_t, uintlen_t reach,
          uintlen_t) noexcept { t.phi_entry[uint32_t(phi)] = uint32_t(reach); },
      /*set_phi_slot ( view , phi , bi edge , slot , reach , var ) :
        THE SLOT OVERRIDE lives HERE -- the unpack phi 's defining
        edge carries the SUPERVAR 's source ( the edge value ) , every
        other arc the ordinary reach .*/
      [&](auto &&, uintlen_t phi, gns::bi_edge_id_t<V> edge, uintlen_t slot,
          uintlen_t reach, uintlen_t) noexcept {
        const uint32_t var = t.recs[phi].var;
        uint32_t operand = uint32_t(reach);
        auto it = t.defvar.find({var, uint32_t(edge.pred_index)});
        if (it != t.defvar.end())
          operand = it->second;
        t.phi_operand[{uint32_t(phi), uint32_t(edge.pred_index)}] = operand;
        if (slot < t.recs[phi].in.size())
          t.recs[phi].in[uint32_t(slot)] = operand;
      },
      /*set_read_source ( view , src , event , block , reach , var )*/
      [&](auto &&, uintlen_t, uintlen_t event, uintlen_t block,
          uintlen_t reach, uintlen_t) noexcept {
        t.read_reach[{uint32_t(block), uint32_t(event)}] = uint32_t(reach);
      },
      /*set_write_source*/ [](auto &&, uintlen_t, uintlen_t, uintlen_t,
                              uintlen_t) noexcept {},
      /*observe_node_event_begin_view*/ [](auto &&, uintlen_t) noexcept {},
      /*observe_node_event_end_view*/ [](auto &&, uintlen_t) noexcept {},
      /*observe_edge_view*/ [](auto &&, gns::bi_edge_id_t<V>,
                              uintlen_t) noexcept {},
      /*start_block*/ [](auto &&, uintlen_t) noexcept {},
      /*children_block*/ [](auto &&, uintlen_t) noexcept {},
      /*end_block*/ [](auto &&, uintlen_t) noexcept {},
      /*push_log*/ [](auto &&, uintlen_t, uintlen_t, uintlen_t) noexcept {},
      /*pop_log*/ [](auto &&, uintlen_t, uintlen_t, uintlen_t) noexcept {});
  return true;
}

// the qualifier validation : the uninit face + the unpack filter .
// reports : ( kind , a , b , var ) -- kind 0 : a maybe-uninit read (
// a = block , b = event ) ; kind 1 : a maybe-uninit phi operand ( a =
// the phi 's block ) ; kind 2 : a maybe-uninit phi entry . the
// edge-defined vars are closed by their unpacks , so the unpack phis '
// OWN entry reports AND their defining-edge operand reports are
// filtered ( the engine 's ordinary reach is -1 there -- the var 's
// def IS the unpack , the slot override carries the edge value ) .
struct QualReport {
  uint32_t kind{}, a{}, b{}, var{};
};

inline std::vector<QualReport> qualifier_reports(const SsaTables &t) {
  std::vector<QualReport> out{};
  std::vector<uintlen_t> scratch{};
  gns::for_each_maybe_uninitialized_read<V>(
      scratch, t.var_count, t.source_count, t.source_count, t.idoms_,
      t.dom_forest_, t.succs_f, t.preds_f, t.succ_to_pred, t.phis_f,
      t.events,
      [&](uintlen_t, uintlen_t event, uintlen_t block,
          uintlen_t var) noexcept {
        out.push_back({0, uint32_t(block), uint32_t(event), uint32_t(var)});
      },
      [&](uintlen_t phi, gns::bi_edge_id_t<V> edge, uintlen_t,
          uintlen_t var) noexcept {
        // the filter : an unpack phi 's operand on its DEFINING edge
        // is closed by the slot override .
        if (phi < t.recs.size() && t.recs[phi].unpack &&
            t.defvar.count({uint32_t(var), uint32_t(edge.pred_index)}))
          return;
        out.push_back({1, uint32_t(edge.to), 0, uint32_t(var)});
      },
      [&](uintlen_t phi, uintlen_t block, uintlen_t var) noexcept {
        // the filter : an unpack phi 's own entry report is the
        // idom-side conservatism ( its var is closed by the unpack ) .
        if (phi < t.recs.size() && t.recs[phi].unpack)
          return;
        out.push_back({2, uint32_t(block), uint32_t(phi), uint32_t(var)});
      });
  return out;
}

} // namespace qhi_ns
