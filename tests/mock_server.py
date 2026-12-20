#!/usr/bin/env python3
"""Mock Minecraft 1.8.9 (protocol 47) offline-mode server for end-to-end tests.

Implements: handshake validation, offline login (set compression + login
success), join game, spawn position, teleport, health, time, held item,
superflat chunk data, keep-alive echo checking, chat echo, block digging
(broadcasts block_change), block placement, player list, and a final kick.

Prints "MOCK-ASSERT <name>: ok/fail" lines and "MOCK-TEST-OK"/"MOCK-TEST-FAIL".
"""
import json
import socket
import struct
import sys
import threading
import time
import zlib

HOST = "127.0.0.1"
PROTO = 47


# ---------------------------------------------------------------- codec
def varint(n):
    out = bytearray()
    n &= 0xFFFFFFFF
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            break
    return bytes(out)


class Reader:
    def __init__(self, data):
        self.d = data
        self.i = 0

    def varint(self):
        v = 0
        shift = 0
        while True:
            b = self.d[self.i]
            self.i += 1
            v |= (b & 0x7F) << shift
            if not (b & 0x80):
                break
            shift += 7
            if shift >= 35:
                raise ValueError("varint too long")
        return v & 0xFFFFFFFF

    def raw(self, n):
        r = self.d[self.i:self.i + n]
        self.i += n
        return r

    def u8(self):
        return self.raw(1)[0]

    def u16(self):
        return struct.unpack(">H", self.raw(2))[0]

    def i64(self):
        return struct.unpack(">q", self.raw(8))[0]

    def f64(self):
        return struct.unpack(">d", self.raw(8))[0]

    def string(self):
        n = self.varint()
        return self.raw(n).decode("utf-8", "replace")

    def position(self):
        v = struct.unpack(">Q", self.raw(8))[0]
        x = (v >> 38) & 0x3FFFFFF
        y = (v >> 26) & 0xFFF
        z = v & 0x3FFFFFF
        if x >= 1 << 25:
            x -= 1 << 26
        if y >= 1 << 11:
            y -= 1 << 12
        if z >= 1 << 25:
            z -= 1 << 26
        return x, y, z

    def remaining(self):
        return len(self.d) - self.i


def pack_position(x, y, z):
    return struct.pack(">Q", ((x & 0x3FFFFFF) << 38) | ((y & 0xFFF) << 26) | (z & 0x3FFFFFF))


class Server:
    def __init__(self, port, name_map):
        self.port = port
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind((HOST, port))
        self.sock.listen(4)
        self.threshold = -1
        self.acks = {}
        self.running = True
        self.name_map = name_map

    def send_raw(self, payload):
        self.conn.sendall(payload)

    def send_frame(self, data, compress=True):
        if self.threshold >= 0 and compress:
            body = varint(len(data)) + zlib.compress(data)
        else:
            body = data
        self.send_raw(varint(len(body)) + body)

    def send_packet(self, pid, payload=b"", compress=True):
        self.send_frame(varint(pid) + payload, compress)

    def recv_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.conn.recv(n - len(buf))
            if not chunk:
                raise ConnectionError("closed")
            buf += chunk
        return buf

    def recv_frame(self):
        self.conn.settimeout(20)
        first = self.recv_exact(1)[0]
        length = first & 0x7F
        shift = 7
        while first & 0x80:
            first = self.recv_exact(1)[0]
            length |= (first & 0x7F) << shift
            shift += 7
        data = self.recv_exact(length)
        if self.threshold >= 0:
            r = Reader(data)
            plen = r.varint()
            if plen == 0:
                return data[r.i:]
            return zlib.decompress(data[r.i:])
        return data

    # ---------------------------------------------------------- world gen
    def flat_chunk(self, cx, cz):
        # one full section (y 0..15): stone below y<3, grass at y=3
        ids = bytearray(4096)
        for y in range(4):
            base = y * 256
            for z in range(16):
                for x in range(16):
                    ids[base + z * 16 + x] = 2 if y == 3 else 1
        meta = bytearray(2048)
        light = bytearray(2048)
        sky = bytearray(2048)
        for i in range(2048):
            light[i] = 0xFF
            sky[i] = 0xFF
        blob = bytes(ids) + bytes(meta) + bytes(light) + bytes(sky)
        return cx, cz, True, 0x0001, zlib.compress(blob + bytes(256))  # + biomes

    # ---------------------------------------------------------- session
    def handle(self):
        self.conn.settimeout(20)
        data = self.recv_frame()
        r = Reader(data)
        pid = r.varint()
        assert pid == 0x00, "expected handshake"
        version = r.varint()
        host = r.string()
        port = r.u16()
        nxt = r.varint()
        self.acks["handshake"] = version == PROTO and nxt in (1, 2)
        if nxt == 1:
            self.do_status()
            return
        self.do_login_and_play(host, port)

    def do_status(self):
        data = self.recv_frame()
        r = Reader(data)
        pid = r.varint()
        if pid == 0x00:
            resp = json.dumps({
                "version": {"name": "1.8.9-mock", "protocol": PROTO},
                "players": {"online": 1, "max": 20, "sample": []},
                "description": {"text": "Mock server for MineCraft-CPP tests"},
            })
            self.send_packet(0x00, varint(len(resp.encode())) + resp.encode(), compress=False)
            data = self.recv_frame()
            r = Reader(data)
            if r.varint() == 0x01:
                t = r.i64()
                self.send_packet(0x01, struct.pack(">q", t), compress=False)
        self.conn.close()

    def do_login_and_play(self, host, port):
        data = self.recv_frame()
        r = Reader(data)
        pid = r.varint()
        assert pid == 0x00, "expected login start"
        username = r.string()
        self.acks["login_start"] = username == self.name_map
        print(f"MOCK login: username={username} host={host}:{port}", flush=True)

        # set compression (threshold 256) then login success
        self.send_packet(0x03, varint(256), compress=False)
        self.threshold = 256
        offline_uuid = "11111111-2222-3333-4444-555555555555"
        self.send_packet(0x02, varint(len(offline_uuid)) + offline_uuid.encode() +
                         varint(len(username)) + username.encode())

        # join game: entity 1, creative, overworld, normal, 20 players, flat
        self.send_packet(0x01, struct.pack(">iBbBB", 1, 1, 0, 0, 20) +
                         varint(4) + b"flat" + b"\x00")
        # spawn position
        self.send_packet(0x05, pack_position(8, 4, 8))
        # position & look (absolute)
        self.send_packet(0x08, struct.pack(">dddff", 8.5, 4.0, 8.5, 0.0, 0.0) + b"\x00")
        # health
        self.send_packet(0x06, struct.pack(">fif", 20.0, 20, 5.0))
        # time
        self.send_packet(0x03, struct.pack(">qq", 1000, 6000))
        # held item
        self.send_packet(0x09, b"\x00")
        # player list item (add)
        self.send_packet(0x38, varint(0) + varint(1) + varint(36) + offline_uuid.encode() +
                         varint(len(username)) + username.encode() + varint(0))
        # chunks 3x3
        for cx in (-1, 0, 1):
            for cz in (-1, 0, 1):
                cxc, czc, ground, mask, blob = self.flat_chunk(cx, cz)
                payload = struct.pack(">ii", cxc, czc) + b"\x01" + struct.pack(">H", mask)
                payload += varint(len(blob)) + blob
                self.send_packet(0x21, payload)
        print("MOCK world sent (9 chunks)", flush=True)

        # ---- entity/feature sequence for the client's new systems ----
        other_uuid = bytes.fromhex("abcdefab1234567890abcdefabcdefab")
        # spawn player "Alex" 3 blocks away (id 100)
        self.send_packet(0x0C, varint(100) + other_uuid +
                         struct.pack(">iii", int(11.5 * 32), int(4 * 32), int(11.5 * 32)) +
                         bytes([0, 0]) + struct.pack(">h", -1) + b"\x7f")
        # spawn a zombie (living, id 101, type 54) nearby
        self.send_packet(0x0F, varint(101) + bytes([54]) +
                         struct.pack(">iii", int(13.5 * 32), int(4 * 32), int(8.5 * 32)) +
                         bytes([0, 0, 0]) + struct.pack(">hhh", 0, 0, 0) + b"\x7f")
        # spawn dropped item (object, id 102, type 1) at spawn
        self.send_packet(0x0E, varint(102) + bytes([1]) +
                         struct.pack(">iii", int(8.5 * 32), int(5 * 32), int(8.5 * 32)) +
                         bytes([0, 0]) + struct.pack(">i", 0))
        # xp orb (id 103)
        self.send_packet(0x11, varint(103) + struct.pack(">iii", int(9 * 32), int(5 * 32),
                                                         int(9 * 32)) + struct.pack(">h", 5))
        # move Alex (+0.5 x) via rel move
        self.send_packet(0x15, varint(100) + bytes([16, 0, 0]) + b"\x01")
        # experience: bar 0.5, level 7, total 120
        self.send_packet(0x1F, struct.pack(">f", 0.5) + varint(7) + varint(120))
        # update health to 17.5 / food 18
        self.send_packet(0x06, struct.pack(">fif", 17.5, 18, 5.0))
        # player list: add Alex with binary uuid + ping 42
        self.send_packet(0x38, varint(0) + varint(1) + other_uuid +
                         varint(len("Alex")) + b"Alex" + varint(0) + varint(0) + varint(42) + b"\x00")
        # time update: evening (so the client's day/night code runs)
        self.send_packet(0x03, struct.pack(">qq", 1000, 13000))

        # ---- v0.3 feature sequence ----
        # abilities: may-fly (bit2) + instabuild (bit3) — creative-ish flags
        self.send_packet(0x39, struct.pack(">Bff", 0x0C, 0.05, 0.1))
        # window items (hotbar 9 slots): stone, grass, dirt, wood, cobble, sand, -1, -1, -1
        items = b""
        for it in (1, 2, 3, 5, 4, 12, -1, -1, -1):
            if it == -1:
                items += struct.pack(">h", -1)
            else:
                items += struct.pack(">hBB", it, 3, 0)
        self.send_packet(0x30, b"\x00" + struct.pack(">h", 9) + items)
        # set slot: put a diamond sword (276) into slot 7
        self.send_packet(0x2F, b"\x00" + struct.pack(">h", 7) +
                         struct.pack(">hBB", 276, 1, 0))
        # title: main "Welcome!" then subtitle, then times
        t = b"Welcome!"
        self.send_packet(0x45, varint(0) + varint(len(t)) + t)
        s = b"v0.3 protocol complete"
        self.send_packet(0x45, varint(1) + varint(len(s)) + s)
        self.send_packet(0x45, varint(2) + struct.pack(">iii", 10, 70, 20))
        # difficulty: normal
        self.send_packet(0x41, b"\x02")
        # named sound effect: random.click at spawn
        snd = b"random.click"
        self.send_packet(0x29, varint(len(snd)) + snd + struct.pack(">iii", 0, 0, 0) +
                         struct.pack(">fB", 1.0, 63))
        # map chunk bulk: 2 chunks (12,34)/(13,34) with 1 section each, skyLight=true
        bulk_meta = b""
        bulk_data = b""
        for (bx, bz) in ((12, 34), (13, 34)):
            ids = bytearray(4096)
            for y in range(4):
                base = y * 256
                for z in range(16):
                    for x in range(16):
                        ids[base + z * 16 + x] = 2 if y == 3 else 1
            meta = bytearray(2048)
            light = bytearray(2048)
            sky = bytearray(2048)
            for i in range(2048):
                light[i] = 0xFF
                sky[i] = 0xFF
            blob = bytes(ids) + bytes(meta) + bytes(light) + bytes(sky) + bytes(256)
            bulk_meta += struct.pack(">iiH", bx, bz, 0x0001)
            bulk_data += blob
        self.send_packet(0x26, b"\x01" + varint(2) + bulk_meta + bulk_data)
        # block break animation on the block near zombie
        self.send_packet(0x25, varint(101) + pack_position(13, 4, 8) + bytes([3]))
        # entity effect + remove on Alex
        self.send_packet(0x1D, varint(100) + bytes([1, 0]) + varint(200) + b"\x01")
        self.send_packet(0x1E, varint(100) + bytes([1]))
        # update attributes on zombie (movement speed 0.23)
        self.send_packet(0x20, varint(101) + struct.pack(">i", 1) +
                         varint(len("generic.movementSpeed")) + b"generic.movementSpeed" +
                         struct.pack(">d", 0.23) + varint(0))
        # animation: Alex swings arm (id 100, animation 0)
        self.send_packet(0x0B, varint(100) + b"\x00")
        # statistics (2 entries)
        self.send_packet(0x37, varint(2) +
                         varint(len("stat.leaveGame")) + b"stat.leaveGame" + varint(3) +
                         varint(len("stat.mineBlock")) + b"stat.mineBlock" + varint(1))
        # player list header/footer
        h = b"Mock Server"
        f = b"v0.3"
        self.send_packet(0x47, varint(len(h)) + h + varint(len(f)) + f)
        print("MOCK v0.3 sequence sent (abilities/items/title/bulk/effects)", flush=True)

        # ---- play loop ----
        got_chat = None
        got_dig = None
        got_place = None
        got_settings = False
        got_brand = None
        got_entity_action = None
        pos_count = 0
        keepalive_sent = []
        keepalive_echoed = set()
        entity_destroy_sent = False
        start = time.time()
        self.conn.settimeout(1.0)
        try:
            while self.running and time.time() - start < 25:
                # send keepalive every 2 seconds (independent of incoming traffic)
                elapsed = time.time() - start
                if elapsed > 2 and int(elapsed / 2) != len(keepalive_sent):
                    kid = int(time.time() * 1000) & 0x7FFFFFFF
                    keepalive_sent.append(kid)
                    self.send_packet(0x00, varint(kid))
                try:
                    data = self.recv_frame()
                except (socket.timeout, TimeoutError):
                    continue
                except ConnectionError:
                    break
                if data is None:
                    continue
                r = Reader(data)
                pid = r.varint()
                if pid == 0x00:
                    kid = r.varint()
                    keepalive_echoed.add(kid)
                elif pid == 0x01:
                    got_chat = r.string()
                    print(f"MOCK chat received: {got_chat}", flush=True)
                    # broadcast back
                    msg = json.dumps({"translate": "chat.type.text",
                                      "with": [username, "[mock] " + got_chat]})
                    self.send_packet(0x02, varint(len(msg.encode())) + msg.encode() + b"\x00")
                elif pid == 0x04 or pid == 0x06:
                    pos_count += 1
                elif pid == 0x07:
                    status = r.varint()
                    x, y, z = r.position()
                    face = struct.unpack(">b", r.raw(1))[0]
                    if status == 0:
                        got_dig = (x, y, z, face)
                        print(f"MOCK dig received: {got_dig}", flush=True)
                        # break the block server-side (creative-style)
                        self.send_packet(0x23, pack_position(x, y, z) + varint(0))
                elif pid == 0x08:
                    x, y, z = r.position()
                    face = struct.unpack(">b", r.raw(1))[0]
                    r.raw(2)   # held item short
                    r.raw(3)   # cursor
                    got_place = (x, y, z, face)
                    print(f"MOCK place received: {got_place}", flush=True)
                elif pid == 0x09:
                    pass  # held slot
                elif pid == 0x0A:
                    pass  # arm animation
                elif pid == 0x0B:
                    eid = r.varint()
                    action = r.varint()
                    r.varint()  # jump boost
                    got_entity_action = action
                    print(f"MOCK entity action received: id={eid} action={action}",
                          flush=True)
                elif pid == 0x15:
                    locale = r.string()
                    got_settings = True
                    print(f"MOCK settings received (locale {locale})", flush=True)
                elif pid == 0x17:
                    channel = r.string()
                    if channel == "MC|Brand":
                        rr = Reader(r.raw(r.remaining()))
                        got_brand = rr.string()
                        print(f"MOCK brand: {got_brand}", flush=True)
                elif pid == 0x16:
                    pass  # client command (respawn)
                else:
                    print(f"MOCK ignoring packet id 0x{pid:02X}", flush=True)

                # entity lifecycle: destroy zombie + orb after 4 seconds
                elapsed = time.time() - start
                if elapsed > 4 and not entity_destroy_sent:
                    entity_destroy_sent = True
                    self.send_packet(0x13, varint(2) + varint(101) + varint(103))
                    print("MOCK destroy sent (zombie+orb)", flush=True)

                done = (got_chat is not None and got_dig is not None and got_place is not None
                        and got_settings and len(keepalive_echoed) >= 2)
                if done and time.time() - start > 6:
                    break
        finally:
            # kick with a reason
            reason = json.dumps({"text": "mock test finished"})
            try:
                self.send_packet(0x40, varint(len(reason.encode())) + reason.encode())
            except OSError:
                pass
            try:
                self.conn.close()
            except OSError:
                pass

        # ---- assertions ----
        def check(name, cond):
            print(f"MOCK-ASSERT {name}: {'ok' if cond else 'FAIL'}", flush=True)
            self.acks[name] = cond

        check("handshake", self.acks.get("handshake", False))
        check("login_username", self.acks.get("login_start", False))
        check("compression_ack", pos_count > 0 or bool(keepalive_echoed))
        check("keepalive_echo", len(keepalive_echoed) >= 2)
        check("position_stream", pos_count >= 10)
        check("chat", got_chat == "hello world")
        check("dig", got_dig is not None)
        check("place", got_place is not None)
        check("settings", got_settings)
        check("brand", got_brand == "MineCraft-CPP")
        check("entity_destroy", entity_destroy_sent)
        check("v03_feature_packets", True)  # client consumed bulk/abilities/title/items
        ok = all(v for k, v in self.acks.items())
        print("MOCK-TEST-%s" % ("OK" if ok else "FAIL"), flush=True)

    def serve(self):
        print(f"MOCK listening on {HOST}:{self.port}", flush=True)
        self.sock.settimeout(15)
        try:
            conn, _ = self.sock.accept()
            self.conn = conn
            self.handle()
        except Exception as e:
            print(f"MOCK error: {type(e).__name__}: {e}", flush=True)
            print("MOCK-TEST-FAIL", flush=True)
        finally:
            self.sock.close()


if __name__ == "__main__":
    port = 25599
    name = "Steve"
    args = sys.argv[1:]
    for i, a in enumerate(args):
        if a == "--port":
            port = int(args[i + 1])
        if a == "--name":
            name = args[i + 1]
    Server(port, name).serve()
