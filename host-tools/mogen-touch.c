/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mogen-touch — настоящие касания вместо курсора.
 *
 * Прежний mogen-inject шёл через zwlr_virtual_pointer: композитор видел
 * МЫШЬ, поэтому рисовал курсор и ждал button-down. Пользоваться этим на
 * тачфоне нельзя.
 *
 * Здесь мы создаём через /dev/uinput полноценное мультитач-устройство и
 * перекладываем в него события с физического тачскрина. Композитор
 * видит обычное касание: точка в координатах поверхности, down/motion/up,
 * без курсора.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>

#define SRC_DEV "/dev/input/event2"

static int out_fd = -1;

static int vabs_init(int fd, int code, int min, int max)
{
	if (ioctl(fd, UI_SET_ABSBIT, code) < 0) return -1;
	struct uinput_abs_setup a; memset(&a, 0, sizeof a);
	a.code = (uint16_t)code;
	a.absinfo.minimum = min;
	a.absinfo.maximum = max;
	return ioctl(fd, UI_ABS_SETUP, &a);
}

static void emit(int fd, int type, int code, int val)
{
	struct input_event ev; memset(&ev, 0, sizeof ev);
	ev.type = (uint16_t)type; ev.code = (uint16_t)code; ev.value = val;
	if (write(fd, &ev, sizeof ev) != sizeof ev)
		fprintf(stderr, "write: %s\n", strerror(errno));
}

static int create_touch_device(int max_x, int max_y)
{
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (fd < 0) { fprintf(stderr, "открыть /dev/uinput: %s\n", strerror(errno)); return -1; }

	ioctl(fd, UI_SET_EVBIT, EV_SYN);
	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	ioctl(fd, UI_SET_EVBIT, EV_ABS);

	ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH);
	/* BTN_TOOL_FINGER заставляет драйвер считать устройство тачпадом —
	 * без этого libinput может отнести его к планшетам. */
	ioctl(fd, UI_SET_KEYBIT, BTN_TOOL_FINGER);

	/* libinput определяет тачскрин по набору осей. Физический
	 * sec_touchscreen объявляет ABS_X/ABS_Y (однопоточные) вместе с
	 * ABS_MT_*, и без них устройство отбрасывается. */
	if (vabs_init(fd, ABS_X, 0, max_x) < 0) return -1;
	if (vabs_init(fd, ABS_Y, 0, max_y) < 0) return -1;
	if (vabs_init(fd, ABS_PRESSURE, 0, 255) < 0) return -1;
	if (vabs_init(fd, ABS_MT_PRESSURE, 0, 255) < 0) return -1;
	if (vabs_init(fd, ABS_MT_SLOT, 0, 9) < 0) return -1;
	if (vabs_init(fd, ABS_MT_TRACKING_ID, 0, 65535) < 0) return -1;
	if (vabs_init(fd, ABS_MT_POSITION_X, 0, max_x) < 0) return -1;
	if (vabs_init(fd, ABS_MT_POSITION_Y, 0, max_y) < 0) return -1;

	/* INPUT_PROP_DIRECT: без этого libinput считает устройство тачпадом
	 * (косвенным), а не тачскрином (прямым) — и касания не доходят.
	 * ВАЖНО: ставить СТРОГО после всех UI_ABS_SETUP. В этом ядре
	 * UI_SET_PROPBIT до настройки осей молча теряется (props=0),
	 * хотя ioctl возвращает 0. */
	if (ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT) < 0)
		fprintf(stderr, "PROPBIT DIRECT: %s\n", strerror(errno));

	struct uinput_setup us; memset(&us, 0, sizeof us);
	snprintf(us.name, UINPUT_MAX_NAME_SIZE, "mogen-touch");
	us.id.bustype = BUS_VIRTUAL;
	us.id.vendor = 0x4d4f;   /* 'MO' */
	us.id.product = 0x5443;  /* 'TC' */
	us.id.version = 1;
	if (ioctl(fd, UI_DEV_SETUP, &us) < 0) { fprintf(stderr, "setup: %s\n", strerror(errno)); return -1; }
	if (ioctl(fd, UI_DEV_CREATE) < 0) { fprintf(stderr, "create: %s\n", strerror(errno)); return -1; }
	return fd;
}

int main(void)
{
	int src = open(SRC_DEV, O_RDONLY | O_NONBLOCK);
	if (src < 0) { fprintf(stderr, "открыть %s: %s\n", SRC_DEV, strerror(errno)); return 1; }

	/* границы берём у физического тачскрина, чтобы координаты не
	 * пересчитывались дважды */
	int max_x = 1439, max_y = 3119;
	struct input_absinfo ai;
	if (ioctl(src, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0 && ai.maximum > 0)
		max_x = ai.maximum;
	if (ioctl(src, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0 && ai.maximum > 0)
		max_y = ai.maximum;

	out_fd = create_touch_device(max_x, max_y);
	if (out_fd < 0) return 1;
	fprintf(stderr, "mogen-touch: создан виртуальный тачскрин %dx%d\n", max_x, max_y);
	fflush(stderr);

	sleep(1);          /* ждём, пока libinput подхватит устройство */
	emit(out_fd, EV_SYN, SYN_REPORT, 0);

	int down = 0, tracked = 0;
	struct input_event ev;

	for (;;) {
		ssize_t n = read(src, &ev, sizeof ev);
		if (n != (ssize_t)sizeof ev) {
			usleep(2000);
			continue;
		}

		if (ev.type == EV_ABS) {
			switch (ev.code) {
			case ABS_MT_SLOT:
				emit(out_fd, EV_ABS, ABS_MT_SLOT, ev.value);
				break;
			case ABS_MT_TRACKING_ID:
				emit(out_fd, EV_ABS, ABS_MT_TRACKING_ID, ev.value);
				tracked = (ev.value >= 0);
				break;
			case ABS_MT_POSITION_X:
			case ABS_X:
				emit(out_fd, EV_ABS, ABS_MT_POSITION_X, ev.value);
				break;
			case ABS_MT_POSITION_Y:
			case ABS_Y:
				emit(out_fd, EV_ABS, ABS_MT_POSITION_Y, ev.value);
				break;
			}
		} else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
			down = (ev.value != 0);
			emit(out_fd, EV_KEY, BTN_TOUCH, ev.value);
			emit(out_fd, EV_KEY, BTN_TOOL_FINGER, ev.value ? 1 : 0);
		} else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
			emit(out_fd, EV_SYN, SYN_REPORT, 0);
		}
		(void)tracked; (void)down;
	}
	return 0;
}
