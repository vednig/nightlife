#!/usr/bin/env python3
"""Checks what is inside a built NightWord MSIX. usage: check_msix.py <x64|arm64> <file.msix>"""
import hashlib
import struct
import sys
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path
from urllib.parse import unquote

MACHINE = {"x64": 0x8664, "arm64": 0xAA64}
APP = Path(__file__).parent / "NightWord"
FOUNDATION = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10}"


def machine(dll):
    """The machine field of a PE file, or None."""
    if dll[:2] != b"MZ" or len(dll) < 0x40:
        return None
    at = struct.unpack_from("<I", dll, 0x3C)[0]
    return struct.unpack_from("<H", dll, at + 4)[0] if dll[at : at + 4] == b"PE\0\0" else None


def imports(dll):
    """Names of the DLLs a 64-bit PE file needs to load, in lower case."""
    pe = struct.unpack_from("<I", dll, 0x3C)[0]
    sections, optional_size = struct.unpack_from("<H", dll, pe + 6)[0], struct.unpack_from("<H", dll, pe + 20)[0]
    table = pe + 24 + optional_size

    def offset(rva):
        for i in range(sections):
            size, start, raw_size, raw = struct.unpack_from("<4I", dll, table + 40 * i + 8)
            if start <= rva < start + max(size, raw_size):
                return raw + rva - start
        raise ValueError(f"address {rva:#x} is in no section")

    first = struct.unpack_from("<I", dll, pe + 24 + 112 + 8)[0]
    names = []
    at = offset(first) if first else None
    while at is not None and (name := struct.unpack_from("<I", dll, at + 12)[0]):
        start = offset(name)
        names.append(dll[start : dll.index(b"\0", start)].decode("ascii").lower())
        at += 20
    return names


# What Windows 10 1809 itself has of the libraries that Blood links: kernel32, synchronization, bcrypt, ws2_32, ucrt.
SYSTEM = ("api-ms-win-", "kernel32.dll", "ntdll.dll", "bcrypt.dll", "ws2_32.dll", "ucrtbase.dll")


def problems(arch, path):
    with zipfile.ZipFile(path) as package:
        # Package names are percent-encoded and Windows does not care about case.
        files = {unquote(n).replace("\\", "/").lower(): n for n in package.namelist()}

        def read(name):
            return package.read(files[name.lower()]) if name.lower() in files else None

        for dll in ("nightlife_core.dll", "Microsoft.Graphics.Canvas.dll"):
            data = read(dll)
            if data is None:
                yield f"{dll} is missing"
            elif machine(data) != MACHINE[arch]:
                yield f"{dll} is not built for {arch}"
        needed = []
        if machine(core := read("nightlife_core.dll") or b"") == MACHINE[arch]:
            needed = [n for n in imports(core) if not n.startswith(SYSTEM) and n not in files]
        if b"nl_fake_" in (read("nightlife_core.dll") or b""):
            yield "nightlife_core.dll is the test double"

        for source in [*APP.glob("Assets/Fonts/*"), *APP.glob("Licenses/*")]:
            name = source.relative_to(APP).as_posix()
            data = read(name)
            if data is None:
                yield f"{name} is missing"
            elif hashlib.sha256(data).digest() != hashlib.sha256(source.read_bytes()).digest():
                yield f"{name} differs from the repository"
        for name in ("Licenses/WindowsAppSDK-LICENSE.txt", "Licenses/WindowsAppSDK-NOTICE.txt", "NightWord.exe", "NightWord.dll", "resources.pri"):
            if name.lower() not in files:
                yield f"{name} is missing"

        manifest = read("AppxManifest.xml")
        if manifest is None:
            yield "AppxManifest.xml is missing"
            return
        root = ET.fromstring(manifest)
        if root.find(f"{FOUNDATION}Identity").get("ProcessorArchitecture") != arch:
            yield f"the manifest is not for {arch}"
        frameworks = [d.get("Name") for d in root.iter(f"{FOUNDATION}PackageDependency")]
        for dll in needed:
            # The C++ runtime (memcpy, setjmp ...) comes with this framework package, not with Windows.
            if not (dll.startswith("vcruntime140") and "Microsoft.VCLibs.140.00.UWPDesktop" in frameworks):
                yield f"nightlife_core.dll needs {dll}, which neither Windows nor the package has"
        families = [f.get("Name") for f in root.iter(f"{FOUNDATION}TargetDeviceFamily")]
        if families != ["Windows.Desktop"]:
            yield f"the manifest targets {families}"
        logos = [value for e in root.iter() for key, value in e.attrib.items() if key.endswith("Logo")]
        logos += [e.text for e in root.iter(f"{FOUNDATION}Logo")]
        for logo in logos:
            if logo.replace("\\", "/").lower() not in files:
                yield f"{logo} is missing"


if __name__ == "__main__":
    found = list(problems(sys.argv[1], sys.argv[2]))
    print("\n".join(f"error: {p}" for p in found) or f"{sys.argv[2]}: ok")
    sys.exit(bool(found))
