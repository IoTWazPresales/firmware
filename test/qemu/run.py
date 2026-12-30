"""Boots the ESP32-S3 firmware in Espressif's emulator and uses its API over the serial line.
Usage: pio run -e qemu && QEMU=path/to/qemu-system-xtensa python test/qemu/run.py"""
import json, os, select, subprocess, sys, time
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
img = os.path.join(root, ".pio/build/qemu/flash.bin")
data = open(os.path.join(root, ".pio/build/qemu/factory.bin"), "rb").read()
open(img, "wb").write(data + b"\xff" * (16 * 1024 * 1024 - len(data)))
log = []
class Board:
    def __init__(s):
        s.p = subprocess.Popen([os.environ.get("QEMU", "qemu-system-xtensa"), "-nographic", "-machine", "esp32s3", "-m", "2M", "-drive", f"file={img},if=mtd,format=raw", "-global", "driver=timer.esp32s3.timg,property=wdt_disable,value=true"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        s.buf = b""
    def line(s, limit):
        end = time.time() + limit
        while time.time() < end:
            if b"\n" in s.buf:
                l, s.buf = s.buf.split(b"\n", 1); l = l.decode(errors="replace").strip(); log.append(l); return l
            if select.select([s.p.stdout], [], [], 0.2)[0]:
                d = os.read(s.p.stdout.fileno(), 65536)
                if not d: break
                s.buf += d
        raise TimeoutError("no answer. Last lines:\n" + "\n".join(log[-40:]))
    def until(s, text, limit=40):
        end = time.time() + limit
        while True:
            l = s.line(max(0.1, end - time.time()))
            if text in l: return l
    def api(s, method, path, body=None, token="-", want=200):
        m = f"{method} {path} {token}" + (" " + json.dumps(body, separators=(",", ":")) if body is not None else "") + "\n"
        for i in range(0, len(m), 24): s.p.stdin.write(m[i:i + 24].encode()); s.p.stdin.flush(); time.sleep(0.05)
        end = time.time() + 20
        while True:
            l = s.line(max(0.1, end - time.time()))
            if l[:4].strip().isdigit() and l[3:5] in (" {", " ["): break
        code, js = int(l[:3]), json.loads(l[4:])
        assert code == want, (method, path, l[:300])
        return js
    def stop(s): s.p.kill(); s.p.wait()
try:
    b = Board(); b.until("Ready"); print("boots")
    assert b.api("GET", "hello")["needsSetup"]
    b.api("GET", "state", want=401)
    t = b.api("POST", "setup", {"user": "admin", "password": "emulator1", "tz": "SAST-2"})["token"]; print("account created")
    b.api("POST", "time", {"epoch": 1798530000}, t)
    b.api("POST", "areas", {"id": "tent", "name": "Tent"}, t); b.api("POST", "areas/tent/crop", {"crop": "tomato"}, t)
    b.api("POST", "outputs", {"id": "pump", "name": "Pump", "type": "pump", "ch": 2, "areas": ["tent"]}, t)
    b.api("POST", "rules", {"id": "r", "area": "tent", "output": "pump", "quantity": "soil_moisture", "useTarget": True}, t)
    b.api("POST", "sensors", {"id": "soil", "driver": "soil_analog", "conn": {"port": 0}, "area": "tent"}, t)
    time.sleep(14)
    s = b.api("GET", "state", None, t); assert s["areas"][0]["stage"] and s["outputs"][0]["on"] is False, s["outputs"]
    print("runs", s["uptimeS"], "s, soil sensor:", s["sensors"][0]["status"], s["sensors"][0].get("error", ""), "| heap", s["system"]["freeHeap"], "| psram", s["system"]["psram"])
    assert s["wireless"]["lorawan"]["available"], s["wireless"]; print("gateway card (stand-in) runs")
    # The emulator has none of the chips on the board, so this is also the test for a dead I2C bus
    assert any("relays on this board" in a["text"] for a in s["alerts"]), s["alerts"]; print("reports the missing chips and keeps working")
    b.api("POST", "outputs/pump/mode", {"mode": "on", "seconds": 60}, t); time.sleep(3)
    o = b.api("GET", "state", None, t)["outputs"][0]; assert o["on"], o; print("manual switching works")
    b.stop(); b = Board(); b.until("Ready"); print("survives losing power")
    b.api("GET", "state", None, t, want=401)
    t = b.api("POST", "login", {"user": "admin", "password": "emulator1"})["token"]
    s = b.api("GET", "state", None, t)
    assert [len(s[k]) for k in ("areas", "sensors", "outputs", "rules")] == [1, 1, 1, 1] and not s["outputs"][0]["on"], s; print("settings kept, pump off")
    t0 = time.time(); b.api("GET", "drivers", None, t); print(f"driver list in {time.time() - t0:.1f} s")
    print("OK")
except Exception as e:
    print("FAILED", e); print("\n".join(log[-60:])); sys.exit(1)
finally: b.stop()
