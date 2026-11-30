#include "dominators.h"

static std::vector<int> reverse_postorder(const Body &body) {
    std::vector<int> postorder;
    std::vector<bool> visited(body.blocks.size(), false);
    std::vector<std::pair<int, size_t>> stack = {{body.entry, 0}};
    visited[body.entry] = true;
    while (!stack.empty()) {
        int b = stack.back().first;
        size_t &next = stack.back().second;
        const std::vector<int> &succs = body.blocks[b].succs;
        if (next < succs.size()) {
            int s = succs[next++];
            if (!visited[s]) {
                visited[s] = true;
                stack.push_back({s, 0});
            }
        } else {
            postorder.push_back(b);
            stack.pop_back();
        }
    }
    return std::vector<int>(postorder.rbegin(), postorder.rend());
}

Dominators compute_dominators(const Body &body) {
    size_t n = body.blocks.size();
    Dominators dom;
    dom.order = reverse_postorder(body);
    if (dom.order.size() != n)
        error("compute_dominators: body has unreachable blocks");

    std::vector<int> number(n); // position in reverse postorder
    for (size_t i = 0; i < n; i++)
        number[dom.order[i]] = (int)i;

    auto intersect = [&](int a, int b) {
        while (a != b) {
            while (number[a] > number[b])
                a = dom.idom[a];
            while (number[b] > number[a])
                b = dom.idom[b];
        }
        return a;
    };

    dom.idom.assign(n, -1);
    dom.idom[body.entry] = body.entry;
    bool changed = true;
    while (changed) {
        changed = false;
        for (int b : dom.order) {
            if (b == body.entry)
                continue;
            int new_idom = -1;
            for (int p : body.blocks[b].preds) {
                if (dom.idom[p] == -1)
                    continue;
                new_idom = new_idom == -1 ? p : intersect(p, new_idom);
            }
            if (dom.idom[b] != new_idom) {
                dom.idom[b] = new_idom;
                changed = true;
            }
        }
    }

    dom.children.assign(n, {});
    for (int b : dom.order)
        if (b != body.entry)
            dom.children[dom.idom[b]].push_back(b);

    dom.frontier.assign(n, {});
    for (size_t b = 0; b < n; b++) {
        const std::vector<int> &preds = body.blocks[b].preds;
        if (preds.size() < 2)
            continue;
        for (int p : preds)
            for (int r = p; r != dom.idom[b]; r = dom.idom[r])
                dom.frontier[r].insert((int)b);
    }
    return dom;
}

void print_dominators(const Body &body, const Dominators &dom, std::ostream &out) {
    for (int b : dom.order) {
        out << "  " << body.blocks[b].name << ": idom "
            << body.blocks[dom.idom[b]].name << ", DF [";
        bool first = true;
        for (int f : dom.frontier[b]) {
            out << (first ? "" : " ") << body.blocks[f].name;
            first = false;
        }
        out << "]\n";
    }
}