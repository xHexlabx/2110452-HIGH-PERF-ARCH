# 2110452 - High Performance Architecture

Coursework for **2110452 (High Performance Architecture)**, Chulalongkorn University.
The course is about making a single machine go fast: what the hardware actually does
with your loops, and how much of the gap between "correct" and "fast" you can close by
writing code that fits the architecture.

## Contents

| Directory | What it is |
|-----------|------------|
| [`vectorization/`](vectorization) | Auto-vectorization experiments — the same kernel written so the compiler can and cannot use SIMD, measured against each other. |
| [`final/`](final) | **Final project — Power Plant Placement.** An exact + heuristic solver for Minimum Dominating Set, shipped as a Docker image and graded on wall-clock. |

## Final project

Formerly the standalone `HPA-Final` repository; merged here with its history intact so
the course lives in one place. See [`final/README.md`](final/README.md) for the I/O
contract, the grading constraints, and how to build and run the solver.

Its Docker image is built and pushed by
[`.github/workflows/docker-publish.yml`](.github/workflows/docker-publish.yml), which
runs from the repository root but builds with `final/` as its context. The workflow
needs the `DOCKERHUB_USERNAME` and `DOCKERHUB_TOKEN` secrets.
