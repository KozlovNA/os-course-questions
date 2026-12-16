#!/usr/bin/env python3
"""Читаем конфигурацию e1000e в отдельной виртуальной машине через QTest."""
import os
from pathlib import Path
import shutil
import subprocess


def inspect(vm):
    def command(line):
        print(line, file=vm.stdin, flush=True)
        answer = vm.stdout.readline().strip()
        if answer == "OK":
            return
        if not answer.startswith("OK "):
            raise RuntimeError(f"{line} -> {answer!r}")
        return answer[3:]

    # Механизм 1, шина 0, устройство 3, функция 0, первый DWORD.
    command("outl 0xcf8 0x80001800")
    legacy = int(command("inl 0xcfc"), 16)

    # Прошивка не запускалась, поэтому сами включаем ECAM в PCIEXBAR модели Q35.
    command("outl 0xcf8 0x80000060")
    command("outl 0xcfc 0xb0000001")
    address = 0xb0000000 + (3 << 15)
    config = bytes.fromhex(command(f"read {address:#x} 256")[2:])

    def field(offset, size):
        return int.from_bytes(config[offset:offset + size], "little")

    ecam = field(0, 4)
    print(f"00:03.0  CF8/CFC={legacy:#010x}  ECAM[{address:#x}]={ecam:#010x}")
    if len(config) != 256 or legacy != ecam or ecam != 0x10d38086:
        raise RuntimeError("Не совпали идентификаторы e1000e")
    print(f"Interrupt Pin={config[0x3d]}")
    if not field(6, 2) & 0x10:
        raise RuntimeError("Нет списка capabilities")

    pos = config[0x34]
    seen = set()
    while pos:
        if pos in seen or pos % 4 or not 0x40 <= pos <= 0xfc:
            raise RuntimeError(f"Недопустимый адрес capability {pos:#x}")
        seen.add(pos)
        kind = config[pos]
        ctrl = field(pos + 2, 2)
        if kind == 0x05:
            print(f"MSI   @{pos:#x}  max={1 << ((ctrl >> 1) & 7)}  enabled={ctrl & 1}")
        elif kind == 0x11:
            print(f"MSI-X @{pos:#x}  size={(ctrl & 0x7ff) + 1}  enabled={ctrl >> 15}")
            for name, shift in (("Table", 4), ("PBA", 8)):
                entry = field(pos + shift, 4)
                print(f"  {name} = BAR{entry & 7} + {entry & ~7:#x}")
        pos = config[pos + 1]


if __name__ == "__main__":
    qemu = os.getenv("QEMU") or shutil.which("qemu-system-x86_64")
    if not qemu:
        qemu = Path.home() / "isp/ispras-qemu/bin/qemu-system-x86_64"
    # Остановленный CPU, нет дисков, карта не подключена к сети хоста.
    args = [qemu, "-M", "q35", "-m", "256M", "-S", "-nodefaults",
            "-display", "none", "-nic", "none", "-device", "e1000e,addr=03.0,romfile=",
            "-qtest", "stdio", "-qtest-log", os.devnull]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as vm:
        try:
            inspect(vm)
        finally:
            vm.terminate()
