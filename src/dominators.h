#pragma once

#include <ostream>
#include <set>
#include <vector>

#include "body.h"

struct Dominators {
    std::vector<int> order;                 // reverse postorder of blocks
    std::vector<int> idom;                  // idom[entry] == entry
    std::vector<std::vector<int>> children; // dominator tree
    std::vector<std::set<int>> frontier;    // DF(b)
};

Dominators compute_dominators(const Body &body);
void print_dominators(const Body &body, const Dominators &dom, std::ostream &out);