# -*- coding: utf-8 -*-
"""用 STM32CubeIDE 自带的 arm-none-eabi-gcc 构建工程，产出 elf / hex / bin。"""
import os, subprocess, sys, glob
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.abspath(__file__))
GCC = (r"C:\Users\bcms0\Desktop\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins"
       r"\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740"
       r"\tools\bin\arm-none-eabi-gcc.exe")
BIN = os.path.dirname(GCC)
BUILD = os.path.join(ROOT, "build")
OBJ = os.path.join(BUILD, "obj")
os.makedirs(OBJ, exist_ok=True)

TARGET = "PWM_BreathingLED"
MCU = ["-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]

INCLUDES = ["-ICore/Inc",
            "-IDrivers/STM32F4xx_HAL_Driver/Inc",
            "-IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy",
            "-IDrivers/CMSIS/Device/ST/STM32F4xx/Include",
            "-IDrivers/CMSIS/Include"]
DEFS = ["-DUSE_HAL_DRIVER", "-DSTM32F407xx"]
CFLAGS = MCU + DEFS + INCLUDES + ["-O2", "-Wall", "-fdata-sections", "-ffunction-sections", "-std=gnu11"]
LDFLAGS = MCU + ["-TSTM32F407ZETx_FLASH.ld", "-specs=nano.specs", "-specs=nosys.specs",
                 "-Wl,--gc-sections", "-Wl,-Map=build/%s.map" % TARGET, "-Wl,--print-memory-usage"]

srcs = sorted(glob.glob(os.path.join(ROOT, "Core/Src/*.c")) +
              glob.glob(os.path.join(ROOT, "Drivers/STM32F4xx_HAL_Driver/Src/*.c")))
srcs = [s for s in srcs if "_template" not in os.path.basename(s)]
asm = [os.path.join(ROOT, "startup_stm32f407xx.s")]


def run(cmd, cwd=ROOT):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return r.returncode, (r.stdout or "") + (r.stderr or "")


def compile_one(src):
    obj = os.path.join(OBJ, os.path.basename(src).replace(".c", ".o"))
    rc, out = run([GCC] + CFLAGS + ["-c", src, "-o", obj])
    return src, rc, out


def compile_asm(src):
    obj = os.path.join(OBJ, os.path.basename(src).replace(".s", ".o"))
    rc, out = run([GCC] + MCU + ["-c", src, "-o", obj])
    return src, rc, out


fails = []
with ThreadPoolExecutor(max_workers=12) as ex:
    for src, rc, out in ex.map(compile_one, srcs):
        if rc != 0:
            fails.append((src, out))
for src, rc, out in [compile_asm(a) for a in asm]:
    if rc != 0:
        fails.append((src, out))

if fails:
    print("编译失败 %d 个文件：" % len(fails))
    for f, o in fails[:3]:
        print("----", f)
        print(o[:2000])
    sys.exit(1)

objs = sorted(glob.glob(os.path.join(OBJ, "*.o")))
elf = os.path.join(BUILD, TARGET + ".elf")
rc, out = run([GCC] + LDFLAGS + objs + ["-o", elf])
print(out)
if rc != 0:
    print("链接失败")
    sys.exit(1)

for ext, fmt in (("hex", "ihex"), ("bin", "binary")):
    run([os.path.join(BIN, "arm-none-eabi-objcopy.exe"), "-O", fmt,
         elf, os.path.join(BUILD, TARGET + "." + ext)])

rc, size = run([os.path.join(BIN, "arm-none-eabi-size.exe"), elf])
print(size)
print("OK ->", os.path.join(BUILD, TARGET + ".hex"))
