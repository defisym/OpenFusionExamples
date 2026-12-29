"""Resolve a configured native artifact from local cache or GitHub Actions."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid
import urllib.request

import SourceDependencies as sources

SCRIPT = Path(__file__).resolve()
ROOT = SCRIPT.parents[2]
CONFIG = sources.CONFIG
MANIFEST = "artifact-manifest.json"


def use_system_proxy() -> None:
    """Expose the Windows proxy to programs such as gh that read environment variables."""
    if os.name != "nt":
        return
    proxies = urllib.request.getproxies_registry()
    for scheme in ("http", "https"):
        if proxies.get(scheme):
            os.environ.setdefault(scheme.upper() + "_PROXY", proxies[scheme])


def run(*args: str) -> str:
    if args[0] == "gh":
        use_system_proxy()
    return subprocess.check_output(args, cwd=ROOT, encoding="utf-8").strip()


def workflow_for(component: str) -> str:
    return CONFIG["components"][component].get("workflow", CONFIG["workflow"])


def component_label(component: str) -> str:
    recipe = CONFIG["components"][component]
    label = recipe["label"]
    if "{version}" in label:
        version_file = ROOT / recipe["version_file"]
        match = re.search(r'set\(OFE_FFMPEG_VERSION\s+"([\d.]+)"\)', version_file.read_text(encoding="utf-8"))
        if not match:
            raise ValueError(f"Missing pinned FFmpeg version: {version_file}")
        label = label.format(version=match[1])
    return label


def artifact_name(component: str, key: str) -> str:
    label = re.sub(r"[^a-z0-9.]+", "-", component_label(component).lower()).strip("-")
    return f"{label}-{key[:16]}"


def native_producer_source(source: bytes) -> bytes:
    """Fingerprint just the code that builds and describes the CI payload."""
    import ast

    text = source.decode("utf-8").replace("\r\n", "\n")
    lines = text.splitlines()
    sections = []
    for node in ast.parse(text).body:
        if ((isinstance(node, ast.FunctionDef) and node.name in {"build", "file_hashes"})
                or (isinstance(node, ast.Assign) and any(
                    isinstance(target, ast.Name) and target.id == "MANIFEST" for target in node.targets))):
            sections.append("\n".join(lines[node.lineno - 1:node.end_lineno]))
    return "\n".join(sections).encode("utf-8")


def fingerprint(component: str, legacy_resolver: bytes | None = None) -> str:
    recipe = CONFIG["components"][component]
    modules = sources.modules([component], CONFIG)
    inputs = [*recipe["inputs"], *modules]
    records = run("git", "ls-files", "--stage", "-z", "--", *inputs).split("\0")
    files = {}
    for record in filter(None, records):
        index, name = record.split("\t", 1)
        mode, revision, stage = index.split()
        if stage != "0":
            raise ValueError(f"Unmerged source input: {name}")
        if mode != "160000" or name in modules:
            files[name] = revision.encode() if mode == "160000" else None
    for path in modules:
        if files.get(path) is None:
            raise ValueError(f"Missing source gitlink for {component}: {path}")
    if modules:
        files["Extensions/_Script/SourceDependencies.py"] = None
    files[".github/workflows/" + CONFIG["workflow"]] = None
    files[".github/workflows/" + workflow_for(component)] = None
    resolver = SCRIPT.relative_to(ROOT).as_posix()
    if legacy_resolver is not None:
        # Exact identity used by older producers and their existing artifacts.
        files[resolver] = None
        identity = recipe
    else:
        identity = {name: recipe[name] for name in ("command", "required", "host")}
        identity["inputs"] = inputs
    digest = hashlib.sha256(json.dumps(identity, sort_keys=True).encode())
    if legacy_resolver is None:
        digest.update(b"\0native-producer-v2\0")
        digest.update(hashlib.sha256(native_producer_source(SCRIPT.read_bytes())).digest())
    for name, gitlink in sorted(files.items()):
        digest.update(name.encode() + b"\0")
        if name == resolver and legacy_resolver is not None:
            contents = legacy_resolver
        else:
            contents = gitlink if gitlink is not None else (ROOT / name).read_bytes()
        if b"\0" not in contents:
            contents = contents.replace(b"\r\n", b"\n")
        digest.update(hashlib.sha256(contents).digest())
    return digest.hexdigest()


def file_hashes(folder: Path) -> dict[str, str]:
    files = {}
    for path in sorted(folder.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Unexpected symlink in artifact: {path}")
        if path.is_file() and path != folder / MANIFEST:
            with path.open("rb") as stream:
                digest = hashlib.sha256()
                for block in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(block)
                files[path.relative_to(folder).as_posix()] = digest.hexdigest()
    return files


def verify(folder: Path, component: str, key: str) -> None:
    metadata = json.loads((folder / MANIFEST).read_text(encoding="utf-8"))
    files = file_hashes(folder)
    if metadata != {"component": component, "fingerprint": key, "files": files}:
        raise ValueError(f"Artifact identity or SHA-256 mismatch: {folder}")
    if not set(CONFIG["components"][component]["required"]) <= files.keys():
        raise ValueError(f"Missing configured payload: {folder}")


def build(component: str, output: Path, expected: str, host: str) -> None:
    if host != CONFIG["components"][component]["host"]:
        raise ValueError(f"{component} requires a {CONFIG['components'][component]['host']} runner")
    key = fingerprint(component)
    if key != expected:
        raise ValueError("CI checkout does not match the requested source fingerprint")
    sources.prepare(component, config=CONFIG)
    output.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(prefix="ofe-native-build-") as temporary:
        values = dict(python=sys.executable, work=temporary, output=str(output.resolve()))
        command = [part.format_map(values) for part in CONFIG["components"][component]["command"]]
        subprocess.run(command, cwd=ROOT, check=True)
    metadata = {"component": component, "fingerprint": key, "files": file_hashes(output)}
    (output / MANIFEST).write_text(json.dumps(metadata, indent=2), encoding="utf-8")
    verify(output, component, key)


def remote_artifact(name: str) -> dict | None:
    for attempt in range(4):
        try:
            data = json.loads(run("gh", "api", "--method", "GET",
                                  f"repos/{CONFIG['repository']}/actions/artifacts", "-f", f"name={name}"))
            return next((item for item in data["artifacts"] if item["name"] == name and not item["expired"]), None)
        except subprocess.CalledProcessError as error:
            if attempt == 3:
                raise RuntimeError(f"GitHub artifact lookup failed for {name}; no build was dispatched") from error
            print(f"GitHub artifact lookup failed for {name}; retrying", file=sys.stderr, flush=True)
            time.sleep(2 ** attempt)


def published_revision(component: str, ref: str) -> tuple[str, str] | None:
    """Use a tracked Git commit only when its native build inputs match this checkout."""
    try:
        revision = run("git", "rev-parse", "--verify", "--quiet", ref + "^{commit}")
    except subprocess.CalledProcessError:
        return None
    recipe = CONFIG["components"][component]
    resolver = SCRIPT.relative_to(ROOT).as_posix()
    config = SCRIPT.with_suffix(".json").relative_to(ROOT).as_posix()
    modules = sources.modules([component], CONFIG)
    paths = list(dict.fromkeys([*recipe["inputs"], *modules, ".github/workflows/" + CONFIG["workflow"],
                                ".github/workflows/" + workflow_for(component)]))
    if modules:
        paths.append("Extensions/_Script/SourceDependencies.py")
    # On some components the broad source paths also cover the resolver.
    if run("git", "diff", "--name-only", revision, "--", *paths, f":(exclude){resolver}", f":(exclude){config}"):
        return None
    if run("git", "ls-files", "--others", "--exclude-standard", "--", *paths):
        return None

    try:
        published = json.loads(run("git", "show", f"{revision}:{config}"))
        remote_source = subprocess.check_output(
            ["git", "show", f"{revision}:{resolver}"], cwd=ROOT)
    except subprocess.CalledProcessError:
        return None
    if ("sourceDependencies" not in published
            or published.get("workflow") != CONFIG["workflow"]
            or published.get("components", {}).get(component) != recipe
            or sources.modules([component], published) != modules):
        return None

    if native_producer_source(remote_source) != native_producer_source(SCRIPT.read_bytes()):
        return None
    # Match the fingerprint algorithm that actually runs at this revision.
    legacy = None if b"def native_producer_source(" in remote_source else remote_source
    return revision, fingerprint(component, legacy_resolver=legacy)


def dispatch(component: str, key: str, revision: str) -> int:
    repo, workflow = CONFIG["repository"], workflow_for(component)
    label = component_label(component)
    try:
        run("gh", "api", "--silent", f"repos/{repo}/commits/{revision}")
    except subprocess.CalledProcessError as error:
        raise RuntimeError(
            f"GitHub cannot verify native build commit {revision[:12]}. "
            "Push the commit containing the native inputs, or check GitHub access."
        ) from error
    request = uuid.uuid4().hex[:12]
    run("gh", "workflow", "run", workflow, "--repo", repo, "--ref", CONFIG["workflow_ref"],
        "-f", f"component={component}", "-f", "host=" + CONFIG["components"][component]["host"],
        "-f", f"revision={revision}", "-f", f"fingerprint={key}",
        "-f", f"request={request}", "-f", f"label={label}")
    print(f"Waiting for GitHub Actions to build {label}", file=sys.stderr, flush=True)
    deadline = time.monotonic() + 95 * 60
    run_id = None
    consecutive_errors = 0
    while time.monotonic() < deadline:
        try:
            if run_id is None:
                runs = json.loads(run("gh", "run", "list", "--repo", repo, "--workflow", workflow,
                                      "--event", "workflow_dispatch", "--json", "databaseId,displayTitle"))
                run_id = next((item["databaseId"] for item in runs if item["displayTitle"] == f"{label} · request {request}"), None)
            if run_id is not None:
                current = json.loads(run("gh", "run", "view", str(run_id), "--repo", repo,
                                         "--json", "status,conclusion,url"))
                if current["status"] == "completed":
                    if current["conclusion"] != "success":
                        raise RuntimeError(f"native build {current['conclusion']}: {current['url']}")
                    return run_id
            consecutive_errors = 0
        except subprocess.CalledProcessError as error:
            consecutive_errors += 1
            if consecutive_errors >= 6:
                raise RuntimeError(f"Cannot query native build ({run_id or request}); Actions may still be running") from error
            # This only retries the read-only status request. Never dispatch again.
            print(f"GitHub status request failed for {run_id or request}; retrying", file=sys.stderr, flush=True)
        time.sleep(10)
    raise TimeoutError(f"Timed out waiting for native build ({request})")


def resolve(component: str, cache: Path) -> Path:
    label = component_label(component)
    print(f"Checking local native artifact cache for {label}", file=sys.stderr, flush=True)
    local_key = fingerprint(component)
    destination = cache / f"native-{component}-{local_key}"
    try:
        verify(destination, component, local_key)
        print(f"Using verified local cache for {label}", file=sys.stderr, flush=True)
        return destination
    except (OSError, ValueError):
        pass

    remote_ref = "refs/remotes/origin/" + CONFIG["workflow_ref"]
    candidate = published_revision(component, remote_ref)
    if candidate is None:
        # A separately pushed branch may contain newer native inputs.
        candidate = published_revision(component, "HEAD")
    if candidate is None:
        raise RuntimeError(
            f"{component} native build inputs differ from the published checkout. "
            "Commit and push native input changes, or fetch the matching remote revision."
        )

    revision, key = candidate
    candidates = {key: revision}
    # Migrate old full-module keys without rebuilding. Only consider published
    # revisions with matching native sources, recipe, workflows and producer code.
    resolver = SCRIPT.relative_to(ROOT).as_posix()
    config = SCRIPT.with_suffix(".json").relative_to(ROOT).as_posix()
    history = run("git", "log", "-8", "--format=%H", revision, "--", resolver, config).splitlines()
    for commit in history:
        if commit != revision:
            previous = published_revision(component, commit)
            if previous is not None:
                candidates.setdefault(previous[1], previous[0])

    for compatible_key in candidates:
        destination = cache / f"native-{component}-{compatible_key}"
        try:
            verify(destination, component, compatible_key)
        except (OSError, ValueError):
            continue
        print(f"Using verified local cache for {label}", file=sys.stderr, flush=True)
        return destination

    print(f"Checking GitHub Actions for {label}", file=sys.stderr, flush=True)
    try:
        for compatible_key in candidates:
            name = artifact_name(component, compatible_key)
            artifact = remote_artifact(name)
            if artifact is not None:
                key = compatible_key
                run_id = artifact["workflow_run"]["id"]
                break
        else:
            name = artifact_name(component, key)
            run_id = dispatch(component, key, revision)
    except FileNotFoundError as error:
        raise RuntimeError("Install GitHub CLI and authenticate with gh auth login to fetch native artifacts") from error

    destination = cache / f"native-{component}-{key}"

    # Publish only after the download is complete and the payload has been verified.
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".native-download-", dir=cache) as temporary:
        stage = Path(temporary) / "artifact"
        print(f"Downloading {label} from GitHub Actions run {run_id}", file=sys.stderr, flush=True)
        run("gh", "run", "download", str(run_id), "--repo", CONFIG["repository"],
            "--name", name, "--dir", str(stage))
        print(f"Verifying downloaded native artifact for {label}", file=sys.stderr, flush=True)
        verify(stage, component, key)
        if destination.exists():
            try:
                verify(destination, component, key)
                return destination
            except (OSError, ValueError):
                destination.rename(cache / f".invalid-{name}-{uuid.uuid4().hex}")
        try:
            stage.rename(destination)
        except OSError:
            verify(destination, component, key)
    return destination


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("component", choices=CONFIG["components"])
    parser.add_argument("--build", type=Path)
    parser.add_argument("--expect")
    parser.add_argument("--fingerprint", action="store_true")
    parser.add_argument("--artifact-name", action="store_true")
    parser.add_argument("--host", choices=("macos", "linux"))
    parser.add_argument("--cache", type=Path, default=Path(os.environ.get("LOCALAPPDATA", Path.home() / ".cache")) / "OFE" / "native-artifacts")
    args = parser.parse_args()
    if args.fingerprint:
        print(fingerprint(args.component))
    elif args.artifact_name:
        print(artifact_name(args.component, fingerprint(args.component)))
    elif args.build:
        if not args.expect or not args.host:
            parser.error("--build requires --expect and --host")
        build(args.component, args.build, args.expect, args.host)
    else:
        print(resolve(args.component, args.cache))


if __name__ == "__main__":
    main()
