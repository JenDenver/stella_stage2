#include "lower.h"

#include <set>

namespace {

std::string fresh(std::set<std::string> &used, const std::string &prefix) {
    for (int k = 1;; k++) {
        std::string name = prefix + std::to_string(k);
        if (!used.count(name)) {
            used.insert(name);
            return name;
        }
    }
}

json copy_instruction(const json &value, const std::string &name, const json &type) {
    return {{"op", "copy"}, {"args", {value}}, {"results", {{{"name", name}, {"type", type}}}}};
}

} // namespace

void lower_to_cfg(Body &body, json &callable) {
    std::set<std::string> value_names, block_names;
    json locals = json::array();
    for (const json &binding : callable["params"])
        value_names.insert(binding["name"].get<std::string>());
    for (const Block &block : body.blocks) {
        block_names.insert(block.name);
        for (const json &instruction : block.instructions)
            for (const json &result : instruction["results"]) {
                value_names.insert(result["name"].get<std::string>());
                locals.push_back(result);
            }
    }

    size_t original = body.blocks.size();
    for (size_t b = 0; b < original; b++) {
        std::vector<json> phis, rest;
        for (const json &instruction : body.blocks[b].instructions)
            (instruction["op"] == "phi" ? phis : rest).push_back(instruction);
        if (phis.empty())
            continue;
        body.blocks[b].instructions = rest;

        for (int p : body.blocks[b].preds) {
            std::string pred_name = body.blocks[p].name;

            std::vector<json> copies, finals;
            for (const json &phi : phis) {
                json value;
                for (const json &in : phi["incoming"])
                    if (in["pred"] == pred_name)
                        value = in["value"];
                if (value.is_null())
                    error("phi has no input for predecessor '" + pred_name + "'");
                const json &result = phi["results"][0];
                std::string temp = fresh(value_names, "tmp_");
                locals.push_back({{"name", temp}, {"type", result["type"]}});
                copies.push_back(copy_instruction(value, temp, result["type"]));
                finals.push_back(copy_instruction({{"var", temp}}, result["name"], result["type"]));
            }
            copies.insert(copies.end(), finals.begin(), finals.end());

            if (body.blocks[p].terminator["op"] == "branch") {
                Block split;
                split.name = fresh(block_names, "edge_");
                split.instructions = copies;
                split.terminator = {{"op", "jump"}, {"target", body.blocks[b].name}};
                json &t = body.blocks[p].terminator;
                if (t["then"] == body.blocks[b].name)
                    t["then"] = split.name;
                else
                    t["else"] = split.name;
                body.blocks.push_back(split);
            } else {
                for (const json &copy : copies)
                    body.blocks[p].instructions.push_back(copy);
            }
        }
    }

    compute_edges(body);
    callable["locals"] = locals;
}