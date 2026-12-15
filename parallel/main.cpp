#include "team.h"
#include "fusion.h"

namespace team {
using namespace std;
Clock::time_point origin, deadline;
string file;
int seconds, mode;
long edges;
Result results[10];
Graph& graph() {
    static Graph g;
    return g;
}

void verify(const Row& colors, Score expected) {
    if (colors.size()+1 != graph().size()) throw logic_error("wrong graph size");
    Score sum = 0;
    for (size_t i=0; i<colors.size(); ++i) {
        if (colors[i]<0) throw logic_error("uncolored vertex");
        sum += Score(colors[i])+1;
        for (int v : graph()[i])
            if (colors[i]==colors[v]) throw logic_error("original edge conflict");
    }
    if (sum!=expected) throw logic_error("original sum mismatch");
}

using Snapshot = shared_ptr<const Row>;
static mutex gate;
static Snapshot board, pending[4];
static Score boardScore = LLONG_MAX;
static atomic<Score> advertised{LLONG_MAX};
static atomic<Score> available{LLONG_MAX};
bool audit = false;
Options opts;
// Board scores strictly decrease, so the score itself identifies a version.
// Only one receiver continues each version. No lock on the empty fast path.
Offer claim(Score incumbent) {
    Offer result;
    if (available.load(memory_order_relaxed) >= incumbent) return result;
    lock_guard<mutex> lock(gate);
    if (available.load(memory_order_relaxed) < incumbent && !expired()) {
        result.colors = board;
        result.score = boardScore;
        available.store(LLONG_MAX, memory_order_relaxed);
    }
    return result;
}
Score target() { return advertised.load(memory_order_relaxed); }
static double boardTime;
static unsigned cursor;

// Only compare and publish under the lock. A stale candidate must still
// strictly improve the latest board, and is always a complete legal coloring.
static void publish(Row row, long& wins) {
    Score sum = exact_pair::score(row) + Score(row.size());
    verify(row,sum);
    Snapshot next = make_shared<Row>(move(row));
    lock_guard<mutex> lock(gate);
    double now = elapsed();
    if (now < seconds && sum < boardScore) {
        ++wins;
        boardScore = sum;
        advertised.store(sum, memory_order_relaxed);
        boardTime = now;
        board.swap(next);
        if (mode == feedback) available.store(sum, memory_order_relaxed);
    }
}

void exchange(int slot, const Row* proposal) {
    auto& stats = results[slot-1];
    if (slot > 6) {
        Snapshot msg = make_shared<Row>(*proposal);
        lock_guard<mutex> lock(gate);
        pending[slot-7].swap(msg);
        return;
    }
    Snapshot base, donor;
    if (proposal) {
        {
            lock_guard<mutex> lock(gate);
            base = board;
        }
        if (!base) publish(*proposal,stats.patchWins);
        else if (!expired()) {
            ++stats.patches;
            publish(exact_pair::patches(*base,*proposal,graph()),stats.patchWins);
        }
    }
    if (mode < 2 || expired()) return;
    {
        lock_guard<mutex> lock(gate);
        base = board;
        if (!base) return;
        for (int k=0;k<4;++k) {
            unsigned i = cursor++ % 4;
            if (pending[i]) { donor.swap(pending[i]); break; }
        }
    }
    if (donor && !expired()) {
        ++stats.fusions;
        publish(exact_pair::fuse(*base,*donor,graph()),stats.fusionWins);
    }
}

int run(int argc,char** argv) {
    if (argc<5) throw invalid_argument("ParallelMSCP graph seconds independent|shared|full|feedback output.sol [feedback options]");
    file=argv[1];
    size_t used;
    seconds=stoi(argv[2],&used);
    if (used!=strlen(argv[2]) || seconds<=0) throw invalid_argument("positive integer seconds required");
    string method=argv[3];
    audit = getenv("MSCP_AUDIT") && string(getenv("MSCP_AUDIT")) == "1";
    if (method=="feedback") mode=feedback;
    else if (method=="full") mode=2;
    else if (method=="shared") mode=1;
    else if (method!="independent") throw invalid_argument("unknown mode");
    for (int i=5; i<argc; ++i) {
        if (mode!=feedback) throw invalid_argument("options require feedback");
        string flag = argv[i];
        if (flag=="--delta") opts.delta=true;
        else if (flag=="--local-aers") opts.localAers=true;
        else if (flag=="--local-tabu") opts.localTabu=true;
        else if (flag=="--indexed-swaps") opts.indexed=true;
        else if (flag=="--diverse-init") opts.diverse=true;
        else throw invalid_argument("unknown option: " + flag);
    }
    if (ifstream(argv[4])) throw runtime_error("output exists");
    void (*jobs[])()={worker1,worker2,worker3,worker4,worker5,worker6,worker7,worker8,worker9,worker10};
    vector<thread> threads;
    exception_ptr errors[10];
    origin=Clock::now();
    deadline=origin+chrono::seconds(seconds);
    read();
    double readTime=elapsed();
    try {
        for (int i=0;i<10;++i) threads.emplace_back([&,i] {
            try { jobs[i](); }
            catch (...) { errors[i]=current_exception(); }
        });
    } catch (...) {
        for (auto& t:threads) t.join();
        throw;
    }
    for (auto& t:threads) t.join();
    int best=0;
    cout << setprecision(12);
    for (int i=0;i<10;++i) {
        if (errors[i]) rethrow_exception(errors[i]);
        auto& r=results[i];
        if (r.score<results[best].score) best=i;
        cout<<"seed="<<i+1<<" score="<<r.score<<" found="<<r.found<<" stopped="<<r.stopped
            <<" iter="<<r.iterations<<" removed="<<r.removed<<" init="<<r.init
            <<" search="<<r.search<<" aers="<<r.aers<<" snapshots="<<r.snapshots
            <<" patches="<<r.patches<<" board_writes="<<r.patchWins
            <<" fusions="<<r.fusions<<" fusion_writes="<<r.fusionWins
            <<" exchange_s="<<r.cooperation
            <<" received="<<r.received<<" changed="<<r.changed<<" neighbor_updates="<<r.neighborUpdates
            <<" sync_s="<<r.syncTime<<" polish_s="<<r.polishTime
            <<" polished="<<r.polished<<" polish_gain="<<r.polishGain
            <<" continued_improvements="<<r.continued<<" audits="<<r.audits
            <<" refreshed="<<r.refreshed<<" candidates_s="<<r.candidateTime
            <<" evaluated="<<r.evaluated<<" pass_size="<<r.passSize<<" pass_s="<<r.passTime
            <<" indexed_swaps="<<r.indexed<<" swap_visits="<<r.swapVisits<<" swaps_s="<<r.swapTime
            <<" regions="<<r.regions<<" kept_stalls="<<r.keptStalls<<" tabu_cleared="<<r.tabuCleared
            <<" shuffled="<<r.shuffled<<" shuffle_s="<<r.shuffleTime<<'\n';
    }
    auto& privateBest=results[best];
    bool shared = boardScore < privateBest.score;
    auto& colors = shared ? *board : privateBest.colors;
    Score sum = shared ? boardScore : privateBest.score;
    verify(colors,sum);
    ofstream out(argv[4]);
    out << sum << '\n';
    for (int c:colors) out<<c+1<<'\n';
    out.close();
    if (!out) throw runtime_error("failed writing coloring");
    cout<<"mode="<<method<<" seconds="<<seconds<<" DP=2 push_down=1 pull_up=1 AERS=1"
        <<" delta="<<opts.delta<<" local_aers="<<opts.localAers<<" local_tabu="<<opts.localTabu
        <<" indexed_swaps="<<opts.indexed<<" diverse_init="<<opts.diverse<<" audit="<<audit
        <<" read_s="<<readTime<<(mode==feedback?" worker_best=":" private=")<<privateBest.score
        <<" board="<<(board?boardScore:-1)
        <<" best="<<sum<<" found="<<(shared?boardTime:privateBest.found)<<" total_s="<<elapsed()<<endl;
    return 0;
}
}
int main(int argc,char** argv) {
    try { return team::run(argc,argv); }
    catch (const std::exception& e) { std::cerr<<e.what()<<std::endl; return 1; }
}
