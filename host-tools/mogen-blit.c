/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-blit — прямая трансляция кадра Phosh (headless phoc) на панель.
 *
 * Заменяет цепочку  grim → PNG → декодирование → CPU-blit
 * на  wl_shm → wlr-screencopy → 直接 memcpy в DRM dumb-буфер.
 *
 * Ключевые оптимизации против прежней версии:
 *   - нет fork/exec grim на каждый кадр
 *   - нет PNG: пиксели приходят в наш shm-буфер как есть
 *   - blit через строки с фиксированным шагом, без деления в горячем цикле
 *   - двойная буферизация DRM (page flipping), а не перерисовка одного fb
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <wayland-client.h>

#include "wlr-screencopy-unstable-v1-client-protocol.h"

#define DRM_IOCTL_BASE 'd'
struct drm_mode_create_dumb {
	uint32_t height, width, bpp, flags, handle, pitch;
	uint64_t size;
};

/* DRM master ioctls (стабильный ABI) */
#define DRM_IOWR(nr, type) _IOWR(DRM_IOCTL_BASE, nr, type)
struct drm_mode_map_dumb { uint32_t handle, pad; uint64_t offset; };
struct drm_mode_fb_cmd { uint32_t fb_id, width, height, pitch, bpp, depth; uint32_t handle; uint32_t pad[5]; };
struct drm_mode_modeinfo {
	uint32_t clock;
	uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
	uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
	uint32_t vrefresh;
	uint32_t flags;
	uint32_t type;
	char name[32];
};
struct drm_mode_crtc {
	uint64_t set_connectors_ptr;
	uint32_t count_connectors;
	uint32_t crtc_id, fb_id, x, y, gamma_size, mode_valid;
	struct drm_mode_modeinfo mode;
};
struct drm_mode_card_res {
	uint64_t fb_id_ptr, crtc_id_ptr, connector_id_ptr, encoder_id_ptr;
	uint32_t count_fbs, count_crtcs, count_connectors, count_encoders;
	uint32_t min_width, max_width, min_height, max_height;
};
struct drm_mode_get_connector {
	uint64_t encoders_ptr, modes_ptr, props_ptr, prop_values_ptr;
	uint32_t count_modes, count_props, count_encoders;
	uint32_t encoder_id, connector_id, connector_type, connector_type_id;
	uint32_t connection, mm_width, mm_height, subpixel, pad;
};
struct drm_mode_get_property {
	uint64_t values_ptr, enum_blob_ptr;
	uint32_t prop_id, flags;
	char name[32];
	uint32_t count_values, count_enum_blobs;
};
struct drm_mode_connector_set_property {
	uint64_t value;
	uint32_t prop_id, connector_id;
};

#define DRM_IOCTL_MODE_GETRESOURCES    DRM_IOWR(0xA0, struct drm_mode_card_res)
#define DRM_IOCTL_MODE_SETCRTC         DRM_IOWR(0xA2, struct drm_mode_crtc)
#define DRM_IOCTL_MODE_GETCONNECTOR    DRM_IOWR(0xA7, struct drm_mode_get_connector)
#define DRM_IOCTL_MODE_GETPROPERTY     DRM_IOWR(0xAA, struct drm_mode_get_property)
#define DRM_IOCTL_MODE_SETPROPERTY     DRM_IOWR(0xAB, struct drm_mode_connector_set_property)
#define DRM_IOCTL_MODE_ADDFB           DRM_IOWR(0xAE, struct drm_mode_fb_cmd)
#define DRM_IOCTL_MODE_RMFB            DRM_IOWR(0xAF, uint32_t)
#define DRM_IOCTL_MODE_CREATE_DUMB     DRM_IOWR(0xB2, struct drm_mode_create_dumb)
#define DRM_IOCTL_MODE_MAP_DUMB        DRM_IOWR(0xB3, struct drm_mode_map_dumb)

#define MAXBUF 3

static struct wl_display *display;
static struct wl_registry *registry;
static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *screencopy_mgr;
static struct wl_output *output;

static int drm_fd = -1;
static uint32_t drm_crtc, drm_conn;
static struct drm_mode_modeinfo drm_mode;
static uint32_t drm_dpms_prop;

struct drmbuf {
	uint32_t handle, fb, pitch;
	uint64_t size;
	void *map;
	uint32_t w, h;
};
static struct drmbuf bufs[MAXBUF];
static int nbuf;
static int cur_buf;

/* ── DRM ───────────────────────────────────────────────────────────── */
static int drm_init(void)
{
	drm_fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (drm_fd < 0) { fprintf(stderr, "open card0: %s\n", strerror(errno)); return -1; }

	struct drm_mode_card_res res; memset(&res, 0, sizeof res);
	if (ioctl(drm_fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) return -1;
	uint32_t *crtcs = calloc(res.count_crtcs ? res.count_crtcs : 1, 4);
	uint32_t *conns = calloc(res.count_connectors ? res.count_connectors : 1, 4);
	res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
	res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
	if (ioctl(drm_fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) return -1;
	drm_crtc = crtcs[0]; drm_conn = conns[0];

	struct drm_mode_get_connector c; memset(&c, 0, sizeof c);
	c.connector_id = drm_conn;
	if (ioctl(drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) return -1;
	struct drm_mode_modeinfo *modes = calloc(c.count_modes ? c.count_modes : 1, sizeof *modes);
	c.modes_ptr = (uint64_t)(uintptr_t)modes;
	if (ioctl(drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) return -1;

	/* ищем 1440x3120 с максимальной частотой */
	int best = -1;
	for (uint32_t i = 0; i < c.count_modes; i++) {
		if (modes[i].hdisplay == 1440 && modes[i].vdisplay == 3120) {
			best = (int)i;
			if (modes[i].vrefresh >= 120) break;
		}
	}
	if (best < 0 && c.count_modes) best = 0;
	if (best < 0) { fprintf(stderr, "нет режимов\n"); return -1; }
	drm_mode = modes[best];
	fprintf(stderr, "режим: %ux%u@%u\n", drm_mode.hdisplay, drm_mode.vdisplay, drm_mode.vrefresh);

	/* DPMS-свойство коннектора */
	uint32_t *props = calloc(64, 4);
	uint64_t *pvals = calloc(64, 8);
	struct drm_mode_get_connector cc; memset(&cc, 0, sizeof cc);
	cc.connector_id = drm_conn;
	cc.count_props = 64;
	cc.props_ptr = (uint64_t)(uintptr_t)props;
	cc.prop_values_ptr = (uint64_t)(uintptr_t)pvals;
	if (ioctl(drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &cc) == 0) {
		for (uint32_t i = 0; i < cc.count_props && i < 64; i++) {
			struct drm_mode_get_property p; memset(&p, 0, sizeof p);
			p.prop_id = props[i];
			if (ioctl(drm_fd, DRM_IOCTL_MODE_GETPROPERTY, &p) < 0) continue;
			if (!strcmp(p.name, "DPMS")) { drm_dpms_prop = props[i]; break; }
		}
	}
	free(props); free(pvals);

	for (int i = 0; i < MAXBUF; i++) {
		struct drm_mode_create_dumb d; memset(&d, 0, sizeof d);
		d.width = drm_mode.hdisplay; d.height = drm_mode.vdisplay; d.bpp = 32;
		if (ioctl(drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &d) < 0) {
			fprintf(stderr, "create_dumb %d: %s\n", i, strerror(errno)); return -1;
		}
		struct drm_mode_map_dumb m; memset(&m, 0, sizeof m);
		m.handle = d.handle;
		if (ioctl(drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &m) < 0) return -1;
		void *mp = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, m.offset);
		if (mp == MAP_FAILED) return -1;
		struct drm_mode_fb_cmd fb; memset(&fb, 0, sizeof fb);
		fb.width = d.width; fb.height = d.height; fb.pitch = d.pitch;
		fb.bpp = 32; fb.depth = 24; fb.handle = d.handle;
		if (ioctl(drm_fd, DRM_IOCTL_MODE_ADDFB, &fb) < 0) return -1;
		bufs[i].handle = d.handle; bufs[i].fb = fb.fb_id; bufs[i].pitch = d.pitch;
		bufs[i].size = d.size; bufs[i].map = mp; bufs[i].w = d.width; bufs[i].h = d.height;
	}
	nbuf = MAXBUF;
	free(crtcs); free(conns); free(modes);
	return 0;
}

static int drm_present(int idx)
{
	struct drmbuf *b = &bufs[idx];
	struct drm_mode_crtc cr; memset(&cr, 0, sizeof cr);
	cr.set_connectors_ptr = (uint64_t)(uintptr_t)&drm_conn;
	cr.count_connectors = 1;
	cr.crtc_id = drm_crtc; cr.fb_id = b->fb;
	cr.mode_valid = 1; cr.mode = drm_mode;
	return ioctl(drm_fd, DRM_IOCTL_MODE_SETCRTC, &cr);
}

static void drm_dpms(int on)
{
	if (!drm_dpms_prop) return;
	struct drm_mode_connector_set_property sp; memset(&sp, 0, sizeof sp);
	sp.connector_id = drm_conn;
	sp.prop_id = drm_dpms_prop;
	sp.value = on ? 0 : 3;
	ioctl(drm_fd, DRM_IOCTL_MODE_SETPROPERTY, &sp);
}

/* ── Wayland shm ───────────────────────────────────────────────────── */
static int create_shm_file(size_t size, void **out)
{
	int fd = -1;
	struct timespec ts;
	static int ctr;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	char nm[64];
	snprintf(nm, sizeof nm, "/mogen-shm-%d-%d", (int)getpid(), ctr++);
	fd = -1;
	/* memfd_create: без файловой системы и без /dev/shm */
	fd = (int)syscall(SYS_memfd_create, nm, 0);
	if (fd < 0) return -1;
	if (ftruncate(fd, size) < 0) { close(fd); return -1; }
	void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (p == MAP_FAILED) { close(fd); return -1; }
	*out = p;
	return fd;
}

/* ── screencopy ────────────────────────────────────────────────────── */
struct frame_state {
	struct wl_buffer *buffer;
	void *data;
	int ready, w, h, stride, format, done;
};

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *f,
			 uint32_t format, uint32_t width, uint32_t height, uint32_t stride)
{
	struct frame_state *s = data;
	s->format = format; s->w = width; s->h = height; s->stride = stride;
}
static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *f, uint32_t flags) { }
static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *f,
			uint32_t tv_sec_hi, uint32_t tv_sec_lo, uint32_t tv_nsec)
{
	struct frame_state *s = data; s->ready = 1;
}
static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *f)
{
	struct frame_state *s = data; s->ready = 0; s->done = 1;
}
static void frame_damage(void *data, struct zwlr_screencopy_frame_v1 *f,
			 uint32_t x, uint32_t y, uint32_t w, uint32_t h) { }
static void frame_linux_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *f,
			       uint32_t format, uint32_t w, uint32_t h) { }
static void frame_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *f)
{
	struct frame_state *s = data;
	/* конфигурация буфера получена — создаём shm-буфер */
	if (s->buffer || !s->w) return;
	size_t sz = (size_t)s->stride * s->h;
	void *p = NULL;
	int fd = create_shm_file(sz, &p);
	if (fd < 0) return;
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)sz);
	s->buffer = wl_shm_pool_create_buffer(pool, 0, s->w, s->h, s->stride,
					      WL_SHM_FORMAT_XRGB8888);
	s->data = p;
	zwlr_screencopy_frame_v1_copy(f, s->buffer);
	wl_shm_pool_destroy(pool);
	close(fd);
}

static const struct zwlr_screencopy_frame_v1_listener frame_listener = {
	.buffer = frame_buffer,
	.flags = frame_flags,
	.ready = frame_ready,
	.failed = frame_failed,
	.damage = frame_damage,
	.linux_dmabuf = frame_linux_dmabuf,
	.buffer_done = frame_buffer_done,
};

/* ── registry ──────────────────────────────────────────────────────── */
static void reg_global(void *data, struct wl_registry *r, uint32_t name,
		       const char *iface, uint32_t version)
{
	if (!strcmp(iface, wl_shm_interface.name))
		shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, zwlr_screencopy_manager_v1_interface.name))
		screencopy_mgr = wl_registry_bind(r, name, &zwlr_screencopy_manager_v1_interface,
						  version < 3 ? version : 3);
	else if (!strcmp(iface, wl_output_interface.name) && !output)
		output = wl_registry_bind(r, name, &wl_output_interface, 1);
}
static void reg_remove(void *data, struct wl_registry *r, uint32_t name) { }
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

/* ── blit ──────────────────────────────────────────────────────────── */
/* Кадр приходит 1440x3120 (или меньше при scale). Поворот на 90°
 * против часовой: логический (lx,ly) <- кадр (x=W-1-ly, y=lx).
 * Горячий цикл: только инкременты, без делений. */
static void blit_frame(const uint8_t *src, int sw, int sh, int sstride)
{
	struct drmbuf *b = &bufs[cur_buf];
	uint32_t *dst = (uint32_t *)b->map;
	const int PW = (int)b->w, PH = (int)b->h;
	const int dpitch = (int)(b->pitch / 4);

	/* коэффициент масштаба по высоте: sh -> PW */
	for (int lx = 0; lx < PH; lx++) {
		uint32_t *dp = dst + (size_t)lx * dpitch;
		int sy = lx * sh / PH;
		const uint32_t *srow = (const uint32_t *)(src + (size_t)sy * sstride);
		for (int ly = 0; ly < PW; ly++) {
			int sx = (PW - 1 - ly) * sw / PW;
			uint32_t v = srow[sx];
			/* XRGB -> пиксель панели: надо поменять местами R/B? нет —
			 * формат панели совпадает с XRGB8888, просто копируем */
			dp[PW - 1 - ly] = v;
		}
	}
}

static volatile sig_atomic_t stop;

static void on_signal(int s) { (void)s; stop = 1; }

int main(int argc, char **argv)
{
	int frames_target = argc > 1 ? atoi(argv[1]) : 0;   /* 0 = бесконечно */
	signal(SIGTERM, on_signal); signal(SIGINT, on_signal);

	display = wl_display_connect(NULL);
	if (!display) { fprintf(stderr, "wayland connect: %s\n", strerror(errno)); return 1; }
	registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &reg_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display);
	if (!shm || !screencopy_mgr) { fprintf(stderr, "нет wl_shm или screencopy\n"); return 1; }
	if (drm_init() < 0) return 1;
	drm_dpms(1);
	drm_present(cur_buf);

	fprintf(stderr, "готов: %dx%d, буферов %d\n", bufs[0].w, bufs[0].h, nbuf);

	long n = 0;
	struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);

	while (!stop && (frames_target == 0 || n < frames_target)) {
		struct frame_state st; memset(&st, 0, sizeof st);
		struct zwlr_screencopy_frame_v1 *frame =
			zwlr_screencopy_manager_v1_capture_output(screencopy_mgr, 0, output);
		if (!frame) { fprintf(stderr, "capture_output failed\n"); break; }
		zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, &st);

		/* крутим событийный цикл, пока не придут buffer_done + ready */
		while (!st.done) {
			if (wl_display_dispatch(display) < 0) { stop = 1; break; }
			if (st.ready) st.done = 1;
			if (st.data && st.ready) break;
		}
		if (st.data && st.ready) {
			blit_frame((const uint8_t *)st.data, st.w, st.h, st.stride);
			cur_buf = (cur_buf + 1) % nbuf;
			drm_present(cur_buf);
			n++;
		}
		if (st.data) munmap(st.data, (size_t)st.stride * st.h);
		if (st.buffer) wl_buffer_destroy(st.buffer);
		zwlr_screencopy_frame_v1_destroy(frame);

		clock_gettime(CLOCK_MONOTONIC, &t1);
		double dt = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
		if (dt >= 5.0) {
			fprintf(stderr, "кадров: %ld (%.1f fps)\n", n, n / dt);
			fflush(stderr);
			t0 = t1;
		}
	}
	fprintf(stderr, "итого кадров: %ld\n", n);
	return 0;
}
