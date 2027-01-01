// SPDX-License-Identifier: GPL-3.0-only
// A native seat-0 DS and a local length-prefixed pipe to the Worker test.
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
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "native DS test failed at %d\n", __LINE__); exit(1); } } while (0)

static atomic_bool done;
static bool environment(unsigned cmd, void *data) {
    (void)data;
    return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT || cmd == RETRO_ENVIRONMENT_SET_VARIABLES ||
           cmd == RETRO_ENVIRONMENT_SET_MEMORY_MAPS;
}
static void poll_pad(void) {}
static int16_t button(unsigned port, unsigned device, unsigned index, unsigned id) {
    return !port && device == RETRO_DEVICE_JOYPAD && !index && id == RETRO_DEVICE_ID_JOYPAD_A;
}
static size_t audio(const int16_t *p, size_t n) { (void)p; return n; }
static void video(const void *p, unsigned w, unsigned h, size_t pitch) {
    CHECK(p && w == 256 && h == 384 && pitch == 1024);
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

int main(int argc, char **argv) {
    int fd[2];
    pthread_t reader;
    CHECK(argc >= 2 && argc <= 4);
    const int count = argc == 4 ? atoi(argv[3]) : 120;
    CHECK(count >= 8 && count <= 36000);
    if (argc == 2) {
        CHECK(!socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fd));
    } else {
        struct sockaddr_un address = { .sun_family = AF_UNIX };
        CHECK(strlen(argv[2]) < sizeof address.sun_path);
        strcpy(address.sun_path, argv[2]);
        fd[0] = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        CHECK(fd[0] >= 0 && !connect(fd[0], (const struct sockaddr *)&address, sizeof address));
    }
    retro_set_environment(environment);
    retro_set_input_poll(poll_pad);
    retro_set_input_state(button);
    retro_set_audio_sample_batch(audio);
    retro_set_video_refresh(video);
    retro_init();
    CHECK(retro_zypernet_radio(fd[0], 0));
    struct retro_game_info game = { .path=argv[1] };
    CHECK(retro_load_game(&game));
    if (argc == 2) {
        setvbuf(stdin, NULL, _IONBF, 0);
        CHECK(write(1, "GO", 2) == 2 && getchar() == 'G');
        CHECK(!pthread_create(&reader, NULL, bridge, &fd[1]));
    }
    int64_t started = now_us();
    for (int frame = 0; frame < count; ++frame) {
        int64_t left = started + frame*16715LL - now_us();
        if (left > 0) usleep(left);
        retro_run();
        CHECK(retro_zypernet_radio_alive());
    }
    const uint32_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
    CHECK(ram && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) >= 0x10000c);
    fprintf(stderr, "RADIO counted=%u missed=%u elapsed_us=%lld\n", ram[0x40001], ram[0x40002],
            (long long)(now_us()-started));
    CHECK(ram[0x40001] > 0);
    atomic_store(&done, true);
    retro_unload_game();
    retro_deinit();
    if (argc == 2) CHECK(!pthread_join(reader, NULL));
    return 0;
}
