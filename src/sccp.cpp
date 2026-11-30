#include "sccp.h"

#include <cstdint>
#include <map>
#include <set>
#include <utility>

namespace {

enum Kind { BOTTOM, CONSTANT, TOP };

struct Value {
    Kind kind = BOTTOM;
    json constant;
};

bool same(const Value &a, const Value &b) {
    return a.kind == b.kind && (a.kind != CONSTANT || a.constant == b.constant);
}

Value meet(const Value &a, const Value &b) {
    if (a.kind == BOTTOM)
        return b;
    if (b.kind == BOTTOM)
        return a;
    if (same(a, b))
        return a;
    return {TOP, nullptr};
}

const std::set<std::string> scalar_ops = {
    "add", "sub", "mul", "div", "rem", "eq", "ne", "lt",
    "le", "gt", "ge", "not", "and", "or", "xor"};

int64_t as_i64(const json &c) { return std::stoll(c["i64"].get<std::string>()); }
json i64(int64_t v) { return {{"i64", std::to_string(v)}}; }
json boolean(bool v) { return {{"bool", v}}; }

json fold(const std::string &op, const std::vector<json> &c) {
    if (op == "not")
        return boolean(!c[0]["bool"].get<bool>());
    if (op == "and" || op == "or" || op == "xor") {
        bool a = c[0]["bool"], b = c[1]["bool"];
        return boolean(op == "and" ? a && b : op == "or" ? a || b : a != b);
    }
    if ((op == "eq" || op == "ne") && c[0].contains("bool"))
        return boolean((c[0] == c[1]) == (op == "eq"));

    int64_t a = as_i64(c[0]), b = as_i64(c[1]);
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    if (op == "add") return i64((int64_t)(ua + ub));
    if (op == "sub") return i64((int64_t)(ua - ub));
    if (op == "mul") return i64((int64_t)(ua * ub));
    if (op == "div" || op == "rem") {
        if (b == 0)
            return nullptr;
        if (a == INT64_MIN && b == -1)
            return i64(op == "div" ? INT64_MIN : 0);
        return i64(op == "div" ? a / b : a % b); // C++ truncates toward zero
    }
    if (op == "eq") return boolean(a == b);
    if (op == "ne") return boolean(a != b);
    if (op == "lt") return boolean(a < b);
    if (op == "le") return boolean(a <= b);
    if (op == "gt") return boolean(a > b);
    if (op == "ge") return boolean(a >= b);
    error("sccp: unknown scalar op '" + op + "'");
}

struct Sccp {
    Body &body;
    std::map<std::string, int> index;               // block name -> index
    std::map<std::string, Value> value;             // SSA name -> lattice value
    std::map<std::string, std::vector<std::pair<int, int>>> users; // k = -1: terminator
    std::set<std::pair<int, int>> executable_edges; // (pred, block)
    std::vector<bool> executable;                   // block was reached
    std::vector<std::pair<int, int>> edge_work;
    std::vector<std::string> value_work;

    explicit Sccp(Body &b) : body(b), executable(b.blocks.size(), false) {}

    Value get(const json &operand) {
        if (operand.contains("var"))
            return value[operand["var"]];
        if (operand.contains("i64") || operand.contains("bool"))
            return {CONSTANT, operand};
        return {TOP, nullptr};
    }

    void set(const std::string &name, const Value &v) {
        if (!same(value[name], v)) {
            value[name] = v;
            value_work.push_back(name);
        }
    }

    void add_edge(int pred, int block) {
        if (executable_edges.insert({pred, block}).second)
            edge_work.push_back({pred, block});
    }

    void visit_instruction(int b, int k) {
        const json &ins = body.blocks[b].instructions[k];
        std::string op = ins["op"];
        if (op == "phi") {
            Value v;
            for (const json &in : ins["incoming"])
                if (executable_edges.count({index[in["pred"]], b}))
                    v = meet(v, get(in["value"]));
            set(ins["results"][0]["name"], v);
        } else if (op == "copy") {
            set(ins["results"][0]["name"], get(ins["args"][0]));
        } else if (scalar_ops.count(op)) {
            std::vector<json> constants;
            bool waiting = false;
            for (const json &arg : ins["args"]) {
                Value v = get(arg);
                if (v.kind == TOP)
                    return set(ins["results"][0]["name"], {TOP, nullptr});
                if (v.kind == BOTTOM)
                    waiting = true;
                constants.push_back(v.constant);
            }
            if (waiting)
                return;
            json c = fold(op, constants);
            set(ins["results"][0]["name"], c.is_null() ? Value{TOP, nullptr} : Value{CONSTANT, c});
        } else {
            for (const json &result : ins["results"])
                set(result["name"], {TOP, nullptr});
        }
    }

    void visit_terminator(int b) {
        const json &t = body.blocks[b].terminator;
        if (t["op"] == "jump") {
            add_edge(b, index[t["target"]]);
        } else if (t["op"] == "branch") {
            Value c = get(t["args"][0]);
            if (c.kind == CONSTANT)
                add_edge(b, index[c.constant["bool"].get<bool>() ? t["then"] : t["else"]]);
            else if (c.kind == TOP) {
                add_edge(b, index[t["then"]]);
                add_edge(b, index[t["else"]]);
            }
        }
    }

    void analyse(const json &callable) {
        for (size_t i = 0; i < body.blocks.size(); i++) {
            index[body.blocks[i].name] = (int)i;
            for (size_t k = 0; k < body.blocks[i].instructions.size(); k++) {
                const json &ins = body.blocks[i].instructions[k];
                if (ins["op"] == "phi") {
                    for (const json &in : ins["incoming"])
                        if (in["value"].contains("var"))
                            users[in["value"]["var"]].push_back({(int)i, (int)k});
                } else {
                    for (const json &arg : ins["args"])
                        if (arg.is_object() && arg.contains("var"))
                            users[arg["var"]].push_back({(int)i, (int)k});
                }
            }
            for (const json &arg : body.blocks[i].terminator.value("args", json::array()))
                if (arg.is_object() && arg.contains("var"))
                    users[arg["var"]].push_back({(int)i, -1});
        }
        for (const json &param : callable["params"])
            value[param["name"]] = {TOP, nullptr};

        edge_work.push_back({-1, body.entry});
        while (!edge_work.empty() || !value_work.empty()) {
            if (!edge_work.empty()) {
                int b = edge_work.back().second;
                edge_work.pop_back();
                if (!executable[b]) {
                    executable[b] = true;
                    for (size_t k = 0; k < body.blocks[b].instructions.size(); k++)
                        visit_instruction(b, (int)k);
                    visit_terminator(b);
                } else {
                    for (size_t k = 0; k < body.blocks[b].instructions.size(); k++)
                        if (body.blocks[b].instructions[k]["op"] == "phi")
                            visit_instruction(b, (int)k);
                }
            } else {
                std::string name = value_work.back();
                value_work.pop_back();
                for (auto [b, k] : users[name])
                    if (executable[b])
                        k < 0 ? visit_terminator(b) : visit_instruction(b, k);
            }
        }
    }

    json substitute(const json &operand) {
        if (operand.is_object() && operand.contains("var")) {
            const Value &v = value[operand["var"]];
            if (v.kind == CONSTANT)
                return v.constant;
        }
        return operand;
    }

    void rewrite() {
        for (Block &block : body.blocks) {
            std::vector<json> kept;
            for (json ins : block.instructions) {
                if (ins["results"].size() == 1 && value[ins["results"][0]["name"]].kind == CONSTANT)
                    continue;
                if (ins["op"] == "phi")
                    for (json &in : ins["incoming"])
                        in["value"] = substitute(in["value"]);
                else
                    for (json &arg : ins["args"])
                        arg = substitute(arg);
                kept.push_back(ins);
            }
            block.instructions = kept;

            json &t = block.terminator;
            if (t.contains("args"))
                for (json &arg : t["args"])
                    arg = substitute(arg);
            if (t["op"] == "branch" && t["args"][0].contains("bool")) {
                std::string target = t["args"][0]["bool"].get<bool>() ? t["then"] : t["else"];
                t = {{"op", "jump"}, {"target", target}};
            }
        }
        compute_edges(body);
        remove_unreachable(body);
    }
};

} // namespace

void run_sccp(Body &body, const json &callable) {
    Sccp sccp(body);
    sccp.analyse(callable);
    sccp.rewrite();
}