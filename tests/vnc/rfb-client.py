#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""A VNC (RFB 3.8) client for the tests (0.10 step 7): logs in to wayvnc
with VeNCrypt (TLS, then a user name and password: X509Plain or
TLSPlain), or with no security where that is all that is offered; reads
the screen (raw pixels); clicks and types. Prints what it does, one line
each, for the tests to check.

usage: rfb-client.py HOST PORT [--user U --password P] ACTION...
  pixel X Y        the colour at X,Y as RRGGBB
  click X Y        button 1 pressed and let go at X,Y
  type TEXT        each character's key pressed and let go
  key KEYSYM       one key (a keysym number, e.g. 0xff0d for Return)
  wait SECONDS
Exit status: 0 done; 2 refused (the password); 3 no connection.
"""
import socket
import ssl
import struct
import sys
import time


def recv_exact(s, n):
    b = b""
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c:
            raise EOFError("connection closed")
        b += c
    return b


def fail_reason(s):
    try:
        n = struct.unpack(">I", recv_exact(s, 4))[0]
        return recv_exact(s, n).decode(errors="replace")
    except Exception:
        return ""


class Client:
    def __init__(self, host, port, user, password):
        try:
            self.s = socket.create_connection((host, port), timeout=10)
        except OSError as e:
            print("rfb: no connection: %s" % e, flush=True)
            sys.exit(3)
        ver = recv_exact(self.s, 12)
        self.s.sendall(b"RFB 003.008\n")
        n = recv_exact(self.s, 1)[0]
        if n == 0:
            print("rfb: refused: %s" % fail_reason(self.s), flush=True)
            sys.exit(2)
        types = list(recv_exact(self.s, n))
        print("rfb: server %s, security %s" % (ver.decode().strip(), types), flush=True)
        if 19 in types and user is not None:
            self.vencrypt(user, password)
        elif 1 in types and user is None:
            self.s.sendall(bytes([1]))
        else:
            print("rfb: refused: no security this client has (%s)" % types, flush=True)
            sys.exit(2)
        res = struct.unpack(">I", recv_exact(self.s, 4))[0]
        if res != 0:
            print("rfb: refused: %s" % fail_reason(self.s), flush=True)
            sys.exit(2)
        print("rfb: logged in", flush=True)
        self.s.sendall(bytes([1]))  # ClientInit: shared
        w, h = struct.unpack(">HH", recv_exact(self.s, 4))
        recv_exact(self.s, 16)  # (the server's pixel format)
        nl = struct.unpack(">I", recv_exact(self.s, 4))[0]
        name = recv_exact(self.s, nl).decode(errors="replace")
        self.w, self.h = w, h
        print("rfb: screen %dx%d '%s'" % (w, h, name), flush=True)
        # 32 bits per pixel, little endian, true colour: red 16, green 8, blue 0
        self.s.sendall(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
        self.s.sendall(struct.pack(">BxH i", 2, 1, 0))  # SetEncodings: raw only
        self.fb = bytearray(w * h * 4)

    def vencrypt(self, user, password):
        self.s.sendall(bytes([19]))
        major, minor = recv_exact(self.s, 2)
        self.s.sendall(bytes([0, 2]))
        if recv_exact(self.s, 1)[0] != 0:
            print("rfb: refused: VeNCrypt 0.2", flush=True)
            sys.exit(2)
        n = recv_exact(self.s, 1)[0]
        subs = list(struct.unpack(">%dI" % n, recv_exact(self.s, 4 * n)))
        pick = 263 if 263 in subs else 262 if 262 in subs else None   # X509Plain, TLSPlain
        print("rfb: VeNCrypt %d.%d, kinds %s" % (major, minor, subs), flush=True)
        if pick is None:
            print("rfb: refused: no TLS with a password offered", flush=True)
            sys.exit(2)
        self.s.sendall(struct.pack(">I", pick))
        if recv_exact(self.s, 1)[0] != 1:
            print("rfb: refused: VeNCrypt kind", flush=True)
            sys.exit(2)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE   # (the session's own certificate: not checked here)
        if pick == 262:
            ctx.set_ciphers("ALL:@SECLEVEL=0")
        self.s = ctx.wrap_socket(self.s)
        print("rfb: TLS %s" % self.s.version(), flush=True)
        u, p = user.encode(), password.encode()
        self.s.sendall(struct.pack(">II", len(u), len(p)) + u + p)

    def update(self, incremental=False):
        self.s.sendall(struct.pack(">BBHHHH", 3, 1 if incremental else 0, 0, 0, self.w, self.h))
        while True:
            t = recv_exact(self.s, 1)[0]
            if t == 0:
                recv_exact(self.s, 1)
                (nr,) = struct.unpack(">H", recv_exact(self.s, 2))
                for _ in range(nr):
                    x, y, w, h, enc = struct.unpack(">HHHHi", recv_exact(self.s, 12))
                    if enc != 0:
                        raise ValueError("encoding %d" % enc)
                    data = recv_exact(self.s, w * h * 4)
                    for row in range(h):
                        o = ((y + row) * self.w + x) * 4
                        self.fb[o:o + w * 4] = data[row * w * 4:(row + 1) * w * 4]
                return
            elif t == 1:  # colour map: not with true colour
                raise ValueError("colour map")
            elif t == 2:  # bell
                continue
            elif t == 3:  # cut text
                recv_exact(self.s, 3)
                (n,) = struct.unpack(">I", recv_exact(self.s, 4))
                recv_exact(self.s, n)
            else:
                raise ValueError("message %d" % t)

    def pixel(self, x, y):
        self.update()
        o = (y * self.w + x) * 4
        b, g, r = self.fb[o], self.fb[o + 1], self.fb[o + 2]
        return "%02x%02x%02x" % (r, g, b)

    def pointer(self, mask, x, y):
        self.s.sendall(struct.pack(">BBHH", 5, mask, x, y))

    def click(self, x, y):
        self.pointer(0, x, y)
        time.sleep(0.1)
        self.pointer(1, x, y)
        time.sleep(0.1)
        self.pointer(0, x, y)

    def key(self, sym):
        self.s.sendall(struct.pack(">BBxxI", 4, 1, sym))
        time.sleep(0.05)
        self.s.sendall(struct.pack(">BBxxI", 4, 0, sym))
        time.sleep(0.05)


def main(argv):
    host, port = argv[1], int(argv[2])
    args = argv[3:]
    user = password = None
    while args and args[0].startswith("--"):
        if args[0] == "--user":
            user = args[1]
        elif args[0] == "--password":
            password = args[1]
        args = args[2:]
    c = Client(host, port, user, password)
    while args:
        a = args.pop(0)
        if a == "pixel":
            x, y = int(args.pop(0)), int(args.pop(0))
            print("rfb: pixel %d,%d %s" % (x, y, c.pixel(x, y)), flush=True)
        elif a == "click":
            x, y = int(args.pop(0)), int(args.pop(0))
            c.click(x, y)
            print("rfb: clicked %d,%d" % (x, y), flush=True)
        elif a == "type":
            text = args.pop(0)
            for ch in text:
                c.key(ord(ch))
            print("rfb: typed '%s'" % text, flush=True)
        elif a == "key":
            sym = int(args.pop(0), 0)
            c.key(sym)
            print("rfb: key %#x" % sym, flush=True)
        elif a == "wait":
            time.sleep(float(args.pop(0)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
