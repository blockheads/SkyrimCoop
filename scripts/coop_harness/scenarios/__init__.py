"""One module per gameplay question, grouped by feature."""
from importlib import import_module
from pathlib import Path


def modules():
    for path in sorted(Path(__file__).parent.glob("*/*.py")):
        if path.name.startswith("_"):
            continue
        yield import_module(f"{__name__}.{path.parent.name}.{path.stem}")
