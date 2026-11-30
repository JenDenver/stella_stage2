#include "cse.h"

#include <map>
#include <set>

#include "dominators.h"

namespace {

const std::set<std::string> cse_ops = {
    "copy", "add", "sub", "mul", "eq", "ne", "lt", "le",
    "gt", "ge", "not", "and", "or", "xor"};

struct Cse {
    Body &body;
    Dominators dom;
    std::map<std::string, std::string> table;   // key -> representative name
    std::map<std::string, std::string> replace; // removed name -> representative

    explicit Cse(Body &b) : body(b), dom(compute_dominators(b)) {}

    void rename(json &operand) {
        if (operand.is_object() && operand.contains("var")) {
            auto it = replace.find(operand["var"]);
            if (it != replace.end())
                operand["var"] = it->second;
        }
    }

    void walk(int b) {
        std::vector<std::string> added;
        std::vector<json> kept;
        for (json ins : body.blocks[b].instructions) {
            if (ins["op"] != "phi")
                for (json &arg : ins["args"])
                    rename(arg);
            if (cse_ops.count(ins["op"]) && ins["results"].size() == 1) {
                const json &result = ins["results"][0];
                std::string key = ins["op"].get<std::string>() + " " +
                                  result["type"].dump() + " " + ins["args"].dump();
                auto it = table.find(key);
                if (it != table.end()) {
                    replace[result["name"]] = it->second;
                    continue;
                }
                table[key] = result["name"];
                added.push_back(key);
            }
            kept.push_back(ins);
        }
        body.blocks[b].instructions = kept;

        for (int child : dom.children[b])
            walk(child);

        for (const std::string &key : added)
            table.erase(key);
    }

    void run() {
        walk(body.entry);
        for (Block &block : body.blocks) {
            for (json &ins : block.instructions)
                if (ins["op"] == "phi")
                    for (json &in : ins["incoming"])
                        rename(in["value"]);
                else
                    for (json &arg : ins["args"])
                        rename(arg);
            if (block.terminator.contains("args"))
                for (json &arg : block.terminator["args"])
                    rename(arg);
        }
    }
};

} // namespace

void eliminate_common_subexpressions(Body &body) {
    Cse cse(body);
    cse.run();
}