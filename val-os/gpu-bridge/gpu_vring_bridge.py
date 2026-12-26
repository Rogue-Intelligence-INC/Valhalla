import socket, struct, sys, time

LOG = sys.argv[1]
LISTEN = int(sys.argv[2])
UP = int(sys.argv[3]) if len(sys.argv) > 3 else 5577
names = {1:"rule",2:"add",3:"mul",4:"sub",5:"sum",6:"dot",7:"fill",8:"probe",9:"pixfill"}

def log(s):
    with open(LOG, "a", encoding="utf-8") as f:
        f.write(time.strftime("%H:%M:%S ") + s + "\n")

def recvn(s, n):
    b = bytearray()
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c:
            return None
        b.extend(c)
    return bytes(b)

srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", LISTEN))
srv.listen(4)
log("vring_bridge listening %d -> wave_gpud %d (TCP_NODELAY=1)" % (LISTEN, UP))
jobs = 0
errs = 0

while True:
    cli, _ = srv.accept()
    cli.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    up = socket.create_connection(("127.0.0.1", UP))
    up.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    log("guest vring connected")
    while True:
        try:
            h = recvn(cli, 40)
            t_start = time.perf_counter()
        except OSError:
            h = None
        if h is None:
            break
        if h[:8] != b"WAVEGPUJ":
            errs += 1
            log("PROTOCOL ERROR bad job magic %r" % h[:8])
            break
        op, n, local, rules = struct.unpack_from("<IIII", h, 8)
        start, step = struct.unpack_from("<qq", h, 24)
        width = 4 if op == 9 else 8
        size = n * width
        body = b""
        bad = False
        if op not in (7, 9) and n:
            x = recvn(cli, size)
            if x is None:
                bad = True
            else:
                body += x
        if op in (2, 3, 4, 6) and n and not bad:
            x = recvn(cli, size)
            if x is None:
                bad = True
            else:
                body += x
        if bad:
            break
        t0 = time.perf_counter()
        up.sendall(h + body)
        r = recvn(up, 48)
        if r is None:
            errs += 1
            log("PROTOCOL ERROR worker closed")
            break
        magic = r[:8]
        ok, used = struct.unpack_from("<II", r, 8)
        result, c0, c1, clast = struct.unpack_from("<qqqq", r, 16)
        vec = b""
        if ok and op in (2, 3, 4, 7, 9) and n:
            vec = recvn(up, size) or b""
        worker_us = (time.perf_counter() - t0) * 1e6
        cli.sendall(r + vec)
        bridge_us = (time.perf_counter() - t_start) * 1e6
        jobs += 1
        if magic != b"WAVEGPUR":
            errs += 1
        log("job#%d op=%d(%s) n=%d ok=%d used=%d result=%d worker_us=%d bridge_us=%d total=%d errors=%d" % (
            jobs, op, names.get(op, "?"), n, ok, used, result, worker_us, bridge_us, jobs, errs))
    log("guest vring disconnected; jobs=%d errors=%d" % (jobs, errs))
    cli.close()
    up.close()

