"""Portable uploader for DMX PCB R2 only; never erases the whole chip."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from datetime import datetime

ROOT = Path(__file__).resolve().parent.parent
FLASH_BYTES = 16 * 1024 * 1024


def validate():
    manifest = json.loads((ROOT / "manifest.json").read_text(encoding="utf-8"))
    for name in ("firmware.bin", "bootloader.bin", "partitions.bin"):
        row = manifest["firmware"][name]
        data = (ROOT / "firmware" / name).read_bytes()
        if len(data) != row["bytes"] or hashlib.sha256(data).hexdigest() != row["sha256"]:
            raise RuntimeError("Firmware checksum mismatch: " + name)
    return manifest


def tool(arguments, port=None, after="no_reset"):
    command = [sys.executable, "-I", "-m", "esptool", "--chip", "esp32s3"]
    if port:
        command += ["--port", port, "--baud", "115200", "--after", after]
    result = subprocess.run(command + list(arguments), cwd=ROOT, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            errors="replace", timeout=900)
    print(result.stdout, flush=True)
    if result.returncode:
        raise RuntimeError("esptool failed; no further writes will be attempted.")
    return result.stdout


def choose_port():
    from serial.tools import list_ports
    ports = sorted(list(list_ports.comports()), key=lambda p: p.device)
    if not ports:
        raise RuntimeError("No serial ports. Connect the board using a USB data cable.")
    for i, port in enumerate(ports, 1):
        print(f"{i}. {port.device} - {port.description}")
    choice = input("Select port number (blank cancels): ").strip()
    if not choice:
        raise RuntimeError("Cancelled.")
    if not choice.isdecimal() or not 1 <= int(choice) <= len(ports):
        raise RuntimeError("Invalid port number.")
    return ports[int(choice) - 1].device


def main():
    mode = sys.argv[1] if len(sys.argv) == 2 else "check"
    if mode not in ("check", "backup", "update", "install"):
        raise RuntimeError("Choose check, backup, update or install.")
    validate()
    if mode == "check":
        tool(["image_info", str(ROOT / "firmware" / "firmware.bin")])
        from serial.tools import list_ports
        for p in list_ports.comports():
            print(p.device, p.description)
        print("PASS: package hashes and firmware image; no device accessed or flashed.")
        return
    print("DMX PCB R2 / ESP32-S3 N16R8 ONLY. NOT SPI or classic ESP32.")
    print("Disconnect lamp/DMX loads and close serial monitors before continuing.")
    print("Mode:", mode)
    print("An original 16 MB flash backup will be saved locally before any write.")
    print("Backups may contain device passwords: keep them private.")
    port = choose_port()
    expected = mode.upper()
    if input("Type " + expected + " to continue (anything else cancels): ").strip() != expected:
        raise RuntimeError("Cancelled.")
    info = tool(["flash_id"], port)
    if not re.search(r"Detected flash size:\s*16\s*MB\b", info, re.I):
        raise RuntimeError("Expected 16 MB flash. Device was NOT written.")
    folder = ROOT / "backups" / (datetime.now().strftime("%Y%m%d-%H%M%S-%f") + "-" + port)
    folder.mkdir(parents=True, exist_ok=False)
    backup = folder / "flash-before-private.bin"
    tool(["read_flash", "0x0", hex(FLASH_BYTES), str(backup)], port,
         after="hard_reset" if mode == "backup" else "no_reset")
    data = backup.read_bytes()
    if len(data) != FLASH_BYTES:
        raise RuntimeError("Incomplete backup; aborting before writes.")
    (folder / "backup.json").write_text(json.dumps({
        "port": port, "chip": "esp32s3", "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(), "private": True,
    }, indent=2), encoding="utf-8")
    if mode == "backup":
        print("Backup saved:", backup)
        return
    partitions = (ROOT / "firmware" / "partitions.bin").read_bytes()
    if mode == "update" and data[0x8000:0x8000 + len(partitions)] != partitions:
        raise RuntimeError("Existing partition table differs. Update aborted without writes. "
                           "Review hardware/partitions; do not blindly use INSTALL.")
    pairs = ["0x10000", str(ROOT / "firmware" / "firmware.bin")]
    if mode == "install":
        pairs = ["0x0", str(ROOT / "firmware" / "bootloader.bin"),
                 "0x8000", str(ROOT / "firmware" / "partitions.bin")] + pairs
    tool(["write_flash", "--flash_size", "16MB"] + pairs, port)
    tool(["verify_flash"] + pairs, port, after="hard_reset")
    print("SUCCESS: firmware written and verified. Backup:", backup)
    print("Check the controller configuration before reconnecting lamps.")


if __name__ == "__main__":
    try:
        main()
    except (Exception, KeyboardInterrupt) as error:
        print("\nSTOP:", error)
        print("If the board stays in bootloader mode, press RESET or reconnect USB.")
        sys.exit(1)
