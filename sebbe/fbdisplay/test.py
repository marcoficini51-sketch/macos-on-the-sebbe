# Self-check: plays xnuhost (hello + memfd + flush) to fbdisplay running under qemu-aarch64, checks the fake fb.
import os, socket, struct, subprocess, sys, tempfile, time
d = tempfile.mkdtemp(); sock = os.path.join(d, "display.sock"); fb = os.path.join(d, "fb")
W, H = 64, 32
open(fb, "wb").write(b"\0" * W * H * 4)
srv = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); srv.bind(sock); srv.listen(1)
p = subprocess.Popen(["qemu-aarch64", sys.argv[1], d, fb], env=dict(os.environ, FBD_W=str(W), FBD_H=str(H)))
c, _ = srv.accept()
panel = struct.unpack("<4s4I", c.recv(64)); assert panel[:3] == (b"XHDP", W, H), panel
mfd = os.memfd_create("frame"); os.ftruncate(mfd, W * H * 4)
os.pwrite(mfd, struct.pack("<I", 0x00112233) * (W * H), 0)
c.sendmsg([struct.pack("<4s4I", b"XHD1", W, H, W * 4, 1)], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, struct.pack("i", mfd))])
os.pwrite(mfd, struct.pack("<I", 0x00aabbcc), (5 * W + 7) * 4)
c.send(struct.pack("<4s4I", b"XHDF", 7, 5, 1, 1))
time.sleep(1); c.close(); p.wait(timeout=10)
px = lambda x, y: struct.unpack_from("<I", open(fb, "rb").read(), (y * W + x) * 4)[0]
assert px(0, 0) == 0x00112233 and px(7, 5) == 0x00aabbcc, (hex(px(0, 0)), hex(px(7, 5)))
print("fbdisplay self-check OK")
