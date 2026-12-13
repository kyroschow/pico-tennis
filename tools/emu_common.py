"""
What the laptop emulator's page tools share (tools/emu_*.py): reading a run's
trace.json (firmware/test/emu.c) by column name, and the pages' colours.
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import json
import os

# A swing judgment's result (swing_result_t), by value
RESULTS = ["no ball", "serve", "hit", "early", "late"]
HIT = 2

# The colours, light and dark (validated dataviz palette); a page puts this in
# its <style> in place of __THEME__ and draws inside <div class="viz-root">
THEME_CSS = """
.viz-root { color-scheme: light; --surface-0:#f6f6f6; --surface-1:#ffffff; --grid:#e6e6e6; --rule:#c9c9c9;
  --text-primary:#191919; --text-secondary:#666666; --series-1:#257de0; --series-2:#f47230; --series-3:#00b894;
  --band:rgba(236,70,71,0.08); --shade:rgba(37,125,224,0.10); --row-hi:#eef4fc; }
@media (prefers-color-scheme: dark) { :root:where(:not([data-theme="light"])) .viz-root { color-scheme: dark;
  --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a; --rule:#444444; --text-primary:#efefef; --text-secondary:#9c9c9c;
  --series-1:#338ced; --series-2:#e76624; --series-3:#00a888; --band:rgba(235,98,99,0.12);
  --shade:rgba(51,140,237,0.16); --row-hi:#1f2a38; } }
:root[data-theme="dark"] .viz-root { color-scheme: dark; --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a;
  --rule:#444444; --text-primary:#efefef; --text-secondary:#9c9c9c; --series-1:#338ced; --series-2:#e76624;
  --series-3:#00a888; --band:rgba(235,98,99,0.12); --shade:rgba(51,140,237,0.16); --row-hi:#1f2a38; }
body { margin: 0; }
"""


class Row(dict):
    """One table row: row.timing, or row["timing"]"""
    __getattr__ = dict.__getitem__


def load(run_dir):
    with open(os.path.join(run_dir, "trace.json")) as f:
        return json.load(f)


def rows(trace, table):
    """The table's rows (trace.json: "w" wide, values flat in "v", names in "cols")"""
    t = trace[table]
    if "cols" not in t:
        raise SystemExit(f"{table}: no column names in this trace; run the emulator again")
    w, v, cols = t["w"], t["v"], t["cols"]
    return [Row(zip(cols, v[i:i + w])) for i in range(0, len(v), w)]


def judged_swings(trace):
    """Each judgment with the scripted swing it was for (matched by the planned
    contact), as (judgment, swing) pairs; judgments with no swing are left out"""
    swings = rows(trace, "swings")
    out = []
    for j in rows(trace, "judges"):
        s = next((s for s in swings if None not in (s.contact, j.contact) and abs(s.contact - j.contact) < 1), None)
        if s:
            out.append((j, s))
    return out


def is_hit(j):
    return int(j.result) == HIT


def half_w(trace):
    """The singles sideline's x (m): a landing past it is out"""
    return trace["consts"]["half_w_singles"]


def page_link(run_dir, out_file):
    """run_dir's playback page, relative to the page being written"""
    return os.path.relpath(os.path.join(run_dir, "index.html"), os.path.dirname(os.path.abspath(out_file)))
# ################### END AI-GENERATED CODE ###################
