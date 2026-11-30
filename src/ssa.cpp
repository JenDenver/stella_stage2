#include "ssa.h"

#include <map>
#include <set>

#include "dominators.h"

namespace {

struct PendingPhi {
    std::string var;
    std::string name;
    std::vector<json> values;
};

struct Builder {
    Body &body;
    Dominators dom;
    std::map<std::string, std::string> type_of;
    std::set<std::string> used_names;
    std::map<std::string, int> counter;
    std::map<std::string, std::vector<std::string>> stack;
    std::vector<std::vector<PendingPhi>> phis;

    Builder(Body &b) : body(b), dom(compute_dominators(b)), phis(b.blocks.size()) {}

    std::string fresh(const std::string &var) {
        std::string name;
        do
            name = var + "_" + std::to_string(++counter[var]);
        while (used_names.count(name));
        used_names.insert(name);
        return name;
    }

    std::string current(const std::string &var) {
        auto it = stack.find(var);
        if (it == stack.end() || it->second.empty())
            error("variable '" + var + "' is used before it is assigned");
        return it->second.back();
    }

    void rename_operand(json &operand) {
        if (operand.contains("var"))
            operand["var"] = current(operand["var"]);
    }

    void place_phis(const std::vector<std::string> &vars,
                    const std::vector<std::string> &params) {
        std::map<std::string, std::set<int>> def_blocks;
        for (const std::string &p : params)
            def_blocks[p].insert(body.entry);
        for (size_t b = 0; b < body.blocks.size(); b++)
            for (const json &instruction : body.blocks[b].instructions)
                for (const json &result : instruction["results"])
                    def_blocks[result["name"]].insert((int)b);

        for (const std::string &var : vars) {
            std::set<int> &defs = def_blocks[var];
            std::vector<int> work(defs.begin(), defs.end());
            std::set<int> has_phi;
            while (!work.empty()) {
                int x = work.back();
                work.pop_back();
                for (int y : dom.frontier[x]) {
                    if (has_phi.count(y))
                        continue;
                    has_phi.insert(y);
                    PendingPhi phi;
                    phi.var = var;
                    phi.values.assign(body.blocks[y].preds.size(), json());
                    phis[y].push_back(phi);
                    if (!defs.count(y))
                        work.push_back(y);
                }
            }
        }
    }

    void rename(int b) {
        std::vector<std::string> pushed;
        Block &block = body.blocks[b];

        for (PendingPhi &phi : phis[b]) {
            phi.name = fresh(phi.var);
            stack[phi.var].push_back(phi.name);
            pushed.push_back(phi.var);
        }
        for (json &instruction : block.instructions) {
            for (json &arg : instruction["args"])
                rename_operand(arg);
            for (json &result : instruction["results"]) {
                std::string var = result["name"];
                std::string name = fresh(var);
                result["name"] = name;
                stack[var].push_back(name);
                pushed.push_back(var);
            }
        }
        if (block.terminator.contains("args"))
            for (json &arg : block.terminator["args"])
                rename_operand(arg);

        for (int s : block.succs) {
            const std::vector<int> &preds = body.blocks[s].preds;
            for (size_t k = 0; k < preds.size(); k++) {
                if (preds[k] != b)
                    continue;
                for (PendingPhi &phi : phis[s]) {
                    auto it = stack.find(phi.var);
                    if (it != stack.end() && !it->second.empty())
                        phi.values[k] = json{{"var", it->second.back()}};
                }
            }
        }

        for (int child : dom.children[b])
            rename(child);
        for (const std::string &var : pushed)
            stack[var].pop_back();
    }

    void drop_undefined_phis() {
        std::set<std::string> dropped;
        bool changed = true;
        while (changed) {
            changed = false;
            for (std::vector<PendingPhi> &list : phis)
                for (PendingPhi &phi : list) {
                    if (dropped.count(phi.name))
                        continue;
                    for (const json &value : phi.values)
                        if (value.is_null() ||
                            (value.contains("var") && dropped.count(value["var"]))) {
                            dropped.insert(phi.name);
                            changed = true;
                            break;
                        }
                }
        }
        for (std::vector<PendingPhi> &list : phis) {
            std::vector<PendingPhi> kept;
            for (PendingPhi &phi : list)
                if (!dropped.count(phi.name))
                    kept.push_back(phi);
            list = kept;
        }
    }

    void emit_phis() {
        for (size_t b = 0; b < body.blocks.size(); b++) {
            Block &block = body.blocks[b];
            std::vector<json> instructions;
            for (const PendingPhi &phi : phis[b]) {
                json incoming = json::array();
                for (size_t k = 0; k < phi.values.size(); k++)
                    incoming.push_back({{"pred", body.blocks[block.preds[k]].name},
                                        {"value", phi.values[k]}});
                instructions.push_back({{"op", "phi"},
                                        {"results", {{{"name", phi.name},
                                                      {"type", type_of[phi.var]}}}},
                                        {"incoming", incoming}});
            }
            for (json &instruction : block.instructions)
                instructions.push_back(instruction);
            block.instructions = instructions;
        }
    }
};

} // namespace

void build_ssa(Body &body, json &callable) {
    Builder builder(body);
    std::vector<std::string> vars, params;
    for (const json &binding : callable["params"]) {
        builder.type_of[binding["name"]] = binding["type"];
        builder.used_names.insert(binding["name"].get<std::string>());
        builder.stack[binding["name"]].push_back(binding["name"]);
        vars.push_back(binding["name"]);
        params.push_back(binding["name"]);
    }
    for (const json &binding : callable["locals"]) {
        builder.type_of[binding["name"]] = binding["type"];
        builder.used_names.insert(binding["name"].get<std::string>());
        vars.push_back(binding["name"]);
    }

    builder.place_phis(vars, params);
    builder.rename(body.entry);
    builder.drop_undefined_phis();
    builder.emit_phis();
    callable.erase("locals");
}