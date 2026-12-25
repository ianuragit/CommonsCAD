# Context regression

Stage the release binaries and run from the source root with Python 3.10+ and Node.js 24. For macOS, substitute the bundle’s Contents/MacOS directory.

```sh
npm ci --prefix tests/benchmarks --ignore-scripts
python3 tests/benchmarks/context.py stage/release --tokens
```

The CLI flag enables local cl100k_base token counting with js-tiktoken 1.0.21. Count each request and response separately including JSON-RPC, duplicated structured and fallback text, and newline framing. CTest also checks a four-byte proxy without Node. The reference counts can vary slightly with random document handles. They measure the protocol and do not estimate billing.

Cold discovery counts initialization, initialized notification, tools/list and cad_guide. The plate starts with cached schemas and a connected client. It reads session and summary, draws a 100 × 60 mm plate with four holes, hatch, three linked dimensions and a label in one batch, checks net area, total boundary, coordinates, dimensions and orphan count, saves and exports PDF. The large edit starts after session and summary. It queries a spatial window, moves e50001, checks the revision delta and reads back the new endpoint. The baseline sends the compact native fixture before and after the same edit plus the move exchange. It is a synthetic byte comparison. Separate tests cap result data at 8 KiB and check one simple creation reply.

## Linux release measurement

The Linux x64 release harness took 2.39 seconds including local validation and token counting. The checks passed with zero images and zero retries.

| Exchange | Bytes | Reference tokens | Token budget |
|---|---:|---:|---:|
| Cold discovery | 10,273 | 2,517 | 6,000 |
| Compact guide reply | 1,543 | 375 | 1,200 |
| 100,000-entity summary reply | 743 | 253 | 1,000 |
| Simple edit reply | 304 | 98 | 250 |
| Warm large edit, four calls | 2,465 | 928 | 1,500 |
| Warm plate, 9 calls | 7,273 | 2,358 | 6,000 |

The harness prints fixture hashes, per-exchange bytes, timing and token totals. The 100,000-line fixture SHA-256 is `47adf23b205992b0d72be8f8c42010cc6bdd8926d99861d1a479f9520b694445`. The plate fixture SHA-256 is `7e5eef5bfbf3a092ca51a9036d6fa99c1d3bd6198be60ed5d47ee91d7b544e80` on this checkout. The full-state baseline used 13,134,283 bytes versus 2,465 for the scoped update.

See [client testing](../testing.md) for the Linux SDK check. The independent pagination probe follows the measured edit. It checks every projected ID and coordinate in a 256-line spatial window using a 1,024-byte page budget. Native platform reports are archived with CI logs.
