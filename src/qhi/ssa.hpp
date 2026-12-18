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
  // per event ordinal : the body instruction it belongs to ( -1 : the
  // call 's super write ) -- the qualifier checks walk it to find the
  // Init / Drop / assign faces .
  std::vector<int32_t> event_ins;

  // the CFG facts
  gns::traversal_result_t<V> succs_f{}, preds_f{}, dom_forest_{}, df_{};
  std::vector<uintlen_t> succ_to_pred{}, idoms_{};

  // the placement + the rename
  gns::traversal_result_t<V> phis_f{};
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
              qhi_event_t{ordinal, v, true, false});
          t.event_ins.push_back(int32_t(e));
          ordinal++;
        }
      };
      // THE ASSIGN FACE : the qualifier read of the target first ( the
      // state query -- reported like any read when maybe-uninit ) .
      if (in.req_init)
        reads_var(in.dst, false);
      switch (in.op) {
      case Op::Print:
        reads_var(in.lhs, false);
        break;
      case Op::Const:
        break;
      case Op::Copy:
        reads_var(in.rhs, false);
        break;
      case Op::Drop: // the qualifier transition : read ( requires init )
      case Op::Init: // then write ( the Init write = the arbitrary 0 )
        reads_var(in.dst, false);
        break;
      case Op::Add:
      case Op::Sub:
      case Op::Mul:
      case Op::Lt:
      case Op::Le:
      case Op::Gt:
      case Op::Ge:
      case Op::Eq:
      case Op::Ne:
        reads_var(in.lhs, in.lhs_imm);
        reads_var(in.rhs, in.rhs_imm);
        break;
      }
      if (in.op != Op::Print) {
        t.events[b].push_back(
            qhi_event_t{ordinal, in.dst, false, true});
        t.event_ins.push_back(int32_t(e));
        ordinal++;
      }
    }
    if (blk.term == Term::QCall) {
      // the call 's INPUT read , then the SUPER write ( the dummy write
      // of control -- the resolved superposition lives at its source ) .
      t.events[b].push_back(
          qhi_event_t{ordinal++, blk.a, true, false});
      t.event_ins.push_back(-1);
      t.events[b].push_back(
          qhi_event_t{ordinal++, blk.super_var, false, true});
      t.event_ins.push_back(-1);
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

// ------------------------- the qualifier STATE --------------
// THE DROP FACE : a Drop writes a REAL SSA source ( the state
// transition is a def ) but its VALUE is the UNDEFINED one -- the
// kernel 's uninit face only reports never-defined ( -1 ) reaches ,
// so the DROP-DEFINED sources need their own marking . two lattices
// over the source space ( the phis included , at source_count + phi )
// :
//   maybe_uninit[ s ] : s is a drop write , or -1 , or a phi with
//     SOME uninit operand -- a read reaching such a source is a
//     maybe-uninitialized read ( the merge-time conflict , the f0fe882
//     answer extended to the drop face ) .
//   def_uninit[ s ] : s is a drop write , or -1 , or a phi whose
//     operands are ALL def-uninit ( the greatest fixpoint ) -- the
//     INIT face 's requires-uninit query ( init ( x ) legal iff x 's
//     reach is def-uninit ) .
struct QualState {
  std::vector<uint8_t> maybe_uninit{}; // per source ( + phi slots )
  std::vector<uint8_t> def_uninit{};  // per source ( + phi slots )
};

inline QualState compute_qual_state(const SsaTables &t, const Program &p) {
  const uint32_t ns = t.source_count + uint32_t(t.recs.size());
  QualState q{};
  q.maybe_uninit.assign(ns, 0);
  q.def_uninit.assign(ns, 1);
  // the seed pass : the drop writes + the ordinary defined sources .
  for (uint32_t b = 0; b < p.blocks.size(); ++b)
    for (const qhi_event_t &ev : t.events[b]) {
      if (!ev.writes)
        continue;
      const int32_t ins = t.event_ins[ev.source];
      const bool is_drop =
          ins >= 0 && p.blocks[b].body[size_t(ins)].op == Op::Drop;
      q.maybe_uninit[ev.source] = is_drop ? 1 : 0;
      q.def_uninit[ev.source] = is_drop ? 1 : 0;
    }
  // -1 is uninit on both lattices ( represented by the callers ) .
  // the fixpoints over the phis : maybe = SOME uninit operand ( the
  // least fixpoint , grow ) ; def = ALL uninit operands ( the greatest
  // , shrink ) . missing operand rows read as -1 ( uninit both ) .
  bool changed = true;
  while (changed) {
    changed = false;
    for (uint32_t phi = 0; phi < t.recs.size(); ++phi) {
      const uint32_t s = t.source_count + phi;
      bool any = false, all = true, has_operand = false;
      for (uint32_t src : t.recs[phi].in) {
        if (src == uint32_t(-1)) {
          any = true; // -1 : uninit both lattices
          has_operand = true;
          continue;
        }
        has_operand = true;
        if (q.maybe_uninit[src])
          any = true;
        if (!q.def_uninit[src])
          all = false;
      }
      // a phi with NO recorded operands ( the degenerate row ) : the
      // entry reach governs -- keep it defined ( never fires ) .
      const uint8_t m = has_operand && any ? 1 : q.maybe_uninit[s];
      const uint8_t d = has_operand ? (all ? 1 : 0) : q.def_uninit[s];
      if (m != q.maybe_uninit[s] || d != q.def_uninit[s]) {
        q.maybe_uninit[s] = m;
        q.def_uninit[s] = d;
        changed = true;
      }
    }
  }
  return q;
}

inline bool source_maybe_uninit(const QualState &q, uint32_t src) {
  return src == uint32_t(-1) || q.maybe_uninit[src] != 0;
}
inline bool source_def_uninit(const QualState &q, uint32_t src) {
  return src == uint32_t(-1) || q.def_uninit[src] != 0;
}

// THE EXTENDED CHECK : the kernel face 's reports ( the -1 reaches )
// PLUS the drop-defined reaches . kind 0 : a read ( a = block , b = the
// event ordinal ) ; kind 1 : a phi operand ( a = the phi 's block ) ;
// kind 2 : a phi entry ( a = the block ) . the unpack filters ride .
inline std::vector<QualReport>
qualifier_reports_full(const SsaTables &t, const Program &p) {
  std::vector<QualReport> out = qualifier_reports(t);
  const QualState q = compute_qual_state(t, p);
  const auto is_defining_edge = [&](uint32_t phi, uint32_t var,
                                    uint32_t pred_index) {
    return t.recs[phi].unpack &&
           t.defvar.count({var, pred_index}) > 0;
  };
  // the reads : a drop-defined ( or phi-of-drops ) reach is a report .
  // NOTE : the read_reach key 's event id is the WITHIN-BLOCK index
  // ( the same face eval_core walks ) .
  for (uint32_t b = 0; b < p.blocks.size(); ++b)
    for (size_t i = 0; i < t.events[b].size(); ++i) {
      const qhi_event_t &ev = t.events[b][i];
      if (!ev.reads)
        continue;
      // the INIT face 's own query read : governed by the requires
      // check below , not the maybe lattice .
      const int32_t ins = t.event_ins[ev.source];
      if (ins >= 0 && p.blocks[b].body[size_t(ins)].op == Op::Init)
        continue;
      const uint32_t reach = t.read_reach_of(b, uint32_t(i));
      if (reach != uint32_t(-1) && q.maybe_uninit[reach])
        out.push_back({0, b, ev.source, ev.var});
    }
  // the phi operands + entries : the drop-defined operands report ;
  // the entries whose idom-side reach is drop-defined report .
  for (uint32_t phi = 0; phi < t.recs.size(); ++phi) {
    const uint32_t var = t.recs[phi].var;
    for (uint32_t slot = 0; slot < t.recs[phi].in.size(); ++slot) {
      const uint32_t src = t.recs[phi].in[slot];
      if (src == uint32_t(-1) || !q.maybe_uninit[src])
        continue;
      // the defining-edge operand of an unpack phi is closed ( the
      // slot override carries the edge value ) -- find its pred .
      bool closed = false;
      for (uint32_t pe = 0; pe < t.preds_f.edge_count(); ++pe)
        if (t.phi_operand_of(phi, pe) == src &&
            is_defining_edge(phi, var, pe)) {
          closed = true;
          break;
        }
      if (!closed)
        out.push_back({1, t.block_of_phi(phi), 0, var});
    }
    auto it = t.phi_entry.find(phi);
    if (it != t.phi_entry.end() && it->second != uint32_t(-1) &&
        q.maybe_uninit[it->second] && !t.recs[phi].unpack)
      out.push_back({2, t.block_of_phi(phi), phi, var});
  }
  // THE INIT FACE : init ( x ) requires x DEFINITELY uninit . the
  // assign face ( req_init ) requires DEFINITELY init -- its maybe
  // reads are already reported above ( the assign 's qualifier read )
  // , a maybe-uninit read IS the assign error .
  for (uint32_t b = 0; b < p.blocks.size(); ++b) {
    const Block &blk = p.blocks[b];
    uint32_t cursor = 0;
    for (size_t e = 0; e < blk.body.size(); ++e) {
      const Ins &in = blk.body[e];
      // mirror the event walk 's read order to find the query reads
      const auto advance_past = [&](int n_reads) { cursor += uint32_t(n_reads); };
      int reads_before_write = 0;
      if (in.req_init)
        reads_before_write++;
      switch (in.op) {
      case Op::Print:
        reads_before_write++;
        break;
      case Op::Const:
        break;
      case Op::Copy:
      case Op::Drop:
      case Op::Init:
        reads_before_write++;
        break;
      case Op::Add: case Op::Sub: case Op::Mul:
      case Op::Lt: case Op::Le: case Op::Gt:
      case Op::Ge: case Op::Eq: case Op::Ne:
        reads_before_write += int(!in.lhs_imm) + int(!in.rhs_imm);
        break;
      }
      if (in.op == Op::Init) {
        // the Init 's read event = the FIRST of its events ( after
        // the req_init read , which Init never sets ) .
        const uint32_t reach =
            t.read_reach_of(b, cursor); // the Init 's own query read
        if (reach != uint32_t(-1) && !q.def_uninit[reach])
          out.push_back({3, b, uint32_t(e), in.dst});
      }
      advance_past(reads_before_write + (in.op != Op::Print ? 1 : 0));
    }
  }
  return out;
}

// THE VALIDITY FACE : the kind-0 reads ( a maybe-uninitialized read --
// the one-qualifier-per-expression error the author asked about ) and
// the kind-3 inits ( init of a not-definitely-uninitialized var ) .
// the kind-1/2 phi operand/entry reports stay informational ( the
// engine 's conservative merge-state view -- the :check display ) .
inline std::vector<QualReport> qualifier_errors(const SsaTables &t,
                                                const Program &p) {
  std::vector<QualReport> out{};
  for (const QualReport &qr : qualifier_reports_full(t, p))
    if (qr.kind == 0 || qr.kind == 3)
      out.push_back(qr);
  return out;
}

} // namespace qhi_ns
