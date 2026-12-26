# Dependencies

* Qt 6.8.2, dynamically linked, unmodified. Core, Gui, Widgets, Svg, PrintSupport and Network under LGPL-3.0. [Qt source and third-party notices](https://download.qt.io/archive/qt/6.8/6.8.2/). Users may replace the libraries and debug those modifications.
* Catch2 3.7.1, Boost Software License 1.0, unmodified, tests only. [Source](https://github.com/catchorg/Catch2/releases/tag/v3.7.1).
* Build infrastructure uses CMake (BSD-3-Clause), Ninja (Apache-2.0), Python (PSF) and NSIS (zlib and component licenses).

Development builds only. Before distribution, audit deployed plugins, runtimes, corresponding sources and notices for each kit. Project license approval is pending.

Optional verification uses [js-tiktoken 1.0.21](https://www.npmjs.com/package/js-tiktoken/v/1.0.21) and [base64-js 1.5.1](https://www.npmjs.com/package/base64-js/v/1.5.1) under MIT, [ezdxf 1.4.5](https://pypi.org/project/ezdxf/1.4.5/) under MIT and [PyMuPDF 1.26.6](https://pypi.org/project/PyMuPDF/1.26.6/) under AGPL-3.0 or commercial terms. These unmodified test dependencies run outside the product and are excluded from application packages.

The optional stdio client test uses the unmodified [Python MCP SDK 1.29.0](https://pypi.org/project/mcp/1.29.0/) under MIT. It is excluded from packages.

The CLI and local MCP executables embed the unmodified [DejaVu Sans](https://dejavu-fonts.github.io/) regular typeface for headless plots. Copyright © 2003 Bitstream, Inc. All Rights Reserved. Bitstream Vera is a trademark of Bitstream, Inc. DejaVu changes are in the public domain. The font license and attribution are included in `packaging/licenses/DejaVuSans.txt` in source and `licenses/DejaVuSans.txt` in application resources.

The optional rational curve comparison uses [SciPy](https://scipy.org/) and [NumPy](https://numpy.org/) under their BSD licenses. Neither library is included in application packages.
