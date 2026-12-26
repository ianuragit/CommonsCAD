# Contributing

Review the [model contract](docs/architecture.md) and [acceptance ledger](docs/requirements.md). Work on a branch and identify the applicable requirements in the change description. Format C++ with clang-format 19.1.7. Run all [build checks](docs/build.md) before review.

Each drawing operation needs a schema, typed validation, UI guidance, stable accessible controls, machine-readable recovery, undo/redo, persistence and tests through the shared service. After a registry change run `python3 tests/protocol/check.py build/dev --generate`, inspect the resource diff, then run CTest without generation. Document platform gaps. Preserve attribution and review redistribution terms before adding dependencies. Project licensing is pending.
