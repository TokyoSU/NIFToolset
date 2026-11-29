"""Package the Blender add-on with the reader from a configured Windows build."""
import argparse
import json
from pathlib import Path
import re
import zipfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("build", type=Path)
args = parser.parse_args()
build = args.build.resolve()
native = build/"Blender/native"
package = "io_scene_niftoolset"
source = root/"Blender"/package
header = (root/"CoreRuntime/EngineLibs/NiMain/NiRTTI.h").read_text()
body = re.search(r"enum class NiTypeMask[^{}]*\{([^}]+)\}", header).group(1)
catalog = re.findall(r"^\s*(\w+)\s*,?\s*$", body, re.MULTILINE)
dlls = list(native.glob("*.dll"))
for name in ("efd", "NiMain", "NiSystem", "NiAnimation", "NiMesh", "NiParticle",
             "NiCollision", "NiPortal", "NiFloodgate"):
    path = next(build.glob(f"**/{name}.dll"), None)
    if path:
        dlls.append(path)
with zipfile.ZipFile(build/"NIFToolset-Blender.zip", "w", zipfile.ZIP_DEFLATED) as bundle:
    for path in source.rglob("*.py"):
        bundle.write(path, f"{package}/{path.relative_to(source).as_posix()}")
    bundle.writestr(f"{package}/nodes/type_masks.json", json.dumps(catalog))
    for path in [native/"NifBlenderReader.exe", *dlls]:
        bundle.write(path, f"{package}/bin/{path.name}")
print(f"Packaged {len(catalog)} NiTypeMask entries and the native reader")
