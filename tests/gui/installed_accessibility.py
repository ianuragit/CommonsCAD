"""Exercise only the staged Linux programs in a disposable X display and D-Bus session."""
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import tempfile
import time


def isolated(binary):
    with tempfile.TemporaryDirectory() as home:
        env = os.environ.copy()
        for name in ("DBUS_SESSION_BUS_ADDRESS", "AT_SPI_BUS_ADDRESS", "WAYLAND_DISPLAY",
                     "SESSION_MANAGER", "DISPLAY"):
            env.pop(name, None)
        runtime = Path(home) / "run"
        runtime.mkdir(mode=0o700)
        env.update(HOME=home, XDG_RUNTIME_DIR=str(runtime), XDG_CONFIG_HOME=home+"/config",
                   XDG_CACHE_HOME=home+"/cache", XDG_DATA_HOME=home+"/data", QT_SCALE_FACTOR="1.5",
                   QT_QPA_PLATFORM="xcb", QT_ACCESSIBILITY="1", QT_LINUX_ACCESSIBILITY_ALWAYS_ON="1")
        subprocess.run(["xvfb-run", "-a", "-s", "-screen 0 2400x1440x24 -nolisten tcp",
                        "dbus-run-session", "--", sys.executable, str(Path(__file__).resolve()),
                        str(binary), "--probe"], cwd=home, env=env, check=True, timeout=60)


def wait(check):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        value = check()
        if value:
            return value
        time.sleep(.05)
    raise TimeoutError("Accessible control did not reach its expected state")


def inspect_session(client, push):
    ids = iter(range(1, 100))

    def rpc(method, params, notify=False):
        request = dict(jsonrpc="2.0", method=method, params=params)
        if not notify:
            request["id"] = next(ids)
        print(json.dumps(request), file=client.stdin, flush=True)
        if not notify:
            message = json.loads(client.stdout.readline())
            assert message["id"] == request["id"] and message["jsonrpc"] == "2.0"
            return message["result"]

    def call(name, **args):
        result = rpc("tools/call", dict(name=name, arguments=args))
        assert json.loads(result["content"][0]["text"]) == result["structuredContent"]
        return result["structuredContent"]

    push("Approve inspection")
    info = rpc("initialize", dict(protocolVersion="2025-06-18", capabilities={},
                                  clientInfo=dict(name="installation", version="1")))
    assert info["protocolVersion"] == "2025-06-18"
    rpc("notifications/initialized", {}, notify=True)
    assert "cad_guide" in [tool["name"] for tool in rpc("tools/list", {})["tools"]]
    assert "cad_session" in call("cad_guide")["data"]["instructions"]
    session = call("cad_session")
    assert session["doc"] == "d1" and session["rev"] == 0
    assert session["data"]["inspect"] and not session["data"]["edit"]
    denied = call("cad_execute", api=1, doc="d1", baseRev=0, requestId="p", mode="commit",
                  command="draw.line", args=dict(start=[0, 0], end=[1, 1]))
    assert denied["error"]["code"] == "PERMISSION_DENIED"
    push("Stop automation")
    assert call("cad_query", api=1, doc="d1", query="summary")["error"]["code"] == "PERMISSION_DENIED"
    print("Negotiation, discovery, inspection-only access and revocation passed")


def probe(binary):
    import gi
    gi.require_version("Atspi", "2.0")
    from gi.repository import Atspi

    Atspi.init()
    desktop = Atspi.get_desktop(0)

    def children(node):
        for i in range(node.get_child_count()):
            child = node.get_child_at_index(i)
            if child:
                yield child

    def find(node, name):
        if node.get_name() == name:
            return node
        for child in children(node):
            result = find(child, name)
            if result:
                return result

    def control(name):
        return wait(lambda: find(application, name))

    def read(name):
        obj = control(name)
        return Atspi.Text.get_text(obj, 0, obj.get_character_count())

    def push(name):
        obj = control(name)
        wait(lambda: obj.get_state_set().contains(Atspi.StateType.ENABLED))
        actions = [obj.get_action_name(i) for i in range(obj.get_n_actions())]
        assert obj.do_action(actions.index("Press"))
        time.sleep(.15)

    def enter(value):
        entry = control("Command or numeric input")
        entry.grab_focus()
        assert entry.set_text_contents(value)
        assert read("Command or numeric input") == value
        # Xvfb uses X11 keycode 36 for Return.
        assert Atspi.generate_keyboard_event(36, None, Atspi.KeySynthType.PRESSRELEASE)
        wait(lambda: read("Command or numeric input") == "")

    with subprocess.Popen([binary / "cadapp"]) as gui:
        try:
            application = wait(lambda: next((obj for obj in children(desktop)
                                             if obj.get_process_id() == gui.pid), None))
            assert "cad_session" in read("Operating instructions")
            push("Connect external tools")
            push("Copy connection configuration")
            config = json.loads(read("Local MCP configuration"))["mcpServers"]["commonscad"]
            bridge = binary / "cadapp-mcp"
            assert bridge.samefile(config["command"])
            option, attach, name = config["args"]
            assert (option, attach) == ("--stdio", "--attach")
            assert re.fullmatch(r"commonscad-[0-9a-f-]{36}", name)
            with subprocess.Popen([bridge, "--stdio", "--attach", name], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True) as client:
                try:
                    inspect_session(client, push)
                finally:
                    client.stdin.close()
                    if client.poll() is None:
                        try:
                            client.wait(timeout=5)
                        except subprocess.TimeoutExpired:
                            client.kill()
                            raise
            push("Rectangle")
            assert "corners" in read("Operating instructions")
            enter("0,0")
            enter("@100,50")
            entities = control("Drawing entities")
            wait(lambda: entities.get_child_count() == 1)
            assert entities.select_child(0)
            text = wait(lambda: read("Exact geometry in millimetres"))
            props = json.loads(text)
            assert props["id"] == "e1" and props["type"] == "rectangle"
            assert props["min"] == [0, 0] and props["max"] == [100, 50]
            print("AT-SPI tool activation, keyboard entry, entity selection and geometry passed")
        finally:
            gui.terminate()
            gui.wait(timeout=5)


if __name__ == "__main__":
    stage = Path(sys.argv[1]).resolve(strict=True)
    if sys.argv[2:] == ["--probe"]:
        signal.alarm(50)
        probe(stage)
    else:
        isolated(stage)
