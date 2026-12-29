"""Use the same verified artifact keys as RunOnly, building misses on this runner."""
import argparse
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "_Script"))
import NativeArtifacts as native


def prepare(component):
    destination = Path(os.environ["RUNNER_TEMP"]) / component
    key = native.fingerprint(component)
    name = native.artifact_name(component, key)
    previous = native.remote_artifact(name)
    if previous:
        run = str(previous["workflow_run"]["id"])
        print(f"Reusing {name} from run {run}", flush=True)
        native.run("gh", "run", "download", run, "--repo", native.CONFIG["repository"],
                   "--name", name, "--dir", str(destination))
    else:
        print(f"Building {name}", flush=True)
        native.build(component, destination, key, "macos")
    native.verify(destination, component, key)
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        print("name=" + name, file=output)
        print("built=" + str(not previous).lower(), file=output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("component", choices=("neopic-ios", "encryption-ios"))
    prepare(parser.parse_args().component)
