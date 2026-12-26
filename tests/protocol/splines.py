"""Compare analytic line contacts before and after knot insertion with SciPy BSpline."""
import json
import math
from pathlib import Path
import random
import subprocess
import sys

from scipy.interpolate import BSpline


def check(process):
    def call(method, **payload):
        message = dict(jsonrpc="2.0", id=1, method=method, params=dict(api=1, doc="d1", **payload))
        print(json.dumps(message), file=process.stdin, flush=True)
        reply = json.loads(process.stdout.readline())["result"]
        assert reply["ok"], reply
        return reply["data"]

    def step(name, **args):
        return dict(command=name, args=args)

    rng = random.Random(7812)
    largest = 0
    for i in range(140):
        degree = i % 7 + 1
        count = rng.randint(degree + 3, degree + 11)
        # Strictly increasing control X and positive weights guarantee one vertical hit.
        controls = [[x * 5, rng.uniform(-25, 25)] for x in range(count)]
        middle = sorted(rng.sample(range(1, 1000), count - degree - 1))
        knots = [0] * (degree + 1) + middle + [1000] * (degree + 1)
        weights = [rng.uniform(.125, 6) for _ in range(count)]
        homogeneous = [[w*x, w*y, w] for (x, y), w in zip(controls, weights)]
        reference = BSpline(knots, homogeneous, degree)
        t = rng.uniform(1, 999) if i % 3 else rng.choice(middle)
        a, b, c = reference(t)
        x, y = float(a / c), float(b / c)
        curve, line, tail = [f"e{3*i+j}" for j in (1, 2, 3)]
        call("cad_batch", mode="commit", requestId=str(2*i), baseRev=2*i, commands=[
            step("draw.spline", degree=degree, knots=knots, weights=weights, controls=controls),
            step("draw.line", start=[x, -30], end=[x, 30])])

        def residual(entity):
            hits = call("cad_query", query="intersections", ids=[line, entity])["points"]
            assert len(hits) == 1, (i, hits, x, y)
            delta = math.dist(hits[0], [x, y])
            assert delta < 1e-7, (i, delta)
            return delta

        largest = max(largest, residual(curve))
        call("cad_execute", mode="commit", requestId=str(2*i + 1), baseRev=2*i + 1,
             **step("modify.split", entity=curve, fraction=t/1000))
        largest = max(largest, residual(curve), residual(tail))
    print("140 splines, 420 intersections, maximum deviation in mm", largest)


if __name__ == "__main__":
    cli = Path(sys.argv[1]).resolve() / "cadapp-cli"
    with subprocess.Popen([cli, "serve", "--stdio", "--workspace", "memory", "--allow", "inspect,edit"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as proc:
        check(proc)
        proc.stdin.close()
        assert proc.wait(timeout=5) == 0
