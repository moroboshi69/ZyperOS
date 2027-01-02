// SPDX-License-Identifier: GPL-3.0-only
// A native DS in a broker session, or a local pipe to the Worker test.
// ROM SOCKET FRAMES SEAT CONTROL_FD adds the timing.py start/end barriers.
// Neither barrier exchanges game state or intervenes between frames.
// SOCKET - is the local pipe, for a match of FRAMES (match.cjs). With --client
// after it, the other end holds A. ZN_DS_FPS is this console's own speed, and
// ZN_DS_STOP "MS EVERY" a stop of it before each so many frames.
#include "libretro.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

extern bool retro_zypernet_radio(int, unsigned);
extern bool retro_zypernet_radio_alive(void);
extern bool retro_zypernet_radio_rest(unsigned);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "native DS test failed at %d\n", __LINE__); exit(1); } } while (0)

static atomic_bool done;
static unsigned seat;
static bool browser_host;
static bool environment(unsigned cmd, void *data) {
    (void)data;
    return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT || cmd == RETRO_ENVIRONMENT_SET_VARIABLES ||
           cmd == RETRO_ENVIRONMENT_SET_MEMORY_MAPS;
}
/* Monotonic input-poll to corresponding video callback, including stalls
 * inside retro_run and the calls that only wait for the other console. This
 * is not a physical button-to-panel measurement. */
static int64_t now_us(void);
static int64_t polled, *latency;
static int samples, capacity;
static int cmp_us(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}
static void poll_pad(void) { if (!polled) polled = now_us(); }
static int16_t button(unsigned port, unsigned device, unsigned index, unsigned id) {
    return !seat && !browser_host && !port && device == RETRO_DEVICE_JOYPAD && !index && id == RETRO_DEVICE_ID_JOYPAD_A;
}
static size_t audio(const int16_t *p, size_t n) { (void)p; return n; }
static void video(const void *p, unsigned w, unsigned h, size_t pitch) {
    if (!p) return;     // the last picture again: this frame is not over
    if (latency) {
        CHECK(polled && samples < capacity);
        latency[samples++] = now_us() - polled;
        polled = 0;
    }
    CHECK(w == 256 && h == 384 && pitch == 1024);
}

static void *bridge(void *arg) {
    int fd = *(int *)arg;
    struct pollfd f[] = {{0, POLLIN, 0}, {fd, POLLIN, 0}};
    uint8_t buf[2066];
    for (;;) {
        int r = poll(f, 2, 15000);
        if (r < 0 && errno == EINTR) continue;
        CHECK(r > 0);
        if (f[1].revents) {
            ssize_t n = recv(fd, buf+2, 2064, 0);
            if (n <= 0 && atomic_load(&done)) return NULL;
            CHECK(n >= 16 && n <= 2064);
            buf[0] = n >> 8;
            buf[1] = n;
            CHECK(write(1, buf, n+2) == n+2);
        }
        if (f[0].revents) {
            CHECK(fread(buf, 1, 2, stdin) == 2);
            int n = buf[0]*256 + buf[1];
            CHECK(n >= 16 && n <= 2064 && fread(buf, 1, n, stdin) == (size_t)n);
            if (send(fd, buf, n, MSG_NOSIGNAL) != n) {
                CHECK(atomic_load(&done));
                return NULL;
            }
        }
    }
}

static int64_t now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec*1000000LL + t.tv_nsec/1000;
}

/* One local packet per barrier. A controller that exits or never releases
 * the final frame cannot hold a process indefinitely. */
static void barrier(int fd, void *message, size_t n) {
    struct pollfd p = { fd, POLLIN, 0 };
    CHECK(poll(&p, 1, 10000) == 1);
    CHECK(recv(fd, message, n, MSG_DONTWAIT | MSG_TRUNC) == (ssize_t)n);
}

/* After both snapshots, only the host unloads. Its adapter emits OFF.
 * The guest checks the actual radio record and acknowledges it on the
 * test channel. Only then does the host close the transmit half. Both
 * consoles drain to EOF without advancing another emulated frame. */
static void drain(int fd, int control, bool guest) {
    uint8_t packet[2064];
    bool off = false;
    int64_t until = now_us() + 5000000;
    for (;;) {
        int64_t left = until - now_us();
        struct pollfd p = { fd, POLLIN, 0 };
        CHECK(left > 0 && poll(&p, 1, (int)((left + 999) / 1000)) == 1);
        ssize_t n = recv(fd, packet, sizeof packet, MSG_DONTWAIT | MSG_TRUNC);
        if (!n) break;
        CHECK(n >= 16 && n <= 2064 && !memcmp(packet, "DS\3", 3));
        if (guest && packet[3] == 5) {
            CHECK(!off && n == 16 && packet[4] == 0 && packet[5] == 255);
            CHECK(send(control, "OFF", 3, MSG_NOSIGNAL) == 3);
            off = true;
        }
    }
    CHECK(!guest || off);
}

static int room(const char *path) {
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    CHECK(strlen(path) < sizeof address.sun_path);
    strcpy(address.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    CHECK(fd >= 0 && !connect(fd, (const struct sockaddr *)&address, sizeof address));
    return fd;
}

int main(int argc, char **argv) {
    int fd[2];
    pthread_t reader;
    CHECK(argc >= 2 && argc <= 6);
    if (argc == 5) {
        CHECK(!strcmp(argv[4], "--client"));
        browser_host = true;  // Keep radio seat 0. Release A at boot.
    }
    int control = -1;
    if (argc == 6) {
        CHECK(!strcmp(argv[4], "0") || !strcmp(argv[4], "1"));
        seat = argv[4][0] - '0';
        control = atoi(argv[5]);
        CHECK(control >= 3);
    }
    const int count = argc >= 4 ? atoi(argv[3]) : 120;
    CHECK(count >= 8 && count <= 36000);
    const bool piped = argc == 2 || !strcmp(argv[2], "-");
    if (piped || browser_host) CHECK(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fd));
    else fd[0] = room(argv[2]);
    retro_set_environment(environment);
    retro_set_input_poll(poll_pad);
    retro_set_input_state(button);
    retro_set_audio_sample_batch(audio);
    retro_set_video_refresh(video);
    retro_init();
    CHECK(retro_zypernet_radio(fd[0], seat));
    struct retro_game_info game = { .path=argv[1] };
    CHECK(retro_load_game(&game));
    if (browser_host && !piped) {
        /* The browser's DS starts as this one comes into the room, and the
         * parent in association.s calls its client once, in its third frame.
         * So be ready for it: the game first, then the room. */
        int in = room(argv[2]);
        CHECK(!fcntl(in, F_SETFL, O_NONBLOCK) && dup2(in, fd[0]) == fd[0]);
        close(in);
        close(fd[1]);
    }
    if (piped) {
        setvbuf(stdin, NULL, _IONBF, 0);
        CHECK(write(1, "GO", 2) == 2 && getchar() == 'G');
        CHECK(!pthread_create(&reader, NULL, bridge, &fd[1]));
    }
    if (control >= 0) {
        struct retro_system_info info;
        retro_get_system_info(&info);
        CHECK(!strcmp(info.library_name, "DSperate ZyperNet") && info.need_fullpath);
        CHECK(send(control, "R", 1, MSG_NOSIGNAL) == 1);
        int64_t at;
        barrier(control, &at, sizeof at);
        if (at > 0) {
            struct timespec target = { at/1000000, (at%1000000)*1000 };
            int r;
            do r = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, NULL);
            while (r == EINTR);
            CHECK(!r);
        }
    }
    capacity = count;
    latency = calloc(count, sizeof *latency);
    CHECK(latency);
    int64_t started = now_us(), from = started, last = 0;
    if (control >= 0) CHECK(send(control, &started, sizeof started, MSG_NOSIGNAL) == sizeof started);
    const double period = getenv("ZN_DS_FPS") ? 1e6 / atof(getenv("ZN_DS_FPS")) : 16715;
    int stop = 0, every = 1;
    if (getenv("ZN_DS_STOP")) CHECK(sscanf(getenv("ZN_DS_STOP"), "%d %d", &stop, &every) == 2 && every > 0);
    for (int frame = 0; frame < count; ++frame) {
        int64_t left = from + (int64_t)(frame*period) - now_us();
        if (left > 0 && retro_zypernet_radio_rest((unsigned)left)) from = now_us() - (int64_t)(frame*period);
        if (stop && frame && frame % every == 0) usleep(stop*1000);
        if (control >= 0 && frame == count - 1) last = now_us();
        while (samples == frame) {
            retro_run();
            CHECK(retro_zypernet_radio_alive());
        }
    }
    int64_t elapsed = now_us() - started;
    CHECK(samples == count);
    qsort(latency, samples, sizeof *latency, cmp_us);
    int64_t p50 = latency[(samples-1)/2], p95 = latency[(samples*95-1)/100];
    free(latency);
    latency = NULL;
    fprintf(stderr, "POLL seat=%u p50_us=%lld p95_us=%lld\n", seat, (long long)p50, (long long)p95);
    const uint32_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
    CHECK(ram && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) >= 0x10000c);
    if (control >= 0) {
        /* The ARM7 fixture counts successful/missed slots on the host
         * and received commands/ACKs on the guest. Report even zero
         * replies: dropped slots are measurements, never grounds for retry. */
        char line[160], release;
        int n = snprintf(line, sizeof line, "%u %u %u %lld %lld %lld %lld %lld", seat, ram[0x40001], ram[0x40002],
                         (long long)started, (long long)(last - started), (long long)elapsed, (long long)p50, (long long)p95);
        CHECK(n > 0 && (size_t)n < sizeof line && send(control, line, (size_t)n, MSG_NOSIGNAL) == n);
        /* Each DS stands still for the other one, whose last frame can come
         * later. So both go on until the controller has the two lines. */
        struct pollfd p = { control, POLLIN, 0 };
        while (!poll(&p, 1, 0)) {
            retro_run();
            CHECK(retro_zypernet_radio_alive());
        }
        barrier(control, &release, 1);
        CHECK(release == 'Q');
        if (seat) CHECK(send(control, "S", 1, MSG_NOSIGNAL) == 1);
    } else if (argc > 2 && piped) {
        fprintf(stderr, "MATCH %u %u %u %u %lld\n", ram[0x40001], ram[0x40002], ram[0x40003], ram[0x40004], (long long)elapsed);
    } else if (browser_host) {
        fprintf(stderr, "RADIO commands=%u acks=%u\n", ram[0x40001], ram[0x40002]);
        CHECK(ram[0x40001] && ram[0x40002]);
    } else {
        fprintf(stderr, "RADIO counted=%u missed=%u elapsed_us=%lld\n", ram[0x40001], ram[0x40002],
                (long long)elapsed);
        CHECK(ram[0x40001] > 0);
    }
    atomic_store(&done, true);
    int held = -1;
    if (control >= 0) {
        if (seat) drain(fd[0], control, true);
        else CHECK((held = dup(fd[0])) >= 0);
    }
    retro_unload_game();
    if (held >= 0) {
        char release;
        barrier(control, &release, 1);
        CHECK(release == 'F' && !shutdown(held, SHUT_WR));
        drain(held, control, false);
        close(held);
    }
    retro_deinit();
    if (piped) CHECK(!pthread_join(reader, NULL));
    return 0;
}
