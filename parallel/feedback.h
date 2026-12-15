// Included inside each isolated solver namespace, after the serial definitions.
// The board stores complete, verified original-graph colorings. Its restriction
// to the core is feasible. DP can only improve the forest for that restriction.
static void audit_import(const team::Row& row) {
    vector<long> counts(color_use_number.size());
    long high = -1;
    map<pair<long,long>, long> penalty;
    for (long v : remaining_vertex) {
        const long c = row[v];
        high = max(high, c);
        ++counts.at(c);
        for (long k = 0; k < long(dp_penalty[v].size()); ++k)
            if (dp_penalty[v][k]) penalty[{c,k}] += dp_penalty[v][k];
        vector<int> hist(color_choice[v].size());
        for (int u : temp_adjacency_list[v]) ++hist.at(row[u]);
        if (c != vertex_color[v] || hist != color_choice[v] || hist.at(c) ||
            conflict_vertex_in_color[v] || conflict_node_queue.exist(v))
            throw logic_error("import: incorrect neighborhood state");
        vector<short> expected;
        const long here = c + get_penalty(v,c);
        for (long k = 0; k < min(here, max_color+2); ++k)
            if (k + get_penalty(v,k) < here && (k >= long(hist.size()) || !hist[k]))
                expected.push_back(k);
        if (expected != good_node_color[v] || valid_node.exist(v) != !expected.empty())
            throw logic_error("import: candidate mismatch");
    }
    if (counts != color_use_number || high != max_color || compute_score_reduction() !=
        cost + long(remaining_vertex.size())) throw logic_error("import: objective mismatch");
    for (long a = 0; a < long(color_penalty_sum.size()); ++a) {
        for (long b = 0; b < long(color_penalty_sum[a].size()); ++b) {
            if (!color_penalty_sum[a][b]) continue;
            if (penalty[{a,b}] != color_penalty_sum[a][b]) throw logic_error("import: penalty mismatch");
            penalty.erase({a,b});
        }
    }
    if (!penalty.empty()) throw logic_error("import: missing DP penalty");
    ++report.audits;
}

static void apply_board(const team::Offer& offer) {
    if (aers_active || edge_conflict || !conflict_node_queue.empty() || strategy_mode != 0)
        throw logic_error("unsafe import boundary");
    const auto& row = *offer.colors;
    const bool use_reduction = localsearch_mode == 1;
    // This is one private batch, never a sequence of scored search moves.
    // Intermediate conflicts during a color swap are invisible to the kernel.
    for (long v : remaining_vertex) {
        const long from = vertex_color[v], to = row[v];
        if (from == to) continue;
        mark_changed(v, true);
        if (team::audit && team::opts.localTabu && tabu[v]!=0)
            throw logic_error("import: stale tabu on changed vertex");
        ++report.changed;
        --color_use_number[from];
        if (to >= long(color_use_number.size())) color_use_number.resize(to+1,0);
        ++color_use_number[to];
        max_color = max(max_color,to);
        cost += (to + get_penalty(v,to)) - (from + get_penalty(v,from));
        if (use_reduction) {
            ensure_color_penalty_sum_size(max(from,to),dp_penalty[v].size());
            for (long k = 0; k < long(dp_penalty[v].size()); ++k) {
                color_penalty_sum[from][k] -= dp_penalty[v][k];
                color_penalty_sum[to][k] += dp_penalty[v][k];
            }
        }
        if (to >= long(color_choice[v].size())) color_choice[v].resize(to+1,0);
        for (int u : temp_adjacency_list[v]) {
            if (!dirty.empty()) dirty[u]=1;
            auto& hist = color_choice[u];
            if (to >= long(hist.size())) hist.resize(to+1,0);
            --hist[from];
            ++hist[to];
        }
        report.neighborUpdates += temp_adjacency_list[v].size();
        vertex_color[v] = to;
        node_score[v] = 0;
    }
    while (max_color >= 0 && !color_use_number[max_color]) --max_color;
    // Both endpoints are legal, so all conflict counters stay zero. The
    // DP candidate frontier depends on the global maximum, even far away.
    const double candidateStart=team::elapsed();
    valid_node.init(vertex_count+1);
    frontier.clear();
    for (long v : remaining_vertex) {
        if (color_choice[v][vertex_color[v]] || conflict_vertex_in_color[v])
            throw logic_error("import: core conflict");
        if (!team::opts.delta) good_node_color[v].clear();
        else if (use_reduction && (get_penalty(v,vertex_color[v])>0 ||
                                  temp_adjacency_list[v].size()>SHRT_MAX)) {
            // A distant max-color change can open a target only if current
            // effective cost exceeds the color. Also retain high-degree rows
            // for which the serial kernel uses a narrowed conflict count.
            dirty[v]=1;
            frontier.push_back(v);
        }
    }
    if (team::opts.delta) {
        #include "core/partial.inc"
    } else {
        report.refreshed += remaining_vertex.size();
        #include "core/candidates.inc"
    }
    report.candidateTime+=team::elapsed()-candidateStart;
    if (team::Score(cost) + long(remaining_vertex.size()) + remove_score > offer.score)
        throw logic_error("import: invalid DP projection");
    if (team::audit) audit_import(row);
}

static void receive_board() {
    auto offer = team::claim(team::Score(best_score) + remove_score);
    if (!offer.colors) return;
    const double start = team::elapsed();
    ++report.received;
    apply_board(offer);
    report.syncTime += team::elapsed() - start;
    if (team::expired()) return;

    // Use the original IEOpt + class adjustment path on the imported coloring.
    // Retain this worker's random stream, iteration clock, tabu rules and history.
    const double polishStart = team::elapsed();
    const auto projected = team::Score(cost) + long(remaining_vertex.size());
    save_previous();
    polishing = true;
    if (localsearch_mode) update_best_solution_reduction();
    else update_best_solution();
    const bool timely = accept_before_deadline();
    polishing = false;
    report.polishTime += team::elapsed() - polishStart;
    if (!timely || best_score >= previous) return;
    if (best_score < projected) {
        ++report.polished;
        report.polishGain += projected - best_score;
    }
    no_impr = 0;
    if (!team::opts.localAers) aers_no_impr = 0;
    else if (aers_no_impr > 0) ++report.keptStalls;
    final_time = report.found;
    // Never echo an unchanged board. A real gain can create a new version.
    if (team::Score(best_score) + remove_score < offer.score) checkpoint();
    else submitted = best_score;
}
