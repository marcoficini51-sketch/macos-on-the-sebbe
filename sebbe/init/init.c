// PID 1 for "macOS on the sebbe": stock MT8788 kernel 4.19, no Android userspace.
// Mounts the basics, creates /dev nodes from sysfs (kernel has no DEVTMPFS),
// mounts userdata on /data and execs xnuhost. On any failure: reboot to fastboot.
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <linux/reboot.h>

static void klog(const char *m) {
	int fd = open("/dev/kmsg", O_WRONLY);
	if (fd >= 0) { dprintf(fd, "sebbe-init: %s\n", m); close(fd); }
}

static void to_fastboot(const char *why) {
	klog(why);
	sync();
	syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
		LINUX_REBOOT_CMD_RESTART2, "bootloader");
	for (;;) pause();
}

// /sys/dev/{char,block}/MAJ:MIN/uevent -> DEVNAME=... ; mknod /dev/DEVNAME
static void mknodes(const char *dir, mode_t type) {
	DIR *d = opendir(dir);
	struct dirent *e;
	if (!d) return;
	while ((e = readdir(d))) {
		unsigned ma, mi;
		char p[512], line[256], name[256] = "";
		if (sscanf(e->d_name, "%u:%u", &ma, &mi) != 2) continue;
		snprintf(p, sizeof p, "%s/%s/uevent", dir, e->d_name);
		FILE *f = fopen(p, "r");
		if (!f) continue;
		while (fgets(line, sizeof line, f))
			if (!strncmp(line, "DEVNAME=", 8)) sscanf(line + 8, "%255s", name);
		fclose(f);
		if (!*name) continue;
		snprintf(p, sizeof p, "/dev/%s", name);
		for (char *s = p + 5; (s = strchr(s, '/')); *s++ = '/') { *s = 0; mkdir(p, 0755); }
		mknod(p, type | 0660, makedev(ma, mi));
	}
	closedir(d);
}

// find the block device whose uevent has PARTNAME=<part>
static int find_part(const char *part, char *out, size_t n) {
	DIR *d = opendir("/sys/class/block");
	struct dirent *e;
	int ok = 0;
	if (!d) return 0;
	while (!ok && (e = readdir(d))) {
		char p[512], line[256];
		snprintf(p, sizeof p, "/sys/class/block/%s/uevent", e->d_name);
		FILE *f = fopen(p, "r");
		if (!f) continue;
		while (fgets(line, sizeof line, f)) {
			line[strcspn(line, "\n")] = 0;
			if (!strncmp(line, "PARTNAME=", 9) && !strcmp(line + 9, part)) {
				snprintf(out, n, "/dev/%s", e->d_name);
				ok = 1;
			}
		}
		fclose(f);
	}
	closedir(d);
	return ok;
}

int main(void) {
	char dev[64];
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("tmpfs", "/dev", "tmpfs", 0, "mode=0755");
	mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
	mknodes("/sys/dev/char", S_IFCHR);
	mknodes("/sys/dev/block", S_IFBLK);
	klog("devices ready");

	if (!find_part("userdata", dev, sizeof dev)) to_fastboot("no userdata partition");
	if (mount(dev, "/data", "ext4", 0, NULL) && mount(dev, "/data", "f2fs", 0, NULL))
		to_fastboot("cannot mount userdata (ext4/f2fs)");

	// xnuhost wants many mappings; as PID 1 we are root and may raise it
	int fd = open("/proc/sys/vm/max_map_count", O_WRONLY);
	if (fd >= 0) { write(fd, "1048576", 7); close(fd); }
	mkdir("/data/macos/session", 0700);
	// mtkfb has no DRM/KMS: frames go through shm to our fbdev helper (sebbe/fbdisplay)
	if (fork() == 0) {
		char *fa[] = { "/data/macos/bin/fbdisplay", "/data/macos/session", "/dev/graphics/fb0", NULL };
		execv(fa[0], fa);
		_exit(1);
	}
	char *argv[] = { "/data/macos/bin/xnuhost",
		"--image", "/data/macos/image", "--runtime", "/data/macos",
		"--session", "/data/macos/session", "--data", "/data/macos/data",
		"--mode", "takeover", "--display", "shm", "--gpu", "2d",
		"--cpus", "8", "--ram", "auto", "--hw-backend", "treble",
		"--config", "/data/macos/sebbe.conf", NULL };
	char *envp[] = { "PATH=/data/macos/bin", "ONEIOS_THERMAL_CAP=0", NULL };
	klog("exec xnuhost");
	execve(argv[0], argv, envp);
	to_fastboot("xnuhost exec failed");
	return 0;
}
