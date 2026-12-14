"""Verify a ParallelMSCP coloring independently, streaming the original DIMACS edges."""
from array import array
from hashlib import sha256
from pathlib import Path
import sys


def verify(graph, solution):
    with solution.open("rb") as f:
        score = int(next(f))
        colors = array("i", map(int, f))
    if not colors or min(colors) < 1 or sum(colors) != score:
        raise ValueError("incorrect objective or nonpositive colors")
    digest = sha256()
    header = False
    edges = 0
    with graph.open("rb") as f:
        for line in f:
            digest.update(line)
            fields = line.split()
            if not fields or fields[0] == b"c":
                continue
            if fields[0] == b"p" and not header:
                if int(fields[2]) != len(colors):
                    raise ValueError("vertex count mismatch")
                header = True
                continue
            if not header or fields[0] != b"e" or len(fields) != 3:
                raise ValueError("bad DIMACS line")
            a, b = map(int, fields[1:])
            if min(a,b) < 1 or max(a,b) > len(colors):
                raise ValueError("bad endpoint")
            if a != b and colors[a-1] == colors[b-1]:
                raise ValueError("conflict on %d %d" % (a,b))
            edges += 1
    if not header:
        raise ValueError("missing header")
    print("PASS", graph.name, "score", score, "vertices", len(colors), "edge_rows", edges,
          "sha256", digest.hexdigest())


if __name__ == "__main__":
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
