/* SPDX-License-Identifier: MIT */
/* The internet, for an app the player allowed it: where the system's
 * certificates are, and a name looked up without the frame waiting.
 *
 * A lookup (getaddrinfo) can take as long as the network makes it, and no
 * call ends one. So each runs on a thread of its own that nobody waits
 * for: the app goes on, gets ZY_EV_LOOKUP when the answer is there, and
 * may leave a lookup at any time (zy_lookup_cancel, zy_close). A lookup
 * that was left ends by itself and frees what it holds; LOOKUP_MOST may be
 * under way or answered and not yet taken. */
#include "internal.h"

#include <SDL.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/ioctl.h>
#else
#include <ifaddrs.h>
#endif

#define LOOKUP_MOST 4
#define NAME_MOST   254     /* a host name's longest, and its end */
#define NAME_SAID   100     /* as much of it as an error says, so that the reason after it is whole */

enum { LOOKUP_FREE, LOOKUP_AT_WORK, LOOKUP_DONE, LOOKUP_SAID, LOOKUP_GIVEN };

/* One lookup: the app's and its thread's, under `net_lock`. The one of
 * the two that lets go of it last frees it. */
struct lookup {
	unsigned   id;
	int        state;
	bool       left;                /* the app does not wait for it any more */
	char       name[NAME_MOST + 1];
	int        port;
	zy_address found[ZY_LOOKUP_MOST];
	int        count;
	char       why[256];
};

struct zy_net {
	struct lookup *job[LOOKUP_MOST];
	unsigned       next;
	zy_net_state   state;       /* as it was last read */
	bool           read;        /* it was read once */
	Uint32         read_at;
};

/* How often the state is read for ZY_EV_NET */
#define STATE_EVERY_MS 1000

static pthread_mutex_t net_lock = PTHREAD_MUTEX_INITIALIZER;

const char *zy_ca_file(zy_app *app)
{
	/* Where a computer keeps the file: macOS and Alpine, Debian, Fedora */
	static const char *const known[] = {
		"/etc/ssl/cert.pem", "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
	};
	const char *env = getenv("ZY_CA_FILE");
	size_t i;

	if (!zy_allowed(app, "internet")) {
		zy__refuse("the app is not allowed the internet (asks internet in its manifest, and the player's yes)");
		return NULL;
	}
	if (env && *env) {
		if (access(env, R_OK) == 0) return env;
		zy__refuse("the certificates file %s cannot be read", env);
		return NULL;
	}
	/* On a handheld the system names its file, or there is none */
	if (!zy__on_handheld())
		for (i = 0; i < sizeof known / sizeof *known; i++)
			if (access(known[i], R_OK) == 0) return known[i];
	zy__refuse("no certificates file is known here (the env ZY_CA_FILE names one)");
	return NULL;
}

/* The network as it is now, for an app that has the internet.
 *
 * In a box nothing of netlink is there and /proc has no net, so what is
 * read is what a box does have: on a handheld the interfaces' own flags
 * under /sys/class/net, and their IPv4 addresses asked of an internet
 * socket. On a computer, the C library's list of them. */
static zy_net_state state_now(void)
{
	const char *said = getenv("ZY_NET_STATE");
	bool on = false, up = false;

	if (said && *said)
		return strcmp(said, "up") == 0 ? ZY_NET_UP : strcmp(said, "down") == 0 ? ZY_NET_DOWN : ZY_NET_OFF;
#ifdef __linux__
	{
		struct ifreq req[32];
		struct ifconf all;
		struct dirent *e;
		DIR *d = opendir("/sys/class/net");
		int fd, i, n;

		/* On: an interface that is no loopback is switched on */
		while (d && (e = readdir(d))) {
			char path[320], text[32] = "";
			unsigned long flags;
			FILE *f;

			if (e->d_name[0] == '.' || strcmp(e->d_name, "lo") == 0) continue;
			snprintf(path, sizeof path, "/sys/class/net/%s/flags", e->d_name);
			if (!(f = fopen(path, "r"))) continue;
			if (fgets(text, sizeof text, f) && ((flags = strtoul(text, NULL, 16)) & IFF_UP) && !(flags & IFF_LOOPBACK)) on = true;
			fclose(f);
		}
		if (d) closedir(d);
		/* Up: one of them runs and has an address */
		if ((fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)) >= 0) {
			memset(&all, 0, sizeof all);
			all.ifc_len = (int)sizeof req;
			all.ifc_req = req;
			n = ioctl(fd, SIOCGIFCONF, &all) == 0 ? all.ifc_len / (int)sizeof req[0] : 0;
			for (i = 0; i < n; i++) {
				struct ifreq one = req[i];

				if (req[i].ifr_addr.sa_family != AF_INET || ioctl(fd, SIOCGIFFLAGS, &one) != 0) continue;
				if ((one.ifr_flags & IFF_LOOPBACK) || !(one.ifr_flags & IFF_UP)) continue;
				on = true;
				if (one.ifr_flags & IFF_RUNNING) up = true;
			}
			close(fd);
		}
	}
#else
	{
		struct ifaddrs *all = NULL, *a;

		if (getifaddrs(&all) == 0) {
			for (a = all; a; a = a->ifa_next) {
				if ((a->ifa_flags & IFF_LOOPBACK) || !(a->ifa_flags & IFF_UP)) continue;
				on = true;
				if ((a->ifa_flags & IFF_RUNNING) && a->ifa_addr && a->ifa_addr->sa_family == AF_INET) up = true;
			}
			freeifaddrs(all);
		}
	}
#endif
	return up ? ZY_NET_UP : on ? ZY_NET_DOWN : ZY_NET_OFF;
}

zy_net_state zy_net(zy_app *app)
{
	if (!zy_allowed(app, "internet")) return ZY_NET_NOT_ALLOWED;
	if (!app->net && !(app->net = calloc(1, sizeof *app->net))) return state_now();
	app->net->state = state_now();
	app->net->read = true;
	app->net->read_at = SDL_GetTicks();
	return app->net->state;
}

bool zy_net_wanted(zy_app *app, bool wanted)
{
	/* A file the system names, there while the app wants the network: the
	 * system looks for it as it opens its menu over the app (zyrun's
	 * ZY_NET_WANTED, the box's own /tmp). No other place is written. */
	const char *file = getenv("ZY_NET_WANTED");
	int fd;

	if (!app) return false;
	if (!zy_allowed(app, "internet")) {
		zy__refuse("the app is not allowed the internet (asks internet in its manifest, and the player's yes)");
		return false;
	}
	if (!file || !*file) {
		zy__refuse("no menu over the app turns Wi-Fi on here (the system names its file in ZY_NET_WANTED)");
		return false;
	}
	app->net_wanted = wanted;
	if (!wanted) return unlink(file) == 0 || errno == ENOENT;
	fd = open(file, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
	if (fd < 0) return false;
	close(fd);
	return true;
}

/* Once a round of zy_poll: whether the state is another than the app was
 * last told, read a second apart at the most. Only for an app that asked
 * once (zy_net), so no app pays for what it does not use. */
bool zy__net_tick(zy_app *app)
{
	struct zy_net *net = app->net;
	zy_net_state now;

	if (!net || !net->read || app->modals || SDL_GetTicks() - net->read_at < STATE_EVERY_MS) return false;
	net->read_at = SDL_GetTicks();
	if (!zy_allowed(app, "internet") || (now = state_now()) == net->state) return false;
	net->state = now;
	return true;
}

static void *lookup_run(void *arg)
{
	struct lookup *j = arg;
	struct addrinfo hints, *all = NULL, *a;
	zy_address found[ZY_LOOKUP_MOST];
	char port[16], why[sizeof j->why] = "";
	const char *cut;
	int count = 0, rc;

	memset(&hints, 0, sizeof hints);
	memset(found, 0, sizeof found);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(port, sizeof port, "%d", j->port);
	/* The name and the port are the thread's own until it ends */
	cut = strlen(j->name) > NAME_SAID ? "..." : "";
	rc = getaddrinfo(j->name, port, &hints, &all);
	if (rc != 0) {
		snprintf(why, sizeof why, "%.*s%s was not found: %s", NAME_SAID, j->name, cut, gai_strerror(rc));
	} else {
		for (a = all; a && count < ZY_LOOKUP_MOST; a = a->ai_next) {
			if ((a->ai_family != AF_INET && a->ai_family != AF_INET6) || a->ai_addrlen > sizeof found[count].bytes) continue;
			memcpy(found[count].bytes, a->ai_addr, a->ai_addrlen);
			found[count].len = (unsigned)a->ai_addrlen;
			found[count].v6 = a->ai_family == AF_INET6;
			count++;
		}
		freeaddrinfo(all);
		if (!count) snprintf(why, sizeof why, "%.*s%s has no internet address", NAME_SAID, j->name, cut);
	}
	pthread_mutex_lock(&net_lock);
	if (j->left) {
		pthread_mutex_unlock(&net_lock);
		free(j);
		return NULL;
	}
	memcpy(j->found, found, sizeof found);
	j->count = count;
	memcpy(j->why, why, sizeof why);
	j->state = LOOKUP_DONE;
	pthread_mutex_unlock(&net_lock);
	return NULL;
}

/* Let go of the lookup at `slot`: freed here once it is answered, by its
 * thread where it is still under way. Called with the lock held. */
static void lookup_leave(struct zy_net *net, int slot)
{
	struct lookup *j = net->job[slot];

	if (!j) return;
	if (j->state == LOOKUP_AT_WORK) j->left = true;
	else free(j);
	net->job[slot] = NULL;
}

unsigned zy_lookup_start(zy_app *app, const char *name, int port)
{
	struct zy_net *net;
	struct lookup *j;
	pthread_attr_t attr;
	pthread_t thread;
	int slot;

	if (!app || !name || !*name) {
		zy__refuse("a lookup needs an app and a name");
		return 0;
	}
	if (!zy_allowed(app, "internet")) {
		zy__refuse("the app is not allowed the internet (asks internet in its manifest, and the player's yes)");
		return 0;
	}
	if (strlen(name) > NAME_MOST || port < 0 || port > 65535) {
		zy__refuse("a host name has %d characters at the most, and a port is 0 to 65535", NAME_MOST);
		return 0;
	}
	if (!app->net && !(app->net = calloc(1, sizeof *app->net))) {
		zy__refuse("no memory for a lookup");
		return 0;
	}
	net = app->net;
	pthread_mutex_lock(&net_lock);
	for (slot = 0; slot < LOOKUP_MOST && net->job[slot]; slot++)
		;
	pthread_mutex_unlock(&net_lock);
	if (slot == LOOKUP_MOST) {
		zy__refuse("%d lookups are under way or not yet taken: take or cancel one first", LOOKUP_MOST);
		return 0;
	}
	if (!(j = calloc(1, sizeof *j))) {
		zy__refuse("no memory for a lookup");
		return 0;
	}
	if (!++net->next) net->next = 1;
	j->id = net->next;
	j->state = LOOKUP_AT_WORK;
	j->port = port;
	snprintf(j->name, sizeof j->name, "%s", name);
	pthread_mutex_lock(&net_lock);
	net->job[slot] = j;
	pthread_mutex_unlock(&net_lock);
	/* Nobody waits for the thread: it ends when the network lets it */
	if (pthread_attr_init(&attr) != 0 || pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED) != 0 ||
	    pthread_create(&thread, &attr, lookup_run, j) != 0) {
		pthread_mutex_lock(&net_lock);
		net->job[slot] = NULL;
		pthread_mutex_unlock(&net_lock);
		free(j);
		zy__refuse("the lookup could not be started");
		return 0;
	}
	pthread_attr_destroy(&attr);
	return j->id;
}

/* The lookup `id`'s place, or -1. Called with the lock held. */
static int lookup_slot(struct zy_net *net, unsigned id)
{
	int i;

	for (i = 0; net && id && i < LOOKUP_MOST; i++)
		if (net->job[i] && net->job[i]->id == id) return i;
	return -1;
}

int zy_lookup_take(zy_app *app, unsigned id, zy_address *found, int room)
{
	struct zy_net *net = app ? app->net : NULL;
	struct lookup *j;
	int slot, count = 0;

	pthread_mutex_lock(&net_lock);
	slot = lookup_slot(net, id);
	j = slot >= 0 ? net->job[slot] : NULL;
	if (!j) {
		pthread_mutex_unlock(&net_lock);
		zy__refuse("no such lookup: it was taken or cancelled, or never started");
		return 0;
	}
	if (j->state == LOOKUP_AT_WORK) {
		pthread_mutex_unlock(&net_lock);
		zy__refuse("the lookup is still under way: its ZY_EV_LOOKUP has not come");
		return 0;
	}
	if (!j->count) zy__refuse("%s", j->why);
	for (; found && count < j->count && count < room; count++) found[count] = j->found[count];
	lookup_leave(net, slot);
	pthread_mutex_unlock(&net_lock);
	return count;
}

void zy_lookup_cancel(zy_app *app, unsigned id)
{
	struct zy_net *net = app ? app->net : NULL;
	int slot;

	pthread_mutex_lock(&net_lock);
	if ((slot = lookup_slot(net, id)) >= 0) lookup_leave(net, slot);
	pthread_mutex_unlock(&net_lock);
}

/* The lookup started longest ago that is in `state`. With the lock held. */
static struct lookup *lookup_oldest(struct zy_net *net, int state)
{
	struct lookup *old = NULL;
	int i;

	for (i = 0; i < LOOKUP_MOST; i++)
		if (net->job[i] && net->job[i]->state == state && (!old || (int)(net->job[i]->id - old->id) < 0)) old = net->job[i];
	return old;
}

bool zy__lookup_tick(zy_app *app)
{
	struct zy_net *net = app->net;
	struct lookup *j;

	/* A question or the keyboard is open: the answer is the app's, after it */
	if (!net || app->modals) return false;
	pthread_mutex_lock(&net_lock);
	if ((j = lookup_oldest(net, LOOKUP_DONE))) j->state = LOOKUP_SAID;
	pthread_mutex_unlock(&net_lock);
	return j != NULL;
}

unsigned zy__lookup_said(zy_app *app)
{
	struct zy_net *net = app->net;
	struct lookup *j;
	unsigned id = 0;

	if (!net) return 0;
	pthread_mutex_lock(&net_lock);
	if ((j = lookup_oldest(net, LOOKUP_SAID))) {
		j->state = LOOKUP_GIVEN;
		id = j->id;
	}
	pthread_mutex_unlock(&net_lock);
	return id;
}

void zy__net_close(zy_app *app)
{
	struct zy_net *net = app->net;
	int i;

	if (app->net_wanted) zy_net_wanted(app, false);
	if (!net) return;
	pthread_mutex_lock(&net_lock);
	for (i = 0; i < LOOKUP_MOST; i++) lookup_leave(net, i);
	pthread_mutex_unlock(&net_lock);
	free(net);
	app->net = NULL;
}
