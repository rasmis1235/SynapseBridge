"""Module entrypoint for python -m synapse_ue_mcp."""

from __future__ import annotations

import sys

from synapse_ue_mcp.cli import main

if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
