#!/usr/bin/env python3
"""Link NeoStr and embed the common framework once in a Fusion export."""
from pathlib import Path
import sys

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here if (here/'configure_runtime.py').exists() else here.parent/'Tools'))
import configure_runtime


def configure(*args, **kwargs):
    return configure_runtime.configure(*args, plugin='NeoStr', arm64_only=True, cxx17=True, **kwargs)


if __name__ == '__main__':
    configure_runtime.main('NeoStr', arm64_only=True, cxx17=True)
