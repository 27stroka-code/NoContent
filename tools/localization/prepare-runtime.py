"""Build the optional offline translator files used by the Windows package."""

import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from urllib.request import urlopen
from zipfile import ZipFile


PROJECT = Path(__file__).resolve().parents[2]
MIRROR = "https://data.argosopentech.com/argospm/v1/"
DOWNLOADS = {
    "python.zip": (
        "https://www.python.org/ftp/python/3.11.9/python-3.11.9-embed-amd64.zip",
        "009d6bf7e3b2ddca3d784fa09f90fe54336d5b60f0e0f305c37f400bf83cfd3b",
    ),
    "en_ru.argosmodel": (
        MIRROR + "translate-en_ru-1_9.argosmodel",
        "591d743ae103752b88ffc38785c50421320f4eff93c8967e0d3d2e14d4e27811",
    ),
    "ru_en.argosmodel": (
        MIRROR + "translate-ru_en-1_9.argosmodel",
        "e9ba8bf722d10a4a4c39f74289d5938fd47eac08dbe4ed0afd22d89445a5c3ac",
    ),
}
PACKAGES = (
    "ctranslate2==4.6.0", "sentencepiece==0.2.1", "numpy==1.26.4",
    "PyYAML==6.0.2", "setuptools==80.9.0",
)


def sha256(path):
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def obtain(folder, filename):
    url, digest = DOWNLOADS[filename]
    destination = folder / filename
    if destination.is_file() and sha256(destination) == digest:
        return destination
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        candidate = Path(temp) / filename
        with urlopen(url, timeout=45) as response, candidate.open("wb") as out:
            shutil.copyfileobj(response, out, length=1024 * 1024)
        if sha256(candidate) != digest:
            raise RuntimeError(f"Incorrect checksum for {filename}")
        candidate.replace(destination)
    return destination


def prepare(folder):
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        stage = Path(temp) / "localization"
        python = stage / "python"
        with ZipFile(obtain(folder, "python.zip")) as archive:
            archive.extractall(python)
        (python / "python311._pth").write_text("python311.zip\n.\npackages\n", encoding="ascii")
        subprocess.run([
            sys.executable, "-m", "pip", "install", "--only-binary=:all:", "--platform", "win_amd64",
            "--implementation", "cp", "--python-version", "3.11", "--abi", "cp311",
            "--target", str(python / "packages"), *PACKAGES,
        ], check=True)
        for direction in ("en_ru", "ru_en"):
            package = f"translate-{direction}-1_9"
            with ZipFile(obtain(folder, direction + ".argosmodel")) as archive:
                for name in ("README.md", "metadata.json", "sentencepiece.model", "model/model.bin",
                             "model/config.json", "model/shared_vocabulary.json"):
                    path = stage / "models" / direction / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(f"{package}/{name}") as src, path.open("wb") as dst:
                        shutil.copyfileobj(src, dst, length=1024 * 1024)
        shutil.copy2(Path(__file__).with_name("worker.py"), stage)
        result = subprocess.run([str(python / "python.exe"), "-I", "-B", str(stage / "worker.py")],
                                input=b"ru 48656c6c6f20776f726c64\n", capture_output=True, timeout=30)
        if result.returncode or not result.stdout.strip():
            raise RuntimeError(f"Translator smoke test failed: {result.stderr.decode(errors='replace')}")
        destination = folder / "runtime"
        old = Path(temp) / "previous"
        if destination.exists():
            destination.rename(old)
        try:
            stage.rename(destination)
        except OSError:
            if old.exists():
                old.rename(destination)
            raise
        print(destination)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else PROJECT.parent / "NoContent-build" / "localization")
