"""Optional local stdio interoperability smoke test using the Python MCP SDK."""
import asyncio
import json
import os
from pathlib import Path
import sys
import tempfile

from jsonschema import Draft202012Validator
from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


async def check(root, folder):
    env = {k: os.environ[k] for k in ("LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "XDG_CACHE_HOME", "LANG", "LC_ALL") if k in os.environ}
    output = folder / "plate.cad2d"
    params = StdioServerParameters(command=str(root / ("cadapp-mcp.exe" if os.name=="nt" else "cadapp-mcp")), env=env,
                                   args=["--stdio", "--headless", "--save-new", str(output),
                                         "--workspace", "memory", "--allow", "inspect,edit"])
    async with stdio_client(params) as streams, ClientSession(*streams) as client:
        info = await client.initialize()
        tools = await client.list_tools()
        assert {"cad_guide", "cad_session", "cad_batch", "cad_query", "cad_files"} <= {
            t.name for t in tools.tools}
        resources = await client.list_resources()
        guide = next(r for r in resources.resources if str(r.uri) == "cadapp://guide/start")
        text = (await client.read_resource(guide.uri)).contents[0].text
        assert "cad_session" in text

        async def call(name, **args):
            reply = await client.call_tool(name, args)
            assert not reply.isError, reply
            assert json.loads(reply.content[0].text) == reply.structuredContent
            return reply.structuredContent

        catalogue = next(r for r in resources.resources if str(r.uri) == "cadapp://schema/api")
        schemas = json.loads((await client.read_resource(catalogue.uri)).contents[0].text)
        for command in schemas["commands"].values():
            rule = command["inputSchema"]
            Draft202012Validator.check_schema(rule)
            Draft202012Validator(rule).validate(command["example"]["args"])
        for tool in tools.tools:
            Draft202012Validator.check_schema(tool.inputSchema)
            assert tool.inputSchema == schemas["tools"][tool.name]["inputSchema"]
        state = await call("cad_session")
        plate = Path(__file__).resolve().parents[1] / "fixtures" / "dimensioned-plate.json"
        batch = json.loads(plate.read_bytes())
        batch.update(doc=state["doc"], baseRev=state["rev"])
        result = await call("cad_batch", **batch)
        assert result["rev"] == state["rev"] + 1
        report = await call("cad_query", api=1, doc=state["doc"], query="measure", ids=["e7","e8"])
        assert [item["valueMm"] for item in report["data"]["items"]] == [100,60]
        await call("cad_files", api=1, doc=state["doc"], action="save", mode="commit",
                   baseRev=result["rev"], requestId="save")
        document = json.loads(output.read_bytes())
        assert len(document["geometry"]) == 10
        native = Path(__file__).resolve().parents[2] / "docs/file-format.schema.json"
        rule = json.loads(native.read_bytes())
        Draft202012Validator.check_schema(rule)
        Draft202012Validator(rule).validate(document)
        print(info.protocolVersion, len(tools.tools), "tools, discovery, plate, measurement and save passed")


with tempfile.TemporaryDirectory() as temp:
    asyncio.run(check(Path(sys.argv[1]).resolve(), Path(temp)))
