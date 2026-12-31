"""Time native load through PDF publication for five deterministic drafting workloads."""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import fitz


def fixture(kind):
    source = Path(__file__).resolve().parents[2] / "examples" / "Bracket.cad2d"
    document = json.loads(source.read_bytes())
    rows = []
    document["geometry"] = rows
    layouts = []
    document["drafting"] = dict(active="World", frames=[], isolated="",
                                order=["0", "Notes"])

    def add(shape, **fields):
        name = f"e{len(rows) + 1}"
        rows.append(dict(type=shape, id=name, layer="0", **fields))
        return name

    for i in range(1024):
        x, y = 3 + i % 32 * 6, 3 + i // 32 * 6
        if kind == "hatch":
            outline = add("circle", center=[x, y], radius=2)
            add("hatch", entity=outline, holes=[], origin=[x, y], spacing=.5,
                pattern="cross", angle=.3)
        elif kind == "curve":
            add("spline", controls=[[x-2, y], [x-1, y+2], [x+1, y-2], [x+2, y]],
                degree=3, knots=[0]*4 + [1]*4, weights=[1, 2, 2, 1])
        elif kind == "text":
            add("text", position=[x-2, y], text=f"T{i:04}", height=1)
        elif kind == "block":
            add("block", position=[x, y], name="Section", angle=.5, scale=.4)
        elif kind == "sheet":
            add("line", start=[x-1, y-1], end=[x+1, y+1])
        else:
            raise ValueError(kind)
    if kind == "sheet":
        document["drafting"]["layouts"] = layouts
        for n in range(8):
            name = f"Strip{n}"
            views = [dict(size=[124, 150], corner=[12 + 140*j, 30], center=[96, cy],
                          scale=s, locked=True, hidden=[])
                     for j, (cy, s) in enumerate([(96, .6), (12 + n*24, 1)])]
            layouts.append(dict(name=name, paper=[297, 210], margin=10, title=name,
                                border=True, mono=True, views=views))
    return document


def measure(cli, folder, kind):
    doc = fixture(kind)
    source = folder / f"{kind}.cad2d"
    target = source.with_suffix(".pdf")
    source.write_text(json.dumps(doc, separators=(",", ":")), encoding="utf-8")
    names = [layout["name"] for layout in doc["drafting"].get("layouts", [])]
    args = [arg for name in names for arg in ("--layout", name)]
    start = time.perf_counter()
    reply = subprocess.check_output([cli, 'convert', source, target, *args], timeout=60)
    duration = time.perf_counter() - start

    assert json.loads(reply)["ok"]
    with fitz.open(target) as pages:
        assert len(pages) == (len(names) or 1)
        for page in pages:
            if kind == "text":
                labels = re.findall(r"T[0-9]{4}", "".join(page.get_text().split()))
                assert set(labels) == {f"T{i:04}" for i in range(1024)}, len(labels)
            else:
                if names:
                    assert names[page.number] in page.get_text()
                strokes = sum(op == "stroke-path" for op, *_ in page.get_bboxlog())
                minimum = {"hatch": 2048, "curve": 1024, "block": 4096, "sheet": 1024}
                assert strokes >= minimum[kind], (kind, strokes)
        print(json.dumps(dict(workload=kind, entities=len(doc["geometry"]), pages=len(pages),
                              bytes=target.stat().st_size, loadAndPlotMs=round(duration*1000, 2))))


if __name__ == "__main__":
    binary = "cadapp-cli.exe" if sys.platform == "win32" else "cadapp-cli"
    with tempfile.TemporaryDirectory() as folder:
        for kind in ("hatch", "curve", "text", "block", "sheet"):
            measure(Path(sys.argv[1]).resolve() / binary, Path(folder), kind)
