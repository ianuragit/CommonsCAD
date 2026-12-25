# Security

Use development builds with trusted files, directories and local clients. The MCP bridge is disabled until explicitly started. Approve only expected clients. Local socket permissions and an expiring per-connection credential do not sandbox other processes under the same login. Stop automation to disconnect. Inspection exposes geometry and may allow a client to send it to its provider.

For headless use, grant the minimum scope and choose file paths in a private directory. File grants depend on launch-time paths and do not yet defend against a hostile local process racing path replacement. Avoid shared writable directories. The JSON parser, resource bounds, authentication and cancellation behavior require further review before production use.

Report security issues privately to the repository owner. Supply a minimal reproduction with sensitive paths, documents and credentials removed.

Launching with --allow inspect,edit,delete permits entity deletion, layer removal and removal of unused blocks in the headless session. Save and export each require a separate output grant. Desktop recovery snapshots contain drawing data in local application storage. Review them on startup, particularly on shared workstations. Text and imported names are untrusted data.
