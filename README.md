# CommonsCAD

CommonsCAD is an early 2D engineering CAD application for desktop drafting and local automation. Work offline in millimetres using Qt Widgets, a command-line client or an MCP server. No account or model is required.

![Plate outline and four circles in the Linux Qt development build](docs/desktop.png)

Draft profiles and curves in local coordinates, reuse nested blocks, link dimensions to geometry and hatch a section. Drive lengths with unit-aware expressions and plot named sheets to PDF. Use the desktop command palette or submit the same typed commands through the local API. Query exact coordinates and region measurements, commit a revision-checked batch and inspect its changes. The [roadmap](ROADMAP.md) lists incomplete tools and release gates. This development build is unsuitable for production engineering.

## Build and try it

Use a C++20 compiler, Qt 6.8.2, CMake 3.25+, Ninja and Python 3.10+. See [build instructions](docs/build.md) for dependencies and platform targets.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
build/dev/cadapp-cli guide --compact
build/dev/cadapp-cli run tests/fixtures/dimensioned-plate.json --json --save-new plate.cad2d --workspace memory --allow inspect,edit
build/dev/cadapp-cli info plate.cad2d
build/dev/cadapp-cli convert plate.cad2d plate.pdf --scale 0.5
```

Start `build/dev/cadapp` and open the plate or [the example bracket](examples/Bracket.cad2d). In the bracket, change the named parameter Bore to `10 mm` to resize both holes. Use Ctrl+P to review either sheet. The [two-page PDF](examples/Bracket.pdf) shows the original 8 mm bores. Press Ctrl+0 to fit, Ctrl+K for commands and Ctrl+Shift+E to search entities. Choose **Automation & integration** for the current tool, operating guide and permission controls.

[Drafting tools](docs/tools.md) · [Integration quick start](docs/automation/quickstart.md) · [Command access](docs/automation/commands.md) · [API schemas](docs/automation/api.schema.json) · [Offline resources](docs/automation/resources.json) · [Requirements](docs/requirements.md)

## Project status

Development version 0.0.1. Linux is used for local checks. Windows 11 x64 and macOS 14+ arm64 and x64 are targets pending validation. The [Releases page](https://github.com/ianuragit/CommonsCAD/releases) is reserved for reviewed builds.

GPL-3.0-or-later is proposed. The project license awaits maintainer approval. [Dependency notices](THIRD_PARTY_NOTICES.md) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md)
