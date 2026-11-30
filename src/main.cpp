#include <cstdlib>
#include <iostream>
#include <string>

#include "body.h"
#include "cse.h"
#include "dce.h"
#include "sccp.h"
#include "dominators.h"
#include "lower.h"
#include "ssa.h"

[[noreturn]] void error(const std::string &message) {
    std::cerr << "stage2: " << message << '\n';
    std::exit(1);
}

struct Mode {
    const char *name;
    const char *input_form;
    const char *output_form;
};

static const Mode modes[] = {
    {"ssa", "cfg", "ssa"},
    {"sccp", "ssa", "ssa"},
    {"dce", "ssa", "ssa"},
    {"cse", "ssa", "ssa"},
    {"lower-cfg", "ssa", "cfg"},
    {"pipeline-cfg", "cfg", "cfg"},
};

static const Mode *find_mode(const std::string &name) {
    for (const Mode &mode : modes)
        if (name == mode.name)
            return &mode;
    return nullptr;
}

static json read_unit() {
    json unit = json::parse(std::cin, nullptr, false);
    if (unit.is_discarded())
        error("input is not valid JSON");
    if (!unit.is_object() || !unit.contains("form"))
        error("input is not a Stella IR unit");
    return unit;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: stage2 MODE < input.json > output.json\n"
                     "modes: ssa, sccp, dce, cse, lower-cfg, pipeline-cfg\n";
        return 2;
    }
    const Mode *mode = find_mode(argv[1]);
    if (!mode)
        error(std::string("unknown mode '") + argv[1] + "'");

    json unit = read_unit();
    if (unit["form"] != mode->input_form)
        error(std::string("mode ") + mode->name + " expects form '" +
              mode->input_form + "', got " + unit["form"].dump());

    bool debug = std::getenv("STAGE2_DEBUG") != nullptr;
    for (json &callable : unit["callables"]) {
        Body body = load_body(callable);
        remove_unreachable(body);
        std::string name = mode->name;
        bool pipeline = name == "pipeline-cfg";
        if (name == "ssa" || pipeline)
            build_ssa(body, callable);
        if (name == "sccp" || pipeline)
            run_sccp(body, callable);
        if (name == "cse" || pipeline)
            eliminate_common_subexpressions(body);
        if (name == "dce" || pipeline)
            eliminate_dead_code(body);
        if (name == "lower-cfg" || pipeline)
            lower_to_cfg(body, callable);
        if (debug) {
            std::cerr << callable["name"].get<std::string>() << ": ";
            print_body(body, std::cerr);
            print_dominators(body, compute_dominators(body), std::cerr);
        }
        store_body(body, callable);
    }

    unit["form"] = mode->output_form;
    std::cout << unit.dump() << '\n';
    return 0;
}