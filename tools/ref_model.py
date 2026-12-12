#!/usr/bin/env python3
"""Independent reference model for PageForge Lite (optional tooling, stdlib only).

This is NOT part of the C++ simulator. It re-implements the four replacement
policies with deliberately naive Python lists, straight from the brief, so the
C++ results can be cross-checked on every trace. It can also print the
step-by-step ARC worksheet for tiny.trace.

Usage:
  python tools/ref_model.py sim <trace> <frames> <policy>
  python tools/ref_model.py arc-worksheet <trace> <frames>   (markdown table)
"""
import sys


def read_trace(path):
    out = []
    with open(path) as f:
        for line in f:
            s = line.strip()
            if not s or s.startswith('#'):
                continue
            page, op = s.split()
            out.append((int(page), op.upper() == 'W'))
    return out


class LRU:
    def __init__(self, c):
        self.order = []  # index 0 = least recent

    def access(self, page, resident, full):
        if page in self.order:
            self.order.remove(page)
            self.order.append(page)
            return None
        victim = None
        if full:
            victim = self.order.pop(0)
        self.order.append(page)
        return victim


class Clock:
    def __init__(self, c):
        self.c = c
        self.slot = [None] * c
        self.bit = [0] * c
        self.hand = 0

    def access(self, page, resident, full):
        if page in self.slot:
            self.bit[self.slot.index(page)] = 1
            return None
        if not full:
            i = self.slot.index(None)
            self.slot[i] = page
            self.bit[i] = 1
            return None
        while self.bit[self.hand] == 1:
            self.bit[self.hand] = 0
            self.hand = (self.hand + 1) % self.c
        victim = self.slot[self.hand]
        self.slot[self.hand] = page
        self.bit[self.hand] = 1
        self.hand = (self.hand + 1) % self.c
        return victim


class LRU2:
    def __init__(self, c):
        self.hist = {}  # page -> list of access times (at most last 2)
        self.t = 0

    def access(self, page, resident, full):
        victim = None
        if page not in self.hist and full:
            cold = [(h[0], p) for p, h in self.hist.items() if len(h) < 2]
            if cold:
                victim = min(cold)[1]
            else:
                victim = min((h[-2], p) for p, h in self.hist.items())[1]
            del self.hist[victim]
        h = self.hist.setdefault(page, [])
        h.append(self.t)
        del h[:-2]
        self.t += 1
        return victim


class ARC:
    """Megiddo & Modha ARC. Lists are Python lists, index 0 = LRU end."""

    def __init__(self, c):
        self.c = c
        self.p = 0.0
        self.T1, self.T2, self.B1, self.B2 = [], [], [], []
        self.note = ''

    def _replace(self, x):
        if self.T1 and ((x in self.B2 and len(self.T1) == self.p) or len(self.T1) > self.p):
            v = self.T1.pop(0)
            self.B1.append(v)
        else:
            v = self.T2.pop(0)
            self.B2.append(v)
        return v

    def access(self, x, resident, full):
        c = self.c
        if x in self.T1:
            self.T1.remove(x); self.T2.append(x); self.note = 'case I: T1 hit -> MRU T2'
            return None
        if x in self.T2:
            self.T2.remove(x); self.T2.append(x); self.note = 'case I: T2 hit -> MRU T2'
            return None
        if x in self.B1:
            d = max(len(self.B2) / len(self.B1), 1.0)
            self.p = min(float(c), self.p + d)
            v = self._replace(x)
            self.B1.remove(x); self.T2.append(x)
            self.note = 'case II: B1 ghost hit, p += %.4g' % d
            return v
        if x in self.B2:
            d = max(len(self.B1) / len(self.B2), 1.0)
            self.p = max(0.0, self.p - d)
            v = self._replace(x)
            self.B2.remove(x); self.T2.append(x)
            self.note = 'case III: B2 ghost hit, p -= %.4g' % d
            return v
        v = None
        if len(self.T1) + len(self.B1) == c:
            if len(self.T1) < c:
                g = self.B1.pop(0)
                v = self._replace(x)
                self.note = 'case IV.A: trim B1 ghost %d, REPLACE' % g
            else:
                v = self.T1.pop(0)
                self.note = 'case IV.A: |T1|=c, drop LRU T1 (no ghost)'
        else:
            tot = len(self.T1) + len(self.T2) + len(self.B1) + len(self.B2)
            if tot >= c:
                g = None
                if tot == 2 * c:
                    g = self.B2.pop(0)
                v = self._replace(x)
                self.note = 'case IV.B: ' + ('trim B2 ghost %d, ' % g if g is not None else '') + 'REPLACE'
            else:
                self.note = 'case IV.B: cold miss, free frame'
        self.T1.append(x)
        return v


POLICIES = {'lru': LRU, 'clock': Clock, 'lru2': LRU2, 'arc': ARC}


def simulate(trace, frames, policy, on_step=None):
    pol = POLICIES[policy](frames)
    resident, dirty = set(), set()
    hits = misses = ev = wb = 0
    for i, (page, w) in enumerate(trace):
        full = len(resident) >= frames
        hit = page in resident
        was_dirty_victim = False
        victim = pol.access(page, resident, full and not hit)
        if hit:
            hits += 1
        else:
            misses += 1
            if victim is not None:
                ev += 1
                resident.discard(victim)
                if victim in dirty:
                    wb += 1
                    was_dirty_victim = True
                    dirty.discard(victim)
            resident.add(page)
        if w:
            dirty.add(page)
        if on_step:
            on_step(i, page, w, hit, victim, was_dirty_victim, pol, dirty)
    assert len(resident) <= frames
    tot = hits + misses
    ratio = hits / tot if tot else 0.0
    return '%s,%d,%d,%d,%d,%d,%.4f' % (policy, frames, hits, misses, ev, wb, ratio)


def arc_worksheet(trace, frames):
    rows = []

    def fmt(lst):
        return '[' + ' '.join(str(x) for x in lst) + ']'

    def step(i, page, w, hit, victim, vd, pol, dirty):
        rows.append('| %d | %d%s | %s | %s | %s | %s | %s | %s | %s | %s | %s |' % (
            i + 1, page, 'W' if w else 'R', 'HIT' if hit else 'miss',
            ('%g' % pol.p), fmt(pol.T1), fmt(pol.T2), fmt(pol.B1), fmt(pol.B2),
            '-' if victim is None else str(victim), 'yes' if vd else '-',
            pol.note))

    line = simulate(trace, frames, 'arc', step)
    print('| # | access | result | p after | T1 (LRU..MRU) | T2 (LRU..MRU) | B1 ghosts | B2 ghosts | victim | write-back | case |')
    print('|---|---|---|---|---|---|---|---|---|---|---|')
    print('\n'.join(rows))
    print()
    print('Final CSV line: `%s`' % line)


def main(argv):
    if len(argv) >= 5 and argv[1] == 'sim':
        print(simulate(read_trace(argv[2]), int(argv[3]), argv[4]))
    elif len(argv) >= 4 and argv[1] == 'arc-worksheet':
        arc_worksheet(read_trace(argv[2]), int(argv[3]))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
