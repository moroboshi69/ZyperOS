#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-mesa-vulkan: the parts of the ports' second Mesa (plastron's
package/mesa3d-vulkan) that need no Mesa to be tried: the two headers its
patches add, compiled and run on this computer, and the package's own look at
the programs it is built with (its make rule, on a folder made here). A build
that took another Mesa's shader compilers goes through, and the driver then
fails at its first indexed draw. And the driver file of a GPU whose Vulkan
driver is its maker's (package/mali-g57): one of the library's names, where
launch.sh looks for it and where no program finds it by itself."""
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PKG = ROOT / "plastron/buildroot/package/mesa3d-vulkan"
CC = shlex.split(os.environ.get("CC", "cc"))
fails = 0


def check(ok, what):
    global fails
    print(f"  {'ok  ' if ok else 'FAIL'} {what}")
    fails += not ok


def header(tmp, patch, path, fixture, *args):
    """`path`, a new file of `patch`, with `fixture` compiled against it and run"""
    subprocess.run(["git", "apply", f"--include={path}", str(PKG / patch)], cwd=tmp, check=True)
    exe = tmp / fixture
    built = subprocess.run([*CC, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-I", str(tmp / path).rpartition("/")[0],
                            "-I", str(tmp / "stub"), str(ROOT / f"tools/fixtures/panvk/{fixture}.c"), "-o", str(exe)],
                           text=True, capture_output=True)
    if built.returncode:
        return built.stderr
    ran = subprocess.run([str(exe), *args], text=True, capture_output=True)
    return ran.stderr or (f"it ended with {ran.returncode}" if ran.returncode else "")


def maker():
    """ARM's Mali-G57 library answers a Vulkan loader too. It is a conformant
    driver, so a program that looks for Vulkan first takes it with no word of
    the system's: its file must lie where only a start with Vulkan names it,
    or OpenGL is no port's start any more, and nothing goes back to it"""
    print("the GPU maker's own driver:")
    conf = ROOT / "plastron/buildroot/configs"
    images = [p.stem.removesuffix("_defconfig") for p in sorted(conf.glob("*_defconfig"))
              if re.search(r"^BR2_PACKAGE_MALI_G57=y$", p.read_text(), re.M)]
    for image in images:
        text = (conf / f"{image}_defconfig").read_text()
        for sym in ("VULKAN_LOADER", "FNA3D"):
            check(re.search(rf"^BR2_PACKAGE_{sym}=y$", text, re.M), f"{image}: its image has BR2_PACKAGE_{sym}")
    pkg = ROOT / "plastron/buildroot/package/mali-g57"
    mk = (pkg / "mali-g57.mk").read_text()
    names = set(re.search(r"^MALI_G57_NAMES = ((?:.*\\\n)*.*)$", mk, re.M).group(1).replace("\\", " ").split())
    place = re.search(r"\$\(MALI_G57_PKGDIR\)/vulkan\.json \$\(TARGET_DIR\)(\S+)$", mk, re.M)
    place = place.group(1) if place else None
    asked = re.search(r"^PORT_FNA3D_VK=(\S+)$", (ROOT / "sd/zyperos/launch.sh").read_text(), re.M)
    check(place and asked and asked.group(1) == place, f"launch.sh looks for its file where the package puts it, {place}")
    check(place and not re.match(r"(/usr(/local)?/share|/etc|/usr/local/etc)/vulkan/", place),
          "and that is no folder a Vulkan loader looks in by itself")
    said = json.loads((pkg / "vulkan.json").read_text())["ICD"] if (pkg / "vulkan.json").exists() else {}
    lib = Path(said.get("library_path", "/none"))
    check(str(lib.parent) == "/usr/lib" and lib.name in names, f"it names one of the library's own names ({lib})")
    check(said.get("api_version", "").startswith("1.2."), "and Vulkan 1.2, the version the library answers with")
    need = re.search(r"^config BR2_PACKAGE_FNA3D$(.*?)^\thelp$", (pkg.parent / "fna3d/Config.in").read_text(), re.M | re.S).group(1)
    check("depends on BR2_PACKAGE_VULKAN_LOADER" in need and "PANVK" not in need, "ZyperOS's FNA3D asks for a Vulkan loader, not for one GPU's driver")
    # SDL2 has to have its Vulkan half with any driver: FNA3D makes its window and its surface with it
    ext = (ROOT / "plastron/buildroot/external.mk").read_text()
    part = re.search(r"^ifeq [^\n]*\nSDL2_CONF_OPTS \+= --enable-video-vulkan\nendif$", ext, re.M)
    for mesa in ("y", ""):
        r = subprocess.run(["make", "-s", "-f", "-", "BR2_PACKAGE_VULKAN_LOADER=y", f"BR2_PACKAGE_MESA3D_PX2={mesa}", "said"],
                           input=f"{part.group(0) if part else ''}\nsaid:\n\t@echo $(SDL2_CONF_OPTS)\n", text=True, capture_output=True)
        check("--enable-video-vulkan" in r.stdout, f"SDL2 with a Vulkan loader and {'Mesa' if mesa else 'another driver'}: built with Vulkan")


def main():
    print("check-mesa-vulkan: the second Mesa's own parts")
    mk = (PKG / "mesa3d-vulkan.mk").read_text()
    version = re.search(r"^MESA3D_VULKAN_VERSION = (\S+)$", mk, re.M).group(1)
    check(f"mesa-{version}.tar.xz" in (PKG / "mesa3d-vulkan.hash").read_text(), f"Mesa {version}: its archive has its sum")
    # A package's name with one of these ends is Buildroot's to set: what the
    # package says there is lost, and its files go into the wrong folder
    own = re.findall(r"^MESA3D_VULKAN_((?:SRC|BUILD|PKG|DL_)?DIR|NAME|RAWNAME|TYPE|STAMP_\w+|TARGET_\w+)\s*[:?]?=", mk, re.M)
    check(not own, f"none of its variables has a name that Buildroot sets itself {own or ''}")
    place = re.search(r"^MESA3D_VULKAN_PLACE = (\S+)$", mk, re.M).group(1)
    named = {"launch.sh": re.search(r"^PORT_VK_SET=(\S+)$", (ROOT / "sd/zyperos/launch.sh").read_text(), re.M),
             "src/portvk.c": re.search(r'^#define VULKAN_SYSTEM "([^"]+)"$', (ROOT / "src/portvk.c").read_text(), re.M)}
    for who, m in named.items():
        check(m and m.group(1) == place, f"{who} looks for it where the package puts it, {place}")
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        (tmp / "stub/util").mkdir(parents=True)
        (tmp / "stub/util/u_process.h").write_text("const char *util_get_process_name(void);\n")
        wrong = header(tmp, "0003-display-rotate-native-ports.patch", "src/vulkan/wsi/rotate.h", "rotate")
        check(not wrong, f"a picture turned for a panel mounted turned, each pixel in its place {wrong}")
        wrong = header(tmp, "0006-first-picture-file.patch", "src/util/zy_first_picture.h", "first-picture",
                       str(tmp / "shown"))
        check(not wrong, f"the first picture's note: made once, and not by a port's splash program, but by a game called Splashdown {wrong}")

        # The hook that a build runs before it compiles, on a folder made here
        tools = ("mesa_clc", "vtn_bindgen2", "panfrost_compile")
        ninja = tmp / "t/buildroot-build/build.ninja"
        ninja.parent.mkdir(parents=True)

        def hook(own=tools, others=()):
            ninja.write_text("\n".join([f"{tmp}/host/lib/mesa3d-vulkan/bin/{t}" for t in own] +
                                       [f"{tmp}/host/bin/{t}" for t in others]))
            r = subprocess.run(["make", "-s", "-f", "-", "-I", str(PKG), f"HOST_DIR={tmp}/host", "t/check"], cwd=tmp,
                               input="include mesa3d-vulkan.mk\nt/check:\n\t$(MESA3D_VULKAN_CHECK_TOOLS)\n",
                               text=True, capture_output=True)
            return r.returncode, r.stderr
        check(hook()[0] == 0, "a build with this Mesa's own three compilers goes on")
        for t in tools:
            rc, said = hook([x for x in tools if x != t], [t])
            check(rc and f"not its own {t}" in said, f"one with another Mesa's {t} stops, and says so")
    maker()
    print(f"check-mesa-vulkan: {f'{fails} failure(s)' if fails else 'ok'}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
