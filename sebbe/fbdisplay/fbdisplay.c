// xnuhost display helper for MT8788 (mtkfb, no DRM/KMS): speaks the xhd protocol of
// runtime/xnuhost/src/display.rs over <session>/display.sock and copies flushed rects to /dev/graphics/fb0.
// usage: fbdisplay SESSION_DIR [FB]   (FB not a framebuffer -> raw file, geometry from FBD_W/FBD_H, for tests)
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>

struct fbout { uint8_t *mem; uint32_t w, h, stride, bpp, roff, boff, yoff; int fd, isfb; struct fb_var_screeninfo v; };

static int open_fb(const char *path, struct fbout *o) {
	struct fb_fix_screeninfo f;
	o->fd = open(path, O_RDWR);
	if (o->fd < 0) return -1;
	if (!ioctl(o->fd, FBIOGET_VSCREENINFO, &o->v) && !ioctl(o->fd, FBIOGET_FSCREENINFO, &f)) {
		o->isfb = 1; o->w = o->v.xres; o->h = o->v.yres; o->stride = f.line_length;
		o->bpp = o->v.bits_per_pixel; o->roff = o->v.red.offset; o->boff = o->v.blue.offset;
		o->yoff = o->v.yoffset;
	} else {
		o->w = atoi(getenv("FBD_W") ?: "0"); o->h = atoi(getenv("FBD_H") ?: "0");
		o->stride = o->w * 4; o->bpp = 32; o->roff = 16; o->boff = 0;
	}
	if (!o->w || !o->h || o->bpp != 32) return -1;
	o->mem = mmap(0, (size_t)o->stride * (o->h + o->yoff), PROT_READ | PROT_WRITE, MAP_SHARED, o->fd, 0);
	return o->mem == MAP_FAILED ? -1 : 0;
}

// guest frame is B,G,R,X; swap R/B when the panel wants R at bit 0.
static void blit(struct fbout *o, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sstride,
		 uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
	if (x >= sw || y >= sh) return;
	if (x + w > sw) w = sw - x;
	if (y + h > sh) h = sh - y;
	if (x + w > o->w) w = x < o->w ? o->w - x : 0;
	if (y + h > o->h) h = y < o->h ? o->h - y : 0;
	int swap = o->roff == 0 && o->boff == 16;
	for (uint32_t r = 0; r < h; r++) {
		const uint32_t *s = (const uint32_t *)(src + (size_t)(y + r) * sstride) + x;
		uint32_t *d = (uint32_t *)(o->mem + (size_t)(o->yoff + y + r) * o->stride) + x;
		if (!swap) { memcpy(d, s, w * 4); continue; }
		for (uint32_t c = 0; c < w; c++) {
			uint32_t p = s[c];
			d[c] = (p & 0xff00ff00u) | ((p >> 16) & 0xff) | ((p & 0xff) << 16);
		}
	}
	if (o->isfb) ioctl(o->fd, FBIOPAN_DISPLAY, &o->v);
}

int main(int argc, char **argv) {
	struct fbout o = {0};
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (argc < 2) { fprintf(stderr, "usage: fbdisplay SESSION [FB]\n"); return 2; }
	if (open_fb(argc > 2 ? argv[2] : "/dev/graphics/fb0", &o)) { perror("fb"); return 1; }
	snprintf(a.sun_path, sizeof a.sun_path, "%s/display.sock", argv[1]);
	int s = -1;
	for (;;) {  // xnuhost creates the socket some time after start
		s = socket(AF_UNIX, SOCK_SEQPACKET, 0);
		if (!connect(s, (struct sockaddr *)&a, sizeof a)) break;
		close(s); usleep(200000);
	}
	uint32_t panel[5] = { 0x50444858 /* "XHDP" */, o.w, o.h, 60, 0 };
	if (write(s, panel, sizeof panel) != sizeof panel) { perror("panel"); return 1; }

	uint8_t *frame = NULL; uint32_t fw = 0, fh = 0, fstride = 0;
	for (;;) {
		uint32_t m[8]; char cbuf[CMSG_SPACE(sizeof(int) * 2)];
		struct iovec io = { m, sizeof m };
		struct msghdr mh = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cbuf, .msg_controllen = sizeof cbuf };
		ssize_t n = recvmsg(s, &mh, 0);
		if (n <= 0) { fprintf(stderr, "fbdisplay: xnuhost closed\n"); return 0; }
		if (n < 20) continue;
		if (!memcmp(m, "XHD1", 4)) {
			struct cmsghdr *c = CMSG_FIRSTHDR(&mh);
			if (!c || c->cmsg_type != SCM_RIGHTS) continue;
			int mfd; memcpy(&mfd, CMSG_DATA(c), sizeof mfd);
			if (m[4] != 1) { fprintf(stderr, "fbdisplay: format %u unsupported (need bgrx)\n", m[4]); return 1; }
			if (frame) munmap(frame, (size_t)fstride * fh);
			fw = m[1]; fh = m[2]; fstride = m[3];
			frame = mmap(0, (size_t)fstride * fh, PROT_READ, MAP_SHARED, mfd, 0);
			close(mfd);
			if (frame == MAP_FAILED) { perror("frame mmap"); return 1; }
			blit(&o, frame, fw, fh, fstride, 0, 0, fw, fh);
		} else if (!memcmp(m, "XHDF", 4) && frame) {
			blit(&o, frame, fw, fh, fstride, m[1], m[2], m[3], m[4]);
		}
	}
}
