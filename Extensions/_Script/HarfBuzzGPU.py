"""Pinned HarfBuzz GPU source shared by the Android and Apple builders."""
from pathlib import Path
import subprocess

VERSION = '15.2.0'
REVISION = 'ed51d202cfd0c29372d3ee056eb0dc715688a410'
OPTIONS = ['-DHB_BUILD_GPU=ON', '-DHB_BUILD_GPU_DEMO=OFF', '-DHB_BUILD_RASTER=OFF',
           '-DHB_BUILD_SUBSET=OFF', '-DBUILD_SHARED_LIBS=OFF', '-DCMAKE_POSITION_INDEPENDENT_CODE=ON']


def source(folder: Path):
    print('HarfBuzz GPU', VERSION, folder, flush=True)
    if not folder.exists():
        folder.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(['git', 'clone', '--depth=1', '--branch', VERSION,
                        'https://github.com/harfbuzz/harfbuzz.git', folder], check=True)
    git = ['git', '-C', folder]
    if (subprocess.check_output(git + ['rev-parse', 'HEAD'], text=True).strip() != REVISION
            or subprocess.run(git + ['diff', '--quiet', 'HEAD', '--']).returncode):
        raise ValueError(f'Expected unmodified HarfBuzz {VERSION} ({REVISION}) in {folder}')
    return folder.resolve()
