"""Link the exported NeoPic archives and embed one common OFEEncryption runtime."""
import argparse
from pathlib import Path
from configure_encrypted import configure

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("project", type=Path)
    p.add_argument("--common", type=Path)
    p.add_argument("--target")
    p.add_argument("--dry-run", action="store_true")
    opts = p.parse_args()
    print("Updated project files:", configure(opts.project, opts.common, opts.target,
                                              dry_run=opts.dry_run, plugin="NeoPic"))
