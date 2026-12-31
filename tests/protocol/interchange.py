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
        curve = model.add_open_spline([(3, 0), (3, 3), (0, 3)], degree=2)
        curve.weights = [1, 2**-.5, 1]
        curve.dxf.flags = 4
        model.add_text("Bore A", height=2.5, rotation=30).set_placement((10, 7))
        pin = doc.blocks.new("Pin", base_point=(3, 4))
        pin.add_circle((3, 4), radius=2)
        assembly = doc.blocks.new("Assembly")
        assembly.add_blockref("Pin", (4, 5))
        model.add_blockref("Assembly", (41, 9), dxfattribs={"rotation": 25, "xscale": 2, "yscale": 2})
        layer = doc.layers.add("Notes", color=1, linetype="DASHED", lineweight=35, plot=False)
        layer.lock()
        if version == "2013":
            layer.rgb = (50, 102, 170)
        label = "WELD " + ("A" * 246) + "\\PTEST B"
        model.add_mtext(label, dxfattribs={"layer":"Notes", "char_height":3.5}).set_location((8, 9), rotation=30)
        model.add_ray((2, 3), (3, 4))
        model.add_xline((6, 7), (-4, 3))
        doc.saveas(source)
        target = root / f"output-{version}.dxf"
        subprocess.check_output([cli, "convert", source, target, "--version", version])
        result = ezdxf.readfile(target)
        assert result.dxfversion == doc.dxfversion and result.units == 4
        audit = result.audit()
        assert not audit.errors and not audit.fixes, (audit.errors, audit.fixes)
        items = list(result.modelspace())
        assert [e.dxftype() for e in items] == [e.dxftype() for e in model]
        assert items[0].dxf.end.isclose((100, 0, 0))
        assert items[1].dxf.location.isclose((100, 100, 0))
        assert items[2].dxf.center.isclose((12, 24, 0)) and items[2].dxf.radius == 3
        assert math.isclose(items[3].dxf.start_angle, 350)
        assert math.isclose(items[3].dxf.end_angle, 30)
        assert items[4].dxf.major_axis.isclose((3, 4, 0))
        assert items[5].closed and [v[-1] for v in items[5]] == [1, 0, -.5]
        assert list(items[6].knots) == list(curve.knots)
        assert list(items[6].weights) == list(curve.weights)
        assert items[6].construction_tool().point(.5).isclose((3 / math.sqrt(2),) * 2)
        assert items[7].dxf.text == "Bore A" and math.isclose(items[7].dxf.rotation, 30)
        assert items[7].dxf.insert.isclose((10, 7)) and items[7].dxf.height == 2.5
        assert items[8].dxf.name == "Assembly" and items[8].dxf.xscale == 2
        assert result.blocks["Pin"].block.dxf.base_point.isclose((3,4))
        hole = next(next(items[8].virtual_entities()).virtual_entities())
        assert hole.dxf.radius == 4
        rad = math.radians(25)
        assert hole.dxf.center.isclose((41+8*math.cos(rad)-10*math.sin(rad),
                                        9+8*math.sin(rad)+10*math.cos(rad)))
        notes = result.layers.get("Notes")
        assert notes.is_locked() and not notes.dxf.plot and notes.dxf.lineweight == 35
        assert notes.dxf.linetype.upper() == "DASHED"
        assert notes.rgb == (50, 102, 170) if version == "2013" else notes.color == 1
        assert items[9].dxf.layer == "Notes" and items[9].text == label
        assert items[9].dxf.insert.isclose((8, 9)) and math.isclose(items[9].get_rotation(), 30)
        assert items[9].dxf.char_height == 3.5
        native_result = root / f"roundtrip-{version}.cad2d"
        subprocess.check_output([cli, "convert", target, native_result])
        import json
        reloaded = json.loads(native_result.read_bytes())
        for item, origin, direction in [(items[10], (2, 3), (.6, .8)), (items[11], (6, 7), (-.8, .6))]:
            assert item.dxf.start.isclose(origin) and item.dxf.unit_vector.isclose(direction)
        assert reloaded["geometry"][9]["text"] == label.replace("\\P", "\n")
        assert reloaded["layers"]["Notes"]["pattern"] == "dashed"
        assert reloaded["layers"]["Notes"]["locked"] and not reloaded["layers"]["Notes"]["printable"]
        print(version, "twelve model entities,", len(audit.fixes), "audit fixes")

    source = root / "legacy.dxf"
    legacy = ezdxf.new("R12")
    path = legacy.modelspace().add_polyline2d([(0, 0), (1, 0), (1, 2)], close=True)
    path.vertices[0].dxf.bulge = -.5
    legacy.saveas(source)
    target = root / "legacy-mm.dxf"
    subprocess.check_output([cli, "convert", source, target, "--input-units", "in"])
    result = ezdxf.readfile(target)
    poly = result.modelspace()[0]
    assert poly.closed and poly[0][-1] == -.5 and poly[2][1] == 50.8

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
            assert len(lines) == 1, (len(lines),lines[:2],page.get_fonts(),page.get_text())
            assert name in page.get_text(), (name,page.get_text(),page.get_fonts())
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

    # The off-centre bore distinguishes a correct model-to-page reflection from a
    # symmetric plate. A non-printable red diagonal must not cross the opening.
    from xml.etree import ElementTree as xml
    drawing = root / "section.cad2d"
    plate = dict(format="CommonsCAD", schemaVersion=1, applicationVersion="0.0.1",
                 documentId="81f55f45-498e-4ad4-a5a8-ffd373bbb174", units="mm",
                 geometry=[
                     dict(id="e1", type="rectangle", min=[0, 0], max=[100, 50]),
                     dict(id="e2", type="circle", center=[50, 15], radius=10),
                     dict(id="e3", type="hatch", entity="e1", holes=["e2"], pattern="solid"),
                     dict(id="e4", type="text", text="Ø±", position=[5, 6], height=3),
                     dict(id="e5", type="line", start=[0, 0], end=[100, 30], layer="Reference")],
                 layers={"0": dict(visible=True, locked=False),
                         "Reference": dict(visible=True, locked=False, frozen=False,
                                           printable=False, color="#ff0000", pattern="continuous",
                                           lineweight=.25, opacity=1)})
    drawing.write_text(json.dumps(plate), encoding="utf-8")
    svg, png = drawing.with_suffix(".svg"), drawing.with_suffix(".png")
    subprocess.check_output([cli, "convert", drawing, svg])
    subprocess.check_output([cli, "convert", drawing, png, "--dpi", "254"])
    page = xml.parse(svg).getroot()
    for key, mm in (("width", 120), ("height", 70)):
        assert page.get(key).endswith("mm") and abs(float(page.get(key)[:-2]) - mm) < .04
    assert "Ø±" in "".join(page.itertext())
    assert not page.findall(".//{*}line")
    assert any(p.get("fill-rule") == "evenodd" and p.get("d").count("M") == 2
               for p in page.findall(".//{*}path"))
    assert any(abs(float(g.get("stroke-width", 0))*25.4/720 - .25) < .0001
               and any(abs(float(r.get("width"))*25.4/720 - 100) < .001 for r in g.findall("{*}rect"))
               for g in page.findall(".//{*}g"))
    pixels = fitz.Pixmap(str(png))
    assert (pixels.width, pixels.height, pixels.xres, pixels.yres) == (1200, 700, 254, 254)
    assert pixels.pixel(600, 450)[:3] == (255, 255, 255)
    assert pixels.pixel(600, 250)[:3] == (0, 0, 0)
    print("Section plate orientation, lineweight, bore and non-printing layer verified")

    # QSvgGenerator cannot rely on a device clip. Check the actual material
    # segments either side of the bore, in both hatch directions.
    hatch = plate["geometry"][2]
    for name in ("section", "cross", "custom"):
        hatch.update(pattern=name, angle=0, spacing=5)
        if name == "custom":
            hatch["pat"] = "*Grid,continuous\n0,0,0,0,5\n90,0,0,0,5"
        drawing.write_text(json.dumps(plate), encoding="utf-8")
        output = root / f"pattern-{name}.svg"
        subprocess.check_output([cli, "convert", drawing, output])
        page = xml.parse(output).getroot()
        rect = next(r for r in page.findall(".//{*}rect") if float(r.get("width")) < 3000)
        left, top = float(rect.get("x")), float(rect.get("y"))
        unit = 720 / 25.4
        horizontal, vertical = [], []
        for polyline in page.findall(".//{*}polyline"):
            points = [tuple(map(float, p.split(","))) for p in polyline.get("points").split()]
            (x, y), (u, v) = [((x-left)/unit, 50-(y-top)/unit) for x, y in points]
            for x1, y1 in ((x,y), (u,v)):
                assert -.001 <= x1 <= 100.001 and -.001 <= y1 <= 50.001, points
            if abs(y-15) < .001 and abs(v-15) < .001:
                horizontal.append((round(x, 3), round(u, 3)))
            if abs(x-50) < .001 and abs(u-50) < .001:
                vertical.append((round(y, 3), round(v, 3)))
        assert sorted(horizontal) == [(0, 40), (60, 100)], horizontal
        assert sorted(vertical) == ([] if name == "section" else [(0, 5), (25, 50)]), vertical
    print("Section, cross and continuous PAT strokes clipped at bore edges")

with tempfile.TemporaryDirectory() as folder:
    source = Path(folder) / "unsupported.dxf"
    target = source.with_suffix(".cad2d")
    doc = ezdxf.new("R2013", units=4)
    model = doc.modelspace()
    model.add_line((0, 0), (0, 10))
    hatch = model.add_hatch()
    hatch.paths.add_polyline_path([(0, 0), (1, 0), (1, 2)], is_closed=True)
    leader = model.add_leader([(1, 0), (4, 3), (8, 3)])
    doc.saveas(source)
    for args in (["validate", source], ["convert", source, target]):
        refused = subprocess.run([cli, *args], capture_output=True)
        assert refused.returncode == 1 and not target.exists()
        report = json.loads(refused.stdout)
        assert report["error"]["code"] == "UNSUPPORTED_ENTITY"
        details = report["error"]["details"]
        assert details["counts"] == {"HATCH": 1, "LEADER": 1}
        assert details["unsupportedRecords"] == 2 and details["imported"] == 0
        assert [r["handle"] for r in details["examples"]] == [hatch.dxf.handle, leader.dxf.handle]
    print("Unsupported DXF record counts and source handles verified")
# Preserve the definition-local anchor and the transformed, per-insert label.
for version in ("2000", "2013"):
    with tempfile.TemporaryDirectory() as folder:
        root=Path(folder)
        source=root/"in.dxf"
        native=root/"fixture.cad2d"
        target=root/"roundtrip.dxf"
        doc=ezdxf.new("R"+version, units=4)
        block=doc.blocks.new("Valve", base_point=(3,4))
        block.add_circle((3,4), 2)
        block.add_attdef("TAG", insert=(5,7), text="V1", height=1.5,
                         dxfattribs={"rotation":15})
        ref=doc.modelspace().add_blockref("Valve",(20,30), dxfattribs={
            "rotation":90, "xscale":2, "yscale":2, "zscale":2})
        ref.add_attrib("TAG", "V42", (14,34), dxfattribs={"height":3,"rotation":105})
        doc.saveas(source)
        def convert(*args):
            run=subprocess.run([cli,"convert",*args], capture_output=True)
            assert run.returncode==0, run.stdout
        convert(source,native)
        data=json.loads(native.read_bytes())
        assert data["blocks"]["Valve"]["attributes"][0]["position"] == [5,7]
        assert data["geometry"][0]["attributes"] == [{"tag":"TAG","value":"V42"}]
        convert(native,target,"--version",version)
        out=ezdxf.readfile(target)
        audit=out.audit()
        assert not audit.errors and not audit.fixes, (audit.errors,audit.fixes)
        definition=out.blocks["Valve"].get_attdef("TAG")
        assert definition.dxf.text=="V1" and definition.dxf.insert.isclose((5,7,0))
        value=out.modelspace().query("INSERT").first.get_attrib("TAG")
        assert value.dxf.text=="V42" and value.dxf.insert.isclose((14,34,0))
        assert math.isclose(value.dxf.rotation,105) and value.dxf.height==3
        again=root/"return.cad2d"
        convert(target,again)
        assert json.loads(again.read_bytes())["geometry"]==data["geometry"]
        ref.get_attrib("TAG").dxf.insert=(100,35)
        doc.saveas(source)
        refused=root/"moved.cad2d"
        result=subprocess.run([cli,"convert",source,refused],capture_output=True)
        assert result.returncode==1 and not refused.exists()
        assert json.loads(result.stdout)["error"]["code"]=="UNSUPPORTED_ENTITY"
        print(version,"attribute placement, override and rejection of displaced labels verified")

# Model-space leaders refer to MTEXT handles, including forward references.
for version in ("2000", "2013"):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        source = root / "leaders.dxf"
        drawing = root / "labels.cad2d"
        target = root / "annotations.dxf"
        d = ezdxf.new("R"+version, units=4)
        m = d.modelspace()
        first = m.add_leader([(1, 1), (4, 3)], dxfattribs=dict(annotation_type=0))
        text = m.add_mtext("BORE", dxfattribs=dict(insert=(4, 6), char_height=3))
        first.dxf.annotation_handle = text.dxf.handle
        second = m.add_leader([(1, 5), (4, 3)], dxfattribs=dict(annotation_type=0, annotation_handle=text.dxf.handle))
        d.saveas(source)
        subprocess.check_output([cli,"convert",source,drawing])
        label, = json.loads(drawing.read_bytes())["geometry"]
        assert label["type"] == "leader" and label["text"] == "BORE"
        assert label["tips"] == [[1, 1], [1, 5]]
        subprocess.check_output([cli,"convert",drawing,target,"--version",version])
        out = ezdxf.readfile(target)
        audit = out.audit()
        assert not audit.errors and not audit.fixes, (audit.errors, audit.fixes)
        shared, = out.modelspace().query("MTEXT")
        arrows = list(out.modelspace().query("LEADER"))
        assert len(arrows) == 2
        for arrow, y in zip(arrows, (1,5)):
            assert arrow.dxf.annotation_handle == shared.dxf.handle
            assert tuple(arrow.vertices[0]) == (1, y, 0) and tuple(arrow.vertices[1]) == (4, 3, 0)
        again = root / "reopened.cad2d"
        subprocess.check_output([cli,"convert",target,again])
        assert json.loads(again.read_bytes())["geometry"] == [label]
        second.dxf.annotation_handle = "BAD"
        d.saveas(source)
        failed = subprocess.run([cli, "validate", source], capture_output=True)
        assert failed.returncode == 1 and json.loads(failed.stdout)["error"]["code"] == "UNSUPPORTED_ENTITY"
        print(version, "shared leader annotation and dangling handle rejection verified")
