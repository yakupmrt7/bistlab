#!/usr/bin/env python3
"""Turns the raw files written by bench/run_orderbook.sh into tables.

Reads  <dir>/env.txt, <dir>/gbench.json, <dir>/latency.txt
Writes <dir>/summary.md and replaces the generated block in docs/design/orderbook.md.

Every number in the output is copied or computed from the raw files; nothing is typed by hand.
"""
import json
import math
import pathlib
import re
import sys

ENGINES = ["sorted_vector", "ladder"]
DOC = pathlib.Path(__file__).resolve().parent.parent / "docs" / "design" / "orderbook.md"
BEGIN = "<!-- BEGIN GENERATED RESULTS (bench/summarize_orderbook.py) -->"
END = "<!-- END GENERATED RESULTS -->"


def read_env(path):
    lines = path.read_text().splitlines()
    return [ln for ln in lines if ln.strip()]


def throughput(gbench):
    """{(engine, workload): {'median': x, 'mean': x, 'stddev': x, 'cv': x}} in commands/second."""
    out = {}
    for b in gbench["benchmarks"]:
        if b.get("run_type") != "aggregate":
            continue
        _, engine, workload = b["run_name"].split("/")
        out.setdefault((engine, workload), {})[b["aggregate_name"]] = b["items_per_second"]
    return out


def latency_rows(path):
    workloads, lat, clock = [], {}, {}
    for line in path.read_text().splitlines():
        parts = line.split("\t")
        if parts[0] != "RESULT":
            continue
        if parts[1] == "clock":
            clock[parts[2]] = parts[3]
        elif parts[1] == "workload":
            workloads.append(dict(zip(
                ["name", "measured", "new", "cancel", "replace", "trades", "rejects", "resting", "bid_levels", "ask_levels"],
                [parts[2]] + [int(x) for x in parts[3:]])))
        else:
            engine, workload, op = parts[1], parts[2], parts[3]
            n, mean, p50, p99, p999, mx = parts[4:10]
            lat[(engine, workload, op)] = dict(n=int(n), mean=float(mean), p50=int(p50), p99=int(p99), p999=int(p999), max=int(mx))
    return workloads, lat, clock


def fmt_rate(x):
    return f"{x / 1e6:.1f}"


def build(dirpath):
    env = read_env(dirpath / "env.txt")
    gbench = json.loads((dirpath / "gbench.json").read_text())
    tp = throughput(gbench)
    workloads, lat, clock = latency_rows(dirpath / "latency.txt")
    names = [w["name"] for w in workloads]

    md = []
    md.append("### Environment\n")
    md.append("Raw: `env.txt`. **Not a Linux x86-64 headline run** unless the lines below say so.\n")
    md.append("```\n" + "\n".join(env) + "\n```\n")

    md.append("### Workloads (measured segment)\n")
    md.append("Derived from `latency.txt` (`RESULT workload` lines); the book columns describe the state after warm-up.\n")
    md.append("| workload | commands | new | cancel | replace | trades | rejects | resting orders | bid levels | ask levels |")
    md.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for w in workloads:
        md.append(f"| {w['name']} | {w['measured']} | {w['new']} | {w['cancel']} | {w['replace']} | {w['trades']} | {w['rejects']} | {w['resting']} | {w['bid_levels']} | {w['ask_levels']} |")
    md.append("")

    md.append("### Throughput (Google Benchmark, median of 5 repetitions, million commands/second)\n")
    md.append("Raw: `gbench.json` (all repetitions and aggregates), `gbench.console.txt`. `cv` is the coefficient of variation across repetitions.\n")
    md.append("| workload | sorted_vector | cv | ladder | cv | ladder / sorted_vector |")
    md.append("|---|---:|---:|---:|---:|---:|")
    ratios = []
    for wl in names:
        a, b = tp[("sorted_vector", wl)], tp[("ladder", wl)]
        ratio = b["median"] / a["median"]
        ratios.append(ratio)
        md.append(f"| {wl} | {fmt_rate(a['median'])} | {100 * a['stddev'] / a['mean']:.1f}% | {fmt_rate(b['median'])} | {100 * b['stddev'] / b['mean']:.1f}% | {ratio:.2f} |")
    geo = math.exp(sum(math.log(r) for r in ratios) / len(ratios))
    md.append(f"| **geometric mean of ratio** | | | | | **{geo:.2f}** |")
    md.append("")

    long_path = dirpath / "gbench_long_segment.json"
    if long_path.exists():
        long_tp = throughput(json.loads(long_path.read_text()))
        md.append("### Sensitivity to the length of the replayed segment (million commands/second, median)\n")
        md.append("Raw: `gbench_long_segment.json`. A 10x longer measured segment (1 000 000 commands, 3 repetitions) "
                  "checks whether the default run is inflated by replaying the same short sequence.\n")
        md.append("| engine | workload | default segment | 10x longer segment | ratio long / default |")
        md.append("|---|---|---:|---:|---:|")
        for (engine, wl), v in sorted(long_tp.items()):
            base = tp[(engine, wl)]["median"]
            md.append(f"| {engine} | {wl} | {fmt_rate(base)} | {fmt_rate(v['median'])} | {v['median'] / base:.2f} |")
        md.append("")

    md.append("### Per-command latency (ns, all command types)\n")
    md.append(f"Raw: `latency.txt`. Clock: steady_clock; back-to-back `now()` pair overhead p50 = {clock.get('overhead_p50_ns')} ns, smallest observable clock step = {clock.get('min_step_ns')} ns. "
              "Values are quantised to that step and include the clock overhead; percentiles are bucket upper bounds (<= 1.6% error above 128 ns).\n")
    md.append("| workload | engine | n | mean | p50 | p99 | p99.9 | max |")
    md.append("|---|---|---:|---:|---:|---:|---:|---:|")
    for wl in names:
        for e in ENGINES:
            r = lat[(e, wl, "All")]
            md.append(f"| {wl} | {e} | {r['n']} | {r['mean']:.1f} | {r['p50']} | {r['p99']} | {r['p999']} | {r['max']} |")
    md.append("")

    md.append("### Mean latency per command type (ns)\n")
    md.append("| workload | engine | New | Cancel | Replace |")
    md.append("|---|---|---:|---:|---:|")
    for wl in names:
        for e in ENGINES:
            md.append(f"| {wl} | {e} | {lat[(e, wl, 'New')]['mean']:.1f} | {lat[(e, wl, 'Cancel')]['mean']:.1f} | {lat[(e, wl, 'Replace')]['mean']:.1f} |")
    md.append("")

    md.append("### Decision-rule inputs (computed)\n")
    worst = min(ratios), max(ratios)
    md.append(f"- geometric mean of ladder/sorted_vector throughput ratio: {geo:.3f}")
    md.append(f"- smallest / largest per-workload ratio: {worst[0]:.3f} / {worst[1]:.3f}")
    md.append(f"- ladder faster in {sum(1 for r in ratios if r > 1)} of {len(ratios)} workloads")
    md.append("")
    return "\n".join(md)


def build_secondary(dirpath):
    """Compact section for an additional run (kept for comparison, not the headline)."""
    env = {ln.split(":", 1)[0]: ln.split(":", 1)[1].strip() for ln in read_env(dirpath / "env.txt") if ":" in ln}
    tp = throughput(json.loads((dirpath / "gbench.json").read_text()))
    workloads, _, clock = latency_rows(dirpath / "latency.txt")
    names = [w["name"] for w in workloads]
    md = [f"### Secondary run: {env.get('cpu', '?')} ({env.get('uname', '?')})\n"]
    md.append(f"Raw: `{dirpath.name}/` (commit `{env.get('commit', '?')[:7]}`, tree {env.get('tree', '?')}, "
              f"compiler {env.get('compiler', '?')}, instance/pinning: {env.get('instance_type', 'n/a')} / {env.get('pinned_cpu', 'none')}). "
              f"Clock step there: {clock.get('min_step_ns')} ns. Full tables: `{dirpath.name}/summary.md`.\n")
    md.append("| workload | sorted_vector (M cmd/s) | ladder (M cmd/s) | ladder / sorted_vector |")
    md.append("|---|---:|---:|---:|")
    ratios = []
    for wl in names:
        a, b = tp[("sorted_vector", wl)]["median"], tp[("ladder", wl)]["median"]
        ratios.append(b / a)
        md.append(f"| {wl} | {fmt_rate(a)} | {fmt_rate(b)} | {b / a:.2f} |")
    geo = math.exp(sum(math.log(r) for r in ratios) / len(ratios))
    md.append(f"| **geometric mean of ratio** | | | **{geo:.2f}** |")
    md.append("")
    return "\n".join(md)


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: summarize_orderbook.py <primary_results_dir> [<secondary_results_dir> ...]")
    d = pathlib.Path(sys.argv[1])
    text = build(d)
    (d / "summary.md").write_text(text + "\n")
    combined = text
    for extra in sys.argv[2:]:
        combined += "\n" + build_secondary(pathlib.Path(extra))
    if DOC.exists():
        doc = DOC.read_text()
        if BEGIN in doc and END in doc:
            head, rest = doc.split(BEGIN, 1)
            _, tail = rest.split(END, 1)
            root = DOC.resolve().parent.parent.parent
            rel = d.resolve().relative_to(root) if d.resolve().is_relative_to(root) else d
            note = f"_Primary tables generated from `{rel}/` by `bench/summarize_orderbook.py`; do not edit by hand._\n\n"
            DOC.write_text(head + BEGIN + "\n" + note + combined + "\n" + END + tail)
            print(f"updated {DOC}")
        else:
            print(f"markers not found in {DOC}; only summary.md written")


if __name__ == "__main__":
    main()
