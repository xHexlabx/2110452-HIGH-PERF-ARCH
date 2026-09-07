#include "heuristic.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <numeric>
#include <queue>
#include <random>
#include <vector>

#ifdef _OPENMP
#  include <omp.h>
#endif

// ---------- Greedy ---------------------------------------------------------

BitSet greedy_dominating_set(const Graph& g,
                             const BitSet* forced,
                             const BitSet* excluded) {
    const int n = g.n;
    BitSet solution(n);
    BitSet uncovered = g.all_mask;

    if (forced) {
        forced->for_each_set([&](int v) {
            solution.set(v);
            uncovered.and_not(g.closed_nbhd[v]);
        });
    }

    while (uncovered.any()) {
        int best_v = -1, best_gain = 0;
        for (int v = 0; v < n; ++v) {
            if (solution.test(v)) continue;
            if (excluded && excluded->test(v)) continue;
            int gain = g.closed_nbhd[v].and_popcount(uncovered);
            if (gain > best_gain) {
                best_gain = gain;
                best_v = v;
            }
        }
        if (best_v < 0) {
            // All remaining "allowed" candidates give zero gain — fall back
            // to any vertex that covers a still-uncovered slot (including
            // excluded ones) to guarantee a valid solution.
            for (int v = 0; v < n; ++v) {
                if (solution.test(v)) continue;
                int gain = g.closed_nbhd[v].and_popcount(uncovered);
                if (gain > best_gain) { best_gain = gain; best_v = v; }
            }
            if (best_v < 0) break;
        }
        solution.set(best_v);
        uncovered.and_not(g.closed_nbhd[best_v]);
    }
    return solution;
}

// ---------- Dominator counts ----------------------------------------------
// count[u] = | {v ∈ S : u ∈ N[v]} | = how many vertices in S dominate u.

static std::vector<int> compute_dominator_counts(const Graph& g, const BitSet& S) {
    std::vector<int> cnt(g.n, 0);
    S.for_each_set([&](int v) {
        g.closed_nbhd[v].for_each_set([&](int u) { ++cnt[u]; });
    });
    return cnt;
}

// A vertex v ∈ S is removable iff every u ∈ N[v] has cnt[u] ≥ 2.
static bool is_removable(const Graph& g, int v, const std::vector<int>& cnt) {
    bool ok = true;
    g.closed_nbhd[v].for_each_set_until([&](int u) {
        if (cnt[u] < 2) { ok = false; return false; }
        return true;
    });
    return ok;
}

static void remove_vertex(const Graph& g, int v, BitSet& S, std::vector<int>& cnt) {
    S.reset(v);
    g.closed_nbhd[v].for_each_set([&](int u) { --cnt[u]; });
}

static void add_vertex(const Graph& g, int v, BitSet& S, std::vector<int>& cnt) {
    S.set(v);
    g.closed_nbhd[v].for_each_set([&](int u) { ++cnt[u]; });
}

// ---------- 1-remove local search -----------------------------------------

void local_search_remove(const Graph& g, BitSet& S, const BitSet* forced) {
    auto cnt = compute_dominator_counts(g, S);
    bool improved = true;
    while (improved) {
        improved = false;
        for (int v = 0; v < g.n; ++v) {
            if (!S.test(v)) continue;
            if (forced && forced->test(v)) continue;
            if (is_removable(g, v, cnt)) {
                remove_vertex(g, v, S, cnt);
                improved = true;
            }
        }
    }
}

// ---------- 1-swap + chained remove ---------------------------------------
//
// Try: for each v in S, find some w ∉ S such that swapping (remove v, add w)
// keeps coverage AND enables a second removal in the new configuration.
// Net change: -1. O(n²) per pass — fine as a refinement on top of greedy.

bool try_swap_improve(const Graph& g, BitSet& S, const BitSet* forced,
                      const BitSet* excluded) {
    auto cnt = compute_dominator_counts(g, S);
    const int n = g.n;
    bool improved_any = false;

    for (int v = 0; v < n; ++v) {
        if (!S.test(v)) continue;
        if (forced && forced->test(v)) continue;

        // Collect vertices that would become uncovered if v leaves.
        std::vector<int> need;
        g.closed_nbhd[v].for_each_set([&](int u) {
            if (cnt[u] == 1) need.push_back(u);
        });

        for (int w = 0; w < n; ++w) {
            if (w == v) continue;
            if (S.test(w)) continue;
            if (excluded && excluded->test(w)) continue;

            // w must dominate every "need" vertex.
            bool covers = true;
            for (int u : need) {
                if (!g.closed_nbhd[w].test(u)) { covers = false; break; }
            }
            if (!covers) continue;

            // Apply swap tentatively.
            remove_vertex(g, v, S, cnt);
            add_vertex(g, w, S, cnt);

            // Is any other vertex now removable?
            int extra = -1;
            for (int x = 0; x < n; ++x) {
                if (!S.test(x)) continue;
                if (forced && forced->test(x)) continue;
                if (is_removable(g, x, cnt)) { extra = x; break; }
            }
            if (extra >= 0) {
                remove_vertex(g, extra, S, cnt);
                improved_any = true;
                break; // restart outer loop with fresh S
            }

            // Undo swap — no improvement here.
            remove_vertex(g, w, S, cnt);
            add_vertex(g, v, S, cnt);
        }
        if (improved_any) break;
    }
    return improved_any;
}

// ---------- 2-for-1 swap (drop 2, add 1) ----------------------------------
//
// For each pair (v1, v2) ⊂ S with neither forced, compute the set of
// vertices that would become uncovered if both were removed. A single
// replacement w exists iff ⋂_{u ∈ uncov} N[u] contains any non-excluded
// vertex outside S (and ≠ v1, v2). This is a move that neither 1-remove
// nor 1-swap can produce: both intermediate removals are individually
// illegal, but the joint removal + single add net to −1.

bool try_2for1_improve(const Graph& g, BitSet& S,
                       const BitSet* forced, const BitSet* excluded) {
    auto cnt = compute_dominator_counts(g, S);
    std::vector<int> movable;
    movable.reserve(64);
    S.for_each_set([&](int v) {
        if (!forced || !forced->test(v)) movable.push_back(v);
    });
    const int n = g.n;
    BitSet uncov(n);
    BitSet candidates(n);

    for (size_t i = 0; i < movable.size(); ++i) {
        int v1 = movable[i];
        BitSetView N1 = g.closed_nbhd[v1];
        for (size_t j = i + 1; j < movable.size(); ++j) {
            int v2 = movable[j];
            BitSetView N2 = g.closed_nbhd[v2];

            uncov.clear();
            // Iterate N[v1] ∪ N[v2]; mark u as uncov iff cnt[u] - (u∈N[v1])
            // - (u∈N[v2]) reaches 0 after the double removal.
            for (int w = 0; w < N1.nw; ++w) {
                uint64_t bits = N1.data[w] | N2.data[w];
                while (bits) {
                    int b = __builtin_ctzll(bits);
                    int u = w * 64 + b;
                    int dec = (int)(((N1.data[w] >> b) & 1ULL) +
                                    ((N2.data[w] >> b) & 1ULL));
                    if (cnt[u] - dec == 0) uncov.set(u);
                    bits &= bits - 1ULL;
                }
            }

            if (uncov.none()) {
                // Jointly redundant: strictly shouldn't happen after
                // local_search_remove, but fall through and drop both.
                remove_vertex(g, v1, S, cnt);
                remove_vertex(g, v2, S, cnt);
                return true;
            }

            candidates = g.all_mask;
            uncov.for_each_set_until([&](int u) {
                candidates &= g.closed_nbhd[u];
                return candidates.any();
            });
            if (candidates.none()) continue;
            candidates.and_not(S);
            candidates.reset(v1);
            candidates.reset(v2);
            if (excluded) candidates.and_not(*excluded);
            if (candidates.none()) continue;

            int w = candidates.first_set();
            remove_vertex(g, v1, S, cnt);
            remove_vertex(g, v2, S, cnt);
            add_vertex(g, w, S, cnt);
            return true;
        }
    }
    return false;
}

// ---------- 3-for-2 swap (drop 3, add 2) ----------------------------------
//
// Strictly more powerful than 2-for-1: permits pairs (v1, v2) whose joint
// uncov is too large for a single w, but that a pair (w1, w2) can jointly
// cover after introducing a third sacrifice v3. The net size change is −1.
//
// Enumeration: O(|S|³) triples, but we gate on n and prune triples whose
// uncov exceeds twice the graph's max-degree-plus-one (no pair of w's can
// cover more than that). For medium-n grids this is the swap that closes
// the gap from γ+1 to γ.

bool try_3for2_improve(const Graph& g, BitSet& S,
                       const BitSet* forced, const BitSet* excluded) {
    const int n = g.n;
    if (n < 6) return false;

    auto cnt = compute_dominator_counts(g, S);
    std::vector<int> movable;
    S.for_each_set([&](int v) {
        if (!forced || !forced->test(v)) movable.push_back(v);
    });
    if (movable.size() < 3) return false;

    // Upper bound on any single closed neighbourhood, restricted to allowed
    // candidates. Used to prune triples whose uncov can't possibly be
    // covered by a pair.
    int max_cov = 1;
    for (int v = 0; v < n; ++v) {
        if (excluded && excluded->test(v)) continue;
        int c = g.closed_nbhd[v].count();
        if (c > max_cov) max_cov = c;
    }
    const int max_pair_cov = 2 * max_cov;

    BitSet uncov(n);
    BitSet w1_cands(n);
    BitSet w2_cands(n);
    BitSet uncov_rem(n);

    for (size_t a = 0; a < movable.size(); ++a) {
        int v1 = movable[a];
        BitSetView N1 = g.closed_nbhd[v1];
        for (size_t b = a + 1; b < movable.size(); ++b) {
            int v2 = movable[b];
            BitSetView N2 = g.closed_nbhd[v2];
            for (size_t c = b + 1; c < movable.size(); ++c) {
                int v3 = movable[c];
                BitSetView N3 = g.closed_nbhd[v3];

                uncov.clear();
                for (int w = 0; w < N1.nw; ++w) {
                    uint64_t bits = N1.data[w] | N2.data[w] | N3.data[w];
                    while (bits) {
                        int bi = __builtin_ctzll(bits);
                        int u = w * 64 + bi;
                        int dec = (int)(((N1.data[w] >> bi) & 1ULL) +
                                        ((N2.data[w] >> bi) & 1ULL) +
                                        ((N3.data[w] >> bi) & 1ULL));
                        if (cnt[u] - dec == 0) uncov.set(u);
                        bits &= bits - 1ULL;
                    }
                }

                int u_count = uncov.count();
                if (u_count > max_pair_cov) continue;

                if (u_count == 0) {
                    // 3-for-0: shouldn't survive 1-remove, but drop all three.
                    remove_vertex(g, v1, S, cnt);
                    remove_vertex(g, v2, S, cnt);
                    remove_vertex(g, v3, S, cnt);
                    return true;
                }

                // w1 candidates: any vertex covering at least one u ∈ uncov.
                w1_cands.clear();
                uncov.for_each_set([&](int u) {
                    w1_cands |= g.closed_nbhd[u];
                });
                w1_cands.and_not(S);
                w1_cands.reset(v1);
                w1_cands.reset(v2);
                w1_cands.reset(v3);
                if (excluded) w1_cands.and_not(*excluded);
                if (w1_cands.none()) continue;

                int found_w1 = -1, found_w2 = -1;
                bool found_3for1 = false;
                w1_cands.for_each_set_until([&](int w1) {
                    uncov_rem = uncov;
                    uncov_rem.and_not(g.closed_nbhd[w1]);
                    if (uncov_rem.none()) {
                        found_w1 = w1;
                        found_w2 = -1;
                        found_3for1 = true;
                        return false;
                    }
                    w2_cands = g.all_mask;
                    uncov_rem.for_each_set_until([&](int u) {
                        w2_cands &= g.closed_nbhd[u];
                        return w2_cands.any();
                    });
                    if (w2_cands.none()) return true;
                    w2_cands.and_not(S);
                    w2_cands.reset(v1);
                    w2_cands.reset(v2);
                    w2_cands.reset(v3);
                    w2_cands.reset(w1);
                    if (excluded) w2_cands.and_not(*excluded);
                    if (w2_cands.none()) return true;
                    found_w1 = w1;
                    found_w2 = w2_cands.first_set();
                    return false;
                });

                if (found_w1 >= 0) {
                    remove_vertex(g, v1, S, cnt);
                    remove_vertex(g, v2, S, cnt);
                    remove_vertex(g, v3, S, cnt);
                    add_vertex(g, found_w1, S, cnt);
                    if (!found_3for1 && found_w2 >= 0)
                        add_vertex(g, found_w2, S, cnt);
                    return true;
                }
            }
        }
    }
    return false;
}

// ---------- Regional destroy + greedy repair ------------------------------
//
// Pick a BFS ball of radius `radius` around a random seed, clear every
// non-forced S-vertex inside, then rebuild coverage greedily. Regional
// holes give greedy a chance to try different local patterns than the
// one the solution has been optimising around. On grid-like graphs this
// is strictly more effective than the uniform-random perturb, which
// scatters the holes and lets the existing pattern re-seal around them.

static void regional_destroy_repair(const Graph& g, BitSet& S,
                                    std::mt19937& rng, int radius,
                                    const BitSet* forced,
                                    const BitSet* excluded) {
    const int n = g.n;
    if (n == 0) return;

    int seed = (int)(rng() % (uint32_t)n);
    std::vector<int> dist(n, -1);
    std::queue<int> q;
    dist[seed] = 0;
    q.push(seed);
    while (!q.empty()) {
        int v = q.front();
        q.pop();
        if (dist[v] >= radius) continue;
        for (int u : g.adj[v]) {
            if (dist[u] == -1) {
                dist[u] = dist[v] + 1;
                q.push(u);
            }
        }
    }

    for (int v = 0; v < n; ++v) {
        if (dist[v] < 0) continue;
        if (!S.test(v)) continue;
        if (forced && forced->test(v)) continue;
        S.reset(v);
    }

    BitSet dominated(n);
    S.for_each_set([&](int v) { dominated |= g.closed_nbhd[v]; });
    BitSet uncovered = g.all_mask;
    uncovered.and_not(dominated);

    while (uncovered.any()) {
        int best_v = -1, best_gain = 0;
        for (int v = 0; v < n; ++v) {
            if (S.test(v)) continue;
            if (excluded && excluded->test(v)) continue;
            int gain = g.closed_nbhd[v].and_popcount(uncovered);
            if (gain > best_gain) { best_gain = gain; best_v = v; }
        }
        if (best_v < 0) {
            for (int v = 0; v < n; ++v) {
                if (S.test(v)) continue;
                int gain = g.closed_nbhd[v].and_popcount(uncovered);
                if (gain > best_gain) { best_gain = gain; best_v = v; }
            }
            if (best_v < 0) break;
        }
        S.set(best_v);
        uncovered.and_not(g.closed_nbhd[best_v]);
    }
}

// ---------- Randomised restart loop ---------------------------------------

// Randomised greedy rebuild (GRASP-style α-greedy). At each step we pick
// uniformly from vertices whose gain on the current uncovered set is at
// least ⌈alpha · best_gain⌉. alpha=1.0 reduces to strict max; alpha≈0.7
// gives substantial diversification, which is what lets the portfolio
// escape the basin the deterministic greedy collapses to.
static void randomized_greedy_fill(const Graph& g, BitSet& S,
                                   BitSet& uncovered,
                                   double alpha, std::mt19937& rng,
                                   const BitSet* excluded) {
    const int n = g.n;
    std::vector<int> rcl;
    rcl.reserve(64);
    while (uncovered.any()) {
        int best_gain = 0;
        for (int v = 0; v < n; ++v) {
            if (S.test(v)) continue;
            if (excluded && excluded->test(v)) continue;
            int gain = g.closed_nbhd[v].and_popcount(uncovered);
            if (gain > best_gain) best_gain = gain;
        }
        bool ignore_excluded = false;
        if (best_gain == 0) {
            for (int v = 0; v < n; ++v) {
                if (S.test(v)) continue;
                int gain = g.closed_nbhd[v].and_popcount(uncovered);
                if (gain > best_gain) best_gain = gain;
            }
            if (best_gain == 0) break;
            ignore_excluded = true;
        }
        int threshold = (int)std::max(1.0, std::ceil((double)best_gain * alpha));
        rcl.clear();
        for (int v = 0; v < n; ++v) {
            if (S.test(v)) continue;
            if (!ignore_excluded && excluded && excluded->test(v)) continue;
            int gain = g.closed_nbhd[v].and_popcount(uncovered);
            if (gain >= threshold) rcl.push_back(v);
        }
        if (rcl.empty()) break;
        int pick = rcl[(std::size_t)(rng() % (uint32_t)rcl.size())];
        S.set(pick);
        uncovered.and_not(g.closed_nbhd[pick]);
    }
}

// Perturb: remove K random vertices from S, then greedily rebuild. The
// rebuild phase uses α ∈ {0.7, 0.85, 1.0} drawn uniformly per invocation
// — stochastic tie-breaking is what lets parallel threads reach distinct
// basins, and occasional slightly-suboptimal picks help the solution
// escape a single-γ-off ceiling.
static void perturb_and_rebuild(const Graph& g, BitSet& S, std::mt19937& rng,
                                int k, const BitSet* forced,
                                const BitSet* excluded) {
    std::vector<int> in_S;
    S.for_each_set([&](int v) {
        if (!forced || !forced->test(v)) in_S.push_back(v);
    });
    std::shuffle(in_S.begin(), in_S.end(), rng);
    k = std::min(k, (int)in_S.size());
    for (int i = 0; i < k; ++i) S.reset(in_S[i]);

    BitSet dominated(g.n);
    S.for_each_set([&](int v) { dominated |= g.closed_nbhd[v]; });
    BitSet uncovered = g.all_mask;
    uncovered.and_not(dominated);

    static const double alphas[] = {0.70, 0.85, 1.00};
    double alpha = alphas[rng() % 3];
    randomized_greedy_fill(g, S, uncovered, alpha, rng, excluded);
}

BitSet heuristic_pipeline(const Graph& g, const Timer& t, double budget_sec,
                          const BitSet* forced, const BitSet* excluded) {
    double deadline = std::min(t.elapsed() + budget_sec, t.budget() - 1.0);

    BitSet best = greedy_dominating_set(g, forced, excluded);
    local_search_remove(g, best, forced);
    // Size-gate the O(|S|³) 3-for-2 enumeration. On n=300 grids with |S|≈90,
    // one pass is ~700k triples × small per-triple work — tens of ms per pass.
    const bool allow_3for2 = (g.n <= 600);
    bool progress = true;
    while (progress) {
        progress = false;
        while (try_swap_improve(g, best, forced, excluded)) {
            local_search_remove(g, best, forced);
            progress = true;
            if (t.elapsed() >= deadline) return best;
        }
        if (try_2for1_improve(g, best, forced, excluded)) {
            local_search_remove(g, best, forced);
            progress = true;
            if (t.elapsed() >= deadline) return best;
            continue;
        }
        if (allow_3for2 && try_3for2_improve(g, best, forced, excluded)) {
            local_search_remove(g, best, forced);
            progress = true;
            if (t.elapsed() >= deadline) return best;
        }
    }

    // Portfolio: diversify via parallel restarts. Each thread runs its
    // own perturb/rebuild loop with a distinct RNG seed. A shared
    // `best` is updated under a critical section whenever any thread
    // improves on it. If OpenMP is disabled the outer pragma no-ops
    // and we get the original single-threaded behaviour.
    const int patience_each = std::max(50, std::min(2000, g.n * 4));
    std::mutex best_mx;

#ifdef _OPENMP
    int nthreads = omp_get_max_threads();
#else
    int nthreads = 1;
#endif
    // For very small problems the OpenMP team startup is the dominant cost
    // — stay single-threaded when there's no point diversifying.
    if (g.n < 40) nthreads = 1;

#pragma omp parallel num_threads(nthreads)
    {
#ifdef _OPENMP
        int tid = omp_get_thread_num();
#else
        int tid = 0;
#endif
        std::mt19937 local_rng(0x5EEDu + 0x9E3779B1u * (uint32_t)tid);
        BitSet local_best;
        {
            std::lock_guard<std::mutex> lk(best_mx);
            local_best = best; // start from current shared best
        }
        int k = std::max(1, local_best.count() / 5);
        int no_improve = 0;

        while (t.elapsed() < deadline && no_improve < patience_each) {
            BitSet candidate = local_best;
            // Alternate between scattered perturbation and regional destroy:
            // regional is strictly better on grid-like graphs (clustered
            // holes break up repeating patterns), scattered is better on
            // random / irregular graphs. 1-in-2 coin keeps both in rotation.
            bool use_regional = ((local_rng() & 1u) == 0);
            if (use_regional && g.n >= 60) {
                // Radius ≈ √(k) so the ball holds ~k vertices on 2D-like graphs.
                int radius = std::max(1, (int)std::lround(std::sqrt((double)k)));
                radius = std::min(radius, 4);
                regional_destroy_repair(g, candidate, local_rng, radius,
                                        forced, excluded);
            } else {
                perturb_and_rebuild(g, candidate, local_rng, k, forced, excluded);
            }
            local_search_remove(g, candidate, forced);
            bool cand_progress = true;
            while (cand_progress) {
                cand_progress = false;
                if (try_swap_improve(g, candidate, forced, excluded)) {
                    local_search_remove(g, candidate, forced);
                    cand_progress = true;
                }
                if (try_2for1_improve(g, candidate, forced, excluded)) {
                    local_search_remove(g, candidate, forced);
                    cand_progress = true;
                    continue;
                }
                if (allow_3for2 && try_3for2_improve(g, candidate, forced, excluded)) {
                    local_search_remove(g, candidate, forced);
                    cand_progress = true;
                }
            }

            if (candidate.count() < local_best.count() &&
                g.is_valid_solution(candidate)) {
                local_best = candidate;
                k = std::max(1, local_best.count() / 5);
                no_improve = 0;

                // Share improvement with other threads.
                std::lock_guard<std::mutex> lk(best_mx);
                if (local_best.count() < best.count()) {
                    best = local_best;
                }
            } else {
                ++no_improve;
                if ((local_rng() & 7u) == 0)
                    k = std::min(g.n, k + 1);
                // Occasionally pick up improvements another thread made.
                if ((local_rng() & 63u) == 0) {
                    std::lock_guard<std::mutex> lk(best_mx);
                    if (best.count() < local_best.count()) {
                        local_best = best;
                        k = std::max(1, local_best.count() / 5);
                    }
                }
            }
        }

        // Final commit.
        std::lock_guard<std::mutex> lk(best_mx);
        if (local_best.count() < best.count()) best = local_best;
    }
    return best;
}
