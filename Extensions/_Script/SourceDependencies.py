"""Resolve source submodules for a port, SDK or hosted native component."""
import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
CONFIG = json.loads(Path(__file__).with_name("NativeArtifacts.json").read_bytes())


def modules(targets, config=CONFIG):
    graph = config["sourceDependencies"]
    result = []
    visited = set()

    def visit(name, chain):
        if name in visited:
            return
        if name in chain or name not in graph:
            reason = "cycle" if name in chain else "unknown target"
            raise ValueError(f"Source dependency {reason}: {' -> '.join((*chain, name))}")
        for item in graph[name]:
            if item.startswith("Extensions/"):
                if item not in result:
                    result.append(item)
            else:
                visit(item, (*chain, name))
        visited.add(name)

    for target in targets:
        visit(target, ())
    return result


@contextmanager
def checkout_lock(path):
    # Parallel VS projects and linked worktrees can share the parent Git config.
    with path.open("a+b") as lock:
        lock.seek(0)
        if sys.platform == "win32":
            import msvcrt
            deadline = time.monotonic() + 1800
            while True:
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                    break
                except OSError:
                    if time.monotonic() >= deadline:
                        raise
                    time.sleep(0.25)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX)
        yield


def prepare(*targets, root=ROOT, git="git", config=CONFIG):
    paths = modules(targets, config)
    if not paths:
        return

    def read(*args):
        return subprocess.check_output([git, *args], cwd=root, text=True).strip()

    common = root / read("rev-parse", "--git-common-dir")
    with checkout_lock(common / "ofe-source.lock"):
        pins = {}
        for entry in read("ls-files", "--stage", "-z", "--", *paths).split("\0"):
            if entry:
                meta, name = entry.split("\t", 1)
                mode, sha, stage = meta.split()
                if mode == "160000" and stage == "0":
                    pins[name] = sha
        missing = set(paths) - pins.keys()
        if missing:
            raise ValueError("Missing or unmerged gitlink: " + ", ".join(sorted(missing)))
        pending = []
        for path in paths:
            if not (root / path / ".git").exists():
                pending.append(path)
                continue
            if read("-C", path, "status", "--porcelain", "--untracked-files=no"):
                raise ValueError(f"Local changes in {path}, expected {pins[path]}")
            if read("-C", path, "rev-parse", "HEAD") != pins[path]:
                pending.append(path)
        if pending:
            subprocess.run([git, "submodule", "update", "--init", "--checkout", "--depth", "1",
                            "--", *pending], cwd=root, check=True)
        for path in paths:
            if not (root / path / ".git").exists() or read("-C", path, "rev-parse", "HEAD") != pins[path]:
                raise ValueError(f"Expected {path} at {pins[path]}")
            print(f"{path} @ {pins[path]}", file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("targets", nargs="+")
    parser.add_argument("--git", default="git")
    parser.add_argument("--windows", action="store_true")
    args = parser.parse_args()
    targets = list(args.targets)
    if args.windows:
        for target in args.targets:
            if target + ".windows" in CONFIG["sourceDependencies"]:
                targets.append(target + ".windows")
    prepare(*targets, git=args.git)
