"""Integrate game resources into a copy of a Fusion Gradle or Xcode export."""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile


# Catch ambiguous release paths even when staging on a case-sensitive host.
_ASCII_LOWER = str.maketrans('ABCDEFGHIJKLMNOPQRSTUVWXYZ', 'abcdefghijklmnopqrstuvwxyz')


def path_key(name: str) -> str:
    return name.translate(_ASCII_LOWER)


def relative(name: str) -> str:
    name = name.replace('\\', '/')
    if (any(p in ('', '.', '..') for p in name.split('/'))
            or any(c in name for c in ':\t\r\n\0')):
        raise ValueError(f'Invalid package path {name!r}')
    return name


def collect_content(source: Path, rules: dict):
    source = source.resolve(strict=True)
    files = {}
    dirs = set()
    if set(rules) != {'resources'} or not isinstance(rules['resources'], list):
        raise ValueError('Expected a resources array')

    def add(logical, path):
        logical = relative(logical)
        identifier = path_key(logical)
        if identifier in files:
            raise ValueError(f'Duplicate logical name: {logical}')
        if not path.is_file() or not path.resolve().is_relative_to(source):
            raise ValueError(f'Invalid input file: {path}')
        files[identifier] = logical, path
        dirs.update(p.as_posix() for p in Path(identifier).parents)

    for name in rules.get('resources', []):
        path = source / relative(name)
        if not path.resolve(strict=True).is_relative_to(source):
            raise ValueError(f'Outside content root: {path}')
        if path.is_dir():
            for item in path.rglob('*'):
                if item.is_file():
                    add(item.relative_to(source).as_posix(), item)
        else:
            add(name, path)
    if dirs.intersection(files):
        raise ValueError('Logical path is both file and directory')
    if not files:
        raise ValueError('Empty file package')

    return dict(files.values())


# The Gradle defaults below permit underscore directories. A leading ! in
# an Android ignore pattern suppresses warnings, not the exclusion itself.
ANDROID_IGNORES = ('!.svn', '!.git', '!.ds_store', '!*.scc', '.*', '!CVS',
                   '!thumbs.db', '!picasa.ini', '!*~')


def check_android_paths(files):
    from fnmatch import fnmatchcase
    patterns = [path_key(p.lstrip('!')) for p in ANDROID_IGNORES]
    blocked = sorted(name for name in files if any(
        fnmatchcase(part, pattern) for part in path_key(name).split('/') for pattern in patterns))
    if blocked:
        raise ValueError('Android asset filters may exclude:\n' + '\n'.join(blocked))


def verify_apk(source: Path, rules: dict, apk: Path):
    expected = {'assets/ofe/content/' + name for name in collect_content(source, rules)}
    actual = Counter()
    with zipfile.ZipFile(apk) as archive:
        for info in archive.infolist():
            name = info.filename
            if info.is_dir() or not name.startswith('assets/ofe/'):
                continue
            # AGP can write UTF-8 names without ZIP's UTF-8 flag. Python
            # decodes those bytes as CP437, which is reversible.
            if not info.flag_bits & 0x800 and not name.isascii():
                name = name.encode('cp437').decode('utf-8')
            actual[name] += 1
    problems = []
    for label, paths in [('Missing', expected - actual.keys()),
                         ('Unexpected', actual.keys() - expected),
                         ('Duplicate', [name for name, count in actual.items() if count > 1])]:
        problems.extend(f'{label}: {name}' for name in sorted(paths))
    if problems:
        raise ValueError('APK resource mismatch:\n' + '\n'.join(problems))
    return len(expected)


def stage_content(source: Path, rules: dict, out: Path, platform: str):
    files = collect_content(source, rules)
    if platform == 'android':
        check_android_paths(files)
    for logical, path in files.items():
        target = out / 'ofe/content' / logical
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    return len(files)


def android_project(root: Path):
    scripts = [p for p in (root / 'app/build.gradle', root / 'app/build.gradle.kts') if p.is_file()]
    if len(scripts) != 1 or scripts[0].is_symlink():
        raise ValueError('Expected one exported app/build.gradle[.kts]')
    # AGP filters out underscore-prefixed directories by default. Retain other
    # exclusions, including any custom rules supplied by the game.
    collection = 'listOf' if scripts[0].suffix == '.kts' else 'java.util.Arrays.asList'
    with scripts[0].open('a', encoding='utf-8') as stream:
        stream.write("""
// OFE game data uses directories starting with underscores.
android {
    androidResources {
        if (ignoreAssetsPatterns.isEmpty()) {
            ignoreAssetsPatterns.addAll(LIST(PATTERNS))
        }
        ignoreAssetsPatterns.remove("<dir>_*")
    }
}
""".replace('LIST', collection).replace('PATTERNS', ', '.join(map(json.dumps, ANDROID_IGNORES))))


def ios_project(root: Path, target):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'iOS/Tools'))
    from xcode_project import Project, render

    projects = list(root.glob('*.xcodeproj/project.pbxproj'))
    if len(projects) != 1 or projects[0].is_symlink() or projects[0].parent.is_symlink():
        raise ValueError('Expected one exported Xcode project')
    path = projects[0]
    text = path.read_text(encoding='utf-8-sig')
    project = Project(text)
    objects = {key: project.plain(key) for key in project.objects}
    apps = [obj for obj in objects.values() if obj.get('isa') == 'PBXNativeTarget'
            and obj.get('productType') == 'com.apple.product-type.application'
            and (not target or obj.get('name') == target)]
    if len(apps) != 1:
        raise ValueError('Specify one application using --target')
    phases = [key for key in apps[0]['buildPhases'] if objects[key]['isa'] == 'PBXResourcesBuildPhase']
    if len(phases) != 1:
        raise ValueError('Expected one Copy Bundle Resources phase')
    group = objects[project.root.value['rootObject'].value]['mainGroup']

    # A single folder reference preserves paths and duplicate basenames.
    # mainGroup -> ofe (folder) <- build file <- Copy Bundle Resources
    ref, build = '0FE000000000000000000001', '0FE000000000000000000002'
    if ref in objects or build in objects or any(o.get('path') == 'ofe' for o in objects.values()):
        raise ValueError('Use a fresh export without an existing ofe reference')
    additions = {
        ref: dict(isa='PBXFileReference', lastKnownFileType='folder', path='ofe', sourceTree='SOURCE_ROOT'),
        build: dict(isa='PBXBuildFile', fileRef=ref),
    }
    edits = [(project.root.value['objects'].start + 1,
              ''.join(f'\n\t\t{key} = {render(value, 2)};' for key, value in additions.items()))]
    for key, field, item in ((group, 'children', ref), (phases[0], 'files', build)):
        node = project.objects[key].value[field]
        edits.append((node.start + 1, f'\n\t\t\t\t{item},'))
    for pos, value in sorted(edits, reverse=True):
        text = text[:pos] + value + text[pos:]
    Project(text)
    path.write_text(text, encoding='utf-8', newline='\n')


def package(source: Path, rules: dict, output: Path, platform: str, project=None, target=None):
    source, output = source.resolve(strict=True), output.absolute()
    if output.exists() or output.is_symlink() or output.resolve().is_relative_to(source):
        raise ValueError('Use a new output directory outside the input tree')
    if project:
        project = project.resolve(strict=True)
        if not project.is_dir() or output.resolve().is_relative_to(project):
            raise ValueError('Use a separate output directory outside the exported project')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        stage = Path(temporary) / 'package'
        if project:
            # Preserve the original export and its signing settings.
            # Fusion may leave an already built Gradle tree. Its caches contain
            # paths to the old export and can be locked by a running daemon.
            def skip_generated(directory, names):
                if platform == 'android' and Path(directory) in (project, project / 'app'):
                    return {'.gradle', 'build', '.cxx', '.externalNativeBuild'}.intersection(names)
                return set()
            shutil.copytree(project, stage, symlinks=True, ignore=skip_generated)
        assets = stage / 'app/src/main/assets' if platform == 'android' else stage
        if assets.resolve() != stage.resolve() / assets.relative_to(stage) or (assets / 'ofe').is_symlink():
            raise ValueError('Resource path cannot be a symlink')
        if (assets / 'ofe').exists():
            raise ValueError('Expected a clean export without an existing ofe directory')
        if project and platform == 'android':
            android_project(stage)
        if project and platform == 'ios':
            ios_project(stage, target)
        count = stage_content(source, rules, assets, platform)
        stage.rename(output)
    return count


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Root of the prepared game resources')
    parser.add_argument('rules', type=Path, help='JSON file with a resources array')
    parser.add_argument('output', type=Path, nargs='?', help='New directory for the prepared project')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--platform', choices=('android', 'ios'))
    mode.add_argument('--verify-apk', type=Path, metavar='APK', help='Compare a built APK with the source and rules')
    parser.add_argument('--project', type=Path, help='Fusion export directory. Omit for a resource preview')
    parser.add_argument('--target', help='Xcode application target')
    args = parser.parse_args()
    if args.verify_apk and (args.output or args.project or args.target):
        parser.error('--verify-apk accepts only source, rules and the APK path')
    if args.platform and not args.output:
        parser.error('--platform requires an output directory')
    try:
        rules = json.loads(args.rules.read_text(encoding='utf-8-sig'))
        if args.verify_apk:
            count = verify_apk(args.source, rules, args.verify_apk)
            print(f'Verified {count} resource paths in {args.verify_apk}')
        else:
            count = package(args.source, rules, args.output, args.platform, args.project, args.target)
            print(f'Prepared {count} files in {args.output}', flush=True)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        parser.error(str(error))
