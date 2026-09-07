# HPA-Final — Power Plant Placement

Solver for **Minimum Dominating Set** (NP-Complete). A power plant at vertex `v` powers its closed neighborhood `N[v]`; we find the smallest set `S` so every vertex is covered.

## I/O contract

- **Input:** `n\n m\n` then `m` lines of `u v` (0-indexed edges).
- **Output:** binary string of length `n`; bit `i = 1` iff a plant is placed at vertex `i`.
- **Invocation:** `docker run -v data/input:/input -v data/output:/output <image> /input/<in>.txt /output/<out>.out`.
- Grader validates the **last line only** → overwrite with better solutions as they are found.

## Hard constraints

| Rule | Value |
|------|-------|
| Time budget | 3 min full credit, 5 min hard kill |
| Banned libs | OR-Tools, GLPK, PuLP |
| Target HW | Ryzen 5 2600 — 12 threads, AVX2, 16 GB |
| Image size | < 25 MB, < 200 ms startup |
| Flags | `-O3 -march=native -mtune=native -funroll-loops -flto -fopenmp -std=c++20` |

## Pipeline

1. **Preprocess** (`graph.cpp`, `reducer.cpp`) — parse, build closed neighborhoods in a flat `NbhdMatrix` bitset. Reductions: isolated → forced, leaf+pendant → neighbor forced, `N[u] ⊆ N[v]` → `u` excluded.
2. **Decompose** — split into connected components; solve smallest first to tighten the global UB early.
3. **Heuristic UB** (`heuristic.cpp`) — greedy `max |N[v] ∩ uncov|`, then 1-remove and 1-swap local search, then parallel portfolio restart across all threads (distinct RNG seeds, mutex-guarded global best). Budget 0.05–8 s.
4. **Parallel B&B** (`bnb.cpp`) — OpenMP tasks seeded with Stage 3's UB. Per node: unit propagation, dynamic dominance exclusion, candidate skipping. LB = `max(⌈uncov / maxcover⌉, disjoint-packing over allowed dominators)`. `atomic<int> best_size` for pruning, `critical` only when copying the incumbent BitSet.
5. **Safety writes** — all-ones fallback written at load; overwritten after each component and at exit. SIGKILL still leaves a legal answer on disk.

## OpenMP (why and how)

Shared-memory parallelism via `#pragma omp` directives. Used here because the B&B search tree is irregular — subtree sizes vary wildly, so **tasks + work-stealing** load-balance better than a static split. The read-only neighborhood matrix is shared across all 12 threads.

Key constructs:
- `#pragma omp parallel` — fork thread team (heuristic portfolio).
- `#pragma omp task` — one per branch, until cutoff depth `⌈log2(threads)⌉ + 6`.
- `#pragma omp critical` — around full BitSet copy on improvement.
- `#pragma omp atomic` — lock-free int updates for `best_size`.

## Build & run

```bash
make                    # build ./solver with release flags
make test               # validator + brute-force check for small n
docker build -t hpa-final .
docker run -v $(pwd)/inputs:/input -v $(pwd)/outputs:/output \
  hpa-final /input/grid-6-7.txt /output/grid-6-7.out
```

## Core data structure

`BitSet` (owning) + `BitSetView` (non-owning row of `NbhdMatrix`). Three-loop `|=` / `&=` / `and_popcount` kept trivial so GCC auto-vectorizes to AVX2 `VPOR` / `VPAND` under `-march=native`. `__builtin_popcountll` / `__builtin_ctzll` emit hardware `POPCNT` / `TZCNT` only with that flag.

---

## Version recap

| Version | What was added | Why |
|---------|----------------|-----|
| **v1** | Greedy only — pick `argmax \|N[v] ∩ uncov\|` until covered. | Baseline; always produces a valid output within ms. Typically 1–3 vertices over optimum. |
| **v2** | + Preprocessing reductions (isolated / leaf / `N[u] ⊆ N[v]`) and 1-remove / 1-swap local search. | Closes most of the greedy gap on structured graphs (grids, trees); fast enough to stay within budget. |
| **v3** | + Serial **Branch & Bound** seeded with v2's UB. Unit propagation and greedy LB. | Proves optimality on small/medium components; v2 result is the starting incumbent so pruning is aggressive. |
| **v4** | + **OpenMP parallelism**: heuristic portfolio restart across 12 threads, B&B task parallelism with cutoff depth, disjoint-packing LB, dynamic dominance exclusion. Component decomposition smallest-first. | Uses the full Ryzen 2600 and stays under the 3-min deadline on larger inputs. Current submission. |
