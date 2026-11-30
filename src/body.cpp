#include "body.h"

#include <map>
#include <set>

Body load_body(const json &callable) {
    Body body;
    for (const json &b : callable["blocks"]) {
        Block block;
        block.name = b["name"];
        for (const json &instruction : b["instructions"])
            block.instructions.push_back(instruction);
        block.terminator = b["terminator"];
        body.blocks.push_back(block);
    }
    std::string entry = callable["entry"];
    bool found = false;
    for (size_t i = 0; i < body.blocks.size(); i++)
        if (body.blocks[i].name == entry) {
            body.entry = (int)i;
            found = true;
        }
    if (!found)
        error("entry block '" + entry + "' not found");
    compute_edges(body);
    return body;
}

void store_body(const Body &body, json &callable) {
    json blocks = json::array();
    for (const Block &block : body.blocks) {
        json b;
        b["name"] = block.name;
        b["instructions"] = block.instructions;
        b["terminator"] = block.terminator;
        blocks.push_back(b);
    }
    callable["entry"] = body.blocks[body.entry].name;
    callable["blocks"] = blocks;
}

std::vector<std::string> successor_names(const json &terminator) {
    std::string op = terminator["op"];
    if (op == "jump")
        return {terminator["target"]};
    if (op == "branch")
        return {terminator["then"], terminator["else"]};
    return {};
}

void compute_edges(Body &body) {
    std::map<std::string, int> index;
    for (size_t i = 0; i < body.blocks.size(); i++)
        index[body.blocks[i].name] = (int)i;
    for (Block &block : body.blocks) {
        block.preds.clear();
        block.succs.clear();
    }
    for (size_t i = 0; i < body.blocks.size(); i++) {
        for (const std::string &name : successor_names(body.blocks[i].terminator)) {
            auto it = index.find(name);
            if (it == index.end())
                error("block '" + name + "' not found");
            body.blocks[i].succs.push_back(it->second);
            body.blocks[it->second].preds.push_back((int)i);
        }
    }
}

void remove_unreachable(Body &body) {
    std::vector<bool> reached(body.blocks.size(), false);
    std::vector<int> stack = {body.entry};
    reached[body.entry] = true;
    while (!stack.empty()) {
        int b = stack.back();
        stack.pop_back();
        for (int s : body.blocks[b].succs)
            if (!reached[s]) {
                reached[s] = true;
                stack.push_back(s);
            }
    }

    std::vector<Block> kept;
    int entry = 0;
    for (size_t i = 0; i < body.blocks.size(); i++) {
        if (!reached[i])
            continue;
        if ((int)i == body.entry)
            entry = (int)kept.size();
        kept.push_back(body.blocks[i]);
    }
    body.blocks = kept;
    body.entry = entry;
    compute_edges(body);

    for (Block &block : body.blocks) {
        std::set<std::string> pred_names;
        for (int p : block.preds)
            pred_names.insert(body.blocks[p].name);
        for (json &instruction : block.instructions) {
            if (instruction["op"] != "phi")
                continue;
            json incoming = json::array();
            for (const json &in : instruction["incoming"])
                if (pred_names.count(in["pred"]))
                    incoming.push_back(in);
            instruction["incoming"] = incoming;
        }
    }
}

void print_body(const Body &body, std::ostream &out) {
    out << "entry " << body.blocks[body.entry].name << '\n';
    for (const Block &block : body.blocks) {
        out << "  " << block.name << ": preds [";
        for (size_t i = 0; i < block.preds.size(); i++)
            out << (i ? " " : "") << body.blocks[block.preds[i]].name;
        out << "] succs [";
        for (size_t i = 0; i < block.succs.size(); i++)
            out << (i ? " " : "") << body.blocks[block.succs[i]].name;
        out << "] " << block.instructions.size() << " instructions, "
            << block.terminator["op"].get<std::string>() << '\n';
    }
}