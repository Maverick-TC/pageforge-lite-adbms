#!/usr/bin/env python3
"""Per-round view of scan_pollution.trace (5 rounds of 200 hot reads on pages
0-29, then a 300-page scan of pages 1000-1299), using the reference model in
tools/ref_model.py (whose totals equal the C++ `sim` output on every run).

For every policy and frame count it prints, per round: misses among the 200
hot reads, and how many of the 30 hot pages are still resident after the scan.
For ARC it also prints the target p and |T1|/|T2| at the end of each phase.

    python3 tools/scan_rounds.py traces/scan_pollution.trace > results/logs/scan_rounds.txt
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ref_model  # noqa: E402

HOT_LIMIT = 1000  # hot pages are < 1000, scan pages are 1000-1299


def phases(trace):
    """Split the trace into alternating (kind, start, end) phases."""
    out, start = [], 0
    for i in range(1, len(trace) + 1):
        if i == len(trace) or (trace[i][0] >= HOT_LIMIT) != (trace[start][0] >= HOT_LIMIT):
            out.append(("scan" if trace[start][0] >= HOT_LIMIT else "hot", start, i))
            start = i
    return out


def main(argv):
    trace = ref_model.read_trace(argv[1])
    ph = phases(trace)
    end_of = {e - 1: (k, n) for n, (k, s, e) in enumerate(ph)}
    print("# scan_pollution per round (reference model). hot_miss = misses among the hot reads of the round;")
    print("# hot_resident_after_scan = hot pages (0-29) still resident after that round's scan.")
    for frames in (32, 128):
        for policy in ("lru", "clock", "lru2", "arc"):
            hot_miss = [0] * 5
            resident = set()
            after_scan, arc_state = [], []
            state = {"round": 0}

            def on_step(i, page, w, hit, victim, vd, pol, dirty):
                if victim is not None:
                    resident.discard(victim)
                resident.add(page)
                kind = "scan" if page >= HOT_LIMIT else "hot"
                if kind == "hot" and not hit:
                    hot_miss[state["round"]] += 1
                if i in end_of:
                    k, _ = end_of[i]
                    if policy == "arc":
                        arc_state.append("%s%d:p=%.1f,T1=%d,T2=%d" % (k, state["round"] + 1, pol.p, len(pol.T1), len(pol.T2)))
                    if k == "scan":
                        after_scan.append(sum(1 for x in resident if x < HOT_LIMIT))
                        state["round"] += 1

            line = ref_model.simulate(trace, frames, policy, on_step)
            print("frames=%d policy=%s total=%s hot_miss=%s hot_resident_after_scan=%s"
                  % (frames, policy, line, ",".join(map(str, hot_miss)), ",".join(map(str, after_scan))))
            if arc_state:
                print("frames=%d policy=arc state %s" % (frames, " ".join(arc_state)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
