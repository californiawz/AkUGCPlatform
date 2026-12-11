"""Run Retera Model Studio's own WC3 libraries headlessly (reference implementation + metadata).

Retera Model Studio ships a jlink Java runtime plus `craft3data` / `craft3editor` jars. Pointing a small Java program at
those jars gives us the *editor's* MDX parser, which is the reference the hand-written Python pipeline is checked against,
and it can also dump the animation inventory (sequence names and frame ranges) that the Python side does not read.

Everything is located through environment variables with sensible defaults, so the tool works on this machine without a
committed copy of the jars:

    RMS_ROOT   folder containing ReteraModelStudio.exe   (default: C:/Users/<user>/Downloads/ReteraModelStudio_0.04.7a9)
    JDK_BIN    folder containing javac.exe               (default: Android Studio's bundled JBR)

Usage:
    python Tools/War3/rms_bridge.py check            # must match the Python exporter on a few models
    python Tools/War3/rms_bridge.py export <mdx>...  # OBJ + MTL + meta.json through the editor's parser
    python Tools/War3/rms_bridge.py png <blp>...     # BLP -> PNG through the bundled ImageIO plugin
"""

from __future__ import annotations

import glob
import os
import subprocess
import sys

PROJECT_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
JAVA_SOURCE = os.path.join(PROJECT_ROOT, "Tools", "War3", "java", "War3Export.java")
JAVA_OUT = os.path.join(PROJECT_ROOT, "Tools", "War3", "java", "out")

RMS_ROOT = os.environ.get("RMS_ROOT", r"C:/Users/easonwwang/Downloads/ReteraModelStudio_0.04.7a9")
JDK_BIN = os.environ.get("JDK_BIN", r"C:/Program Files/Android/Android Studio/jbr/bin")
DEFAULT_OUT = os.path.join(PROJECT_ROOT, "Saved", "AIAgent", "rms_out")


def java_exe(name: str) -> str:
    candidate = os.path.join(RMS_ROOT, "bin", name)
    if os.path.exists(candidate):
        return candidate
    return os.path.join(JDK_BIN, name)


def classpath() -> str:
    return os.path.join(RMS_ROOT, "lib", "*") + os.pathsep + JAVA_OUT


def compile_java() -> None:
    """The bundled runtime is Java 17, so the class files must target 17 even when a newer javac is used."""
    os.makedirs(JAVA_OUT, exist_ok=True)
    command = [
        os.path.join(JDK_BIN, "javac.exe"),
        "-encoding", "UTF-8",
        "--release", "17",
        "-cp", os.path.join(RMS_ROOT, "lib", "*"),
        "-d", JAVA_OUT,
        JAVA_SOURCE,
    ]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(f"javac failed:\n{result.stdout}\n{result.stderr}")


def run(arguments: list[str]) -> str:
    command = [java_exe("java.exe"), "-cp", classpath(), "War3Export"] + arguments
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(f"java failed:\n{result.stdout}\n{result.stderr}")
    return result.stdout.strip()


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    action = sys.argv[1]
    compile_java()

    if action == "export":
        for path in sys.argv[2:]:
            for match in glob.glob(path, recursive=True) or [path]:
                print(run(["--mdx", match, "--out", DEFAULT_OUT]))
        return 0

    if action == "png":
        for path in sys.argv[2:]:
            for match in glob.glob(path, recursive=True) or [path]:
                print(run(["--png", match, "--pngout", DEFAULT_OUT]))
        return 0

    if action == "check":
        # The point of the bridge: the editor's parser and ours must agree vertex for vertex, or ours is wrong.
        expected = {
            "Units/Orc/Grunt/grunt.mdx": (759, 688, 8),
            "Units/Orc/Hellscream/Hellscream.mdx": (596, 602, 7),
            "Doodads/Terrain/AshenTree/AshenTree0.mdx": (88, 68, 2),
        }
        failures = 0
        for relative, (verts, tris, geosets) in expected.items():
            path = os.path.join(PROJECT_ROOT, "ArtSource", "War3", *relative.split("/"))
            if not os.path.exists(path):
                print(f"missing {relative}")
                failures += 1
                continue
            output = run(["--mdx", path, "--out", DEFAULT_OUT])
            ok = f"{verts} verts, {tris} tris, {geosets} geosets" in output
            print(("OK   " if ok else "MISMATCH ") + output)
            failures += 0 if ok else 1
        return 1 if failures else 0

    print(f"unknown action {action}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
