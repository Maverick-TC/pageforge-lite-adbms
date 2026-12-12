# ARC hand-trace worksheet — tiny.trace, c = 3 frames

Prepared **before** the C++ ARC class was written, from the independent Python
reference model (`tools/ref_model.py arc-worksheet traces/tiny.trace 3`).
It is a checking aid: the brief asks every member to draw T1, T2, B1 and B2 on
paper for tiny.trace. Use this table to check your own drawing **after** you
have done it yourself, row by row. (This document does not claim that anyone
has already done the paper exercise.)

## Rules used (Megiddo & Modha, 2003)

* `c = 3`, `p = 0` (a real number). T1/T2 are resident; B1/B2 hold page IDs only.
* **Case I** — x in T1 or T2: hit; move x to the MRU end of T2.
* **Case II** — x in B1 (ghost hit = miss): `p = min(c, p + max(|B2|/|B1|, 1))`; REPLACE; move x to MRU of T2.
* **Case III** — x in B2 (ghost hit = miss): `p = max(0, p - max(|B1|/|B2|, 1))`; REPLACE; move x to MRU of T2.
* **Case IV** — x nowhere (cold miss):
  * A: `|T1|+|B1| = c`: if `|T1| < c` delete LRU of B1 then REPLACE; else drop LRU of T1 (an eviction with no ghost).
  * B: otherwise, if `|T1|+|T2|+|B1|+|B2| >= c`: if that total is `2c` delete LRU of B2; then REPLACE.
  * Put x at MRU of T1.
* **REPLACE(x, p)**: if T1 non-empty and (`|T1| > p` or (x in B2 and `|T1| = p`)) move LRU of T1 to MRU of B1, else move LRU of T2 to MRU of B2. The page that leaves T1/T2 is the **eviction**; a write-back is counted if it was dirty.
* Trimming a ghost (B1/B2 LRU) is **not** an eviction and never a write-back.

Lists are written LRU → MRU (left = least recent). Lists, `p` and the case are shown **after** the access.
Dirty pages: page 3 dirtied at #3, 5 at #7, 4 at #11, 1 at #16 (each W). A dirty flag is cleared when its page is evicted.

| # | access | result | p after | T1 (LRU..MRU) | T2 (LRU..MRU) | B1 ghosts | B2 ghosts | victim | write-back | case |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 1R | miss | 0 | [1] | [] | [] | [] | - | - | case IV.B: cold miss, free frame |
| 2 | 2R | miss | 0 | [1 2] | [] | [] | [] | - | - | case IV.B: cold miss, free frame |
| 3 | 3W | miss | 0 | [1 2 3] | [] | [] | [] | - | - | case IV.B: cold miss, free frame |
| 4 | 1R | HIT | 0 | [2 3] | [1] | [] | [] | - | - | case I: T1 hit -> MRU T2 |
| 5 | 4R | miss | 0 | [3 4] | [1] | [2] | [] | 2 | - | case IV.B: REPLACE |
| 6 | 2R | miss | 1 | [4] | [1 2] | [3] | [] | 3 | yes | case II: B1 ghost hit, p += 1 |
| 7 | 5W | miss | 1 | [4 5] | [2] | [3] | [1] | 1 | - | case IV.B: REPLACE |
| 8 | 1R | miss | 0 | [5] | [2 1] | [3 4] | [] | 4 | - | case III: B2 ghost hit, p -= 1 |
| 9 | 2R | HIT | 0 | [5] | [1 2] | [3 4] | [] | - | - | case I: T2 hit -> MRU T2 |
| 10 | 3R | miss | 1 | [5] | [2 3] | [4] | [1] | 1 | - | case II: B1 ghost hit, p += 1 |
| 11 | 4W | miss | 2 | [5] | [3 4] | [] | [1 2] | 2 | - | case II: B1 ghost hit, p += 1 |
| 12 | 5R | HIT | 2 | [] | [3 4 5] | [] | [1 2] | - | - | case I: T1 hit -> MRU T2 |
| 13 | 1R | miss | 1 | [] | [4 5 1] | [] | [2 3] | 3 | - | case III: B2 ghost hit, p -= 1 |
| 14 | 6R | miss | 1 | [6] | [5 1] | [] | [2 3 4] | 4 | yes | case IV.B: REPLACE |
| 15 | 2R | miss | 0 | [] | [5 1 2] | [6] | [3 4] | 6 | - | case III: B2 ghost hit, p -= 1 |
| 16 | 1W | HIT | 0 | [] | [5 2 1] | [6] | [3 4] | - | - | case I: T2 hit -> MRU T2 |
| 17 | 3R | miss | 0 | [] | [2 1 3] | [6] | [4 5] | 5 | yes | case III: B2 ghost hit, p -= 1 |
| 18 | 7R | miss | 0 | [7] | [1 3] | [6] | [5 2] | 2 | - | case IV.B: trim B2 ghost 4, REPLACE |
| 19 | 1R | HIT | 0 | [7] | [3 1] | [6] | [5 2] | - | - | case I: T2 hit -> MRU T2 |
| 20 | 2R | miss | 0 | [] | [3 1 2] | [6 7] | [5] | 7 | - | case III: B2 ghost hit, p -= 1 |
| 21 | 3R | HIT | 0 | [] | [1 2 3] | [6 7] | [5] | - | - | case I: T2 hit -> MRU T2 |
| 22 | 4R | miss | 0 | [4] | [2 3] | [6 7] | [1] | 1 | yes | case IV.B: trim B2 ghost 5, REPLACE |
| 23 | 5R | miss | 0 | [5] | [2 3] | [7 4] | [1] | 4 | - | case IV.A: trim B1 ghost 6, REPLACE |
| 24 | 1R | miss | 0 | [] | [2 3 1] | [7 4 5] | [] | 5 | - | case III: B2 ghost hit, p -= 2 |

Final CSV line: `arc,3,6,18,15,4,0.2500`

Totals: 6 hits (#4, #9, #12, #16, #19, #21), 18 misses, 15 evictions
(misses 1–3 used free frames), 4 write-backs (#6 evicts dirty 3, #14 evicts
dirty 4, #17 evicts dirty 5, #22 evicts dirty 1). Matches Table 5 of the brief:
`arc,3,6,18,15,4,0.2500`.

Things to notice while drawing:
* #6 and #10/#11 are **B1 ghost hits**: they count as misses but push `p` up
  (favour recency); #8, #13, #15, #17, #20, #24 are **B2 ghost hits** pushing `p` down.
* #10: `|B2|/|B1| = 1/2`, so the increment is `max(0.5, 1) = 1` — the `max(…,1)` matters.
* #24: before the access `|B1|/|B2| = 2/1 = 2`, so `p` would become -2 but is floored at 0.
* #18 and #22 show the `2c` rule: the ghost directory is full, so the LRU of B2 is trimmed before REPLACE.
* #23 is case IV.A with `|T1| < c`: the LRU of B1 (6) is trimmed.
