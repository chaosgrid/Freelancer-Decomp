"""CLI entry point for python -m tools.harnesses.fl_probe."""

import sys
from .runner import main

if __name__ == "__main__":
    sys.exit(main())
