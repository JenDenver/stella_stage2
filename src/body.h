#pragma once

#include <ostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using json = nlohmann::json;

[[noreturn]] void error(const std::string &message);

struct Block {
    std::string name;
    std::vector<json> instructions;
    json terminator;
    std::vector<int> preds; // indices into Body::blocks
    std::vector<int> succs;
};

struct Body {
    int entry = 0;
    std::vector<Block> blocks;
};

Body load_body(const json &callable);
void store_body(const Body &body, json &callable);

std::vector<std::string> successor_names(const json &terminator);
void compute_edges(Body &body);
void remove_unreachable(Body &body);

void print_body(const Body &body, std::ostream &out);