Import("env")
import os, subprocess
v = os.environ.get("FW_VERSION", "")
if not v:
    try: v = "2.0.0-" + subprocess.check_output(["git", "rev-parse", "--short=7", "HEAD"], text=True, stderr=subprocess.DEVNULL).strip()
    except Exception: v = "2.0.0"
env.Append(CPPDEFINES=[("FW_VERSION", env.StringifyMacro(v))])

# One file for a new board: bootloader, partitions and program together, to be written at address 0
def merge(source, target, env):
    tag = [x[1] for x in env.get("CPPDEFINES", []) if isinstance(x, (list, tuple)) and x[0] == "FW_BOARD"]
    if tag:   # without this mark the controller refuses the file as an update
        mark = ("NEUROGROW-FW|%s|" % str(tag[0]).replace("\\", "").strip('"')).encode()
        if mark not in open(env.subst("$BUILD_DIR/firmware.bin"), "rb").read():
            print("The update mark %s is missing in firmware.bin" % mark); return 1
    out = env.subst("$BUILD_DIR/factory.bin")
    parts = [x for a, b in env.get("FLASH_EXTRA_IMAGES", []) for x in (env.subst(str(a)), env.subst(str(b)))]
    flash = env.BoardConfig().get("upload.flash_size", "16MB")
    try: tool = [env.subst("$PYTHONEXE"), os.path.join(env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py")]
    except KeyError: tool = [env.subst("$OBJCOPY")]   # newer platforms bring a ready-made program
    subprocess.check_call([*tool, "--chip", env.BoardConfig().get("build.mcu"), "merge_bin", "-o", out, "--flash_mode", "dio", "--flash_size", flash, *parts, "0x10000", env.subst("$BUILD_DIR/firmware.bin")])
factory = env.Command("$BUILD_DIR/factory.bin", "$BUILD_DIR/firmware.bin", env.VerboseAction(merge, "Making $TARGET"))
env.Default(factory)
