"""Empacota um app como TAR ustar plano, compatível com o runtime."""
import argparse
import json
import re
import tarfile
from pathlib import Path
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("--output-dir", type=Path, default=Path("artifacts/apps"))
    args = parser.parse_args()
    manifest = json.loads((args.app / "manifest.json").read_text(encoding="utf-8-sig"))
    app_id = manifest.get("id", "")
    if not re.fullmatch(r"[a-z0-9_-]{1,63}", app_id):
        parser.error("ID de app inválido")
    files = sorted(
        path for path in args.app.iterdir()
        if path.is_file() and not path.name.startswith(".")
        and path.name not in {"build.sh", "README.md"} and path.suffix != ".c"
    )
    if manifest.get("entry") not in {path.name for path in files}:
        parser.error("entry não encontrado nos arquivos do pacote")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    output = args.output_dir / f"{app_id}.hlapp"
    with TemporaryDirectory(dir=args.output_dir) as workspace:
        staged = Path(workspace) / output.name
        with tarfile.open(staged, "w", format=tarfile.USTAR_FORMAT) as package:
            for path in files:
                if not path.name.isascii() or len(path.name) >= 100:
                    parser.error(f"nome incompatível com o runtime: {path.name}")
                with path.open("rb") as source:
                    entry = tarfile.TarInfo(path.name)
                    entry.size = path.stat().st_size
                    package.addfile(entry, source)
        if staged.stat().st_size > 32 * 1024 * 1024:
            parser.error("pacote excede o limite de 32 MiB")
        staged.replace(output)
    print(output)


if __name__ == "__main__":
    main()
