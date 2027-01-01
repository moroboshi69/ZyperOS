/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_LINK_H
#define ZYPEROS_LINK_H

/* The Link Cable: a Game Boy or Game Boy Color game on two handhelds (two
 * Pixel 2s, two Bricks, or one of each), linked as by the cable, over the
 * handhelds' own Wi-Fi (DESIGN.md 11.72).
 *
 *   ZyperNet    the connection (src/zypernet/cable.h): its program meets the
 *               other handheld's, hands the connection to the launcher and
 *               ends, and the launcher hands it to the game and keeps it too
 *   Gambatte    the cable: two bytes each way a transfer, over the
 *               connection that it is given (mk/patches/gambatte-link.patch)
 *   the host    makes its own network, as a multiplayer guest's (src/hotspot.h), a
 *               name of its own (ZyperOS-Link-, its model and its radio's
 *               last two bytes) and a code of four digits made new from the
 *               kernel's random each time it hosts ("4821"), which its page
 *               shows; the network's WPA2 password is the code behind a
 *               fixed prefix (link_passphrase), as WPA2 wants eight
 *               characters at least
 *   the joiner  finds that name in a Wi-Fi scan, the player types the four
 *               digits the host shows, and it joins for the game's time
 *               (nothing saved); its Wi-Fi comes back as it was
 *
 * Four digits are quick to type, and I chose them knowing what they
 * cost: someone near who captures the handshake tries the ten thousand
 * codes offline in seconds. So the link's network carries nothing else of
 * the launcher's: ZyperNet listens on the link's own address alone, and while
 * the link holds the radio (link_holds_radio) Developer Mode's SSH over
 * Wi-Fi and its zyperos.local stop (src/sshlink.h's `link` fact). File
 * Transfer's server and the page for a browser never run with it (no File Transfer
 * in a game, no guest in a browser on a linked Game Boy), and the kernel has no
 * netfilter for a firewall (plastron's linux.config: CONFIG_NETFILTER is not set).
 *
 * A lost link. Both launchers keep the connection their games play over, and
 * the kernels at its two ends ask each other once a second, whatever the games
 * do: a menu, and a game that waits on the other one, is never a lost link. Its
 * close at the other end is the other one gone by itself (its game ended, or its
 * player stopped). Nothing from it for LINK_LOST_MS, the cable out, the
 * hotspot gone or this handheld's address on that network gone is the link
 * lost. Either is said once over the game, and the connection is cut, so a
 * core waiting on the other in its read is let go at once. The core holds its
 * game as it reads the link's end (PAUSED for=linklost), and the player
 * chooses Link Again, Keep Playing or Quit (link_lost_ask, src/link_screen.h).
 *
 * A menu on one pauses both games (DESIGN.md 11.72): Gambatte's link waits
 * for the other's answer inside the game's frame, so a game whose other one
 * paused stood still in that wait, and ten seconds later the core's own
 * timeout read the cable as pulled and the game reset itself (Double Dragon II
 * on an R36S, the Pixel 2's menu open). Now the paused one's core says HOLD in
 * the link's own stream and GO when it goes on, the other's Diatom pauses in
 * that wait (PAUSED for=link) until GO, and its launcher says the other one
 * paused.
 *
 * Or over one USB-C cable between two Pixel 2s, with no code and no Wi-Fi
 * adapter (LINK_CABLE, since 2026-11-22; plat_link_cable: the Pixel 2's,
 * the R36S's, the Brick's and the Smart Pro's). The Pixel 2's port has
 * no Type-C controller its software can talk to: its CC lines take either
 * side by themselves (a Mac's port met them on either, 2026-11-10), so on
 * a cable between two Pixel 2s each plug makes one of them the side that
 * gives power (plastron's usbrole: a plug that wants power) and the other
 * the side that waits for it, which sees nothing on its port at all until
 * it is fed. Which one is which is the plug's, not the player's. So the one
 * that gives power joins, first (link_cable_side, LINK_SIDE_GIVES): Join
 * makes its port the USB host for that plug (the USB Accessory answer,
 * through usbrole's safety rules, which never let both ends give power)
 * and it powers the other; fed, the other sees a computer's port on its
 * cable (LINK_SIDE_TAKES), and Host there binds the cable's network gadget
 * (NCM, at the host's own address, cableid.h), as USB File Transfer does.
 * Host first can never work: the side that gives power has no gadget the
 * other could feed, and the other has no cable to host on yet. The joiner
 * meets that network as it meets a phone's (cdc_ncm, src/phonelink.h),
 * takes the one address the host's udhcpd gives, and asks for the
 * other end of that address's /30, the host's, until the host answers, for
 * as long as the port gives power: the other player may still be on the way
 * to Host. Each handheld's address is its own, so the joiner never knows the
 * host's before its lease says it. The rest is the Wi-Fi's. The
 * cable is a closed link: nobody else is on it.
 *
 * Started from the in-game menu's Link Cable row over the paused game, on
 * for the rest of the game; every end of the game ends it (link_stop).
 *
 * No SDL and no system calls of its own: every process, network and
 * protocol action goes through link_ops, which src/link_screen.c fills with
 * the real ones and tools/link-check.c with fakes. */

#include <stdbool.h>

/* ---- what is fixed ------------------------------------------------------- */

/* The core the link is on (mGBA has none) */
#define LINK_CORE        "gambatte"
/* The host's address on its own network: the hotspot's (src/captive.h).
 * On the USB-C cable the host is the cable's network gadget, at its own
 * address (link_use_cable_self), and the joiner learns it from its lease. */
#define LINK_HOST_ADDR   "10.42.1.1"
/* The network's name: this, then the host's own name ("ZyperOS-Link-Pixel
 * 2 7F2A"), so a joiner lists a Brick as a Brick */
#define LINK_SSID_PREFIX "ZyperOS-Link-"
/* How a handheld is named to the other one: its model, as the profile's
 * short_name says it (link_use_model: "Pixel 2", "Brick"), a space and the
 * last two bytes of its address ("Pixel 2 7F2A"). The model at most
 * LINK_MODEL_MAX bytes, so the network's name fits WPA2's 32. */
#define LINK_MODEL_MAX   14

#define LINK_SSID_MAX    33
/* A radio's address as a scan says it, "02:1a:11:f0:7f:2a" */
#define LINK_BSSID_MAX   18
#define LINK_NAME_MAX    24
#define LINK_PASS_MAX    16
/* The host's code: four digits (link_code_typed), the joiner's number pad
 * as many places */
#define LINK_CODE_LEN    4
#define LINK_GAME_MAX    96
#define LINK_HOSTS_MAX   6
#define LINK_ADDR_MAX    16
/* Nothing from the other handheld for this long is a lost link. Its kernel
 * answers once a second while it is there, whatever its launcher and its game
 * do, a hotspot's start and a state's save too. */
#define LINK_LOST_MS     6000

/* Offered for a game of a system whose cores (`cores`, systems.cfg's comma
 * list: the Game Boy's and the Game Boy Color's "mgba,gambatte") have
 * Gambatte, whichever of them the game runs on, on a device with the
 * hotspot it is built on (`device`: plat_link_wifi, the Pixel 2 and the
 * Brick). My
 * decision of 2026-11-27: the row on mGBA too, which asks to restart the
 * game on Gambatte (CQ_LINK_GAMBATTE) before the page. */
bool link_offered(const char *cores, bool device);
/* The game runs on the link's core already: the page opens at once */
bool link_on_core(const char *core);

/* ---- the pure parts, for the check --------------------------------------- */

/* The last two bytes of an adapter's address ("aa:bb:cc:dd:7f:2a") as four
 * capitals, "7F2A"; "0000" for an address that is not one */
void link_tail(const char *mac, char out[5]);
/* With no adapter in (the USB-C cable), the handheld's own serial names it:
 * `mac` when it is an adapter's address, else one made from the last four
 * hex digits of `serial` ("0x8a6f1c2d" or "b0e3...1c2d": "00:00:00:00:1c:2d"),
 * so link_tail reads "1C2D" and the cable's host is no "Pixel 2 0000".
 * False, and `out` empty, when neither is one. */
bool link_mac_or_serial(const char *mac, const char *serial, char *out, unsigned n);
/* The network's name for a handheld's name, "ZyperOS-Link-Pixel 2 7F2A" */
void link_ssid(const char *name, char *out, unsigned n);
/* A handheld's name for its model and tail, "Pixel 2 7F2A", "Brick 0C11";
 * a model of none, or longer than LINK_MODEL_MAX or with a tab or a byte
 * that is no printable ASCII, is "ZyperOS" */
void link_name(const char *model, const char *tail, char *out, unsigned n);
/* The name of the handheld whose network `ssid` is, "Pixel 2 7F2A": the
 * prefix, a model (printable ASCII, LINK_MODEL_MAX at most), a space and
 * four capital hex digits. False for a network that is no link's. */
bool link_name_of_ssid(const char *ssid, char *out, unsigned n);
/* A code as the player typed it, as the host made it: four digits, spaces
 * and dashes dropped ("48 21" is "4821"). False, and `out` empty, for
 * anything else: no code the host makes. A security review of this
 * feature found its first password made from the network's name, which
 * anybody near could make too; the code is random now, and only the person
 * holding the other handheld sees it. */
bool link_code_typed(const char *typed, char *out, unsigned n);
/* The network's WPA2 password for a code: "zyperlink" and the four digits,
 * thirteen characters, as WPA2 wants eight at least. Both handhelds make
 * the same from the code; nothing of it comes from the network's name. */
void link_passphrase(const char *code, char *out, unsigned n);

/* Both addresses in one /24 (the host's network's) */
bool link_same_net(const char *a, const char *b);

typedef enum { LINK_ROLE_OFF, LINK_ROLE_HOST, LINK_ROLE_JOINER } link_role;

/* What the two meet on: the host's Wi-Fi network (an adapter in each), or
 * one USB-C cable between them; none with neither */
typedef enum { LINK_NONE, LINK_WIFI, LINK_CABLE } link_medium;
/* Which a start takes now: an adapter in is the Wi-Fi (the port holds it,
 * so there is no cable); else the cable when another device is on the port
 * (`cable_peer`: a plug that wants power, the port a host for one, or a
 * port that powers this one with data) */
link_medium link_medium_of(bool adapter_in, bool cable_peer);

/* This end of the USB-C cable, as the port tells it (see the top): the side
 * that gives power (`wants_power`, usbrole's plug that may be asked about,
 * or `host_now`, the port a host already), which joins; the side fed with
 * data (`fed_by_data`, a computer's port, SDP or CDP), which hosts; or
 * nothing seen (a Pixel 2 waiting to be fed looks like no cable). */
typedef enum { LINK_SIDE_NONE, LINK_SIDE_GIVES, LINK_SIDE_TAKES } link_side;
link_side link_cable_side(bool wants_power, bool host_now, bool fed_by_data);
/* Whether `side` may start Host (`host`) or Join on the cable: Join on the
 * side that gives power, Host on the side fed; the other choice can never
 * meet a Pixel 2 and is refused before it starts */
bool link_cable_choice_ok(link_side side, bool host);

/* ---- what it is done with ------------------------------------------------ */

typedef enum {
	LINK_OFF,
	LINK_HOST_STARTING,   /* the host's network is coming up */
	LINK_HOST_WAITING,    /* it is up; waiting for the other one */
	LINK_JOIN_LOOKING,    /* scanning for hosts, the list as it is found */
	LINK_JOIN_JOINING,    /* on a host's network, an address on its way */
	LINK_JOIN_ASKING,     /* asking the host */
	LINK_LINKED,
	LINK_LOST,            /* the other one went; what is up stays for link_stop */
	LINK_FAILED           /* a start that did not work: link_failure says why */
} link_state;

typedef enum {
	LINK_FAIL_NONE,
	LINK_FAIL_NETWORK,    /* the hotspot or a scan would not start */
	LINK_FAIL_JOIN,       /* the host's network could not be joined: most
	                       * likely a wrong code */
	LINK_FAIL_CODE,       /* what was typed is no code */
	LINK_FAIL_CABLE,      /* the cable's port would not be the host, or
	                       * stopped giving power (the cable out); or the
	                       * host's address never came on its gadget */
	LINK_FAIL_ANSWER,     /* on its network, and the host did not answer */
	LINK_FAIL_VERSION,    /* the other one has another version of ZyperOS */
	LINK_FAIL_GAME        /* the game would not take the link */
} link_failure;

/* What a notice over the game says: linked with the other one, the link
 * lost, or the other one left it (it stopped, or its game ended) */
typedef enum { LINK_NEWS_LINKED, LINK_NEWS_LOST, LINK_NEWS_LEFT } link_news;

/* A network a scan heard: its name, and its radio's address ("" when the
 * scan gives none: desk mode's stand-in). Two handhelds of one model whose
 * addresses end in the same two bytes host under one name, and their
 * radios tell them apart. */
typedef struct {
	char ssid[LINK_SSID_MAX];
	char bssid[LINK_BSSID_MAX];
} link_heard;

/* meet_poll's words: both are there, not yet, never, and another version */
typedef enum { LINK_MET, LINK_MEETING, LINK_UNMET, LINK_OTHER_VERSION } link_met;
/* heard's words, each below any time: the other one closed the connection, or
 * it is broken from here */
#define LINK_CLOSED (-1)
#define LINK_BROKEN (-2)

/* scan_poll's word for a scan that was to wait and then would not start */
#define LINK_SCAN_REFUSED (-2)

typedef struct {
	/* A new code, four digits from the kernel's random, each of the ten
	 * thousand as likely ("0093" too); false when there was no randomness */
	bool (*code)(char *out, unsigned n);
	/* The hotspot under a name and password of this file's, without its own
	 * DNS; its poll (a hotspot_state); its stop, which brings the Wi-Fi back
	 * (a second or two: only link_stop asks it) */
	bool (*hotspot_start)(const char *ssid, const char *pass);
	int  (*hotspot_poll)(void);
	void (*hotspot_stop)(void);
	/* A Wi-Fi scan not waited for, as wifi_scan_start, _poll and
	 * _take_named: the links' networks heard, one a radio, into `out`,
	 * their count. One asked for while Wi-Fi is being turned starts after
	 * that, in its poll, which says LINK_SCAN_REFUSED when it would not */
	bool (*scan_start)(void);
	int  (*scan_poll)(void);
	int  (*scan_take)(link_heard *out, int max);
	/* The host's network joined for the game's time, nothing saved, on
	 * its own radio (`bssid`, "" for whichever the supplicant picks): the
	 * start (false when it could not even ask), its poll (1 once an address
	 * is in hand, into `addr`; 0 not yet; -1 failed) and its end, the Wi-Fi
	 * as it was before the scan (blocking: only link_stop asks it, after a
	 * join or a scan alone) */
	bool (*join_start)(const char *ssid, const char *bssid, const char *pass);
	int  (*join_poll)(char *addr, unsigned n);
	void (*join_end)(void);
	/* ZyperNet's program started (src/zypernet/launcher/linkway.h): the host
	 * on its own address (`host` NULL), or the joiner at its own, for the
	 * host's; what the other one reads of this one; its poll, with the other
	 * one's `name` and `game` once both are there, and the connection is
	 * this one's then */
	bool (*meet)(const char *own, const char *host, const char *name, const char *game);
	link_met (*meet_poll)(char *name, unsigned namen, char *game, unsigned gamen);
	/* The game given the connection (true), or none any more */
	bool (*core)(bool on);
	/* How long ago the other handheld was last there, in ms, or a word of
	 * those above */
	int  (*heard)(void);
	/* The connection over for both games, and the program too. A core waiting
	 * in its read on the other one is let go at once. Nothing when there is
	 * neither. */
	void (*cut)(void);
	/* The cable. The host's end: the network gadget bound (true when it
	 * is) and let go after. The joiner's end: the port asked to be the host
	 * for the plug on it (false when usbrole may not: something gives power
	 * already, or nothing wants it), the network on it polled (1 once an
	 * address is in hand, into `addr`, with the other end of its /30, the
	 * host's, into `host`; 0 not yet; -1 none can come: the port no longer
	 * gives power, the cable out), and the end */
	bool (*cable_host_up)(void);
	void (*cable_host_down)(void);
	bool (*cable_join_start)(void);
	int  (*cable_join_poll)(char *addr, unsigned n, char *host, unsigned hn);
	void (*cable_join_end)(void);
	unsigned (*now)(void);
	/* A notice over the game; `peer` the other one's name */
	void (*notice)(link_news what, const char *peer);
	/* While linked on the cable: the cable out, read at once. The host's
	 * end (`host`): no power comes in any more, so its gadget has nobody;
	 * the joiner's: the port gives no power, or the other's network on it
	 * went (an R36S's port stays a host with nothing on it) */
	bool (*cable_out)(bool host);
	/* `addr` is on an interface of this handheld (the cable's gadget gets its
	 * own a moment after the bind) */
	bool (*here)(const char *addr);
} link_ops;

/* The ops (NULL keeps the ones in use), and this handheld's adapter address
 * ("aa:bb:...", NULL or "" for none known yet), which names it and its
 * network */
void link_use(const link_ops *ops, const char *mac);
/* This handheld's model in its name and its network's ("Pixel 2", "Brick":
 * the profile's short_name), before link_use or between two; the names are
 * made again with it */
void link_use_model(const char *model);

/* This handheld's own address on the cable (plat_cable_addr), where its
 * Host waits */
void link_use_cable_self(const char *addr);
/* The address the cable's joiner asks for: the host's,
 * as its lease says (cable_join_poll's `host`), or another for desk mode's
 * test against a stand-in host (ZYPEROS_DESK_LINK_HOST); NULL or no address
 * is the lease's again */
void link_use_cable_host(const char *addr);

/* Host: the network up (link_tick goes on), then waiting for the other one.
 * `game` is the title playing, for the other one's log. False, and
 * LINK_FAILED, when it could not start. Anything still up (a lost link, a
 * failure) is stopped first. Takes as long as the hotspot's start takes. */
bool link_host(const char *game);
/* The cable's Host: the network gadget bound, and waiting for the other
 * one on its own address (link_use_cable_self); no code. And its Join:
 * the port made the host for the plug, the cable's network and an address
 * on it, then the host its lease names asked. False,
 * and LINK_FAILED, when it could not start. */
bool link_host_cable(const char *game);
bool link_join_cable(const char *game);
/* Join: a scan, and its list as link_hosts says it, scanned again every
 * few seconds while it is looked at. Each host is a radio, so two under
 * one name are two rows; a host heard again keeps its place in the list,
 * and a new one comes after. False, and LINK_FAILED, when no scan would
 * start. */
bool link_join_look(const char *game);
/* The `i`th host of the list chosen, before its code is typed: held as it
 * is now (its name, network and radio), so the list scanned again under
 * the number pad never changes which host the code goes to. -1 lets it go
 * (the pad left with nothing typed). False for no such host. */
bool link_join_choose(int i);
/* The chosen host, with the code its page shows as the player typed it
 * (link_code_typed): its network joined on its own radio, then the host asked.
 * False for no host chosen, a code that is none, or a join that would not
 * start; a code that is none fails with LINK_FAIL_CODE. */
bool link_join_pick(const char *typed);

/* From every tick while it is on, in a game and in the screens over its
 * pause: the network coming up, the other one met, a lost link. Bounded:
 * never waits. */
void link_tick(unsigned now_ms);

/* The game read the link's end before this did (PAUSED for=linklost): lost
 * from here on, whatever the next tick would have read */
void link_ended(void);

/* The game is over, however it ended: no notice and nothing to Diatom from
 * here, and link_stop takes the rest down. */
void link_game_over(void);

/* Everything off: the connection, which tells the other one, the game's link
 * (unless the game is over), then the hotspot or the joined network, which
 * brings the Wi-Fi back. At every end of a game and from the page; nothing
 * when nothing is on. */
void link_stop(void);

/* ---- what the row and the pages say ------------------------------------- */

link_state   link_state_now(void);
link_failure link_failure_now(void);
link_role    link_role_now(void);
/* This handheld's name ("Pixel 2 7F2A") and the other one's ("" until
 * known) */
const char  *link_self_name(void);
const char  *link_peer_name(void);
/* The hosts the scan found, by name, and how many; whether a scan has
 * answered yet */
int          link_host_count(void);
const char  *link_host_name(int i);
bool         link_scanned(void);
/* The link has the radio: hosting, joined, or scanning for a host. While
 * it does, nothing else of the launcher's listens on Wi-Fi (Developer
 * Mode's SSH and zyperos.local stop: src/devmode_screen.c) */
bool         link_holds_radio(void);
/* A scan alone does not replace the current Wi-Fi network. */
bool         link_private_network(void);
/* What the link is on, LINK_NONE while off */
link_medium  link_medium_now(void);
/* The host's network is joined for the link: its stop is waited for, a second
 * or two, said on a panel first. The hotspot's is not (hotend.h). */
bool         link_owes_wifi(void);
/* The code this handheld's network takes while it hosts, "" otherwise:
 * its page shows it */
const char  *link_code(void);
/* The host being joined or asked (LINK_JOIN_JOINING, LINK_JOIN_ASKING) */
const char  *link_joining_name(void);

/* Changes when the radio owner is replaced during a confirmation. */
unsigned link_radio_session(void);
#endif
