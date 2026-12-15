// Included in the private kernel namespace. No mutable state crosses workers.
static vector<unsigned char> dirty;
static vector<long> frontier;
static vector<uint64_t> scheduled;
static vector<vector<long>> members;

static inline void mark_changed(long v, bool importing=false) {
    if (!dirty.empty()) dirty[v] = 1;
    if ((importing || polishing) && team::opts.localTabu) {
        if (tabu[v] > current_iter) ++report.tabuCleared;
        tabu[v] = 0;
    }
}

// Only change the greedy visit order. Keep the reduction order, vertex IDs and
// main random stream identical. Leave seed 1 and the MIS entry point alone.
static vector<long> greedy_order() {
    const double start = team::elapsed();
    vector<long> order(remaining_vertex.begin(),remaining_vertex.end());
    SerialRandom draw;
    draw.seed(0x51a70000u + SLOT);
    for (size_t i=order.size(); i>1; --i) swap(order[i-1],order[draw()%i]);
    report.shuffled = order.size();
    report.shuffleTime += team::elapsed()-start;
    return order;
}

// Run the same single-vertex lowering operation in cyclic serial order.
// With a legal coloring, a previously ineligible vertex can become eligible
// only through a neighbor change or the DP max-color frontier.
template<class Visit>
static void lower_pass(long start, Visit visit) {
    const long n = long(remaining_vertex.size());
    const double began = polishing ? team::elapsed() : 0;
    long evaluated = 0;
    if (!polishing || !team::opts.delta) {
        long pos = start;
        for (long k=0; k<n; ++k) {
            visit(remaining_vertex[pos]);
            if (++pos == n) pos=0;
        }
        evaluated = n;
    } else {
        scheduled.assign((n+63)/64,0);
        auto schedule = [&](long v,long after) {
            long k = long(remaining_vertex.index(v))-start;
            if (k<0) k+=n;
            if (k>after) scheduled[k/64] |= uint64_t(1) << (k%64);
        };
        for (long v:valid_node) schedule(v,-1);
        for (long v:frontier) schedule(v,-1);
        long audited = 0;
        auto nodeAt = [&](long k) { return remaining_vertex[(start+k)%n]; };
        // In audit mode run the original operation at every omitted position.
        // Even one missed improving move invalidates the test.
        auto checkOmitted = [&](long end) {
            while (audited<end) {
                long v=nodeAt(audited++), before=vertex_color[v];
                visit(v);
                if (vertex_color[v]!=before) throw logic_error("delta: missed lowering move");
            }
        };
        for (size_t b=0; b<scheduled.size(); ++b) {
            while (scheduled[b]) {
                long k=long(64*b)+__builtin_ctzll(scheduled[b]);
                scheduled[b] &= scheduled[b]-1;
                if (team::audit) { checkOmitted(k); audited=k+1; }
                long v=nodeAt(k), before=vertex_color[v];
                visit(v);
                ++evaluated;
                if (before!=vertex_color[v])
                    for (long u:temp_adjacency_list[v]) schedule(u,k);
            }
        }
        if (team::audit) checkOmitted(n);
    }
    if (polishing) {
        report.passSize+=n;
        report.evaluated+=evaluated;
        report.passTime+=team::elapsed()-began;
    }
}

// The class-swap stage consists only of whole class permutations. Build an
// index at its first profitable swap, merge in original vertex order, then
// permute the lists. Discard the index before the next local search move.
static void indexed_exchange(long a,long b,bool reduced) {
    if (members.empty()) {
        members.resize(max_color+1);
        for (long v:remaining_vertex) members[vertex_color[v]].push_back(v);
    }
    auto& x=members.at(a);
    auto& y=members.at(b);
    size_t i=0,j=0;
    ++report.indexed;
    report.swapVisits+=x.size()+y.size();
    vector<long> reference;
    if (team::audit)
        for (long v:remaining_vertex)
            if (vertex_color[v]==a || vertex_color[v]==b) reference.push_back(v);
    while (i<x.size() || j<y.size()) {
        bool left = j==y.size() || (i<x.size() && remaining_vertex.index(x[i])<remaining_vertex.index(y[j]));
        long v=left ? x[i++] : y[j++];
        if (team::audit && reference.at(i+j-1)!=v) throw logic_error("wrong swap order");
        if (reduced) color_node_reduction(v,left?b:a,false);
        else color_node(v,left?b:a,false);
    }
    if (team::audit && reference.size()!=i+j) throw logic_error("incomplete swap");
    x.swap(y);
}
