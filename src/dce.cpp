#include "dce.h"

#include <map>
#include <set>
#include <utility>

namespace {

const std::set<std::string> pure_ops = {
    "copy", "add", "sub", "mul", "eq", "ne", "lt", "le",
    "gt", "ge", "not", "and", "or", "xor", "phi"};

bool is_critical(const json &instruction) {
    std::string op = instruction["op"];
    if (op == "div" || op == "rem") {
        const json &divisor = instruction["args"][1];
        return !(divisor.contains("i64") && std::stoll(divisor["i64"].get<std::string>()) != 0);
    }
    return !pure_ops.count(op);
}

std::vector<std::string> uses(const json &item) {
    std::vector<std::string> names;
    if (item["op"] == "phi") {
        for (const json &in : item["incoming"])
            if (in["value"].contains("var"))
                names.push_back(in["value"]["var"]);
    } else if (item.contains("args")) {
        for (const json &arg : item["args"])
            if (arg.is_object() && arg.contains("var"))
                names.push_back(arg["var"]);
    }
    return names;
}

} // namespace

void eliminate_dead_code(Body &body) {
    using Place = std::pair<int, int>; // block index, instruction index
    std::map<std::string, Place> def;
    for (int b = 0; b < (int)body.blocks.size(); b++)
        for (int k = 0; k < (int)body.blocks[b].instructions.size(); k++)
            for (const json &result : body.blocks[b].instructions[k]["results"])
                def[result["name"]] = {b, k};

    std::set<Place> live;
    std::vector<std::string> work;

    for (int b = 0; b < (int)body.blocks.size(); b++) {
        for (const std::string &name : uses(body.blocks[b].terminator))
            work.push_back(name);
        for (int k = 0; k < (int)body.blocks[b].instructions.size(); k++) {
            const json &instruction = body.blocks[b].instructions[k];
            if (is_critical(instruction)) {
                live.insert({b, k});
                for (const std::string &name : uses(instruction))
                    work.push_back(name);
            }
        }
    }


    while (!work.empty()) {
        std::string name = work.back();
        work.pop_back();
        auto it = def.find(name);
        if (it == def.end() || live.count(it->second))
            continue;
        live.insert(it->second);
        const json &instruction = body.blocks[it->second.first].instructions[it->second.second];
        for (const std::string &used : uses(instruction))
            work.push_back(used);
    }

    for (int b = 0; b < (int)body.blocks.size(); b++) {
        std::vector<json> kept;
        for (int k = 0; k < (int)body.blocks[b].instructions.size(); k++)
            if (live.count({b, k}))
                kept.push_back(body.blocks[b].instructions[k]);
        body.blocks[b].instructions = kept;
    }
}