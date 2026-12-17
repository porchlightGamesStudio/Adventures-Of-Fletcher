"""Run a ROM in mGBA and take screenshots without looking at the screen.

mGBA starts with its GDB stub (-g). This script talks the GDB remote protocol to it: it lets the game run,
stops it at each shot time, reads the palette, VRAM, OAM and display registers, and draws the frame itself
(mode 0 regular backgrounds and regular sprites, which is all Butano uses here). It works while the
laptop's display is off or locked, where window captures come out white.

Usage: python tools/gba_snap.py ROM --at 5 10 15 --name opening [--sheet]
       writes preview/<name>-<seconds>.png (240x160, scaled 2x) and with --sheet preview/<name>_sheet.png
"""
import argparse
import socket
import subprocess
import time
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent.parent
MGBA = r"C:\Program Files\mGBA\mGBA.exe"
PORT = 2345


class Stub:
    def __init__(self):
        for _ in range(100):
            try:
                self.s = socket.create_connection(("127.0.0.1", PORT), timeout=2)
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise SystemExit("could not connect to mGBA's GDB stub")
        self.s.settimeout(10)
        self.buf = b""

    def _read_packet(self):
        while True:
            i = self.buf.find(b"$")
            j = self.buf.find(b"#", i + 1) if i >= 0 else -1
            if i >= 0 and j >= 0 and len(self.buf) >= j + 3:
                body = self.buf[i + 1:j]
                self.buf = self.buf[j + 3:]
                self.s.sendall(b"+")
                return body
            self.buf += self.s.recv(65536)

    def cmd(self, body, reply=True):
        data = body.encode()
        pkt = b"$" + data + b"#" + ("%02x" % (sum(data) & 0xFF)).encode()
        self.s.sendall(pkt)
        return self._read_packet() if reply else None

    def interrupt(self):
        self.s.sendall(b"\x03")
        return self._read_packet()

    def read(self, addr, size):
        out = bytearray()
        while size:
            n = min(size, 0x100)
            r = self.cmd(f"m{addr:x},{n:x}")
            if r.startswith(b"E"):
                raise RuntimeError(f"read {addr:x}: {r}")
            out += bytes.fromhex(r.decode())
            addr += n
            size -= n
        return bytes(out)


def bgs_data_buffer(elf):
    """Address of Butano's bgs_manager data (it holds a RAM copy of the BG registers)."""
    if not elf.exists():
        elf = HERE / "Adventures_Of_Fletcher.elf"
    nm = "C:/msys64/opt/devkitpro/devkitARM/bin/arm-none-eabi-nm.exe"
    out = subprocess.run([nm, "-C", str(elf)], capture_output=True, text=True).stdout
    for line in out.splitlines():
        if "bgs_manager" in line and "data_buffer" in line:
            return int(line.split()[0], 16)
    return None


def symbol(elf, name):
    """a global's address, from the .elf"""
    nm = "C:/msys64/opt/devkitpro/devkitARM/bin/arm-none-eabi-nm.exe"
    out = subprocess.run([nm, str(elf)], capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2] == name:
            return int(parts[0], 16)
    return None


def color(c):
    r, g, b = c & 31, (c >> 5) & 31, (c >> 10) & 31
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


def render(io, pal, vram, oam):
    reg = lambda o: io[o] | (io[o + 1] << 8)
    dispcnt = reg(0)
    pal16 = np.frombuffer(pal, "<u2")
    rgb = np.array([color(int(c)) for c in pal16], np.uint8)
    W, H = 240, 160
    # layers: list of (priority, order, rgb image, mask)
    out = np.zeros((H, W, 3), np.uint8)
    out[:] = rgb[0]
    if dispcnt & 0x80:   # forced blank
        out[:] = 255
        return out
    layers = []
    mode = dispcnt & 7
    if mode == 3:   # Butano's error screen (an assert): a 240x160 bitmap
        px = np.frombuffer(bytes(vram[:240 * 160 * 2]), "<u2").reshape(160, 240)
        return np.stack([((px >> s_) & 31) * 255 // 31 for s_ in (0, 5, 10)], -1).astype(np.uint8)
    for bg in range(4):
        if not (dispcnt >> (8 + bg)) & 1 or mode != 0:
            continue
        cnt = reg(8 + bg * 2)
        hofs, vofs = reg(0x10 + bg * 4) & 511, reg(0x12 + bg * 4) & 511
        prio = cnt & 3
        cbase = ((cnt >> 2) & 3) * 0x4000
        bpp8 = (cnt >> 7) & 1
        sbase = ((cnt >> 8) & 31) * 0x800
        size = (cnt >> 14) & 3
        mw, mh = (256, 512, 256, 512)[size], (256, 256, 512, 512)[size]
        ys = (np.arange(H) + vofs) % mh
        xs = (np.arange(W) + hofs) % mw
        img = np.zeros((H, W, 3), np.uint8)
        mask = np.zeros((H, W), bool)
        for y in range(H):
            my = ys[y]
            for x in range(W):
                mx = xs[x]
                blk = (mx // 256) + (my // 256) * (2 if mw == 512 else 1)
                e_addr = sbase + blk * 0x800 + ((my % 256) // 8) * 64 + ((mx % 256) // 8) * 2
                e = vram[e_addr] | (vram[e_addr + 1] << 8)
                tile = e & 0x3FF
                px_, py_ = mx % 8, my % 8
                if e & 0x400:
                    px_ = 7 - px_
                if e & 0x800:
                    py_ = 7 - py_
                if bpp8:
                    a = cbase + tile * 64 + py_ * 8 + px_
                    v = vram[a] if a < 0x10000 else 0
                    if v:
                        img[y, x] = rgb[v]
                        mask[y, x] = True
                else:
                    a = cbase + tile * 32 + py_ * 4 + px_ // 2
                    v = (vram[a] >> ((px_ & 1) * 4)) & 15 if a < 0x10000 else 0
                    if v:
                        img[y, x] = rgb[(e >> 12) * 16 + v]
                        mask[y, x] = True
        layers.append((prio, 1, bg, img, mask))
    if dispcnt & 0x1000:
        sizes = {(0, 0): (8, 8), (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
                 (1, 0): (16, 8), (1, 1): (32, 8), (1, 2): (32, 16), (1, 3): (64, 32),
                 (2, 0): (8, 16), (2, 1): (8, 32), (2, 2): (16, 32), (2, 3): (32, 64)}
        one_d = dispcnt & 0x40
        sprite_layers = {p: (np.zeros((H, W, 3), np.uint8), np.zeros((H, W), bool), np.zeros((H, W), bool)) for p in range(4)}
        for i in range(127, -1, -1):   # lower index on top: draw high indexes first
            a0 = oam[i * 8] | (oam[i * 8 + 1] << 8)
            a1 = oam[i * 8 + 2] | (oam[i * 8 + 3] << 8)
            a2 = oam[i * 8 + 4] | (oam[i * 8 + 5] << 8)
            affine = a0 & 0x100
            if not affine and a0 & 0x200:
                continue   # hidden
            shape, sz = (a0 >> 14) & 3, (a1 >> 14) & 3
            if shape == 3:
                continue
            w, h = sizes[(shape, sz)]
            y0, x0 = a0 & 255, a1 & 511
            if y0 >= 160:
                y0 -= 256
            if x0 >= 240:
                x0 -= 512
            bpp8 = (a0 >> 13) & 1
            hf, vf = (not affine) and (a1 >> 12) & 1, (not affine) and (a1 >> 13) & 1
            tile0, prio, palb = a2 & 0x3FF, (a2 >> 10) & 3, (a2 >> 12) & 15
            img, mask, semi = sprite_layers[prio]
            is_semi = ((a0 >> 10) & 3) == 1
            if affine:
                m = (a1 >> 9) & 31
                pa, pb, pc, pd = (int.from_bytes(oam[(m * 4 + k) * 8 + 6:(m * 4 + k) * 8 + 8], "little", signed=True) for k in range(4))
                bw, bh = (w * 2, h * 2) if a0 & 0x200 else (w, h)
            else:
                bw, bh = w, h
            for sy in range(bh):
                y = y0 + sy
                if not 0 <= y < H:
                    continue
                for sx in range(bw):
                    x = x0 + sx
                    if not 0 <= x < W:
                        continue
                    if affine:
                        rx, ry = sx - bw // 2, sy - bh // 2
                        tx = ((pa * rx + pb * ry) >> 8) + w // 2
                        ty = ((pc * rx + pd * ry) >> 8) + h // 2
                        if not (0 <= tx < w and 0 <= ty < h):
                            continue
                    else:
                        ty = h - 1 - sy if vf else sy
                        tx = w - 1 - sx if hf else sx
                    tcol, trow = tx // 8, ty // 8
                    if bpp8:
                        t = tile0 + (trow * (w // 8) * 2 + tcol * 2 if one_d else trow * 32 + tcol * 2)
                        a = 0x10000 + t * 32 + (ty % 8) * 8 + tx % 8
                        v = vram[a] if a < 0x18000 else 0
                        c = 256 + v
                    else:
                        t = tile0 + (trow * (w // 8) + tcol if one_d else trow * 32 + tcol)
                        a = 0x10000 + t * 32 + (ty % 8) * 4 + (tx % 8) // 2
                        v = (vram[a] >> (((tx % 8) & 1) * 4)) & 15 if a < 0x18000 else 0
                        c = 256 + palb * 16 + v
                    if v:
                        img[y, x] = rgb[c]
                        mask[y, x] = True
                        semi[y, x] = is_semi
        for p, (img, mask, semi) in sprite_layers.items():
            layers.append((p, 0, 0, img, (mask, semi)))
    # draw back to front: higher priority number first; at equal priority BGs (higher index first) then sprites
    eva, evb = min(16, reg(0x52) & 31), min(16, (reg(0x52) >> 8) & 31)
    for prio, is_bg, idx, img, mask in sorted(layers, key=lambda t: (-t[0], -t[1], -t[2])):
        if isinstance(mask, tuple):   # sprites: semi-transparent ones blend with what's under them (BLDALPHA)
            mask, semi = mask
            solid = mask & ~semi
            out[solid] = img[solid]
            blend = mask & semi
            out[blend] = np.minimum(255, (img[blend].astype(np.int32) * eva + out[blend].astype(np.int32) * evb) // 16).astype(np.uint8)
            continue
        out[mask] = img[mask]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--at", type=float, nargs="+", required=True, help="seconds of game time for each shot")
    ap.add_argument("--name", default="snap")
    ap.add_argument("--sheet", action="store_true")
    ap.add_argument("--elf", help="the ROM's .elf (default: next to the ROM, else Adventures_Of_Fletcher.elf)")
    ap.add_argument("--regs", action="store_true", help="print pc, lr and sp at each shot (for a hang)")
    ap.add_argument("--peek", nargs="+", default=[], help="print these int globals (extern \"C\" symbols) at each shot")
    args = ap.parse_args()

    proc = subprocess.Popen([MGBA, "-g", str(Path(args.rom).resolve())])
    try:
        stub = Stub()
        stub.cmd("?")
        files = []
        t0 = 0.0
        iwram, regs_addr = None, None
        data_buffer = bgs_data_buffer(Path(args.elf or Path(args.rom).with_suffix(".elf")))
        for t in sorted(args.at):
            stub.cmd("c", reply=False)
            time.sleep(max(0.0, t - t0))
            stub.interrupt()
            t0 = t
            if args.regs:
                g = stub.cmd("g").decode()
                r = [int.from_bytes(bytes.fromhex(g[i * 8:i * 8 + 8]), "little") for i in range(16)]
                print(f"t={t:g} pc={r[15]:08x} lr={r[14]:08x} sp={r[13]:08x}")
            for name in args.peek:
                addr = symbol(Path(args.elf or Path(args.rom).with_suffix(".elf")), name)
                v = int.from_bytes(stub.read(addr, 4), "little", signed=True) if addr else None
                print(f"t={t:g} {name}={v}")
            io = bytearray(stub.read(0x04000000, 0x60))
            # BGxHOFS/VOFS are write-only (mGBA's debugger reads give garbage). Butano keeps a copy of
            # BG0CNT..BG3VOFS in RAM (bgs_manager commit_data): find the readable CNTs there.
            if data_buffer:
                iwram = stub.read(data_buffer, 0x1000)
                pos = iwram.find(bytes(io[8:16]))
                regs_addr = data_buffer + pos if pos >= 0 else None
            if regs_addr:
                # the CNTs are readable: take only the scroll offsets from Butano's copy, so a copy found at the
                # wrong place can't change the layers' priorities
                io[0x10:0x20] = stub.read(regs_addr + 8, 0x10)
            pal = stub.read(0x05000000, 0x400)
            vram = stub.read(0x06000000, 0x18000)
            oam = stub.read(0x07000000, 0x400)
            img = Image.fromarray(render(io, pal, vram, oam)).resize((480, 320), Image.NEAREST)
            f = HERE / "preview" / f"{args.name}-{t:g}.png"
            img.save(f)
            files.append(f)
            print("saved", f)
        if args.sheet:
            ims = [Image.open(f) for f in files]
            cols = 4
            rows = (len(ims) + cols - 1) // cols
            sheet = Image.new("RGB", (cols * 240, rows * 160), "white")
            for i, im in enumerate(ims):
                sheet.paste(im.resize((236, 156)), ((i % cols) * 240, (i // cols) * 160))
            sheet.save(HERE / "preview" / f"{args.name}_sheet.png")
            print("saved sheet")
    finally:
        proc.kill()


if __name__ == "__main__":
    main()
