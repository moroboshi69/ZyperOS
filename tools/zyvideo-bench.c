/* SPDX-License-Identifier: GPL-3.0-only */
/* How fast a handheld plays a stream through libzyvideo, for its profile's
 * `video` lines (src/device/profile.h, dev_video).
 *
 *   zyvideo-bench STREAM W H FPS [low-delay] [draw] [beside | sound | packets] [again N]
 *
 * STREAM is H.264, or HEVC where its name ends in .hevc, with a delimiter in
 * front of each unit (tools/zyvideo/make-bench.py makes them). Every unit is
 * put as fast as it goes, then, with low-delay, once more at the stream's own
 * pace, as a sender sends them, where a CPU that slows down between two
 * pictures shows. `draw` shows each picture on the panel too: the launcher
 * has to be away from it. `beside` gives it what a game's stream has beside
 * it: sound through the system's mix in pieces of 512, and packets on UDP
 * port 47998 read as they come (tools/zyvideo/send.py sends them at the
 * stream's own rate from a computer); `sound` and `packets` give it the one
 * or the other. The run says how much came. `again` plays the stream at its
 * own pace N times, a line each: a handheld that gets warm shows there.
 *
 * A line a run: the pictures a second, then the milliseconds from a unit in
 * to its picture in a texture, the middle one, the one 95 in 100 stay under
 * and the longest, the same for the drawing and for the two together, and
 * how many of them took longer than a picture's time. */
#include <zyper/video.h>

#include <SDL.h>

#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define UNITS 4096

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static atomic_long g_bytes, g_packets, g_sound;

/* A quiet tone: the mix, the equalizer and the card work as for any sound */
static void tone(void *none, Uint8 *out, int bytes)
{
	static unsigned at;
	Sint16 *s = (Sint16 *)(void *)out;
	int i;

	(void)none;
	for (i = 0; i < bytes / 4; i++, at++) s[2 * i] = s[2 * i + 1] = (at / 55) & 1 ? 200 : -200;
	atomic_fetch_add(&g_sound, bytes / 4);
}

static void *packets(void *arg)
{
	const int fd = *(int *)arg;
	char packet[2048];
	ssize_t n;

	while ((n = recv(fd, packet, sizeof packet, 0)) >= 0) {
		atomic_fetch_add(&g_bytes, n);
		atomic_fetch_add(&g_packets, 1);
	}
	return NULL;
}

/* False, said, where the sound or the port is not to be had: the run would
 * not be what its line says */
static bool sound_beside(void)
{
	const SDL_AudioSpec want = { .freq = 48000, .format = AUDIO_S16SYS, .channels = 2, .samples = 512, .callback = tone };
	SDL_AudioDeviceID sound;

	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0 || !(sound = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0))) {
		fprintf(stderr, "zyvideo-bench: no sound: %s\n", SDL_GetError());
		return false;
	}
	SDL_PauseAudioDevice(sound, 0);
	return true;
}

static bool packets_beside(void)
{
	static int fd;
	const struct sockaddr_in any = { .sin_family = AF_INET, .sin_port = htons(47998) };
	pthread_t th;

	if ((fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 || bind(fd, (const struct sockaddr *)&any, sizeof any) != 0 ||
	    pthread_create(&th, NULL, packets, &fd) != 0) {
		perror("zyvideo-bench: UDP port 47998");
		return false;
	}
	pthread_detach(th);
	return true;
}

static int by_size(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;

	return (x > y) - (x < y);
}

static void spread(const char *what, double *ms, int n)
{
	if (!n) return;
	qsort(ms, (size_t)n, sizeof *ms, by_size);
	printf("  %s %.2f / %.2f / %.2f ms", what, ms[n / 2], ms[(int)((long)n * 95 / 100)], ms[n - 1]);
}

int main(int argc, char **argv)
{
	static size_t at[UNITS + 1];
	static double out_ms[UNITS], draw_ms[UNITS], both_ms[UNITS];
	const zy_config config = { .api = 1, .title = "Video bench" };
	bool low = false, draw = false, sound = false, net = false, hevc;
	int w, h, fps, i, n = 0, paced, again = 1;
	unsigned char *data;
	size_t bytes, b;
	zy_app *app;
	FILE *in;

	for (i = 5; i < argc; i++) {
		if (!strcmp(argv[i], "low-delay")) low = true;
		else if (!strcmp(argv[i], "draw")) draw = true;
		else if (!strcmp(argv[i], "beside")) sound = net = true;
		else if (!strcmp(argv[i], "sound")) sound = true;
		else if (!strcmp(argv[i], "packets")) net = true;
		else if (!strcmp(argv[i], "again") && i + 1 < argc) again = atoi(argv[++i]);
	}
	if (argc < 5 || (w = atoi(argv[2])) <= 0 || (h = atoi(argv[3])) <= 0 || (fps = atoi(argv[4])) <= 0) {
		fprintf(stderr, "usage: zyvideo-bench STREAM W H FPS [low-delay] [draw] [beside | sound | packets] [again N]\n");
		return 2;
	}
	hevc = strlen(argv[1]) > 5 && !strcmp(argv[1] + strlen(argv[1]) - 5, ".hevc");
	if (!(in = fopen(argv[1], "rb")) || !(data = malloc(64u << 20)) || !(bytes = fread(data, 1, 64u << 20, in))) {
		fprintf(stderr, "zyvideo-bench: %s cannot be read\n", argv[1]);
		return 2;
	}
	fclose(in);
	for (b = 0; b + 3 < bytes && n < UNITS; b++) {
		const unsigned char *d = data + b;

		if (d[0] == 0 && d[1] == 0 && d[2] == 1 && (hevc ? ((d[3] >> 1) & 0x3f) == 35 : (d[3] & 0x1f) == 9))
			at[n++] = b && !d[-1] ? b - 1 : b;
	}
	at[n] = bytes;
	/* The facts are what this run is for, so none are asked */
	unsetenv("ZY_FACTS");
	if (!(app = zy_open(&config))) {
		fprintf(stderr, "zyvideo-bench: %s\n", zy_error());
		return 1;
	}
	if ((sound && !sound_beside()) || (net && !packets_beside())) return 1;
	printf("%s: %d units, %.1f Mbit/s\n", argv[1], n, n ? (double)bytes * 8 * fps / n / 1e6 : 0.0);
	for (paced = 0; paced <= (low ? again : 0); paced++) {
		zy_video *v = zy_video_open(app, hevc ? ZY_CODEC_HEVC : ZY_CODEC_H264, w, h, low ? ZY_VIDEO_LOW_DELAY : 0);
		int pictures = 0, drawn = 0, refused = 0, over = 0;
		const long bytes_0 = atomic_load(&g_bytes), packets_0 = atomic_load(&g_packets), sound_0 = atomic_load(&g_sound);
		const double begun = now_ms();
		double took;

		if (!v) {
			fprintf(stderr, "zyvideo-bench: %s\n", zy_video_error());
			return 1;
		}
		for (i = 0; i <= n; i++) {
			const zy_picture *p;
			double t;

			if (paced && i < n) {
				const double due = begun + i * 1000.0 / fps, left = due - now_ms();
				const struct timespec nap = { 0, (long)(left * 1e6) };

				if (left > 0) nanosleep(&nap, NULL);
			}
			t = now_ms();
			/* The end, and with it the pictures still held back */
			if (i == n) zy_video_put(v, NULL, 0, 0);
			else if (!zy_video_put(v, data + at[i], at[i + 1] - at[i], i)) refused++;
			while ((p = zy_video_take(v))) {
				const double out = now_ms() - t;

				if (pictures < UNITS) out_ms[pictures++] = out;
				if (draw) {
					t = now_ms();
					SDL_RenderCopy(zy_renderer(app), p->texture, NULL, NULL);
					SDL_RenderFlush(zy_renderer(app));
					if (drawn < UNITS) {
						draw_ms[drawn] = now_ms() - t;
						both_ms[drawn] = out + draw_ms[drawn];
						if (both_ms[drawn++] > 1000.0 / fps) over++;
					}
					SDL_RenderPresent(zy_renderer(app));
				}
			}
		}
		took = now_ms() - begun;
		printf("  %-9s %s %4d pictures, %d refused, %6.1f a second", low ? "low-delay" : "normal", paced ? "paced " : "flat out",
		       pictures, refused, pictures * 1000.0 / took);
		spread("out", out_ms, pictures);
		spread("draw", draw_ms, drawn);
		spread("both", both_ms, drawn);
		if (drawn) printf("  %d over %.1f ms", over, 1000.0 / fps);
		if (sound || net)
			printf("  beside %.0f%% of the sound and %.1f Mbit/s in %ld packets",
			       (double)(atomic_load(&g_sound) - sound_0) * 100.0 / (48.0 * took),
			       (double)(atomic_load(&g_bytes) - bytes_0) * 8.0 / 1000.0 / took, atomic_load(&g_packets) - packets_0);
		printf("\n");
		fflush(stdout);
		zy_video_close(v);
	}
	zy_close(app);
	return 0;
}
