/*
simplified implementation of HNSW

references:
    https://github.com/facebookresearch/faiss/blob/main/faiss/impl/HNSW.cpp
*/
#pragma once
#include <bits/stdc++.h>
using namespace std;

class HNSW {
private:
    mt19937 rng;
    uniform_real_distribution<double> dist{0.0, 1.0};

    /*
        parameters:
        - M: max #connections(neighbors) a node can have each layer above 0
            level 0: 2 * M
        - ef: exploration factor (beam search width)
            ef_construction (insert): find neighbors to connect new node to
            ef_search (search): find neighbors closest to query vector
                higher recall, higher latency
        - level_mult (m_L): 
            level multiplier for how quickly #nodes sink as we go up each layer
            default value: 1/ln(M)
    */
    int M;
    int ef_construction;
    int ef_search;
    double level_mult;

    /*
        assign_probas[l] = probability that a new node stops at level l
        cum_nneighbor_per_level: prefix sum of max neighbors per level
    */
    vector<double> assign_probas;
    vector<int> cum_nneighbor_per_level;

    struct Node {
        int id;
        vector<float> vec;
        int level;
        vector<vector<Node*>> neighbors; // neighbors by level

        Node(int id, const vector<float>& vec, int level) 
            : id(id), vec(vec), level(level), neighbors(level+1) {}
    };

    using Candidate = pair<float, Node*>; // {distance, node}

    /* entry nodes */
    Node* entry_point = nullptr;
    int curr_mx_lvl = -1;

    /* every inserted node, for teardown and introspection (snapshot) */
    vector<Node*> nodes;

    float cosine_distance(const vector<float>& a, const vector<float>& b) const {
        /* cosine distance = 0: identical */
        float dot = 0.0f, norm_a = 0.0f, norm_b = 0.0f;
        for (size_t i = 0; i < a.size(); i++) {
            dot += a[i] * b[i];
            norm_a += a[i] * a[i];
            norm_b += b[i] * b[i];
        }
        if (norm_a == 0.0f || norm_b == 0.0f) return 1.0f;
        return 1.0f - (dot / (sqrt(norm_a) * sqrt(norm_b)));
    }

    int random_level() {
        double f = dist(rng);
        for (size_t level = 0; level < assign_probas.size(); level++) {
            if (f < assign_probas[level]) return level;
            f -= assign_probas[level];
        }
        // happens with exponentially low probability
        return assign_probas.size() - 1;
    }

    void set_default_probas(int M, double level_mult) {
        int nn = 0;
        cum_nneighbor_per_level.push_back(0);
        for (int level = 0;; level++) {
            double proba = exp(-level / level_mult) * (1 - exp(-1 / level_mult));
            if (proba < 1e-9) break;
            assign_probas.push_back(proba);
            nn += level == 0 ? M * 2 : M;
            cum_nneighbor_per_level.push_back(nn);
        }
    }

    int nb_neighbors(int level) const {
        /* number of neighbors */
        return cum_nneighbor_per_level[level + 1] - cum_nneighbor_per_level[level];
    }

    priority_queue<Candidate> search_layer(
        const vector<float>& query, Node* ep, float d_ep, int ef, int level
    ) const {
        unordered_set<Node*> visited;
        priority_queue<Candidate, vector<Candidate>, greater<Candidate>> candidates; // min-heap
        priority_queue<Candidate> results;

        visited.insert(ep);
        candidates.push({d_ep, ep});
        results.push({d_ep, ep});

        while (!candidates.empty()) {
            auto [cur_d, cur] = candidates.top();
            if (cur_d > results.top().first && (int)results.size() >= ef) break;
            candidates.pop();

            for (Node* nei : cur->neighbors[level]) {
                if (visited.count(nei)) continue;
                visited.insert(nei);

                float d = cosine_distance(query, nei->vec);
                if (d >= results.top().first && (int)results.size() >= ef) continue;

                candidates.push({d, nei});
                results.push({d, nei});

                if ((int)results.size() > ef) results.pop(); // evict farthest
            }
        }

        return results;
    }

    vector<Node*> shrink_neighbor_list(priority_queue<Candidate>& candidates, size_t max_size) const {
        /* prune candidates down to at most max_size neighbors */
        while (candidates.size() > max_size) candidates.pop();
        vector<Node*> res;
        res.reserve(candidates.size());
        while (!candidates.empty()) {
            res.push_back(candidates.top().second);
            candidates.pop();
        }
        reverse(res.begin(), res.end()); // closest first
        return res;
    }

    void add_link(Node* src, Node* dst, int level) const {
        /* add new edges to neighbors when insert a new node */
        auto& neis = src->neighbors[level];
        neis.push_back(dst);

        size_t max_m = nb_neighbors(level);
        if (neis.size() <= max_m) return;

        priority_queue<Candidate> cands; // candidates
        for (Node* nei : neis) cands.push({cosine_distance(nei->vec, src->vec), nei});
        neis = shrink_neighbor_list(cands, max_m);
    }

public:
    HNSW(int M = 16, int ef_construction = 200, int ef_search = 50) :   
        rng(12345), 
        M(M), 
        ef_construction(ef_construction), 
        ef_search(ef_search),
        level_mult(1.0 / log((double)M))
    {
        set_default_probas(M, level_mult);
    }

    ~HNSW() { for (Node* n : nodes) delete n; }

    /* raw owning pointers, so copying would double-free: forbid it */
    HNSW(const HNSW&) = delete;
    HNSW& operator=(const HNSW&) = delete;

    void insert(int id, const vector<float>& vec) {
        int node_lvl = random_level();
        Node* new_node = new Node(id, vec, node_lvl);
        nodes.push_back(new_node);

        if (entry_point == nullptr) {
            entry_point = new_node;
            curr_mx_lvl = node_lvl;
            return;
        }

        Node* cur = entry_point;
        float cur_d = cosine_distance(vec, cur->vec);
        
        // phase 1: greedy descend above node_lvl
        for (int l = curr_mx_lvl; l > node_lvl; l--) {
            auto res = search_layer(vec, cur, cur_d, 1, l);
            cur_d = res.top().first;
            cur = res.top().second;
        }

        // phase 2: beam search and link from min(node_lvl, curr_mx_lvl) down to 0
        for (int l = min(node_lvl, curr_mx_lvl); l >= 0; l--) {
            auto res = search_layer(vec, cur, cur_d, ef_construction, l);
            vector<Node*> selected = shrink_neighbor_list(res, nb_neighbors(l));

            for (Node* nei : selected) {
                add_link(new_node, nei, l);
                add_link(nei, new_node, l);
            }

            if (!selected.empty()) {
                cur = selected[0];
                cur_d = cosine_distance(vec, cur->vec);
            }
        }

        if (node_lvl > curr_mx_lvl) {
            entry_point = new_node;
            curr_mx_lvl = node_lvl;
        }
    }

    vector<int> search(const vector<float>& query, int k) const {
        if (entry_point == nullptr) return {};

        Node* cur = entry_point;
        float cur_d = cosine_distance(query, cur->vec);

        for (int l = curr_mx_lvl; l >= 1; l--) {
            auto res = search_layer(query, cur, cur_d, 1, l);
            cur_d = res.top().first;
            cur = res.top().second;
        }

        auto res = search_layer(query, cur, cur_d, max(ef_search, k), 0);

        while ((int)res.size() > k) res.pop();

        vector<int> ids;
        ids.reserve(res.size());
        while (!res.empty()) {
            ids.push_back(res.top().second->id);
            res.pop();
        }
        reverse(ids.begin(), ids.end()); // closest first
        return ids;
    }

    /*
        introspection, for tests and visualization:
        a read-only picture of the graph as it stands now.
    */
    struct NodeInfo { int id; vector<float> vec; int level; };
    struct EdgeInfo { int level; int from; int to; }; // directed, as stored
    struct Snapshot {
        vector<NodeInfo> nodes;
        vector<EdgeInfo> edges;
        int entry_id = -1;
        int max_level = -1;
    };

    Snapshot snapshot() const {
        Snapshot s;
        s.entry_id = entry_point ? entry_point->id : -1;
        s.max_level = curr_mx_lvl;
        for (Node* n : nodes) {
            s.nodes.push_back({n->id, n->vec, n->level});
            for (int l = 0; l <= n->level; l++)
                for (Node* nei : n->neighbors[l])
                    s.edges.push_back({l, n->id, nei->id});
        }
        return s;
    }
};