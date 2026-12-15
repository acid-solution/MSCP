#include "team.h"
#include "SerialRandom.h"

// Each translation unit has a different namespace. This includes the original
// file-scope tabu tables, AERS regions, MIS scratch space and random stream.
namespace JOIN_SLOT(kernel_, SLOT) {
using namespace std;
struct Elimination { long vertex, parent, first, second; };
static vector<Elimination> forest;
static SerialRandom stream;
static int worker_rand() { return int(stream()); }
static clock_t worker_clock() { return clock_t(team::elapsed() * CLOCKS_PER_SEC); }
[[noreturn]] static void serial_exit(int code) {
    throw runtime_error("serial kernel exit " + to_string(code));
}
static void checkpoint();
static void receive_board();
static void save_previous();
static bool accept_before_deadline();
static team::Result& report = team::results[SLOT-1];
static bool polishing = false;
#undef RAND_MAX
#define RAND_MAX 2147483647
#define clock worker_clock
#define rand worker_rand
#define exit serial_exit
#include "core/util.h"
#include "incremental.h"
#include "core/LS.h"
#undef exit
#undef rand
#undef clock

static vector<long> spare;
static long previous, submitted = LONG_MAX;

// The serial updates rewrite every remaining entry on a strict improvement.
// Swap buffers so an update crossing the deadline cannot destroy the last best.
static void save_previous() {
    previous = best_score;
    best_solution.swap(spare);
}
static bool accept_before_deadline() {
    const double now = team::elapsed();
    const bool inTime = now < team::seconds;
    if (!inTime || best_score == previous) {
        best_solution.swap(spare);
        best_score = previous;
    } else {
        report.found = now;
        if (report.received && !polishing) ++report.continued;
    }
    return inTime;
}

static team::Row reconstruct() {
    team::Row row(best_solution.begin(), best_solution.begin() + vertex_count);
    for (auto p = forest.rbegin(); p != forest.rend(); ++p) {
        if (p->parent >= 0 && row[p->parent] < 0) throw logic_error("missing DP parent");
        row[p->vertex] = p->parent >= 0 && row[p->parent] == p->first ? p->second : p->first;
    }
    team::verify(row, team::Score(best_score) + remove_score);
    return row;
}

static void checkpoint() {
    if (!team::mode || team::expired()) return;
    const bool dirty = best_score < submitted;
    if (!dirty && (SLOT > 6 || team::mode == 1)) return;
    if (SLOT > 6 && team::mode == 1) return;
    const double start = team::elapsed();
    if (dirty) {
        auto candidate = reconstruct();
        if (!team::expired()) {
            team::exchange(SLOT, &candidate);
            submitted = best_score;
            ++report.snapshots;
        }
    } else {
        team::exchange(SLOT, nullptr);
    }
    report.cooperation += team::elapsed() - start;
}

#include "feedback.h"

static void solve() {
    seed = SLOT;
    stream.seed(seed);
    file_name = team::file;
    cutoff = team::seconds;
    begin_time = 0;
    vertex_count = team::graph().size() - 1;
    edge_count = team::edges;
    density = double(edge_count) / vertex_count;
    temp_adjacency_list = adjacency_list;
    configure_graph();
    #include "core/defaults.inc"
    if (reduction_mode != 2 || push_down_mode != 1 || pull_up_mode != 1 || aers_mode != 1)
        throw logic_error("serial innovation disabled");
    build();
    reduction(reduction_mode);
    if (remaining_vertex.size()) init_color(init_mode);
    else best_score = 0;
    if (remove_num == 0) localsearch_mode = 0;
    if (team::opts.delta && SLOT <= 6) dirty.assign(vertex_count+1,1);
    report.found = team::elapsed();
    if (report.found >= team::seconds) throw runtime_error("initialization exceeded wall budget");
    spare.resize(best_solution.size(), -1);
    if (remaining_vertex.size()) {
        checkpoint();
        if (!team::expired()) localsearch(localsearch_mode, cutoff);
    }
    report.stopped = team::elapsed();
    report.score = team::Score(best_score) + remove_score;
    report.colors = reconstruct();
    report.iterations = current_iter;
    report.removed = remove_num;
    report.search = remaining_vertex.size() ? localsearch_mode : -1;
    report.init = init_mode;
    report.aers = aers_search_used;
}
}
#if SLOT == 1
void team::read() {
    kernel_1::read_file(file);
    edges = kernel_1::edge_count;
}
#endif
WORKER(SLOT) { JOIN_SLOT(kernel_, SLOT)::solve(); }
