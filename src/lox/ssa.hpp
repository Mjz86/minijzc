#pragma once
// === ssa.hpp ========================================
// THE SSA CONSTRUCTION -- the lox compiler 's ride on the String graph
// kernels ( the b8f2b92 ask : " the Lox compiler USING SSA ... the
// String graph kernels are the substrate " ) . every CFG fact below
// is a library call , nothing hand-rolled :
//
//   gns::make_basic_forest              the CFG 's succ CSR
//   gns::make_inv_bij                  the positional preds + the
//                                       succ-edge -> pred-edge bijection
//   gns::calculate_dominators_from_entry  Lengauer-Tarjan idom
//   gns::make_dominator_forest_given_dominators
//   gns::calculate_dominance_frontiers_given_dominators  the DF
//   gns::calculate_blocks_of_phis_scc_condenced  THE PHI PLACEMENT --
//       the condensed twin of ssa.hpp 's plain family ( the idfscc
//       round 's amortized caller : ONE cacon prepass per df graph ,
//       a fifo walk over the condensation dag per var row -- the
//       compiler IS the many-rows caller the verdict named )
//   gns::rename_ssa                     the Cytron dominator-tree walk
//       ( the callback engine -- this file is one adapter over it ,
//       the ssa_tables discipline : the walk exists ONCE , the tables
//       are the adapter )
//
// THE MODEL ( the minijz main tree 's own , carried over ) : the IR 's
// vregs are the " source variables " -- a def event per assignment ,
// a use event per operand occurrence , each occurrence a SITE id .
// the walk answers reaching_def[site] ( which def site a use reads )
// , and the rebuild mints SSA values as the def sites themselves :
// params are the first sites ( vreg 0 == SSA value 0 == param 0 ) ,
// each phi 's def site is [site_count , site_count + n_phis ) .
//
// POLICY ( the IR 's own two rules , applied to the pure rows -- the
// minijzc placement wrapper 's ) : a var with < 2 def blocks places
// nothing ; a block with < 2 pred slots places nothing . the rows
// answer block-major with vars ASCENDING ( the emission order ) .
//
// OUTPUT : fn.code rebuilt ( phis prepended at block heads , operands
// rewritten to SSA ids ) , fn.phis the N-ary records ( one entry per
// POSITIONAL pred slot -- no merge chains : this IR is n-ary ) ,
// fn.nslots the register count ( sites + phis ) . the destruct pass
// ( destruct.hpp ) then consumes the records .

#include "graph_lib.hpp"
#include "ir.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace mjz::lox_ns {

// the operand model : which vregs one instruction reads / defines
struct SsaSites {
  std::vector<uint32_t> use{}; // site ids , operand order ( a , b ,
                               // then the pool args of calls )
  uint32_t def{none_v};
};

inline constexpr uintlen_t ssa_none = uintlen_t(-1);

// THE PASS . returns false only on an internal assert ( never on
// the vreg an instruction DEFINES ( none_v : no vreg def )
[[nodiscard]] inline uint32_t def_of(const Ins &i) noexcept {
  switch (i.k) {
  case K::Const:
  case K::Move:
  case K::Not:
  case K::Neg:
  case K::Add: case K::Sub: case K::Mul: case K::Div:
  case K::Eq: case K::Ne: case K::Lt: case K::Le: case K::Gt: case K::Ge:
  case K::GetGlb:
  case K::MakeCell:
  case K::GetCell:
  case K::GetUv:
  case K::MakeCls:
  case K::Call:
  case K::CallM:
  case K::GetProp:
  case K::SuperGet:
  case K::MakeClass:
    return i.dst;
  default:
    return none_v; // Set* / Print / terminators / Phi
  }
}

// the vregs an instruction READS , in operand order ( a , b , pool )
[[nodiscard]] inline std::vector<uint32_t> &uses_of(Fn &fn, uint32_t i,
                                                   std::vector<uint32_t> &out) {
  const Ins &in = fn.code[i];
  out.clear();
  switch (in.k) {
  case K::Move: case K::Not: case K::Neg: case K::Print: case K::GetCell:
  case K::SetGlb: case K::GetProp:
    out.push_back(in.a);
    break;
  case K::Add: case K::Sub: case K::Mul: case K::Div:
  case K::Eq: case K::Ne: case K::Lt: case K::Le: case K::Gt: case K::Ge:
  case K::SetCell: case K::SetProp:
    out.push_back(in.a);
    out.push_back(in.b);
    break;
  case K::SetUv:
    out.push_back(in.a);
    break;
  case K::Ret:
    if (in.a != none_v)
      out.push_back(in.a);
    break;
  case K::Cbr:
    out.push_back(in.a);
    break;
  case K::MakeCell:
    out.push_back(in.a);
    break;
  case K::Call: {
    out.push_back(in.a);
    for (uint32_t j = 0; j < in.b; ++j)
      out.push_back(fn.pool[in.c][j]);
    break;
  }
  case K::CallM: {
    out.push_back(in.a);
    for (uint32_t j = 0; j < in.b; ++j)
      out.push_back(fn.pool[in.d][j]);
    break;
  }
  case K::SuperGet:
    out.push_back(in.a);
    break;
  case K::MakeClass:
    if (in.a != none_v)
      out.push_back(in.a);
    break;
  default:
    break; // Const / GetGlb / GetUv / MakeCls / Br / Phi : no vreg reads
  }
  return out;
}

// one use 's SSA id : its reaching def , or slot 0 for an unseeded
// site ( a use the walk never reached -- unreachable code , its block
// never runs )
[[nodiscard]] inline uint32_t
ssa_of(const std::vector<uint32_t> &reaching, uint32_t site) noexcept {
  const uint32_t r = site < reaching.size() ? reaching[site] : none_v;
  return r != none_v ? r : uint32_t(0);
}

// legal input -- legal input is a terminated , block-built Fn ) .
inline bool ssa_construct(Fn &fn) {
  const uint32_t nb = uint32_t(fn.blocks.size());
  if (!nb)
    return true;

  // -- 1. the CFG as the positional succ forest ( slots , dups kept
  //        by construction : the codegen canonicalizes cbr t==f )
  std::vector<std::vector<uintlen_t>> succ_rows(nb);
  for (uint32_t b = 0; b < nb; ++b) {
    const std::vector<uint32_t> s = fn.succ_of(b);
    for (uint32_t t : s)
      succ_rows[b].push_back(uintlen_t(t));
  }
  const gns::treversal_result_t<V> fs = gns::make_basic_forest<V>(succ_rows);
  auto [preds_inv, bij] = fs.make_inv_bij(nb, false);

  // -- 2. the dominator facts ( all library )
  std::vector<uintlen_t> idom{};
  gns::calculate_dominators_from_entry<V>(idom, 0, fs, preds_inv);
  const auto dom_forest =
      gns::make_dominator_forest_given_dominators<V>(idom);
  const auto df =
      gns::calculate_dominance_frontiers_given_dominators<V>(idom, preds_inv);

  // -- 3. the def blocks per var ( params are defined at the entry )
  std::vector<std::vector<uintlen_t>> defs(fn.nvars);
  for (uint32_t v = 0; v < fn.nparams; ++v)
    defs[v].push_back(0);
  {
    std::vector<uint32_t> def_site(fn.code.size(), none_v);
    for (uint32_t b = 0; b < nb; ++b)
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
        const uint32_t d = def_of(fn.code[i]);
        if (d != none_v)
          defs[d].push_back(b);
      }
  }
  for (auto &row : defs) { // dedup ( the placement wants the SET )
    std::sort(row.begin(), row.end());
    row.erase(std::unique(row.begin(), row.end()), row.end());
  }

  // -- 4. THE PLACEMENT : the condensed twin , then the two policies ,
  //        then the transpose to the block-major forest the engine eats
  const auto def_forest = gns::make_basic_forest<V>(defs);
  // the kernel 's third forest ( the unpack sites ) is REQUIRED now --
  // the lox IR has no unpack phis , so the absent seat rides the
  // secondary edgeless view ( the non-owning zero-arc CSR , no
  // allocation ) : the pre-unpack behavior byte-identical .
  const auto pure = gns::calculate_blocks_of_phis_scc_condenced<V>(
      df, def_forest, gns::make_edgeless_view_of<V>(def_forest));
  const auto pure_rows = pure.range();
  const auto pred_rows = preds_inv.range();
  std::vector<std::vector<uintlen_t>> phis_at(nb);
  for (uint32_t v = 0; v < fn.nvars; ++v) {
    if (defs[v].size() < 2) // policy : single-def vars need nothing
      continue;
    for (uintlen_t blk : pure_rows[v]) {
      const uint32_t b = uint32_t(blk);
      if (std::ranges::size(pred_rows[b]) < 2) // policy : the phi rule
        continue;
      phis_at[b].push_back(v); // rows keep v ASCENDING ( v ascends )
    }
  }
  const auto phis_forest = gns::make_basic_forest<V>(phis_at);
  const auto phi_rows = phis_forest.range();

  // -- 5. the event streams : param defs first ( block 0 ) , then every
  //        instr 's uses / def in block order . SITES are the ids .
  struct EvFace {
    uintlen_t source_index{};
    uintlen_t var_index{};
    bool reads{};
    bool writes{};
  };
  std::vector<std::vector<EvFace>> events(nb);
  std::vector<SsaSites> sites(fn.code.size());
  uint32_t site_count = 0;
  fn.cell_slots.assign(fn.nvars, none_v);
  for (uint32_t v = 0; v < fn.nparams; ++v) { // param defs at entry
    events[0].push_back(EvFace{uintlen_t(site_count), uintlen_t(v), false,
                               true});
    ++site_count;
  }
  uint32_t write_count = fn.nparams;
  {
    std::vector<uint32_t> uses;
    for (uint32_t b = 0; b < nb; ++b) {
      for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
        uses.clear();
        uses_of(fn, i, uses);
        sites[i].use.reserve(uint32_t(uses.size()));
        for (uint32_t u : uses) {
          events[b].push_back(EvFace{uintlen_t(site_count), uintlen_t(u),
                                     true, false});
          sites[i].use.push_back(site_count++);
        }
        const uint32_t d = def_of(fn.code[i]);
        if (d != none_v) {
          events[b].push_back(EvFace{uintlen_t(site_count), uintlen_t(d),
                                     false, true});
          sites[i].def = site_count++;
          ++write_count;
          if (fn.code[i].k == K::MakeCell) // the captured local 's ONE
            fn.cell_slots[d] = sites[i].def; // def is its cell 's slot
        }
      }
    }
  }

  // -- 6. THE RENAME -- the engine walks , the adapter tables fill .
  //        the tables ( the ssa_tables shape ) :
  struct PhiRec { // enumerated ( block asc , row order ) -- the same
                  // order the phis_forest rows answer
    uint32_t block{}, var{}, dst{};
    std::vector<uint32_t> in{}; // per pred SLOT : the incoming SSA id
  };
  std::vector<uint32_t> reaching_def(site_count, none_v);
  uint32_t n_phis = 0;
  for (uint32_t b = 0; b < nb; ++b)
    n_phis += uint32_t(std::ranges::size(phi_rows[b]));
  std::vector<PhiRec> recs(n_phis);
  {
    uint32_t p = 0;
    for (uint32_t b = 0; b < nb; ++b)
      for (uintlen_t v : phi_rows[b]) {
        recs[p].block = b;
        recs[p].var = uint32_t(v);
        recs[p].dst = site_count + p;
        recs[p].in.assign(uint32_t(std::ranges::size(pred_rows[b])),
                          none_v);
        ++p;
      }
  }
  std::vector<uintlen_t> scratch{};
  gns::rename_ssa<V>(
      scratch, fn.nvars, site_count, write_count, idom, dom_forest, fs,
      preds_inv, bij, phis_forest, events,
      /*set_phi_source (view , src , phi , block , reach , var)*/
      [](auto &&, uintlen_t, uintlen_t, uintlen_t, uintlen_t,
         uintlen_t) noexcept {},
      /*set_phi_slot (view , phi , bi edge , pred slot , reach , var) :
        the entry 's index in the phi 's row IS the pred slot the
        engine reports ( the positional row the bijection names )*/
      [&](auto &&, uintlen_t phi, gns::bi_edge_id_t<V>, uintlen_t slot,
          uintlen_t reach, uintlen_t) noexcept {
        recs[phi].in[slot] = reach;
      },
      /*set_read_source (view , src , event , block , reach , var)*/
      [&](auto &&, uintlen_t source, uintlen_t, uintlen_t, uintlen_t reach,
          uintlen_t) noexcept { reaching_def[source] = reach; },
      /*set_write_source (view , src , event , block , var)*/
      [](auto &&, uintlen_t, uintlen_t, uintlen_t, uintlen_t) noexcept {},
      /*observe_node_event_begin_view (view , block)*/
      [](auto &&, uintlen_t) noexcept {},
      /*observe_node_event_end_view (view , block)*/
      [](auto &&, uintlen_t) noexcept {},
      /*observe_edge_view (view , bi edge , pred slot)*/
      [](auto &&, gns::bi_edge_id_t<V>, uintlen_t) noexcept {},
      /*start_block (view , block)*/
      [](auto &&, uintlen_t) noexcept {},
      /*children_block (view , block)*/
      [](auto &&, uintlen_t) noexcept {},
      /*end_block (view , block)*/
      [](auto &&, uintlen_t) noexcept {},
      /*push_log (view , var , new , old)*/
      [](auto &&, uintlen_t, uintlen_t, uintlen_t) noexcept {},
      /*pop_log (view , var , new , old)*/
      [](auto &&, uintlen_t, uintlen_t, uintlen_t) noexcept {});

  // -- 7. THE REBUILD : phis prepended , every operand rewritten to
  //        its reaching def ( the SSA id ) , the pool args too .
  //        unreachable uses ( reaching none ) fall to a nil const --
  //        their blocks never run .
  std::vector<Ins> ncode{};
  std::vector<Blk> nblocks{};
  std::vector<uint32_t> npos{};
  ncode.reserve(fn.code.size() + n_phis);
  for (uint32_t b = 0; b < nb; ++b) {
    nblocks.push_back(Blk{uint32_t(ncode.size()), 0});
    for (uint32_t p = 0; p < recs.size(); ++p) { // this block 's phis
      if (recs[p].block != b)
        continue;
      ncode.push_back(Ins{K::Phi, recs[p].dst, 0, 0, 0, 0});
      npos.push_back(0);
    }
    for (uint32_t i = fn.blocks[b].begin; i < fn.blocks[b].end; ++i) {
      Ins ni = fn.code[i];
      const SsaSites &st = sites[i];
      // rewrite the operand SLOTS by kind : a / b for the plain shapes
      // ( Call / CallM keep b = argc -- their args live in the pool )
      const bool callish = ni.k == K::Call || ni.k == K::CallM;
      if (!callish) {
        if (st.use.size() >= 1)
          ni.a = ssa_of(reaching_def, st.use[0]);
        if (st.use.size() >= 2)
          ni.b = ssa_of(reaching_def, st.use[1]);
      } else {
        ni.a = st.use.size() >= 1 ? ssa_of(reaching_def, st.use[0]) : 0;
        // the pool args ( use[1 ..] in order ) : rewire the pool copy
        std::vector<uint32_t> &pr =
            fn.pool[ni.k == K::Call ? ni.c : ni.d];
        for (uint32_t j = 1; j < st.use.size(); ++j)
          pr[j - 1] = ssa_of(reaching_def, st.use[j]);
      }
      if (st.def != none_v)
        ni.dst = st.def; // the def site IS the SSA id
      ncode.push_back(ni);
      npos.push_back(fn.srcpos[i]);
    }
    nblocks.back().end = uint32_t(ncode.size());
  }
  fn.code = std::move(ncode);
  fn.blocks = std::move(nblocks);
  fn.srcpos = std::move(npos);
  fn.phis.clear();
  for (const PhiRec &r : recs)
    fn.phis.push_back(Fn::PhiT{r.block, r.var, r.dst, r.in});
  fn.nslots = site_count + n_phis;
  return true;
}

} // namespace mjz::lox_ns
