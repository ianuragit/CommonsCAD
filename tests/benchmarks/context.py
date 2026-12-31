"""Measure all stdio bytes including JSON-RPC and duplicate MCP text fallback."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def encode(value):
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False).encode()


def run(executable, path):
    started = time.monotonic()
    wire = []
    frames = []
    with subprocess.Popen([executable, "--stdio", "--headless", "--open", path,
                           "--workspace", "memory", "--allow", "inspect,edit"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        def rpc(method, params, notify=False):
            request = dict(jsonrpc="2.0", method=method, params=params)
            if not notify:
                request["id"] = len(wire)
            line = encode(request) + b"\n"
            process.stdin.write(line)
            process.stdin.flush()
            if notify:
                frames.append((line,b""))
                wire.append((len(line), 0))
                return
            response = process.stdout.readline()
            frames.append((line,response))
            wire.append((len(line), len(response)))
            return json.loads(response)["result"]

        def call(name, **args):
            result = rpc("tools/call", dict(name=name, arguments=args))
            assert not result["isError"], result
            return result["structuredContent"]

        rpc("initialize", dict(protocolVersion="2025-06-18", capabilities={},
                               clientInfo=dict(name="bench", version="1")))
        rpc("notifications/initialized", {}, True)
        rpc("tools/list", {})
        guide = call("cad_guide")
        assert len(encode(guide["data"])) <= 1200 * 4
        cold = sum(map(sum, wire))
        discovery = len(wire)
        assert cold <= 6000 * 4
        handle = call("cad_session")["doc"]
        target = dict(doc=handle, api=1)
        summary = call("cad_query", **target, query="summary")
        assert summary["data"]["counts"] == {"line": 100000}
        assert summary["data"]["byLayer"] == {"0":100000}
        assert summary["data"]["permissions"] == ["inspect","edit"]
        assert summary["data"]["orphaned"] == summary["data"]["constrained"] == 0
        assert wire[-1][1] <= 1000 * 4
        begin = len(wire)
        selected = call("cad_query", **target, query="entities", fields=["id", "end"],
                        bounds=[[50000.1, 0], [50000.4, 1]])
        assert selected["data"]["items"] == [{"id":"e50001", "end":[50000.5,1]}]
        moved = call("cad_execute", **target, command="modify.move",
                     args={"entity":"e50001","delta":[0,5]}, requestId="move",
                     baseRev=selected["rev"], mode="commit")
        assert moved["rev"] == 1
        delta = call("cad_query", **target, query="changes", since=0)
        assert delta["data"]["changes"] == [{"modified":["e50001"],"rev":1}]
        verified = call("cad_query", **target, query="entities", ids=["e50001"], fields=["end"])
        assert verified["data"]["items"] == [{"end":[50000.5,6]}]
        warm = sum(map(sum, wire[begin:]))
        assert warm <= 1500 * 4
        # Full native state supplied before and after the same edit, plus identical edit RPC.
        state = json.loads(path.read_bytes())
        before = len(encode(state))
        state["geometry"][50000].update(start=[50000,5], end=[50000.5,6])
        baseline = before + len(encode(state)) + sum(wire[begin+1])
        assert warm <= baseline * .2
        page = call("cad_query", **target, query="entities", limit=1000)
        assert len(encode(page["data"])) <= 8192 and page["data"]["cursor"]
        # A separate correctness probe after the four measured exchanges.
        filters = dict(query="entities", bounds=[[44500, 0], [44755, 1]], type="line",
                       fields=["id","start"], limit=51, bytes=1024, baseRev=1)
        ids = []
        for _ in range(50):
            result = call("cad_query", **target, **filters)
            page = result["data"]
            assert result["rev"] == 1 and len(encode(page)) <= 1024 and page["total"] == 256
            assert page["items"]
            for item in page["items"]:
                index = 44500 + len(ids)
                assert item == dict(id=f"e{index+1}", start=[index,0])
                ids.append(item["id"])
            if "cursor" not in page:
                break
            filters["cursor"] = page["cursor"]
        assert len(ids) == 256 and "cursor" not in page
        process.stdin.close()
        assert process.wait(timeout=5) == 0
    with subprocess.Popen([executable, "--stdio", "--headless", "--workspace", "memory",
                           "--allow", "inspect,edit"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as process:
        rpc("initialize", dict(protocolVersion="2025-06-18", capabilities={},
                               clientInfo=dict(name="bench", version="1")))
        rpc("notifications/initialized", {}, True)
        initial = call("cad_session")
        result = call("cad_execute", doc=initial["doc"], api=1, command="draw.line",
                      args={"start":[0,0],"end":[3,4]}, requestId="a", baseRev=0, mode="commit")
        assert result["rev"] == 1
        assert wire[-1][1] <= 250 * 4
        process.stdin.close()
        assert process.wait(timeout=5) == 0
    edit_reply = len(frames[-1][1])
    plate = Path(__file__).resolve().parents[1] / "fixtures" / "dimensioned-plate.json"
    drawing = path.parent / "plate.cad2d"
    pdf = path.parent / "plate.pdf"
    with subprocess.Popen([executable, "--stdio", "--headless", "--save-new", drawing,
                           "--export-new", pdf, "--workspace", "memory", "--allow", "inspect,edit"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        rpc("initialize", dict(protocolVersion="2025-06-18", capabilities={},
                               clientInfo=dict(name="bench", version="1")))
        rpc("notifications/initialized", {}, True)
        plate_begin = len(wire)
        target = dict(api=1, doc=call("cad_session")["doc"])
        assert call("cad_query", **target, query="summary")["data"]["counts"] == {}
        batch = json.loads(plate.read_bytes())
        batch.update(target)
        assert call("cad_batch", **batch)["rev"] == 1
        assert call("cad_query", **target, query="validate")["data"]["orphaned"] == 0
        ids = ["e1","e2","e3","e4","e5"]
        region = call("cad_query", **target, query="region", ids=ids)["data"]
        assert region["holes"] == ids[1:] and abs(region["areaMm2"] - 5886.90266447) < 1e-7
        assert abs(region["boundaryMm"] - 395.398223686) < 1e-7
        items = call("cad_query", **target, query="entities", ids=ids)["data"]["items"]
        for item, step in zip(items, batch["commands"]):
            assert all(item[k] == v for k, v in step["args"].items())
        measures = call("cad_query", **target, query="measure", ids=["e7","e8","e9"])["data"]
        assert [item["valueMm"] for item in measures["items"]] == [100,60,6]
        for action in ["save","export"]:
            call("cad_files", **target, mode="commit", action=action, baseRev=1, requestId=action)
        assert drawing.is_file() and pdf.read_bytes().startswith(b"%PDF-")
        process.stdin.close()
        assert process.wait(timeout=5) == 0
    plate_calls = len(wire) - plate_begin
    plate_bytes = sum(map(sum, wire[plate_begin:]))
    assert plate_calls <= 12 and plate_bytes <= 6000 * 4
    tokens = None
    if "--tokens" in sys.argv:
        # The optional reference encoder runs locally. Count each request and reply separately.
        groups = dict(cold=frames[:discovery], warm=frames[begin:begin+4],
                      summary=[(b"",frames[begin-1][1])], guide=[(b"",frames[discovery-1][1])],
                      edit=[(b"",frames[plate_begin-3][1])], plate=frames[plate_begin:])
        messages = {k:[s.decode() for pair in pairs for s in pair] for k,pairs in groups.items()}
        tokens = json.loads(subprocess.check_output(["node", "-e", """
          const tokenizer = require("js-tiktoken").getEncoding("cl100k_base");
          const groups = JSON.parse(require("fs").readFileSync(0,"utf8"));
          for(const key of Object.keys(groups))
            groups[key] = groups[key].reduce((n,s)=>n+tokenizer.encode(s).length,0);
          console.log(JSON.stringify(groups));
        """], cwd=Path(__file__).resolve().parent, input=encode(messages)))
        for key,limit in dict(cold=6000, warm=1500, summary=1000, guide=1200, edit=250, plate=6000).items():
            assert tokens[key] <= limit, tokens
    print(json.dumps(dict(plate_sha256=hashlib.sha256(plate.read_bytes()).hexdigest(),
                          plate_calls=plate_calls, plate_bytes=plate_bytes, tokens=tokens,
                          fixture=hashlib.sha256(path.read_bytes()).hexdigest(),
                          seconds=time.monotonic()-started, cold_bytes=cold, warm_bytes=warm, baseline_bytes=baseline,
                          summary_reply=wire[begin-1][1], edit_reply=edit_reply,
                          wire_bytes=wire, images=0, retries=0)))


with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "large.cad2d"
    path.write_bytes(encode(dict(format="CommonsCAD", schemaVersion=1, applicationVersion="0.0.1",
                                 documentId="c68fb9ba-af41-47f6-98ed-59aaeda91437", units="mm",
                                 geometry=[dict(id=f"e{i+1}", type="line", start=[i,0],
                                                end=[i+0.5,1]) for i in range(100000)])))
    run(Path(sys.argv[1]).resolve() / "cadapp-mcp", path)
