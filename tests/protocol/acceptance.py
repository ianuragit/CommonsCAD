"""Drawing-level acceptance scenarios shared by packaged and build-tree tests."""
import math


def step(command, **args):
    return dict(command=command, args=args)


def named(alias, command, **args):
    return dict(step(command, **args), **{"as": alias})


def workflow(call):
    session = call("cad_session")
    common = dict(doc=session["doc"], api=session["data"]["api"])
    revision = session["rev"]
    assert revision == 0
    guide = call("cad_guide")["data"]["instructions"]
    assert "cad_describe" in guide and "baseRev" in guide and "cad_query" in guide
    commands = call("cad_describe")["data"]["commands"]

    def query(name, **options):
        reply = call("cad_query", query=name, **common, **options)
        assert reply["ok"] and reply["rev"] == revision, reply
        return reply["data"]

    def edit(method, mode="commit", error=None, **params):
        nonlocal revision
        reply = call(method, **common, baseRev=revision, requestId=f"edit{revision}",
                     mode=mode, **params)
        if error:
            assert not reply["ok"] and reply["error"]["code"] == error, reply
            assert reply["error"]["remedy"]
            return
        if mode == "commit":
            revision += 1
        assert reply["ok"] and reply["rev"] == revision, reply
        return reply["data"]

    def undo(receipt, action="undo"):
        edit("cad_history", action=action, undoId=receipt["undoId"])

    assert query("summary")["counts"] == {}
    rectangle = next(key for key in commands if key.endswith(".rectangle"))
    create = call("cad_describe", command=rectangle)["data"]["example"]
    edit("cad_execute", mode="preview", **create)
    assert query("entities")["total"] == 0
    profile = edit("cad_execute", **create)["entityId"]
    rule = call("cad_describe", command="constraint.set")["data"]
    assert "width" in rule["inputSchema"]["properties"]["kind"]["enum"]
    resize = rule["example"]
    resize["args"].update(kind="width", entity=profile, value=120)
    receipt = edit("cad_execute", **resize)
    assert query("measure", ids=[profile])["items"][0]["areaMm2"] == 6000
    assert query("validate")["constrained"] == 1
    undo(receipt)

    line = edit("cad_execute", **step("draw.line", start=[0, 0], end=[40, 0]))["entityId"]
    original = query("entities")["items"]
    change = edit("cad_batch", commands=[
        step("modify.offset", entity=line, distance=10),
        named("mirror", "modify.mirror", entity=profile, keepOriginal=True, **{"from":[0, 0], "to":[0, 10]}),
        named("copy", "modify.copy", entity={"ref":"mirror.entityId"}, delta=[110, 0]),
        step("modify.rotate", entity={"ref":"copy.entityId"}, center=[0, 0], angle=math.pi/2)])
    transformed = query("entities")["items"]
    assert transformed[:2] == original
    assert transformed[2]["start"] == [0, 10] and transformed[2]["end"] == [40, 10]
    for part, points in zip(transformed[3:], [
            [[0, 0], [-100, 0], [-100, 50], [0, 50]],
            [[0, 110], [0, 10], [-50, 10], [-50, 110]]]):
        assert part["closed"] and len(part["vertices"]) == 4
        assert all(math.dist(a, b) < 1e-10 for a, b in zip(part["vertices"], points)), part
    measures = query("measure", ids=change["created"])["items"]
    assert len(measures) == 3
    assert all(math.isclose(m["signedAreaMm2"], -5000) for m in measures[1:])
    undo(change)
    assert query("entities")["items"] == original
    undo(change, "redo")
    assert query("entities")["items"] == transformed

    mark = edit("cad_execute", **step("annotate.dimension.aligned", entity=line,
                                      position=[30, 30]))["entityId"]

    def measurement():
        return query("measure", ids=[mark])["items"][0]

    lengthen = edit("cad_execute", **step("modify.length", entity=line, length=70))
    assert measurement()["valueMm"] == 70
    undo(lengthen)
    assert measurement()["valueMm"] == 40
    undo(lengthen, "redo")
    assert measurement()["valueMm"] == 70
    removal = edit("cad_execute", **step("modify.delete", entity=line))
    assert measurement()["orphan"] and query("validate")["orphanExamples"] == [mark]
    undo(removal)
    assert measurement()["valueMm"] == 70
    undo(removal, "redo")
    repair = step("modify.reassociate", entity=mark, previous=line, replacement=transformed[3]["id"])
    edit("cad_execute", error="UNSUPPORTED_ENTITY", **repair)
    assert measurement()["orphan"]
    replacement = edit("cad_execute", **step("draw.line", start=[0, 0], end=[18, 24]))["entityId"]
    repair["args"]["replacement"] = replacement
    fix = edit("cad_execute", **repair)
    assert measurement()["valueMm"] == 30
    undo(fix)
    assert measurement()["orphan"]
    undo(fix, "redo")
    fragment = query("fragment", ids=[replacement, mark])
    paste = edit("cad_execute", **step("edit.paste", fragment=fragment, delta=[5, 5]))
    assert query("measure", ids=[paste["entityId"]])["items"][0]["valueMm"] == 30
    assert query("validate")["orphaned"] == 0

    edit("cad_batch", commands=[
        step("layer.set", name="Protected", visible=False, locked=True),
        step("layer.set", name="Spare", visible=False, locked=False),
        step("style.define", name="Spare", style=dict(height=6)),
        step("style.define", name="Used", style=dict(height=4)),
        step("draw.text", position=[0, 0], height=4, preset="Used", text="A"),
        step("block.define", name="Spare", base=[0, 0], members=[dict(type="point", position=[0, 0])]),
        step("block.define", name="Pin", base=[0, 0], members=[dict(type="circle", center=[0, 0], radius=2)]),
        step("block.define", name="Socket", base=[0, 0], members=[
            dict(type="block", name="Pin", position=[4, 0], angle=0, scale=1)]),
        step("draw.block", name="Socket", position=[0, 0], scale=1, angle=0)])
    purge = step("document.purge", category="all")
    expected = dict(layers=["Spare"], styles=["Spare"], blocks=["Spare"])
    before = query("drafting"), query("layers"), query("blocks")
    preview = edit("cad_execute", mode="preview", **purge)
    assert preview["purged"] == expected, preview
    assert before == (query("drafting"), query("layers"), query("blocks"))
    cleaned = edit("cad_execute", **purge)
    assert cleaned["purged"] == expected
    assert edit("cad_execute", mode="preview", **purge)["purged"] == dict(layers=[], styles=[], blocks=[])
    undo(cleaned)
    assert before == (query("drafting"), query("layers"), query("blocks"))
    return transformed, measurement()


def replay(call, uri, recipe):
    """Exercise only compiled, version-matched recipes on an isolated test drawing."""
    assert recipe["desktop"] and recipe["verify"] and recipe["recovery"]
    assert call("cad_guide", uri=uri)["data"] == recipe
    session = call("cad_session")
    common = dict(api=session["data"]["api"], doc=session["doc"])
    revision = session["rev"]
    observations = []
    for index, entry in enumerate(recipe["calls"]):
        method = entry["tool"]
        args = dict(entry["args"], **common)
        if method != "cad_query":
            args.update(baseRev=revision, requestId=f"step{index}", mode="commit")
            preview = call(method, **dict(args, mode="preview"))
            assert preview["rev"] == revision and preview["ok"] == ("error" not in entry), (uri, preview)
        reply = call(method, **args)
        if "error" in entry:
            assert not reply["ok"] and reply["rev"] == revision
            assert reply["error"]["code"] == entry["error"]
            assert call("cad_guide", uri=reply["error"]["guide"])["data"]["remedy"]
            continue
        assert reply["ok"], (uri, reply)
        if method == "cad_query":
            observations.append(reply["data"])
        elif method != "cad_files":
            revision += 1
        elif args["action"] == "export":
            assert reply["data"]["plot"]["scale"] == .5
        assert reply["rev"] == revision

    name = uri.split("/")[-1]
    if name == "profile":
        frame, bore = observations[0]["items"]
        assert frame["areaMm2"] == 5000 and frame["lengthMm"] == 300
        assert math.isclose(bore["areaMm2"], 25*math.pi)
    elif name == "plate":
        assert observations[0]["orphaned"] == 0
        frame, *labels = observations[1]["items"]
        assert math.isclose(frame["areaMm2"], 6000 - 36*math.pi)
        assert [label["valueMm"] for label in labels] == [100, 60, 6]
    elif name in ("resize", "conflict"):
        if name == "resize":
            assert observations[0]["items"][0]["degreesOfFreedom"] == 0
        assert observations[1]["items"][0]["areaMm2"] == 6000
    elif name == "locked":
        assert observations[0]["layers"]["Reference"]["locked"]
        assert observations[1]["items"][0]["lengthMm"] == 50
    elif name == "contour":
        assert [r["components"][0]["status"] for r in observations] == ["open", "closed"]
    elif name == "undo":
        assert observations[0]["undo"] == "u1" and observations[1]["total"] == 0
    elif name == "dxf":
        assert observations[1]["dxf"]["ok"] and observations[2]["items"][0]["start"] == [10, 0]
    elif name == "attributes":
        assert observations[1]["items"][0]["attributes"] == [dict(tag="Revision", value="B")]
    else:
        assert name == "plot", name
