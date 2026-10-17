# PlatformIO extra script: merge bootloader + partition table + app (+ littlefs)
# into a single image Wokwi can load: .pio/build/<env>/firmware.merged.bin
Import("env")
from os.path import join, isfile

# Auto-computed start of the spiffs partition in firmware/partitions_ota.csv:
# nvs 0x9000 + 0x4000 + otadata 0x2000 + phy 0x1000 + 2 x app 0x180000 = 0x310000
FS_OFFSET = "0x310000"


def merge_firmware(source, target, env):
    board = env.BoardConfig()
    build_dir = env.subst("$BUILD_DIR")
    merged = join(build_dir, "firmware.merged.bin")
    esptool = join(
        env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py"
    )
    app_image = env.subst("$BUILD_DIR/${PROGNAME}.bin")
    images = [
        (offset, env.subst(path)) for offset, path in env.get("FLASH_EXTRA_IMAGES", [])
    ]
    images.append((env.subst("$ESP32_APP_OFFSET"), app_image))

    fs_image = join(build_dir, env.subst("$ESP32_FS_IMAGE_NAME") + ".bin")
    if isfile(fs_image):
        images.append((FS_OFFSET, fs_image))
    else:
        print("merge_firmware: WARNING: FS image %s missing; merged image will have no "
              "littlefs (run 'pio run -t buildfs')" % fs_image)

    missing = [path for _, path in images if not isfile(path)]
    if missing:
        print("merge_firmware: WARNING: skipping merge, missing images: %s (build them first)"
              % ", ".join(missing))
        return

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
env.AddPostAction("$BUILD_DIR/${ESP32_FS_IMAGE_NAME}.bin", merge_firmware)
