#!/usr/bin/env python3
"""A FujiNet for a gate: FujiNet-PC and the NetSIO hub, started for the
run and stopped after it (docs/fujinet-plan.md, step 1's rig).

    with FujiRig() as rig:
        launch(..., extra_args=rig.altirra_args())
        ... rig.sd is the FujiNet's SD folder, Host 1 ...
        ... rig.config() is its fnconfig.ini as it stands ...

Each run gets a fresh copy of the fixture folder and a fresh config, in
a folder of its own, so that what a gate mounts or writes is gone
afterwards: the FujiNet saves every mount to its config, and a disk
mounted read-write can be written to.

    FUJINET_BIN  FujiNet-PC, built for the Atari (default
                 ~/dev/fujinet-run/fujinet)
    FUJINET_SD   the fixture folder copied for Host 1 (default
                 ~/dev/fujinet-run/SD)
    NETSIO_HUB   the folder holding netsiohub, fujinet-emulator-bridge's
                 fujinet-bridge
    NETSIO_DEV   Altirra's netsio.atdevice

A gate with a rig runs at the Atari's own speed even in a warp suite:
the FujiNet answers in real time (__enter__).

The hub has fixed ports (UDP 9997, TCP 9996), so one rig runs at a time;
a hub already running is refused rather than shared.  FujiNet-PC exits
with 75 when it wants restarting (its own run-fujinet loops), so it is
run in a loop here too.
"""
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

STUFF = "/run/media/jfergus/Stuff/claude-scratch/gem4xe/fujinet/fujinet-emulator-bridge"
BIN = os.path.expanduser(os.environ.get("FUJINET_BIN", "~/dev/fujinet-run/fujinet"))
SD = os.path.expanduser(os.environ.get("FUJINET_SD", "~/dev/fujinet-run/SD"))
HUB = os.environ.get("NETSIO_HUB", os.path.join(STUFF, "fujinet-bridge"))
NETSIO = os.environ.get("NETSIO_DEV", os.path.join(STUFF, "altirra-custom-device",
                                                    "netsio.atdevice"))
READY = "### NetSIO initialized ###"

CONFIG = """[General]
devicename=gem4xe-test
configenabled=1
boot_mode=0
status_wait_enabled=1
printer_enabled=0

[WiFi]
enabled=1

[Network]
sntpserver=

[Host1]
type=SD
name=SD

[BOIP]
enabled=1
host=localhost
"""


def _port_busy(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        s.bind(("127.0.0.1", port))
        return False
    except OSError:
        return True
    finally:
        s.close()


class FujiRig:
    def __init__(self, sd=SD, keep=False):
        self.src = sd
        self.keep = keep
        self.work = None
        self.hub = None
        self.fn = None
        self.stopping = False
        self.starts = 0

    def altirra_args(self):
        return ["--adddevice", f"custom,path={NETSIO}"]

    def config(self):
        with open(os.path.join(self.work, "fnconfig.ini")) as f:
            return f.read()

    def _log(self, name):
        return os.path.join(self.work, name)

    def _fujinet_loop(self):
        while not self.stopping:
            with open(self._log("fn.log"), "a") as log:
                self.fn = subprocess.Popen(
                    [BIN, "-u", "http://127.0.0.1:18066",
                     "-c", os.path.join(self.work, "fnconfig.ini"), "-s", self.sd],
                    cwd=self.work, stdout=log, stderr=subprocess.STDOUT,
                    stdin=subprocess.DEVNULL)
                self.starts += 1
                self.fn.wait()
            if not self.stopping:
                time.sleep(0.2)

    def __enter__(self):
        # NOT IN WARP: the FujiNet and the hub answer in real time, and an
        # Atari running unthrottled (a warp suite, GEM4XE_WARP=1) waits out
        # its SIO timeouts before the answer comes -- the 6502's first
        # frame got none, "No FujiNet answered".  The launcher reads this
        # when it starts the emulator, after the rig is up.
        os.environ["GEM4XE_WARP"] = "0"
        for f, what in ((BIN, "FujiNet-PC"), (os.path.join(HUB, "netsiohub"), "netsiohub"),
                        (NETSIO, "netsio.atdevice"), (self.src, "the fixture folder")):
            if not os.path.exists(f):
                raise RuntimeError(f"no {what} at {f}")
        if _port_busy(9996):
            raise RuntimeError("TCP 9996 is taken: a NetSIO hub is running already")
        self.work = tempfile.mkdtemp(prefix="fujirig-")
        self.sd = os.path.join(self.work, "SD")
        shutil.copytree(self.src, self.sd)
        with open(os.path.join(self.work, "fnconfig.ini"), "w") as f:
            f.write(CONFIG)
        with open(self._log("hub.log"), "w") as log:
            self.hub = subprocess.Popen([sys.executable, "-m", "netsiohub"], cwd=HUB,
                                        stdout=log, stderr=subprocess.STDOUT,
                                        stdin=subprocess.DEVNULL)
        for _ in range(100):
            if _port_busy(9996):
                break
            time.sleep(0.1)
        else:
            self.__exit__(None, None, None)
            raise RuntimeError("the NetSIO hub did not come up")
        self.thread = threading.Thread(target=self._fujinet_loop, daemon=True)
        self.thread.start()
        for _ in range(200):
            try:
                with open(self._log("fn.log"), errors="replace") as f:
                    if READY in f.read():
                        return self
            except OSError:
                pass
            time.sleep(0.1)
        self.__exit__(None, None, None)
        raise RuntimeError("FujiNet-PC did not reach the hub")

    def __exit__(self, *exc):
        self.stopping = True
        for p in (self.fn, self.hub):
            if p and p.poll() is None:
                p.terminate()
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()
        if getattr(self, "thread", None):
            self.thread.join(10)
        if self.work and not self.keep:
            shutil.rmtree(self.work, ignore_errors=True)
        return False


if __name__ == "__main__":
    with FujiRig(keep=True) as rig:
        print(f"rig up in {rig.work}; Ctrl-C stops it")
        try:
            while True:
                time.sleep(1)
        except KeyboardInterrupt:
            pass
