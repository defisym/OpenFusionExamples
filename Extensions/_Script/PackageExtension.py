"""Write Fusion extension packages from prepared platform payloads."""
import importlib.util
from pathlib import Path
import tempfile
import zipfile


def make_zip(folder: Path, output: Path, *, include=None) -> None:
    folder = folder.resolve()
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    files = sorted(folder.rglob('*'))
    with tempfile.TemporaryDirectory(prefix='extension-zip-', dir=output.parent) as temporary:
        archive = Path(temporary) / output.name
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as zipped:
            for path in files:
                if path == output or not path.is_file():
                    continue
                if path.suffix == '.001' or path.name in {'.DS_Store', '.keep'}:
                    continue
                relative = path.relative_to(folder)
                if include is None or include(relative):
                    zipped.write(path, relative)
        archive.replace(output)


def extension_codec():
    script = Path(__file__).resolve().parents[1] / 'iOS/Tools/make_ext.py'
    spec = importlib.util.spec_from_file_location('fusion_ext_codec', script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module
