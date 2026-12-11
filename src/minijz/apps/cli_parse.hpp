#pragma once
// === cli_parse.hpp ========================================
// the CLI front: option table, parsing, usage text, and the -O/--enable/
// --disable mapping onto PassCfg. LIGHT (no IR, no pipeline): tu/main.cpp
// parses and validates the command line without paying for the compiler;
// the heavy interpretation lives in cli_run.hpp / app_main.hpp.

#include "../../mjz_lib/cmdline_import.hpp" // main_args_t + try_from_ascii
#include "../base/pass_cfg.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

struct Cli {
  std::string file{};
  std::string inline_src{};
  std::string cc{}; // "" = auto-detect
  std::string out_dir{"."};
  std::string stdin_path{};    // --stdin=FILE (input() tape)
  std::string stdin_text{};    // raw text of the tape (fed to native builds)
  std::vector<val_t> inputs{}; // parsed tape (fed to in-process runners)
  std::vector<std::string> native_O{"0"};
  std::string exe_name{}; // -o NAME: name of the --emit=exe executable
  bool emit_c{false}, emit_asm{false}, emit_bc{false}, emit_exe{false};
  bool emit_c_plain{false}; // --emit=c-plain: the flat face (labels+gotos)
  bool reg_audit{false}; // --reg-audit: the x86-64 register-allocation table
  bool do_run{false}, no_opt{false}, print_ir{false}, print_bc{false};
  long opt_diff_fn{-1}; // --opt-diff[=FN[:PASS]]: per-pass unified IR
  // diffs; FN picks the fn, the optional :PASS filter shows only that
  // pass's diff (e.g. --opt-diff=0:gvn)
  std::string opt_diff_pass{};
  bool no_inline{false};
  bool no_scctco{false};
  bool no_reassoc{false}, no_lcf{false}, no_divmagic{false};
  int opt_level{-1};     // -O0..-O3 preset (-1: default, i.e. 3)
  unsigned debug{0};     // --debug=N: pass-manager dump volume (0..3)
  unsigned fp_limit{24}; // --fp-limit=N: fixpoint round cap (0 = default)
  bool regalloc{true};   // --no-regalloc: identity slots ("SSA-like" C)
  std::vector<std::string> enable_passes{}, disable_passes{};
  unsigned unroll{16}; // max constant trip count to fully unroll (0 = off)
  bool no_exec{false}, quiet{false}, check_all{false}, debug_plan{false};
  unsigned repeats{3};
  uint64_t steps{200000000ull};
  long fuzz{0}, fuzz_native{0}, fuzz_from{1};
  long fuzz_c_emitter{0}; // --fuzz-c-emitter[=K]: both C faces vs oracle
  long fuzz_jobs{0};                // --fuzz-jobs=N: parallel fuzz workers
                                    // (0 = auto: selftest serial, else cores)
  bool fuzz_random{false};          // --fuzz-cfg=random: random pass configs
  long fuzz_kernels{0};             // --fuzz-kernels[=N]: component fuzzer
  long fuzz_kernels_from{1};        // --fuzz-kernels-from=S (own seed space)
  std::string fuzz_kernel_filter{}; // --fuzz-kernel=NAME (substring)
  std::string shrink_file{}; // --shrink=FILE: delta-debug a failing program
  bool demo{false}, selftest{false}, help{false};
  bool mjz_fuzz_dumps{false};
  bool debugger{false}; // --debugger: interactive IR/VM session
};

static void usage() {
  std::printf(
      "minijz — a small compiler on mjz_lib graph algorithms\n"
      "\n"
      "usage: minijz [options] [file.mjz]\n"
      "  (no file, tty)   interactive: type statements, blank line runs, :q "
      "quits\n"
      "  (no file, pipe)  the program is read from stdin\n"
      "  -e \"<source>\"    compile the inline source instead of a file\n"
      "\n"
      "actions:\n"
      "  --demo            curated demo suite\n"
      "  --fuzz[=N]        differential fuzz of N random programs (default "
      "1000)\n"
      "  --fuzz-from=S     first fuzz seed (default 1; lets long sweeps run "
      "in shards)\n"
      "  --fuzz-native[=K] additionally build & run C+asm at -O0/-O2 for the\n"
      "                    first K fuzz programs (slow; proves the emitted\n"
      "                    code byte-for-byte against the oracle)\n"
      "  --fuzz-c-emitter[=K] additionally emit BOTH C faces (the structured\n"
      "                    body AND --emit=c-plain) for the first K fuzz\n"
      "                    programs, build & run each at -O0/-O2, and\n"
      "                    byte-compare against the oracle -- the two\n"
      "                    emitter faces are differential partners (a\n"
      "                    misshaped construct fails the structured face\n"
      "                    only; a plan bug fails both) (default 20)\n"
      "  --fuzz-cfg=random fuzz with an extra random pass configuration per\n"
      "                    seed (1..4 passes disabled, random tier): exposes\n"
      "                    pass-interaction bugs the fixed rotation misses;\n"
      "                    failures are auto-saved as fuzz_fail_<seed>.mjz/\n"
      "                    .flags/.in\n"
      "  --fuzz-jobs=N    fuzz with N parallel workers (default: auto — the\n"
      "                    selftest stays serial, plain --fuzz=N uses the\n"
      "                    cores, capped at 4). Progress goes to stderr; a\n"
      "                    watchdog names the in-flight seeds if a chunk\n"
      "                    stalls, so a pathological seed is identifiable\n"
      "                    instead of looking like a hang\n"
      "  --fuzz-kernels[=N] component fuzz: every generic kernel (graph_ns\n"
      "                    dominators/frontiers/placements, ssa_ns, opt_ns,\n"
      "                    and the graph library's algorithms -- the inverse\n"
      "                    family, SCC/topo, BFS/DFS/Dijkstra/A*, flow/cuts,\n"
      "                    MST/matching, biconnectivity/Euler,\n"
      "                    minimum-arc-set/distances)\n"
      "                    on N random inputs vs independent references\n"
      "                    (default 1000). Seeds are a SEPARATE space from\n"
      "                    --fuzz: --fuzz-kernels-from=S, parallel with\n"
      "                    --fuzz-jobs=N; --fuzz-kernel=NAME runs one\n"
      "                    component (substring, e.g. ssa.rename); repro a\n"
      "                    failure with --fuzz-kernels=1 --fuzz-kernels-\n"
      "                    from=<seed> --fuzz-kernel=<name>\n"
      "  --shrink=FILE    delta-debug a failing program: greedily remove\n"
      "                    lines while the differential (all runners + native\n"
      "                    parity) still fails; writes FILE.small.mjz. Pair\n"
      "                    with the .flags/.in the fuzzer saved\n"
      "  --selftest        demos + fuzz(200)\n"
      "\n"
      "compile & run:\n"
      "  --run             emit, build and run ALL backends, verify identical "
      "output,\n"
      "                    print a timing table (uses the native compiler "
      "below)\n"
      "  --emit=c,asm,bc   write backend files (.c / .s / .mbc + .mbc.lst)\n"
      "  --emit=c-plain    the .c in the FLAT pre-structuring spelling\n"
      "                    (labels + gotos, no constructs -- the structurer\n"
      "                    bypassed; the differential partner of the\n"
      "                    structured body)\n"
      "  --reg-audit      print the register-allocation audit table (the\n"
      "                    SAME chordal-coloring plan the x86-64 codegen\n"
      "                    gets: per fn — vregs housed in rbx/r12-r15,\n"
      "                    spill slots, reload/store traffic, regs used)\n"
      "  --emit=exe         also build an executable with the native\n"
      "                    compiler (uses --cc and the first --native-O\n"
      "                    level; -o NAME renames it)\n"
      "  -o NAME           output executable name for --emit=exe\n"
      "  --no-exec         compile/emit only: do not run the program\n"
      "                    (no oracle/compiled lines, stdin untouched)\n"
      "  --stdin=FILE      whitespace-separated integers fed to input():\n"
      "                    parsed for the in-process runners AND piped "
      "verbatim\n"
      "                    into the native binaries (default: real stdin if "
      "it\n"
      "                    is not a terminal; reads return 0 at EOF)\n"
      "  --native-O=L      optimization level(s) for the native compiler,\n"
      "                    comma list (e.g. 0,2); default 0 — measure OUR "
      "codegen,\n"
      "                    not the native compiler's improvements\n"
      "  --cc=CMD          native compiler driver (default: clang++ if "
      "present, else g++)\n"
      "  --repeats=N       timing repeats for --run (default 3, min taken)\n"
      "  --steps=N         interpreter/VM step limit (default 200000000)\n"
      "\n"
      "optimizer (pass manager):\n"
      "  -O0 .. -O3        preset (default -O3). -O0: nothing (SSA +\n"
      "                    destruction only); -O1: cheap tier to fixpoint\n"
      "                    (fold/copyprop/canon/cse/unreach/splice/dce);\n"
      "                    -O2: + mem2reg, trapelim (range+alias), licm,\n"
      "                    divmagic, reassoc, ifconv; -O3: + unroll, lcf,\n"
      "                    constcall, tailrec, cdfold, inline (expensive CFG\n"
      "                    restructuring runs only after the cheaper tiers\n"
      "                    reach their fixpoint; constcall evaluates pure\n"
      "                    constant-argument calls — recursive ones included\n"
      "                    — at compile time; tailrec eliminates inner-SCC\n"
      "                    tail calls — mutual recursion like is_even/is_odd\n"
      "                    merges into one sel-dispatched function with an\n"
      "                    exact recursion-budget loop; cdfold then replaces\n"
      "                    such countdown loops by closed forms, so\n"
      "                    print(is_odd(input())) becomes\n"
      "                    [depth guard] + print(input() & 1))\n"
      "  --enable=P,P2      force passes on (folds, copyprop, canon, cse,\n"
      "  --disable=P,P2     force passes off  unreach, splice, dce, mem2reg,\n"
      "                    trapelim, jthread, licm, divmagic, reassoc, "
      "ifconv,\n"
      "                    unroll, lcf, constcall, scctco, tailrec, cdfold,\n"
      "                    deadargs, fnspec, icf, argpromo, gvn, unswitch,\n"
      "                    lsimp, taildup, rotate, inline) —\n"
      "                    applied on top of the -O preset, so e.g. `-O1\n"
      "                    --enable=lcf` is legal\n"
      "  --unroll=N         full-unroll loops with constant trip count <= N\n"
      "                    (default 16; 0 disables unrolling)\n"
      "  --fp-limit=N       fixpoint round cap per tier (default 24)\n"
      "  --debug=N          pass-manager dumps: 1 = one line per pass;\n"
      "                    2 = + the IR after each pass that changed;\n"
      "                    3 = + per-fixpoint-round headers\n"
      "  --no-regalloc      keep one named local per vreg (SSA-like C, one\n"
      "                    VM slot per vreg) instead of interference-colored\n"
      "                    shared slots (register-like C: r0..r{K-1})\n"
      "  --no-opt           skip the optimizer entirely (same as -O0)\n"
      "  --no-inline        skip interprocedural inlining (call-graph SCC\n"
      "                    analysis still runs; recursive fns never inline)\n"
      "  --no-scctco        skip SCC tail-call optimization (inner-SCC tail\n"
      "                    calls collapse to loops; mutual recursion like\n"
      "                    is_even/is_odd folds to `n & 1`)\n"
      "  --no-reassoc       skip linear-combination reassociation\n"
      "  --no-lcf           skip closed-form loop evaluation (compile-time\n"
      "                    arithmetic/geometric series + simulation, AND the\n"
      "                    guarded runtime-trip-count closed form)\n"
      "  --no-divmagic      skip div/mod-by-constant -> mulhi+shift lowering\n"
      "  --print-ir        dump SSA (pre/post opt) and destroyed IR\n"
      "  --opt-diff[=FN[:PASS]] pass-by-pass IR diff viewer: re-run the\n"
      "                    pipeline on fn FN (default 0 = main) and print a\n"
      "                    unified diff after every CHANGING pass; the "
      "optional\n"
      "                    :PASS filter narrows it to one pass (e.g. =0:gvn)\n"
      "                    on fn FN (default 0 = main), print the timeline\n"
      "                    and a unified diff after every CHANGING pass\n"
      "  --print-bc        print the bytecode listing\n"
      "  --quiet           no reports, just results\n"
      "  --fuzz_dump       dumps fuzz info (MJZ_FUZZ_DUMP env var is no longer "
      "used) \n"
      "  --debugger        interactive debugger on the compiled program: dump\n"
      "                    IR at every stage, walk the pass pipeline live,\n"
      "                    single-step the bytecode VM with full state\n"
      "                    (frames/slots/stack/arena), breakpoints included\n"
      "  --help            this text\n");
}

static void split_commas(const std::string &s, std::vector<std::string> &out) {
  std::string cur{};
  for (char c : s) {
    if (c == ',') {
      if (!cur.empty())
        out.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!cur.empty())
    out.push_back(cur);
}

static bool parse_cli(const mjz::cmdline_ns::main_args_t &args, Cli &C) {
  // the TYPE-SAFE token stream: the entries take main_args_t (MJZ_MAIN
  // generates the real main from the String lib's cmdline.hpp), and the
  // walk below mirrors the old argv loop exactly -- options and the
  // input file may interleave (the stress battery runs 'minijz f.mjz
  // --check-all -O3', the fuzzer's saved repro flags put the file first
  // too), so the lib's typed-spec parse() engine (a bare token ENDS the
  // options) does not fit this grammar; every numeric conversion goes
  // through mjz::cmdline_ns::try_from_ascii -- checked (overflow and junk
  // are reported errors, not atol's silent 0 / strtoull wrap-around).
  if (!args.ok()) {
    std::printf("too many command-line tokens (the type-safe holder's "
                "inline capacity is %u)\n",
                unsigned(mjz::cmdline_ns::main_args_t::capacity()));
    return false;
  }
  for (mjz::uintlen_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    // --opt=value : a view into the token (an EMPTY value does not match
    // -- '--opt=' alone keeps falling through, the old argv walk's rule)
    auto val = [&](std::string_view pre) -> std::optional<std::string_view> {
      if (!a.starts_with(pre))
        return std::nullopt;
      const std::string_view v = a.substr(pre.size());
      if (v.empty())
        return std::nullopt;
      return v;
    };
    // the checked conversion into any integral option field
    auto num = [&](std::string_view tok, auto &dst) -> bool {
      using T_ = std::remove_reference_t<decltype(dst)>;
      T_ parsed{};
      if (!mjz::cmdline_ns::try_from_ascii<T_>(tok, parsed)) {
        std::printf("%.*s: bad value\n", int(a.size()), a.data());
        return false;
      }
      dst = parsed;
      return true;
    };
    if (a == "--help" || a == "-h")
      C.help = true;
    else if (a == "--demo")
      C.demo = true;
    else if (a == "--selftest")
      C.selftest = true;
    else if (a == "--fuzz")
      C.fuzz = 1000;
    else if (auto v = val("--fuzz=")) {
      if (!num(*v, C.fuzz))
        return false;
    } else if (auto v = val("--fuzz-from=")) {
      if (!num(*v, C.fuzz_from))
        return false;
      if (C.fuzz_from < 1)
        C.fuzz_from = 1;
    } else if (a == "--fuzz-native")
      C.fuzz_native = 20;
    else if (auto v = val("--fuzz-native=")) {
      if (!num(*v, C.fuzz_native))
        return false;
    } else if (a == "--fuzz-c-emitter")
      C.fuzz_c_emitter = 20;
    else if (auto v = val("--fuzz-c-emitter=")) {
      if (!num(*v, C.fuzz_c_emitter))
        return false;
    } else if (a == "--fuzz-cfg=random" || a == "--fuzz-random")
      C.fuzz_random = true;
    else if (a == "--fuzz-kernels")
      C.fuzz_kernels = 1000;
    else if (auto v = val("--fuzz-kernels=")) {
      if (!num(*v, C.fuzz_kernels))
        return false;
    } else if (auto v = val("--fuzz-kernels-from=")) {
      if (!num(*v, C.fuzz_kernels_from))
        return false;
      if (C.fuzz_kernels_from < 1)
        C.fuzz_kernels_from = 1;
    } else if (auto v = val("--fuzz-kernel="))
      C.fuzz_kernel_filter = std::string(*v);
    else if (auto v = val("--shrink="))
      C.shrink_file = std::string(*v);
    else if (a == "--run")
      C.do_run = true;
    else if (a == "--no-exec" || a == "--compile-only")
      C.no_exec = true;
    else if (a == "--reg-audit")
      C.reg_audit = true; // print the register-allocation audit table
    else if (a == "--check-all")
      C.check_all = true;
    else if (a == "--debug-plan")
      C.debug_plan = true;
    else if (a == "-O0")
      C.opt_level = 0;
    else if (a == "-O1")
      C.opt_level = 1;
    else if (a == "-O2")
      C.opt_level = 2;
    else if (a == "-O3")
      C.opt_level = 3;
    else if (auto v = val("--opt=")) {
      int lv{};
      if (!num(*v, lv))
        return false;
      if (lv < 0 || lv > 3) {
        std::printf("--opt=%.*s: level must be 0..3\n", int(v->size()),
                    v->data());
        return false;
      }
      C.opt_level = lv;
    } else if (auto v = val("--enable=")) {
      split_commas(std::string(*v), C.enable_passes);
    } else if (auto v = val("--disable=")) {
      split_commas(std::string(*v), C.disable_passes);
    } else if (auto v = val("--debug=")) {
      if (!num(*v, C.debug))
        return false;
    } else if (auto v = val("--fp-limit=")) {
      if (!num(*v, C.fp_limit))
        return false;
    } else if (a == "--no-regalloc")
      C.regalloc = false;
    else if (a == "--no-opt")
      C.no_opt = true;
    else if (a == "--no-inline")
      C.no_inline = true;
    else if (a == "--no-scctco")
      C.no_scctco = true;
    else if (a == "--no-reassoc")
      C.no_reassoc = true;
    else if (a == "--fuzz_dump")
      C.mjz_fuzz_dumps = true;
    else if (auto v = val("--fuzz-jobs=")) {
      if (!num(*v, C.fuzz_jobs))
        return false;
    } else if (a == "--debugger")
      C.debugger = true;
    else if (a == "--no-lcf")
      C.no_lcf = true;
    else if (a == "--no-divmagic")
      C.no_divmagic = true;
    else if (auto v = val("--unroll=")) {
      if (!num(*v, C.unroll))
        return false;
    } else if (a == "--print-ir")
      C.print_ir = true;
    else if (a == "--opt-diff")
      C.opt_diff_fn = 0; // default: main
    else if (auto v = val("--opt-diff=")) {
      // FN[:PASS] -- show only PASS's diff in the timeline (the split is
      // the value's own grammar; FN itself is a checked conversion now)
      const size_t sep = v->find(':');
      const std::string_view fn_tok =
          sep == std::string_view::npos ? *v : v->substr(0, sep);
      long fn{};
      if (!num(fn_tok, fn))
        return false;
      C.opt_diff_fn = fn;
      if (sep != std::string_view::npos)
        C.opt_diff_pass = std::string(v->substr(sep + 1));
    } else if (a == "--print-bc")
      C.print_bc = true;
    else if (a == "--quiet")
      C.quiet = true;
    else if (auto v = val("--repeats=")) {
      if (!num(*v, C.repeats))
        return false;
    } else if (auto v = val("--steps=")) {
      if (!num(*v, C.steps))
        return false;
    } else if (auto v = val("--cc="))
      C.cc = std::string(*v);
    else if (auto v = val("--stdin="))
      C.stdin_path = std::string(*v);
    else if (auto v = val("--out-dir="))
      C.out_dir = std::string(*v);
    else if (auto v = val("--native-O=")) {
      C.native_O.clear();
      split_commas(std::string(*v), C.native_O);
    } else if (auto v = val("--emit=")) {
      std::vector<std::string> parts{};
      split_commas(std::string(*v), parts);
      for (auto &p : parts) {
        if (p == "c")
          C.emit_c = true;
        else if (p == "c-plain") { // the flat pre-structuring face
          C.emit_c = true;
          C.emit_c_plain = true;
        } else if (p == "asm")
          C.emit_asm = true;
        else if (p == "bc")
          C.emit_bc = true;
        else if (p == "exe")
          C.emit_exe = true;
        else {
          std::printf("unknown --emit target '%s' (c, c-plain, asm, bc, exe)\n",
                      p.c_str());
          return false;
        }
      }
    } else if (a == "-e") {
      if (i + 1 >= args.size()) {
        std::printf("-e needs an argument\n");
        return false;
      }
      C.inline_src = std::string(args[++i]);
    } else if (a == "-o") {
      if (i + 1 >= args.size()) {
        std::printf("-o needs an argument\n");
        return false;
      }
      C.exe_name = std::string(args[++i]);
    } else if (!a.empty() && a[0] == '-') {
      std::printf("unknown option '%.*s' (try --help)\n", int(a.size()),
                  a.data());
      return false;
    } else {
      if (!C.file.empty()) {
        std::printf("multiple input files given ('%s' and '%.*s')\n",
                    C.file.c_str(), int(a.size()), a.data());
        return false;
      }
      C.file = std::string(a);
    }
  }
  return true;
}

// ---- CLI -> PassCfg ---------------------------------------------------------
// The -O preset selects the pass tiers; granular legacy flags and the
// --enable/--disable overrides are applied on top (in that order, so a
// later --disable wins over --enable of the same pass).
static const char *const PASS_NAMES[] = {
    "fold",   "copyprop", "canon",    "cse",   "unreach",  "splice",
    "dce",    "mem2reg",  "trapelim", "licm",  "divmagic", "reassoc",
    "unroll", "lcf",      "inline",   "scctco"};
static bool set_named_pass(PassCfg &p, const std::string &n, bool on,
                           std::string &err) {
  auto eq = [&](const char *s) { return n == s; };
  if (eq("fold"))
    p.p_fold = on;
  else if (eq("copyprop"))
    p.p_copyprop = on;
  else if (eq("canon"))
    p.p_canon = on;
  else if (eq("cse"))
    p.p_cse = on;
  else if (eq("unreach"))
    p.p_unreach = on;
  else if (eq("splice"))
    p.p_splice = on;
  else if (eq("breq"))
    p.p_breq = on;
  else if (eq("dse"))
    p.p_dse = on;
  else if (eq("dce"))
    p.p_dce = on;
  else if (eq("mem2reg"))
    p.p_mem2reg = on;
  else if (eq("trapelim"))
    p.p_trapelim = on;
  else if (eq("licm"))
    p.p_licm = on;
  else if (eq("divmagic"))
    p.p_divmagic = on;
  else if (eq("reassoc"))
    p.p_reassoc = on;
  else if (eq("unroll"))
    p.p_unroll = on;
  else if (eq("lcf"))
    p.p_lcf = on;
  else if (eq("constcall"))
    p.p_constcall = on;
  else if (eq("scctco"))
    p.p_scctco = on;
  else if (eq("tailrec"))
    p.p_tailrec = on;
  else if (eq("cdfold"))
    p.p_cdfold = on;
  else if (eq("ifconv"))
    p.p_ifconv = on;
  else if (eq("sccp"))
    p.p_sccp = on;
  else if (eq("ldelim"))
    p.p_ldelim = on;
  else if (eq("callcse"))
    p.p_callcse = on;
  else if (eq("deadargs"))
    p.p_deadargs = on;
  else if (eq("fnspec"))
    p.p_fnspec = on;
  else if (eq("icf"))
    p.p_icf = on;
  else if (eq("jthread"))
    p.p_jthread = on;
  else if (eq("argpromo"))
    p.p_argpromo = on;
  else if (eq("gvn"))
    p.p_gvn = on;
  else if (eq("unswitch"))
    p.p_unswitch = on;
  else if (eq("lsimp"))
    p.p_lsimp = on;
  else if (eq("taildup"))
    p.p_taildup = on;
  else if (eq("rotate"))
    p.p_rotate = on;
  else if (eq("inline"))
    p.do_inline = on;
  else {
    err = n;
    return false;
  }
  return true;
}
static PassCfg pass_cfg_of(const Cli &C) {
  PassCfg p{};
  p.set_level(C.opt_level < 0 ? 3u : (uint32_t)C.opt_level);
  p.unroll = C.unroll;
  p.fp_limit = C.fp_limit ? C.fp_limit : 24u;
  p.debug = (uint8_t)(C.debug > 3 ? 3 : C.debug);
  p.regalloc = C.regalloc;
  if (C.no_opt)
    p.do_opt = false;
  if (C.no_inline)
    p.do_inline = false;
  if (C.no_scctco)
    p.p_scctco = false;
  if (C.no_reassoc)
    p.p_reassoc = false; // legacy granular flags
  if (C.no_lcf)
    p.p_lcf = false;
  if (C.no_divmagic)
    p.p_divmagic = false;
  std::string err{};
  for (const std::string &s : C.enable_passes)
    if (!set_named_pass(p, s, true, err)) {
      std::printf("unknown pass '%s' (see --help)\n", s.c_str());
      break;
    }
  for (const std::string &s : C.disable_passes)
    if (!set_named_pass(p, s, false, err)) {
      std::printf("unknown pass '%s' (see --help)\n", s.c_str());
      break;
    }
  return p;
}
