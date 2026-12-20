"""Build the in-app LocalPlay framework for exactly Warzone Mobile 3.10.0 (202409120)."""
from pathlib import Path
import hashlib
import plistlib
import shutil
import subprocess
import tempfile
from .menu import assemble
from .overlay import ui_sources

HERE = Path(__file__).resolve().parent
TEXT = "c17059cd4fc7b9cb84f5e7407fd8072c1b1e59af721dd1735bbc9a24d6455ded"
UUID = "333b8e6ab578307685a1ef5a81a6f483"
NAME = "LocalPlay"
INSTALL = "@rpath/LocalPlay.framework/LocalPlay"


CATALOG_FILES = {
    "lpMeta": ("cdni.meta",523,"cff13f727f536fafa9a590ff6eb9fe6bd04e7497a945eaae9c199dcb459f426c"),
    "lpEnvironment": ("environment.config",544,"48b0c9079bd5d04cbdec37f0e0f6c4ba5e6c5f5d66e3a64478bb39fdc5f50408"),
    "lpHardware": ("hwc_override.ff",5548,"8a0c97b618b6b2c51139642889e75328fa5a2c5223ad8f3e19aaac8da90c60ff"),
}


def write_catalog(folder, catalog):
    """Only use the original iPhoneOS catalog. Never include general cache contents."""
    with (folder / "LocalCatalog.h").open("w") as out:
        for symbol,(name,size,sha) in CATALOG_FILES.items():
            file = catalog/name
            if file.is_symlink() or file.stat().st_size != size:
                raise ValueError(f"Invalid catalog file {name}")
            payload=file.read_bytes()
            if hashlib.sha256(payload).hexdigest()!=sha:
                raise ValueError(f"Public asset {name} does not match this version")
            out.write("static const uint8_t "+symbol+"[]={"+",".join(map(str,payload))+"};\n")


def generate_sources(folder):
    sources = {"menu_check": assemble().encode()}
    with (folder/"LocalSources.h").open("w") as out:
        for key, data in sources.items():
            if not data or b"\0" in data:
                raise ValueError(f"Invalid Lua source in {key}")
            out.write(f"static const char {key}[] = {{\n")
            for pos in range(0, len(data), 32):
                out.write(",".join(map(str, data[pos:pos+32])) + ",\n")
            out.write("0};\n")


def component(app, *, catalog=None):
    import lief
    exe = app/"game"
    meta = plistlib.loads((app/"Info.plist").read_bytes())
    if meta.get("CFBundleVersion") != "202409120" or meta.get("CFBundleShortVersionString") != "3.10.0":
        raise ValueError("Only the 3.10.0 iOS lab app is supported")
    if meta.get("CFBundleDisplayName") != "WZM 3.10 Lab" and not (
            meta.get("CFBundleIdentifier")=="com.wzm.recomp.ios" and meta.get("CFBundleDisplayName")=="WZM 离线"):

        raise ValueError("Unexpected app identity")
    image = lief.MachO.parse(exe).at(0)
    if (bytes(image.uuid.uuid).hex() != UUID or
            hashlib.sha256(bytes(image.get_section("__text").content)).hexdigest() != TEXT):
        raise ValueError("The native game build does not match this UI adapter")
    if image.available_command_space < 128 or image.find_library(INSTALL):
        raise ValueError("Begin with the clean native 3.10 app")
    framework = app/"Frameworks"/"LocalPlay.framework"
    framework.mkdir()
    with tempfile.TemporaryDirectory(dir=app.parent) as temp:
        obj = Path(temp)
        generate_sources(obj)
        ui_sources(obj)
        if catalog is None:
            catalog=HERE.parents[3]/"out-ios"/"3.10.0-native"/"engine"/"resources"
        write_catalog(obj,catalog)
        profile=catalog/"resident-202409120.bin"
        if profile.is_symlink() or profile.stat().st_size!=41091*12:
            raise ValueError("Wrong 3.10.0 map profile size")
        blob=profile.read_bytes()
        if hashlib.sha256(blob).hexdigest()!="a817952871c3516ddd0651ab2f6910e6e6cb04d8fd06584a08e48ef392c93033":
            raise ValueError("Wrong 3.10.0 map profile")
        with (obj/"ResidentIDs.h").open("w") as header:
            header.write("static const uint8_t lpResidentIDs[]={\n")
            for i in range(0,len(blob),48):
                header.write(",".join(map(str,blob[i:i+48]))+",\n")
            header.write("};\n")
        with (obj/"ResidentIDs.h").open("a") as header:
            island=(catalog/"rebirth-202409120.bin").read_bytes()
            if hashlib.sha256(island).hexdigest()!="d10ddae599cfc94da28ce167c0666d1f0cd8f946372a088145b0e99fd53e49b4":
                raise ValueError("Unexpected Rebirth resident list")
            header.write("static const uint8_t lpIslandIDs[]={"+",".join(map(str,island))+"};\n")
            path=catalog/"verdansk-202409120.bin"
            if path.is_symlink() or path.stat().st_size!=8145*12:
                raise ValueError("Unexpected Verdansk resident list size")
            verdansk=path.read_bytes()
            if hashlib.sha256(verdansk).hexdigest()!="6acf1f8e1516250e9e146e502f3def6fb8402458bae245a64c13c01363f91c08":
                raise ValueError("Unexpected Verdansk resident list")
            header.write("static const uint8_t lpVerdanskIDs[]={"+",".join(map(str,verdansk))+"};\n")
        compiler = ["xcrun", "--sdk", "iphoneos", "clang", "-arch", "arm64", "-miphoneos-version-min=16.7",
                    "-fobjc-arc", "-fvisibility=hidden", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                    "-fno-common", "-I", obj, "-dynamiclib", "-install_name", INSTALL,
                    "-framework", "Foundation", "-framework", "UIKit", "-framework", "WebKit", "-framework", "QuartzCore", "-framework", "Metal", "-framework", "MetalKit", "-framework", "CoreGraphics", "-lz", "-o", framework/NAME, HERE/"LocalPlay.m"]
        subprocess.run(compiler + globals().get("extra", []),check=True)
        info = dict(CFBundleDevelopmentRegion="en", CFBundleExecutable=NAME,
                    CFBundleIdentifier=meta["CFBundleIdentifier"]+".localplay",
                    CFBundleName=NAME, CFBundleInfoDictionaryVersion="6.0", CFBundlePackageType="FMWK",
                    CFBundleShortVersionString="1.0", CFBundleVersion="1", MinimumOSVersion="16.7",
                    CFBundleSupportedPlatforms=["iPhoneOS"])
        (framework/"Info.plist").write_bytes(plistlib.dumps(info,fmt=plistlib.FMT_BINARY))
        linked = obj/"game"
        expected=exe.read_bytes()
        image.add_library(INSTALL)
        config=lief.MachO.Builder.config_t()
        config.linkedit=False
        image.write(linked,config)
        if linked.read_bytes()[0x8000:] != expected[0x8000:]:
            raise ValueError("Framework link unexpectedly changed the game or its data")
        check=lief.MachO.parse(linked).at(0)
        ok,reason=lief.MachO.check_layout(check)
        if not ok: raise ValueError(reason)
        digest=hashlib.sha256(bytes(check.get_section("__text").content)).hexdigest()
        linked.chmod(0o755)
        linked.replace(exe)
    return {"name": NAME, "linked_game_text":digest, "game_uuid": UUID, "sha256_before_sign": hashlib.sha256((framework/NAME).read_bytes()).hexdigest()}
