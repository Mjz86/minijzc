// === main.cpp =============================================
// the qhi driver : THE TUI ( the default mode -- an easy REPL ) , the
// deterministic tests ( --test : the IR , --ltest : the lang ) , the
// fuzzers ( --fuzz / --lfuzz ) , and the one-shot runners ( a .qhi
// file = the IR text form , a .ql file = the lang ) .
//
//   ./build/qhi                     -- the REPL ( :help inside )
//   ./build/qhi --test              -- the IR 's deterministic checks
//   ./build/qhi --ltest             -- the lang 's deterministic checks
//   ./build/qhi --fuzz 200          -- 200 random IR programs x 3 oracles
//   ./build/qhi --lfuzz 200         -- 200 random LANG programs x the
//                                     oracles + the qualifier gate
//   ./build/qhi tests/qhi_demo.qhi  -- run an IR program file
//   ./build/qhi tests/lang_demo.ql  -- run a LANG program file

#include "../qhi/interp.hpp"
#include "../qhi/ir.hpp"
#include "../qhi/lang.hpp"
#include "../qhi/ssa.hpp"
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace qhi_ns;

static int g_checks = 0;
static int g_fails = 0;
#define QHI_CHECK(cond)                                                        \
  do {                                                                         \
    ++g_checks;                                                                \
    if (!(cond)) {                                                              \
      ++g_fails;                                                               \
      std::printf("FAIL %s : %d\n", #cond, __LINE__);                            \
    }                                                                          \
  } while (0)

// ------------------------------------------------------------------
// the pipeline : build + the three interpreters over every feasible
// path + the two oracles ( SSA == destructed , naive == SSA )
struct RunResult {
  bool ok{};
  std::string err{};
  SsaTables t;
  Destructed d;
  std::vector<Path> paths;
  std::vector<std::vector<std::pair<uint32_t, uint64_t>>> prints_ssa;
};

static RunResult run_pipeline(const Program &p) {
  RunResult r{};
  if (p.blocks.empty()) {
    r.err = "empty program";
    return r;
  }
  r.ok = true;
  build_ssa(p, r.t);
  r.d = destruct(r.t);
  enum_paths(p, r.paths);
  for (Path &path : r.paths)
    resolve_edges(r.t, p, path);
  for (const Path &path : r.paths) {
    std::vector<std::pair<uint32_t, uint64_t>> ps, pd, pn;
    std::vector<uint64_t> vs, vd;
    eval_ssa(r.t, p, path, ps, vs);
    eval_destructed(r.t, p, path, r.d, pd, vd);
    eval_naive(p, path, pn);
    r.prints_ssa.push_back(ps);
    QHI_CHECK(ps.size() == pd.size());
    for (size_t k = 0; k < ps.size() && k < pd.size(); ++k)
      QHI_CHECK(ps[k].second == pd[k].second);
    QHI_CHECK(pn.size() == ps.size());
    for (size_t k = 0; k < pn.size() && k < ps.size(); ++k)
      QHI_CHECK(pn[k].second == ps[k].second);
  }
  return r;
}

// ------------------------------------------------------------------
// THE TESTS : the mid-session example ( the superposition call ) +
// the qualifier face + the placement shapes
static Program build_lines(const std::vector<std::string> &lines,
                          std::string &err_out) {
  Program p{};
  ParseError err{};
  for (const std::string &l : lines) {
    LineParsed out{};
    if (!parse_line(l, 0, p, out, err)) {
      err_out = err.msg + " ( col " + std::to_string(err.col) + " )";
      break;
    }
  }
  return p;
}

static int run_tests() {
  std::printf("== the qhi tests ==\n");
  // -- the mid-session example : the throwing call , the per-edge
  //    unpacks , the merge . x = 7 ; may_throw ( 7 ) is normal ( 8 ) ;
  //    z = 9 ; the prints : 9 then 7 ( the throw path is infeasible
  //    with x = 7 ) .
  {
    std::string err{};
    Program p = build_lines(
        {"b0: x = 7",
         "b0: br -> 1",
         "b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]",
         "b2: z = y + 1",
         "b2: print z",
         "b2: br -> 4",
         "b3: print x",
         "b3: br -> 4",
         "b4: print x",
         "b4: ret"},
        err);
    QHI_CHECK(err.empty());
    RunResult r = run_pipeline(p);
    QHI_CHECK(r.ok);
    QHI_CHECK(r.paths.size() == 1);
    QHI_CHECK(r.prints_ssa.size() == 1);
    if (r.prints_ssa.size() == 1) {
      QHI_CHECK(r.prints_ssa[0].size() == 2);
      if (r.prints_ssa[0].size() == 2) {
        QHI_CHECK(r.prints_ssa[0][0].second == 9);
        QHI_CHECK(r.prints_ssa[0][1].second == 7);
      }
    }
    // THE PLACEMENT : the unpack homes forced in ( the u U term ) --
    // y at b2 , e at b3 ( one-arg dummy phis at single-pred blocks no
    // idf ever reaches ) , the merges at b4 ride the walk . total
    // phis : b2 : y , b3 : e , b4 : { y , e , z } = 5 .
    QHI_CHECK(r.t.recs.size() == 5);
    std::map<std::pair<uint32_t, uint32_t>, int> at{};
    for (uint32_t b = 0; b < r.t.phis_f.node_count(); ++b)
      for (uintlen_t phi : r.t.phis_f.index_range()[b])
        at[{b, r.t.phi_var(uint32_t(phi))}]++;
    const uint32_t y = p.var_ids.at("y"), e = p.var_ids.at("e"),
                   z = p.var_ids.at("z");
    QHI_CHECK((at[{2, y}] == 1));
    QHI_CHECK((at[{3, e}] == 1));
    QHI_CHECK((at[{4, y}] == 1));
    QHI_CHECK((at[{4, e}] == 1));
    QHI_CHECK((at[{4, z}] == 1));
    QHI_CHECK((at.count({0, y}) == 0));
    // THE UNPACK PHIS ARE MARKED ( the filter 's own input )
    uint32_t unpacks = 0;
    for (const PhiRec &rec : r.t.recs)
      unpacks += rec.unpack ? 1 : 0;
    QHI_CHECK(unpacks == 2); // y@b2 , e@b3
    // THE SLOT OVERRIDE : the unpack phi 's defining-edge operand IS
    // the SUPERVAR 's source ( the edge value , not the reach ) . the
    // super write is b1 's last event ( src 2 ) .
    const uint32_t p0 = 0; // y@b2 -- the first phi in block-major order
    uint32_t b1_to_b2_pred = uint32_t(-1);
    for (uintlen_t pe : r.t.preds_f.index_range()[2])
      if (r.t.preds_f.edges[pe] == 1)
        b1_to_b2_pred = uint32_t(pe);
    QHI_CHECK(b1_to_b2_pred != uint32_t(-1));
    QHI_CHECK(r.t.phi_operand_of(p0, b1_to_b2_pred) == 2);
    // THE CHAIN : the merge phi y@b4 's operand on the b2 edge is
    // the UNPACK PHI 's own source ( 8 + p0 ) .
    uint32_t p2 = 2; // y@b4 -- the first phi of b4 's row
    uint32_t b2_to_b4_pred = uint32_t(-1);
    for (uintlen_t pe : r.t.preds_f.index_range()[4])
      if (r.t.preds_f.edges[pe] == 2)
        b2_to_b4_pred = uint32_t(pe);
    QHI_CHECK(b2_to_b4_pred != uint32_t(-1));
    QHI_CHECK(r.t.phi_operand_of(p2, b2_to_b4_pred) == 8 + p0);
    // THE QUALIFIER FACE : the operand reports ( y@b4 on the throw
    // edge , e@b4 on the normal edge , z@b4 on the throw edge ) + the
    // ordinary entry reports ( b4 's three ) -- the unpack entries (
    // y@b2 , e@b3 ) are FILTERED ( the edge-defined vars are closed ) .
    const std::vector<QualReport> reports = qualifier_reports(r.t);
    QHI_CHECK(reports.size() == 6);
    uint32_t operand_reports = 0, entry_reports = 0;
    for (const QualReport &qr : reports)
      qr.kind == 1 ? operand_reports++ : entry_reports++;
    QHI_CHECK(operand_reports == 3);
    QHI_CHECK(entry_reports == 3);
    // THE DESTRUCT 'S TO-HEAD : the unpack edges ( b1->b2 , b1->b3 )
    // are fan-out sources into single-pred targets -- the kernel 's
    // critical gate is SILENT ( no splits ) and the homes are the
    // TO-HEAD placement ( home == 2 ) .
    QHI_CHECK(r.d.split_ids.empty());
    uint32_t se_b1_b2 = uint32_t(r.t.succs_f.basic_index_range()[1].i + 0);
    uint32_t se_b1_b3 = uint32_t(r.t.succs_f.basic_index_range()[1].i + 1);
    QHI_CHECK(r.d.edge_copies[se_b1_b2].size() == 1);
    QHI_CHECK(r.d.edge_copies[se_b1_b3].size() == 1);
    QHI_CHECK(r.d.home[se_b1_b2] == 2);
    QHI_CHECK(r.d.home[se_b1_b3] == 2);
    QHI_CHECK(r.d.edge_copies[se_b1_b2][0].src == 2); // the SUPER 's source
  }
  // -- the throw path : x = 95 makes may_throw throw ( value 95 ) ,
  //    the e side prints .
  {
    std::string err{};
    Program p = build_lines(
        {"b0: x = 95",
         "b0: br -> 1",
         "b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]",
         "b2: z = y + 1",
         "b2: print z",
         "b2: br -> 4",
         "b3: w = e + 1",
         "b3: print w",
         "b3: br -> 4",
         "b4: ret"},
        err);
    QHI_CHECK(err.empty());
    RunResult r = run_pipeline(p);
    QHI_CHECK(r.paths.size() == 1);
    QHI_CHECK(r.prints_ssa.size() == 1);
    if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 1)
      QHI_CHECK(r.prints_ssa[0][0].second == 96); // e = 95 , w = 96
  }
  // -- BOTH edges of ONE call : the loop carries x across the
  //    boundary ( 90 ) -- the first pass is normal ( y = 46 , printed )
  //    , the loop 's second pass throws ( e = 90 , printed ) . the
  //    same unpack vars re-defined per iteration ( the loop-carried
  //    unpack : the operand is the SECOND call 's super source ) .
  {
    std::string err{};
    Program p = build_lines(
        {"b0: x = 45",
         "b0: br -> 1",
         "b1: s* = call may_throw(x) [ normal -> 2 ( y ) , throw -> 3 ( e ) ]",
         "b2: print y",
         "b2: x = x + 45",
         "b2: br -> 1",
         "b3: print e",
         "b3: ret"},
        err);
    QHI_CHECK(err.empty());
    RunResult r = run_pipeline(p);
    QHI_CHECK(r.paths.size() == 1);
    if (r.paths.size() == 1) {
      QHI_CHECK(r.prints_ssa[0].size() == 2);
      if (r.prints_ssa[0].size() == 2) {
        QHI_CHECK(r.prints_ssa[0][0].second == 46);
        QHI_CHECK(r.prints_ssa[0][1].second == 90);
      }
    }
  }
  // -- the parse errors carry their columns
  {
    Program p{};
    ParseError err{};
    LineParsed out{};
    QHI_CHECK(!parse_line("b0: br ->", 3, p, out, err));
    QHI_CHECK(err.line == 3);
    QHI_CHECK(!parse_line("b0: q = call nope ( x ) [ normal -> 1 ( ) ]", 7, p,
                          out, err));
    QHI_CHECK(err.col > 0);
  }
  std::printf("the tests : %d checks , %d fails\n", g_checks, g_fails);
  return g_fails == 0 ? 0 : 1;
}

// ------------------------------------------------------------------
// THE FUZZ : random programs , the three interpreters must agree on
// every feasible path ( the SSA==destructed + naive==SSA oracles ride
// run_pipeline itself )
static Program random_program(std::mt19937_64 &rng, uint32_t &nv) {
  Program p{};
  const uint32_t nb = 1 + uint32_t(rng() % 7);
  nv = 3 + uint32_t(rng() % 4);
  for (uint32_t v = 0; v < nv; ++v)
    p.var_of("v" + std::to_string(v));
  const auto rv = [&]() { return uint32_t(rng() % nv); };
  while (p.blocks.size() < nb)
    p.blocks.emplace_back();
  const uint32_t super_pool = nv + 4;
  for (uint32_t b = 0; b < nb; ++b) {
    Block &blk = p.blocks[b];
    const uint32_t ni = uint32_t(rng() % 4);
    for (uint32_t i = 0; i < ni; ++i) {
      Ins in{};
      const uint32_t kind = uint32_t(rng() % 8);
      in.dst = rv();
      if (kind < 3) {
        in.op = Op::Const;
        in.k = rng() % 97;
      } else if (kind < 5) {
        in.op = Op::Copy;
        in.rhs = rv();
      } else if (kind < 7) {
        in.op = Op::Add;
        in.lhs = rv();
        in.lhs_imm = (rng() % 3) == 0;
        in.k = rng() % 13;
        in.rhs = rv();
        in.rhs_imm = !in.lhs_imm && (rng() % 3) == 0;
      } else {
        in.op = Op::Print;
        in.lhs = rv();
      }
      blk.body.push_back(in);
    }
    const uint32_t tk = uint32_t(rng() % 10);
    const auto rt = [&]() { return uint32_t(rng() % nb); };
    if (tk < 2) {
      blk.term = Term::Ret;
    } else if (tk < 5) {
      blk.term = Term::Br;
      blk.branches.assign(1, Branch{rt(), {}});
    } else if (tk < 8) {
      blk.term = Term::Cbr;
      blk.a = rv();
      blk.branches.assign({Branch{rt(), {}}, Branch{rt(), {}}});
    } else {
      blk.term = Term::QCall;
      blk.a = rv();
      blk.call_name = (rng() % 2) ? "may_throw" : "add_or";
      blk.super_var = p.var_of("s*" + std::to_string(b));
      Branch bn{rt(), {}};
      Branch bt{rt(), {}};
      const uint32_t on = uint32_t(rng() % 3);
      for (uint32_t k = 0; k < on; ++k)
        bn.outs.push_back(rv());
      const uint32_t ot = uint32_t(rng() % 3);
      for (uint32_t k = 0; k < ot; ++k)
        bt.outs.push_back(rv());
      blk.branches.assign({bn, bt});
    }
  }
  return p;
}

static int run_fuzz(uint32_t iters, uint64_t seed_base) {
  std::printf("== the qhi fuzz : %u programs ==\n", iters);
  std::mt19937_64 rng{seed_base};
  for (uint32_t it = 0; it < iters; ++it) {
    uint32_t nv = 0;
    Program p = random_program(rng, nv);
    run_pipeline(p);
    if (g_fails) {
      std::printf("the fuzz FAILED on program %u ( seed base %llu )\n", it,
                  (unsigned long long)seed_base);
      return 1;
    }
  }
  std::printf("the fuzz : %d checks , %d fails\n", g_checks, g_fails);
  return g_fails == 0 ? 0 : 1;
}

// ------------------------------------------------------------------
// THE LANG -- the pipeline + the deterministic tests + the fuzzer
static RunResult run_lang_pipeline(const LangCompile &c) {
  RunResult r{};
  if (!c.ok || c.p.blocks.empty()) {
    r.err = "the program did not compile";
    return r;
  }
  r.ok = true;
  build_ssa(c.p, r.t);
  r.d = destruct(r.t);
  enum_paths(c.p, r.paths);
  for (Path &path : r.paths)
    resolve_edges(r.t, c.p, path);
  for (const Path &path : r.paths) {
    std::vector<std::pair<uint32_t, uint64_t>> ps, pd, pn;
    std::vector<uint64_t> vs, vd;
    eval_ssa(r.t, c.p, path, ps, vs);
    eval_destructed(r.t, c.p, path, r.d, pd, vd);
    eval_naive(c.p, path, pn);
    r.prints_ssa.push_back(ps);
    QHI_CHECK(ps.size() == pd.size());
    for (size_t k = 0; k < ps.size() && k < pd.size(); ++k)
      QHI_CHECK(ps[k].second == pd[k].second);
    QHI_CHECK(pn.size() == ps.size());
    for (size_t k = 0; k < pn.size() && k < ps.size(); ++k)
      QHI_CHECK(pn[k].second == ps[k].second);
  }
  return r;
}

// the two-views gate : the lowering 's state walk accepted it , the
// SSA qualifier face must agree ( zero validity errors -- the cleanup
// chains ' drops included , they are Drop reads the check sees ) .
static void check_lang_valid(const LangCompile &c, const RunResult &r) {
  const std::vector<QualReport> errs = qualifier_errors(r.t, c.p);
  if (!errs.empty()) {
    QHI_CHECK(errs.empty());
    for (const QualReport &qr : errs)
      std::printf("  ( lang-qualifier disagreement ) kind=%u var=%s\n",
                  qr.kind, c.p.name_of(qr.var).c_str());
  }
}

static int run_ltests() {
  std::printf("== the qhi lang tests ==\n");
  // T1 : the mid-session example in the lang -- x = 7 through
  // may_throw 's normal edge ( y = 8 , z = 9 ) , the merge prints x .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var x = 7\n"
        "  var y = may_throw(x) catch e { print e  return }\n"
        "  print y + 1\n"
        "  print x\n"
        "}\n");
    QHI_CHECK(c.ok);
    if (!c.ok)
      std::printf("  T1 compile : %s\n", c.err.msg.c_str());
    else {
      RunResult r = run_lang_pipeline(c);
      QHI_CHECK(r.paths.size() == 1);
      QHI_CHECK(r.prints_ssa.size() == 1);
      if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 2) {
        QHI_CHECK(r.prints_ssa[0][0].second == 9);
        QHI_CHECK(r.prints_ssa[0][1].second == 7);
      } else
        QHI_CHECK(r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 2);
      QHI_CHECK(r.t.recs.size() == 2); // the y + e unpacks
      check_lang_valid(c, r);
    }
  }
  // T2 : the throw path -- x = 95 , the catch prints the edge value .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var x = 95\n"
        "  var y = may_throw(x) catch e { print e  return }\n"
        "  print y\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1)
      QHI_CHECK(r.prints_ssa[0].size() == 1 &&
                r.prints_ssa[0][0].second == 95);
    check_lang_valid(c, r);
  }
  // T3 : the uncaught throw -- the cleanup chain runs ( drop a ) and
  // the path unwinds out of main ( the uncaught-throw exit ) .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var a = 1\n"
        "  var b = may_throw(95)\n"
        "  print b\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    QHI_CHECK(r.paths.size() == 1 &&
              path_unwinds(c.p, r.paths[0])); // never reaches the print
    QHI_CHECK(c.info.cleanup.size() == 1);    // drop a -> the exit
    if (c.info.cleanup.size() == 1) {
      QHI_CHECK(c.p.blocks[c.info.cleanup[0].block].body.size() == 1);
      QHI_CHECK(c.p.blocks[c.info.cleanup[0].block]
                    .body[0]
                    .op == Op::Drop);
      QHI_CHECK(c.info.cleanup[0].parent == c.p.unwind_exit);
    }
    check_lang_valid(c, r);
  }
  // T4 : the propagating user fn -- the cleanup chain = f 's local +
  // the caller 's inout var ( the contract ) , the root = the exit .
  {
    LangCompile c = compile_lang(
        "fn f(a, inout b) {\n"
        "  var z = 9\n"
        "  var t = may_throw(a)\n"
        "  return t\n"
        "}\n"
        "fn main() {\n"
        "  var y = 5\n"
        "  var r = f(95, y)\n"
        "  print r\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    QHI_CHECK(r.paths.size() == 1 && path_unwinds(c.p, r.paths[0]));
    QHI_CHECK(c.info.cleanup.size() == 2); // z ( f 's local ) then y
    if (c.info.cleanup.size() == 2) {
      // the chain : head drops z -> the node dropping y -> the exit
      uint32_t head = uint32_t(-1), ynode = uint32_t(-1);
      for (const CleanupNode &n : c.info.cleanup)
        if (n.parent == c.p.unwind_exit)
          ynode = n.block;
      QHI_CHECK(ynode != uint32_t(-1));
      QHI_CHECK(c.p.var_ids.count("y") == 1);
      if (c.p.var_ids.count("y") == 1)
        QHI_CHECK(c.p.blocks[ynode].body[0].dst == c.p.var_ids.at("y"));
      for (const CleanupNode &n : c.info.cleanup)
        if (n.block != ynode)
          head = n.block;
      QHI_CHECK(head != uint32_t(-1));
      QHI_CHECK(c.p.blocks[head].body[0].op == Op::Drop);
      // the head drops f 's local z ( the scoped name z@f/... ) ,
      // its parent = the y node
      QHI_CHECK(c.p.name_of(c.p.blocks[head].body[0].dst)
                    .rfind("z", 0) == 0);
      QHI_CHECK(r.paths.size() == 1);
      // the print never ran
      QHI_CHECK(r.prints_ssa.size() == 1 && r.prints_ssa[0].empty());
    }
    check_lang_valid(c, r);
  }
  // T5 : the inout normal path -- the copy-back ( y = 88 ) + the
  // return value ( r = 5 ) .
  {
    LangCompile c = compile_lang(
        "fn f(a, inout b) {\n"
        "  b = b + 85\n"
        "  var t = may_throw(a)\n"
        "  return t + 1\n"
        "}\n"
        "fn main() {\n"
        "  var y = 3\n"
        "  var r = f(y, y) catch e { init(y)  print e  return }\n"
        "  print r\n"
        "  print y\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 2) {
      QHI_CHECK(r.prints_ssa[0][0].second == 5);  // r
      QHI_CHECK(r.prints_ssa[0][1].second == 88); // y after the copy-back
    } else
      QHI_CHECK(false);
    check_lang_valid(c, r);
  }
  // T6 : the inout THROW CONTRACT -- a = 95 throws inside f : the
  // catch 's top drops y ( the real drop ) , e = 95 ( the origin 's
  // super through the f-call 's catch ) , init(y) legal in the arm .
  {
    LangCompile c = compile_lang(
        "fn f(a, inout b) {\n"
        "  b = b + 85\n"
        "  var t = may_throw(a)\n"
        "  return t + 1\n"
        "}\n"
        "fn main() {\n"
        "  var y = 5\n"
        "  var r = f(95, y) catch e { init(y)  print e  return }\n"
        "  print r\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1)
      QHI_CHECK(r.prints_ssa[0].size() == 1 &&
                r.prints_ssa[0][0].second == 95); // e , r never printed
    check_lang_valid(c, r);
  }
  // T7 : THE DOMINANCE-BASED CLEANUP MERGE -- two unwinding calls in
  // the two if arms : the shared a ( initialized before both ) drops
  // ONCE in a shared block ( children = 2 ) , the branch locals drop
  // in their own heads .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var a = 1\n"
        "  if a < 5 {\n"
        "    var u = 2\n"
        "    var q = may_throw(u)\n"
        "    print q\n"
        "  } else {\n"
        "    var v = 3\n"
        "    var w = may_throw(v)\n"
        "    print w\n"
        "  }\n"
        "  print a\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1); // u = 2 : the then path ( no throw )
    QHI_CHECK(c.info.cleanup.size() == 3);
    if (c.info.cleanup.size() == 3) {
      uint32_t shared = 0;
      for (const CleanupNode &n : c.info.cleanup)
        if (n.children >= 2)
          shared++;
      QHI_CHECK(shared == 1); // the a node , merged
      for (const CleanupNode &n : c.info.cleanup)
        if (n.children >= 2)
          QHI_CHECK(c.p.blocks[n.block].body[0].dst ==
                    c.p.var_ids.at("a"));
      // the normal path prints the then arm ( q = 3 ) + a
      if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 2) {
        QHI_CHECK(r.prints_ssa[0][0].second == 3);
        QHI_CHECK(r.prints_ssa[0][1].second == 1);
      } else
        QHI_CHECK(false);
    }
    check_lang_valid(c, r);
  }
  // T8 : the use / drop / init cycle ( the spec 's per-expression
  // qualifiers ) -- x = 7 , drop , init ( the value 0 ) , x = x + 1 .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var x = 7\n"
        "  drop(x)\n"
        "  init(x)\n"
        "  x = x + 1\n"
        "  print x\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1)
      QHI_CHECK(r.prints_ssa[0].size() == 1 &&
                r.prints_ssa[0][0].second == 1);
    check_lang_valid(c, r);
  }
  // T9 : the loop -- the fixpoint head state , the loop-carried phis .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var i = 0\n"
        "  while i < 3 {\n"
        "    print i\n"
        "    i = i + 1\n"
        "  }\n"
        "  print i\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 4) {
      QHI_CHECK(r.prints_ssa[0][0].second == 0);
      QHI_CHECK(r.prints_ssa[0][1].second == 1);
      QHI_CHECK(r.prints_ssa[0][2].second == 2);
      QHI_CHECK(r.prints_ssa[0][3].second == 3);
    } else
      QHI_CHECK(false);
    check_lang_valid(c, r);
  }
  // T10 : the loop-carried unpack -- the throw fires INSIDE the loop
  // and the arm returns ( the print of e = 90 ) .
  {
    LangCompile c = compile_lang(
        "fn main() {\n"
        "  var x = 88\n"
        "  while x < 91 {\n"
        "    print x\n"
        "    x = may_throw(x) catch e { print e  return }\n"
        "  }\n"
        "  print x\n"
        "}\n");
    QHI_CHECK(c.ok);
    RunResult r = run_lang_pipeline(c);
    QHI_CHECK(r.paths.size() == 1);
    if (r.prints_ssa.size() == 1 && r.prints_ssa[0].size() == 4) {
      QHI_CHECK(r.prints_ssa[0][0].second == 88);
      QHI_CHECK(r.prints_ssa[0][1].second == 89);
      QHI_CHECK(r.prints_ssa[0][2].second == 90);
      QHI_CHECK(r.prints_ssa[0][3].second == 90); // e , x stopped at 90
    } else
      QHI_CHECK(false);
    check_lang_valid(c, r);
  }
  // T11 : the reject faces ( the two views agree on the rejections )
  {
    const char *bad[] = {
        // the maybe read ( the catch arm falls through )
        "fn main() {\n var y = 7\n var z = may_throw(y) catch e { }\n "
        "print z\n}\n",
        // init on init
        "fn main() {\n var x = 7\n init(x)\n}\n",
        // drop on the uninit
        "fn main() {\n var x = 7\n drop(x)\n drop(x)\n}\n",
        // the drop then the read ( the maybe )
        "fn main() {\n var x = 7\n if x < 9 { drop(x) }\n print x\n}\n",
        // the unknown variable
        "fn main() {\n print qq\n}\n",
        // recursion
        "fn f(n) {\n return f(n - 1)\n}\nfn main() {\n print f(3)\n}\n",
        // the inout aliasing
        "fn f(inout a, inout b) {\n a = a + 1\n}\nfn main() {\n var y = "
        "1\n f(inout y, inout y)\n}\n",
        // the inout + in conflict
        "fn f(inout a, b) {\n a = b\n}\nfn main() {\n var y = 1\n f(inout "
        "y, y)\n}\n",
        // drop on a parameter ( the v1 rule )
        "fn f(inout a) {\n drop(a)\n}\nfn main() {\n var y = 1\n f(y)\n}\n",
        // main returns a value
        "fn main() {\n return 7\n}\n",
        // the arity
        "fn f(a, b) {\n return a\n}\nfn main() {\n var r = f(1)\n}\n",
        // the value fn 's fall-through
        "fn f(a) {\n if a < 5 {\n return 1\n }\n}\nfn main() {\n var r = "
        "f(1)\n}\n",
        // the void fn used as a value
        "fn f(a) {\n print a\n}\nfn main() {\n var r = f(1)\n}\n",
        // the builtin redefinition
        "fn may_throw(x) {\n return x\n}\nfn main() {\n print 1\n}\n",
        // var on an initialized var ( the fresh-init rule )
        "fn main() {\n var x = 1\n var x = 2\n}\n",
        // the catch on a non-call
        "fn main() {\n var x = 5\n x = x + 1 catch e { }\n}\n",
    };
    for (const char *src : bad) {
      LangCompile c = compile_lang(src);
      if (c.ok) {
        std::printf("  ( a reject case compiled ) : %.40s...\n", src);
        QHI_CHECK(!c.ok);
      }
      QHI_CHECK(!c.err.msg.empty());
    }
  }
  std::printf("the lang tests : %d checks , %d fails\n", g_checks, g_fails);
  return g_fails == 0 ? 0 : 1;
}

// ------------------------------------------------------------------
// THE LANG FUZZ : random VALID programs ( the generator tracks the
// qualifier state itself -- the same rules the lowering walks ) ->
// compile ok , the SSA qualifier gate CLEAN ( the two views agree ) ,
// the three interpreters agree on every feasible path . plus a set
// of deliberately-broken programs ( the valid one + a violation )
// that must NOT compile .
struct LangGen {
  // the name pools ARE the state : must_names = the vars initialized
  // on every path ( the pickable ones ) , uninit_names = the declared
  // but definitely-uninitialized ( the init-able ones ) . everything
  // else ( the merged-out maybes ) is never picked -- the same rules
  // the lowering walks .
  std::mt19937_64 &rng;
  std::string src{};
  int var_n{};
  std::vector<std::string> must_names{};
  std::vector<std::string> uninit_names{};
  std::vector<std::string> no_drop{}; // the params ( drop/init barred )
  uint32_t depth{};

  explicit LangGen(std::mt19937_64 &r) : rng(r) {}

  uint32_t r9(uint32_t m) { return uint32_t(rng() % m); }
  std::string fresh() { return "v" + std::to_string(var_n++); }

  std::string pick_must() {
    if (must_names.empty())
      return "";
    return must_names[r9(uint32_t(must_names.size()))];
  }

  // a small expression over the must-vars + the literals
  std::string expr(uint32_t depth_left = 2) {
    if (depth_left == 0 || must_names.empty() || r9(4) == 0)
      return std::to_string(r9(20));
    const std::string &a = pick_must();
    if (r9(3) == 0)
      return a;
    const std::string op = r9(2) ? "+" : "*";
    return a + " " + op + " " + expr(depth_left - 1);
  }

  void gen_stmts(int count, bool allow_return);
  void gen_if(bool allow_return);
  void gen_while();
  void gen_try(bool allow_return);




};


inline   void LangGen::gen_if(bool allow_return) {
    const std::string c = expr(1);
    src += "if " + c + " < 10 {\n";
    const auto save_must = must_names, save_uninit = uninit_names;
    gen_stmts(int(1 + r9(3)), allow_return);
    const auto a_must = must_names, a_uninit = uninit_names;
    must_names = save_must;
    uninit_names = save_uninit;
    src += "} else {\n";
    gen_stmts(int(1 + r9(3)), allow_return);
    // the merge : must = the intersection , uninit = the
    // intersection , the rest = maybe ( never picked again ) .
    std::vector<std::string> m{}, u{};
    for (const std::string &n : a_must)
      if (std::find(must_names.begin(), must_names.end(), n) !=
          must_names.end())
        m.push_back(n);
    for (const std::string &n : a_uninit)
      if (std::find(uninit_names.begin(), uninit_names.end(), n) !=
          uninit_names.end())
        u.push_back(n);
    must_names = m;
    uninit_names = u;
    src += "}\n";
  }
inline   void LangGen::gen_while() {
    // the constrained loop : a fresh counter , the body only assigns
    // ( the qualifier state unchanged ) -- the fixpoint stays trivial .
    const std::string i = fresh();
    src += "var " + i + " = 0\n";
    must_names.push_back(i);
    src += "while " + i + " < " + std::to_string(1 + r9(2)) + " {\n";
    src += "  " + i + " = " + i + " + 1\n";
    if (!must_names.empty())
      src += "  print " + pick_must() + "\n";
    src += "}\n";
  }
inline   void LangGen::gen_try(bool allow_return) {
    const bool with_catch = r9(2) == 0;
    const std::string arg = expr(1);
    const std::string n = fresh();
    if (with_catch) {
      const bool arm_returns = allow_return && r9(3) == 0;
      src += "var " + n + " = may_throw(" + arg + ") catch e {\n";
      src += "  print e\n";
      if (arm_returns)
        src += "  return\n";
      src += "}\n";
      // the arm fell through : the receptacle is MAYBE ( init on the
      // normal edge only ) -- never picked again . the arm returned :
      // the after-state = the normal path 's ( the receptacle must ) .
      if (arm_returns)
        must_names.push_back(n);
    } else {
      // the no-catch call : the throw path unwinds OUT ( it never
      // reaches the code after ) -- the after-state = the normal
      // path 's state + the receptacle .
      src += "var " + n + " = add_or(" + arg + ")\n";
      must_names.push_back(n);
    }
  }
inline   void LangGen::gen_stmts(int count, bool allow_return) {
    for (int k = 0; k < count; ++k) {
      switch (r9(9)) {
      case 0: { // var
        const std::string n = fresh();
        src += "var " + n + " = " + expr(2) + "\n";
        must_names.push_back(n);
        break;
      }
      case 1: { // assign
        const std::string n = pick_must();
        if (n.empty())
          src += "print 0\n";
        else
          src += n + " = " + expr(2) + "\n";
        break;
      }
      case 2: { // drop -> the uninit pool ( the params barred )
        std::string n = pick_must();
        for (int tries = 0; tries < 6; ++tries) {
          if (n.empty() ||
              std::find(no_drop.begin(), no_drop.end(), n) == no_drop.end())
            break;
          n = pick_must();
        }
        if (n.empty() ||
            std::find(no_drop.begin(), no_drop.end(), n) != no_drop.end()) {
          src += "print 1\n";
          break;
        }
        src += "drop(" + n + ")\n";
        must_names.erase(std::find(must_names.begin(), must_names.end(), n));
        uninit_names.push_back(n);
        break;
      }
      case 3: { // init -> back to must
        if (uninit_names.empty()) {
          src += "print 2\n";
          break;
        }
        const std::string n =
            uninit_names[r9(uint32_t(uninit_names.size()))];
        src += "init(" + n + ")\n";
        uninit_names.erase(
            std::find(uninit_names.begin(), uninit_names.end(), n));
        must_names.push_back(n);
        break;
      }
      case 4:
        src += "print " + expr(2) + "\n";
        break;
      case 5:
        gen_while();
        break;
      case 6:
        gen_try(allow_return);
        break;
      default:
        if (depth < 2) {
          depth++;
          gen_if(allow_return);
          depth--;
        } else
          src += "print " + expr(1) + "\n";
        break;
      }
    }
  }

struct GenProg {
  std::string src{};
  std::vector<std::string> must{};
};

static GenProg gen_lang_program(std::mt19937_64 &rng) {
  LangGen g(rng);
  // THE USER FNS : 0-2 of them , each with a by-value param + an
  // optional inout param , a body from the same generator ( the
  // builtins only -- the call graph stays a DAG by construction ) ,
  // an uncaught may_throw ( the propagation ) and the void
  // fall-through . the params ride no_drop ( drop/init barred ) .
  const uint32_t nfns = g.r9(3); // 0 , 1 or 2
  std::vector<std::pair<std::string, bool>> fn_list{}; // ( name , inout )
  for (uint32_t k = 0; k < nfns; ++k) {
    const std::string fname = "fn" + std::to_string(k);
    const std::string p = "p" + std::to_string(k);
    const std::string q = "q" + std::to_string(k);
    const bool has_inout = g.r9(2) == 0;
    g.src += "fn " + fname + "(" + p;
    if (has_inout)
      g.src += ", inout " + q;
    g.src += ") {\n";
    const auto save_must = g.must_names, save_uninit = g.uninit_names;
    const auto save_nodrop = g.no_drop;
    g.must_names.assign(1, p);
    if (has_inout) {
      g.must_names.push_back(q);
      g.no_drop.push_back(q);
    }
    g.no_drop.push_back(p);
    g.uninit_names.clear();
    g.gen_stmts(int(2 + g.r9(3)), true);
    // the tail : an uncaught throwing call ( the propagation into
    // the caller 's catch or the program 's unwind chain ) .
    g.src += "var t" + std::to_string(k) + " = add_or(" + p + " * " +
             std::to_string(1 + g.r9(60)) + ")\n";
    g.src += "print " + p + "\n";
    g.src += "}\n";
    g.must_names = save_must;
    g.uninit_names = save_uninit;
    g.no_drop = save_nodrop;
    fn_list.push_back({fname, has_inout});
  }
  g.src += "fn main() {\n";
  const int nstmt = int(3 + g.r9(5));
  for (int k = 0; k < nstmt; ++k) {
    // weave the fn calls into main 's statement stream
    if (!fn_list.empty() && g.r9(3) == 0) {
      const auto &fl = fn_list[size_t(g.r9(uint32_t(fn_list.size())))];
      const std::string &fname = fl.first;
      const bool has_inout = fl.second;
      std::string y{};
      std::string call = fname + "(" + std::to_string(g.r9(30));
      if (has_inout) {
        y = g.pick_must();
        if (y.empty()) { // no initialized var to pass inout -- print
          g.src += "print 3\n";
          continue;
        }
        call += ", inout " + y;
      }
      call += ")";
      if (g.r9(2) == 0) {
        // the catch arm ( e defined ; the inout var dropped on the
        // exceptional path -- the contract ) -- the BARE form ( the
        // void call has no value to receive ) . the arm that falls
        // through makes y MAYBE ( the contract 's drop on the
        // exceptional path ) .
        g.src += call + " catch e {\n  print e\n";
        const bool arm_returns = g.r9(2) == 0;
        if (arm_returns)
          g.src += "  return\n";
        g.src += "}\n";
        if (!arm_returns && has_inout)
          g.must_names.erase(std::find(g.must_names.begin(),
                                       g.must_names.end(), y));
      } else {
        // the no-catch : the throw propagates out of main ( the
        // unwind chain with the combined state ) -- the void call .
        g.src += call + "\n";
      }
      continue;
    }
    g.gen_stmts(1, true);
  }
  g.src += "}\n";
  return {g.src, g.must_names};
}

static int run_lfuzz(uint32_t iters, uint64_t seed) {
  std::printf("== the qhi lang fuzz : %u programs ==\n", iters);
  std::mt19937_64 rng{seed};
  uint32_t valid = 0;
  for (uint32_t it = 0; it < iters; ++it) {
    const GenProg gp = gen_lang_program(rng);
    const std::string &src = gp.src;
    LangCompile c = compile_lang(src);
    if (!c.ok) {
      std::printf("the lang fuzz FAILED : a by-construction-valid "
                  "program did not compile :\n%s\nerror : %s\n",
                  src.c_str(), c.err.msg.c_str());
      return 1;
    }
    RunResult r = run_lang_pipeline(c);
    const std::vector<QualReport> errs = qualifier_errors(r.t, c.p);
    if (!errs.empty() || g_fails) {
      std::printf("the lang fuzz FAILED ( the two views disagree ) :\n"
                  "%s\n",
                  src.c_str());
      for (const QualReport &qr : errs)
        std::printf("  kind=%u var=%s\n", qr.kind,
                    c.p.name_of(qr.var).c_str());
      return 1;
    }
    valid++;
    // the broken twin : a violation targeting a known-state name --
    // the compile MUST reject it ( the lowering 's own state walk ) .
    {
      std::string broken = src;
      uint32_t kind = uint32_t(rng() % 3);
      if (kind == 0 && gp.must.empty())
        kind = 1;
      if (kind == 0) {
        const std::string n = gp.must[uint32_t(rng() % gp.must.size())];
        const size_t pos = broken.rfind('}');
        if (pos != std::string::npos)
          broken.insert(pos, "init(" + n + ")\n");
      } else if (kind == 1) {
        const size_t pos = broken.rfind('}');
        if (pos != std::string::npos)
          broken.insert(pos, "print zz_unknown\n");
      } else {
        const size_t pos = broken.rfind('}');
        if (pos != std::string::npos)
          broken.insert(pos, "var q1 = 5\nvar q1 = 6\n");
      }
      LangCompile bc = compile_lang(broken);
      if (bc.ok) {
        std::printf("the lang fuzz FAILED : a broken twin compiled :\n"
                    "%s\n",
                    broken.c_str());
        return 1;
      }
    }
    if (g_fails)
      return 1;
  }
  std::printf("the lang fuzz : %u programs valid , %d checks , %d fails\n",
              valid, g_checks, g_fails);
  return g_fails == 0 ? 0 : 1;
}


static void repl_help() {
  std::printf(
      "the qhi REPL -- the multi-exit instruction made real .\n"
      "  a plain line appends to the program ( the grammar below )\n"
      "  :lang           switch to THE LANG ( the source frontend )\n"
      "  :end            compile the lang buffer ( back to the IR view )\n"
      "  :new            start a fresh program\n"
      "  :list           the IR ( the blocks , the instructions )\n"
      "  :ssa            the phi tables ( the unpack phis marked )\n"
      "  :final          the destructed form ( the edge copy programs )\n"
      "  :check          the qualifier reports ( the uninit face )\n"
      "  :run            every feasible path 's prints\n"
      "  :fuzz [N]       N random IR programs through the oracles\n"
      "  :lfuzz [N]      N random LANG programs + the qualifier gate\n"
      "  :help           this text\n"
      "  :quit           leave\n"
      "the grammar :\n"
      "  bN: x = 7 | x = y | x = a + b | print x\n"
      "  bN: br -> M | cbr x -> M, K | ret\n"
      "  bN: s* = call may_throw(x) [ normal -> M ( y z ) , throw -> K ( ) ]\n"
      "    ( the actions : may_throw -- v>=90 throws , normal v+1 ;\n"
      "      add_or -- v>=50 throws , normal v+10 , throw v+100 )\n"
      "  the out vars ( y z ) are DEFINED AT THE EDGE : their def is a\n"
      "  one-arg unpack phi at the branch 's target -- no iterated\n"
      "  dominance frontier ever reaches a single-pred home , the\n"
      "  two-range placement 's u U term forces it in .\n"
      "the lang ( :lang then the source lines , :end to compile ) :\n"
      "  fn main() {\n"
      "    var x = 7\n"
      "    var y = may_throw(x) catch e { print e  return }\n"
      "    print y + 1\n"
      "  }\n"
      "  the surface : fn / var x = e / x = e / drop(x) / init(x) /\n"
      "  print e / if / while / return / the calls ( builtin or user\n"
      "  fn ) with the optional catch -- a .ql file argument runs it .\n");
}

static void repl_list(const Program &p) {
  for (uint32_t b = 0; b < p.blocks.size(); ++b) {
    const Block &blk = p.blocks[b];
    for (const Ins &in : blk.body) {
      std::printf("b%u: ", b);
      switch (in.op) {
      case Op::Const:
        std::printf("%s = %llu\n", p.name_of(in.dst).c_str(),
                    (unsigned long long)in.k);
        break;
      case Op::Copy:
        if (in.req_init)
          std::printf("%s = %s\n", p.name_of(in.dst).c_str(),
                      p.name_of(in.rhs).c_str()); // the assign face
        else
          std::printf("%s = %s\n", p.name_of(in.dst).c_str(),
                      p.name_of(in.rhs).c_str());
        break;
      case Op::Add:
      case Op::Sub:
      case Op::Mul:
      case Op::Lt:
      case Op::Le:
      case Op::Gt:
      case Op::Ge:
      case Op::Eq:
      case Op::Ne: {
        const char *sym[] = {"+", "-", "*", "<", "<=", ">", ">=", "==",
                             "!="};
        const int si = int(in.op) - int(Op::Add);
        std::string l = in.lhs_imm ? std::to_string(in.k)
                                   : p.name_of(in.lhs);
        std::string r = in.rhs_imm ? std::to_string(in.k)
                                   : p.name_of(in.rhs);
        std::printf("%s = %s %s %s\n", p.name_of(in.dst).c_str(),
                    l.c_str(), sym[si], r.c_str());
        break;
      }
      case Op::Print:
        std::printf("print %s\n", p.name_of(in.lhs).c_str());
        break;
      case Op::Drop:
        std::printf("drop(%s)\n", p.name_of(in.dst).c_str());
        break;
      case Op::Init:
        std::printf("init(%s)\n", p.name_of(in.dst).c_str());
        break;
      }
    }
    switch (blk.term) {
    case Term::Ret:
      std::printf("b%u: ret\n", b);
      break;
    case Term::Br:
      std::printf("b%u: br -> %u\n", b, blk.branches[0].target);
      break;
    case Term::Cbr:
      std::printf("b%u: cbr %s -> %u, %u\n", b,
                  p.name_of(blk.a).c_str(), blk.branches[0].target,
                  blk.branches[1].target);
      break;
    case Term::QCall: {
      std::printf("b%u: %s = call %s ( %s ) [ ", b,
                  p.name_of(blk.super_var).c_str(), blk.call_name.c_str(),
                  p.name_of(blk.a).c_str());
      for (size_t k = 0; k < blk.branches.size(); ++k) {
        if (k)
          std::printf(" , ");
        std::printf("%s -> %u (", k == 0 ? "normal" : "throw",
                    blk.branches[k].target);
        for (uint32_t j = 0; j < blk.branches[k].outs.size(); ++j)
          std::printf("%s%s", j ? " " : "",
                      p.name_of(blk.branches[k].outs[j]).c_str());
        std::printf(")");
      }
      std::printf(" ]\n");
      break;
    }
    }
  }
}

static void repl_ssa(const RunResult &r, const Program &p) {
  std::printf("sources : %u   phis : %zu\n", r.t.source_count,
              r.t.recs.size());
  for (uint32_t phi = 0; phi < r.t.recs.size(); ++phi) {
    const PhiRec &rec = r.t.recs[phi];
    std::printf("phi %u : %s @ b%u%s  in [", phi,
                p.name_of(rec.var).c_str(), r.t.block_of_phi(phi),
                rec.unpack ? "  ( UNPACK )" : "");
    for (uint32_t s = 0; s < rec.in.size(); ++s)
      std::printf(" %d", int(rec.in[s]));
    std::printf(" ]\n");
  }
}

static void repl_final(const RunResult &r) {
  for (uint32_t se = 0; se < r.d.edge_copies.size(); ++se) {
    if (r.d.edge_copies[se].empty())
      continue;
    const char *homes[] = {"from-end", "split", "TO-HEAD"};
    std::printf("edge %u ( home : %s ) :", se,
                homes[r.d.home[se] > 2 ? 0 : r.d.home[se]]);
    for (const Move &m : r.d.edge_copies[se])
      std::printf(" %u<=%d", m.dst, int(m.src));
    std::printf("\n");
  }
}

static void repl_check(const RunResult &r, const Program &p) {
  const std::vector<QualReport> reports = qualifier_reports_full(r.t, p);
  if (reports.empty()) {
    std::printf("the qualifier check : clean ( no maybe-uninitialized "
                "reads or operands )\n");
    return;
  }
  for (const QualReport &qr : reports) {
    if (qr.kind == 0)
      std::printf("maybe-uninit read : %s at b%u e%u\n",
                  p.name_of(qr.var).c_str(), qr.a, qr.b);
    else if (qr.kind == 1)
      std::printf("maybe-uninit operand : %s ( phi at b%u )\n",
                  p.name_of(qr.var).c_str(), qr.a);
    else if (qr.kind == 2)
      std::printf("maybe-uninit phi entry : %s at b%u\n",
                  p.name_of(qr.var).c_str(), qr.a);
    else
      std::printf("init violation : %s at b%u ( init requires an "
                  "UNinitialized variable )\n",
                  p.name_of(qr.var).c_str(), qr.a);
  }
}

static void repl_run(const RunResult &r) {
  if (!r.ok) {
    std::printf("nothing built yet\n");
    return;
  }
  std::printf("%zu feasible path(s)\n", r.paths.size());
  for (size_t i = 0; i < r.paths.size(); ++i) {
    std::printf("path %zu : ", i);
    for (uint32_t b : r.paths[i].blocks)
      std::printf(" b%u", b);
    std::printf("   prints :");
    for (const auto &pr : r.prints_ssa[i])
      std::printf(" %llu", (unsigned long long)pr.second);
    std::printf("\n");
  }
}

static int repl(const char *maybe_file) {
  Program p{};
  if (maybe_file) {
    std::FILE *f = std::fopen(maybe_file, "r");
    if (!f) {
      std::printf("cannot open '%s'\n", maybe_file);
      return 2;
    }
    // THE LANG FILES ( .ql ) : compile , run , report the exits .
    const bool is_lang =
        std::strlen(maybe_file) > 3 &&
        std::strcmp(maybe_file + std::strlen(maybe_file) - 3, ".ql") == 0;
    std::string lang_src{};
    char buf[1024];
    size_t line_no = 0;
    while (std::fgets(buf, sizeof buf, f)) {
      ++line_no;
      if (is_lang) {
        lang_src += buf;
        continue;
      }
      ParseError err{};
      LineParsed out{};
      if (!parse_line(buf, line_no, p, out, err)) {
        std::printf("%s:%zu:%zu: error: %s\n", maybe_file, line_no,
                    err.col, err.msg.c_str());
        std::fclose(f);
        return 65; // the book 's usage-exit code
      }
    }
    std::fclose(f);
    if (is_lang) {
      LangCompile c = compile_lang(lang_src);
      if (!c.ok) {
        std::printf("%s:%zu:%zu: error: %s\n", maybe_file, c.err.line,
                    c.err.col, c.err.msg.c_str());
        std::printf("        ( the lang -- see the README 's grammar )\n");
        return 65;
      }
      p = std::move(c.p);
      RunResult r = run_pipeline(p);
      std::printf("%zu feasible path(s)\n", r.paths.size());
      for (size_t i = 0; i < r.paths.size(); ++i) {
        std::printf("path %zu : ", i);
        for (uint32_t b : r.paths[i].blocks)
          std::printf(" b%u", b);
        std::printf("   prints :");
        for (const auto &pr : r.prints_ssa[i])
          std::printf(" %llu", (unsigned long long)pr.second);
        std::printf("%s\n",
                    path_unwinds(p, r.paths[i]) ? "   ( UNWOUND )"
                                                : "");
      }
      return 0;
    }
  }
  std::printf("the qhi REPL -- :help for the grammar , :quit to leave\n");
  bool lang_mode = false;
  std::string lang_buf{};
  char buf[1024];
  for (;;) {
    std::printf("qhi> ");
    if (!std::fgets(buf, sizeof buf, stdin))
      break;
    std::string line = buf;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
      line.pop_back();
    if (line == ":quit" || line == ":q")
      break;
    if (line == ":help" || line == ":h") {
      repl_help();
      continue;
    }
    if (line == ":new") {
      p = Program{};
      std::printf("fresh program\n");
      continue;
    }
    if (line == ":lang") {
      lang_mode = true;
      lang_buf.clear();
      std::printf("the lang entry -- type the source , :end compiles "
                  "( :ir aborts )\n");
      continue;
    }
    if (lang_mode && line == ":ir") {
      lang_mode = false;
      std::printf("back to the IR entry\n");
      continue;
    }
    if (lang_mode && line == ":end") {
      lang_mode = false;
      LangCompile c = compile_lang(lang_buf);
      if (!c.ok) {
        std::printf("error: %s ( line %zu col %zu )\n", c.err.msg.c_str(),
                    c.err.line, c.err.col);
        lang_mode = true; // stay in the lang entry to fix it
        continue;
      }
      p = std::move(c.p);
      std::printf("compiled : %zu blocks , %zu vars , %zu cleanup "
                  "drop block(s)\n",
                  p.blocks.size(), p.var_names.size(),
                  c.info.cleanup.size());
      continue;
    }
    if (lang_mode) {
      lang_buf += line + "\n";
      continue;
    }
    if (line.rfind(":fuzz", 0) == 0) {
      const uint32_t n =
          line.size() > 5 ? uint32_t(std::stoul(line.substr(5))) : 100;
      const int before_fails = g_fails;
      run_fuzz(n, 12345);
      if (g_fails != before_fails)
        std::printf("the fuzz FAILED ( %d fails total )\n", g_fails);
      else
        std::printf("the fuzz clean\n");
      continue;
    }
    if (line.rfind(":lfuzz", 0) == 0) {
      const uint32_t n =
          line.size() > 6 ? uint32_t(std::stoul(line.substr(6))) : 100;
      const int before_fails = g_fails;
      run_lfuzz(n, 777);
      if (g_fails != before_fails)
        std::printf("the lang fuzz FAILED ( %d fails total )\n", g_fails);
      else
        std::printf("the lang fuzz clean\n");
      continue;
    }
    // the rebuild-on-demand commands
    if (line == ":list" || line == ":ssa" || line == ":final" ||
        line == ":check" || line == ":run") {
      if (p.blocks.empty()) {
        std::printf("the program is empty ( append lines first )\n");
        continue;
      }
      RunResult r = run_pipeline(p);
      if (!r.ok) {
        std::printf("cannot build : %s\n", r.err.c_str());
        continue;
      }
      if (line == ":list")
        repl_list(p);
      else if (line == ":ssa")
        repl_ssa(r, p);
      else if (line == ":final")
        repl_final(r);
      else if (line == ":check")
        repl_check(r, p);
      else
        repl_run(r);
      continue;
    }
    if (line.empty())
      continue;
    ParseError err{};
    LineParsed out{};
    static size_t line_no = 0;
    ++line_no;
    if (!parse_line(line, line_no, p, out, err)) {
      std::printf("error: %s ( col %zu )\n", err.msg.c_str(), err.col);
      std::printf("        %s\n        ", line.c_str());
      for (size_t k = 0; k < err.col && k < line.size(); ++k)
        std::printf(" ");
      std::printf("^\n");
      continue;
    }
    std::printf("ok ( %zu blocks )\n", p.blocks.size());
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1 && std::strcmp(argv[1], "--test") == 0)
    return run_tests();
  if (argc > 1 && std::strcmp(argv[1], "--ltest") == 0)
    return run_ltests();
  if (argc > 1 && std::strcmp(argv[1], "--fuzz") == 0) {
    const uint32_t n =
        argc > 2 ? uint32_t(std::stoul(argv[2])) : 100;
    return run_fuzz(n, 12345);
  }
  if (argc > 1 && std::strcmp(argv[1], "--lfuzz") == 0) {
    const uint32_t n =
        argc > 2 ? uint32_t(std::stoul(argv[2])) : 100;
    return run_lfuzz(n, 777);
  }
  return repl(argc > 1 ? argv[1] : nullptr);
}
