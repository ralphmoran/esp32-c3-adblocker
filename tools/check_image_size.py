# Fail the build when firmware.bin exceeds the OTA slot. PlatformIO's own size report
# omits part of the image, so an oversize build "succeeds" and then does not boot.
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

SLOT = 0x150000  # app0/app1 size in partitions.csv


def check(source, target, env):
    size = os.path.getsize(str(target[0]))
    print("image size: %d of %d bytes" % (size, SLOT))
    if size > SLOT:
        print("ERROR: firmware.bin does not fit the OTA slot")
        env.Exit(1)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check)  # noqa: F821
