#!/usr/bin/env python3
"""The box's console through a Raspberry Pi Debug Probe, for once the box is
closed and the Pico's USB socket is out of reach.

The probe's debug (SWD) cable alone is enough. Besides USB, the firmware
writes its console into a SEGGER RTT buffer in RAM, and OpenOCD reads that
buffer, and writes typed lines into another, over SWD. The probe's UART
leads (TX/RX) are not needed.

    tools/probe_console.py <openocd-dir> <rp2040|rp2350>

`./go.sh monitor probe` runs it. Type a command and Enter; Ctrl-C quits.
"""
import os
import re
import select
import socket
import subprocess
import sys
import tempfile
import threading
import time

TCL_PORT, RTT_PORT = 6666, 4321
RAM_SIZE = {"rp2040": 0x42000, "rp2350": 0x82000}


def port_open(port):
    with socket.socket() as s:
        s.settimeout(0.3)
        return s.connect_ex(("127.0.0.1", port)) == 0


def tcl(cmd, timeout=10):
    with socket.create_connection(("127.0.0.1", TCL_PORT), timeout=timeout) as s:
        s.sendall(cmd.encode() + b"\x1a")
        buf = b""
        while not buf.endswith(b"\x1a"):
            chunk = s.recv(4096)
            if not chunk:
                break
            buf += chunk
    return buf.rstrip(b"\x1a").decode(errors="replace")


def attach(ram_size):
    """Finds the console's buffers and starts serving them. This OpenOCD
    quits without a word if its RTT server starts before a control block has
    been found, so the server comes last."""
    tcl(f'rtt setup 0x20000000 {ram_size:#x} "SEGGER RTT"')
    for _ in range(40):
        tcl("rtt start")
        if "Terminal" in tcl('capture "rtt channels"'):
            tcl("rtt polling_interval 10")
            if not port_open(RTT_PORT):
                tcl(f"rtt server start {RTT_PORT} 0")
            return True
        time.sleep(0.5)
    return False


def keep_reading(log_path):
    """OpenOCD stops reading RTT for good after one failed read, which is
    what a restart of the box causes. Watch the outgoing buffer: if it holds
    output that the probe is not taking, start RTT again."""
    block, last_read, stuck = None, None, 0
    while True:
        time.sleep(1.0)
        try:
            if block is None:
                found = re.findall(r"Control block found at (0x[0-9a-fA-F]+)", open(log_path).read())
                if not found:
                    continue
                block = int(found[-1], 16)
            words = tcl(f'capture "mdw {block + 36:#x} 2"').split(":")[1].split()
            written, read = int(words[0], 16), int(words[1], 16)
            stuck = stuck + 1 if written != read and read == last_read else 0
            last_read = read
            if stuck >= 2:
                tcl("rtt stop")
                tcl("rtt start")
                stuck = 0
        except (OSError, IndexError, ValueError):
            pass


def main():
    if len(sys.argv) != 3 or sys.argv[2] not in RAM_SIZE:
        sys.exit(__doc__)
    ocd_dir, chip = sys.argv[1], sys.argv[2]
    log_path = os.path.join(tempfile.gettempdir(), "iss-box-openocd.log")
    if port_open(TCL_PORT):
        # Another OpenOCD already: this one could not have the probe, and
        # talking to the other one's would only get in its way.
        sys.exit(f"Another OpenOCD is using the Debug Probe (port {TCL_PORT} is taken); close it first.")

    ocd = subprocess.Popen(
        [os.path.join(ocd_dir, "openocd"), "-s", os.path.join(ocd_dir, "scripts"),
         "-f", "interface/cmsis-dap.cfg", "-f", f"target/{chip}.cfg",
         "-c", "adapter speed 5000", "-c", "gdb_port disabled", "-c", "telnet_port disabled",
         "-c", f"tcl_port {TCL_PORT}", "-c", "init"],
        stdout=open(log_path, "w"), stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    try:
        for _ in range(60):
            if ocd.poll() is not None:
                sys.exit(f"OpenOCD stopped; is the probe plugged in? See {log_path}")
            if port_open(TCL_PORT):
                break
            time.sleep(0.25)
        if not attach(RAM_SIZE[chip]):
            sys.exit("No console found on the Pico: is the box on, and its firmware built with RTT?")
        threading.Thread(target=keep_reading, args=(log_path,), daemon=True).start()

        print("Console through the Debug Probe. Type 'help'; Ctrl-C quits.", flush=True)
        box = socket.create_connection(("127.0.0.1", RTT_PORT))
        while True:
            ready, _, _ = select.select([box, sys.stdin], [], [])
            if box in ready:
                data = box.recv(4096)
                if not data:
                    break
                sys.stdout.write(data.replace(b"\r", b"").decode(errors="replace"))
                sys.stdout.flush()
            if sys.stdin in ready:
                line = sys.stdin.readline()
                if not line:
                    break
                box.sendall(line.rstrip("\r\n").encode() + b"\n")
    except KeyboardInterrupt:
        print()
    finally:
        ocd.terminate()


if __name__ == "__main__":
    main()
