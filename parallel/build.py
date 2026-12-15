"""Build isolated copies of the pinned serial core outside this source tree."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha1, sha256
import json
import os
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
BASE = HERE.parent
PINS = {
    "ReduceColor.cpp": "92aa2b3252988b675f3d88f9d65f14434f453950",
    "basic.h": "cf41e59fbd3b408b90695e1eb486c591915df779",
    "LS.h": "10ae7624f12e304e81f7950b3040ccd5ea75c415",
    "ReduceColor.h": "488cbb3112ec35c2a3be5f243b3aa2e8050b1ddc",
    "aers.h": "aada721347ddb45d5fd2fb9755a0af3c0b864eff",
    "aers_support.h": "40848c4bb1172d9816cda1bc65c39d466110bffb",
    "aers_old.h": "046021577dd79ebc627ec62e82f2a840cce02272",
    "hesa_mis_core.h": "6a117d75044a9f6cbbaea4a69eea85bf9987ca38",
    "util.h": "2692a43aa8db8678d4818514133dc3200850eca7",
    "Makefile": "cd791f2dce90ad2a63939bd26df6178635e4bfaf"
}

def replace_once(s, anchor, replacement):
    if s.count(anchor) != 1:
        raise ValueError("Serial hook mismatch: " + anchor)
    return s.replace(anchor, replacement)

def adapt_updates(s):
    # Preserve the pinned per-vertex code and random start, changing only how
    # we enumerate the lowering pass on a newly received board.
    for name, score in [("update_best_solution", "long score = compute_score();"),
                        ("update_best_solution_reduction", "long score = cost + remaining_vertex.size();")]:
        func = s.index("void " + name + "(){")
        start = s.index("long current_idx = start_index;", func)
        visit = s.index("long current_color = vertex_color[node];", start)
        push = s.index("if (push_down_mode", visit)
        close = s.rindex("}", visit, push)
        body = s[visit:close]
        s = s[:start] + "lower_pass(start_index, [&](long node){\n        " + body + "});\n    " + s[push:]
        swaps = s.index("for (long i = 1; i <= max_color; i++)", start)
        end = s.index(score, swaps)
        s = (s[:swaps] + "const double swap_begin = polishing ? team::elapsed() : 0;\n    "
             + s[swaps:end] + """if (polishing) {
        members.clear();
        report.swapTime += team::elapsed()-swap_begin;
    }
    """ + s[end:])
    s = replace_once(s, "if (color_1 == color_2) return;",
                     """if (color_1 == color_2) return;
    if (polishing && team::opts.indexed) return indexed_exchange(color_1,color_2,false);""")
    s = replace_once(s, "vector<long> nodes_to_swap;",
                     """if (polishing && team::opts.indexed) return indexed_exchange(c1,c2,true);
        vector<long> nodes_to_swap;""")
    for anchor, insert in [("color_choice[v][old_color]--;", "if (!dirty.empty()) dirty[v]=1;"),
                           ("vertex_color[node] = color;", "mark_changed(node);")]:
        if s.count(anchor) != 2:
            raise ValueError("Unexpected recoloring hooks")
        s = s.replace(anchor, insert + "\n        " + anchor)
    pos = s.index("unlock_all_vertices();", s.index("void update_best_solution_reduction(){"))
    s = s[:pos] + "if (!polishing || !team::opts.localTabu) " + s[pos:]
    start = s.index("for (auto v : remaining_vertex){", s.index("void init_color_old(){"))
    end = s.index("finalize_init();", start)
    loop = s[start:end]
    body = loop[loop.index("{")+1:loop.rindex("}")]
    return s[:start] + "auto greedy_visit = [&](long v) {" + body + """};
    if (team::opts.diverse && SLOT!=1) {
        for (long v : greedy_order()) greedy_visit(v);
    } else {
        for (long v : remaining_vertex) greedy_visit(v);
    }
    """ + s[end:]


def prepare(out):
    core = out / "core"
    core.mkdir(parents=True, exist_ok=True)
    for filename, expected in PINS.items():
        raw = (BASE / filename).read_bytes().replace(b"\r\n", b"\n")
        if sha1(b"blob %d\0" % len(raw) + raw).hexdigest() != expected:
            raise ValueError("Review changed serial input before porting: " + filename)
        s = raw.decode()
        if filename == "ReduceColor.cpp":
            # Reuse upstream switch values and small-graph rule verbatim.
            defaults = s[s.index("strategy_mode ="):s.index('if (getenv')]
            small = s[s.index("small_graph_opt_active ="):s.index("begin_time = clock();")]
            (core / "defaults.inc").write_bytes((defaults + small).encode())
            continue
        if filename == "basic.h":
            s = replace_once(s, "vector<vector<int>> adjacency_list;",
                             "const auto& adjacency_list = team::graph();")
        if filename == "ReduceColor.h":
            # Parse and normalize once. The immutable graph is shared, reduced copies private.
            start = s.index("void read_file(")
            split = s.index("if (vertex_count > 100000)", start)
            end = s.index("void build()", split)
            reader = s[start:split]
            reader = replace_once(reader, "ifstream in_file(file_name);",
                "auto& adjacency_list = team::graph();\n    ifstream in_file(file_name);")
            reader = replace_once(reader, "getline(in_file, line);",
                'if (!getline(in_file, line)) throw runtime_error("missing graph header");')
            reader = replace_once(reader, 'while (p != "p");',
                'while (p != "p");\n    if (is.fail() || vertex_count <= 0 || vertex_count >= INT_MAX || edge_count < 0) throw runtime_error("invalid graph size");')
            reader = "\n".join(line for line in reader.splitlines() if "temp_adjacency_list" not in line)
            s = s[:start] + reader + "\n}\nvoid configure_graph(){\n    " + s[split:]
            s = replace_once(s, "remove_score += min1;",
                "forest.push_back({u,parent,c1,c2});\n        remove_score += min1;")
            s = adapt_updates(s)
        if filename == "util.h":
            # Reuse the serial candidate definition, including the DP color frontier.
            candidate = s[s.index("// ============ 4.", s.index("void finalize_init()")):
                          s.index("// ============ 6.", s.index("void finalize_init()"))]
            (core / "candidates.inc").write_bytes(candidate.encode())
            partial = replace_once(candidate, "for (auto v : remaining_vertex){",
                """for (auto v : remaining_vertex){
        if (!dirty[v]) continue;
        dirty[v] = 0;
        ++report.refreshed;
        good_node_color[v].clear();""")
            (core / "partial.inc").write_bytes(partial.encode())
        if filename in ("aers.h", "aers_old.h"):
            s = replace_once(s, "if (edge_conflict == 0 && score < best_score) {",
                """if (team::expired()) return;
        if (edge_conflict == 0 && score < best_score) {
            save_previous();""")
            s = replace_once(s, "final_time = run_time;",
                """if (!accept_before_deadline()) return;
            final_time = run_time;""")
            s = replace_once(s, "            aers_record_success();",
                """            aers_record_success();
            if (aers_active || (team::mode && team::Score(best_score) + remove_score < team::target()))
                checkpoint();""")
            s = replace_once(s, "if (run_time > cutoff) return;",
                """if (team::expired()) return;
        if (SLOT <= 6 && team::mode == team::feedback && !aers_active && edge_conflict == 0) {
            receive_board();
            if (team::expired()) return;
        }""")
        if filename == "aers.h":
            s = replace_once(s, "aers_active = 1;", "aers_active = 1;\n    ++report.regions;")
            for event in ("void aers_build_region(long seed) {", "void aers_stop_region_reduction() {"):
                s = replace_once(s, event, event + "\n    checkpoint();")
        if filename.endswith(".h"):
            (core / filename).write_bytes(s.encode())

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("out", type=Path)
    parser.add_argument("-j", type=int, default=2)
    parser.add_argument("--cxx", default=os.getenv("CXX", "g++"))
    a = parser.parse_args()
    out = a.out.resolve()
    if out == BASE or out == HERE:
        parser.error("supply a separate build directory")
    prepare(out)
    suffix = ".exe" if os.name == "nt" else ""
    flags = [a.cxx, "-std=c++11", "-O3", "-pthread", "-I."]
    def run(args):
        subprocess.run(flags + list(map(str, args)), cwd=out, check=True)
    def compile_slot(i):
        obj = "worker%d.o" % i
        run(["-DSLOT=%d" % i, "-c", HERE / "worker.cpp", "-o", obj])
        return obj
    with ThreadPoolExecutor(max_workers=a.j) as pool:
        objects = list(pool.map(compile_slot, range(1, 11)))
    run([HERE / "main.cpp", *objects, "-o", "ParallelMSCP" + suffix])
    run([HERE / "proof.cpp", "-o", "proof" + suffix])
    subprocess.run([str(out / ("proof" + suffix))], cwd=out, check=True)
    inputs = {f.name: sha256(f.read_bytes()).hexdigest() for f in sorted(HERE.iterdir())
              if f.suffix in (".h", ".cpp", ".py")}
    meta = dict(serial="165c30b0963f6b1c487b12e8c007e2544575cf41", blobs=PINS, sources=inputs, flags=flags,
                compiler=subprocess.check_output([a.cxx, "--version"], text=True).splitlines()[0],
                executable=sha256((out / ("ParallelMSCP" + suffix)).read_bytes()).hexdigest())
    (out / "build.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf8")

if __name__ == "__main__":
    main()
