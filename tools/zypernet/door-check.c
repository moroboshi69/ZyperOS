/* SPDX-License-Identifier: GPL-3.0-only */
/* Who may play from a browser, with no socket: make check-zypernet-web. The
 * door (src/zypernet/door.c) whoever knocks, and the network that the browser
 * server answers (web.c), which a computer's loopback cannot give web-check.py:
 * it has one address and one network. What it holds: the key and the PIN play;
 * only a whole PIN counts as a try; the fifth wrong one in all closes the PIN,
 * the right one too, and never the key; the next session has the same two and
 * the count goes on; a PIN closed by then is a new one; a line that is none is
 * refused; no door and a shut door; every PIN is four digits; and an address of
 * another network, or none, is refused. */
#include <stdio.h>
#include <string.h>

#include "../../src/zypernet/web.c"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char key[DOOR_KEY + 1], pin[DOOR_PIN + 1], no[DOOR_PIN + 1];

static door_says knocks(const char *said, int *left) { return door_knock(said, strlen(said), left); }

/* The line that the launcher keeps, taken apart as it does */
static void secrets(void)
{
	char line[DOOR_LINE];
	int wrong;

	door_line(line);
	CHECK(strlen(line) == DOOR_LINE - 1);
	CHECK(sscanf(line, "%32[0-9a-f] %4[0-9] %d", key, pin, &wrong) == 3 && strlen(key) == DOOR_KEY && strlen(pin) == DOOR_PIN);
	CHECK(wrong == door_wrong());
	memcpy(no, pin, sizeof no);
	no[3] = no[3] == '9' ? '0' : (char)(no[3] + 1);
}

static void five_in_all(void)
{
	char short_pin[DOOR_PIN], long_pin[DOOR_PIN + 2];
	int left;

	CHECK(door_new() && door_now() == DOOR_ASKS);
	secrets();
	CHECK(knocks(pin, &left) == DOOR_IN && knocks(key, &left) == DOOR_IN && !door_wrong());
	CHECK(knocks(no, &left) == DOOR_WRONG && left == 4);
	/* The start of it, more than it, nothing, and another key: no PIN, no try */
	snprintf(short_pin, sizeof short_pin, "%.3s", pin);
	snprintf(long_pin, sizeof long_pin, "%s0", pin);
	CHECK(knocks(short_pin, &left) == DOOR_WRONG && left == 4);
	CHECK(knocks(long_pin, &left) == DOOR_WRONG && left == 4);
	CHECK(knocks("", &left) == DOOR_WRONG && left == 4);
	CHECK(knocks("0123456789abcdef0123456789abcdef", &left) == DOOR_WRONG && left == 4);
	CHECK(door_wrong() == 1);
	/* The right one in between gives no new count */
	for (int k = 3; k > 0; k--) {
		CHECK(knocks(pin, &left) == DOOR_IN);
		CHECK(knocks(no, &left) == DOOR_WRONG && left == k);
	}
	CHECK(knocks(no, &left) == DOOR_CLOSED && left == 0 && door_wrong() == DOOR_MAX);
	CHECK(knocks(pin, &left) == DOOR_CLOSED && knocks(no, &left) == DOOR_CLOSED && door_wrong() == DOOR_MAX);
	CHECK(knocks(key, &left) == DOOR_IN);
}

static void the_next_session(void)
{
	char line[DOOR_LINE], was_key[sizeof key], was_pin[sizeof pin];
	int left;

	CHECK(door_new());
	secrets();
	memcpy(was_key, key, sizeof key);
	memcpy(was_pin, pin, sizeof pin);
	knocks(no, &left);
	knocks(no, &left);
	door_line(line);
	CHECK(door_new());
	secrets();
	CHECK(strcmp(key, was_key));
	CHECK(door_again(line) && door_wrong() == 2);
	secrets();
	CHECK(!strcmp(key, was_key) && !strcmp(pin, was_pin));
	CHECK(knocks(no, &left) == DOOR_WRONG && left == 2);
	knocks(no, &left);
	knocks(no, &left);
	door_line(line);
	/* Closed: a new PIN with a count of its own, the key as it was. One in ten
	 * thousand is the old PIN again, so several are drawn. */
	int same = 0;
	for (int k = 0; k < 8; k++) {
		CHECK(door_again(line) && door_wrong() == 0);
		secrets();
		CHECK(!strcmp(key, was_key));
		same += !strcmp(pin, was_pin);
	}
	CHECK(same < 3);
}

static void no_line_no_door(void)
{
	static const char *const bad[] = {
		"", "0123456789abcdef0123456789abcdef", "0123456789abcdef0123456789abcdef 407 0",
		"0123456789abcdef0123456789abcdef 40711 0", "0123456789abcdef0123456789abcdef 4071 6",
		"0123456789abcdef0123456789abcdef 4071 -", "0123456789abcdef0123456789abcdeg 4071 0",
		"0123456789ABCDEF0123456789ABCDEF 4071 0", "0123456789abcdef0123456789abcdef 4071 0 ",
		"0123456789abcdef0123456789abcdef 4071 12",
	};
	int left;

	for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) CHECK(!door_again(bad[k]) && door_now() == DOOR_SHUT);
	CHECK(door_again("0123456789abcdef0123456789abcdef 4071 0") && knocks("4071", &left) == DOOR_IN);
	/* Shut: neither of the two, nor nothing at all, which both now are */
	door_shut();
	CHECK(door_now() == DOOR_SHUT && knocks("4071", &left) == DOOR_WRONG);
	CHECK(knocks("0123456789abcdef0123456789abcdef", &left) == DOOR_WRONG && door_knock("\0\0\0\0", 4, &left) == DOOR_WRONG);
	door_open();
	CHECK(door_now() == DOOR_OPEN && !door_wrong());
}

static void this_network(void)
{
	static const struct { const char *own, *mask, *from; bool in; } cases[] = {
		{ "192.168.1.20", "255.255.255.0", "192.168.1.77", true },
		{ "192.168.1.20", "255.255.255.0", "192.168.2.77", false },
		{ "192.168.1.20", "255.255.252.0", "192.168.2.77", true },
		{ "10.42.7.1", "255.255.255.252", "10.42.7.2", true },       /* the USB cable's */
		{ "10.42.7.1", "255.255.255.252", "10.42.7.6", false },
		{ "10.42.1.1", "255.255.255.0", "192.168.1.5", false },      /* the hotspot's, from the Wi-Fi */
		{ "10.42.1.1", "255.255.255.0", "", false },
		{ "10.42.1.1", "255.255.255.0", "fe80::1", false },
	};

	for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
		inet_pton(AF_INET, cases[k].own, &web.own);
		inet_pton(AF_INET, cases[k].mask, &web.mask);
		CHECK(near(cases[k].from) == cases[k].in);
	}
	CHECK(!near(NULL));
}

int main(void)
{
	five_in_all();
	the_next_session();
	no_line_no_door();
	this_network();
	if (fails) return 1;
	puts("zypernet door: ok");
	return 0;
}
