#!/usr/bin/env python3
"""Builds the IEEE-style report: report/report.html + report/figures/*.svg.

    python3 scripts/make_report.py      # then scripts/make_pdf.ps1 (Edge/Chrome -> PDF)

The layout follows the course's IEEE two-column template (PageForge Lite report
template). Every number in the text, the tables and the graphs is read from
results/experiments.csv, results/tiny_checks.csv and results/logs/*.txt, or is
counted from the official input files, so text, tables and figures cannot
disagree. Standard library only.
"""
import csv
import html
import os
import re
import subprocess
import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(ROOT, "results")
LOGS = os.path.join(RES, "logs")
OUT = os.path.join(ROOT, "report")
FIG = os.path.join(OUT, "figures")
TRACES = os.path.join(ROOT, "traces")

REPO_URL = "https://github.com/Maverick-TC/pageforge-lite-adbms"
AUTHORS = [  # name, registration number (order as given by the team)
    ("Sohail Shahzad", "2024597"),
    ("Qasim Asghar", "2024437"),
    ("Abdul Rehman", "2024025"),
    ("Huzaifa Khan", "2024234"),
]
REPORT_DATE = datetime.date(2026, 12, 21)

POLICIES = ["lru", "clock", "lru2", "arc"]
PNAME = {"lru": "LRU", "clock": "Clock", "lru2": "LRU-2", "arc": "ARC"}
# Validated categorical slots 1-4 (dataviz reference palette, light mode).
COLOR = {"lru": "#257de0", "clock": "#f47230", "lru2": "#00b894", "arc": "#f2a600"}
GREY_LIGHT, GREY_DARK = "#a6a6a6", "#3d3d3d"
TEXT, TEXT2, GRID = "#000000", "#555555", "#dddddd"

rows = list(csv.DictReader(open(os.path.join(RES, "experiments.csv"))))


def R(workload, index, frames, policy):
    for r in rows:
        if (r["workload"], r["index"], int(r["frames"]), r["policy"]) == (workload, index, frames, policy):
            return r
    raise KeyError((workload, index, frames, policy))


def hr(w, i, f, p):
    return float(R(w, i, f, p)["hit_ratio"])


def esc(s):
    return html.escape(str(s))


def n(x):
    """Integer with thousands separator."""
    return "{:,}".format(int(x))


def pts(a, b):
    """Difference of two ratios in percentage points, one decimal."""
    return "%.1f" % (100 * (a - b))


# --------------------------------------------------------------------------- input file statistics
def trace_stats(name):
    acc, pages, writes = 0, set(), 0
    for line in open(os.path.join(TRACES, name)):
        t = line.split()
        if not t or t[0].startswith("#"):
            continue
        acc += 1
        pages.add(t[0])
        writes += t[1] == "W"
    return acc, len(pages), writes


def ops_stats(name):
    cnt = {"I": 0, "G": 0, "D": 0, "S": 0}
    for line in open(os.path.join(TRACES, name)):
        t = line.split()
        if not t or t[0].startswith("#"):
            continue
        cnt[t[0]] += 1
    return sum(cnt.values()), cnt


TS = {t: trace_stats(t) for t in ("tiny.trace", "zipf_reads.trace", "scan_pollution.trace", "mixed.trace")}
OS_ = {o: ops_stats(o) for o in ("idx_tiny_hash.ops", "idx_tiny_btree.ops", "idx_point.ops", "idx_range.ops")}

# --------------------------------------------------------------------------- logs
tiny = {r["policy"]: r["output"] for r in csv.DictReader(open(os.path.join(RES, "tiny_checks.csv")))
        if r["input"] == "tiny.trace"}
tiny_struct = {}
for r in csv.DictReader(open(os.path.join(RES, "tiny_checks.csv"))):
    if r["input"] != "tiny.trace":
        tiny_struct.setdefault(r["program"], set()).add(r["output"].split(" | ")[0])
assert all(len(v) == 1 for v in tiny_struct.values()), tiny_struct
TINY_HASH = tiny_struct["hash"].pop()
TINY_BTREE = tiny_struct["btree"].pop()

probation = {}
for line in open(os.path.join(LOGS, "analysis_checks.txt")):
    m = re.match(r"(\S+)\s+frames=(\d+)\s+full-pool misses=(\d+)\s+median once-referenced residents=(\d+)"
                 r"\s+share of misses with <=1: ([\d.]+)", line)
    if m:
        probation[(m.group(1), int(m.group(2)))] = (int(m.group(4)), float(m.group(5)))
idx_shares = [v[1] for k, v in probation.items() if k[0].startswith(("btree_", "hash_"))]
MIN_SHARE = "%.1f" % (100 * min(idx_shares))

ghost = {}
for line in open(os.path.join(LOGS, "arc_ghosts.txt")):
    t = line.split()
    d = dict(x.split("=", 1) for x in t[1:])
    ghost[(t[0], int(d["frames"]))] = d
    # the reference model's totals must equal the C++ results used everywhere else
    w, _, i = t[0].partition("/")
    i = {"hash": "hash", "btree": "btree", "": ""}[i]
    assert d["total"] == R(w, i, int(d["frames"]), "arc")["buffer_line"], line

scan = {}
for line in open(os.path.join(LOGS, "scan_rounds.txt")):
    m = re.match(r"frames=(\d+) policy=(\w+) total=(\S+) hot_miss=(\S+) hot_resident_after_scan=(\S+)", line)
    if m:
        f, p = int(m.group(1)), m.group(2)
        assert m.group(3) == R("scan_pollution", "", f, p)["buffer_line"], line
        scan[(f, p)] = ([int(x) for x in m.group(4).split(",")], [int(x) for x in m.group(5).split(",")])
    m = re.match(r"frames=(\d+) policy=arc state (.*)", line)
    if m:
        ps = {float(x) for x in re.findall(r"p=([\d.]+)", m.group(2))}
        scan[(int(m.group(1)), "arc_p")] = ps

env = open(os.path.join(LOGS, "environment.txt")).read().splitlines()
GCC = re.search(r"\) (\d+\.\d+\.\d+)", env[0]).group(1)
CMAKE = re.search(r"(\d+\.\d+\.\d+)", env[1]).group(1)
KERNEL = env[2].split()[1].split("-")[0]
CPU = [l for l in env if l.startswith("CPU:")][0][4:].split("(")[0].strip()


def git(*args):
    try:
        return subprocess.check_output(["git", "-C", ROOT] + list(args), text=True).strip()
    except Exception:
        return "unknown"


CODE_COMMIT = git("log", "-1", "--format=%h", "--", "src", "include", "apps", "tests", "CMakeLists.txt")
RESULTS_COMMIT = git("log", "-1", "--format=%h", "--", "results/experiments.csv")

# --------------------------------------------------------------------------- derived numbers
hp, bp, br = R("idx_point", "hash", 128, "arc"), R("idx_point", "btree", 128, "arc"), R("idx_range", "btree", 128, "arc")
S = {
    "gd": hp["global_depth"], "buckets": hp["buckets"], "hsplits": hp["splits"], "doublings": hp["doublings"],
    "hpages": hp["pages_created"], "dir_entries": 2 ** int(hp["global_depth"]),
    "height": bp["height"], "nodes": bp["nodes"], "lsplits": bp["leaf_splits"], "isplits": bp["internal_splits"],
    "leaves": 1 + int(bp["leaf_splits"]), "internals": int(bp["nodes"]) - 1 - int(bp["leaf_splits"]),
    "h_tpl": "%.2f" % float(hp["touches_per_lookup"]), "b_tpl": "%.2f" % float(bp["touches_per_lookup"]),
    "h_ins": "%.2f" % (int(hp["insert_page_touches"]) / OS_["idx_point.ops"][1]["I"]),
    "b_ins": "%.2f" % (int(bp["insert_page_touches"]) / OS_["idx_point.ops"][1]["I"]),
    "found": hp["gets_found"], "range_keys": br["range_keys"], "scan_touches": br["scan_page_touches"],
    "per_scan": "%.1f" % (int(br["scan_page_touches"]) / OS_["idx_range.ops"][1]["S"]),
    "keys_per_scan": "%.0f" % (int(br["range_keys"]) / OS_["idx_range.ops"][1]["S"]),
    "leaf_per_scan": "%.0f" % ((int(br["scan_page_touches"]) - OS_["idx_range.ops"][1]["S"] * (int(bp["height"]) - 1))
                               / OS_["idx_range.ops"][1]["S"]),
    "h_fill": "%.0f" % (100 * OS_["idx_point.ops"][1]["I"] / (4 * int(hp["buckets"]))),
}
assert hp["height"] == "" and bp["global_depth"] == ""
for p in POLICIES:  # index shape must not depend on the policy
    for f in (32, 128):
        assert R("idx_point", "btree", f, p)["nodes"] == S["nodes"]
        assert R("idx_point", "hash", f, p)["buckets"] == S["buckets"]


def mpl(w, i, f, p):
    return float(R(w, i, f, p)["misses_per_lookup"])


B_HITS_PER_LOOKUP = "%.2f" % (float(bp["touches_per_lookup"]) - mpl("idx_point", "btree", 128, "arc"))
FAST = {p: sum([hr("zipf_reads", "", 128, p), hr("mixed", "", 128, p), hr("idx_point", "hash", 128, p),
                hr("idx_point", "btree", 128, p)]) / 4 for p in POLICIES}
EDGE = {p: sum([hr("zipf_reads", "", 32, p), hr("idx_point", "hash", 32, p)]) / 2 for p in POLICIES}
assert max(FAST, key=FAST.get) == "arc" and max(EDGE, key=EDGE.get) == "arc"

# scan_pollution, per round (reference model)
HOT_PAGES = 30
LRU_HOT_MISS = sum(scan[(32, "lru")][0])
LRU2_HOT_MISS = sum(scan[(32, "lru2")][0])
assert scan[(32, "lru")][1] == [0] * 5 and scan[(128, "lru")][1] == [0] * 5
assert scan[(32, "arc")][1] == [HOT_PAGES] * 5 and scan[(128, "arc")][1] == [HOT_PAGES] * 5
assert scan[(32, "arc_p")] == {0.0} and scan[(128, "arc_p")] == {0.0}


def best(w, i, f):
    return max(POLICIES, key=lambda p: hr(w, i, f, p))


ALL_TRACE = [(w, "", f) for w in ("zipf_reads", "scan_pollution", "mixed") for f in (32, 128)]
ALL_INDEX = [(w, i, f) for w, i in (("idx_point", "hash"), ("idx_point", "btree"), ("idx_range", "btree")) for f in (32, 128)]
CLOCK_GAP = max(hr(w, i, f, "lru") - hr(w, i, f, "clock") for w, i, f in ALL_TRACE + ALL_INDEX)
assert all(hr(w, i, f, "clock") <= hr(w, i, f, "lru") for w, i, f in ALL_TRACE + ALL_INDEX)
for w, i, f in ALL_INDEX:
    order = sorted(POLICIES, key=lambda p: -hr(w, i, f, p))
    assert order[0] == "arc" and order[1] == "lru" and order[-1] == "lru2", (w, i, f, order)
for w in ("zipf_reads", "mixed"):
    for f in (32, 128):
        assert best(w, "", f) == "lru2" and hr(w, "", f, "lru2") - hr(w, "", f, "arc") < 0.02


def g(name, f):
    return ghost[(name, f)]


# --------------------------------------------------------------------------- charts
def bar_chart(fname, groups, series, values, ylabel, width=336, height=132, ymax=1.0, ystep=0.2, title=""):
    """groups: x labels; series: [(name, colour)]; values[g][s] -> float."""
    ml, mr, mt, mb = 34, 6, 22, 20
    pw, ph = width - ml - mr, height - mt - mb
    band = pw / len(groups)
    ns = len(series)
    gap = 2.0
    bar = min(18.0, (band * 0.72 - gap * (ns - 1)) / ns)
    s = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" '
         'font-family="Times New Roman, Times, serif" role="img"><title>%s</title>' % (width, height, width, height, esc(title))]
    # legend (one row, top)
    lw = sum(14 + 5.2 * len(nm) + 12 for nm, _ in series) - 12
    x = ml + (pw - lw) / 2
    for nm, col in series:
        s.append('<rect x="%.1f" y="5" width="9" height="9" rx="1.5" fill="%s"/>' % (x, col))
        s.append('<text x="%.1f" y="13" font-size="9" fill="%s">%s</text>' % (x + 13, TEXT, esc(nm)))
        x += 14 + 5.2 * len(nm) + 12
    v = 0.0
    while v <= ymax + 1e-9:
        y = mt + ph - v / ymax * ph
        s.append('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s" stroke-width="0.8"/>' % (ml, ml + pw, y, y, GRID))
        s.append('<text x="%d" y="%.1f" font-size="8.5" text-anchor="end" fill="%s">%s</text>'
                 % (ml - 4, y + 3, TEXT2, "%g" % round(v, 2)))
        v += ystep
    s.append('<text transform="translate(10,%.1f) rotate(-90)" font-size="9" text-anchor="middle" fill="%s">%s</text>'
             % (mt + ph / 2, TEXT, esc(ylabel)))
    for gi, label in enumerate(groups):
        cx = ml + band * gi + band / 2
        x0 = cx - (ns * bar + (ns - 1) * gap) / 2
        for si, (_, col) in enumerate(series):
            val = values[gi][si]
            h = max(val / ymax * ph, 0.5)
            x = x0 + si * (bar + gap)
            y = mt + ph - h
            r = min(3.0, h, bar / 2)
            s.append('<path d="M%.2f,%.2f V%.2f Q%.2f,%.2f %.2f,%.2f H%.2f Q%.2f,%.2f %.2f,%.2f V%.2f Z" fill="%s"/>'
                     % (x, mt + ph, y + r, x, y, x + r, y, x + bar - r, x + bar, y, x + bar, y + r, mt + ph, col))
        s.append('<text x="%.1f" y="%.1f" font-size="9" text-anchor="middle" fill="%s">%s</text>'
                 % (cx, mt + ph + 13, TEXT, esc(label)))
    s.append('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s" stroke-width="1"/>' % (ml, ml + pw, mt + ph, mt + ph, TEXT2))
    s.append("</svg>")
    svg = "\n".join(s)
    with open(os.path.join(FIG, fname), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(svg)
    return svg


def architecture_svg():
    W, H = 336, 236
    s = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" '
         'font-family="Times New Roman, Times, serif" role="img"><title>Simulator architecture</title>' % (W, H, W, H),
         '<defs><marker id="ah" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="6" markerHeight="6" orient="auto-start-reverse">'
         '<path d="M0,0 L8,4 L0,8 z" fill="#000"/></marker></defs>']

    def box(x, y, w, h, l1, l2="", fill="#f2f2f2", mono2=False):
        s.append('<rect x="%d" y="%d" width="%d" height="%d" rx="3" fill="%s" stroke="#000" stroke-width="0.8"/>' % (x, y, w, h, fill))
        cy = y + h / 2 + (3 if not l2 else -2)
        s.append('<text x="%.1f" y="%.1f" font-size="9.5" text-anchor="middle">%s</text>' % (x + w / 2, cy, l1))
        if l2:
            fam = ' font-family="Courier New, monospace"' if mono2 else ""
            s.append('<text x="%.1f" y="%.1f" font-size="8.5" text-anchor="middle" fill="#333"%s>%s</text>' % (x + w / 2, cy + 11, fam, l2))

    def arrow(x1, y1, x2, y2, both=False, label="", lx=0, ly=0, anchor="start"):
        s.append('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="#000" stroke-width="0.9" marker-end="url(#ah)"%s/>'
                 % (x1, y1, x2, y2, ' marker-start="url(#ah)"' if both else ""))
        if label:
            s.append('<text x="%d" y="%d" font-size="8" font-style="italic" text-anchor="%s">%s</text>' % (lx, ly, anchor, label))

    box(6, 4, 150, 30, "Trace file (page R|W)", "TraceReader")
    box(180, 4, 150, 30, "Operations file (I G D S)", "OpsReader")
    box(180, 52, 150, 30, "ExtendibleHash | BPlusTree", "bucket, node = one page")
    box(180, 100, 150, 30, "PoolAccessSink", "logs accesses for --dump")
    box(6, 150, 324, 32, "BufferPool: N frames, resident set, dirty bits",
        "BufferStats: hits, misses, evictions, write-backs", fill="#e6eefb")
    box(6, 202, 150, 30, "ReplacementPolicy", "LRU | Clock | LRU-2 | ARC")
    box(180, 202, 150, 30, "stdout: CSV line(s)", "sim: 1 line; index_sim: 2")
    arrow(255, 34, 255, 51)
    arrow(255, 82, 255, 99, label="page touches", lx=260, ly=94)
    arrow(255, 130, 255, 149, label="Access(page, R|W)", lx=260, ly=143)
    arrow(81, 34, 81, 149, label="sim: one access per line", lx=86, ly=95)
    arrow(81, 182, 81, 201, both=True, label="BeforeLoad, Evict, Remove, RecordAccess", lx=88, ly=195)
    arrow(255, 182, 255, 201)
    s.append("</svg>")
    svg = "\n".join(s)
    with open(os.path.join(FIG, "fig1_architecture.svg"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(svg)
    return svg


os.makedirs(FIG, exist_ok=True)
for old in os.listdir(FIG):
    if old.endswith(".svg"):
        os.remove(os.path.join(FIG, old))
FIG1 = architecture_svg()
FIG2 = bar_chart("fig2_trace_hit_ratio_128.svg", ["zipf_reads", "scan_pollution", "mixed"],
                 [(PNAME[p], COLOR[p]) for p in POLICIES],
                 [[hr(w, "", 128, p) for p in POLICIES] for w in ("zipf_reads", "scan_pollution", "mixed")],
                 "Hit ratio", title="Hit ratio by policy at 128 frames")
FIG3 = bar_chart("fig3_hash_vs_btree_128.svg", [PNAME[p] for p in POLICIES],
                 [("Hash", GREY_LIGHT), ("B+tree", GREY_DARK)],
                 [[hr("idx_point", "hash", 128, p), hr("idx_point", "btree", 128, p)] for p in POLICIES],
                 "Hit ratio", title="Hash against B+tree on idx_point at 128 frames")
FIG4 = bar_chart("fig4_btree_range_frames.svg", [PNAME[p] for p in POLICIES],
                 [("32 frames", GREY_LIGHT), ("128 frames", GREY_DARK)],
                 [[hr("idx_range", "btree", 32, p), hr("idx_range", "btree", 128, p)] for p in POLICIES],
                 "Hit ratio", title="B+tree on idx_range at 32 and 128 frames")


# --------------------------------------------------------------------------- tables
def ratio_cell(w, i, f, p):
    r = R(w, i, f, p)["hit_ratio"]
    return "<b>%s</b>" % r if p == best(w, i, f) else r


def ratio_table(jobs):
    out = []
    for w, i, label in jobs:
        for k, f in enumerate((32, 128)):
            first = '<td rowspan="2" class="l">%s</td>' % label if k == 0 else ""
            cls = ' class="grp"' if k == 0 else ""
            out.append("<tr%s>%s<td>%d</td>%s</tr>" % (cls, first, f, "".join("<td>%s</td>" % ratio_cell(w, i, f, p) for p in POLICIES)))
    return "\n".join(out)


TRACE_JOBS = [("zipf_reads", "", "<code>zipf_reads</code>"), ("scan_pollution", "", "<code>scan_pollution</code>"),
              ("mixed", "", "<code>mixed</code>")]
INDEX_JOBS = [("idx_point", "hash", "Hash, <code>idx_point</code>"), ("idx_point", "btree", "B+tree, <code>idx_point</code>"),
              ("idx_range", "btree", "B+tree, <code>idx_range</code>")]

EXPECTED_TINY = {  # Table 5 of the project brief: tiny.trace, 3 frames
    "lru": "lru,3,4,20,17,4,0.1667", "clock": "clock,3,3,21,18,4,0.1250",
    "lru2": "lru2,3,9,15,12,3,0.3750", "arc": "arc,3,6,18,15,4,0.2500"}


def hmew(line):
    t = line.split(",")
    return "/".join(t[2:6])


validation_rows = "\n".join(
    "<tr><td class=\"l\">%s</td><td>%s</td><td>%s</td><td>%s</td></tr>"
    % (PNAME[p], hmew(EXPECTED_TINY[p]), hmew(tiny[p]), "yes" if tiny[p] == EXPECTED_TINY[p] else "<b>NO</b>")
    for p in POLICIES)
assert all(tiny[p] == EXPECTED_TINY[p] for p in POLICIES)


def workload_row(fname, models):
    if fname.endswith(".trace"):
        a, pg, _ = TS[fname]
        return "<tr><td class=\"l\"><code>%s</code></td><td>%s</td><td>%s</td><td class=\"l\">%s</td></tr>" % (fname, n(a), n(pg), models)
    total, c = OS_[fname]
    return "<tr><td class=\"l\"><code>%s</code></td><td>%s</td><td>&ndash;</td><td class=\"l\">%s</td></tr>" % (fname, n(total), models)


mixed_w = TS["mixed.trace"][2]
WORKLOAD_ROWS = "\n".join([
    workload_row("tiny.trace", "hand check"),
    workload_row("zipf_reads.trace", "skewed point reads"),
    workload_row("scan_pollution.trace", "hot set + scans"),
    workload_row("mixed.trace", "skew, %s W, scans" % n(mixed_w)),
    workload_row("idx_tiny_hash.ops", "hash check"),
    workload_row("idx_tiny_btree.ops", "B+tree check"),
    workload_row("idx_point.ops", "%s I, %s G" % (n(OS_["idx_point.ops"][1]["I"]), n(OS_["idx_point.ops"][1]["G"]))),
    workload_row("idx_range.ops", "I, G, %d range scans" % OS_["idx_range.ops"][1]["S"]),
])


def all_runs_table():
    out = []
    jobs = [("zipf_reads", "", "<code>zipf_reads</code>"), ("scan_pollution", "", "<code>scan_pollution</code>"),
            ("mixed", "", "<code>mixed</code>"), ("idx_point", "hash", "<code>idx_point</code>, hash"),
            ("idx_point", "btree", "<code>idx_point</code>, B+tree"), ("idx_range", "btree", "<code>idx_range</code>, B+tree")]
    for w, i, label in jobs:
        for k, f in enumerate((32, 128)):
            cells = []
            for p in POLICIES:
                r = R(w, i, f, p)
                txt = "%s / %s / %s (%s)" % (n(r["hits"]), n(r["misses"]), n(r["writebacks"]), r["hit_ratio"])
                cells.append("<td>%s</td>" % ("<b>%s</b>" % txt if p == best(w, i, f) else txt))
            first = '<td rowspan="2" class="l">%s</td>' % label if k == 0 else ""
            cls = ' class="grp"' if k == 0 else ""
            out.append("<tr%s>%s<td>%d</td>%s</tr>" % (cls, first, f, "".join(cells)))
    return "\n".join(out)


def authors_html():
    blocks = []
    for name, reg in AUTHORS:
        blocks.append('<div class="au"><div class="an">%s</div><div class="af">FCSE, GIK Institute</div>'
                      '<div class="ac">Topi, Pakistan</div><div class="ae">u%s@giki.edu.pk</div></div>' % (esc(name), reg))
    return "\n".join(blocks)


v = {}
for w, i in [("zipf_reads", ""), ("scan_pollution", ""), ("mixed", ""), ("idx_point", "hash"), ("idx_point", "btree"),
             ("idx_range", "btree")]:
    for f in (32, 128):
        for p in POLICIES:
            r = R(w, i, f, p)
            k = "%s%s_%d_%s" % (w, "_" + i if i else "", f, p)
            v[k] = r["hit_ratio"]
            v[k + "_wb"] = r["writebacks"]
            if i:
                v[k + "_mpl"] = "%.2f" % mpl(w, i, f, p)

# Abstract (checked for length below)
ABSTRACT = (
    "Buffer management and indexing decide how many pages a database reads from disk, and they interact because "
    "the index decides which pages reach the buffer pool. We build a trace-driven C++17 simulator with four "
    "page-replacement policies, least recently used (LRU), Clock, LRU-2 and adaptive replacement cache (ARC), and "
    "two indexes, an extendible hash and a B+tree, whose buckets and nodes are pages. Every index operation becomes "
    "a stream of page accesses for the buffer pool, so policy and index are studied together without a real disk. "
    "We run 48 experiments at 32 and 128 frames on skewed-read, scan-heavy and mixed workloads. LRU-2 has the "
    f"highest hit ratio on the plain traces ({v['zipf_reads_128_lru2']} on Zipf reads at 128 frames), and LRU-2 "
    f"and ARC keep the hot set through every scan ({v['scan_pollution_128_arc']} against "
    f"{v['scan_pollution_128_lru']} for LRU). ARC is best on all six index runs. With ARC at 128 frames a hash "
    f"lookup causes {v['idx_point_hash_128_arc_mpl']} buffer misses, a B+tree lookup "
    f"{v['idx_point_btree_128_arc_mpl']}. We recommend ARC with extendible hashing for an edge device and a "
    "fast-lookup application, and ARC with a B+tree for an analytics user; ARC needs constant work per access "
    "and at most twice as many page IDs as frames."
)
ABSTRACT_WORDS = len(ABSTRACT.split())
assert 150 <= ABSTRACT_WORDS <= 200, ABSTRACT_WORDS

ref = {k: "[%d]" % i for i, k in enumerate(
    ["effelsberg", "corbato", "lruk", "twoq", "arc", "choudewitt", "fagin", "bayer", "comer", "denning", "zipf",
     "lirs", "car"], start=1)}

ga = g("idx_point/btree", 128)
gh = g("idx_point/hash", 128)
gz = g("zipf_reads", 128)
gm = g("mixed", 128)

doc = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<title>PageForge Lite: A Trace-Driven Study of Buffer Replacement Policies and Index Structures</title>
<style>
@page {{ size: letter; margin: 0.7in 0.625in 0.8in 0.625in;
  @bottom-center {{ content: counter(page); font-family: "Times New Roman", Times, serif; font-size: 9pt; }} }}
* {{ box-sizing: border-box; }}
html {{ -webkit-print-color-adjust: exact; print-color-adjust: exact; }}
body {{ font-family: "Times New Roman", Times, serif; font-size: 10pt; line-height: 1.15; color: #000; margin: 0; }}
.title {{ font-size: 17.3pt; text-align: center; line-height: 1.15; margin: 0 0 10pt 0; font-weight: normal; }}
.authors {{ display: flex; justify-content: space-around; text-align: center; margin-bottom: 7pt; }}
.au {{ width: 24%; }}
.an {{ font-size: 11pt; font-style: italic; }}
.af {{ font-size: 8pt; font-style: italic; margin-top: 1pt; }}
.ac {{ font-size: 10pt; }}
.ae {{ font-size: 9.5pt; font-style: italic; }}
.date {{ text-align: center; font-size: 10.5pt; margin: 0 0 3pt 0; }}
.fn {{ text-align: center; font-size: 8pt; margin-bottom: 10pt; }}
.cols {{ column-count: 2; column-gap: 0.24in; column-fill: balance; }}
p {{ margin: 0; text-indent: 1em; text-align: justify; hyphens: auto; }}
p.ni {{ text-indent: 0; }}
.abs {{ font-weight: bold; font-size: 9pt; text-align: justify; text-indent: 1em; margin-bottom: 5pt; hyphens: auto; }}
h2 {{ font-size: 10pt; font-weight: normal; font-variant: small-caps; text-align: center; margin: 9pt 0 4pt 0;
     letter-spacing: 0.02em; break-after: avoid; }}
h3 {{ font-size: 10pt; font-weight: normal; font-style: italic; margin: 6pt 0 2pt 0; break-after: avoid; }}
.drop::first-letter {{ float: left; font-size: 25pt; line-height: 0.9; padding: 1pt 2pt 0 0; }}
.sc {{ font-variant: small-caps; }}
code {{ font-family: "Courier New", monospace; font-size: 0.92em; }}
code.nw {{ white-space: nowrap; }}
ul {{ margin: 2pt 0 3pt 0; padding-left: 14pt; }}
li {{ text-align: justify; margin-bottom: 1.5pt; hyphens: auto; }}
.tbl {{ break-inside: avoid; margin: 7pt 0 7pt 0; }}
.tcap {{ text-align: center; font-size: 8pt; margin-bottom: 3pt; line-height: 1.25; }}
.tcap .tn {{ display: block; }}
.tcap .tt {{ font-variant: small-caps; font-size: 8.5pt; }}
table {{ border-collapse: collapse; margin: 0 auto; font-size: 8pt; line-height: 1.2; }}
table.full {{ width: 100%; }}
th, td {{ padding: 1pt 4pt; text-align: right; vertical-align: middle; }}
th {{ font-weight: bold; border-bottom: 0.6pt solid #000; }}
thead tr:first-child th {{ border-top: 1pt solid #000; }}
tbody tr:last-child td {{ border-bottom: 1pt solid #000; }}
tr.grp td {{ border-top: 0.4pt solid #bbb; }}
tbody tr:first-child td {{ border-top: none; }}
td.l, th.l {{ text-align: left; }}
.fig {{ break-inside: avoid; margin: 6pt 0 7pt 0; text-align: center; }}
.fig svg {{ display: block; margin: 0 auto; }}
.fcap {{ font-size: 8pt; text-align: justify; margin-top: 3pt; line-height: 1.22; }}
.algo {{ break-inside: avoid; border-top: 1pt solid #000; border-bottom: 1pt solid #000; margin: 7pt 0; font-size: 9pt; }}
.algo .ah {{ border-bottom: 0.6pt solid #000; padding: 1.5pt 0; }}
.algo ol {{ margin: 2pt 0 2pt 0; padding-left: 20pt; }}
.algo li {{ text-align: left; margin: 0; line-height: 1.25; }}
.algo li::marker {{ font-size: 7.5pt; }}
.i1 {{ padding-left: 10pt; }} .i2 {{ padding-left: 20pt; }}
.lst {{ break-inside: avoid; margin: 7pt 0; }}
.lst .lc {{ text-align: center; font-size: 9pt; margin-bottom: 2pt; }}
pre {{ font-family: "Courier New", monospace; font-size: 7.3pt; line-height: 1.22; background: #f3f3f3; border: 0.5pt solid #bbb;
      padding: 3pt 4pt; margin: 0; white-space: pre-wrap; max-width: 100%; }}
.eq {{ display: flex; align-items: center; margin: 4pt 0; break-inside: avoid; }}
.eq math {{ flex: 1; font-size: 10.5pt; }}
.eq .en {{ width: 22pt; text-align: right; }}
.refs {{ font-size: 8pt; line-height: 1.2; }}
.refs div {{ display: flex; margin-bottom: 2.5pt; text-align: justify; }}
.refs span.k {{ min-width: 18pt; }}
.contrib {{ text-indent: 0; }}
.appendix {{ break-before: page; }}
.appendix h2 {{ margin-top: 0; }}
.app2 {{ column-count: 2; column-gap: 0.24in; }}
table.allruns {{ font-size: 7.5pt; }}
table.allruns th, table.allruns td {{ padding: 1.6pt 2.5pt; white-space: nowrap; }}
</style></head><body>

<div class="title">PageForge Lite: A Trace-Driven Study of Buffer Replacement Policies and Index Structures<sup style="font-size:9pt">*</sup></div>
<div class="authors">
{authors_html()}
</div>
<div class="date">{REPORT_DATE.strftime("%B")} {REPORT_DATE.day}, {REPORT_DATE.year}</div>
<div class="fn"><sup>*</sup>Course project report for Advanced DBMS, supervised by Ahsan Shah, Faculty of Computer Science and Engineering, GIK Institute.</div>

<div class="cols">
<div class="abs"><i>Abstract</i>&mdash;{ABSTRACT}</div>
<div class="abs"><i>Index Terms</i>&mdash;buffer pool, page replacement, LRU-K, ARC, extendible hashing, B+tree, trace-driven simulation</div>

<h2>I. Introduction</h2>
<p class="ni drop">D<span class="sc">atabase</span> systems keep their data on disk but do their work in memory, and the buffer pool is
the layer that hides the difference in speed. Two design choices decide how well it works: which page the pool evicts when it is
full, and how the data is indexed, because the index decides which pages a query touches in the first place. The two choices
interact. Every B+tree lookup passes through the root and the upper levels, so these few pages are hot whatever keys are asked for,
while a scan or a stream of first-time accesses touches many pages exactly once and can push the hot pages out of a pool that only
looks at recency.</p>
<p><b>Problem.</b> We must choose a replacement policy and an index for three clients with conflicting needs: an edge device with very
little memory, a fast-lookup application that wants the highest hit ratio on skewed point reads, and an analytics user whose scans must not flush the hot pages.</p>
<p><b>Contributions.</b> Our contributions are:</p>
<ul>
<li>A simulator that runs LRU, Clock, LRU-2 and ARC behind one policy interface.</li>
<li>An extendible hash and a B+tree whose buckets and nodes are pages, so every operation becomes page accesses on the pool.</li>
<li>A study of 48 runs at 32 and 128 frames.</li>
<li>A policy and index recommendation for each client, with its cost. A key finding is that a policy that excels on plain traces can perform poorly on index workloads: LRU-2 reaches {v['zipf_reads_128_lru2']} on Zipf reads but only {v['idx_point_btree_128_lru2']} on B+tree
lookups at 128 frames, where ARC reaches {v['idx_point_btree_128_arc']}.</li>
</ul>

<h2>II. Background and Related Work</h2>
<h3>A. Buffer Management</h3>
<p>A buffer pool holds a fixed number of page frames; a request for a page already in the pool is a hit, otherwise the page is loaded
and, if the pool is full, a victim is evicted and written back if dirty {ref['effelsberg']}. Pinning, which stops a page in use from being
evicted, is left out: the simulator handles one access at a time, so no page is in use between accesses.</p>
<h3>B. Replacement Policies</h3>
<p>LRU evicts the page unused for the longest time. Clock approximates LRU with one reference bit per frame and a rotating hand
{ref['corbato']}. LRU-K ranks pages by the time of their <i>K</i>-th most recent access, which resists one-time accesses such as scans
{ref['lruk']}. 2Q {ref['twoq']} and ARC {ref['arc']} keep separate lists for pages seen once and pages seen more than once; ARC adapts the
size of the two lists with the help of ghost lists. On scan resistance, Chou and DeWitt {ref['choudewitt']} allocate frames by the
access pattern of each query.</p>
<h3>C. Indexing</h3>
<p>Extendible hashing grows a directory of bucket pointers by doubling and splits only the bucket that overflows {ref['fagin']}. The
B+tree keeps all keys in linked leaves and uses internal nodes only as a guide, which supports range queries {ref['bayer']}, {ref['comer']}.
A hash lookup reads a fixed number of pages however many keys are stored, while a B+tree lookup reads one page per level, logarithmic in the number of keys.</p>
<h3>D. Trace-Driven Evaluation and Workloads</h3>
<p>The working-set idea explains why a small hot set can dominate the hit ratio {ref['denning']}. Skewed access is commonly modelled with a Zipf distribution {ref['zipf']}. In our workloads
<code>zipf_reads</code>, the read/write part of <code>mixed</code> and the lookups of <code>idx_point</code> and <code>idx_range</code> follow
a Zipf distribution, while <code>scan_pollution</code> combines a 30-page working set with sequential scans. Other scan-resistant policies include LIRS, which ranks pages by inter-reference recency {ref['lirs']}, and CAR, which combines adaptive replacement with a Clock-style implementation {ref['car']}.</p>

<h2>III. Design of the Simulator</h2>
<p class="ni">Fig. 1 shows the structure of the simulator; the rest of this section states every rule that affects a number.</p>
<div class="fig">{FIG1}
<div class="fcap">Figure 1. Architecture of the simulator. A trace file feeds the buffer pool directly (<code>sim</code>); an operations file
goes through an index first (<code>index_sim</code>), which turns each operation into page accesses on the same pool.</div></div>
<h3>A. Simulation Model and Assumptions</h3>
<p>Pages are integer IDs without contents; only residency and dirtiness are tracked.
A <code>W</code> access marks the page dirty, on a hit or on the load after a miss. Evicting a dirty page counts one write-back and
clears the flag. Pages left in the pool at the end are not flushed. Time, disk latency and concurrency are not modelled. We also assume an empty pool at the start, a hit ratio of 0 for a run without
accesses, and that inserting an existing key still writes its bucket or leaf.</p>
<h3>B. Buffer Pool Manager</h3>
<p>Algorithm 1 shows the access procedure that every policy shares; a policy only decides
the victim. The common interface in <code>replacement_policy.h</code> provides access recording, eviction, removal and size. Its <i>BeforeLoad</i> hook is called
on every miss before any eviction, because ARC must know whether the incoming page is a ghost before it chooses a victim; the other policies ignore it.</p>
<div class="algo"><div class="ah"><b>Algorithm 1</b> Buffer pool access of page <i>p</i> with operation <i>o</i></div>
<ol>
<li><b>if</b> <i>p</i> is resident <b>then</b></li>
<li class="i1"><i>H</i> &larr; <i>H</i>+1; <span class="sc">RecordAccess</span>(<i>p</i>)</li>
<li><b>else</b></li>
<li class="i1"><i>M</i> &larr; <i>M</i>+1; <span class="sc">BeforeLoad</span>(<i>p</i>)</li>
<li class="i1"><b>if</b> pool is full <b>then</b></li>
<li class="i2"><i>v</i> &larr; <span class="sc">Evict</span>(); <i>E</i> &larr; <i>E</i>+1</li>
<li class="i2"><b>if</b> <i>v</i> is dirty <b>then</b> <i>W</i> &larr; <i>W</i>+1; clear dirty flag of <i>v</i></li>
<li class="i2"><span class="sc">Remove</span>(<i>v</i>)</li>
<li class="i1"><b>end if</b></li>
<li class="i1">load <i>p</i>; <span class="sc">RecordAccess</span>(<i>p</i>)</li>
<li><b>end if</b></li>
<li><b>if</b> <i>o</i> = <code>W</code> <b>then</b> mark <i>p</i> dirty <b>end if</b></li>
</ol></div>
<h3>C. Replacement Policies</h3>
<p>Table I summarises the four policies. <b>LRU</b> evicts the least recently used page. <b>Clock</b> keeps a reference bit per frame;
a hit sets it, and the hand clears bits until it finds a frame with bit 0. <b>LRU-2</b> stores the last two access times of each
resident page, evicts pages with fewer than two accesses first (earliest first access first), and otherwise evicts the page whose
second most recent access is oldest. <b>ARC</b> keeps resident lists <i>T</i><sub>1</sub>, <i>T</i><sub>2</sub> and ghost lists
<i>B</i><sub>1</sub>, <i>B</i><sub>2</sub> with target size <i>p</i> for <i>T</i><sub>1</sub>, updated on a ghost hit by</p>
<div class="eq"><math display="block"><mrow><msub><mi>B</mi><mn>1</mn></msub><mtext>&#8202;hit:&#8194;</mtext><mi>p</mi><mo>&larr;</mo><mi>min</mi><mo>(</mo><mi>c</mi><mo>,</mo><mi>p</mi><mo>+</mo><mi>max</mi><mo>(</mo><mo lspace="0" rspace="0">|</mo><msub><mi>B</mi><mn>2</mn></msub><mo lspace="0" rspace="0">|</mo><mo lspace="0.1em" rspace="0.1em">/</mo><mo lspace="0" rspace="0">|</mo><msub><mi>B</mi><mn>1</mn></msub><mo lspace="0" rspace="0">|</mo><mo>,</mo><mn>1</mn><mo>)</mo><mo>)</mo><mo>,</mo></mrow></math><span class="en">(1)</span></div>
<div class="eq"><math display="block"><mrow><msub><mi>B</mi><mn>2</mn></msub><mtext>&#8202;hit:&#8194;</mtext><mi>p</mi><mo>&larr;</mo><mi>max</mi><mo>(</mo><mn>0</mn><mo>,</mo><mi>p</mi><mo>&minus;</mo><mi>max</mi><mo>(</mo><mo lspace="0" rspace="0">|</mo><msub><mi>B</mi><mn>1</mn></msub><mo lspace="0" rspace="0">|</mo><mo lspace="0.1em" rspace="0.1em">/</mo><mo lspace="0" rspace="0">|</mo><msub><mi>B</mi><mn>2</mn></msub><mo lspace="0" rspace="0">|</mo><mo>,</mo><mn>1</mn><mo>)</mo><mo>)</mo><mo>,</mo></mrow></math><span class="en">(2)</span></div>
<p class="ni">where <i>c</i> is the number of frames; <i>p</i> is a real number, not rounded.</p>
<p>Tie-breaks: LRU has none. Clock fills empty frames in slot order 0, 1, &hellip;, <i>N</i>&minus;1 with the hand at slot 0; a loaded page gets bit 1, a hit
sets the bit without moving the hand, and a new page takes the victim's slot and leaves the hand one slot past it. LRU-2 times are
the positions of the accesses in the stream, so they are unique and no ties remain; the history of a page is dropped when it is
evicted. In ARC a ghost hit is a miss, trimming a ghost from <i>B</i><sub>1</sub> or <i>B</i><sub>2</sub> is not an eviction, and
when |<i>T</i><sub>1</sub>|&nbsp;=&nbsp;<i>c</i> on a new page the least recent page of <i>T</i><sub>1</sub> is dropped without a ghost
and counted as an eviction. REPLACE evicts from <i>T</i><sub>1</sub> when |<i>T</i><sub>1</sub>| &gt; <i>p</i>, or when it equals
<i>p</i> and the incoming page is in <i>B</i><sub>2</sub>.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table I</span><span class="tt">Cost of the four policies (c = N frames)</span></div>
<table class="full"><thead><tr><th class="l">Policy</th><th class="l">Time/access</th><th class="l">Extra memory</th><th class="l">Data structures used</th></tr></thead>
<tbody>
<tr><td class="l">LRU</td><td class="l"><i>O</i>(1)</td><td class="l">list links</td><td class="l">list + hash map</td></tr>
<tr><td class="l">Clock</td><td class="l"><i>O</i>(1) amort.</td><td class="l">1 bit per frame</td><td class="l">ring of <i>N</i> slots + hand + map</td></tr>
<tr><td class="l">LRU-2</td><td class="l"><i>O</i>(log <i>N</i>)</td><td class="l">2 times per page</td><td class="l">ordered set + map</td></tr>
<tr><td class="l">ARC</td><td class="l"><i>O</i>(1)</td><td class="l">&le; 2<i>N</i> page IDs</td><td class="l">4 lists + map, real <i>p</i></td></tr>
</tbody></table></div>
<h3>D. Extendible Hash Index</h3>
<p>Every bucket and the directory is one page. A bucket holds 4 keys, <i>h</i>(<i>k</i>)&nbsp;=&nbsp;<i>k</i>, and the low <i>g</i> bits
of the key (the global depth) select the directory entry. When a bucket overflows and its local depth equals <i>g</i>, the directory
doubles and <i>g</i> grows by one; the bucket then splits and its keys are redistributed by the next bit. The directory never shrinks
and buckets never merge. A lookup reads the directory page and one bucket page. The index starts with <i>g</i>&nbsp;=&nbsp;1, the
directory on page 0 and buckets on pages 1 and 2. In <code>idx_tiny_hash</code>, inserting 20 into the full bucket 1 (4, 8, 12, 16)
splits it twice, because all five keys share bit 1; each split writes the old bucket, the new bucket and the directory before the insert
restarts (0R 1W 3W 0W 0R 1W 4W 0W 0R 4W).</p>
<h3>E. B+tree Index</h3>
<p>Each node is one page and holds at most 4 keys. A leaf with five keys splits into three and two, and the first key of the right
leaf is copied up; an internal node with five keys keeps two, pushes the middle key up and gives the last two to a new node. If the
root splits, a new root is created and the height grows. Leaves are linked, so a range scan finds the first leaf like a lookup and
then follows the links. Delete is lazy, without borrowing or merging. For the {n(OS_['idx_point.ops'][1]['I'])} keys of
<code>idx_point</code> and <code>idx_range</code> the tree has height {S['height']}, with {n(S['leaves'])} leaves and {S['internals']}
internal nodes ({n(S['nodes'])} pages).</p>
<h3>F. Coupling the Index to the Buffer Pool</h3>
<p>Each page touched by the index becomes one access, <code>R</code> or <code>W</code>, in the stream sent to the buffer pool
(<i>PoolAccessSink</i> in Fig. 1). A hash lookup costs two accesses; a B+tree lookup costs <i>h</i> accesses, where <i>h</i> is the tree
height:</p>
<div class="eq"><math display="block"><mrow><msub><mi>A</mi><mtext>hash</mtext></msub><mo>=</mo><mn>2</mn><mo>,</mo><mspace width="2em"/><msub><mi>A</mi><mtext>B+tree</mtext></msub><mo>=</mo><mi>h</mi><mo>.</mo></mrow></math><span class="en">(3)</span></div>
<p class="ni">The buffer pool decides how many of these accesses are hits; with a hot upper tree the effective cost is lower than <i>h</i>.</p>

<h2>IV. Experimental Setup</h2>
<h3>A. Workloads</h3>
<p>Table II lists the inputs, all supplied by the instructor and generated with fixed seeds. <code>zipf_reads</code> imitates point
queries on a few popular rows and rewards frequency over pure recency. <code>scan_pollution</code> imitates an OLTP hot set disturbed by
a report query: five rounds of 200 reads on 30 hot pages, each followed by a 300-page scan larger than either pool, so it separates
scan-resistant policies from recency-only ones. <code>mixed</code> adds {n(mixed_w)} writes and 60-page scans, so it also measures
write-backs. <code>idx_point</code> (4,000 skewed lookups, 10% of them random keys that may be absent) and <code>idx_range</code> (lookups
and 20 range scans of about 200 keys) start with 2,000 inserts and run through the indexes, whose hot pages are the hash directory and
the upper tree levels.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table II</span><span class="tt">Workloads used in the experiments</span></div>
<table class="full"><thead><tr><th class="l">File</th><th>Accesses/ops</th><th>Pages</th><th class="l">Models</th></tr></thead>
<tbody>{WORKLOAD_ROWS}</tbody></table></div>
<h3>B. Metrics and Run Matrix</h3>
<p>For a run with <i>H</i> hits, <i>M</i> misses, <i>E</i> evictions and <i>W</i> write-backs we report the hit ratio and the
write-back rate,</p>
<div class="eq"><math display="block"><mrow><mtext>hit ratio</mtext><mo>=</mo><mfrac><mi>H</mi><mrow><mi>H</mi><mo>+</mo><mi>M</mi></mrow></mfrac><mo>,</mo><mspace width="1.5em"/><mtext>write-back rate</mtext><mo>=</mo><mfrac><mi>W</mi><mrow><mi>H</mi><mo>+</mo><mi>M</mi></mrow></mfrac><mo>.</mo></mrow></math><span class="en">(4)</span></div>
<p class="ni">For indexes we also report the structure and, per <code>G</code> lookup, page accesses and buffer misses. The 48 runs are four policies &times; two buffer sizes &times; six workload-index
combinations (the rows of Tables IV and VI). The 32-frame pool stands for the edge device: it barely holds
the 30-page hot set of <code>scan_pollution</code> and is far smaller than any index. The 128-frame pool stands for the server clients:
it holds every hot set and the upper levels of the tree, yet neither the scan nor an index ({S['hpages']} and {S['nodes']} pages) fits.</p>
<h3>C. Implementation, Validation and Reproducibility</h3>
<p>The code is C++17 using only the STL and GoogleTest and builds with one CMake command.
We used GCC {GCC} on Ubuntu
under WSL2 (Linux {KERNEL}, x86-64, {CPU}), CMake {CMAKE}, and a warning-free Release build (<code class="nw">-O3</code>, <code class="nw">-Wall</code> <code class="nw">-Wextra</code> <code class="nw">-Wpedantic</code>). CTest runs 107 tests (59 GoogleTest cases, 48 command-line checks), which
also pass under AddressSanitizer and UndefinedBehaviorSanitizer, with identical results for all 48 experiments. An independent Python model of the four policies agrees with <code>sim</code> on every trace. All runs are scripted and checked
(hits + misses = accesses, evictions = misses &minus; frames, one index shape for every policy, a byte-identical rerun); Appendix B
gives the commit, repository and commands.</p>

<h2>V. Results</h2>
<h3>A. Validation on the Tiny Traces</h3>
<p>Table III compares our counts for <code>tiny.trace</code> at 3 frames with the expected values: all four policies match exactly.
Both tiny index dumps (30 and 56 accesses) match the expected files line by line, and the structure lines are <code>{TINY_HASH}</code> and <code>{TINY_BTREE}</code> for every policy and frame count.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table III</span><span class="tt">Validation on <code>tiny.trace</code>, 3 frames (H/M/E/WB)</span></div>
<table><thead><tr><th class="l">Policy</th><th>Expected</th><th>Ours</th><th>Match</th></tr></thead>
<tbody>{validation_rows}</tbody></table></div>
<h3>B. Buffer Pool Results</h3>
<p>Table IV and Fig. 2 give the hit ratios of the plain traces. LRU-2 is the best policy on <code>zipf_reads</code>
({v['zipf_reads_32_lru2']} and {v['zipf_reads_128_lru2']}, {pts(hr('zipf_reads','',32,'lru2'), hr('zipf_reads','',32,'lru'))} and
{pts(hr('zipf_reads','',128,'lru2'), hr('zipf_reads','',128,'lru'))} points above LRU) and on <code>mixed</code> ({v['mixed_32_lru2']} and
{v['mixed_128_lru2']}), with ARC within two points. Clock never beats LRU. On <code>scan_pollution</code> LRU and
Clock reach {v['scan_pollution_32_lru']} at 32 <i>and</i> at 128 frames, while LRU-2 and ARC reach {v['scan_pollution_32_arc']} at both
sizes: quadrupling the memory buys nothing for any policy, because the 300-page scan never fits and no scan page is ever hit again.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table IV</span><span class="tt">Hit ratio by policy and workload (best in bold)</span></div>
<table class="full"><thead><tr><th class="l">Trace</th><th>Frames</th><th>LRU</th><th>Clock</th><th>LRU-2</th><th>ARC</th></tr></thead>
<tbody>{ratio_table(TRACE_JOBS)}</tbody></table></div>
<div class="fig">{FIG2}
<div class="fcap">Figure 2. Hit ratio by policy at 128 frames on the three plain traces. LRU-2 leads on <code>zipf_reads</code> and
<code>mixed</code>; on <code>scan_pollution</code> LRU-2 and ARC tie above LRU and Clock.</div></div>
<h3>C. Index Structure</h3>
<p>Table V shows the shape of each index after <code>idx_point</code>; it is the same for every policy and frame count. The directory
doubled {S['doublings']} times to global depth {S['gd']} ({n(S['dir_entries'])} entries for {S['buckets']} buckets, {S['h_fill']}% of
bucket slots used), while the tree grew to height {S['height']} because each node holds at most four keys. The measured page accesses per
lookup are exactly those of Eq. (3): {S['h_tpl']} for the hash and {S['b_tpl']} for the B+tree.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table V</span><span class="tt">Index structure after <code>idx_point</code></span></div>
<table class="full"><thead><tr><th class="l">Measure</th><th>Hash</th><th>B+tree</th></tr></thead>
<tbody>
<tr><td class="l">global depth / height</td><td>{S['gd']}</td><td>{S['height']}</td></tr>
<tr><td class="l">pages: buckets + dir.; leaves + internal</td><td>{S['buckets']} + 1</td><td>{S['leaves']} + {S['internals']}</td></tr>
<tr><td class="l">splits: bucket / doublings; leaf / internal</td><td>{S['hsplits']} / {S['doublings']}</td><td>{S['lsplits']} / {S['isplits']}</td></tr>
<tr><td class="l">page accesses per lookup</td><td>{S['h_tpl']}</td><td>{S['b_tpl']}</td></tr>
<tr><td class="l">buffer misses per lookup, ARC 128</td><td>{v['idx_point_hash_128_arc_mpl']}</td><td>{v['idx_point_btree_128_arc_mpl']}</td></tr>
</tbody></table></div>
<h3>D. Indexes Through the Buffer Pool</h3>
<p>Table VI reports hit ratios for the index workloads, and Figs. 3 and 4 compare the indexes. ARC is the best policy in all six cells and
LRU-2 the worst in all six. The B+tree's root and upper levels do stay in the pool: with ARC at 128 frames a lookup touches
{S['b_tpl']} pages of which {B_HITS_PER_LOOKUP} are hits on average, which is why the tree's hit ratio ({v['idx_point_btree_128_arc']}) is even
higher than the hash's ({v['idx_point_hash_128_arc']}) in Fig. 3. LRU-2 needs
{v['idx_point_btree_128_lru2_mpl']} misses per lookup against {v['idx_point_btree_128_arc_mpl']} for ARC. Range scans lower the hit ratio:
on <code>idx_range</code> the {OS_['idx_range.ops'][1]['S']} scans read {n(S['scan_touches'])} pages ({S['per_scan']} per scan, about {S['leaf_per_scan']} of them leaves), and ARC falls from {v['idx_point_btree_128_arc']} to {v['idx_range_btree_128_arc']}. More memory helps every policy here (Fig. 4),
ARC from {v['idx_range_btree_32_arc']} to {v['idx_range_btree_128_arc']}, LRU-2 least ({v['idx_range_btree_32_lru2']} to
{v['idx_range_btree_128_lru2']}).</p>
<div class="tbl"><div class="tcap"><span class="tn">Table VI</span><span class="tt">Hit ratio of index workloads (best in bold)</span></div>
<table class="full"><thead><tr><th class="l">Index / workload</th><th>Frames</th><th>LRU</th><th>Clock</th><th>LRU-2</th><th>ARC</th></tr></thead>
<tbody>{ratio_table(INDEX_JOBS)}</tbody></table></div>
<div class="fig">{FIG3}
<div class="fcap">Figure 3. Hash against B+tree on <code>idx_point</code> at 128 frames. The B+tree's hit ratio is as high as the hash's because
its upper levels are always resident, but it makes three times as many page accesses.</div></div>
<div class="fig">{FIG4}
<div class="fcap">Figure 4. B+tree on <code>idx_range</code>: effect of range scans and buffer size. Quadrupling the pool raises ARC by
{pts(hr('idx_range','btree',128,'arc'), hr('idx_range','btree',32,'arc'))} points but LRU-2 by only
{pts(hr('idx_range','btree',128,'lru2'), hr('idx_range','btree',32,'lru2'))}.</div></div>

<h2>VI. Discussion and Recommendations</h2>
<h3>A. Why Each Policy Wins or Loses</h3>
<p><b>LRU and Clock.</b> Recency is their only signal, so a page read once looks as valuable as a hot page. In
<code>scan_pollution</code> each 300-page scan evicts all {HOT_PAGES} hot pages, at 32 and at 128 frames: after every scan none of them is
resident, and each of the five rounds starts with {HOT_PAGES} misses, {LRU_HOT_MISS} misses on hot reads in total against {LRU2_HOT_MISS}
(the cold start) for LRU-2 and ARC. Clock is no better: every scan page is loaded with its bit set, so the hand clears the hot pages' bits too. Elsewhere Clock trails LRU by up to {100 * CLOCK_GAP:.1f} points because one bit cannot tell a page used once since the last
sweep from one used fifty times; it also has the most write-backs on <code>mixed</code> ({v['mixed_32_clock_wb']} and
{v['mixed_128_clock_wb']}). Its advantage is cost: a hit only sets a bit. LRU does well on the indexes, second only to ARC, because the
directory and the upper tree levels are touched by every operation and so are never the least recent.</p>
<p><b>LRU-2.</b> A scan page has one access, so it is always evicted before a hot page with two; this is why LRU-2 keeps the hot set
in <code>scan_pollution</code> and has the fewest write-backs on <code>mixed</code> ({v['mixed_32_lru2_wb']} and {v['mixed_128_lru2_wb']}):
dirty hot pages have two recent accesses. The same rule hurts on the indexes. Replaying the index access streams shows that at
&ge;{MIN_SHARE}% of the misses in a full pool at most one resident page has a single access, so a newly loaded leaf or bucket is the next
victim unless it is touched again before the next miss. Leaves and buckets are reused at medium distance and rarely earn their second
access in time. This disagrees with O'Neil <i>et al.</i> {ref['lruk']}, who found LRU-2 strong on index pages; their LRU-K keeps the
history of evicted pages for a retained-information period, while the rules of this project drop it on eviction, so a reloaded page
starts again with one access. Its cost is two timestamps per page and an <i>O</i>(log <i>N</i>) update per access.</p>
<p><b>ARC.</b> In <code>scan_pollution</code> <i>p</i> never moves from 0 at either size: the scan cycle is longer than the ghost lists,
so no scan page returns as a ghost. The hot pages sit in <i>T</i><sub>2</sub>, and with <i>p</i>&nbsp;=&nbsp;0 REPLACE always evicts the scan pages
from <i>T</i><sub>1</sub>: scan resistance comes from the two lists, not from adaptation. The ghost lists pay off on the other workloads. On B+tree lookups at 128 frames ARC sees {n(ga['b1_ghost_hits'])}
<i>B</i><sub>1</sub> and {n(ga['b2_ghost_hits'])} <i>B</i><sub>2</sub> ghost hits (hash: {n(gh['b1_ghost_hits'])} and
{n(gh['b2_ghost_hits'])}). The <i>B</i><sub>1</sub> hits raise <i>p</i> (mean {ga['mean_p']} on the
B+tree, {gh['mean_p']} on the hash), which gives newly loaded leaves and buckets room in <i>T</i><sub>1</sub> to survive until their
next use, exactly what LRU-2 cannot do. ARC needs up to 2<i>N</i> page
IDs (half of them ghosts) and <i>O</i>(1) list work per access.</p>
<h3>B. Hash Against B+tree</h3>
<p>The hash creates fewer pages ({S['hpages']} against {S['nodes']}), touches {S['h_tpl']} pages per lookup against {S['b_tpl']}, and
{S['h_ins']} per insert against {S['b_ins']}. With ARC at 128 frames this is {v['idx_point_hash_128_arc_mpl']} buffer misses per lookup
against {v['idx_point_btree_128_arc_mpl']}, three times fewer, even though the B+tree has the higher hit ratio: the hit ratio describes
the cache, the number of accesses describes the index. Only the B+tree can answer <code>idx_range</code>: the hash places key <i>k</i> by
its low bits, so neighbouring keys land in unrelated buckets (our hash rejects <code>S</code>), while the B+tree descends once and follows the leaf links ({S['keys_per_scan']} keys per scan).</p>
<h3>C. Recommendation for Each Client</h3>
<p class="ni">Table VII lists our choices.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table VII</span><span class="tt">Recommended policy and index per client</span></div>
<table class="full"><thead><tr><th class="l">Client</th><th>Frames</th><th class="l">Policy</th><th class="l">Index</th><th>Hit ratio</th><th>Misses/lookup</th></tr></thead>
<tbody>
<tr><td class="l">Edge device</td><td>32</td><td class="l">ARC</td><td class="l">Hash</td><td>{v['idx_point_hash_32_arc']}</td><td>{v['idx_point_hash_32_arc_mpl']}</td></tr>
<tr><td class="l">Fast-lookup app</td><td>128</td><td class="l">ARC</td><td class="l">Hash</td><td>{v['idx_point_hash_128_arc']}</td><td>{v['idx_point_hash_128_arc_mpl']}</td></tr>
<tr><td class="l">Analytics user</td><td>128</td><td class="l">ARC</td><td class="l">B+tree</td><td>{v['idx_range_btree_128_arc']}</td><td>{v['idx_range_btree_128_arc_mpl']}</td></tr>
</tbody></table><div class="fcap">Measured on <code>idx_point</code> (analytics: <code>idx_range</code>).</div></div>
<p><b>Edge device.</b> LRU-2 is
{pts(hr('zipf_reads','',32,'lru2'), hr('zipf_reads','',32,'arc'))} points better on <code>zipf_reads</code> but
{pts(hr('idx_point','hash',32,'arc'), hr('idx_point','hash',32,'lru2'))} points worse on hash lookups; ARC has the best mean of the two
({EDGE['arc']:.4f} against {EDGE['lru2']:.4f}). The hash needs {v['idx_point_hash_32_arc_mpl']}
misses per lookup against {v['idx_point_btree_32_arc_mpl']} for the B+tree. ARC's lists and map hold at most 64 page IDs here, a few kilobytes, with <i>O</i>(1) work per access; Clock (one bit per frame) is the cheaper fallback at {v['idx_point_hash_32_clock']}.</p>
<p><b>Fast-lookup application.</b> Averaged over <code>zipf_reads</code>, <code>mixed</code> and both <code>idx_point</code> runs at 128 frames,
ARC scores {FAST['arc']:.4f}, LRU {FAST['lru']:.4f}, Clock {FAST['clock']:.4f} and LRU-2 {FAST['lru2']:.4f}. ARC needs up to 256 page IDs of metadata and
<i>O</i>(1) work per access; the price over LRU-2 is write-back traffic on <code>mixed</code> ({v['mixed_128_arc_wb']} against
{v['mixed_128_lru2_wb']}).</p>
<p><b>Analytics user.</b> Range scans need the B+tree. LRU and Clock lose the hot set on every scan; LRU-2 and ARC keep it
({v['scan_pollution_128_arc']} against {v['scan_pollution_128_lru']}), and ARC also has the best <code>idx_range</code> hit ratio
({v['idx_range_btree_128_arc']}, LRU-2 {v['idx_range_btree_128_lru2']}). Its cost is ARC's metadata plus {S['b_tpl']} page accesses per tree lookup.</p>

<h2>VII. Threats to Validity and Limitations</h2>
<p>The simulator ignores disk and CPU time, so a higher hit ratio is not a direct measure of speed. The traces are synthetic and
short, nodes hold 4 keys, delete is lazy, and there is no concurrency or pinning. Specific to our implementation: first, the hash
directory is always one page, although at global depth {S['gd']} it has {n(S['dir_entries'])} entries and would span several pages in a real
system; a multi-page directory would add accesses to every hash lookup and narrow the gap to the B+tree that drives two of our
recommendations. Second, LRU-2 forgets the history of an evicted page, as the project rules require; retained history could improve its index
results and change its ranking against ARC.</p>

<h2>VIII. Conclusion and Future Work</h2>
<p>Our simulator, validated exactly on the instructor's tiny files, shows that LRU-2 wins the plain traces but ARC is the best
policy wherever an index sits between the queries and the pool. We therefore recommend ARC for all three clients, with extendible hashing for point
lookups and a B+tree when range scans are needed. Next we would model disk timing, larger fan-out and a concurrent buffer pool with pinning.</p>

<h2>Author Contributions</h2>
<p class="contrib">All four authors contributed equally to every part: simulator core and policies (Parts 1&ndash;2), extendible hash
(Part 3), B+tree (Part 4), and experiments and report (Part 5).</p>
<h2>Acknowledgment</h2>
<p>The authors thank Ahsan Shah for the project design and the supplied traces.</p>

<h2>References</h2>
<div class="refs">
<div><span class="k">[1]</span><span>W. Effelsberg and T. H&auml;rder, &ldquo;Principles of database buffer management,&rdquo; <i>ACM Trans. Database Syst.</i>, vol. 9, no. 4, pp. 560&ndash;595, 1984.</span></div>
<div><span class="k">[2]</span><span>F. J. Corbat&oacute;, &ldquo;A paging experiment with the Multics system,&rdquo; in <i>In Honor of Philip M. Morse</i>, MIT Press, 1969, pp. 217&ndash;228.</span></div>
<div><span class="k">[3]</span><span>E. J. O&rsquo;Neil, P. E. O&rsquo;Neil, and G. Weikum, &ldquo;The LRU-K page replacement algorithm for database disk buffering,&rdquo; in <i>Proc. ACM SIGMOD</i>, 1993, pp. 297&ndash;306.</span></div>
<div><span class="k">[4]</span><span>T. Johnson and D. Shasha, &ldquo;2Q: A low overhead high performance buffer management replacement algorithm,&rdquo; in <i>Proc. VLDB</i>, 1994, pp. 439&ndash;450.</span></div>
<div><span class="k">[5]</span><span>N. Megiddo and D. S. Modha, &ldquo;ARC: A self-tuning, low overhead replacement cache,&rdquo; in <i>Proc. USENIX FAST</i>, 2003, pp. 115&ndash;130.</span></div>
<div><span class="k">[6]</span><span>H.-T. Chou and D. J. DeWitt, &ldquo;An evaluation of buffer management strategies for relational database systems,&rdquo; in <i>Proc. VLDB</i>, 1985, pp. 127&ndash;141.</span></div>
<div><span class="k">[7]</span><span>R. Fagin, J. Nievergelt, N. Pippenger, and H. R. Strong, &ldquo;Extendible hashing&mdash;a fast access method for dynamic files,&rdquo; <i>ACM Trans. Database Syst.</i>, vol. 4, no. 3, pp. 315&ndash;344, 1979.</span></div>
<div><span class="k">[8]</span><span>R. Bayer and E. McCreight, &ldquo;Organization and maintenance of large ordered indexes,&rdquo; <i>Acta Informatica</i>, vol. 1, no. 3, pp. 173&ndash;189, 1972.</span></div>
<div><span class="k">[9]</span><span>D. Comer, &ldquo;The ubiquitous B-tree,&rdquo; <i>ACM Comput. Surv.</i>, vol. 11, no. 2, pp. 121&ndash;137, 1979.</span></div>
<div><span class="k">[10]</span><span>P. J. Denning, &ldquo;The working set model for program behavior,&rdquo; <i>Commun. ACM</i>, vol. 11, no. 5, pp. 323&ndash;333, 1968.</span></div>
<div><span class="k">[11]</span><span>G. K. Zipf, <i>Human Behavior and the Principle of Least Effort</i>. Addison-Wesley, 1949.</span></div>
<div><span class="k">[12]</span><span>S. Jiang and X. Zhang, &ldquo;LIRS: An efficient low inter-reference recency set replacement policy to improve buffer cache performance,&rdquo; in <i>Proc. ACM SIGMETRICS</i>, 2002, pp. 31&ndash;42.</span></div>
<div><span class="k">[13]</span><span>S. Bansal and D. S. Modha, &ldquo;CAR: Clock with adaptive replacement,&rdquo; in <i>Proc. USENIX FAST</i>, 2004, pp. 187&ndash;200.</span></div>
</div>
</div>

<div class="appendix">
<h2>Appendix A. Complete Results of the 48 Runs</h2>
<p class="ni">Table VIII lists hits, misses and write-backs with the hit ratio for every run (best policy of each row in bold). It is
generated by <code>scripts/make_report.py</code> from <code>results/experiments.csv</code>, which also holds evictions, structure lines and
per-lookup counts. Evictions always equal misses minus frames, because the pool starts empty and every run fills it.</p>
<div class="tbl"><div class="tcap"><span class="tn">Table VIII</span><span class="tt">All runs: hits / misses / write-backs (hit ratio)</span></div>
<table class="allruns full"><thead><tr><th class="l">Workload / index</th><th>Frames</th><th>LRU</th><th>Clock</th><th>LRU-2</th><th>ARC</th></tr></thead>
<tbody>{all_runs_table()}</tbody></table></div>
<h2>Appendix B. Reproducing the Results</h2>
<p class="ni">Repository: <a href="{REPO_URL}"><code>{REPO_URL}</code></a>, code at commit <code>{CODE_COMMIT}</code>, results committed in <code>{RESULTS_COMMIT}</code>.
On Linux or WSL with GCC or Clang, CMake 3.24 or newer and Python 3 (GoogleTest is downloaded by CMake if it is not installed):</p>
<pre style="margin-top:4pt">bash scripts/build_and_test.sh build   # fresh configure + build, 107 tests, tiny rows
./build/sim traces/tiny.trace 3 lru
./build/index_sim traces/idx_tiny_btree.ops btree 3 lru --dump
python3 scripts/run_experiments.py --bin-dir build   # 48 runs, validated -> results/experiments.csv
bash scripts/build_and_test.sh build-asan --asan     # AddressSanitizer + UBSan build and tests
python3 tools/scan_rounds.py traces/scan_pollution.trace > results/logs/scan_rounds.txt
python3 scripts/make_report.py                       # this report's tables and figures</pre>
</div>
</body></html>
"""
with open(os.path.join(OUT, "report.html"), "w", encoding="utf-8", newline="\n") as fh:
    fh.write(doc)
print("wrote", os.path.join(OUT, "report.html"), "- abstract words:", ABSTRACT_WORDS)
