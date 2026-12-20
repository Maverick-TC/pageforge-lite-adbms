#!/usr/bin/env python3
"""Runs the 48 required PageForge Lite experiments and validates every result.

    python3 scripts/run_experiments.py --bin-dir <dir with sim/index_sim> [--out results]

Matrix (Section 6 of the brief): 6 workload/index combinations x frames
{32, 128} x policies {lru, clock, lru2, arc} = 48 runs:
    zipf_reads.trace, scan_pollution.trace, mixed.trace   (sim)
    idx_point.ops on hash, idx_point.ops on btree, idx_range.ops on btree (index_sim)
The tiny checks are run as well but are not part of the 48 rows.

Outputs (under --out):
    experiments.csv     one validated row per run (48 rows)
    tiny_checks.csv     tiny.trace rows + tiny index structure rows
    raw/                exact stdout/stderr of every run, op-stats files
    commands.log        every command line with its exit code
    validation.txt      list of the checks performed and their outcome
Exit status is non-zero if any run fails or any check does not hold.
Only the Python standard library is used.
"""
import argparse
import csv
import os
import re
import shutil
import subprocess
import sys

POLICIES = ["lru", "clock", "lru2", "arc"]
FRAMES = [32, 128]
WORKLOADS = [  # (label, kind, file)
    ("zipf_reads", "trace", "zipf_reads.trace"),
    ("scan_pollution", "trace", "scan_pollution.trace"),
    ("mixed", "trace", "mixed.trace"),
    ("idx_point", "hash", "idx_point.ops"),
    ("idx_point", "btree", "idx_point.ops"),
    ("idx_range", "btree", "idx_range.ops"),
]
BUF_RE = re.compile(r"^(lru|clock|lru2|arc),(\d+),(\d+),(\d+),(\d+),(\d+),(\d\.\d{4})$")
HASH_RE = re.compile(r"^hash,(\d+),(\d+),(\d+),(\d+),(\d+),(\d+)$")
BTREE_RE = re.compile(r"^btree,(\d+),(\d+),(\d+),(\d+),(\d+),(\d+),(\d+)$")

FIELDS = ["workload", "index", "frames", "policy", "hits", "misses", "evictions", "writebacks",
          "hit_ratio", "accesses", "global_depth", "buckets", "splits", "doublings", "height",
          "nodes", "leaf_splits", "internal_splits", "gets_found", "range_keys", "pages_created",
          "lookups", "lookup_page_touches", "touches_per_lookup", "lookup_misses",
          "misses_per_lookup", "insert_page_touches", "scan_page_touches", "structure_line",
          "buffer_line"]


class CheckFailed(Exception):
    pass


def find_exe(bin_dir, name):
    for cand in (name, name + ".exe"):
        for sub in ("", "Release", "RelWithDebInfo", "Debug"):
            p = os.path.join(bin_dir, sub, cand)
            if os.path.isfile(p):
                return os.path.abspath(p)
    raise SystemExit("cannot find %s in %s (build first, see README)" % (name, bin_dir))


def count_trace_lines(path):
    with open(path) as f:
        return sum(1 for line in f if line.strip() and not line.lstrip().startswith("#"))


class Runner:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        self.log = open(os.path.join(out_dir, "commands.log"), "w", newline="\n")

    def run(self, argv, tag):
        proc = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        out = proc.stdout.decode("ascii", "replace")
        err = proc.stderr.decode("utf-8", "replace")
        self.log.write("%s  -> exit %d\n" % (" ".join(_shq(a) for a in argv), proc.returncode))
        if tag:
            with open(os.path.join(self.out_dir, "raw", tag + ".stdout"), "w", newline="\n") as f:
                f.write(out)
            if err:
                with open(os.path.join(self.out_dir, "raw", tag + ".stderr"), "w", newline="\n") as f:
                    f.write(err)
        if proc.returncode != 0:
            raise CheckFailed("%s exited %d: %s" % (" ".join(argv), proc.returncode, err.strip()))
        if err.strip():
            raise CheckFailed("%s wrote to stderr: %s" % (" ".join(argv), err.strip()))
        return out


def _shq(a):
    return "'%s'" % a if (" " in a or not a) else a


def parse_buffer(line, policy, frames):
    m = BUF_RE.match(line)
    if not m:
        raise CheckFailed("bad buffer line %r" % line)
    p, f, hits, misses, ev, wb, ratio = m.groups()
    if p != policy or int(f) != frames:
        raise CheckFailed("buffer line echoes %s,%s, expected %s,%d" % (p, f, policy, frames))
    hits, misses, ev, wb = int(hits), int(misses), int(ev), int(wb)
    total = hits + misses
    want = "%.4f" % (hits / total if total else 0.0)
    if ratio != want:
        raise CheckFailed("hit ratio %s != %s for %r" % (ratio, want, line))
    if ev > misses or wb > ev:
        raise CheckFailed("incoherent counts in %r" % line)
    return dict(hits=hits, misses=misses, evictions=ev, writebacks=wb, hit_ratio=ratio,
                accesses=total)


def read_op_stats(path):
    stats = {}
    with open(path) as f:
        for row in csv.DictReader(f):
            stats[row["op"]] = {k: int(v) for k, v in row.items() if k != "op"}
    return stats


def run_matrix(runner, sim, index_sim, traces, out_dir, rerun):
    rows, checks = [], []
    structure_by_job = {}
    for label, kind, fname in WORKLOADS:
        path = os.path.join(traces, fname)
        for frames in FRAMES:
            for policy in POLICIES:
                tag = "%s_%s_%d_%s" % (label, kind, frames, policy)
                row = {k: "" for k in FIELDS}
                row.update(workload=label, index="" if kind == "trace" else kind,
                           frames=frames, policy=policy)
                if kind == "trace":
                    out = runner.run([sim, path, str(frames), policy], tag)
                    lines = out.split("\n")
                    if len(lines) != 2 or lines[1] != "":
                        raise CheckFailed("%s: expected exactly one line, got %r" % (tag, out))
                    row.update(parse_buffer(lines[0], policy, frames))
                    row["buffer_line"] = lines[0]
                    n = count_trace_lines(path)
                    if row["accesses"] != n:
                        raise CheckFailed("%s: hits+misses %d != %d trace lines" % (tag, row["accesses"], n))
                else:
                    ops_path = os.path.join(out_dir, "raw", tag + ".opstats.csv")
                    out = runner.run([index_sim, path, kind, str(frames), policy,
                                      "--op-stats=" + ops_path], tag)
                    lines = out.split("\n")
                    if len(lines) != 3 or lines[2] != "":
                        raise CheckFailed("%s: expected exactly two lines, got %r" % (tag, out))
                    struct, buf = lines[0], lines[1]
                    row.update(parse_buffer(buf, policy, frames))
                    row["structure_line"], row["buffer_line"] = struct, buf
                    if kind == "hash":
                        m = HASH_RE.match(struct)
                        if not m:
                            raise CheckFailed("%s: bad hash line %r" % (tag, struct))
                        gd, buckets, splits, doublings, found, acc = map(int, m.groups())
                        row.update(global_depth=gd, buckets=buckets, splits=splits,
                                   doublings=doublings, gets_found=found,
                                   pages_created=buckets + 1)  # + directory page 0
                    else:
                        m = BTREE_RE.match(struct)
                        if not m:
                            raise CheckFailed("%s: bad btree line %r" % (tag, struct))
                        h, nodes, ls, isp, found, rk, acc = map(int, m.groups())
                        row.update(height=h, nodes=nodes, leaf_splits=ls, internal_splits=isp,
                                   gets_found=found, range_keys=rk, pages_created=nodes)
                    if acc != row["accesses"]:
                        raise CheckFailed("%s: index accesses %d != hits+misses %d" % (tag, acc, row["accesses"]))
                    st = read_op_stats(ops_path)
                    total_touch = sum(v["page_touches"] for v in st.values())
                    if total_touch != acc:
                        raise CheckFailed("%s: op-stats touches %d != accesses %d" % (tag, total_touch, acc))
                    g = st["get"]
                    row.update(lookups=g["count"], lookup_page_touches=g["page_touches"],
                               touches_per_lookup="%.4f" % (g["page_touches"] / g["count"]),
                               lookup_misses=g["misses"],
                               misses_per_lookup="%.4f" % (g["misses"] / g["count"]),
                               insert_page_touches=st["insert"]["page_touches"],
                               scan_page_touches=st["scan"]["page_touches"])
                    key = (label, kind)
                    sig = (struct, g["page_touches"], st["insert"]["page_touches"])
                    if structure_by_job.setdefault(key, sig) != sig:
                        raise CheckFailed("%s: structure/touches differ across policy/frames" % tag)
                # Every policy fills the pool once, then each miss evicts exactly once.
                if row["evictions"] != row["misses"] - frames:
                    raise CheckFailed("%s: evictions %d != misses - frames" % (tag, row["evictions"]))
                rows.append(row)
    checks.append("all 48 runs exited 0 with empty stderr and strict CSV stdout")
    checks.append("hit_ratio equals round(hits/(hits+misses), 4) in every row")
    checks.append("hits+misses equals trace length (sim) / index accesses (index_sim)")
    checks.append("evictions == misses - frames and writebacks <= evictions in every row")
    checks.append("per-op page touches from --op-stats sum to the reported accesses")
    checks.append("index structure line and per-op touches identical for all 8 policy/frame runs")

    keys = {(r["workload"], r["index"], r["frames"], r["policy"]) for r in rows}
    if len(rows) != 48 or len(keys) != 48:
        raise CheckFailed("expected 48 unique rows, got %d rows / %d unique" % (len(rows), len(keys)))
    checks.append("exactly 48 rows, all (workload, index, frames, policy) cells unique")

    if rerun:
        for r in rows:
            label, kind = r["workload"], (r["index"] or "trace")
            fname = [w[2] for w in WORKLOADS if w[0] == label and w[1] == kind][0]
            path = os.path.join(traces, fname)
            if kind == "trace":
                out = runner.run([sim, path, str(r["frames"]), r["policy"]], None)
                again = out.strip()
            else:
                out = runner.run([index_sim, path, kind, str(r["frames"]), r["policy"]], None)
                again = out.strip().split("\n")[-1]
                if out.split("\n")[0] != r["structure_line"]:
                    raise CheckFailed("non-deterministic structure line for %s" % label)
            if again != r["buffer_line"]:
                raise CheckFailed("non-deterministic output: %r vs %r" % (again, r["buffer_line"]))
        checks.append("second full run of all 48 invocations produced byte-identical output")
    return rows, checks


def run_tiny(runner, sim, index_sim, traces, expected_dir):
    rows, checks = [], []
    gate_a = {"lru": "lru,3,4,20,17,4,0.1667", "clock": "clock,3,3,21,18,4,0.1250",
              "lru2": "lru2,3,9,15,12,3,0.3750", "arc": "arc,3,6,18,15,4,0.2500"}
    for p in POLICIES:
        line = runner.run([sim, os.path.join(traces, "tiny.trace"), "3", p], "tiny_" + p).strip()
        if line != gate_a[p]:
            raise CheckFailed("Gate A %s: got %r, want %r" % (p, line, gate_a[p]))
        rows.append(["tiny.trace", "sim", 3, p, line])
    checks.append("Gate A: all four tiny.trace rows equal Table 5 exactly")
    for kind, want in (("hash", "hash,3,4,2,2,1,30"), ("btree", "btree,3,9,5,1,1,8,56")):
        exp_lines = [l.strip() for l in open(os.path.join(expected_dir, "idx_tiny_%s_page_accesses.txt" % kind))
                     if l.strip() and not l.startswith("#")]
        for p in POLICIES:
            out = runner.run([index_sim, os.path.join(traces, "idx_tiny_%s.ops" % kind), kind, "3", p,
                              "--dump"], "tiny_%s_%s_dump" % (kind, p))
            lines = out.rstrip("\n").split("\n")
            dump, struct, buf = lines[:-2], lines[-2], lines[-1]
            if dump != exp_lines:
                first = next((i for i, (a, b) in enumerate(zip(dump, exp_lines)) if a != b),
                             min(len(dump), len(exp_lines)))
                raise CheckFailed("Gate B %s/%s: dump differs at line %d" % (kind, p, first + 1))
            if struct != want:
                raise CheckFailed("Gate B %s: structure %r != %r" % (kind, struct, want))
            rows.append(["idx_tiny_%s.ops" % kind, kind, 3, p, struct + " | " + buf])
    checks.append("Gate B: both tiny --dump streams equal expected/ line by line for all 4 policies;"
                  " structure lines hash,3,4,2,2,1,30 and btree,3,9,5,1,1,8,56")
    return rows, checks


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap.add_argument("--bin-dir", default=os.path.join(root, "build"))
    ap.add_argument("--out", default=os.path.join(root, "results"))
    ap.add_argument("--traces", default=os.path.join(root, "traces"))
    ap.add_argument("--expected", default=os.path.join(root, "expected"))
    ap.add_argument("--no-rerun", action="store_true", help="skip the determinism rerun")
    args = ap.parse_args()

    sim = find_exe(args.bin_dir, "sim")
    index_sim = find_exe(args.bin_dir, "index_sim")
    raw = os.path.join(args.out, "raw")
    if os.path.isdir(raw):
        shutil.rmtree(raw)
    os.makedirs(raw)
    runner = Runner(args.out)
    try:
        tiny_rows, checks_t = run_tiny(runner, sim, index_sim, args.traces, args.expected)
        rows, checks_m = run_matrix(runner, sim, index_sim, args.traces, args.out, not args.no_rerun)
    except CheckFailed as e:
        print("FAILED: %s" % e, file=sys.stderr)
        return 1
    finally:
        runner.log.close()

    with open(os.path.join(args.out, "experiments.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=FIELDS, lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    with open(os.path.join(args.out, "tiny_checks.csv"), "w", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["input", "program", "frames", "policy", "output"])
        w.writerows(tiny_rows)
    with open(os.path.join(args.out, "validation.txt"), "w", newline="\n") as f:
        f.write("binaries: %s, %s\n" % (sim, index_sim))
        for c in checks_t + checks_m:
            f.write("PASS  %s\n" % c)
    print("OK: %d experiment rows written to %s" % (len(rows), os.path.join(args.out, "experiments.csv")))
    for c in checks_t + checks_m:
        print("PASS ", c)
    return 0


if __name__ == "__main__":
    sys.exit(main())
