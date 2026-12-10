/*
    hnsw_test.cpp -- exercise the HNSW index on mock embeddings.

    run with:   sysunit hnsw
    or by hand: g++ -std=c++17 -O2 hnsw_test.cpp -o /tmp/t && /tmp/t

    the mock data is a handful of Gaussian clusters in D dimensions, each
    cluster pointing in its own direction so that cosine distance tells them
    apart. we check three things:
      - an exact vector finds itself as the nearest neighbor,
      - approximate search agrees with brute force (recall@k), and
      - the empty / degenerate cases don't fall over.
*/
#include "../hnsw.h"
#include <chrono>

using namespace std;
using clk = chrono::steady_clock;

/* ---- a tiny test harness: count checks, keep going, exit non-zero on failure ---- */
static int failures = 0;
static int checks = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            cerr << "  FAIL: " << (msg) << "  [" << #cond << "]\n";        \
        }                                                                  \
    } while (0)

/* same metric the index uses, so brute force and HNSW agree on "nearest" */
static float cosine_distance(const vector<float>& a, const vector<float>& b) {
    float dot = 0, na = 0, nb = 0;
    for (size_t i = 0; i < a.size(); i++) {
        dot += a[i] * b[i];
        na += a[i] * a[i];
        nb += b[i] * b[i];
    }
    if (na == 0 || nb == 0) return 1.0f;
    return 1.0f - dot / (sqrt(na) * sqrt(nb));
}

/* exact top-k by cosine distance, the ground truth we compare against */
static vector<int> brute_force(const vector<vector<float>>& data,
                               const vector<float>& query, int k) {
    vector<pair<float, int>> scored;
    scored.reserve(data.size());
    for (size_t i = 0; i < data.size(); i++)
        scored.push_back({cosine_distance(query, data[i]), (int)i});
    partial_sort(scored.begin(), scored.begin() + min<size_t>(k, scored.size()),
                 scored.end());
    vector<int> ids;
    for (int i = 0; i < k && i < (int)scored.size(); i++)
        ids.push_back(scored[i].second);
    return ids;
}

int main() {
    /* ---- mock embeddings: NC clusters, each a blob around a random direction ---- */
    const int D = 32;          // embedding dimension
    const int NC = 12;         // number of clusters
    const int PER = 125;       // points per cluster
    const int N = NC * PER;    // 1500 vectors
    mt19937 rng(42);
    normal_distribution<float> gauss(0.0f, 1.0f);

    /*
        centers are only moderately separated (0.5) and the blobs overlap a
        little (0.5): closer to how real embeddings sit than far-apart islands.
        well-separated islands are actually the hard case for this index -- its
        neighbor pruning keeps the closest M and drops the long-range links, so
        search can get marooned in the wrong cluster. the README notes this.
    */
    const float SEP = 0.5f, BLOB = 0.5f;
    vector<vector<float>> centers(NC, vector<float>(D));
    for (auto& c : centers)
        for (float& x : c) x = SEP * gauss(rng);

    vector<vector<float>> data;
    vector<int> cluster_of;      // which cluster each vector came from
    data.reserve(N);
    for (int c = 0; c < NC; c++) {
        for (int p = 0; p < PER; p++) {
            vector<float> v(D);
            for (int d = 0; d < D; d++)
                v[d] = centers[c][d] + BLOB * gauss(rng);
            data.push_back(std::move(v));
            cluster_of.push_back(c);
        }
    }

    cout << "mock embeddings: " << N << " vectors, dim " << D << ", "
         << NC << " clusters\n";

    /* ---- build the index ---- */
    HNSW index(16, 200, 64);   // M, ef_construction, ef_search
    auto t0 = clk::now();
    for (int i = 0; i < N; i++) index.insert(i, data[i]);
    auto build_ms =
        chrono::duration<double, milli>(clk::now() - t0).count();
    cout << "built in " << fixed << setprecision(1) << build_ms << " ms\n";

    /* the graph should have grown a few layers, like the HNSW picture */
    auto snap = index.snapshot();
    CHECK((int)snap.nodes.size() == N, "every vector made it into the graph");
    CHECK(snap.max_level >= 1, "the graph has more than one layer");
    vector<int> per_level(snap.max_level + 1, 0);
    for (auto& n : snap.nodes)
        for (int l = 0; l <= n.level; l++) per_level[l]++;
    cout << "layers: ";
    for (int l = 0; l <= snap.max_level; l++)
        cout << "L" << l << "=" << per_level[l] << (l < snap.max_level ? "  " : "\n");

    /* ---- self-retrieval: an inserted vector is its own nearest neighbor ---- */
    int self_hits = 0, self_tries = 0;
    for (int i = 0; i < N; i += 7) {           // sample ~210 of them
        auto got = index.search(data[i], 1);
        self_tries++;
        if (!got.empty() && got[0] == i) self_hits++;
    }
    cout << "self-retrieval: " << self_hits << "/" << self_tries << "\n";
    CHECK((double)self_hits / self_tries >= 0.90,
          "an inserted vector finds itself at k=1 (>= 90%)");

    /* ---- recall@k against brute force over fresh (unseen) queries ---- */
    const int K = 10;
    const int QN = 100;
    double recall_sum = 0;
    double hnsw_us = 0, brute_us = 0;
    for (int q = 0; q < QN; q++) {
        int c = q % NC;                         // perturb a random cluster center
        vector<float> query(D);
        for (int d = 0; d < D; d++)
            query[d] = centers[c][d] + 0.5f * gauss(rng);

        auto ta = clk::now();
        auto approx = index.search(query, K);
        hnsw_us += chrono::duration<double, micro>(clk::now() - ta).count();

        auto tb = clk::now();
        auto exact = brute_force(data, query, K);
        brute_us += chrono::duration<double, micro>(clk::now() - tb).count();

        set<int> truth(exact.begin(), exact.end());
        int hit = 0;
        for (int id : approx) if (truth.count(id)) hit++;
        recall_sum += (double)hit / K;
    }
    double recall = recall_sum / QN;
    cout << "recall@" << K << " over " << QN << " queries: "
         << setprecision(3) << recall << "\n";
    cout << "avg query: HNSW " << setprecision(1) << hnsw_us / QN
         << " us vs brute force " << brute_us / QN << " us\n";
    CHECK(recall >= 0.88, "recall@10 clears 0.88");

    /* ---- degenerate cases ---- */
    {
        HNSW empty;
        CHECK(empty.search({1, 2, 3}, 5).empty(), "search on empty index is empty");
    }
    {
        HNSW one;
        one.insert(7, data[0]);
        auto got = one.search(data[0], 5);
        CHECK(got.size() == 1 && got[0] == 7, "single-node index returns that node");
    }
    {
        // k larger than the dataset: no crash, no duplicates, at most N ids
        auto got = index.search(data[0], N + 50);
        set<int> uniq(got.begin(), got.end());
        CHECK((int)got.size() <= N, "k > N returns at most N ids");
        CHECK(uniq.size() == got.size(), "no duplicate ids in a result");
    }

    cout << "\n" << (checks - failures) << "/" << checks << " checks passed\n";
    if (failures) { cerr << failures << " FAILED\n"; return 1; }
    return 0;
}
