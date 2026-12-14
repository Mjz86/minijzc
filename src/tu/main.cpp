// === main.cpp =============================================
// the qhi driver : THE TUI ( the default mode -- an easy REPL ) , the
// deterministic tests ( --test ) , the fuzzer ( --fuzz [N] ) , and the
// one-shot program runner ( a file argument ) .
//
//   ./build/qhi                     -- the REPL ( :help inside )
//   ./build/qhi --test              -- the deterministic checks
//   ./build/qhi --fuzz 200          -- 200 random programs x 3 oracles
//   ./build/qhi tests/qhi_demo.qhi  -- run a program file 's paths

#include "../qhi/interp.hpp"
#include "../qhi/ir.hpp"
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
// THE TUI ( the REPL )
static void repl_help() {
  std::printf(
      "the qhi REPL -- the multi-exit instruction made real .\n"
      "  a plain line appends to the program ( the grammar below )\n"
      "  :new            start a fresh program\n"
      "  :list           the IR ( the blocks , the instructions )\n"
      "  :ssa            the phi tables ( the unpack phis marked )\n"
      "  :final          the destructed form ( the edge copy programs )\n"
      "  :check          the qualifier reports ( the uninit face )\n"
      "  :run            every feasible path 's prints\n"
      "  :fuzz [N]       N random programs through the oracles\n"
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
      "  two-range placement 's u U term forces it in .\n");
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
        std::printf("%s = %s\n", p.name_of(in.dst).c_str(),
                    p.name_of(in.rhs).c_str());
        break;
      case Op::Add:
        std::printf("%s = %s%s + %s%s\n", p.name_of(in.dst).c_str(),
                    in.lhs_imm ? std::to_string(in.k).c_str()
                               : p.name_of(in.lhs).c_str(),
                    "", in.rhs_imm ? std::to_string(in.k).c_str()
                                  : p.name_of(in.rhs).c_str(),
                    "");
        break;
      case Op::Print:
        std::printf("print %s\n", p.name_of(in.lhs).c_str());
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
      bool first = true;
      for (const Branch &br : blk.branches) {
        if (!first)
          std::printf(" , ");
        first = false;
        std::printf("%s -> %u (", b == 0 || true ? "" : "", br.target);
        for (uint32_t k = 0; k < br.outs.size(); ++k) {
          std::printf("%s%s", k ? " " : "",
                      p.name_of(br.outs[k]).c_str());
        }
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
  const std::vector<QualReport> reports = qualifier_reports(r.t);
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
    else
      std::printf("maybe-uninit phi entry : %s at b%u\n",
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
    char buf[1024];
    size_t line_no = 0;
    while (std::fgets(buf, sizeof buf, f)) {
      ++line_no;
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
  }
  std::printf("the qhi REPL -- :help for the grammar , :quit to leave\n");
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
  if (argc > 1 && std::strcmp(argv[1], "--fuzz") == 0) {
    const uint32_t n =
        argc > 2 ? uint32_t(std::stoul(argv[2])) : 100;
    return run_fuzz(n, 12345);
  }
  return repl(argc > 1 ? argv[1] : nullptr);
}
