# PlatformIO extra script: merge bootloader + partition table + app (+ littlefs)
# into a single image Wokwi can load: .pio/build/<env>/firmware.merged.bin
Import("env")
from os.path import join, isfile

# Offset of the spiffs/littlefs partition (firmware/partitions_ota.csv -> 0x310000)
FS_OFFSET = "0x310000"


def merge_firmware(source, target, env):
    board = env.BoardConfig()
    build_dir = env.subst("$BUILD_DIR")
    merged = join(build_dir, "firmware.merged.bin")
    esptool = join(
        env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py"
    )
    images = [
        (offset, env.subst(path)) for offset, path in env.get("FLASH_EXTRA_IMAGES", [])
    ]
    images.append((env.subst("$ESP32_APP_OFFSET"), str(target[0])))

    fs_image = join(build_dir, env.subst("$ESP32_FS_IMAGE_NAME") + ".bin")
    if FS_OFFSET and isfile(fs_image):
        images.append((FS_OFFSET, fs_image))

    cmd = [
        '"$PYTHONEXE"',
        '"%s"' % esptool,
        "--chip", board.get("build.mcu", "esp32"),
        "merge_bin", "-o", '"%s"' % merged,
        "--flash_mode", board.get("build.flash_mode", "dio"),
        "--flash_size", board.get("upload.flash_size", "4MB"),
    ]
    for offset, path in images:
        cmd += [offset if isinstance(offset, str) else hex(offset), '"%s"' % path]

    env.Execute(env.VerboseAction(" ".join(cmd), "Merging firmware images into %s" % merged))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_firmware)
