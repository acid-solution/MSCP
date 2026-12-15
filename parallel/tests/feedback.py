"""Integration checks using temporary ASCII DIMACS graphs. No benchmark files needed."""
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile

CHECK = Path(__file__).resolve().parents[1] / "check.py"


def exercise(exe, root, leaves, seconds, flags):
    # A guaranteed 2-core. Adding private leaves exercises accumulated DP penalties.
    n = 5100
    rng = random.Random(20261214)
    edges = {(i, i+1) for i in range(1, n)}
    edges.add((1, n))
    for _ in range(n*6):
        edges.add(tuple(sorted(rng.sample(range(1, n+1), 2))))
    for i in range(leaves):
        edges.add((1+i//2, n+i+1))
    graph = "core%d.col" % leaves
    sol = graph + ".sol"
    with (root / graph).open("w", encoding="ascii") as f:
        print("p edge", n+leaves, len(edges), file=f)
        for a, b in sorted(edges):
            print("e", a, b, file=f)
    text = subprocess.check_output(
        [str(exe), graph, str(seconds), "feedback", sol, *flags],
        cwd=root, text=True, env=dict(os.environ, MSCP_AUDIT="1"), timeout=seconds+30)
    rows = [dict(field.split("=") for field in line.split()) for line in text.splitlines()
            if line.startswith("seed=")]
    if [int(r["seed"]) for r in rows] != list(range(1, 11)):
        raise RuntimeError("missing worker records")
    total = 0
    for r in rows:
        if (int(r["removed"]) != leaves or int(r["search"]) != int(bool(leaves))
                or r["aers"] != "1" or float(r["found"]) >= seconds):
            raise RuntimeError("wrong serial path or late result")
        if r["received"] != r["audits"] or (int(r["seed"]) > 6 and int(r["received"])):
            raise RuntimeError("wrong receiver or failed audit")
        if bool(int(r["shuffled"])) != ("--diverse-init" in flags and int(r["seed"]) > 1):
            raise RuntimeError("wrong greedy order")
        if int(r["evaluated"]) > int(r["pass_size"]):
            raise RuntimeError("duplicate lowering visits")
        if "--local-aers" not in flags and int(r["kept_stalls"]):
            raise RuntimeError("unexpected AERS policy")
        total += int(r["audits"])
    if not total or total > sum(int(r["board_writes"])+int(r["fusion_writes"]) for r in rows):
        raise RuntimeError("feedback not exercised or duplicate claims")
    subprocess.run([sys.executable, str(CHECK), graph, sol], cwd=root, check=True)
    print("verified imports", total, flush=True)


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as directory:
        for count in (0, 1000):
            exercise(binary, Path(directory), count, 3, sys.argv[2:])
