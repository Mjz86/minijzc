#pragma once
// === interp.hpp ===========================================
// THREE INTERPRETERS + THE PATH ENGINE :
//   the path walk   : a DFS whose edges the ACTIONS validate ( a cbr
//                     takes the cond 's bit , a call takes the
//                     action 's own branch -- the multi-exit
//                     instruction IS the branch decision ) , the
//                     naive var values riding the walk
//   eval_ssa        : the SSA form ( the phi operands on the taken
//                     in-edge -- the slot override 's baked values
//                     included ) -- values per SOURCE id
//   eval_destructed : the copy program of the taken edge between the
//                     blocks ( every home -- from-end , split block ,
//                     to-head -- is semantically ON THE EDGE )
//   eval_naive      : the non-SSA oracle ( a var -> value map , the
//                     edge-defined out vars assigned ON the edge )
// the three must agree on every feasible path 's prints -- the test
// oracle and the fuzz oracle both .

#include "destruct.hpp"
#include "ssa.hpp"
#include <cstdint>
#include <utility>
#include <vector>

namespace qhi_ns {

// the action semantics : ( branch , the branch 's value ) . the
// branch index matches the terminator 's branch list order .
struct ActionResult {
  uint32_t branch{};
  uint64_t value{};
};

inline ActionResult run_action(const std::string &name, uint64_t v) {
  // may_throw : v >= 90 throws ; normal = v + 1 , throw = v .
  // add_or    : v >= 50 throws ; normal = v + 10 , throw = v + 100 .
  if (name == "may_throw")
    return v >= 90 ? ActionResult{1, v} : ActionResult{0, v + 1};
  return v >= 50 ? ActionResult{1, v + 100} : ActionResult{0, v + 10};
}

struct Path {
  std::vector<uint32_t> blocks;
  std::vector<uint32_t> in_edges;  // succ edge INTO blocks[i] ( -1 : the entry )
  std::vector<uint32_t> out_edges; // succ edge LEAVING blocks[i] ( -1 )
};

// the path 's termination : the unwind exit 's ret = the UNWOUND face
// ( the cleanup chains ran , the throw escaped ) -- every other ret is
// the clean exit .
inline bool path_unwinds(const Program &p, const Path &path) {
  return p.unwind_exit != uint32_t(-1) && !path.blocks.empty() &&
         path.blocks.back() == p.unwind_exit;
}

inline void resolve_edges(const SsaTables &t, const Program &p,
                          Path &path) {
  for (size_t i = 0; i < path.blocks.size(); ++i) {
    if (i + 1 < path.blocks.size()) {
      const uint32_t from = path.blocks[i];
      const uint32_t to = path.blocks[i + 1];
      const Block &blk = p.blocks[from];
      uint32_t bi = 0;
      for (uint32_t k = 0; k < blk.branches.size(); ++k)
        if (blk.branches[k].target == to)
          bi = k;
      const uint32_t se =
          uint32_t(t.succs_f.basic_index_range()[from].i + bi);
      path.out_edges[i] = se;
      path.in_edges[i + 1] = se;
    } else {
      path.out_edges[i] = uint32_t(-1);
    }
  }
}

// enumerate the feasible paths ( bounded , DFS ) . the branch decision
// rides the naive values -- the path engine 's own truth .
inline void enum_paths(const Program &p, std::vector<Path> &out,
                       uint32_t max_paths = 64, uint32_t max_depth = 24) {
  const uint32_t nb = uint32_t(p.blocks.size());
  if (!nb)
    return;
  struct Walk {
    Path path{};
    std::vector<uint64_t> vals{};
  };
  std::vector<Walk> stack{};
  Walk root{};
  root.vals.assign(p.var_names.size(), 0);
  root.path.blocks.push_back(0);
  root.path.in_edges.push_back(uint32_t(-1));
  root.path.out_edges.push_back(uint32_t(-2));
  stack.push_back(std::move(root));
  while (!stack.empty() && out.size() < max_paths) {
    Walk w = std::move(stack.back());
    stack.pop_back();
    const uint32_t b = w.path.blocks.back();
    if (w.path.blocks.size() >= max_depth) {
      w.path.out_edges.back() = uint32_t(-1);
      out.push_back(w.path);
      continue;
    }
    const Block &blk = p.blocks[b];
    auto vof = [&](uint32_t v, bool imm, uint64_t k) -> uint64_t {
      return imm ? k : w.vals[v];
    };
    for (const Ins &in : blk.body) {
      switch (in.op) {
      case Op::Const:
        w.vals[in.dst] = in.k;
        break;
      case Op::Copy:
        w.vals[in.dst] = w.vals[in.rhs];
        break;
      case Op::Drop:
      case Op::Init:
        w.vals[in.dst] = 0; // the qualifier transitions ( the oracle
                            // value of the undefined / the arbitrary )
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
        w.vals[in.dst] =
            apply_bin(in.op, vof(in.lhs, in.lhs_imm, in.k),
                      vof(in.rhs, in.rhs_imm, in.k));
        break;
      case Op::Print:
        break;
      }
    }
    if (blk.term == Term::Ret) {
      w.path.out_edges.back() = uint32_t(-1);
      out.push_back(w.path);
      continue;
    }
    uint32_t take = 0; // the branch index the values dictate
    if (blk.term == Term::Cbr)
      take = uint32_t(w.vals[blk.a] & 1);
    if (blk.term == Term::QCall)
      take = run_action(blk.call_name, w.vals[blk.a]).branch;
    // the DFS may still explore sibling branches when the values
    // under-determine nothing -- for cbr / call only the dictated
    // branch is feasible ; br takes its single branch .
    const Branch &br = blk.branches[take];
    if (br.target >= nb) {
      w.path.out_edges.back() = uint32_t(-1);
      out.push_back(w.path);
      continue;
    }
    Walk nw = std::move(w);
    if (blk.term == Term::QCall) {
      const ActionResult r = run_action(blk.call_name, nw.vals[blk.a]);
      // the SUPERVAR carries the taken branch 's value ( the resolved
      // superposition ) ; the branch 's OUT vars get it ON THE EDGE .
      if (blk.super_var < nw.vals.size())
        nw.vals[blk.super_var] = r.value;
      for (uint32_t v : br.outs)
        nw.vals[v] = r.value;
    }
    nw.path.blocks.push_back(br.target);
    nw.path.in_edges.push_back(uint32_t(-2));
    nw.path.out_edges.push_back(uint32_t(-2));
    stack.push_back(std::move(nw));
  }
}

// ------------------------- the shared event walk ------------
// the events were emitted : [ the operand reads ] [ the write ] per
// instruction , the call 's input read + the super write last . the
// walk below mirrors that order exactly ( an event cursor per block )
// and produces ( the prints , the per-source values ) .
template <class PhiSeed, class EdgeMoves>
inline void eval_core(const SsaTables &t, const Program &p, const Path &path,
                      PhiSeed &&seed_phi, EdgeMoves &&edge_moves,
                      std::vector<std::pair<uint32_t, uint64_t>> &prints,
                      std::vector<uint64_t> &final_values) {
  std::vector<uint64_t> values(
      size_t(t.source_count) + t.recs.size() + size_t(t.recs.size()), 0);
  const uint64_t undef = 0;
  for (size_t i = 0; i < path.blocks.size(); ++i) {
    const uint32_t block = path.blocks[i];
    const uint32_t in_edge = path.in_edges[i];
    seed_phi(block, in_edge, values);
    const Block &blk = p.blocks[block];
    uint32_t e = 0;
    const uint32_t base = t.event_begin[block];
    for (const Ins &in : blk.body) {
      const auto read_event = [&]() -> uint64_t {
        const uint32_t reach = t.read_reach_of(block, e++);
        return reach == uint32_t(-1) ? undef : values[reach];
      };
      if (in.req_init)
        (void)read_event(); // the assign 's qualifier read ( state only )
      switch (in.op) {
      case Op::Const:
        e++;
        values[base + e - 1] = in.k;
        break;
      case Op::Copy: {
        const uint64_t v = read_event();
        e++;
        values[base + e - 1] = v;
        break;
      }
      case Op::Drop: // the read ( the requires-init state query ) then
      case Op::Init: { // the write ( undef / the arbitrary 0 )
        (void)read_event();
        e++;
        values[base + e - 1] = 0;
        break;
      }
      case Op::Add:
      case Op::Sub:
      case Op::Mul:
      case Op::Lt:
      case Op::Le:
      case Op::Gt:
      case Op::Ge:
      case Op::Eq:
      case Op::Ne: {
        const uint64_t a = in.lhs_imm ? in.k : read_event();
        const uint64_t b = in.rhs_imm ? in.k : read_event();
        e++;
        values[base + e - 1] = apply_bin(in.op, a, b);
        break;
      }
      case Op::Print: {
        const uint64_t v = read_event();
        prints.emplace_back(base + e - 1, v);
        break;
      }
      }
    }
    // the call : the input read + the SUPER write ( the taken branch
    // 's value -- the resolved superposition ) .
    if (blk.term == Term::QCall) {
      const uint32_t reach = t.read_reach_of(block, e);
      const uint64_t input = reach == uint32_t(-1) ? undef : values[reach];
      e++; // past the input read : the NEXT event is the super write
      const ActionResult r = run_action(blk.call_name, input);
      values[base + e] = r.value; // the super write 's own ordinal
      e++;
    }
    // leaving : the taken edge 's copy program ( the destructed form )
    const uint32_t out_edge = path.out_edges[i];
    edge_moves(out_edge, values);
  }
  final_values = values;
}

inline void eval_ssa(const SsaTables &t, const Program &p, const Path &path,
                     std::vector<std::pair<uint32_t, uint64_t>> &prints,
                     std::vector<uint64_t> &final_values) {
  eval_core(
      t, p, path,
      /*seed_phi : the operands of the taken in-edge ( the override 's
        baked values included -- the tables ARE the adapter )*/
      [&](uint32_t block, uint32_t in_edge,
          std::vector<uint64_t> &values) {
        if (in_edge == uint32_t(-1))
          return;
        const uint32_t pred_edge = uint32_t(t.succ_to_pred[in_edge]);
        for (uintlen_t phi : t.phis_f.index_range()[block]) {
          const uint32_t reach = t.phi_operand_of(uint32_t(phi), pred_edge);
          values[t.source_count + phi] =
              (reach == uint32_t(-1)) ? 0 : values[reach];
        }
      },
      /*edge_moves : none in the SSA form ( the phis ARE the merge )*/
      [](uint32_t, std::vector<uint64_t> &) {},
      prints, final_values);
}

inline void eval_destructed(const SsaTables &t, const Program &p,
                            const Path &path,
                            const Destructed &d,
                            std::vector<std::pair<uint32_t, uint64_t>> &prints,
                            std::vector<uint64_t> &final_values) {
  eval_core(
      t, p, path,
      /*seed_phi : none ( the phis are gone -- the copies did it )*/
      [](uint32_t, uint32_t, std::vector<uint64_t> &) {},
      /*edge_moves : the taken edge 's sequential copy program ( every
        home is semantically on the edge -- from-end , split , to-head )*/
      [&](uint32_t out_edge, std::vector<uint64_t> &values) {
        if (out_edge == uint32_t(-1))
          return;
        for (const Move &m : d.edge_copies[out_edge])
          values[m.dst] =
              (m.src == uint32_t(-1)) ? 0 : values[m.src];
      },
      prints, final_values);
}

// ------------------------- eval_naive -----------------------
// the non-SSA oracle : a var -> value map , the edge-defined out
// vars assigned on the edge ( no phis , no tables -- the truth the
// two SSA-side interpreters must reproduce ) .
inline void
eval_naive(const Program &p, const Path &path,
          std::vector<std::pair<uint32_t, uint64_t>> &prints) {
  std::vector<uint64_t> vals(p.var_names.size(), 0);
  for (size_t i = 0; i < path.blocks.size(); ++i) {
    const uint32_t b = path.blocks[i];
    const Block &blk = p.blocks[b];
    auto vof = [&](uint32_t v, bool imm, uint64_t k) -> uint64_t {
      return imm ? k : vals[v];
    };
    for (size_t k = 0; k < blk.body.size(); ++k) {
      const Ins &in = blk.body[k];
      switch (in.op) {
      case Op::Const:
        vals[in.dst] = in.k;
        break;
      case Op::Copy:
        vals[in.dst] = vals[in.rhs];
        break;
      case Op::Drop:
      case Op::Init:
        vals[in.dst] = 0;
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
        vals[in.dst] =
            apply_bin(in.op, vof(in.lhs, in.lhs_imm, in.k),
                      vof(in.rhs, in.rhs_imm, in.k));
        break;
      case Op::Print:
        prints.emplace_back(uint32_t((k << 8) | b), vals[in.lhs]);
        break;
      }
    }
    if (blk.term == Term::QCall) {
      const ActionResult r = run_action(blk.call_name, vals[blk.a]);
      if (i + 1 < path.blocks.size()) {
        for (const Branch &br : blk.branches)
          if (br.target == path.blocks[i + 1])
            for (uint32_t v : br.outs)
              vals[v] = r.value;
      }
    }
  }
}

} // namespace qhi_ns
