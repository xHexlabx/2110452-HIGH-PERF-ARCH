#pragma once
#include "bitset.hpp"
#include "graph.hpp"
#include "timer.hpp"

// `forced` bits are pre-included; `excluded` bits are never picked.
// Both pointers may be null.
BitSet greedy_dominating_set(const Graph& g,
                             const BitSet* forced = nullptr,
                             const BitSet* excluded = nullptr);

void local_search_remove(const Graph& g, BitSet& S,
                         const BitSet* forced = nullptr);

bool try_swap_improve(const Graph& g, BitSet& S,
                      const BitSet* forced = nullptr,
                      const BitSet* excluded = nullptr);

// Drop 2 vertices from S, add 1 back (net −1). Succeeds iff some pair
// (v1, v2) ⊂ S can be replaced by a single w whose closed neighbourhood
// covers exactly the vertices that would otherwise become uncovered.
// Strictly stronger than 1-swap + 1-remove, and the smallest move that
// can break out of a local optimum where every single vertex is
// necessary but pairs are jointly redundant (e.g. grid graphs that are
// 1-off from the known γ).
bool try_2for1_improve(const Graph& g, BitSet& S,
                       const BitSet* forced = nullptr,
                       const BitSet* excluded = nullptr);

// Drop 3 from S, add ≤ 2 back (net −1 or better). Size-gated inside
// (skipped for very large n where |S|³ enumeration is unaffordable).
bool try_3for2_improve(const Graph& g, BitSet& S,
                       const BitSet* forced = nullptr,
                       const BitSet* excluded = nullptr);

BitSet heuristic_pipeline(const Graph& g, const Timer& t, double budget_sec,
                          const BitSet* forced = nullptr,
                          const BitSet* excluded = nullptr);
