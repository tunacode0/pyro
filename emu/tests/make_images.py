"""Rebuild the prebuilt smoke-test images in emu/tests/images from emu/demos.

CTest runs these images so that building and testing the emulator needs only
a C compiler and CMake. Rebuild them (with the offline toolchain, see
OFFLINE_SETUP.md) when emu/demos or the guest runtime changes, then re-record
emu/tests/expected if the guest-visible output legitimately changed:

    scripts/offline.sh run python3 emu/tests/make_images.py
"""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from platform_check import build_image  # noqa: E402

for name in ['hello', 'clock', 'keys', 'plasma', 'files', 'crash']:
    out = build_image([HERE.parent/'demos'/f'{name}.c'], HERE/'images'/f'{name}.hex')
    print(out.relative_to(HERE.parent.parent))
