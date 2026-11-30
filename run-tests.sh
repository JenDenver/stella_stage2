#!/bin/bash
# Runs every tests/*.sir and examples/*.sir through the modes that accept
# its form. For each output: ir-check, then every request is run and
# compared with its expected file. NAME.check lists required changes:
# "mode: m1 m2 ..." then "+ text" (must be in the SIR) or "- text" (must not).
cd "$(dirname "$0")"
mkdir -p work/t
failures=0

ok()  { echo "ok    $1"; }
bad() { echo "FAIL  $1"; failures=$((failures + 1)); }
norm() { python3 -c 'import json, sys; print(json.dumps(json.load(sys.stdin), sort_keys=True))'; }

# apply IN OUT MODE...: runs the modes one after another
apply() {
    local in=$1 out=$2; shift 2
    cp "$in" "$out"
    for mode in "$@"; do
        ./stage2 "$mode" < "$out" > "$out.next" || return 1
        mv "$out.next" "$out"
    done
}

# run_requests DIR NAME FILE LABEL: every request of the test against FILE
run_requests() {
    local dir=$1 name=$2 file=$3 label=$4
    for request in "$dir/$name.request.json" "$dir/$name".*.request.json; do
        [ -e "$request" ] || continue
        local expected=${request%.request.json}.expected.json
        local got
        got=$(./stella ir-run "$file" --request "$request" | norm)
        if [ "$got" = "$(norm < "$expected")" ]; then
            ok "$label $(basename "$request")"
        else
            bad "$label $(basename "$request"): got $got"
        fi
    done
}

for src in examples/*.sir tests/*.sir; do
    dir=$(dirname "$src")
    name=$(basename "$src" .sir)
    input=work/t/$name.json
    ./stella ir-convert "$src" --to json -o "$input"
    run_requests "$dir" "$name" "$input" "$name [input]"

    if grep -q '^stella-ir 1 cfg' "$src"; then
        chains=("ssa" "ssa sccp" "ssa dce" "ssa cse" "ssa lower-cfg" "pipeline-cfg")
    else
        chains=("sccp" "dce" "cse" "lower-cfg" "lower-cfg pipeline-cfg")
    fi
    for chain in "${chains[@]}"; do
        out=work/t/$name.${chain// /.}.json
        if ! apply "$input" "$out" $chain; then
            bad "$name [$chain] stage2 failed"
            continue
        fi
        if ./stella ir-check "$out" > work/t/check.log 2>&1; then
            ok "$name [$chain] ir-check"
        else
            bad "$name [$chain] ir-check: $(cat work/t/check.log)"
        fi
        run_requests "$dir" "$name" "$out" "$name [$chain]"
    done

    check=$dir/$name.check
    [ -e "$check" ] || continue
    chain=$(sed -n 's/^mode: //p' "$check")
    out=work/t/$name.check.json
    apply "$input" "$out" $chain
    ./stella ir-convert "$out" --to sir -o work/t/$name.check.sir
    while IFS= read -r line; do
        text=${line:2}
        case "$line" in
            "+ "*) grep -qF -- "$text" work/t/$name.check.sir && ok "$name [$chain] has '$text'" || bad "$name [$chain] lacks '$text'" ;;
            "- "*) grep -qF -- "$text" work/t/$name.check.sir && bad "$name [$chain] still has '$text'" || ok "$name [$chain] has no '$text'" ;;
        esac
    done < "$check"
done

echo "failures: $failures"
[ "$failures" -eq 0 ]
