"""Independent, optional verification with ezdxf 1.4.5 and PyMuPDF 1.26.6."""
from pathlib import Path
import math
import subprocess
import sys
import tempfile

import ezdxf
import fitz


cli = Path(sys.argv[1]).resolve() / "cadapp-cli"
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    for version in ("2000", "2013"):
        source = root / f"fixture-{version}.dxf"
        doc = ezdxf.new("R"+version, units=4)
        model = doc.modelspace()
        model.add_line((0, 0), (100, 0))
        doc.saveas(source)
        for scale in (1, .5):
            pdf = root / f"line-{version}-{scale}.pdf"
            subprocess.check_output([cli, "convert", source, pdf, "--scale", str(scale)])
            with fitz.open(pdf) as plot:
                segments = [item for path in plot[0].get_drawings()
                            for item in path["items"] if item[0] == "l"]
                assert len(segments) == 1
                length = abs(segments[0][2] - segments[0][1])
                assert abs(length - 100*scale*72/25.4) < .1
                print(version, scale, length, "PDF points")
        model.add_point((100, 100))
        model.add_circle((12, 24), 3)
        model.add_arc((0, 10), 12, 350, 30)
        model.add_ellipse((10, 6), (3, 4), .5)
        model.add_lwpolyline([(0, 0, 1), (40, 0, 0), (40, 20, -.5)],
                             format="xyb", close=True)
        doc.saveas(source)
        target = root / f"output-{version}.dxf"
        subprocess.check_output([cli, "convert", source, target, "--version", version])
        result = ezdxf.readfile(target)
        assert result.dxfversion == doc.dxfversion and result.units == 4
        audit = result.audit()
        assert not audit.errors, audit.errors
        items = list(result.modelspace())
        assert [e.dxftype() for e in items] == [e.dxftype() for e in model]
        assert items[0].dxf.end.isclose((100, 0, 0))
        assert items[1].dxf.location.isclose((100, 100, 0))
        assert items[2].dxf.center.isclose((12, 24, 0)) and items[2].dxf.radius == 3
        assert math.isclose(items[3].dxf.start_angle, 350)
        assert math.isclose(items[3].dxf.end_angle, 30)
        assert items[4].dxf.major_axis.isclose((3, 4, 0))
        assert items[5].closed and [v[-1] for v in items[5]] == [1, 0, -.5]
        print(version, "six entities,", len(audit.fixes), "audit fixes")

    import json
    native = root / "sheets.cad2d"
    pdf = root / "sheets.pdf"
    rows = [dict(command="draw.line", args=dict(start=[0, 0], end=[100, 0]))]
    for name, scale, paper in [("Detail",1,[297,210]),("Overview",.5,[210,297])]:
        view = dict(size=[180,160], corner=[12,12], center=[50,0], scale=scale,
                    locked=True, hidden=[])
        rows.append(dict(command="layout.define", args=dict(name=name, paper=paper,
            margin=10, title=name, border=False, mono=True, views=[view])))
    request = dict(api=1,doc="d1",requestId="sheets",mode="commit",baseRev=0,commands=rows)
    subprocess.check_output([cli, "run", "-", "--json", "--save-new", native, "--workspace",
                             "memory","--allow","inspect,edit"], input=json.dumps(request).encode())
    subprocess.check_output([cli, "convert", native, pdf, "--layout","Detail","--layout","Overview"])
    with fitz.open(pdf) as sheets:
        assert len(sheets) == 2
        for page, scale, name, width in zip(sheets, (1,.5), ("Detail","Overview"),(297,210)):
            lines = [i for p in page.get_drawings() for i in p["items"] if i[0]=="l"]
            assert len(lines) == 1 and name in page.get_text(), page.get_text()
            length = abs(lines[0][2] - lines[0][1])
            print(name, page.rect, length, "PDF points")
            assert abs(page.rect.width-width*72/25.4) < 1
            assert abs(length - 100*scale*72/25.4) < .1

    example = Path(__file__).resolve().parents[2] / "examples" / "Bracket.cad2d"
    shop = root / "bracket.pdf"
    subprocess.check_output([cli, "convert", example, shop, "--layout", "Bracket",
                             "--layout", "Bore detail"])
    with fitz.open(shop) as pages:
        assert len(pages) == 2
        for page in pages:
            label = page.get_text().replace(" ", "").replace("\t", "")
            assert "±0.05" in label, label
            assert all(b[2] < page.rect.width - 25 for b in page.get_text("blocks"))
