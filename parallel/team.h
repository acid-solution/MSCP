#pragma once
#include <bits/stdc++.h>
#include <unistd.h>

namespace team {
using Row = std::vector<int>;
using Graph = std::vector<Row>;
using Clock = std::chrono::steady_clock;
using Score = int64_t;
struct Result {
    Row colors;
    Score score = 0;
    double found = 0, stopped = 0, cooperation = 0;
    long iterations = 0, removed = 0, search = -1, init = -1, aers = 0;
    long snapshots = 0, patches = 0, fusions = 0, patchWins = 0, fusionWins = 0;
};
extern Clock::time_point origin, deadline;
extern std::string file;
extern int seconds, mode;
extern long edges;
extern Result results[10];
Graph& graph();
inline double elapsed() {
    return std::chrono::duration<double>(Clock::now() - origin).count();
}
inline bool expired() { return Clock::now() >= deadline; }
void verify(const Row&, Score);
Score target();
void exchange(int slot, const Row* proposal);
void read();
}
#define JOIN_SLOT_IMPL(x,y) x##y
#define JOIN_SLOT(x,y) JOIN_SLOT_IMPL(x,y)
#define WORKER(i) void JOIN_SLOT(worker,i)()
WORKER(1); WORKER(2); WORKER(3); WORKER(4); WORKER(5);
WORKER(6); WORKER(7); WORKER(8); WORKER(9); WORKER(10);
