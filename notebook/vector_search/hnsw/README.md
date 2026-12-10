# HNSW

A small, from-scratch [HNSW](https://arxiv.org/abs/1603.09320) index in [`hnsw.h`](hnsw.h) —
a hierarchy of navigable small-world graphs for approximate nearest-neighbor search
under cosine distance. Nodes land on exponentially sparser layers; search greedily
descends the upper layers, then runs a beam search on layer 0.

![HNSW layers: inserting a vector and finding its links](hnsw.svg)

## Test it

Mock embeddings are a handful of Gaussian clusters in 32 dimensions. The test builds
the index over them and checks self-retrieval and recall@10 against brute force:

```sh
sysunit hnsw          # builds tests/hnsw_test.cpp with sanitizers and runs it
```

```
mock embeddings: 1500 vectors, dim 32, 12 clusters
layers: L0=1500  L1=74  L2=4  L3=1
self-retrieval: 207/215
recall@10 over 100 queries: 0.971
avg query: HNSW 1330 us vs brute force 2196 us
```

## Draw it

[`viz.cpp`](viz.cpp) builds a tiny index on **2D** mock embeddings — so a point's own
coordinates place it in the picture — and writes `hnsw.svg`: one isometric plane per
layer, the links found on each layer, and one inserted vector picked out in blue with
its new neighbors in yellow (the figure above).

```sh
g++ -std=c++20 -O2 viz.cpp -o /tmp/viz && /tmp/viz   # writes hnsw.svg into the cwd
open hnsw.svg
```

## A note on recall

Recall is strong on overlapping clusters (~0.97 above) but **drops on far-apart, tight
clusters**: `shrink_neighbor_list` keeps a node's *closest* M neighbors, so the
long-range links that bridge clusters get pruned away, and a search that descends into
the wrong cluster can't cross back — raising `ef_search` doesn't help. faiss's HNSW uses
a diversity *heuristic* here (keep a far candidate if it opens a new direction) instead
of plain closest-M. Implementing that heuristic is the natural next step.
