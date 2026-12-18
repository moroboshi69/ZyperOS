// ZyperOS Installer's page: a few steps, one choice on each, Back and Next
// under them and the track at the top that says where the player is. The
// steps, in order (FLOW): the handheld (each one the newest release has a
// card image for, and an image file's own); the card (list_cards every two
// seconds, so a card put in or taken out shows by itself); what to do
// (update it, erase it and install, or add PICO-8 and PortMaster to a card
// that has started); the R36S's board; which ZyperOS (the latest release, or
// an image file on this computer); the extras (the player's own PICO-8, the
// Raspberry Pi zip they bought, which goes on this card only, and PortMaster
// for use without Wi-Fi, for a device that runs ports: PortMaster's own full
// installer onto a started card, which the handheld installs from with no
// network); and the review, which names the card and its size before
// anything is written, and for an erase has a box to select. A step with
// nothing to ask for the choices made is skipped, never shown greyed
// (applies()); Next waits until the step on screen, and every one before it,
// is complete (problem()). Then the write with its progress ("progress" and
// "finished" events from the app), and how it ended. In the header, a chip
// when a newer installer is out, which on macOS and Windows updates the
// installer itself.
//
// Opened in a plain browser (no Tauri), it runs on made-up cards and a
// made-up write, to look at the design: demo() at the end.

"use strict";

const $ = (id) => document.getElementById(id);
const TAURI = window.__TAURI__ || null;
const invoke = TAURI ? TAURI.core.invoke : demo().invoke;
const listen = TAURI ? TAURI.event.listen : demo().listen;

// Every device the page knows, in its order: cards.rs's DEVICES, whose test
// the_page_has_the_same_devices holds this copy to it. Its name, its name in
// a sentence, whether its board is picked (boards), whether its system runs
// ports (ports: PortMaster's row), whether its images list closed files for
// the card (closed: the Brick's system's graphics and Wi-Fi files), the
// handheld whose card image it is written with (image: its own, or the one
// whose image carries it, the Brick's for the TrimUI Brick Pro, the R36S's for
// the Powkiddy RGB20S), and the line
// under its name (note). Which of them it offers is offered()'s
const DEVICES = /* devices */[
	{"id": "pixel2", "name": "GKD Pixel 2", "the": "the GKD Pixel 2", "boards": false, "ports": true, "closed": false, "image": "pixel2", "note": ""},
	{"id": "brick", "name": "TrimUI Brick", "the": "the TrimUI Brick", "boards": false, "ports": true, "closed": true, "image": "brick", "note": ""},
	{"id": "smartpro", "name": "TrimUI Smart Pro", "the": "the TrimUI Smart Pro", "boards": false, "ports": true, "closed": true, "image": "smartpro", "note": ""},
	{"id": "r36s", "name": "R36S", "the": "the R36S", "boards": true, "ports": true, "closed": false, "image": "r36s", "note": ""},
	{"id": "brickpro", "name": "TrimUI Brick Pro", "the": "the TrimUI Brick Pro", "boards": false, "ports": true, "closed": true, "image": "brick", "note": "TG4040 only"},
	{"id": "g350", "name": "BatleXP G350", "the": "the BatleXP G350", "boards": false, "ports": true, "closed": false, "image": "g350", "note": ""},
	{"id": "smartpros", "name": "TrimUI Smart Pro S", "the": "the TrimUI Smart Pro S", "boards": false, "ports": true, "closed": true, "image": "smartpros", "note": ""},
	{"id": "rgb20s", "name": "Powkiddy RGB20S", "the": "the Powkiddy RGB20S", "boards": false, "ports": true, "closed": false, "image": "r36s", "note": ""}
]/* /devices */;
const DEVICE = Object.fromEntries(DEVICES.map((d) => [d.id, d.name]));
const PORTS = Object.fromEntries(DEVICES.map((d) => [d.id, d.ports]));
const THE = Object.fromEntries(DEVICES.map((d) => [d.id, d.the]));
const BOARDS = Object.fromEntries(DEVICES.map((d) => [d.id, d.boards]));
const IMAGE_OF = Object.fromEntries(DEVICES.map((d) => [d.id, d.image]));
// A card with ZyperOS for `has` is one for handheld `d`: the same, or the one
// whose image carries `d` (a Brick Pro's card is the Brick's system with a
// line naming it)
const cardFor = (has, d) => has === d || has === IMAGE_OF[d];
// An image file is one for handheld `d`: its own, or one that carries it
// (its files for it are there: image.rs's carries)
const imageFor = (img, d) => img.device === d || (IMAGE_OF[d] === img.device && (img.carries || []).includes(d));
const CLOSED = Object.fromEntries(DEVICES.map((d) => [d.id, d.closed]));
// The devices this installer's own release carries (config/devices, which
// tools/release.sh builds an image of each for; cards.rs's test holds this
// copy to it). Every device stays in config/devices once it is there, so the
// newest release carries them too: they are released from the start, before
// GitHub answers and when it can't be reached, and the release only adds to
// them (a test kit's image of a device no release carries yet)
const CARRIED = /* carried-devices */["pixel2", "brick", "r36s", "smartpro", "g350", "smartpros"]/* /carried-devices */;
// The boards' groups, in the page's order (r36s.rs's BOARDS)
const BOARD_GROUPS = { common: "Most common", other: "Other boards", clone: "Clone boards", panel: "By panel" };
// The card's own panel, when no board is picked (r36s.rs's DEFAULT_PANEL)
const DEFAULT_PANEL = "4";
// A card this big is likely a drive, not a card: said on its row
const LARGE = 256e9;

// The home's systems, in the home's order (config/systems.cfg's sys lines:
// each one's tag and name), for the Systems step. The engines and apps, the
// ones with no console of their own, are the step's second group. Ports is
// there only for a device that runs ports
const SYSTEMS = /* systems */[
	{"tag": "A2600", "name": "Atari 2600", "color": "#D9822B"},
	{"tag": "GW", "name": "Game & Watch", "color": "#B89A5E"},
	{"tag": "COLECO", "name": "ColecoVision", "color": "#B3B9C4"},
	{"tag": "A5200", "name": "Atari 5200", "color": "#B4B9C2"},
	{"tag": "VECTREX", "name": "Vectrex", "color": "#2F6DB5"},
	{"tag": "SG1000", "name": "SG-1000", "color": "#D02630"},
	{"tag": "NES", "name": "NES", "color": "#C4443A"},
	{"tag": "MSX2", "name": "MSX2", "color": "#5A6FD8"},
	{"tag": "A7800", "name": "Atari 7800", "color": "#C8323A"},
	{"tag": "SMS", "name": "Master System", "color": "#C12216"},
	{"tag": "GB", "name": "Game Boy", "color": "#7E9B47"},
	{"tag": "MD", "name": "Genesis", "color": "#3E82D6"},
	{"tag": "PCE", "name": "TurboGrafx-16", "color": "#E8641E"},
	{"tag": "LYNX", "name": "Atari Lynx", "color": "#E7A23B"},
	{"tag": "GG", "name": "Game Gear", "color": "#00B589"},
	{"tag": "NEOGEO", "name": "Neo Geo", "color": "#D9A928"},
	{"tag": "SFC", "name": "SNES", "color": "#816EBA"},
	{"tag": "SEGACD", "name": "Sega CD", "color": "#2FA6B8"},
	{"tag": "3DO", "name": "3DO", "color": "#E31B23"},
	{"tag": "DOOM", "name": "Doom", "app": true, "color": "#FBA437"},
	{"tag": "32X", "name": "32X", "color": "#EC1D25"},
	{"tag": "SATURN", "name": "Saturn", "color": "#5B6AA8"},
	{"tag": "VB", "name": "Virtual Boy", "color": "#D0021B"},
	{"tag": "PS1", "name": "PlayStation", "color": "#B4B1AA"},
	{"tag": "NEOCD", "name": "Neo Geo CD", "color": "#A8742E"},
	{"tag": "N64", "name": "Nintendo 64", "color": "#2E8B3E"},
	{"tag": "NGP", "name": "Neo Geo Pocket", "color": "#C2478F"},
	{"tag": "GBC", "name": "Game Boy Color", "color": "#E0B23A"},
	{"tag": "WS", "name": "WonderSwan", "color": "#4E7FC1"},
	{"tag": "NGPC", "name": "Neo Geo Pocket Color", "color": "#00AA4F"},
	{"tag": "DC", "name": "Dreamcast", "color": "#F26522"},
	{"tag": "WSC", "name": "WonderSwan Color", "color": "#E05A9A"},
	{"tag": "J2ME", "name": "J2ME", "app": true, "color": "#E76F00"},
	{"tag": "GBA", "name": "Game Boy Advance", "color": "#6B5BD6"},
	{"tag": "SCUMMVM", "name": "ScummVM", "app": true, "color": "#00C832"},
	{"tag": "PKMINI", "name": "Pokémon Mini", "color": "#F2C230"},
	{"tag": "OPENBOR", "name": "OpenBOR", "app": true, "color": "#C32C12"},
	{"tag": "NDS", "name": "Nintendo DS", "color": "#B8BEC9"},
	{"tag": "PSP", "name": "PSP", "color": "#969CA9"},
	{"tag": "PICO8", "name": "PICO-8", "app": true, "color": "#29ADFF"},
	{"tag": "TIC80", "name": "TIC-80", "app": true, "color": "#41A6F6"},
	{"tag": "ARCADE", "name": "Arcade", "color": "#8E5BD8"},
	{"tag": "MAME", "name": "MAME", "color": "#6C7A89"},
	{"tag": "NAOMI", "name": "NAOMI", "color": "#F28C28"},
	{"tag": "AW", "name": "Atomiswave", "color": "#3AA0D8"},
	{"tag": "PRT", "name": "Ports", "app": true, "color": "#FF6FAE"}
]/* /systems */;

// The steps, in their order, and their names on the track. Past the review,
// the track has one more, the write (working and finished)
const FLOW = ["device", "setup", "card", "action", "board", "source", "systems", "games", "compress", "review"];
const TRACK = { device: "Handheld", setup: "Games", card: "Card", action: "What to do", board: "Board", source: "ZyperOS",
	systems: "Systems", games: "Add Files", compress: "Compress", review: "Review", write: "Write" };
// A shelf's name by its tag (SYSTEMS), for Add games
const SHELF_NAME = Object.fromEntries(SYSTEMS.map((s) => [s.tag, s.name]));

// The device picks, a card a device, from DEVICES: its picture, to scale
// with the others (its poster, once the site's list is in: readSite()), and
// its name under it, with In testing for one no release carries
// (released()), or one the site's list calls a test handheld ("test": true,
// testing()) though a release candidate carries it. All of them from the
// first frame (offered()), In testing on those this installer's release
// does not carry until the newest release says it has them too. The chosen
// one's picture turns into its model (renderModel())
for (const d of DEVICES) {
	const b = document.createElement("button");
	b.className = "pick";
	b.dataset.value = d.id;
	b.setAttribute("role", "radio");
	const pic = document.createElement("span");
	pic.className = "pic";
	pic.setAttribute("aria-hidden", "true");
	const shot = document.createElement("span");
	shot.className = "shot";
	pic.append(shot);
	const name = document.createElement("span");
	name.className = "pick-name";
	const b2 = document.createElement("b");
	b2.textContent = d.name;
	const test = document.createElement("span");
	test.className = "test";
	test.textContent = "In testing";
	test.hidden = CARRIED.includes(d.id);
	name.append(b2, test);
	// What a player checks before choosing it: the Brick Pro's TG4040
	if (d.note) {
		const note = document.createElement("span");
		note.className = "pick-note";
		note.textContent = d.note;
		name.append(note);
	}
	b.append(pic, name);
	document.querySelector("[data-group=device]").append(b);
}

const state = {
	// The screen (main, working, finished), and on main the step on it
	screen: "main",
	step: "device",
	cards: [],
	usage: {},
	// The Add games session kept as it goes (sessions, at the end): held
	// until the launch's question is answered; the last saved; a resume
	// under way ({ stage: "card" | "scan" | "review", card }); whether a send
	// of it is unfinished
	session: { held: true, saved: null, last: "", timer: 0, resume: null, unfinished: false },
	// No answer yet from the first look for cards: a slow system (diskutil
	// under load) can take seconds, and "put a card in" would be wrong
	listed: false,
	looking: false,
	// The card chosen. Past the Card step it stays chosen while it is out of
	// the computer, so the same card put back is the one chosen again
	cardId: null,
	// None until one is chosen, or a card with ZyperOS on it names it
	device: null,
	deviceByHand: false,
	source: "release",
	// The image downloading while the player chooses (prefetchSync): for
	// which image, and where it is ("prefetch" events)
	prefetchFor: null,
	// The handheld the player went on from (Next, a later step, a restored
	// session, Done): its image downloads from then; another chosen stops it
	deviceOk: null,
	prefetch: null,
	release: null,
	// The devices the release row installs (latest_zyperos): null until it
	// answers, and while GitHub can't be reached
	devices: null,
	releaseError: null,
	image: null,
	imageError: null,
	// The player's PICO-8 zip as check_pico8 found it ({path, name, version,
	// refused, bytes}), the name of one being checked, and why the file dialog
	// couldn't open
	pico8: null,
	pico8Checking: null,
	// PortMaster for use without Wi-Fi: on or off (off until clicked), and
	// PortMaster's latest release as portmaster_latest found it ({version,
	// bytes}), or why it couldn't
	portmaster: false,
	pmRelease: null,
	pmError: null,
	// The systems turned off on the Systems step, by tag: none, so every
	// system is on the home, until one is turned off
	systemsOff: new Set(),
	// update, fresh or add; none until chosen, or update when the card can
	// take it. Never fresh by itself: erasing is always the player's choice
	action: null,
	// Erase and install: "later", the handheld's first start sets up the
	// card (faster, and the default), or "now", set up here so games and
	// BIOS files can go on as part of the install
	setup: "later",
	actionByHand: false,   // the action picked on What to do, not guessed from the card
	// The review's box, selected for this card ("id size"), for an erase
	eraseFor: null,
	// The steps of the last write, for the track while it runs and after
	lastFlow: [],
	// The furthest step seen (its place in FLOW): the track goes back to any
	// step before it, and forward to one seen once every step before that one
	// is complete
	reached: 0,
	job: null,
	// Each device's boards (boards), by its id, for a device whose board is
	// picked; and the one picked: "not-sure", the card's own panel 4, until
	// another is
	boards: {},
	board: "not-sure",
	// A rumble motor the owner added (r36s.rs, MOTOR): ticked beside a
	// board that can take one (motorFits), off until it is
	motor: false,
	// Update over Flash Drive: the ZyperOS the handheld takes on its Update
	// Channel (handheld_release), by "<device> <channel>": {version} or
	// {error}, and the key being asked
	drive: {},
	driveAsking: null,
	// Add games (games.rs): the folders and files picked; the last look
	// through them (scan_games) and the card it was for; a look running and
	// how many files it has seen; the games selected, by id; the shelf chosen
	// for a game that has none, and whether the card has it there; the
	// shelves open; what the last send did. Compressing, as Beehive's
	// Compress page asks it: whether to, what disc games are made into by
	// default, the quality on the slider, each game's own choice by id
	// ({make, preset}), and the folder the compressed files are kept in
	// (none: deleted once on the card)
	games: { paths: [], scan: null, scanCard: null, scanning: false, progress: null, error: null, on: new Set(),
		shelf: {}, there: {}, open: new Set(), copied: null, bios: {},
		sort: { key: "name", dir: 1 }, sel: new Set(), anchor: null, tickAnchor: null, search: "", hideThere: false,
		// Computer | Card: the games to add, or the card's own (card_games),
		// read for the card and the read named (cardFor), again after a
		// write or Check it again (cardAsk)
		view: "add", cardGames: null, cardFor: null, cardAsk: 0, cardError: null, cardSort: { key: "name", dir: 1 },
		cardOn: new Set(), cardSel: new Set(), cardAnchor: null, cardTickAnchor: null, just: new Set(), justFirst: new Map(),
		art: { on: true, how: "missing", dl: new Map(), running: false, stop: false, kept: null, ask: false, said: "", bad: false },
		refused: new Map(), discsOpen: new Set(), biosFound: [], biosSkip: new Set(), checkCopies: false, biosAll: false, biosLooking: false, biosNote: null, biosAsk: null, biosDeleting: false,
		compress: true, make: "hive", preset: "handheld", own: {}, keep: false, keepDir: null, rest: null,
		// What of the EmulationStation lists beside the games goes with them
		media: { details: true, covers: true, videos: true, coverShrink: false, coverLevel: "balanced", videoShrink: false, videoLevel: "balanced" },
		// The encoder this computer has for videos (video_encoder): undefined
		// until asked, null for none
		encoder: undefined },
};

// ---- words ---------------------------------------------------------------

function plural(n, one, many) {
	return n.toLocaleString() + " " + (n === 1 ? one : many);
}

// Decimal, as a card's label is: a 64 GB card reads 64.0 GB, not 59.6
function size(bytes) {
	if (bytes >= 1e12) return (bytes / 1e12).toFixed(2) + " TB";
	if (bytes >= 1e9) return (bytes / 1e9).toFixed(1) + " GB";
	// A game can be a few KB (Add games); a card never is
	if (bytes > 0 && bytes < 1e6) return Math.max(1, Math.round(bytes / 1e3)) + " KB";
	return Math.round(bytes / 1e6) + " MB";
}
const MB = (n) => Math.round(n / 1e6).toLocaleString();

function zyperos() {
	if (state.source === "file" && state.image) return state.image.name;
	return state.release ? "ZyperOS " + state.release : "ZyperOS";
}

// "PICO-8 0.2.7", or "PICO-8" when neither its manual nor its zip's name says
function p8(version) {
	return version ? "PICO-8 " + version : "PICO-8";
}
const lower = (t) => t.charAt(0).toLowerCase() + t.slice(1);
// Whether version `a` ("1.1.0") comes before `b` ("1.1.1"); false when
// either isn't dotted numbers
function older(a, b) {
	const pa = a.split("."), pb = b.split(".");
	if (![...pa, ...pb].every((x) => /^\d+$/.test(x))) return false;
	for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
		const x = +(pa[i] || 0), y = +(pb[i] || 0);
		if (x !== y) return x < y;
	}
	return false;
}
// A message from the app as a sentence, its full stop added when it has none
const sentence = (t) => (/[.!?]$/.test(t) ? t : t + ".");
const NOT_MOUNTED = "The card's ZYPEROS volume is not mounted.";
// A handheld's Flash Drive (cards.rs's flash_drive): only the ZYPEROS part of
// the card in it, never the card. Shown with this, never chosen (cards.rs's
// FLASH_DRIVE, held to it by a test)
const FLASH_DRIVE = "This is the handheld's Flash Drive, which shows only the card's ZYPEROS partition. To install or update, insert the card in a card reader.";
const PM_FOLDER = "Roms/Ports/PortMaster-offline";
// "1 game", "12 games"
const gamesN = (n) => n.toLocaleString() + (n === 1 ? " game" : " games");
// What a card whose first start is still to come says of PortMaster's file

// A card not started yet has no games partition to name it by
function cardName(c) {
	if (c.device && !c.started) return "New " + DEVICE[c.device] + " card";
	return c.name || c.reader || "Card";
}

function contents(c) {
	const parts = [];
	if (c.games) parts.push(plural(c.games, "game", "games"));
	if (c.songs) parts.push(plural(c.songs, "song", "songs"));
	if (c.books) parts.push(plural(c.books, "audiobook", "audiobooks"));
	return parts;
}

// A handheld's Flash Drive whose handheld says what it is and takes
// updates: chosen for Update over Flash Drive (drive.rs), and for nothing
// else. Its handheld's note is null before a ZyperOS that writes it
function updatable(c) {
	return !!(c && c.flash_drive && c.handheld && !c.handheld.off);
}

// The handheld a card is for: what its system says, or on a Flash Drive
// what the handheld says of itself
function cardDevice(c) {
	return c ? c.device || (c.handheld && c.handheld.device) || null : null;
}

// "Stable" or "Test": the handheld's Update Channel
const channel = (h) => (h.test ? "Test" : "Stable");
const driveKey = (h) => h.device + " " + channel(h);

// A card that can be chosen: not locked, and no handheld's Flash Drive but
// one that can take an update
function choosable(c) {
	return !c.locked && (!c.flash_drive || !!c.handheld);
}

// One line for a card's row: what is on it, and the reader it is in
function describe(c) {
	const parts = [];
	if (c.flash_drive && !c.handheld) return [FLASH_DRIVE, true];
	if (c.flash_drive && c.handheld.off) return [c.handheld.off, true];
	if (c.flash_drive)
		return ["ZyperOS " + c.handheld.version + " for " + DEVICE[c.handheld.device] + " · its Flash Drive · "
			+ channel(c.handheld) + " channel", false];
	if (c.locked) return ["Locked: slide the switch on its side up", true];
	if (c.device) {
		const os = c.os || "ZyperOS";
		parts.push(os + (c.version ? " " + c.version : "") + " for " + DEVICE[c.device]);
		if (!c.started) parts.push("not started yet");
		else if (!c.volume) parts.push("games partition not mounted");
		else parts.push(contents(c).join(", ") || "no games yet");
		if (typeof c.pico8 === "string") parts.push(p8(c.pico8));
		if (c.portmaster) parts.push("PortMaster file");
	} else {
		parts.push("No ZyperOS on it");
		const has = contents(c);
		if (has.length) parts.push(has.join(", "));
	}
	if (c.reader && c.reader !== c.name) parts.push(c.reader);
	if (c.size_bytes > LARGE) return ["Large disk: make sure it is your card · " + parts.join(" · "), true];
	return [parts.join(" · "), false];
}

function selected() {
	return state.cards.find((c) => c.id === state.cardId) || null;
}

// The board picked, while the device is one whose board is picked (the
// R36S) and a system is written: null for every other device and for Add
// games and more
function boardFor(device, action) {
	const boards = state.boards[device];
	if (action === "games" || !boards || !boards.length) return null;
	return boards.find((b) => b.id === state.board) || boards[0];
}

// Whether a board can take a motor its owner added (r36s.rs, motor_fits): a
// genuine board on the R36S's own tree with no zy_board= line of its own and
// no handheld named, Not sure included
function motorFits(b) {
	return !!b && !b.clone && !b.parts && !b.handheld;
}

// The motor ticked, for the board a write takes (boardFor)
function motorFor(b) {
	return state.motor && motorFits(b);
}

// What the write is told: the board's id, and "+motor" when the motor
// goes (r36s.rs, pick)
function boardValue(b, motor) {
	return b ? b.id + (motor ? "+motor" : "") : null;
}

// The R36S's board by its name, with its panel where the name doesn't say it
// (a clone board's name always does)
function boardLabel(b) {
	return /panel/i.test(b.name) ? b.name : b.name + " · panel " + (b.panel || DEFAULT_PANEL);
}


// The devices to choose from: every one the page knows, so a tester finds a
// test handheld without an image file chosen first. One no release carries
// is In testing on its pick (released()), and its card comes from an image
// file: the Source step says the release has none for it
function offered() {
	return Object.keys(DEVICE);
}

// A device a release has a card image for: this installer's own release, or
// the newest one once GitHub answers. One with neither (a test handheld's,
// as the BatleXP G350's is) is in testing, and its pick says so
function released(d) {
	return CARRIED.includes(d) || !!(state.devices && state.devices.includes(d));
}

// In testing on its pick: no release carries it, or the site's list (its
// copy in 3d/devices.json, once read: readSite()) says it is a test
// handheld, as it says of one a release candidate carries before anyone has
// run it
function testing(d) {
	return !released(d) || !!(state.siteTests && state.siteTests.includes(d));
}

// Why an update can't be done on this card, or null if it can (or there is
// no card yet to ask about)
function updateBlocked(card) {
	if (!card) return null;
	if (card.flash_drive) return "To update the card itself, insert it in a card reader.";
	if (!card.device) return "There is no ZyperOS on this card to update.";
	if (!cardFor(card.device, state.device)) return otherDevice(card);
	return null;
}

// A card with ZyperOS for another handheld than the one chosen
function otherDevice(card) {
	return "This card is for " + THE[cardDevice(card)] + ": go back to Handheld to choose it.";
}

// Why this Flash Drive can't take the update, or null if it can
function driveBlocked(card) {
	if (!updatable(card)) return null;
	if (card.handheld.device !== state.device) return otherDevice(card);
	return null;
}

// A card Add games is offered for: a started card with ZyperOS, or a
// handheld's Flash Drive whose handheld left its note on it
// A card just set up here for its games (Add games now): its ZYPEROS
// partition opened where this computer doesn't open it itself, once it is
// seen, and once only; what went wrong said on the games step
function openGames(card) {
	if (!state.afterWrite || !card || card.volume || !card.started || state.opened) return;
	state.opened = true;
	invoke("open_games", { card: card.id }).then(
		() => refresh(),
		(e) => { state.openError = sentence(String(e)); render(); },
	);
}

// Add games now, ZyperOS just written: the working screen stays, the card's
// ZYPEROS partition is opened once this computer sees it (refresh, every
// two seconds as ever; openGames), and the games chosen before go on, the
// compressed ones taken as they are (resume: main.rs's Ahead)
function chainGames() {
	const job = state.job;
	state.chain = { picks: job.picks, job };
	state.afterWrite = true;
	state.games.cardAsk++;
	state.opened = false;
	state.openError = null;
	step("write");
	$("bar-fill").style.width = "100%";
	$("phase").textContent = "Opening ZYPEROS";
	$("detail").textContent = (job.action === "update" ? "ZyperOS is updated." : "ZyperOS is written.") + " Games are copied next.";
	refresh();
}

// Add games' working screen, for its own job and for the games after an
// erase (chainCard): its steps in the order they happen, the music's
// checkbox, and its headline. `pm`: PortMaster's download is a step of it
function gamesScreen(c, pm) {
	orderSteps();
	const li = (name) => $("steps").querySelector(`[data-step="${name}"]`);
	li("get").hidden = !pm;
	li("make").hidden = !c.made;
	li("write").hidden = false;
	$("step-write").textContent = "Copy";
	li("pico8").hidden = !(c.pico8 || c.gamesPico8);
	li("portmaster").hidden = !(c.portmaster || c.gamesPm);
	// each game's read-back is in its copy
	li("check").hidden = true;
	$("auto-music-row").hidden = !c.games.length;
	step(c.made && !makeOver() ? "make" : "write");
	gamesHead(c);
}

// Every game compressed (laneProgress)
function makeOver() {
	return !!(state.lanes && state.lanes.make && state.lanes.make.over);
}

// Add games' headline, as it stands: compressing and copying at once, then
// copying alone once every game is compressed (laneProgress), and again
// after PortMaster's download (progress)
function gamesHead(c) {
	if (!c.games.length) {
		$("phase").textContent = "Copying " + plural(c.bios.length, "BIOS file", "BIOS files") + " to Bios";
		$("detail").textContent = "Copies to the card's Bios folder.";
	} else if (c.made && !makeOver()) {
		$("phase").textContent = "Compressing " + gamesN(c.made) + " and copying " + gamesN(c.games.length) + ", at the same time";
		$("detail").textContent = "Converts games to .hive or .chd on this computer and verifies them. Other games are copied meanwhile.";
	} else {
		$("phase").textContent = "Copying " + gamesN(c.games.length);
		$("detail").textContent = copyWords("gamecopy");
	}
}

// The card seen again after the write (refresh): its partition opened, then
// the games sent
function chainCard(card) {
	const ch = state.chain;
	if (!ch || !card) return;
	if (state.openError) {
		state.chain = null;
		finish({ ok: false, cancelled: false, message: state.openError });
		return;
	}
	if (!card.volume) return openGames(card);
	state.chain = null;
	state.afterWrite = false;
	const c = { ...ch.job, action: "games", card, gamesNow: false, sending: true, resume: true, installed: true,
		updated: ch.job.action === "update" };
	state.job = { ...c, wrote: true, copied: false, pmCopied: false, phase: null, samples: [], started: ch.job.started, step: null };
	state.games.copied = null;
	$("working").classList.add("games");
	$("working-title").textContent = c.games.length ? "Adding your games" : "Adding your files";
	// (PortMaster's file was got before the write: the games job finds it
	// kept, no step of its own)
	gamesScreen(c, false);
	renderTrack(selected());
	$("copy-now").textContent = "Starting";
	sessionMark(true);
	invoke("start", { card: card.id, size: card.size_bytes, device: c.device, action: "games",
		image: null, pico8: c.gamesPico8 ? c.gamesPico8.path : null, portmaster: !!c.gamesPm, board: null, systemsOff: [],
		games: ch.picks || [], keep: c.keepDir, bios: c.bios, resume: true,
		scan: state.games.scan ? state.games.scan.id : null,
		media: mediaPick(), check: state.games.checkCopies })
		.catch((e) => finish({ ok: false, cancelled: false, message: String(e) }));
}

// No games now, after a card set up here: the finished screen
// a fresh install's, ZyperOS on it and the handheld's setup next
$("skip-games-b").addEventListener("click", () => {
	state.afterWrite = false;
	state.job = { ...(state.job || {}), action: "fresh", skipped: true, card: (state.job && state.job.card) || selected() };
	finish({ ok: true, cancelled: false, message: "" });
});

// After a write that set the card up here (Add games now): on to Add games
// for the same card, still in. The track starts again from the games
function toGames() {
	state.afterWrite = true;
	state.games.cardAsk++;
	state.opened = false;
	state.openError = null;
	state.action = "games";
	state.step = "games";
	state.reached = FLOW.indexOf("games");
	show("main");
	render();
	refresh();
}

function gamesAble(card) {
	return !!(card && !card.locked && (card.flash_drive ? card.handheld : card.device && card.started && card.os === "ZyperOS"));
}

// Why Add games can't be done on this card, or null if it can
function gamesBlocked(card) {
	if (!card) return null;
	const device = card.flash_drive ? card.handheld.device : card.device;
	if (!cardFor(device, state.device)) return otherDevice(card);
	if (!card.volume) return NOT_MOUNTED;
	return null;
}

// What the card can take, for each action: the default is Update, where it
// can be done; else nothing until the player chooses
function defaultAction(card) {
	if (updatable(card)) return state.device && !driveBlocked(card) ? "drive" : null;
	// A card with no system of this installer's on it: a new install
	if (card && !card.device && !card.flash_drive && state.device) return "fresh";
	return card && state.device && !updateBlocked(card) ? "update" : null;
}

// The player's PICO-8: a zip checked and good
function pico8Ok() {
	return !!(state.pico8 && !state.pico8.refused && !state.pico8Checking);
}

// PortMaster for use without Wi-Fi asked for, on a device that runs ports
function pmWanted() {
	return state.portmaster && !!PORTS[state.device];
}

// "664 MB"
function pmSize() {
	return state.pmRelease ? size(state.pmRelease.bytes) : "";
}

// ---- PICO-8 and PortMaster on Add Files (Add games and more) ----------------

// Whether Add Files offers them: Add games onto a card in a reader (not a
// Flash Drive), and Add games now
function extrasHere() {
	if (gamesWithWrite()) return true;
	const card = selected();
	return state.action === "games" && !!card && !card.flash_drive;
}
// What is added, as the game table's rows show them: [{ key, ... }]
function extraRows() {
	if (!extrasHere()) return [];
	const out = [];
	if (state.pico8Checking || state.pico8) {
		const z = state.pico8;
		out.push({ key: "pico8", name: state.pico8Checking || (z.version ? p8(z.version) : z.name), sys: "PICO-8",
			kind: "Your zip", ext: ".zip", bytes: z && z.bytes || 0,
			what: state.pico8Checking ? "Checking your PICO-8 zip" : z.refused || "",
			title: (z ? z.path : state.pico8Checking) + "\nInto Bios/PICO-8", warn: !!(z && z.refused) });
	}
	if (state.portmaster && PORTS[state.device]) {
		const r = state.pmRelease;
		out.push({ key: "pm", name: r ? "PortMaster " + r.version : "PortMaster", sys: "Ports", kind: "Download", ext: "",
			bytes: r ? r.bytes : 0, what: r ? "" : state.pmError ? sentence(state.pmError) : "Looking for PortMaster on GitHub",
			title: "PortMaster's full installer, from its GitHub\nInto " + PM_FOLDER + ", for use without Wi-Fi", warn: !!state.pmError && !r });
	}
	return out;
}
// The player's PICO-8 zip and PortMaster, added, for the send
function pico8Sends() {
	return extrasHere() && pico8Ok();
}
function pmSends() {
	return extrasHere() && pmWanted() && !!state.pmRelease;
}
// Their bytes, for the space line
function extrasBytes() {
	return extraRows().reduce((n, x) => n + x.bytes, 0);
}
// Their links beside Add folders: "Add PICO-8" until added, then "PICO-8 ✓"
// (! while it can't go: a refused zip, PortMaster not found), a click then
// taking it off again; what it is on pointing at it
function renderExtraLinks() {
	const rows = extraRows();
	for (const [id, key, name] of [["games-pico8", "pico8", "PICO-8"], ["games-pm", "pm", "PortMaster"]]) {
		const b = $(id), x = rows.find((y) => y.key === key);
		b.classList.toggle("added", !!x);
		b.classList.toggle("warn", !!x && x.warn);
		b.replaceChildren(x ? name : "+ " + name);
		if (x) {
			const m = document.createElement("span");
			m.className = "mark";
			m.textContent = x.warn ? "!" : x.what ? "…" : "✓";
			b.append(m);
		}
		// What the card has already, beside the link; one added replaces it
		const card = gamesCard();
		const has = !card ? "" : key === "pico8" ? (typeof card.pico8 === "string" ? card.pico8 + " on the card" : "")
			: card.portmaster ? "on the card" : "";
		if (!x && has) {
			const m = document.createElement("span");
			m.className = "on-card";
			m.textContent = " · " + has;
			b.append(m);
		}
		b.title = !x ? (has ? name + " " + has + ". Click to replace it." : key === "pico8" ? "Add PICO-8: choose your PICO-8 zip." : "Add PortMaster, for its ports without Wi-Fi.")
			: x.warn ? x.name + ": " + sentence(x.what) + " Click to remove it."
			: x.what ? x.what + "…" : x.name + (x.bytes ? ", " + size(x.bytes) : "") + (has ? ", replacing the card's" : "") + ". Click to remove it.";
	}
}
// ---- the steps -------------------------------------------------------------

// Whether a step has anything to ask, for the choices made so far: the
// board for a device whose board is picked when a system is written; which
// ZyperOS when a system is written; Add Files and Compress for games
function applies(step, card) {
	const a = state.action;
	// How a new card is set up: asked before the card, so until the action
	// is one chosen by hand that isn't an erase. What a card already on
	// the computer suggests (an update for one with ZyperOS on it) is only
	// a guess, and an Erase chosen after it would have left this behind
	if (step === "setup") return a !== "games" && (!state.actionByHand || !a || a === "fresh");
	// Update over Flash Drive: the handheld's own channel, nothing else
	if (a === "drive") return ["device", "card", "action", "review"].includes(step);
	// Add games: the games, and how to compress those that can be
	if (a === "games") return ["device", "card", "action", "games", "review"].includes(step)
		|| (step === "compress" && (picked().some((x) => convertible(x.game))
			// (all deselected there, the page stays, to select one again)
			|| (state.games.compressScan === state.games.scan && !!(state.games.compressIds || []).length)));
	// Add games now, and Update card: the games chosen before the write, on
	// Add Files and Compress, and sent once ZyperOS is on (one job)
	if (gamesWithWrite(card)) {
		if (step === "games") return true;
		if (step === "compress") return picked().some((x) => convertible(x.game))
			|| (state.games.compressScan === state.games.scan && !!(state.games.compressIds || []).length);
	}
	if (step === "games" || step === "compress") return false;
	switch (step) {
	// What to do: only where there is more than Erase to choose, a card
	// with a system of this installer's on it; a new card is erased
	case "action": return !card || !!card.device || !!card.flash_drive;
	case "board": return !!BOARDS[state.device] && !!(state.boards[state.device] || []).length;
	case "source": return true;
	// An erase only: the card's first start sets the home up from it. A
	// card that has started keeps the handheld's own setting
	case "systems": return a === "fresh";
	default: return true;
	}
}

// The systems on the Systems step for this device: Ports only where ports run
function systemsFor(device) {
	return SYSTEMS.filter((s) => s.tag !== "PRT" || !!PORTS[device]);
}

// The tags turned off that this device has
function systemsOff(device) {
	return systemsFor(device).filter((s) => state.systemsOff.has(s.tag)).map((s) => s.tag);
}

// Add games now chosen for an erase: the games are chosen before the write
// and go on in the same job, the card read as erased (nothing on it)
// Each handheld's room ZyperOS takes on a card, from the last image seen
const SYSTEM_BYTES = "zyperos-installer.system-bytes.";

function gamesFirst() {
	return state.action === "fresh" && state.setup === "now";
}

// Update card on a started card whose ZYPEROS partition this computer sees:
// Add Files and Compress after the source, optional, the games compressed
// during the update and copied after it (one job, as Add games now)
function gamesWithUpdate(card = selected()) {
	return state.action === "update" && !!card && !card.flash_drive && !!card.started && !!card.volume;
}
// The games chosen before the write, copied once ZyperOS is on
function gamesWithWrite(card = selected()) {
	return gamesFirst() || gamesWithUpdate(card);
}
// Anything added on Add Files, for an update: games, BIOS files, PICO-8 or
// PortMaster (with nothing, a plain update)
function anyAdded() {
	return picked().length > 0 || biosPicks().length > 0 || pico8Sends() || pmSends() || cardArtList().length > 0;
}

// The card Add Files looks at: none for one about to be erased
function gamesCard() {
	return gamesFirst() ? null : selected();
}

function flow(card) {
	return FLOW.filter((s) => applies(s, card));
}

// What keeps a step from being complete, as the note under it says it
// ({text, warn}); null when it is
function problem(step, card) {
	switch (step) {
	case "device":
		return state.device ? null : { text: "Choose the handheld." };
	case "card":
		if (state.session.resume && state.session.resume.stage === "card") return { text: "Waiting for the card from your last session." };
		if (!card && state.cardId) return { text: "The card isn't there anymore. Insert it again, or choose another.", warn: true };
		if (!state.cards.length) return state.listed ? { text: "Insert a card in this computer." } : { text: "Looking for cards.", wait: true };
		// A handheld's Flash Drive and no card that can be chosen: the card
		// itself has to go in a reader
		if (!card && !state.cards.some(choosable) && state.cards.some((c) => c.flash_drive))
			return { text: "Insert the card in a card reader." };
		if (!card) return { text: "Choose the card." };
		if (card.flash_drive && !card.handheld) return { text: FLASH_DRIVE, warn: true };
		if (card.locked) return { text: "This card is locked: slide the switch on its side up.", warn: true };
		return null;
	case "action":
		if (!state.action) return { text: "Choose what to do." };
		if (state.action === "games") {
			const why = gamesBlocked(card);
			if (why) return { text: why, warn: true };
		}
		if (state.action === "drive") {
			const why = driveBlocked(card);
			if (why) return { text: why, warn: true };
			const offer = card && state.drive[driveKey(card.handheld)];
			if (!offer) return { text: "Looking for ZyperOS on GitHub.", wait: true };
			if (offer.error) return { text: sentence(offer.error), warn: true };
			if (offer.version === card.handheld.version)
				return { text: "The handheld has ZyperOS " + offer.version + ", the newest on its " + channel(card.handheld)
					+ " channel. There is no update to copy." };
		}
		return null;
	case "board":
		return null;
	case "games": {
		const g = state.games;
		// Just set up here: its games partition opened first
		if (card && !card.volume && state.afterWrite)
			return state.openError ? { text: state.openError, warn: true } : { text: "Opening the card's ZYPEROS partition.", wait: true };
		// PICO-8 or PortMaster added: checked first
		for (const x of extraRows()) if (x.warn) return { text: x.name + ": " + sentence(x.what) + " Or click " + (x.key === "pm" ? "PortMaster" : "PICO-8") + " to continue without it.", warn: true };
		for (const x of extraRows()) if (x.what) return { text: x.what + ".", wait: true };
		// Games, BIOS files, or both: BIOS files alone go on too (and PICO-8
		// or PortMaster alone)
		const bios = biosPicks().length > 0 || pico8Sends() || pmSends() || cardArtList().length > 0;
		// (Update card: adding is optional, nothing added a plain update)
		const optional = gamesWithUpdate(card);
		if (g.scanning) return { text: "Please wait while your games are looked through." };
		if (g.error) return { text: sentence(g.error), warn: true };
		if (!g.paths.length) return bios || optional ? null : { text: "Add the folders your games are in, or find your BIOS files." };
		if (!g.scan) return { text: "Looking for games." };
		if (!g.scan.games.length) return bios || optional ? null : { text: "No games were found there. Add another folder.", warn: true };
		if (!picked().length) return bios || optional ? null : { text: "Select the games to add." };
		const unsure = picked().find((x) => !x.tag);
		if (unsure) return { text: "Choose a shelf for " + unsure.name + ", or deselect it.", warn: true };
		if (g.mediaLooking) return { text: "Still finding covers and videos. You can select games meanwhile." };
		if (g.mediaError) return { text: "Covers and videos couldn't be found: " + sentence(g.mediaError) + " Turn them off to continue without them.", warn: true };
		return null;
	}
	case "compress":
		if (state.games.compress && state.games.keep && !state.games.keepDir) return { text: "Choose the folder to keep the compressed games in." };
		return null;
	case "source":
		if (state.source === "release") {
			if (!state.release)
				return state.releaseError ? { text: state.releaseError, warn: true } : { text: "Looking for ZyperOS on GitHub.", wait: true };
			// Offered for its image file, chosen while the release row is
			if (state.devices && !state.devices.includes(state.device))
				return { text: zyperos() + " has no card image for " + THE[state.device] + ". Choose an image file for it.", warn: true };
			return null;
		}
		// (Next can be clicked meanwhile: it goes on once the file is read)
		if (state.imageReading) return { text: "Reading " + state.imageReading + (state.nextAfterRead ? ", then on to the next step." : "."),
			wait: true, reading: true };
		if (state.imageError) return { text: sentence(state.imageError) + " Choose another file.", warn: true };
		if (!state.image) return { text: "Choose an image file." };
		// A Brick image from before the Brick Pro has none of its files
		if (state.image.device === IMAGE_OF[state.device] && !imageFor(state.image, state.device))
			return { text: state.image.name + " is older than " + THE[state.device] + ". Choose a newer image file.",
				warn: true };
		if (!imageFor(state.image, state.device))
			return { text: state.image.name + " is for " + THE[state.image.device] + ". Choose the file for "
				+ THE[state.device] + ", or go back and choose " + THE[state.image.device] + ".", warn: true };
		return null;
	case "systems":
		// A home with no system on it has nothing to play
		if (systemsOff(state.device).length === systemsFor(state.device).length)
			return { text: "Turn on at least one system." };
		return null;
	case "review":
		// Nothing starts while the installer is replacing itself, just
		// before it restarts
		if (update.state === "installing") return { text: "The installer is updating itself. It opens again in a moment." };
		if (state.action === "fresh" && state.eraseFor !== eraseKey(card)) return { text: "Select the checkbox to erase this card." };
		return null;
	}
	return null;
}

// What stops Next on this step: its own problem, or one a step before it has
// now (the card taken out, a file for another handheld), named by that step
function blocker(card) {
	for (const s of flow(card)) {
		const p = problem(s, card);
		if (p && s !== state.step) return { text: TRACK[s] + ": " + p.text, warn: true, step: s };
		if (p) return p;
		if (s === state.step) return null;
	}
	return null;
}

function eraseKey(card) {
	return card ? card.id + " " + card.size_bytes : null;
}

function go(step) {
	// Leaving Add Files: Compress lists what's selected there now (a game
	// deselected on Compress itself stays listed while it's there)
	if (state.step === "games" && step !== "games") state.games.compressIds = [];
	// On from the handheld page: its image downloads (prefetchSync)
	if (FLOW.indexOf(step) > FLOW.indexOf("device")) state.deviceOk = state.device;
	state.step = step;
	if (step === "games" && state.games.paths.length && !state.games.scan && !state.games.scanning) scanGames();
	state.reached = Math.max(state.reached, FLOW.indexOf(step));
	state.eraseFor = null;
	render();
	$("main").scrollTop = 0;
	const first = document.querySelector(`.step[data-step="${step}"] button:not(:disabled):not([hidden])`);
	if (first && document.activeElement && document.activeElement.id !== "next" && document.activeElement.id !== "back") first.focus({ preventScroll: true });
}

function next() {
	const card = selected();
	const stop = blocker(card);
	// The image file still being read: on once it is (useImage)
	if (stop && stop.reading) { state.nextAfterRead = true; return render(); }
	if (stop) return;
	if (state.step === "review") { sfx("next"); return begin(); }
	// (Compress as Add Files leaves it: go())
	if (state.step === "games") state.games.compressIds = [];
	const f = flow(card);
	const i = f.indexOf(state.step);
	if (i < 0 || i + 1 >= f.length) return;
	// on to the erase's warning: a bonk, not a chime
	sfx(f[i + 1] === "review" && state.action === "fresh" ? "warn" : "next");
	go(f[i + 1]);
}

function back() {
	const f = flow(selected());
	const i = f.indexOf(state.step);
	if (i > 0) { sfx("back"); go(f[i - 1]); }
}

// ---- drawing ---------------------------------------------------------------

function setOn(group, value) {
	for (const b of document.querySelectorAll(`[data-group=${group}] [data-value]`)) {
		const on = b.dataset.value === value;
		b.classList.toggle("on", on);
		b.setAttribute("aria-checked", on);
	}
}

const HEADS = {
	device: () => ["Which handheld?", null],
	// With no card, the empty box says what to do
	setup: () => ["When will you add games?", "For a new install. Updating a card keeps its games as they are."],
	card: () => ["Which card?", state.cards.length ? "Cards show up here by themselves when you insert them." : null],
	action: (card) => ["What do you want to do?", card ? cardName(card) + " · " + size(card.size_bytes) : null],
	board: () => ["Which board is in your " + DEVICE[state.device] + "?",
		"Its name is printed on the board, under the back cover. It tells the card which screen panel to drive. "
		+ "One RAM chip at the top left, beside the Rockchip chip, means a clone board, even one printed R36S-V12: "
		+ "it is under Clone boards."],
	source: () => ["Which ZyperOS?", !state.release && state.releaseError ? "No release can be downloaded now: choose an image file."
		: state.release && state.devices && !state.devices.includes(state.device)
			? "The latest release has no card image for " + THE[state.device] + ": choose an image file for it."
			: "The latest release is right for most players."],
	systems: () => ["Which systems are shown on the home screen?", "All of them are on. Turn off the ones you won't play, or choose Next to keep them all."],
	games: () => ["Add Files", gamesWithUpdate() ? "Optional. Add the folders your games and BIOS files are in, or choose Next to update without them."
		: "Add the folders your games and BIOS files are in. Each game is copied to its system's shelf, and each BIOS file to the card's Bios folder."],
	compress: () => {
		const n = picked().filter((x) => convertible(x.game)).length;
		return ["Compress " + (n === 1 ? "this disc game" : "these " + n.toLocaleString() + " games") + "?",
			"They take less room on the card, and play the same."];
	},
	review: (card) => [state.action === "games" ? (picked().length ? "Add these games?" : biosPicks().length && !pico8Sends() && !pmSends() ? "Copy these BIOS files?" : "Add these?")
		: state.action === "fresh" ? "Erase this card?"
		: state.action === "drive" ? "Copy the update to the handheld?" : "Update this card?",
		"Check the card and your choices, then start."],
};

// What addable() and picked() found, kept for one redraw: every part of
// the page asks for them, and nothing a redraw does changes what they're
// made from, but a look started (which clears its games: stale())
let memo = null;
function stale() {
	if (memo) memo = {};
}
// Each redraw works the game lists out once (memo)
function render() {
	const outer = !memo;
	if (outer) memo = {};
	try { renderNow(); } finally { if (outer) memo = null; }
}
function renderNow() {
	prefetchSync();
	pmPrefetchSync();
	const card = selected();
	const devices = offered();
	if (state.device && !devices.includes(state.device)) {
		state.device = null;
		state.deviceByHand = false;
		state.action = null;
	}
	// Tab comes to the chosen card, or the first; the arrows go to the others
	const tabTo = devices.includes(state.device) ? state.device : devices[0];
	for (const b of document.querySelectorAll("[data-group=device] [data-value]")) {
		b.hidden = !devices.includes(b.dataset.value);
		b.querySelector(".test").hidden = !testing(b.dataset.value);
		b.tabIndex = b.dataset.value === tabTo ? 0 : -1;
	}
	// An action this card can no longer take is chosen again
	if (state.action === "update" && updateBlocked(card)) state.action = null;
	if (state.action === "drive" && !updatable(card)) state.action = null;
	// (not a card just set up here, whose games partition is still opening)
	if (state.action === "games" && !gamesAble(card) && !state.afterWrite) state.action = null;
	if (state.action !== "drive" && state.action !== "games" && card && card.flash_drive) state.action = defaultAction(card);
	askDrive(card);
	openGames(card);
	// A step with nothing to ask now: the one before it
	if (state.screen === "main" && !applies(state.step, card)) {
		const before = FLOW.slice(0, FLOW.indexOf(state.step)).filter((s) => applies(s, card));
		state.step = before[before.length - 1] || "device";
	}

	if (state.step !== "games" && document.querySelector(".src-pop:not([hidden])")) popClose();
	for (const s of document.querySelectorAll(".step")) s.hidden = s.dataset.step !== state.step;
	$("main").dataset.step = state.step;
	const [title, sub] = HEADS[state.step](card);
	$("step-title").textContent = title;
	$("step-sub").textContent = sub || "";
	$("step-sub").hidden = !sub;

	renderDevice(card);
	renderCards();
	renderAction(card);
	renderBoards();
	renderSource();
	renderSystems(card);
	renderGames(card);
	renderCompress();
	renderMedia();
	renderReview(card);
	renderTrack(card);

	// Back and Next, and what keeps Next off
	const stop = blocker(card);
	const f = flow(card);
	$("back").classList.toggle("gone", f.indexOf(state.step) <= 0);
	const nextB = $("next");
	const review = state.step === "review";
	nextB.disabled = !!stop && !stop.reading;
	nextB.textContent = !review ? "Next" : state.action === "games" ? (state.session.resume ? "Carry on" : picked().length ? "Add games" : biosPicks().length && !pico8Sends() && !pmSends() ? "Copy BIOS files" : "Add")
		: state.action === "fresh" ? "Erase and install" : state.action === "drive" ? "Copy the update" : "Update card";
	nextB.classList.toggle("erase", review && state.action === "fresh");
	const note = $("note");
	note.classList.toggle("warn", !!(stop && stop.warn));
	$("note-spin").hidden = !(stop && stop.wait) || state.screen === "working";
	// Set only when it changes: it is read out when it does
	const text = stop ? stop.text : "";
	if (note.textContent !== text) note.textContent = text;
	renderFoot();
	renderModel();
	sessionTick();
}

// ---- the background download and the status line ----------------------

// The ZyperOS image downloaded while the player chooses (main.rs, prefetch):
// from the handheld gone on from (deviceOk), for a write from the release; stopped for an
// image file of the player's, or for a job that writes no image. A write
// takes it (begin); none is asked again until another choice
function prefetchWanted() {
	if (!state.device || state.deviceOk !== state.device || state.source !== "release") return null;
	if (["games", "drive"].includes(state.action)) return null;
	return IMAGE_OF[state.device];
}
function prefetchSync() {
	if (state.screen !== "main") return;
	const want = prefetchWanted();
	if (want === state.prefetchFor) return;
	state.prefetchFor = want;
	state.prefetch = null;
	if (want) invoke("prefetch", { device: want }).catch((e) => { state.prefetch = { image: want, error: String(e) }; renderStatus(); renderReviewDl(); });
	else invoke("prefetch_stop").catch(() => {});
	renderStatus();
}

// PortMaster selected: its download begun now, in the background, the job
// waiting for it later; deselected, it stops (what came is kept). Only
// while choosing: a job that starts takes it as it is
function pmPrefetchSync() {
	if (state.screen !== "main") return;
	const want = pmWanted();
	if (want === !!state.pmFetchOn) return;
	state.pmFetchOn = want;
	if (want) invoke("pm_prefetch").catch((e) => { state.pmFetch = { error: String(e) }; renderStatus(); });
	else { invoke("pm_prefetch_stop").catch(() => {}); state.pmFetch = null; renderStatus(); }
}

// PortMaster's download, as the status line says it
function pmJob(p) {
	const name = "PortMaster" + (p.version ? " " + p.version : "");
	if (p.error) return { state: "failed", label: name + " · stopped", pct: "", frac: 0,
		title: "The download stopped: " + sentence(p.error) + " It's downloaded again when the card is written." };
	if (p.ready) return { state: "done", label: "PortMaster ready", pct: "", frac: 1,
		title: name + " is downloaded and checked. It's kept for next time." };
	const frac = p.total ? p.done / p.total : 0;
	return { state: "down", label: "PortMaster ·", pct: Math.floor(frac * 100) + "%", frac,
		title: "Downloading " + name + ": " + (p.total ? size(p.done) + " of " + size(p.total) : "starting") + ". It continues while you choose." };
}

// The image job, as the status line and the Review say it
function imageJob(p) {
	const name = "ZyperOS" + (p.version ? " " + p.version : "");
	if (p.error) return { state: "failed", label: name + " · stopped", pct: "", frac: 0,
		title: "The download stopped: " + sentence(p.error) + " The write downloads it again." };
	if (p.ready) return { state: "done", label: name + " ready", pct: "", frac: 1,
		title: name + " is downloaded and checked. It's deleted once the card is written." };
	const frac = p.total ? p.done / p.total : 0;
	const took = (Date.now() - (p.at || Date.now())) / 1000, went = p.done - (p.from || 0);
	const rate = took >= 2 && went > 0 ? went / took : 0;
	return { state: "down", label: name + " ·", pct: Math.floor(frac * 100) + "%", frac,
		title: "Downloading " + name + ": " + (p.total ? size(p.done) + " of " + size(p.total) : "starting")
			+ (rate ? " · " + size(rate) + "/s" + eta((p.total - p.done) / rate) : "") + ". It continues while you choose." };
}

// Each job running in the background, in the order it began
function statusJobs() {
	const jobs = [];
	if (state.prefetchFor && state.prefetch) jobs.push({ key: "image", ...imageJob(state.prefetch) });
	if (state.pmFetchOn && state.pmFetch) jobs.push({ key: "portmaster", ...pmJob(state.pmFetch) });
	return jobs;
}

// The status line: each job's element made once and kept, only its words
// and ring changed, a new one put after the others, so nothing there moves
// as a job goes on, starts or ends
const RING = '<svg class="st-ring" viewBox="0 0 20 20" aria-hidden="true"><circle class="t" cx="10" cy="10" r="8"/><circle class="f" cx="10" cy="10" r="8" stroke-dasharray="50.27" stroke-dashoffset="50.27"/><path class="tick" d="M6 10.5l2.6 2.6L14 7.6"/><g class="bang"><rect x="9" y="5" width="2" height="7" rx="1"/><circle cx="10" cy="14.6" r="1.2"/></g></svg>';
function renderStatus() {
	const line = $("status-line"), jobs = statusJobs();
	$("status-idle").hidden = jobs.length > 0;
	for (const e of line.querySelectorAll(".st-job")) if (!jobs.some((j) => j.key === e.dataset.key)) e.remove();
	for (const j of jobs) {
		let e = line.querySelector('.st-job[data-key="' + j.key + '"]');
		if (!e) {
			e = document.createElement("span");
			e.dataset.key = j.key;
			// the ring first: on this line, lined up to the left, it never moves
			e.innerHTML = RING + '<span class="st-label"></span><span class="pct"></span>';
			line.append(e);
		}
		const cls = "st-job is-" + j.state;
		if (e.className !== cls) e.className = cls;
		const set = (sel, text) => { const x = e.querySelector(sel); if (x.textContent !== text) x.textContent = text; };
		set(".st-label", j.label);
		set(".pct", j.pct);
		e.querySelector(".f").style.strokeDashoffset = String(50.27 * (1 - j.frac));
		e.title = j.title;
	}
}

// The Review's line for it: its spinner kept, its words alone changed
function renderReviewDl() {
	const box = $("review-dl");
	if (state.step !== "review") return;
	const p = state.prefetch;
	const show = !!(state.prefetchFor && ["fresh", "update"].includes(state.action) && state.source === "release");
	box.hidden = !show;
	if (!show) return;
	let text, spin = false;
	if (!p) { text = "Getting the ZyperOS download ready."; spin = true; }
	else {
		const name = "ZyperOS" + (p.version ? " " + p.version : "");
		if (p.error) text = "The download of " + name + " stopped: " + sentence(p.error) + " The write downloads it again.";
		else if (p.ready) text = name + " is downloaded and checked.";
		else { text = "Still downloading " + name + (p.total ? ", " + size(p.done) + " of " + size(p.total) : "") + ": the write starts as soon as it's done."; spin = true; }
	}
	$("review-dl-spin").hidden = !spin;
	const t = $("review-dl-text");
	if (t.textContent !== text) t.textContent = text;
}

// The track: each step that applies, the one on screen, and those seen and
// complete, with a tick. A click goes to a step seen: back to any, forward
// to one whose steps before it are all complete. A step before this one
// that is no longer complete (its card taken out) is in warning's color
function renderTrack(card) {
	const main = state.screen === "main";
	const f = main ? flow(card) : state.lastFlow;
	const at = main ? f.indexOf(state.step) : f.length;
	const items = f.concat(["write"]);
	// The last step's name: Add for Add games and more (its own job, or the
	// games after an erase), Write for the rest
	const adds = main ? state.action === "games" : !!(state.job && state.job.action === "games");
	const name = (s) => (s === "write" && adds ? "Add" : TRACK[s]);
	const seen = items.map((s, i) => s !== "write" && (!main || FLOW.indexOf(s) <= state.reached || i < at));
	const ok = items.map((s, i) => seen[i] && (!main || !problem(s, card)));
	const bad = items.map((s, i) => main && i < at && !ok[i]);
	const open = items.map((s, i) => main && i !== at && seen[i] && (i < at || ok.slice(0, i).every(Boolean)));
	// Drawn again only when it changes, so the focus stays on its buttons
	// through the look for cards every two seconds
	const key = JSON.stringify([items, at, main, ok, open, adds]);
	// The header says where: the step's number and name
	const where = Math.min(at, items.length - 1);
	$("where-n").textContent = "Step " + (where + 1) + " of " + items.length;
	$("where-name").textContent = name(items[where]);
	const list = $("track-list");
	if (list.dataset.key === key) return;
	list.dataset.key = key;
	list.replaceChildren(...items.map((s, i) => {
		const li = document.createElement("li");
		// Filled from the left up to the step that is on, and that one too;
		// a step after it is not, even one seen before going back
		li.classList.toggle("done", i < at && ok[i]);
		li.classList.toggle("now", i === at);
		li.classList.toggle("bad", bad[i]);
		const b = document.createElement("button");
		b.type = "button";
		b.dataset.step = s;
		b.disabled = !open[i];
		b.title = name(s);
		if (i === at) b.setAttribute("aria-current", "step");
		const n = document.createElement("span");
		n.className = "n";
		n.textContent = i + 1;
		const label = document.createElement("span");
		label.className = "label";
		label.textContent = name(s);
		b.append(n, label);
		li.append(b);
		return li;
	}));
}

// The chosen handheld, large, with the site's facts for it (3d/devices.json)
// and Zyper wagging beside it; the others a strip under it. Nothing until
// one is chosen, or until the site's list is in
function renderHero() {
	const d = state.device && site.info ? site.info[state.device] : null;
	const sec = document.querySelector("section[data-step=device]");
	sec.classList.toggle("chosen", !!d);
	$("hero").hidden = !d;
	if (!d || $("hero").dataset.id === d.id) return;
	$("hero").dataset.id = d.id;
	// As large as fits 280 x 270, in the poster's own proportions, so the
	// model lies exactly over it
	const r = frameOf(d).ratio, fit = Math.min(280, 270 * r);
	$("hero-shot").style.width = fit + "px";
	$("hero-shot").style.height = fit / r + "px";
	$("hero-poster").src = "3d/" + d.model.poster;
	$("hero-name").textContent = DEVICE[d.id];
	$("hero-facts").replaceChildren(...(d.facts || []).map((f) => {
		const div = document.createElement("div");
		const b = document.createElement("b");
		b.textContent = f.value + (f.unit ? " " + f.unit : "");
		div.append(b, f.label);
		return div;
	}));
	$("hero-say").textContent = testing(d.id)
		? "Good choice! It's still in testing on ZyperOS, so tell us how it goes."
		: "Good choice! Next, the card you'll use with it.";
}

// The handheld: the one chosen, or the one a card with ZyperOS names until
// one is chosen by hand
function renderDevice(card) {
	setOn("device", state.device);
	renderHero();
	if (state.step !== "device") return;
	const only = state.cards.length === 1 ? state.cards[0] : card;
	if (only && only.device && !state.deviceByHand && only.device === state.device)
		$("step-sub").textContent = "Your card has " + (only.os || "ZyperOS") + " for " + THE[only.device] + ".";
	else if (updatable(only) && !state.deviceByHand && only.handheld.device === state.device)
		$("step-sub").textContent = "The Flash Drive is " + THE[state.device] + "'s.";
	else if (state.image && imageFor(state.image, state.device) && state.source === "file")
		$("step-sub").textContent = "Your image file " + state.image.name + " is for " + THE[state.device] + ".";
	else if (state.device && state.device === lastHandheld() && !state.deviceByHand)
		$("step-sub").textContent = "You chose " + THE[state.device] + " last time. Choose another if this card is for a different one.";
	else $("step-sub").textContent = "Choose the one you want to put ZyperOS on.";
	$("step-sub").hidden = false;
}

// What fills the chosen card, by system (card_usage), asked for once a card
// and again after it's written: state.usage, { id: usage }
function usageFor(c) {
	if (!c || c.id !== state.cardId || !c.device || !c.volume) return null;
	if (!(c.id in state.usage)) {
		state.usage[c.id] = null;
		invoke("card_usage", { card: c.id }).then((u) => { state.usage[c.id] = u; renderCards(); }, () => {});
	}
	return state.usage[c.id];
}

// The bar's parts: each system's games (in its color), BIOS, then
// ZyperOS and other files (the rest used), of the whole card; the free room
// is the bar's track. The biggest systems named in its key
const OTHER_FILES = "var(--text-dim)", BIOS_COLOR = "#8d8f86";
function capParts(c, u) {
	const used = c.size_bytes - c.free_bytes;
	const parts = u.systems.map(([tag, bytes]) => ({ name: SHELF_NAME[tag] || "Other games", bytes, color: SYS_COLOR.get(tag) || OTHER_FILES }));
	if (u.bios) parts.push({ name: "BIOS", bytes: u.bios, color: BIOS_COLOR });
	const rest = used - parts.reduce((n, x) => n + x.bytes, 0);
	if (rest > 0) parts.push({ name: "ZyperOS and other files", bytes: rest, color: "var(--mark)", rest: true });
	return parts;
}

function renderCards() {
	const list = $("cards");
	for (const c of state.cards) usageFor(c);
	const key = JSON.stringify([state.cards, state.cardId, state.usage]);
	if (list.dataset.key !== key) list.replaceChildren(...state.cards.map((c) => {
		const b = document.createElement("button");
		b.className = "row card-row";
		b.dataset.id = c.id;
		b.setAttribute("role", "radio");
		b.disabled = !choosable(c);
		const [what, warn] = describe(c);
		b.innerHTML = `<span class="sd" aria-hidden="true"></span>
			<span class="text"><b><span class="card-name"></span></b><span class="card-what"></span></span><span class="value"></span>`;
		b.querySelector(".sd").classList.toggle("zy", !!c.device);
		b.querySelector(".card-name").textContent = cardName(c);
		if (c.device && c.version) {
			const badge = document.createElement("span");
			badge.className = "badge";
			badge.textContent = (c.os || "ZyperOS") + " " + c.version;
			b.querySelector("b").append(badge);
		}
		const line = b.querySelector(".card-what");
		line.textContent = what;
		line.classList.toggle("warn", warn);
		// How full its games partition is, where this computer can say
		if (c.free_bytes != null && c.size_bytes) {
			const cap = document.createElement("span");
			cap.className = c.device ? "cap" : "cap other";
			const legend = document.createElement("span");
			legend.className = "legend";
			const u = state.usage[c.id];
			if (u && c.id === state.cardId) {
				// by system, each part named with its size on hover, and the
				// biggest in the key
				const parts = capParts(c, u);
				cap.append(...parts.map((x) => {
					const i = document.createElement("i");
					i.style.width = Math.max(0, 100 * x.bytes / c.size_bytes).toFixed(2) + "%";
					i.style.background = x.color;
					i.title = x.name + " · " + size(x.bytes);
					return i;
				}));
				const KEYED = 4;
				const games = parts.filter((x) => x.name !== "BIOS" && !x.rest);
				const keyed = [...games.slice(0, KEYED), ...parts.filter((x) => x.name === "BIOS" || x.rest)];
				const more = games.slice(KEYED);
				legend.classList.add("cap-key");
				legend.append(...keyed.map((x) => {
					const k = document.createElement("span");
					k.style.setProperty("--key", x.color);
					k.textContent = x.name + " " + size(x.bytes);
					return k;
				}));
				if (more.length) {
					const k = document.createElement("span");
					k.className = "more";
					k.textContent = plural(more.length, "other system", "other systems") + " " + size(more.reduce((n, x) => n + x.bytes, 0));
					k.title = more.map((x) => x.name + " · " + size(x.bytes)).join("\n");
					legend.append(k);
				}
				const free = document.createElement("span");
				free.className = "free";
				free.textContent = size(c.free_bytes) + " free";
				legend.append(free);
			} else {
				const used = document.createElement("i");
				used.style.width = Math.max(0, Math.min(100, 100 * (1 - c.free_bytes / c.size_bytes))).toFixed(1) + "%";
				cap.append(used);
				legend.textContent = size(c.free_bytes) + " free";
			}
			b.querySelector(".text").append(cap, legend);
		}
		b.querySelector(".value").textContent = size(c.size_bytes);
		b.classList.toggle("on", c.id === state.cardId);
		b.setAttribute("aria-checked", c.id === state.cardId);
		return b;
	}));
	list.dataset.key = key;
	list.hidden = !state.cards.length;
	$("no-card").hidden = !!state.cards.length;
	const r = resuming();
	$("no-card-title").textContent = r ? "Insert the card from your last session" : state.listed ? "Insert the card in this computer" : "Looking for cards";
	$("no-card-what").textContent = r ? sessionCardName(r.card) + ". Your last session resumes once it's in."
		: state.listed ? "Zyper's bringing it over. It shows up here by itself. Only removable cards and drives are listed."
		: "Asking this computer for its removable disks.";
	renderCardSay();
}

// Zyper beside the cards: a jump when one more goes in, then he wags and
// says what he found on the one chosen
function renderCardSay() {
	const n = state.cards.length;
	$("card-say").hidden = !n;
	if (state.cardsSeen !== undefined && n > state.cardsSeen && !stillZyper.matches) {
		const zy = $("card-zy");
		zy.dataset.zy = "jump";
		const [frames, ms] = ZYPER.jump;
		clearTimeout(state.jumpEnd);
		// Back to wagging once the jump's frames have played once
		state.jumpEnd = setTimeout(() => { zy.dataset.zy = "wag"; }, frames * ms);
	}
	state.cardsSeen = n;
	if (!n) return;
	const c = selected() || (n === 1 ? state.cards[0] : null);
	const r = resuming();
	const wrong = r ? wrongCards(r) : 0;
	$("card-say").classList.toggle("wrong", wrong > 0);
	let said;
	if (r) said = wrong ? (wrong > 1 ? "None of these is" : "That's not") + " the card from your last session. It was " + sessionCardName(r.card) + ". Try another card, or start fresh."
		: "Insert the card from your last session, " + sessionCardName(r.card) + ", to continue.";
	else if (!c) said = n + " cards here. Which one is it?";
	else if (c.locked) said = "This one's locked. Slide the switch on its side up.";
	else if (c.device && c.started && c.games) said = "Found it. Your " + (c.os || "ZyperOS") + " card already has " + plural(c.games, "game", "games") + " on it.";
	else if (c.device) said = "Found it. This card already has " + (c.os || "ZyperOS") + " on it.";
	else said = "Found it.";
	if ($("card-said").textContent !== said) $("card-said").textContent = said;
}

// The ZyperOS a Flash Drive's handheld takes on its Update Channel, asked
// once for each handheld and channel (handheld_release), then drawn again
function askDrive(card) {
	if (!updatable(card)) return;
	const key = driveKey(card.handheld);
	if (state.drive[key] || state.driveAsking === key) return;
	state.driveAsking = key;
	invoke("handheld_release", { device: card.handheld.device, test: card.handheld.test }).then(
		(version) => { state.drive[key] = { version }; },
		(e) => { state.drive[key] = { error: String(e) }; },
	).finally(() => {
		state.driveAsking = null;
		render();
	});
}

// What to do: Update where the card has ZyperOS for this handheld (else it
// says why not), Erase and install always, and Add for a card that has
// started
function renderAction(card) {
	const blocked = updateBlocked(card);
	const row = (v) => document.querySelector(`[data-group=action] [data-value="${v}"]`);
	// A handheld's Flash Drive: Update over Flash Drive, and Add games
	const flash = !!(card && card.flash_drive);
	const drive = updatable(card);
	const up = row("update");
	up.hidden = flash;
	up.disabled = flash || !!blocked;
	$("update-what").textContent = blocked || "Updates ZyperOS and keeps everything on the card. Can also copy games and files.";
	row("fresh").hidden = flash;
	row("fresh").disabled = flash;
	row("drive").hidden = !flash;
	row("drive").disabled = !drive || !!driveBlocked(card);
	$("drive-what").textContent = (flash && !drive && card.handheld ? card.handheld.off : driveBlocked(card))
		|| "Copies it to the handheld's card. The handheld installs it from MENU > System Update.";
	const games = row("games");
	const gamesWhy = gamesBlocked(card);
	games.hidden = !gamesAble(card);
	games.disabled = games.hidden || !!gamesWhy;
	// (PICO-8 and PortMaster go on a card in a reader, not a Flash Drive)
	$("games-what").textContent = gamesWhy || (flash ? "Add your games and BIOS files." : "Add your games, BIOS files, PICO-8 and PortMaster.");
	const offer = drive && state.drive[driveKey(card.handheld)];
	$("drive-value").textContent = offer && offer.version ? offer.version : "";
	// a pane none of whose tiles apply, gone
	for (const pane of document.querySelectorAll(".action-pane")) pane.hidden = ![...pane.querySelectorAll(".tile")].some((t) => !t.hidden);
	setOn("action", state.action);
	setOn("setup", state.setup);
}

// The R36S's boards as a list: the names printed on its boards, the most
// common first, then the rest, the clone boards, then each panel by its own
// name. "Not sure" is the card's own panel 4 and writes nothing
// The board groups in the two columns so the taller column is as short as
// it can be, each column keeping the groups' order; of the ways as short,
// the one with the most groups first in the left column. Again whenever the
// columns' width changes, as the groups' heights do
function balanceBoards() {
	const box = $("boards");
	const cols = [...box.querySelectorAll(":scope > .board-col")];
	if (cols.length !== 2) return;
	const groups = [...box.querySelectorAll(".board-col > .group")].sort((a, b) => a.dataset.at - b.dataset.at);
	const tall = groups.map((g) => g.offsetHeight);
	// Hidden (not on screen yet): nothing to measure
	if (!tall.some(Boolean)) return;
	let best = null;
	for (let mask = 0; mask < 1 << groups.length; mask++) {
		const h = [0, 0];
		groups.forEach((_, i) => { h[(mask >> i) & 1] += tall[i]; });
		const score = Math.max(h[0], h[1]);
		if (!best || score < best.score - 1) best = { mask, score };
	}
	const want = [0, 1].map((c) => groups.filter((_, i) => ((best.mask >> i) & 1) === c));
	// As they are already: nothing moved (moving them changes the box's
	// size, which calls this again)
	if (want.every((w, c) => w.length === cols[c].children.length && w.every((g, k) => cols[c].children[k] === g))) return;
	want.forEach((w, c) => cols[c].append(...w));
}
const boardsSeen = new ResizeObserver(() => balanceBoards());
boardsSeen.observe($("boards"));

function renderBoards() {
	const box = $("boards");
	const boards = state.boards[state.device];
	if (!boards || !BOARDS[state.device]) return;
	if (box.dataset.device !== state.device) {
		// Two columns, the groups placed so the taller is as short as can
		// be (balanceBoards)
		const cols = [document.createElement("div"), document.createElement("div")];
		for (const c of cols) c.className = "board-col";
		box.replaceChildren(...cols);
		box.classList.add("board-cols");
		box.dataset.device = state.device;
		let list = null, group = null;
		for (const b of boards) {
			if (b.group !== group) {
				group = b.group;
				const g = document.createElement("div");
				g.className = "group";
				g.dataset.at = box.querySelectorAll(".group").length;
				const head = document.createElement("h2");
				head.id = "board-group-" + b.group;
				head.textContent = BOARD_GROUPS[b.group] || b.group;
				list = document.createElement("div");
				list.className = "list boards";
				list.dataset.group = "board";
				list.setAttribute("role", "radiogroup");
				list.setAttribute("aria-labelledby", head.id);
				g.append(head, list);
				cols[0].append(g);
			}
			const o = document.createElement("button");
			o.className = "row";
			o.dataset.value = b.id;
			o.setAttribute("role", "radio");
			const text = document.createElement("span");
			text.className = "text";
			const name = document.createElement("b");
			name.textContent = b.name;
			text.append(name);
			if (b.id === "not-sure") {
				const line = document.createElement("span");
				line.textContent = "Writes nothing: the card drives panel " + DEFAULT_PANEL + ", its own default.";
				text.append(line);
			}
			if (b.clone) {
				const line = document.createElement("span");
				line.textContent = b.tested ? "dArkOS runs on it. Not tried with ZyperOS yet." : "Not tried with ZyperOS or dArkOS yet.";
				text.append(line);
			}
			const value = document.createElement("span");
			value.className = "value";
			value.textContent = /panel/i.test(b.name) || b.id === "not-sure" ? "" : "panel " + (b.panel || DEFAULT_PANEL);
			o.append(text, value);
			list.append(o);
		}
		balanceBoards();
	}
	for (const b of box.querySelectorAll("[data-value]")) {
		const on = b.dataset.value === state.board;
		b.classList.toggle("on", on);
		b.setAttribute("aria-checked", on);
	}
	renderMotor();
}

// The motor's switch, beside a board that can take one: what it does, and
// its state
function renderMotor() {
	const b = boardFor(state.device, state.action);
	const fits = motorFits(b);
	$("motor-group").hidden = !fits;
	if (!fits) return;
	const on = state.motor;
	$("motor-row").classList.toggle("on", on);
	$("motor-row").setAttribute("aria-checked", on);
	$("motor-value").textContent = on ? "On" : "Off";
	$("motor-what").textContent = on
		? "It runs when a game rumbles, and stays still the rest of the time."
		: "Only if you or a shop fitted one inside it. Without this, it runs all the time.";
}

function renderSource() {
	const rel = document.querySelector('[data-group=source] [data-value="release"]');
	rel.disabled = !state.release && !!state.releaseError;
	const noImage = state.release && state.devices && state.device && !state.devices.includes(state.device);
	$("release-what").textContent = !state.release ? state.releaseError || "Looking on GitHub"
		: noImage ? "Has no card image for " + THE[state.device]
		: "From GitHub, checked against the release's SHA256SUMS";
	$("release-what").classList.toggle("warn", !!noImage && state.source === "release");
	$("release-value").textContent = state.release ? state.release : "";
	const line = $("file-what");
	let warn = false;
	if (state.image) {
		const img = state.image;
		$("file-title").textContent = img.name;
		line.textContent = "For " + THE[img.device] + " · " + size(img.image_bytes)
			+ (img.checksum ? " · checked against the SHA256SUMS beside it" : " · no SHA256SUMS beside it");
		warn = !imageFor(img, state.device);
		$("file-value").textContent = "Change";
	} else {
		$("file-title").textContent = "Image file";
		line.textContent = "An .img.xz or .img on this computer. You can drop one on this window.";
		$("file-value").textContent = "Choose";
	}
	if (state.imageError) {
		line.textContent = state.imageError;
		warn = true;
	}
	if (state.imageReading) {
		$("file-title").textContent = state.imageReading;
		line.textContent = "Reading the image: which handheld it is for, and what it carries";
		$("file-value").textContent = "";
		warn = false;
	}
	line.classList.toggle("warn", warn && state.source === "file");
	setOn("source", state.source);
}

// The Systems step: a box a system, in the home's order, the systems first
// and the engines and apps after them, each group with its count and All
// and None. Made once; then each box follows state.systemsOff. With the
// player's PICO-8 going on the card, PICO-8 says so: on for it, and the zip
// still goes on the card when it is turned off
function renderSystems(card) {
	const groups = { systems: $("sys-systems"), apps: $("sys-apps") };
	if (!groups.systems.childElementCount) {
		for (const s of SYSTEMS) {
			const label = document.createElement("label");
			label.className = "sys";
			label.dataset.tag = s.tag;
			const box = document.createElement("input");
			box.type = "checkbox";
			box.value = s.tag;
			const name = document.createElement("span");
			name.textContent = s.name;
			if (s.tag === "PICO8") {
				const note = document.createElement("small");
				note.className = "sys-note";
				note.id = "sys-pico8-note";
				note.hidden = true;
				name.append(note);
			}
			label.append(box, name);
			(s.app ? groups.apps : groups.systems).append(label);
		}
	}
	if (state.step !== "systems") return;
	const shown = new Set(systemsFor(state.device).map((s) => s.tag));
	for (const label of document.querySelectorAll(".sys")) {
		const tag = label.dataset.tag;
		label.hidden = !shown.has(tag);
		const on = !state.systemsOff.has(tag);
		label.querySelector("input").checked = on;
		label.classList.toggle("off", !on);
	}
	const note = $("sys-pico8-note");
	note.hidden = !pico8Sends();
	note.textContent = state.systemsOff.has("PICO8") ? "Your PICO-8 is still copied to the card" : "On, for the PICO-8 you added";
	for (const [group, list] of Object.entries(groups)) {
		const tags = SYSTEMS.filter((s) => !!s.app === (group === "apps") && shown.has(s.tag)).map((s) => s.tag);
		const on = tags.filter((t) => !state.systemsOff.has(t)).length;
		$("sys-" + group + "-count").textContent = on + " of " + tags.length;
		const box = list.closest(".group");
		// The choice as it stands, in green: All when every one is on, None
		// when none is; both stay there to press
		box.querySelector("[data-sys=all]").setAttribute("aria-pressed", String(on === tags.length));
		box.querySelector("[data-sys=none]").setAttribute("aria-pressed", String(on === 0));
	}
}

// The review: the card by name, reader, disk and size; each choice with a
// way back to its step; what happens to the card; for an erase, a box to
// checkbox that names the card and its size
function renderReview(card) {
	if (state.step !== "review") return;
	for (const id of ["summary", "review-box", "review-hint", "review-left"]) $(id).hidden = !card;
	if (!card) {
		$("review-name").textContent = "The card isn't there anymore";
		$("review-detail").textContent = "Insert it again, or go back to Card and choose another.";
		$("review-size").textContent = "";
		return;
	}
	const action = state.action;
	const fresh = action === "fresh";
	const drive = action === "drive";
	const games = action === "games";
	const plan = planFor(card);
	$("review-name").textContent = cardName(card);
	const [line] = describe(card);
	$("review-detail").textContent = [line, card.id].filter(Boolean).join(" · ");
	$("review-size").textContent = size(card.size_bytes);

	const rows = [
		["device", "Handheld", DEVICE[state.device] + (plan.board ? " · " + boardLabel(plan.board) : "")
			+ (plan.motor ? " · rumble motor added" : "")],
		["action", "What to do", games ? "Add games and more" : fresh ? "Erase and install"
			: drive ? "Update over Flash Drive" : "Update card"],
	];
	if (fresh) rows.push(["setup", "Set up", plan.later ? "Later: your handheld sets up the card" : "Now: the card is set up here"]);
	if ((games || plan.gamesNow) && plan.games.length) rows.push(["games", "Games", gamesN(plan.games.length) + " · " + size(plan.bytes)]);
	const bios = games || plan.gamesNow ? biosPicks() : [];
	const artN = games ? artCopied() : 0, cardArtN = games ? cardArtList().length : 0;
	if (artN + cardArtN) rows.push(["games", "Box art", "Downloaded for " + gamesN(artN + cardArtN)]);
	if (bios.length) rows.push(["games", "BIOS files", bios.length > 2 ? plural(bios.length, "file", "files") : bios.map((b) => b.path.split("/").pop()).join(", ")]);
	// PICO-8 and PortMaster added on Add Files, each its own box
	const p8Now = (games || plan.gamesNow) && (plan.pico8 || plan.gamesPico8);
	if (p8Now) rows.push(["games", "PICO-8", (plan.pico8 || plan.gamesPico8).version || "Your zip"]);
	if ((games || plan.gamesNow) && (plan.gamesNow ? plan.gamesPm : plan.portmaster))
		rows.push(["games", "PortMaster", state.pmRelease ? state.pmRelease.version : "Latest"]);
	// The handheld's own Update Channel picks it: nothing to change here
	if (drive) rows.push([null, "ZyperOS", "ZyperOS " + driveVersion(card) + ", from GitHub · " + channel(card.handheld) + " channel"]);
	else if (!games) rows.push(["source", "ZyperOS", state.source === "file" && state.image
		? state.image.name + (state.image.checksum ? "" : ", no SHA256SUMS beside it") : zyperos() + ", from GitHub"]);
	if (applies("systems", card)) {
		const all = systemsFor(state.device).length, off = plan.systemsOff.length;
		rows.push(["systems", "Systems", off ? (all - off) + " of " + all : "All " + all]);
	}
	// Two to a line, each its label, value and Change on one line, the values
	// lined up; ZyperOS (an image file's name can be long) across both,
	// last, and so the last of an odd number
	const wideRow = (r) => r[0] === "source" || r[0] === null;
	const order = ["device", "action", "setup", "systems", "games"];
	rows.sort((a, b) => wideRow(a) - wideRow(b) || order.indexOf(a[0]) - order.indexOf(b[0]));
	const halves = rows.filter((r) => !wideRow(r)).length;
	const sum = $("summary");
	const key = JSON.stringify(rows);
	if (sum.dataset.key !== key) sum.replaceChildren(...rows.map(([step, key, value], i) => {
		const r = document.createElement("div");
		r.className = "row" + (wideRow([step]) || (halves % 2 && i === halves - 1) ? " wide" : "");
		const k = document.createElement("span");
		k.className = "key";
		k.textContent = key;
		const v = document.createElement("span");
		v.className = "text";
		const b = document.createElement("b");
		b.textContent = value;
		b.title = value;
		v.append(b);
		const change = document.createElement("button");
		change.className = "link";
		change.type = "button";
		change.dataset.goto = step;
		change.textContent = "Change";
		change.setAttribute("aria-label", "Change " + key.toLowerCase());
		change.hidden = !step;
		r.append(k, v, change);
		return r;
	}));
	if (sum.dataset.key !== key) { sum.dataset.key = key; fitSummary(); }

	const yours = plan.pico8 ? "Your " + p8(plan.pico8.version) : "";
	const pmLine = plan.portmaster ? "PortMaster's full installer, " + pmSize() + ", is copied to " + PM_FOLDER + "." : "";
	// Add games now, and Update card: what is done, in order
	const p8Later = plan.gamesPico8, pmLater = plan.gamesPm;
	const copyStep = !plan.gamesNow ? ""
		: plan.games.length ? "Copy " + gamesN(plan.games.length)
		: "Copy " + [bios.length && plural(bios.length, "BIOS file", "BIOS files"), p8Later && "PICO-8", pmLater && "PortMaster"].filter(Boolean).join(" and ");
	const steps = (first) => ({ steps: [first, plan.gamesNow && plan.made ? "Compress " + gamesN(plan.made) : "", copyStep] });
	// Update card where nothing can be copied with it: why, and when
	const noAdd = action === "update" && !!card.device && !card.flash_drive && !gamesWithUpdate(card)
		? (!card.started ? "Games can be copied after the card's first start, with Add games and more."
			: "Games can't be copied: this computer can't see the card's ZYPEROS partition. Remove the card and insert it again to copy them in this update.")
		: "";
	const has = contents(card);
	const unchanged = ["Nothing else on the card changes.", "No password is asked."];
	// What happens, one sentence a line, in small groups; a warning ({ warn })
	// on its own line in the warning color
	const resumed = games && state.session.resume && state.session.resume.carry ? state.session.resume : null;
	const groups = games
		? [
			resumed ? ["Continuing from your last session: " + (resumed.done ? gamesN(resumed.done) + " were copied to the card before it stopped, and " : "")
				+ gamesN(plan.games.length) + (plan.games.length === 1 ? " is" : " are") + " left to add."] : [],
			plan.made ? [gamesN(plan.made) + (plan.made === 1 ? " is" : " are") + " compressed on this computer" + (plan.made < plan.games.length ? ", while the others are copied." : ", each copied once it's done."),
				plan.keepDir ? "The compressed files are kept in " + plan.keepDir + "." : "The compressed files are deleted once they're on the card."] : [],
			plan.zips ? [gamesN(plan.zips) + " in .7z files " + (plan.zips === 1 ? "is" : "are") + " repacked as .zip, which ZyperOS opens."] : [],
			plan.games.length ? ["Each game is copied to its system's folder in Roms/ on the card.",
				state.games.checkCopies ? "Each is read back and compared before it is put in place." : "",
				resumed ? "" : "Games already on the card are asked about first."] : [],
			bios.length ? [(bios.length === 1 ? "The BIOS file is" : "The BIOS files are") + " copied to the card's Bios folder."] : [],
			artN + cardArtN ? [artN ? "Box art downloaded for " + gamesN(artN) + " is copied with them." : "",
				cardArtN ? "Box art downloaded for " + gamesN(cardArtN) + " already on the card is put beside them." : "",
				[...state.games.art.dl.values()].some((d) => d.st === "regot") ? "Downloaded box art replaces the box art those games had." : ""] : [],
			[plan.pico8 ? yours + " is copied to Bios/PICO-8." : "", pmLine],
			unchanged,
		]
		: drive
		? [["Copies the " + ["ZyperOS", driveVersion(card)].filter(Boolean).join(" ") + " update to the handheld.", "Keeps the games, music and saves on the card."]]
		: fresh
			// The facts only, in order: what the boxes above don't say
			? [[{ warn: "Erases everything on the card" + (has.length ? ", including " + has.join(", ") : "") + "." }],
				[steps("Install ZyperOS")]]
			// (one step alone needs no list)
			: [["Keeps the games, music and saves on the card.", noAdd],
				plan.gamesNow ? [steps("Update ZyperOS")] : []];
	// What was chosen that can't go on this card, and why: above the box,
	// which says only what happens
	const left = [];
	// A BIOS file the games selected need, neither on the card nor going
	// on it (Add Files' BIOS panel says "Missing")
	if (games || plan.gamesNow) for (const [b, n] of biosNeeded()) {
		if (b.optional || !n) continue;
		const mine = biosMine(b.key), there = biosOnCard(b.key);
		if ((mine && mine.good && !state.games.biosSkip.has(b.key)) || (there && there.good)) continue;
		left.push({ warn: biosFile(b) + " is missing, for " + b.what + ": " + (n === 1 ? "the game selected won't start." : "the " + n + " games selected won't start.") });
	}
	// An update to a release older than the card's (an image file says no
	// version: not known)
	if (!drive && !games && !fresh && state.source !== "file" && state.release && card.version && older(state.release, card.version))
		left.push({ warn: "ZyperOS " + state.release + " is older than the card's ZyperOS " + card.version + "." });
	if (!fresh && !games && card.started && !card.volume && !pico8Ok() && !pmWanted())
		left.push({ warn: "PICO-8 and PortMaster can't be added now: " + lower(NOT_MOUNTED) });
	$("review-left").hidden = !left.length;
	$("review-left").replaceChildren(...left.map((x) => {
		const p = document.createElement("p");
		p.className = "line warn";
		p.textContent = x.warn;
		return p;
	}));
	$("review-what").replaceChildren(...groups.map((g) => g.filter(Boolean)).filter((g) => g.length).map((g) => {
		// (numbered steps, each a line)
		if (g[0].steps) {
			const ol = document.createElement("ol");
			ol.className = "review-steps";
			ol.append(...g[0].steps.filter(Boolean).map((t) => { const li = document.createElement("li"); li.textContent = t; return li; }));
			return ol;
		}
		const para = document.createElement("p");
		para.append(...g.map((line) => {
			const l = document.createElement("span");
			l.className = "line" + (line.warn ? " warn" : "");
			l.textContent = line.warn || line;
			return l;
		}));
		return para;
	}));
	$("review-box").classList.toggle("erase", fresh);
	$("erase-row").hidden = !fresh;
	$("check-row").hidden = !games;
	$("check-copies").checked = state.games.checkCopies;
	$("erase-check").checked = fresh && state.eraseFor === eraseKey(card);
	$("erase-text").textContent = "Erase " + cardName(card) + ", " + size(card.size_bytes);
	renderReviewDl();
	$("review-hint").textContent = drive || games ? "" : "Your computer may ask for your password to write the card.";
	$("review-hint").hidden = drive || games;
}

// The version Update over Flash Drive copies, once GitHub has said it
function driveVersion(card) {
	const offer = updatable(card) && state.drive[driveKey(card.handheld)];
	return offer && offer.version ? offer.version : "";
}

// What the write does, from the choices: the card, the device, the action,
// the PICO-8 zip and PortMaster's file when they go, where PICO-8 goes, the
// board, and whether the finished page says to add PortMaster later
function planFor(card) {
	const action = state.action;
	// Update over Flash Drive takes nothing but the update
	if (action === "drive")
		return { card, device: state.device, action, pico8: null, rides: false, board: null, portmaster: false,
			systemsOff: [], version: driveVersion(card) };
	// Add games takes nothing but the games
	if (action === "games") {
		const games = picked();
		return { card, device: state.device, action, pico8: pico8Sends() ? state.pico8 : null, rides: false, board: null, portmaster: pmSends(),
			systemsOff: [], games, bytes: games.reduce((n, g) => n + g.bytes, 0),
			made: games.filter((g) => g.make === "hive" || g.make === "chd").length,
			zips: games.filter((g) => g.make === "zip" || g.make === "unpack").length,
			keepDir: state.games.compress && state.games.keep ? state.games.keepDir : null };
	}
	// (PICO-8 and PortMaster: on Add Files, with the games, after the write)
	const board = boardFor(state.device, action);
	return { card, device: state.device, action, pico8: null, rides: false, board, motor: motorFor(board),
		portmaster: false, systemsOff: applies("systems", card) ? systemsOff(state.device) : [],
		// The handheld's first start sets the card up (install.rs's FreshLater)
		later: action === "fresh" && state.setup === "later",
		// Add games now, and Update card with anything added: sent once
		// ZyperOS is on
		...(gamesFirst() || (gamesWithUpdate(card) && anyAdded()) ? gamesPlan() : {}) };
}

// The games part of a job: those selected, and how they are made
function gamesPlan() {
	const games = picked();
	return { games, gamesNow: true, bytes: games.reduce((n, g) => n + g.bytes, 0),
		gamesPico8: pico8Sends() ? state.pico8 : null, gamesPm: pmSends(),
		made: games.filter((g) => g.make === "hive" || g.make === "chd").length,
		zips: games.filter((g) => g.make === "zip" || g.make === "unpack").length,
		keepDir: state.games.compress && state.games.keep ? state.games.keepDir : null };
}

// ---- Add games -------------------------------------------------------------

// A game's shelf: the one found. One with no shelf known is with the games
// that can't be added
function shelfOf(g) {
	return g.tag || null;
}

// `path` is `root` or in it
function under(path, root) {
	return path === root || path.startsWith(root + "/") || path.startsWith(root + "\\");
}

// The games that can be added: a shelf known, from a folder still picked
// (one taken away takes its games, with no new look), none refused
function addable() {
	const g = state.games;
	if (!g.scan) return [];
	if (memo && memo.addable) return memo.addable;
	const out = g.scan.games.filter((x) => x.tag && g.paths.some((p) => under(x.path, p)) && !g.refused.has(x.id));
	if (memo) memo.addable = out;
	return out;
}

// The games selected, each with its shelf, what it is made into there, at
// which quality, and about how big that is: {id, name, tag, make, preset, bytes}
function picked() {
	const g = state.games;
	if (!g.scan) return [];
	if (memo && memo.picked) return memo.picked;
	const out = addable().filter((x) => g.on.has(x.id)).map((x) => {
		const make = makeOf(x), preset = presetOf(x);
		return { id: x.id, name: x.name, tag: shelfOf(x), make, preset, bytes: estimateOf(x, make, preset), game: x };
	});
	if (memo) memo.picked = out;
	return out;
}

// ---- BIOS ---------------------------------------------------------------
//
// The BIOS the selected games need on their shelves (games.rs's needs, from
// config/systems.cfg by bios.rs), then the optional ones of those shelves.
// Each: on the card already (a good copy), one of the player's to copy (a
// file the look found by its name, or one chosen), or missing. Never
// downloaded; a game is copied without its BIOS all the same

// Every BIOS file found: those the BIOS panel's Look in a folder gave, the
// only way BIOS files are added (the games' look takes nothing from a BIOS
// folder, and leaves BIOS files out)
function biosAllFound() {
	return state.games.biosFound;
}

// The BIOS rows: those the games selected need, the optional ones of their
// shelves, any other found among the player's files, suggested, and every
// one already in the card's Bios folder: [bios, games needing it]
function biosNeeded() {
	const known = biosKnown();
	if (!known) return [];
	const on = picked();
	const need = new Map();
	for (const x of on) {
		const k = x.tag && x.game.needs ? x.game.needs[x.tag] : null;
		if (k) need.set(k, (need.get(k) || 0) + 1);
	}
	const tags = new Set(on.map((x) => x.tag).filter(Boolean));
	const found = new Set(biosAllFound().map((f) => f.key));
	const g = state.games;
	const onCard = new Set(((g.scan && g.scanCard === g.biosInfoFor ? g.scan.bios_on_card : g.biosInfo && g.biosInfo.on_card) || []).map((x) => x[0]));
	return known
		.filter((b) => (b.optional ? tags.has(b.tag) : need.has(b.key)) || found.has(b.key) || onCard.has(b.key))
		.map((b) => [b, need.get(b.key) || 0]);
}

// Every BIOS the installer knows, and those on the card: the look's, else
// bios_info's, asked for the card chosen (the panel works with no game
// folder looked through)
function biosKnown() {
	const g = state.games, card = gamesCard(), id = card ? card.id : null;
	if (g.biosInfoFor !== id) {
		g.biosInfoFor = id;
		invoke("bios_info", { card: id }).then((i) => { if (g.biosInfoFor === id) { g.biosInfo = i; render(); } }, () => {});
	}
	return (g.scan && g.scan.bios_known) || (g.biosInfo && g.biosInfo.known) || null;
}

// A BIOS's copy on the card, and the player's to copy, by key
function biosOnCard(key) {
	const g = state.games;
	const list = g.scan && g.scanCard === g.biosInfoFor ? g.scan.bios_on_card : g.biosInfo && g.biosInfo.on_card;
	const c = list ? list.find((x) => x[0] === key) : null;
	return c ? { name: c[1], good: c[2] } : null;
}
function biosMine(key) {
	const g = state.games;
	if (g.bios[key]) return g.bios[key];
	// One the look found, a good copy first; not over a good one on the card
	const card = biosOnCard(key);
	if (card && card.good) return null;
	const found = biosAllFound().filter((f) => f.key === key);
	return found.find((f) => f.good) || found[0] || null;
}

// The BIOS files to copy: the player's good copies for the rows shown, but
// those the player said not to
function biosPicks() {
	return biosNeeded().filter(([b]) => !state.games.biosSkip.has(b.key)).map(([b]) => biosMine(b.key))
		.filter((f) => f && f.good).map((f) => ({ key: f.key, path: f.path }));
}

function biosFile(b) {
	return b.names[0].split("/").pop();
}

// Add Files' sources, each a button with what it holds beside it, in the
// warning color when it needs the player (a BIOS file missing or the wrong
// size), and its pane under it: one open at a time, closed by Esc, a click
// outside it, or its button again
function foldSummaries() {
	const g = state.games;
	const out = {};
	out.sources = !g.paths.length ? [""]
		: !g.scan ? [plural(g.paths.length, "place", "places")]
		: [gamesN(addable().length)];
	const w = g.media, m = mediaOf();
	const on = [w.details && "details", w.covers && "box art", w.videos && "videos"].filter(Boolean);
	const bytes = (w.covers ? m.covers : 0) + (w.videos ? m.videos : 0);
	out.media = !g.scan || !picked().length ? [""] : !on.length ? ["off"] : [bytes ? size(bytes) : on.length === 3 ? "on" : on.join(", ")];
	let missing = 0, wrong = 0, copy = 0;
	for (const [b] of biosNeeded()) {
		const mine = biosMine(b.key), card = biosOnCard(b.key);
		if (mine && !mine.good) wrong++;
		else if (mine && mine.good) { if (!g.biosSkip.has(b.key)) copy++; }
		else if (card && !card.good) wrong++;
		else if (!card && !b.optional) missing++;
	}
	const parts = [missing && missing + " missing", wrong && wrong + " wrong size", copy && copy + " to copy"].filter(Boolean);
	out.bios = [parts.join(" · ") || "All set", missing + wrong > 0];
	return out;
}
function renderFolds() {
	if (state.step !== "games") return;
	const sums = foldSummaries();
	for (const k of ["sources", "media", "bios"]) {
		const sum = $(k + "-sum");
		sum.textContent = sums[k][0];
		sum.classList.toggle("warn", !!sums[k][1]);
	}
	$("sources-none").hidden = state.games.paths.length > 0;
	$("src-files").title = !state.games.paths.length ? "Add the folders or files your games are in." : plural(state.games.paths.length, "place", "places") + " added. Click to see them, add more, or remove one.";
	$("media-none").hidden = !$("media-pane").hidden;
}
// The pane under its button, at the button's left edge, moved left only as
// far as it must to fit
function popAt(pop, anchor) {
	pop.hidden = false;
	const host = pop.offsetParent || document.body;
	const h = host.getBoundingClientRect(), r = anchor.getBoundingClientRect();
	const room = document.documentElement.clientWidth - 8;
	const left = Math.max(8, Math.min(r.left, room - pop.offsetWidth));
	pop.style.left = (left - h.left + host.scrollLeft) + "px";
	pop.style.top = (r.bottom + 4 - h.top + host.scrollTop) + "px";
}
function popClose() {
	for (const p of document.querySelectorAll(".src-pop:not([hidden])")) p.hidden = true;
	for (const b of document.querySelectorAll("[data-pop]")) b.setAttribute("aria-expanded", "false");
}
function popOpen(id, anchor) {
	const pop = $(id);
	popClose();
	popAt(pop, anchor);
	anchor.setAttribute("aria-expanded", "true");
	if (id === "pop-media") artKept();
	const f = pop.querySelector("button:not([disabled]), input:not([disabled]), select:not([disabled])");
	if (f) f.focus({ preventScroll: true });
}
document.addEventListener("click", (e) => {
	// Inside or outside by where the click landed: its path, taken as it was
	// sent, still holds what it was on when the click redrew that (a folder's
	// ×, a system's line in the list)
	const path = e.composedPath().filter((n) => n.nodeType === 1);
	const at = (sel) => path.find((n) => n.matches(sel));
	const b = at("[data-pop]");
	if (b) {
		if ($(b.dataset.pop).hidden) popOpen(b.dataset.pop, b); else popClose();
		return;
	}
	// Add: its menu, over the pane it's in
	const add = at("[data-addmenu]");
	const m = $("add-menu");
	if (add) {
		if (!m.hidden && m.anchor === add) { m.hidden = true; return; }
		m.anchor = add;
		popAt(m, add);
		m.querySelector("button").focus({ preventScroll: true });
		return;
	}
	if (at("#add-menu")) { m.hidden = true; return; }
	if (!at(".src-pop")) popClose();
	else m.hidden = true;
});
// Esc closes the top one: Add's menu, then the pane
document.addEventListener("keydown", (e) => {
	if (e.key !== "Escape") return;
	const m = $("add-menu");
	const open = [...document.querySelectorAll(".src-pop:not([hidden])")];
	if (!open.length) return;
	e.preventDefault();
	e.stopImmediatePropagation();
	if (!m.hidden) { m.hidden = true; if (m.anchor) m.anchor.focus({ preventScroll: true }); return; }
	const b = document.querySelector(`[data-pop="${open[0].id}"]`);
	popClose();
	if (b) b.focus({ preventScroll: true });
}, true);
$("add-menu").addEventListener("keydown", (e) => {
	if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
	e.preventDefault();
	const items = [...$("add-menu").querySelectorAll("button")];
	const i = items.indexOf(document.activeElement);
	items[(i + (e.key === "ArrowDown" ? 1 : items.length - 1)) % items.length].focus();
});

function renderBios() {
	const g = state.games;
	const rows = biosNeeded();
	const panel = $("bios-panel");
	// From the start, so the page says it's where BIOS files go too: what
	// the games selected need once there are some
	panel.hidden = false;
	const forGames = rows.some(([b, n]) => n > 0 || b.optional);
	const carded = rows.some(([b]) => biosOnCard(b.key));
	$("bios-sub").textContent = !(g.scan && g.scan.games.length)
		? "Some games start only with their system's BIOS file. Find yours with Add."
			+ (carded ? " Those already on the card are listed." : "")
		: forGames ? ""
		: "None of your selected games needs a BIOS file." + (carded ? " Those listed are already on the card." : "");
	renderFolds();
	const look = $("bios-look");
	look.disabled = g.biosLooking;
	look.classList.toggle("busy", !!g.biosLooking);
	// The good copies found that the card hasn't, suggested
	const fresh = new Set(biosAllFound().filter((f) => f.good && !(biosOnCard(f.key) || {}).good && !g.biosSkip.has(f.key)).map((f) => f.key));
	const note = $("bios-found");
	note.textContent = g.biosNote || (fresh.size ? plural(fresh.size, "found to copy", "found to copy") : "");
	note.hidden = !note.textContent;
	note.classList.toggle("warn", !!g.biosNote);
	// Grouped: those the games selected need (the ones that need the player
	// first: missing, a wrong copy, one found to copy), those on the card,
	// then the optional ones, folded. Never by its box, so selecting one
	// leaves it where it is
	const need = ([b]) => {
		const mine = biosMine(b.key), card = biosOnCard(b.key);
		if (mine && !mine.good) return 0;
		if (!mine && !(card && card.good)) return 0;
		if (mine && mine.good) return 1;
		return 2;
	};
	const sorted = rows.slice().sort((x, y) => need(x) - need(y));
	const needed = sorted.filter(([b, n]) => !b.optional && n > 0);
	const onCard = sorted.filter((r) => !needed.includes(r) && biosOnCard(r[0].key) && !biosMine(r[0].key));
	const optional = sorted.filter((r) => !needed.includes(r) && !onCard.includes(r));
	const groups = [["Needed by the selected games", needed], ["Already on the card", onCard], ["Optional", optional]];
	const shown = groups.flatMap(([, r]) => r);
	const key = JSON.stringify([g.biosAll, g.biosAsk, !!g.biosDeleting, groups.map(([, r]) => r.map(([b, n]) => [b.key, n, biosMine(b.key), biosOnCard(b.key), g.biosSkip.has(b.key)]))]);
	const box = $("bios-rows");
	if (box.dataset.key === key) return;
	box.dataset.key = key;
	const row = ([b, n]) => {
		// The whole row chooses the player's copy of it (all but its box)
		const r = document.createElement("div");
		r.className = "bios-row";
		r.dataset.bios = b.key;
		r.setAttribute("role", "button");
		r.tabIndex = 0;
		r.style.setProperty("--sys", SYS_COLOR.get(b.key.split("-")[0]) || "var(--text-dim)");
		const name = document.createElement("span");
		name.className = "bios-name";
		name.textContent = biosFile(b);
		const what = document.createElement("span");
		what.className = "bios-what";
		what.textContent = b.optional ? "Optional, for " + b.what : "For " + b.what + (n ? " · " + plural(n, "game", "games") + " selected" : "");
		const st = document.createElement("span");
		st.className = "bios-state";
		const card = biosOnCard(b.key), mine = biosMine(b.key);
		const skip = state.games.biosSkip.has(b.key);
		if (mine && mine.good && skip) {
			st.textContent = "Not copied";
			st.title = mine.path;
		} else if (mine && mine.good) {
			st.textContent = card && card.good ? "Replaces the card's" : "Copied from your files";
			st.classList.add("good");
			st.title = mine.path;
		} else if (mine) {
			st.textContent = "Wrong size: " + size(mine.bytes);
			st.classList.add("warn");
			st.title = mine.path + " is no size a good copy of " + biosFile(b) + " is. It won't be copied.";
		} else if (card && card.good) {
			st.textContent = "On the card";
			st.classList.add("good");
		} else if (card) {
			st.textContent = "On the card, wrong size";
			st.classList.add("warn");
		} else {
			st.textContent = b.optional ? "Not on the card" : "Missing: " + (n === 1 ? "it won't start" : "they won't start");
			if (!b.optional) st.classList.add("warn");
		}
		r.title = (mine ? "Click to choose another copy of " : "Click to choose your copy of ") + biosFile(b);
		r.setAttribute("aria-label", r.title);
		// Its box: selected, the player's good copy goes onto the card (a new
		// one selected); greyed with nothing of theirs good to copy
		const tick = document.createElement("input");
		tick.type = "checkbox";
		tick.className = "bios-tick";
		tick.dataset.biosTick = b.key;
		const can = !!(mine && mine.good);
		tick.disabled = !can;
		tick.checked = can && !skip;
		tick.title = can ? (skip ? "Not copied onto the card: select to copy it" : "Copied onto the card: deselect to leave it out")
			: "Nothing of yours to copy: click the row to choose your copy";
		tick.setAttribute("aria-label", "Copy " + biosFile(b) + " onto the card");
		r.append(tick, name, st, what);
		r.title = what.textContent + ". " + r.title;
		// On the card (and nothing of the player's to copy over it): Delete,
		// asking first in the row
		if (card && !mine) {
			const del = h("button", { type: "button", class: "link warn bios-del", "data-bios-del": b.key, text: "Delete",
				title: "Delete " + biosFile(b) + " from the card", disabled: !!g.biosDeleting });
			r.append(del);
			if (g.biosAsk === b.key) r.append(h("div", { class: "bios-ask" },
				"Delete " + biosFile(b) + " from the card?" + (b.optional ? "" : " Games that need it won't start."),
				h("button", { type: "button", class: "link warn", "data-bios-yes": b.key, text: "Delete", disabled: !!g.biosDeleting }),
				h("button", { type: "button", class: "link", "data-bios-no": b.key, text: "Cancel" })));
		}
		return r;
	};
	const out = [];
	for (const [title, r] of groups) {
		if (!r.length) continue;
		if (title === "Optional") {
			const f = document.createElement("button");
			f.type = "button";
			f.className = "bm-fold";
			f.id = "bios-all";
			f.setAttribute("aria-expanded", String(!!g.biosAll));
			f.textContent = "Optional (" + r.length + ") " + (g.biosAll ? "▾" : "▸");
			out.push(f);
			if (g.biosAll) out.push(...r.map(row));
			continue;
		}
		const h = document.createElement("div");
		h.className = "bm-h";
		h.textContent = title;
		out.push(h, ...r.map(row));
	}
	box.replaceChildren(...out);
}

$("card-check").addEventListener("click", async () => {
	const g = state.games, card = selected();
	g.cardChanged = false;
	g.cardAsk++;
	render();
	if (!card) return;
	try {
		await invoke("index_card", { card: card.id, again: true });
	} catch (err) {
		g.error = sentence(String(err));
	}
	// The BIOS panel and the games found, looked for again in what was read
	g.biosInfoFor = undefined;
	delete state.usage[card.id];
	if (g.paths.length) scanGames();
	else render();
});
$("bios-rows").addEventListener("click", (e) => {
	if (!e.target.closest("#bios-all")) return;
	e.stopPropagation();
	state.games.biosAll = !state.games.biosAll;
	render();
	$("bios-all").focus({ preventScroll: true });
}, true);
$("bios-look").addEventListener("click", async () => {
	const g = state.games;
	if (g.biosLooking) return;
	g.biosLooking = true;
	render();
	try {
		const found = await invoke("find_bios");
		if (found) {
			const have = new Set(biosAllFound().map((f) => f.path));
			g.biosFound.push(...found.filter((f) => !have.has(f.path)));
			g.biosNote = found.length ? null : "No BIOS files found in that folder.";
			// something found: the pane closes, as after any pick on this page
			if (found.length) popClose();
		}
	} catch (err) {
		g.biosNote = sentence(String(err));
	} finally {
		g.biosLooking = false;
		render();
	}
});

// Delete on a BIOS file on the card: asked in its row, then deleted, the
// card read again as Check it again reads it
$("bios-rows").addEventListener("click", async (e) => {
	const g = state.games;
	const ask = e.target.closest("[data-bios-del]"), yes = e.target.closest("[data-bios-yes]"), no = e.target.closest("[data-bios-no]");
	if (!ask && !yes && !no) return;
	if (ask) g.biosAsk = g.biosAsk === ask.dataset.biosDel ? null : ask.dataset.biosDel;
	if (no) g.biosAsk = null;
	if (!yes) return render();
	const card = selected();
	if (!card || g.biosDeleting) return;
	g.biosDeleting = true;
	render();
	try {
		await invoke("card_bios_delete", { card: card.id, key: yes.dataset.biosYes });
		g.biosNote = null;
		await invoke("index_card", { card: card.id, again: true });
	} catch (err) {
		g.biosNote = sentence(String(err));
	}
	g.biosAsk = null;
	g.biosDeleting = false;
	g.biosInfoFor = undefined;
	delete state.usage[card.id];
	if (g.paths.length) scanGames();
	else render();
});

// A row's box: copied or not; anywhere else in the row (or Enter or Space
// on it): the player's copy chosen
$("bios-rows").addEventListener("change", (e) => {
	const t = e.target.closest("[data-bios-tick]");
	if (!t) return;
	const s = state.games.biosSkip, k = t.dataset.biosTick;
	if (t.checked) s.delete(k); else s.add(k);
	render();
});
$("bios-rows").addEventListener("keydown", (e) => {
	if ((e.key === "Enter" || e.key === " ") && e.target.matches(".bios-row")) { e.preventDefault(); e.target.click(); }
});
$("bios-rows").addEventListener("click", async (e) => {
	if (e.target.closest("[data-bios-tick], .bios-del, .bios-ask")) return;
	const b = e.target.closest("[data-bios]");
	if (!b) return;
	try {
		const f = await invoke("pick_bios", { key: b.dataset.bios });
		if (f) { state.games.bios[f.key] = f; popClose(); }
	} catch (err) {
		state.games.error = String(err);
	}
	render();
});

// ---- compressing, as Beehive's Compress page does it ----------------------

// Beehive's quality steps, smallest first: the slider's positions
// (compress.js's STEPS, word for word)
const QUALITY = [
	{ id: "smallest", name: "Smallest", desc: "About 20 MB per hour of music. Muffled; saves the most space." },
	{ id: "tiny", name: "Tiny", desc: "About 34 MB per hour. Fine on a handheld's speaker." },
	{ id: "small", name: "Small", desc: "About 41 MB per hour. A little clearer." },
	{ id: "handheld", name: "Handheld", desc: "About 55 MB per hour. Good on headphones. The default." },
	{ id: "balanced", name: "Balanced", desc: "About 80 MB per hour. Higher quality." },
	{ id: "high", name: "High", desc: "About 107 MB per hour. Close to the original." },
	{ id: "archival", name: "Lossless", desc: "300–380 MB per hour. Exactly the original. SNES MSU-1 games only; other games use High instead." },
];
const qualityName = (id) => (QUALITY.find((q) => q.id === id) || QUALITY[3]).name;
const MAKE_NAME = { same: "Original", hive: ".hive", chd: ".chd", zip: ".zip", unpack: "Unpacked" };

// What a game can be made into on its shelf (games.rs's makes_on)
function makesOf(x) {
	return (x.makes && x.makes[shelfOf(x)]) || [];
}
// A game that can be compressed: into a .hive or a .chd
function convertible(x) {
	return makesOf(x).some((m) => m === "hive" || m === "chd");
}
// What a game is made into: a .7z what its shelf needs; a disc its own
// choice, else the default if it can be that, else the one it can be; as it
// is when not compressing
function makeOf(x) {
	const m = makesOf(x), g = state.games;
	if (!m.length) return "same";
	if (!convertible(x)) return m[0];
	if (!g.compress) return m.includes("same") ? "same" : m.find((k) => k !== "same");
	const own = g.own[x.id] && g.own[x.id].make;
	if (own && m.includes(own)) return own;
	return m.includes(g.make) ? g.make : m.find((k) => k === "hive" || k === "chd");
}
// A game's quality: its own, else the slider's; Lossless is High for a
// game whose core has no FLAC
function presetOf(x) {
	const own = state.games.own[x.id] && state.games.own[x.id].preset;
	const p = own || state.games.preset;
	return p === "archival" && x.info && x.info.noFlac ? "high" : p;
}
// About how big a game is once made into `make`
function estimateOf(x, make, preset) {
	const i = measuredOf(x) || x.info || {};
	if (make === "hive") return (i.hive && i.hive[preset]) || x.bytes;
	if (make === "chd") return i.chd || x.bytes;
	if (make === "zip" || make === "unpack") return i.unpacked || x.bytes;
	return x.bytes;
}

// Each game measured on Compress (Beehive's measure_game): its sizes from
// samples of its own music and data, a second or so each, kept by its file
// for as long as the installer is open (a look again finds the same game)
const MEASURED = new Map();
const measureKey = (x) => x.path + "\n" + x.bytes;
function measuredOf(x) {
	return MEASURED.get(measureKey(x)) || null;
}
// The next game listed on Compress to become a .hive, not measured yet: one
// at a time, while the page is up
function measureNext() {
	const g = state.games;
	if (state.step !== "compress" || measureNext.busy || !g.scan) return;
	const x = (g.compressIds || []).map((id) => g.scan.games[id])
		.find((x) => x && makeOf(x) === "hive" && !MEASURED.has(measureKey(x)) && !measureNext.failed.has(measureKey(x)));
	if (!x) return;
	measureNext.busy = true;
	const scan = g.scan.id;
	invoke("measure_game", { scan, id: x.id })
		.then((info) => MEASURED.set(measureKey(x), info))
		// (one that can't be measured keeps its first estimate)
		.catch(() => measureNext.failed.add(measureKey(x)))
		.finally(() => { measureNext.busy = false; render(); measureNext(); });
}
measureNext.failed = new Set();

function renderCompress() {
	if (state.step !== "compress") return;
	const g = state.games;
	const list = picked().filter((x) => convertible(x.game));
	// The games listed here: every one selected that can be compressed, and
	// stays listed when deselected here (deselected: neither compressed nor
	// added), until the games are looked through again
	if (g.compressScan !== g.scan) { g.compressScan = g.scan; g.compressIds = []; }
	for (const x of list) if (!g.compressIds.includes(x.id)) g.compressIds.push(x.id);
	const rowsOf = g.compressIds.map((id) => g.scan.games[id]).filter((x) => x && convertible(x)).map((x) => {
		const make = makeOf(x), preset = presetOf(x);
		return { id: x.id, name: x.name, tag: x.tag, make, preset, bytes: estimateOf(x, make, preset), game: x };
	});
	$("compress-yes").checked = g.compress;
	$("compress-no").checked = !g.compress;
	$("compress-opts").hidden = !g.compress;
	// The Make switch matters only for games that can be either
	const either = list.filter((x) => makesOf(x.game).includes("hive") && makesOf(x.game).includes("chd")).length;
	$("make-card").hidden = either === 0;
	$("make-hive").checked = g.make !== "chd";
	$("make-chd").checked = g.make === "chd";
	$("make-count").textContent = "applies to " + either + " of " + gamesN(list.length);
	// The slider, only for games made into a .hive (a .chd keeps the music)
	const hives = list.filter((x) => x.make === "hive");
	$("quality-card").hidden = !hives.length;
	const i = Math.max(0, QUALITY.findIndex((q) => q.id === g.preset));
	$("quality").value = String(i);
	$("quality-name").textContent = QUALITY[i].name;
	const descs = $("quality-descs");
	if (!descs.children.length) for (const q of QUALITY) { const d = document.createElement("span"); d.className = "hint"; d.textContent = q.desc; descs.append(d); }
	[...descs.children].forEach((d, n) => d.classList.toggle("on", n === i));
	document.querySelectorAll(".quality-ticks i").forEach((t, n) => t.classList.toggle("on", n === i));
	$("quality-estimate").textContent = list.length ? gamesN(list.length) + " → about " + size(list.reduce((n, x) => n + x.bytes, 0)) : "";
	// Each game: its format and quality menus ("Default" follows the switch
	// and the slider), and its size made
	const box = $("compress-list");
	// (and its size, again once it's measured)
	const key = JSON.stringify(rowsOf.map((x) => [x.id, x.make, x.preset, g.own[x.id], x.bytes]));
	if (box.dataset.key !== key) {
		box.dataset.key = key;
		// A header over the columns, each game's row lined up under it
		const head = document.createElement("div");
		head.className = "sys game cmp-head";
		head.setAttribute("aria-hidden", "true");
		for (const t of ["", "Game", "Format", "Quality", "Now", "", "Compressed", ""]) {
			const c = document.createElement("span");
			c.textContent = t;
			head.append(c);
		}
		box.replaceChildren(head, ...rowsOf.map((x) => {
			const row = document.createElement("label");
			row.className = "sys game";
			row.dataset.row = x.id;
			row.style.setProperty("--sys", SYS_COLOR.get(x.tag) || "var(--text-dim)");
			const tick = document.createElement("input");
			tick.type = "checkbox";
			tick.dataset.add = x.id;
			tick.setAttribute("aria-label", "Add " + x.name);
			const name = document.createElement("span");
			name.className = "game-name";
			name.textContent = x.name;
			row.append(tick);
			const own = g.own[x.id] || {};
			const fmt = document.createElement("select");
			fmt.dataset.id = x.id;
			fmt.dataset.what = "make";
			fmt.setAttribute("aria-label", "What to make of " + x.name);
			// What it's made into, the page's choice until one is picked here
			fmt.append(...makesOf(x.game).map((k) => new Option(MAKE_NAME[k], k)));
			fmt.value = x.make;
			row.append(name, fmt);
			if (x.make === "hive") {
				const q = document.createElement("select");
				q.dataset.id = x.id;
				q.dataset.what = "preset";
				q.setAttribute("aria-label", "Quality for " + x.name);
				for (const st of QUALITY) {
					const o = new Option(st.name, st.id);
					if (st.id === "archival" && x.game.info.noFlac) { o.disabled = true; o.textContent = "Lossless (not for this system)"; }
					q.append(o);
				}
				q.value = x.preset;
				row.append(q);
			} else row.append(document.createElement("span"));
			// Its size now → about what it will be, and how much smaller (Beehive's
			// Now → Compressed); one left as it is, the same size, not compressed
			const cell = (cls, text) => {
				const c = document.createElement("span");
				c.className = "game-meta " + cls;
				c.textContent = text;
				return c;
			};
			const same = x.make === "same";
			const pct = Math.round((1 - x.bytes / x.game.bytes) * 100);
			row.append(cell("cmp-now", size(x.game.bytes)), cell("cmp-arrow", "→"),
				cell("cmp-after", same ? size(x.game.bytes) : "about " + size(x.bytes)),
				cell("cmp-pct" + (same || pct <= 0 ? " none" : ""), same ? "not compressed" : pct > 0 ? pct + "% smaller" : pct < 0 ? -pct + "% bigger" : "no smaller"));
			return row;
		}));
	}
	// As selected now: one deselected is greyed, its menus off
	for (const row of box.children) {
		if (!row.dataset.row) continue;
		const on = g.on.has(+row.dataset.row);
		row.querySelector("input[data-add]").checked = on;
		row.classList.toggle("off", !on);
		for (const s of row.querySelectorAll("select")) s.disabled = !on;
	}
	$("keep-no").checked = !g.keep;
	$("keep-yes").checked = g.keep;
	$("keep-pick").textContent = g.keepDir || "a folder";
	const zips = picked().filter((x) => x.make === "zip" || x.make === "unpack").length;
	$("compress-zip").hidden = !zips;
	$("compress-zip").textContent = zips ? gamesN(zips) + " in .7z files " + (zips === 1 ? "is" : "are") + " repacked as .zip, which ZyperOS opens." : "";
	measureNext();
}

for (const id of ["compress-yes", "compress-no"]) $(id).addEventListener("change", (e) => { state.games.compress = e.target.value === "yes"; render(); });
for (const id of ["make-hive", "make-chd"]) $(id).addEventListener("change", (e) => { state.games.make = e.target.value; render(); });
$("quality").addEventListener("input", (e) => { state.games.preset = QUALITY[+e.target.value].id; render(); });
$("compress-list").addEventListener("change", (e) => {
	const add = e.target.closest("input[data-add]");
	if (add) {
		if (add.checked) state.games.on.add(+add.dataset.add); else state.games.on.delete(+add.dataset.add);
		return render();
	}
	const sel = e.target.closest("select[data-id]");
	if (!sel) return;
	const own = state.games.own[sel.dataset.id] || (state.games.own[sel.dataset.id] = {});
	own[sel.dataset.what] = sel.value || null;
	render();
});
for (const id of ["keep-no", "keep-yes"]) $(id).addEventListener("change", (e) => { state.games.keep = e.target.value === "yes"; render(); });
$("keep-pick").addEventListener("click", async (e) => {
	e.preventDefault();
	try {
		const d = await invoke("pick_keep_folder");
		if (d) { state.games.keepDir = d; state.games.keep = true; }
	} catch (err) { state.games.error = String(err); }
	render();
});

// A new look through the folders picked, for this card: what was there is
// forgotten, and the games selected again as found (those the card has, and a
// different file of the same name, left deselected)
// The card's files read in the background for the card chosen, once (the
// looks and the BIOS panel wait for that read where they need it); a read
// that fails says nothing here: the look says why
function cardIndexFor(card) {
	const g = state.games, id = card ? card.id : null;
	if (g.indexFor === id) return;
	g.indexFor = id;
	g.cardChanged = false;
	if (id) invoke("index_card", { card: id }).catch(() => {});
}

async function scanGames() {
	const g = state.games;
	stale();
	g.foldersLeft = g.foldersAll = null;
	const card = gamesCard();
	g.error = null;
	if (!g.paths.length) {
		g.scan = null;
		g.on = new Set();
		g.sel = new Set();
		g.anchor = g.tickAnchor = null;
		g.refused = new Map();
		g.discsOpen = new Set();
		return render();
	}
	// The games found so far stay in the table while a folder added is
	// looked through (main.rs keeps each folder's look: only the new one is
	// read), selected as the player leaves them
	g.scanning = true;
	g.mediaLooking = false;
	g.mediaError = null;
	g.pace = null;
	g.progress = null;
	g.scanCard = card ? card.id : null;
	const asked = (scanGames.asked = (scanGames.asked || 0) + 1);
	render();
	// The games first, with no covers or videos: the table comes as soon as
	// they're read, and those are looked for after (scanMedia)
	try {
		const scan = await invoke("scan_games", { paths: g.paths, card: g.scanCard, media: NO_MEDIA });
		if (asked !== scanGames.asked) return;
		applyScan(scan);
	} catch (e) {
		if (asked !== scanGames.asked) return;
		g.error = String(e);
	}
	g.scanning = false;
	render();
	if (!g.error) scanMedia(asked);
}

const NO_MEDIA = { details: false, covers: false, videos: false };

// Covers, videos and game lists, looked for once the games are in the table:
// main.rs keeps each folder's games, so this reads only those. The player
// ticks games meanwhile; Next waits for it (nextBlock). Another look begun
// since (a folder added, a switch turned on) takes its place
async function scanMedia(asked) {
	const g = state.games, want = mediaLook();
	if (!g.scan || !(want.details || want.covers || want.videos)) return;
	const had = g.scan.looked || NO_MEDIA;
	if ((had.details || !want.details) && (had.covers || !want.covers) && (had.videos || !want.videos)) return;
	g.mediaLooking = true;
	g.pace = null;
	g.progress = null;
	render();
	try {
		const scan = await invoke("scan_games", { paths: g.paths, card: g.scanCard, media: want });
		if (asked !== scanGames.asked) return;
		// The same games, numbered the same: everything chosen stays as it
		// is. (Folders read again can number them otherwise: then as a new
		// look, selected by where each game is)
		const now = g.scan.games;
		if (scan.games.length === now.length && scan.games.every((x, i) => x.id === now[i].id && x.path === now[i].path)) g.scan = scan;
		else applyScan(scan);
	} catch (e) {
		if (asked !== scanGames.asked) return;
		g.mediaError = String(e);
	}
	g.mediaLooking = false;
	render();
}

// A look's games put in the table
function applyScan(scan) {
	const g = state.games;
	{
		// What was selected, by where each game is, as it is now (selected or
		// deselected while the new folder was read), kept for each game found
		// again; numbers can change, so the rest goes
		const before = g.scan ? new Map(g.scan.games.map((x) => [x.path, g.on.has(x.id)])) : new Map();
		const wasOpen = g.scan ? g.open : null;
		g.scan = scan;
		g.on = new Set();
		g.sel = new Set();
		g.anchor = g.tickAnchor = null;
		g.refused = new Map();
		g.discsOpen = new Set();
		// Selected as before for a game found before; a new one selected when the
		// card hasn't it (nor a different file of its name). A session
		// restored: selected as it was, by where each game is, its shelf and
		// its own choices too, but not one the card has now (sent before
		// the stop)
		const r = g.restore;
		if (r) {
			g.shelf = {};
			g.own = {};
			for (const x of scan.games) {
				if (r.shelf[x.path]) g.shelf[x.id] = r.shelf[x.path];
				if (r.own[x.path]) g.own[x.id] = r.own[x.path];
			}
		}
		for (const x of scan.games) {
			if (!x.tag && !(r && g.shelf[x.id])) continue;
			if (r && r.carry && r.ticked.has(x.path) && x.card === "same") { r.done = (r.done || 0) + 1; continue; }
			if (r ? r.ticked.has(x.path) : before.has(x.path) ? before.get(x.path) : x.card === "new") g.on.add(x.id);
		}
		if (r && r.carry && state.session.resume) state.session.resume.done = r.done || 0;
		g.restore = null;
		// Few systems' games: every group open; many: the player opens each.
		// Groups the player opened stay open
		g.open = new Set(scan.games.length <= 60 ? scan.games.map((x) => x.tag || "") : []);
		if (wasOpen) for (const t of wasOpen) g.open.add(t);
	}
}

// The folders picked are this run's only: a new run starts with none.
// (Those an older installer kept are forgotten.)
try { localStorage.removeItem("zyperos-installer.game-folders"); } catch (_) { /* none kept */ }

// Folders or files added to the ones picked, each once, and looked through
// again (what was selected stays selected)
function addGamePaths(paths) {
	const g = state.games;
	const fresh = paths.filter((p) => !g.paths.includes(p));
	if (!fresh.length) return;
	g.paths = g.paths.concat(fresh);
	scanGames();
}

// A folder taken away: its games go, with no new look, and every other
// game stays as it was selected
function removeGamePath(path) {
	const g = state.games;
	g.paths = g.paths.filter((p) => p !== path);
	if (!g.paths.length) return scanGames();
	for (const x of g.scan ? g.scan.games : []) {
		if (under(x.path, path) && !g.paths.some((p) => under(x.path, p))) { g.on.delete(x.id); g.sel.delete(x.id); }
	}
	render();
}

// ---- the games table -------------------------------------------------------

// What a game is, by its file: a HuCard or a CD on the TurboGrafx-16's
// shelf, a disc, a UMD, a Beehive pack, an archive, else a cartridge; with
// its extension
const DISC_FILES = ["cue", "chd", "iso", "ccd", "toc", "gdi", "cdi", "m3u", "pbp", "cso", "img", "mds", "mdf", "bin"];
// A disc game's medium, by its shelf: the media the systems' games came on
// (Dreamcast and NAOMI on GD-ROMs, PSP on UMDs, the rest on CDs)
const MEDIUM = { DC: "GD-ROM", NAOMI: "GD-ROM", PSP: "UMD" };
function typeOf(x) {
	const ext = (x.path.match(/\.([^./\\]+)$/) || ["", ""])[1].toLowerCase();
	let kind;
	if (ext === "hive") kind = "Beehive pack";
	else if (DISC_FILES.includes(ext) && (ext !== "bin" || (x.discs > 0 && x.files > 1))) kind = MEDIUM[x.tag] || "CD";
	else if (x.tag === "PCE" && (ext === "pce" || ext === "sgx")) kind = "HuCard";
	else if (ext === "zip" || ext === "7z") kind = "Archive";
	else kind = ["PICO8", "TIC80", "LOWRES", "J2ME", "OPENBOR"].includes(x.tag) ? "Cart" : "Cartridge";
	// An MSU game: its ROM with what goes with it, as the look grouped them
	const stem = x.path.split(/[\\/]/).pop().replace(/\.[^.]*$/, "");
	if (x.msu && x.msu.kind === "MSU-1")
		return { kind: "MSU-1 · " + plural(x.msu.tracks, "track", "tracks"), ext: ext ? "." + ext : "",
			title: "An MSU-1 game: " + stem + "." + ext + " with " + stem + ".msu and " + plural(x.msu.tracks, ".pcm track", ".pcm tracks") + ", " + size(x.bytes) + " in all" };
	if (x.msu && x.msu.kind === "MSU-MD")
		return { kind: "MSU-MD · with CD", ext: ext ? "." + ext : "",
			title: "An MSU-MD game: " + stem + "." + ext + " with its disc" + (x.msu.disc ? ", " + x.msu.disc : "") + ", " + size(x.bytes) + " in all" };
	// A Famicom Disk System game, a .fds or a zip with one in it, as the
	// look said by the BIOS it needs: "FDS" (the full name doesn't fit)
	if (x.tag === "NES" && x.needs && x.needs.NES === "NES-fds")
		return { kind: "FDS", ext: ext ? "." + ext : "",
			title: "A Famicom Disk System game" + (ext === "fds" ? "" : " in a ." + ext) + ": it needs the Disk System BIOS (disksys.rom)" };
	return { kind: x.discs > 1 ? kind + " · " + x.discs + " discs" : kind, ext: ext ? "." + ext : "" };
}

// What compressing makes of it: what it is made into, at its quality (its
// own, else the Compress page's switch and slider, Handheld at first), as
// the space bar and the Compress page count it; its size then and the share
// saved ({make, bytes, saves, pct}). Null when it isn't compressed
function savingOf(x) {
	if (!convertible(x)) return null;
	const make = makeOf(x);
	if (make !== "hive" && make !== "chd") return null;
	const preset = presetOf(x);
	const bytes = estimateOf(x, make, preset);
	const saves = Math.max(0, x.bytes - bytes);
	return { make, preset, bytes, saves, pct: x.bytes ? Math.round(saves / x.bytes * 100) : 0 };
}

const SYS_ORDER = new Map(SYSTEMS.map((s, i) => [s.tag, i]));
const SYS_COLOR = new Map(SYSTEMS.map((s) => [s.tag, s.color]));
const CARD_ORDER = { new: 0, different: 1, same: 2 };

// The same game twice: one name on one shelf (a .cue and a .chd of it, or
// the same file in two folders), by id: how many there are
function duplicates() {
	const g = state.games;
	if (duplicates.of === g.scan) return duplicates.map;
	const count = new Map();
	for (const x of addable()) count.set(x.tag + "\n" + x.name.toLowerCase(), (count.get(x.tag + "\n" + x.name.toLowerCase()) || 0) + 1);
	const map = new Map();
	for (const x of addable()) {
		const n = count.get(x.tag + "\n" + x.name.toLowerCase());
		if (n > 1) map.set(x.id, n);
	}
	duplicates.of = g.scan;
	duplicates.map = map;
	return map;
}

// The games shown: those that can be added, found by the search, and not
// those on the card already when they are hidden
function shownGames() {
	const g = state.games;
	const q = g.search.trim().toLowerCase();
	return addable().filter((x) => (!q || x.name.toLowerCase().includes(q)) && !(g.hideThere && x.card === "same"));
}

const ART_ORDER = { missing: 0, none: 0, download: 1, replace: 1, got: 2, regot: 2, has: 3 };
function compareBy(key) {
	const name = (a, b) => a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
	switch (key) {
	case "system": return (a, b) => (SYS_ORDER.get(a.tag) ?? 999) - (SYS_ORDER.get(b.tag) ?? 999) || name(a, b);
	case "type": return (a, b) => typeOf(a).kind.localeCompare(typeOf(b).kind) || typeOf(a).ext.localeCompare(typeOf(b).ext) || name(a, b);
	case "size": return (a, b) => a.bytes - b.bytes || name(a, b);
	case "made": return (a, b) => ((savingOf(a) || { bytes: a.bytes }).bytes - (savingOf(b) || { bytes: b.bytes }).bytes) || name(a, b);
	case "card": return (a, b) => CARD_ORDER[a.card] - CARD_ORDER[b.card] || name(a, b);
	case "art": return (a, b) => ART_ORDER[artState(a, false)] - ART_ORDER[artState(b, false)] || name(a, b);
	case "video": return (a, b) => !!(a.media && a.media.videos) - !!(b.media && b.media.videos) || name(a, b);
	default: return name;
	}
}

// A list's order: in its systems, in their order, and inside each by the
// heading chosen (`by`, of compareBy or cardCompare), either way; System
// itself, or none, by name
function inSystems(list, compare, sort) {
	const by = sort.key === "system" ? "name" : sort.key, dir = sort.key === "system" ? 1 : sort.dir;
	const inner = compare(by);
	return list.sort((a, b) => (SYS_ORDER.get(a.tag) ?? 999) - (SYS_ORDER.get(b.tag) ?? 999) || dir * inner(a, b));
}
// The headings' state: the one the games are sorted by inside their systems
// (Name for System), and what a click on one does
function sortHeads(heads, attr, sort) {
	const key = sort.key === "system" ? "name" : sort.key;
	for (const b of heads) {
		const k = b.dataset[attr], on = k === key;
		if (!b.dataset.tip && !b.title) b.title = k === "system" ? "Systems in their order, the games in each by name."
			: "Sort the games in each system by " + b.textContent.toLowerCase() + ". Click again to reverse.";
		b.setAttribute("aria-sort", on ? (sort.dir > 0 ? "ascending" : "descending") : "none");
		b.classList.toggle("on", on);
	}
}
function sortClick(sort, key, firstDown) {
	const was = sort.key === "system" ? "name" : sort.key;
	if (key === "system") { sort.key = "name"; sort.dir = 1; }
	else if (was === key) sort.dir = -sort.dir;
	else { sort.key = key; sort.dir = firstDown.includes(key) ? -1 : 1; }
	render();
}

// The rows in the order shown: in systems, a group closed showing only its
// heading (all open while searching)
function tableOrder() {
	const g = state.games;
	const list = inSystems(shownGames(), compareBy, g.sort);
	const rows = [], games = [];
	let tag = null;
	for (const x of list) {
		if (x.tag !== tag) {
			tag = x.tag;
			rows.push({ group: tag, list: list.filter((y) => y.tag === tag) });
		}
		if (g.open.has(tag) || g.search.trim()) { rows.push({ game: x }); games.push(x); }
	}
	return { rows, games };
}

function cell(cls, text) {
	const c = document.createElement("span");
	c.className = cls;
	if (text != null) c.textContent = text;
	return c;
}

// The System column's chip: a short name where the shelf's doesn't fit it,
// and the add-on an MSU or CD game is for; the game stays on its shelf, as
// the chip's hover says
const SYS_SHORT = { SMS: "SMS", GW: "G&W", PCE: "TG-16", GBC: "GBC", GBA: "GBA", NGP: "NGP", NGPC: "NGPC", WS: "WS", WSC: "WSC", PKMINI: "PokéMini" };
const extOf = (x) => (x.path.match(/\.([^./\\]+)$/) || ["", ""])[1].toLowerCase();
function sysLabel(tag, x) {
	const ext = x ? extOf(x) : "";
	if (x && tag === "SFC" && (ext === "hive" || (x.msu && x.msu.kind === "MSU-1"))) return "MSU-1";
	if (x && tag === "MD" && (ext === "hive" || (x.msu && x.msu.kind === "MSU-MD"))) return "MSU-MD";
	if (x && tag === "PCE" && ["cue", "ccd", "chd", "toc", "m3u", "iso", "hive"].includes(ext)) return "TG-16 CD";
	return SYS_SHORT[tag] || SHELF_NAME[tag] || tag;
}

function systemChip(tag, x) {
	const label = sysLabel(tag, x);
	const c = cell("gt-sys", label);
	c.style.setProperty("--sys", SYS_COLOR.get(tag) || "var(--text-dim)");
	if (label !== SHELF_NAME[tag]) c.title = "On the " + SHELF_NAME[tag] + " shelf.";
	return c;
}

// The Type column's icon, by what the game came on: a disc, a cartridge, a
// floppy for computer games, an arcade cabinet for arcade boards, a Game &
// Watch's screen, a phone for J2ME
const ICON_SVG = {
	disc: '<circle cx="8" cy="8" r="6.5" fill="none" stroke="currentColor" stroke-width="1.4"/><circle cx="8" cy="8" r="1.8" fill="none" stroke="currentColor" stroke-width="1.4"/>',
	cart: '<path d="M2.5 1H11.3L13.5 3.2V15H2.5Z" fill="none" stroke="currentColor" stroke-width="1.2" stroke-linejoin="miter"/><path d="M4 3.6H11.5" stroke="currentColor" stroke-width=".9"/><rect x="4.2" y="5.3" width="7.6" height="6.2" fill="currentColor" opacity=".6"/><path d="M7 12.8H9L8 13.9Z" fill="currentColor"/>',
	floppy: '<path d="M2.2 2.2H12.4L13.8 3.6V13.8H2.2Z" fill="none" stroke="currentColor" stroke-width="1.2" stroke-linejoin="miter"/><rect x="5" y="2.2" width="5.6" height="3.6" fill="currentColor" opacity=".6"/><rect x="4.2" y="8.4" width="7.6" height="5.4" fill="none" stroke="currentColor" stroke-width=".9"/>',
	arcade: '<path d="M4 1.4H12V7L13 9.2V14.6H3V9.2L4 7Z" fill="none" stroke="currentColor" stroke-width="1.2" stroke-linejoin="miter"/><path d="M4 3.4H12M3 9.2H13" stroke="currentColor" stroke-width=".9"/><rect x="5.3" y="4.5" width="5.4" height="3.4" fill="currentColor" opacity=".6"/><path d="M6 10.2V11.6M9.2 11.2H10.8" stroke="currentColor" stroke-width="1.1" stroke-linecap="round"/>',
	lcd: '<rect x="1.6" y="3.6" width="12.8" height="8.8" rx=".6" fill="none" stroke="currentColor" stroke-width="1.2"/><rect x="5" y="5.4" width="6" height="5.2" fill="currentColor" opacity=".6"/><path d="M2.8 8H4.2M3.5 7.3V8.7" stroke="currentColor" stroke-width=".9"/><circle cx="12.6" cy="8" r=".8" fill="currentColor"/>',
	phone: '<rect x="4.4" y="1.4" width="7.2" height="13.2" rx=".8" fill="none" stroke="currentColor" stroke-width="1.2"/><rect x="5.8" y="3" width="4.4" height="4" fill="currentColor" opacity=".6"/><path d="M6.2 9H7M9 9H9.8M6.2 10.8H7M9 10.8H9.8M6.2 12.6H7M9 12.6H9.8" stroke="currentColor" stroke-width=".9"/>',
};
const COMPUTER_SHELVES = new Set(["MSX2", "DOOM", "SCUMMVM", "OPENBOR", "PRT"]);
const ARCADE_SHELVES = new Set(["ARCADE", "MAME", "NAOMI", "AW", "NEOGEO"]);
const DISC_SHELVES = new Set(["SEGACD", "3DO", "SATURN", "PS1", "NEOCD", "DC", "PSP"]);
function iconOf(x) {
	const ext = extOf(x);
	if (COMPUTER_SHELVES.has(x.tag) || ext === "fds" || (x.needs && x.needs.NES === "NES-fds")) return "floppy";
	if (ARCADE_SHELVES.has(x.tag)) return "arcade";
	if (x.tag === "GW") return "lcd";
	if (x.tag === "J2ME") return "phone";
	if (DISC_SHELVES.has(x.tag) || x.msu || ext === "hive" || (x.tag === "PCE" && ["cue", "ccd", "chd", "toc", "m3u", "iso"].includes(ext))) return "disc";
	return "cart";
}
function typeIcon(x) {
	const i = document.createElementNS("http://www.w3.org/2000/svg", "svg");
	i.setAttribute("viewBox", "0 0 16 16");
	i.setAttribute("aria-hidden", "true");
	i.innerHTML = ICON_SVG[iconOf(x)];
	const c = cell("gt-ico");
	c.append(i);
	return c;
}

// A game's box art or video as a mark: ✓ has one, • missing; no video is
// "—", as videos come only from the games' own game lists
function artMark(kind, bytes) {
	const c = cell("art " + (bytes ? "has" : kind === "video" ? "none" : "missing"), bytes ? "✓" : kind === "video" ? "—" : "•");
	c.title = bytes ? (kind === "video" ? "Has a video, " : "Has box art, ") + size(bytes) + "." : kind === "video" ? "No video." : "No box art.";
	return c;
}

function gameRow(x, dups) {
	const g = state.games;
	const r = document.createElement("div");
	r.className = "gt-row gt-game";
	r.dataset.id = x.id;
	r.style.setProperty("--sys", SYS_COLOR.get(x.tag) || "transparent");
	r.setAttribute("role", "row");
	const tick = document.createElement("label");
	tick.className = "gt-tick";
	const box = document.createElement("input");
	box.type = "checkbox";
	box.dataset.tick = x.id;
	box.setAttribute("aria-label", "Add " + x.name);
	tick.append(box);
	const name = cell("gt-name");
	if (x.disc_names && x.disc_names.length) {
		const open = document.createElement("button");
		open.type = "button";
		open.className = "gt-discs" + (g.discsOpen.has(x.id) ? " open" : "");
		open.dataset.discs = x.id;
		open.setAttribute("aria-label", (g.discsOpen.has(x.id) ? "Hide" : "Show") + " the discs of " + x.name);
		open.textContent = "›";
		name.append(open);
	}
	name.append(cell("gt-title", x.name));
	if (dups.has(x.id)) {
		const d = cell("gt-dup", "Duplicate?");
		d.title = dups.get(x.id) + " games named " + x.name + " for " + SHELF_NAME[x.tag] + " were found: select only the one you want.";
		name.append(d);
	}
	name.append(infoButton(x));
	name.title = x.path + (x.why ? "\nFound " + x.why : "");
	const t = typeOf(x);
	const type = cell("gt-type");
	type.append(typeIcon(x), cell("gt-ext", t.ext));
	type.title = t.title || t.kind;
	const s = savingOf(x);
	// compressed: about how big, and the share it saves
	const made = cell("gt-made gt-num");
	if (s) {
		made.append(cell("gt-madesize", size(s.bytes)), cell("gt-pct", "· " + s.pct + "%"));
		made.title = "As a ." + s.make + (s.make === "hive" ? " at " + qualityName(s.preset) + " audio quality" : "")
			+ ": about " + size(s.bytes) + ", " + size(s.saves) + " less than " + size(x.bytes) + ". An estimate from how much music and data it has.";
	} else {
		made.textContent = "—";
	}
	const card = cell("gt-card", x.card === "same" ? "Same" : x.card === "different" ? "Different" : "Not yet");
	card.title = x.card === "same" ? (x.card_as ? "On the card as ." + x.card_as : "On the card") : x.card === "different" ? "A different file of this name is on the card" : "Not on the card";
	const m = x.media || {};
	r.append(tick, name, systemChip(x.tag, x), type, cell("gt-size gt-num", size(x.bytes)), made, card, artCell(x, false), artMark("video", m.videos));
	return r;
}

function discRows(x) {
	return x.disc_names.map((n) => {
		const r = document.createElement("div");
		r.className = "gt-row gt-disc";
		r.append(cell("gt-tick"), cell("gt-name", n));
		return r;
	});
}

function groupRow(tag, list) {
	const g = state.games;
	const r = document.createElement("div");
	r.className = "gt-row gt-group" + (g.open.has(tag) || g.search.trim() ? " open" : "");
	r.dataset.group = tag;
	r.style.setProperty("--sys", SYS_COLOR.get(tag) || "var(--text-dim)");
	const tick = document.createElement("label");
	tick.className = "gt-tick";
	const box = document.createElement("input");
	box.type = "checkbox";
	box.dataset.groupTick = tag;
	box.setAttribute("aria-label", "Add every " + SHELF_NAME[tag] + " game shown");
	tick.append(box);
	const head = cell("gt-name");
	head.append(cell("gt-chev", "›"), cell("gt-title", SHELF_NAME[tag]), cell("gt-count"));
	r.append(tick, head);
	return r;
}

function renderTable() {
	const g = state.games;
	const scan = g.scan;
	const table = $("games-table");
	const onCard = !!gamesCard();
	if (!onCard) g.view = "add";
	const has = !!(scan && addable().length);
	table.hidden = g.view !== "add" || !has;
	$("gt-tools").hidden = !has && !onCard;
	renderCardTable();
	if (table.hidden) return renderSpace();
	const body = $("gt-body");
	const dups = duplicates();
	const order = tableOrder();
	// (and what compressing makes of each, for its Compressed)
	const key = JSON.stringify([g.sort, g.search, g.hideThere, [...g.open], [...g.discsOpen], g.paths, scan.id, [...g.refused.keys()],
		g.compress, g.make, g.preset, g.own, scan.looked]);
	if (body.dataset.key !== key) {
		const kids = [];
		for (const row of order.rows) {
			if (row.group) kids.push(groupRow(row.group, row.list));
			else {
				kids.push(gameRow(row.game, dups));
				if (g.discsOpen.has(row.game.id)) kids.push(...discRows(row.game));
			}
		}
		body.replaceChildren(...(kids.length || !g.search.trim() ? kids : [cell("gt-empty", "No game matches.")]));
		body.dataset.key = key;
		renderTable.games = order.games;
	}
	// Ticks, choices and counts, as they stand
	const byId = new Map(order.games.map((x) => [x.id, x]));
	for (const r of body.children) {
		if (r.dataset.id != null) {
			const id = +r.dataset.id;
			r.querySelector("input").checked = g.on.has(id);
			r.classList.toggle("on", g.sel.has(id));
			r.classList.toggle("there", byId.get(id)?.card === "same");
			const x = byId.get(id), old = r.querySelector(".art");
			if (x && old) old.replaceWith(artCell(x, false));
		} else if (r.dataset.group != null) {
			const list = order.rows.find((x) => x.group === r.dataset.group).list;
			const on = list.filter((x) => g.on.has(x.id)).length;
			const box = r.querySelector("input");
			box.checked = on > 0 && on === list.length;
			box.indeterminate = on > 0 && on < list.length;
			r.querySelector(".gt-count").textContent = on + " of " + list.length + " · " + size(list.reduce((n, x) => n + x.bytes, 0));
		}
	}
	const shown = shownGames();
	const onShown = shown.filter((x) => g.on.has(x.id)).length;
	$("gt-all").checked = onShown > 0 && onShown === shown.length;
	$("gt-all").indeterminate = onShown > 0 && onShown < shown.length;
	sortHeads(document.querySelectorAll(".gt-sort[data-sort]"), "sort", g.sort);
	$("gt-hide-there").checked = g.hideThere;
	if ($("gt-search").value !== g.search) $("gt-search").value = g.search;
	renderSpace();
}

// ---- the card's games (Computer | Card) ---------------------------------

// The card's games read for `card` (card_games): once for each card, and
// again after a write or Check it again (cardAsk). None for a card about to
// be erased
function cardGamesFor(card) {
	const g = state.games, want = card ? card.id + "\n" + g.cardAsk : null;
	if (g.cardFor === want) return;
	g.cardFor = want;
	g.cardGames = null;
	g.cardError = null;
	if (!want) return;
	invoke("card_games", { card: card.id }).then((list) => {
		if (g.cardFor !== want) return;
		g.cardGames = list.map((x, i) => ({ ...x, id: i }));
		// its systems open, as the Computer list's, when there are few games
		// (on each read, as the Computer list on each look: the ones opened stay)
		const was = g.cardOpenFor === card.id && g.cardOpen ? g.cardOpen : null;
		g.cardOpen = new Set(list.length <= 60 ? list.map((x) => x.tag) : []);
		if (was) for (const t of was) g.cardOpen.add(t);
		g.cardOpenFor = card.id;
		render();
	}, (e) => {
		if (g.cardFor !== want) return;
		g.cardError = sentence(String(e));
		render();
	});
}

// The date a game came onto the card: "Dec 16", with the year when it isn't this one
function addedText(secs) {
	if (secs == null) return "—";
	const d = new Date(secs * 1000);
	const opts = d.getFullYear() === new Date().getFullYear() ? { month: "short", day: "numeric" } : { month: "short", day: "numeric", year: "numeric" };
	return d.toLocaleDateString("en-US", opts);
}

function cardCompare(key) {
	const name = (a, b) => a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
	switch (key) {
	case "system": return (a, b) => (SYS_ORDER.get(a.tag) ?? 999) - (SYS_ORDER.get(b.tag) ?? 999) || name(a, b);
	case "type": return (a, b) => typeOf(a).kind.localeCompare(typeOf(b).kind) || typeOf(a).ext.localeCompare(typeOf(b).ext) || name(a, b);
	case "size": return (a, b) => a.bytes - b.bytes || name(a, b);
	case "added": return (a, b) => (a.added ?? 0) - (b.added ?? 0) || name(a, b);
	case "media": return (a, b) => ((a.art || 0) + (a.video || 0)) - ((b.art || 0) + (b.video || 0)) || name(a, b);
	case "saves": return (a, b) => a.saves - b.saves || name(a, b);
	case "art": return (a, b) => ART_ORDER[artState(a, true)] - ART_ORDER[artState(b, true)] || name(a, b);
	case "video": return (a, b) => !!a.video - !!b.video || name(a, b);
	default: return name;
	}
}

// A row's ⓘ: the game's info sheet (also a double-click, or Return)
function infoButton(x) {
	const b = document.createElement("button");
	b.type = "button";
	b.className = "row-i";
	b.dataset.info = x.id;
	b.title = "Info: its details, box art, video, files and saves. Also double-click, or Return.";
	b.setAttribute("aria-label", "Info about " + x.name);
	b.textContent = "ⓘ";
	return b;
}
// The rows' games in their order, and the one at `id`
// The rows drawn (a folded system's games aren't), and every game the
// search and Problems let through, folded or not: what counts, Select all
// and Delete go by
function cardShown() { return renderCardTable.list || []; }
function cardMatching() { return renderCardTable.all || []; }
function openSheetFor(card, id) {
	const list = card ? cardShown() : renderTable.games || [];
	const at = list.findIndex((x) => x.id === id);
	if (at >= 0) sheetOpen(list, at, card);
}

// A card game's key: its shelf's folder and launch path, kept across reads
const ckey = (x) => x.folder + "\n" + x.file;
function cardRow(x) {
	const r = document.createElement("div");
	r.className = "gt-row gt-game";
	r.style.setProperty("--sys", SYS_COLOR.get(x.tag) || "transparent");
	r.setAttribute("role", "row");
	const tick = h("label", { class: "gt-tick" }, h("input", { type: "checkbox", "data-ctick": x.id, "aria-label": "Select " + x.name }));
	const name = cell("gt-name");
	if (x.missing && x.missing.length) name.append(h("button", { type: "button", class: "gt-prob", "data-prob": x.id, title: "A problem. Click to see it and fix it.", "aria-label": "A problem", text: "⚠" }));
	if (x.favorite) name.append(h("span", { class: "gt-fav", title: "A favorite on the handheld.", text: "★" }));
	name.append(cell("gt-title", x.name), infoButton(x));
	name.title = x.folder + "/" + x.file;
	r.dataset.cid = x.id;
	r.dataset.key = ckey(x);
	const t = typeOf(x);
	const type = cell("gt-type");
	type.append(typeIcon(x), cell("gt-ext", t.ext));
	type.title = t.title || t.kind;
	const sz = cell("gt-size gt-num", size(x.bytes));
	sz.title = plural(x.files, "file", "files");
	const media = (x.art || 0) + (x.video || 0);
	const mc = cell("gt-num gt-media", media ? size(media) : "—");
	const sv = cell("gt-num gt-saves", x.saves ? String(x.saves) : "—");
	sv.title = x.saves ? plural(x.saves, "save or state", "saves and states") + " on the card." : "No saves.";
	r.append(tick, name, systemChip(x.tag, x), type, sz, cell("gt-added", addedText(x.added)), mc, sv, artCell(x, true), artMark("video", x.video));
	return r;
}

// The Card view: the card's games, found and sorted as the Computer list's
function renderCardTable() {
	const g = state.games, card = gamesCard();
	const table = $("card-table");
	for (const b of document.querySelectorAll(".gt-view [data-view]")) b.setAttribute("aria-pressed", String(b.dataset.view === g.view));
	$("gt-vn-add").textContent = g.scan ? addable().length : "";
	$("gt-vn-card").textContent = g.cardGames ? g.cardGames.length : "";
	$("gt-hide-there").closest("label").hidden = g.view !== "add" || gamesFirst();
	document.querySelector(".gt-view").hidden = !card;
	$("gt-add-empty").hidden = g.view !== "add" || !card || !!(g.scan && addable().length) || g.scanning;
	table.hidden = g.view !== "card" || !card;
	if (table.hidden) return;
	const body = $("ct-body");
	const q = g.search.trim().toLowerCase();
	if (g.probs && !(g.cardGames || []).some(hasProb)) g.probs = false;
	const all = inSystems((g.cardGames || []).filter((x) => (!q || x.name.toLowerCase().includes(q)) && (!g.probs || hasProb(x))), cardCompare, g.cardSort);
	const open = g.cardOpen || new Set(), every = !!q || !!g.probs;
	const list = every ? all : all.filter((x) => open.has(x.tag));
	renderCardTable.all = all;
	renderCardTable.list = list;
	const key = JSON.stringify([g.cardFor, g.cardError, !!g.cardGames, q, g.cardSort, !!g.probs, [...open], g.cardGames && g.cardGames.filter(hasProb).map((x) => x.missing.length)]);
	if (body.dataset.key !== key) {
		body.dataset.key = key;
		const empty = (text) => { const e = cell("gt-empty", text); return [e]; };
		// by system: each system's heading, with how many
		const rows = [];
		let tag = null;
		for (const x of all) {
			if (x.tag !== tag) {
				tag = x.tag;
				const n = all.filter((y) => y.tag === tag).length;
				const name = SHELF_NAME[tag] || tag;
				const gr = h("div", { class: "gt-row gt-group" + (every || open.has(tag) ? " open" : ""), "data-cgroup": tag },
					h("label", { class: "gt-tick" }, h("input", { type: "checkbox", "data-cgroup-tick": tag, "aria-label": "Select every " + name + " game shown" })),
					h("span", { class: "gt-name" }, cell("gt-chev", "›"), cell("gt-title", name), cell("gt-count")));
				gr.style.setProperty("--sys", SYS_COLOR.get(tag) || "var(--text-dim)");
				rows.push(gr);
			}
			if (every || open.has(x.tag)) rows.push(cardRow(x));
		}
		body.replaceChildren(...(g.cardError ? empty(g.cardError) : !g.cardGames ? empty("Reading the card…")
			: !g.cardGames.length ? empty("No games on the card yet.") : !all.length ? empty("No game on the card matches.") : rows));
	}
	// Selected and highlighted, as they stand
	for (const r of body.querySelectorAll("[data-cid]")) {
		const k = r.dataset.key;
		r.querySelector("input").checked = g.cardOn.has(k);
		r.classList.toggle("on", g.cardSel.has(k));
		const x = cardShown().find((y) => ckey(y) === k);
		const old = r.querySelector(".art");
		if (x && old) old.replaceWith(artCell(x, true));
		// once, from when the row was first drawn: drawn again (a sort, a
		// search), it carries on from there and doesn't play again
		const jk = x && x.tag + "\n" + x.name, first = x && g.justCard === card.id && g.just.has(jk) ? (g.justFirst.get(jk) ?? g.justFirst.set(jk, Date.now()).get(jk)) : null;
		const just = first != null && Date.now() - first < 4000;
		r.classList.toggle("just", just);
		r.style.animationDelay = just ? -(Date.now() - first) + "ms" : "";
	}
	const onShown = all.filter((x) => g.cardOn.has(ckey(x))).length;
	$("ct-all").checked = onShown > 0 && onShown === all.length;
	$("ct-all").indeterminate = onShown > 0 && onShown < all.length;
	// each system's box: every game of it shown selected, some, or none
	for (const b of body.querySelectorAll("[data-cgroup-tick]")) {
		const of = all.filter((x) => x.tag === b.dataset.cgroupTick), on = of.filter((x) => g.cardOn.has(ckey(x))).length;
		b.checked = on > 0 && on === of.length;
		b.indeterminate = on > 0 && on < of.length;
		b.closest("[data-cgroup]").querySelector(".gt-count").textContent = on + " of " + of.length + " · " + size(of.reduce((n, x) => n + x.bytes, 0));
	}
	sortHeads(table.querySelectorAll(".gt-sort[data-csort]"), "csort", g.cardSort);
}


// ---- the Card table: selecting and highlighting, as the Computer one ------

function cardKeys() { return cardShown().map(ckey); }
// The games of the last copy to this card that are on it
function justN() {
	const g = state.games, card = gamesCard();
	if (!card || g.justCard !== card.id || !g.cardGames) return 0;
	return g.cardGames.filter((x) => g.just.has(x.tag + "\n" + x.name)).length;
}
function cardTick(keys, on) {
	const g = state.games;
	if (on === undefined) on = keys.some((k) => !g.cardOn.has(k));
	for (const k of keys) if (on) g.cardOn.add(k); else g.cardOn.delete(k);
}
function chooseCardRow(k, e) {
	const g = state.games, keys = cardKeys();
	if (e.shiftKey && g.cardAnchor != null && keys.includes(g.cardAnchor)) {
		const a = keys.indexOf(g.cardAnchor), b = keys.indexOf(k);
		if (!(e.metaKey || e.ctrlKey)) g.cardSel.clear();
		for (const x of keys.slice(Math.min(a, b), Math.max(a, b) + 1)) g.cardSel.add(x);
	} else if (e.metaKey || e.ctrlKey) {
		if (g.cardSel.has(k)) g.cardSel.delete(k); else g.cardSel.add(k);
		g.cardAnchor = k;
	} else {
		g.cardSel = new Set([k]);
		g.cardAnchor = k;
	}
}
$("ct-body").addEventListener("click", (e) => {
	const g = state.games;
	// a system's box selects every game of it shown; its row folds it
	const gt = e.target.closest("[data-cgroup-tick]");
	if (gt) {
		cardTick(cardMatching().filter((x) => x.tag === gt.dataset.cgroupTick).map(ckey), gt.checked);
		return render();
	}
	const grp = e.target.closest("[data-cgroup]");
	if (grp) {
		if (e.target.closest(".gt-tick")) return;
		const open = g.cardOpen || (g.cardOpen = new Set()), tag = grp.dataset.cgroup;
		if (open.has(tag)) open.delete(tag); else open.add(tag);
		return render();
	}
	const row = e.target.closest("[data-cid]");
	if (!row) return;
	const k = row.dataset.key;
	const tick = e.target.closest("[data-ctick]");
	if (tick) {
		// a box of a game among several highlighted selects them all;
		// shift-click every game from the last box clicked
		const keys = cardKeys();
		if (g.cardSel.has(k) && g.cardSel.size > 1) cardTick([...g.cardSel], tick.checked);
		else if (e.shiftKey && g.cardTickAnchor != null && keys.includes(g.cardTickAnchor)) {
			const a = keys.indexOf(g.cardTickAnchor), b = keys.indexOf(k);
			cardTick(keys.slice(Math.min(a, b), Math.max(a, b) + 1), tick.checked);
		} else cardTick([k], tick.checked);
		g.cardTickAnchor = k;
		return render();
	}
	if (e.target.closest(".gt-tick")) return;
	chooseCardRow(k, e);
	$("ct-body").focus({ preventScroll: true });
	render();
});
$("ct-body").addEventListener("keydown", (e) => {
	const g = state.games, keys = cardKeys();
	if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === "a") {
		e.preventDefault();
		g.cardSel = new Set(keys);
		return render();
	}
	if (e.key === " " && g.cardSel.size) {
		e.preventDefault();
		cardTick([...g.cardSel]);
		return render();
	}
	if ((e.key === "ArrowDown" || e.key === "ArrowUp") && keys.length) {
		e.preventDefault();
		const at = keys.indexOf(g.cardAnchor);
		const next = keys[Math.max(0, Math.min(keys.length - 1, at < 0 ? 0 : at + (e.key === "ArrowDown" ? 1 : -1)))];
		if (e.shiftKey) g.cardSel.add(next); else g.cardSel = new Set([next]);
		g.cardAnchor = next;
		render();
		const el = [...$("ct-body").querySelectorAll("[data-key]")].find((r) => r.dataset.key === next);
		if (el) el.scrollIntoView({ block: "nearest" });
	}
});
$("ct-all").addEventListener("change", (e) => {
	cardTick(cardMatching().map(ckey), e.target.checked);
	render();
});

// The highlighted games (two or more): selected or deselected at once
function hlKeys() {
	const g = state.games;
	return g.view === "card" ? [...g.cardSel] : [...g.sel];
}
function renderHl() {
	const n = hlKeys().length;
	$("hl-bar").hidden = n < 2 || $("gt-tools").hidden;
	$("hl-n").textContent = n + " highlighted";
}
for (const [id, on] of [["hl-sel", true], ["hl-desel", false]]) $(id).addEventListener("click", () => {
	if (state.games.view === "card") cardTick(hlKeys(), on); else tickAll(hlKeys(), on);
	render();
});
// Esc, with nothing over the page: the highlights cleared
document.addEventListener("keydown", (e) => {
	if (e.key !== "Escape" || state.step !== "games" || !$("sheet-veil").hidden || document.querySelector(".src-pop:not([hidden])")) return;
	const g = state.games;
	if (!g.sel.size && !g.cardSel.size) return;
	g.sel.clear();
	g.cardSel.clear();
	render();
});

// A row's right-click menu: select it (or the highlighted ones), select its
// system's, its info, Show in Finder, and on Card Rename
function rowMenu(e, items) {
	e.preventDefault();
	const m = $("row-menu");
	popClose();
	delete m.dataset.legend;
	m.replaceChildren(...items.map((it) => it instanceof Node ? it : it === "-" ? h("div", { class: "sep" })
		: h("button", { type: "button", role: "menuitem", onclick: () => { popClose(); it[1](); } }, it[0], it[2] ? h("small", { text: it[2] }) : null)));
	m.hidden = false;
	const host = m.offsetParent || document.body, hr = host.getBoundingClientRect();
	const left = Math.max(8, Math.min(e.clientX, document.documentElement.clientWidth - m.offsetWidth - 8));
	const top = Math.min(e.clientY, document.documentElement.clientHeight - m.offsetHeight - 8);
	m.style.left = (left - hr.left + host.scrollLeft) + "px";
	m.style.top = (top - hr.top + host.scrollTop) + "px";
	m.querySelector("button")?.focus({ preventScroll: true });
}
for (const card of [false, true]) {
	$(card ? "ct-body" : "gt-body").addEventListener("contextmenu", (e) => {
		const g = state.games;
		const grp = e.target.closest(card ? "[data-cgroup]" : "[data-group]");
		const list = card ? cardShown() : renderTable.games || [];
		const of = (tag) => (card ? cardMatching() : shownGames()).filter((x) => x.tag === tag);
		const selAll = (tag) => () => { if (card) cardTick(of(tag).map(ckey), true); else tickAll(shownGames().filter((x) => x.tag === tag).map((x) => x.id), true); render(); };
		if (grp) {
			const tag = card ? grp.dataset.cgroup : grp.dataset.group;
			return rowMenu(e, [["Select all " + (SHELF_NAME[tag] || tag), selAll(tag), "(" + (card ? of(tag).length : shownGames().filter((x) => x.tag === tag).length) + ")"]]);
		}
		const row = e.target.closest(card ? "[data-cid]" : "[data-id]");
		if (!row) return;
		const id = +(card ? row.dataset.cid : row.dataset.id), x = list.find((y) => y.id === id);
		if (!x) return;
		const k = card ? ckey(x) : id, hl = card ? g.cardSel : g.sel;
		if (!hl.has(k)) { if (card) { g.cardSel = new Set([k]); g.cardAnchor = k; } else { g.sel = new Set([k]); g.anchor = k; } render(); }
		const many = (card ? g.cardSel : g.sel).size > 1;
		const keys = [...(card ? g.cardSel : g.sel)];
		const on = card ? keys.every((y) => g.cardOn.has(y)) : keys.every((y) => g.on.has(y));
		const word = (on ? "Deselect" : "Select") + (many ? " " + keys.length + " highlighted" : "");
		const items = [[word, () => { if (card) cardTick(keys, !on); else tickAll(keys, !on); render(); }],
			["Select all " + (SHELF_NAME[x.tag] || x.tag), selAll(x.tag), "(" + of(x.tag).length + ")"]];
		// what acts on one game only, for one highlighted
		if (!many) {
			items.push("-", ["Info…", () => openSheetFor(card, id), isMac ? "⌘I" : "Ctrl+I"],
				[isMac ? "Show in Finder" : "Show in folder", () => invoke("show_game", { card: card ? gamesCard().id : null, path: x.path }).catch(() => {})]);
			if (card) items.push(["Rename…", () => { openSheetFor(true, id); sheetPane("Rename", x, sheetRenameAsk(x)); }]);
		}
		rowMenu(e, items);
	});
}
$("row-menu").addEventListener("keydown", (e) => {
	if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
	e.preventDefault();
	const items = [...$("row-menu").querySelectorAll("button")];
	const i = items.indexOf(document.activeElement);
	items[(i + (e.key === "ArrowDown" ? 1 : items.length - 1)) % items.length].focus();
});
// The marks' meaning, from the ⓘ by Art
document.addEventListener("click", (e) => {
	const b = e.target.closest("[data-legend]");
	if (!b) return;
	e.stopPropagation();
	const m = $("row-menu");
	if (!m.hidden && m.dataset.legend) { popClose(); return; }
	const r = b.getBoundingClientRect();
	rowMenu({ preventDefault() {}, clientX: r.left, clientY: r.bottom + 4 }, [h("div", { class: "mh legend" },
		h("p", null, h("span", { class: "art has", text: "✓" }), " Has one"),
		h("p", null, h("span", { class: "art missing", text: "•" }), " Missing"),
		h("p", null, h("span", { class: "art got", text: "✓" }), " Downloaded: copied to the card with the games"),
		h("p", null, h("span", { class: "art none", text: "—" }), " No video. Videos come only from your game lists."))]);
	m.dataset.legend = "1";
}, true);



// ---- box art downloaded now, put on the card by Install --------------------
//
// From libretro-thumbnails (art.rs), one game at a time, into the
// installer's cache on this computer. Install copies each with its game,
// or alone beside a game already on the card. Keep downloads only for
// games with none; Replace downloads for every game selected, over theirs

const artKey = (x, card) => (card ? "k\n" + ckey(x) : "c\n" + x.path);
function artHas(x, card) {
	return card ? !!x.art : !!(x.media && x.media.covers);
}
// A game's box art as it stands: has / missing, downloading or replacing,
// downloaded (got, regot), none in the library
function artState(x, card) {
	const d = state.games.art.dl.get(artKey(x, card));
	return d ? d.st : artHas(x, card) ? "has" : "missing";
}
const ART_WORD = { has: "✓", missing: "•", download: "↓", replace: "↻", got: "✓", regot: "✓", none: "•" };
const ART_TIP = { has: "Has box art", missing: "No box art", download: "Downloading", replace: "Downloading a replacement",
	got: "Downloaded. Copied to the card with Install.", regot: "Downloaded. Replaces the old box art with Install.", none: "None in the free box art library" };
function artCell(x, card) {
	const st = artState(x, card);
	const c = cell("art " + (st === "none" ? "missing" : st), ART_WORD[st]);
	const d = state.games.art.dl.get(artKey(x, card));
	c.title = ART_TIP[st] + (st === "has" ? ", " + size(card ? x.art : x.media.covers) : d && d.bytes ? ", " + size(d.bytes) : "") + ".";
	return c;
}
// The games selected in the view shown: those the pane downloads for
function artScope() {
	const g = state.games, card = g.view === "card";
	return { card, list: card ? cardPicked() : picked().map((p) => p.game).filter((x) => x.card !== "same") };
}
function artTodo() {
	const a = state.games.art, { card, list } = artScope();
	return list.filter((x) => {
		const st = artState(x, card);
		if (st === "got" || st === "regot") return a.how === "all" && st === "got" && artHas(x, card) ? false : false;
		if (st === "none") return false;
		return a.how === "all" || !artHas(x, card);
	});
}
function artKept() {
	invoke("art_kept").then((n) => { state.games.art.kept = n; renderDl(); }, () => {});
}
function renderDl() {
	const g = state.games, a = g.art, pane = $("dl-pane");
	if (!pane) return;
	const { card, list } = artScope();
	const todo = artTodo();
	$("media-pane").hidden = card;
	const n = list.length;
	$("dl-scope").replaceChildren(...(n ? [h("b", { text: gamesN(n) + " selected" }), " from the games list."] : [h("b", { text: "No games selected." }), " Select from the games list."]));
	$("dl-art").checked = a.on;
	$("dl-art").disabled = a.running;
	for (const b of pane.querySelectorAll("[data-how]")) {
		b.setAttribute("aria-pressed", String(b.dataset.how === a.how));
		b.disabled = a.running;
	}
	const kept = $("dl-kept");
	if (a.ask && a.kept) {
		kept.replaceChildren(h("span", { text: "Delete " + size(a.kept) + " of downloaded box art from this Mac? It downloads again when needed." }),
			h("span", null, h("button", { type: "button", class: "link warn", "data-kept": "yes", text: "Delete" }), " ", h("button", { type: "button", class: "link", "data-kept": "no", text: "Cancel" })));
	} else {
		// Box art downloaded before, kept so it isn't downloaded again: one
		// link to clear it, its size beside it (nothing kept, no line)
		kept.replaceChildren(...(a.kept ? [h("span", { class: "dl-clear", title: "Box art downloaded before, kept on this computer so it isn't downloaded again." },
			h("button", { type: "button", class: "link", "data-kept": "ask", text: "Clear Download Cache", disabled: a.running }),
			h("span", { text: size(a.kept) }))] : []));
	}
	const go = $("dl-go");
	go.hidden = a.running;
	go.disabled = !a.on || !todo.length;
	go.textContent = todo.length ? "Download Media for " + gamesN(todo.length) : "Download Media";
	// Why it can't download, said under it
	$("dl-why").textContent = a.running ? "" : !a.on ? "Select Box art to download it."
		: !n ? "Select games in the list."
		: !todo.length ? (a.how === "missing" ? "Every selected game has box art. Choose Replace to download it again." : "Downloaded already.") : "";
	$("dl-stop").hidden = !a.running;
	$("dl-said").textContent = a.said || "";
	$("dl-said").className = "s-said" + (a.bad ? " bad" : "");
}
async function dlRun() {
	const g = state.games, a = g.art, { card } = artScope();
	const todo = artTodo();
	if (!todo.length) return;
	a.running = true;
	a.stop = false;
	a.bad = false;
	for (const x of todo) a.dl.set(artKey(x, card), { st: artHas(x, card) ? "replace" : "download" });
	let got = 0, none = 0, done = 0;
	render();
	for (const x of todo) {
		const k = artKey(x, card);
		if (a.stop) { a.dl.delete(k); continue; }
		a.said = "Downloading " + (done + 1) + " of " + todo.length + ": " + x.name;
		renderDl();
		try {
			const r = await invoke("art_fetch", { tag: x.tag, name: x.name });
			if (r) { a.dl.set(k, { st: artHas(x, card) ? "regot" : "got", path: r[0], bytes: r[1] }); got++; }
			else { a.dl.set(k, { st: "none" }); none++; }
		} catch (e) {
			a.dl.delete(k);
			a.bad = true;
			a.said = sentence(String(e));
			a.stop = true;
		}
		done++;
		render();
	}
	for (const [k, d] of a.dl) if (d.st === "download" || d.st === "replace") a.dl.delete(k);
	a.running = false;
	if (!a.bad) a.said = (got ? "Downloaded box art for " + gamesN(got) + ". Install copies it to the card." : "Nothing downloaded.")
		+ (none ? " None in the library for " + gamesN(none) + "." : "") + (a.stop ? " Stopped." : "");
	artKept();
	render();
}
// The downloads Install takes: for each Computer game copied, and for
// games already on the card
function artFor(x) {
	const d = state.games.art.dl.get(artKey(x, false));
	return d && d.path ? { cover: d.path, replace_cover: d.st === "regot" } : { cover: null, replace_cover: false };
}
$("dl-art").addEventListener("change", (e) => { state.games.art.on = e.target.checked; renderDl(); });
$("dl-go").addEventListener("click", dlRun);
$("dl-stop").addEventListener("click", () => { state.games.art.stop = true; });
$("dl-pane").addEventListener("click", (e) => {
	const a = state.games.art;
	const how = e.target.closest("[data-how]");
	if (how && !a.running) { a.how = how.dataset.how; return renderDl(); }
	const k = e.target.closest("[data-kept]");
	if (!k) return;
	if (k.dataset.kept === "ask") a.ask = true;
	else if (k.dataset.kept === "no") a.ask = false;
	else if (k.dataset.kept === "yes") {
		a.ask = false;
		invoke("art_forget").then(() => {
			// downloads not yet copied go with them
			for (const [key, d] of a.dl) if (d.path) a.dl.delete(key);
			a.said = "Deleted the downloads.";
			artKept();
			render();
		}, (err) => { a.said = sentence(String(err)); a.bad = true; renderDl(); });
	}
	renderDl();
});

function cardArtList() {
	const g = state.games;
	if (!gamesCard() || !g.cardGames) return [];
	const out = [];
	for (const x of g.cardGames) {
		const d = g.art.dl.get(artKey(x, true));
		if (d && d.path) out.push({ folder: x.folder, file: x.file, name: x.name, cover: d.path, replace: d.st === "regot" });
	}
	return out;
}
function artCopied() {
	const g = state.games;
	return picked().filter((p) => p.game.card !== "same" && artFor(p.game).cover).length;
}

// ---- Delete, for the games selected on Card ---------------------------------

// The card's games selected, as shown
function cardPicked() {
	const g = state.games;
	return cardMatching().filter((x) => g.cardOn.has(ckey(x)));
}
function renderDelete() {
	const g = state.games, card = gamesCard(), b = $("ct-del");
	b.hidden = g.view !== "card" || !card || $("gt-tools").hidden;
	if (b.hidden) return;
	const n = cardPicked().length;
	b.disabled = !n || card.locked;
	b.textContent = n ? "Delete… · " + n.toLocaleString() : "Delete…";
	b.title = card.locked ? "The card is locked." : n ? "Delete the selected games from the card, with their box art, videos and saves." : "Select the games to delete.";
}
$("ct-del").addEventListener("click", () => delAsk(cardPicked()));

// Problems: what is wrong with a card game, found exactly (cardprob.rs): a
// sheet naming a file that isn't on the card
const hasProb = (x) => !!(x.missing && x.missing.length);
function probText(x) {
	const sh = "." + x.file.split(".").pop().toLowerCase(), names = x.missing.map((n) => n.split("/").pop());
	return names.length === 1 ? names[0] + ", named in the " + sh + ", isn't on the card."
		: names.length + " files named in the " + sh + " aren't on the card: " + names.join(", ") + ".";
}
function renderProbs() {
	const g = state.games, card = gamesCard(), b = $("ct-probs");
	const n = (g.cardGames || []).filter(hasProb).length;
	b.hidden = g.view !== "card" || !card || $("gt-tools").hidden || !n;
	if (b.hidden) return;
	b.textContent = "⚠ Problems · " + n.toLocaleString();
	b.setAttribute("aria-pressed", String(!!g.probs));
	b.title = g.probs ? "Show every game." : "Show only games with a problem.";
}
$("ct-probs").addEventListener("click", () => { state.games.probs = !state.games.probs; render(); });
// The problem, how it's fixed, and the fix: in a box by the row's ⚠, and
// at the top of the game's sheet. `done`: after a file is added
function probParts(x, said, done) {
	const choose = h("button", { type: "button", class: "go", text: "Choose the file…", title: "Choose " + x.missing[0].split("/").pop() + " on this " + (isMac ? "Mac" : "computer") + ". It's copied to the card under that name and checked." });
	choose.onclick = async () => {
		const name = x.missing[0];
		const path = await invoke("pick_missing_file", { name }).catch((e) => { said.className = "s-said bad"; said.textContent = sentence(String(e)); });
		if (!path) return;
		choose.disabled = true;
		said.className = "s-said";
		said.textContent = "Copying to the card and checking…";
		invoke("card_add_missing", { card: gamesCard().id, folder: x.folder, file: x.file, name }).then(() => {
			x.missing = x.missing.filter((n) => n !== name);
			state.games.cardAsk++;
			done(name.split("/").pop() + " added.");
		}, (e) => { choose.disabled = false; said.className = "s-said bad"; said.textContent = sentence(String(e)); });
	};
	const replace = h("button", { type: "button", text: "Replace the game…", title: "Replace the game with a complete copy from this " + (isMac ? "Mac" : "computer") + "." });
	const where = " on this " + (isMac ? "Mac" : "computer");
	return { text: probText(x), how: (x.missing.length > 1 ? "Choose each missing file" + where + ", one at a time" : "Choose the missing file" + where) + ", or replace the game with a complete copy.", choose, replace };
}
function probBox(anchor, x) {
	const box = $("prob-box"), said = h("span", { class: "s-said", role: "status" });
	const draw = (msg) => {
		const p = probParts(x, said, (m) => { render(); if (hasProb(x)) draw(m); else { said.textContent = m; box.replaceChildren(h("p", null, said), h("div", { class: "pb-go" }, close())); } });
		p.replace.onclick = () => { popClose(); sheet.then = "replace"; openSheetFor(true, x.id); };
		said.textContent = msg || "";
		box.replaceChildren(h("div", { class: "pb-h", text: "⚠ " + x.name }), h("p", null, p.text), h("div", { class: "pb-k", text: "How to fix it" }), h("p", null, p.how),
			h("p", null, said), h("div", { class: "pb-go" }, close(), p.replace, p.choose));
	};
	const close = () => h("button", { type: "button", text: "Close", onclick: popClose });
	draw();
	popOpen("prob-box", anchor);
}
$("ct-body").addEventListener("click", (e) => {
	const b = e.target.closest("[data-prob]");
	if (!b) return;
	e.stopPropagation();
	const x = cardShown().find((y) => String(y.id) === b.dataset.prob);
	if (x) probBox(b, x);
}, true);
// In the sheet
function sheetProb(x) {
	if (!hasProb(x)) return null;
	const said = h("span", { class: "s-said", role: "status" });
	const p = probParts(x, said, (m) => { sheet.said = m; sheetDraw(); });
	p.replace.onclick = () => $("sheet").querySelector('.s-ico[data-i="replace"]')?.click();
	return h("div", { class: "s-prob" }, h("b", null, "⚠ Problem "), p.text,
		h("div", { class: "s-prob-how" }, h("b", null, "How to fix it "), p.how),
		h("div", { class: "s-prob-go" }, said, p.replace, p.choose));
}
$("ct-body").addEventListener("keydown", (e) => {
	if ((e.key === "Delete" || e.key === "Backspace") && !$("ct-del").disabled && !$("ct-del").hidden) {
		e.preventDefault();
		delAsk(cardPicked());
	}
});

const del = { list: [], stop: false, running: false };
function delClose() {
	if (del.running) return;
	$("del-veil").hidden = true;
	$("ct-body").focus({ preventScroll: true });
}
// The games to delete, what goes with them, and Delete
function delAsk(list) {
	if (!list.length) return;
	del.list = list;
	del.stop = false;
	const n = list.length, c = (f) => list.filter(f).length;
	const art = c((x) => x.art), vid = c((x) => x.video), sv = list.reduce((t, x) => t + (x.saves || 0), 0);
	const frees = list.reduce((t, x) => t + x.bytes + (x.art || 0) + (x.video || 0), 0);
	const also = [art && "box art (" + art + ")", vid && plural(vid, "video", "videos") + " (" + vid + ")", sv && "saves and states (" + sv + ")"].filter(Boolean);
	const names = list.slice(0, 6).map((x) => x.name).join(", ") + (n > 6 ? ", and " + (n - 6) + " more" : "");
	const said = h("span", { class: "s-said", role: "status" });
	const cancel = h("button", { type: "button", "data-cancel": "", text: "Cancel", onclick: () => { if (del.running) { del.stop = true; cancel.disabled = true; } else delClose(); } });
	const go = h("button", { type: "button", class: "go warn", text: "Delete", onclick: () => delRun(said, cancel, go) });
	$("del-box").replaceChildren(
		h("h2", { id: "del-title", text: n === 1 ? "Delete this game from the card?" : "Delete " + n.toLocaleString() + " games from the card?" }),
		h("p", { class: "del-names", text: names }),
		h("p", { class: "s-note", text: "Also deleted: " + (n === 1 ? "its" : "their") + " " + [...also, "details and play history"].join(", ") + ". Frees about " + size(frees) + "." }),
		h("p", { class: "s-note", text: "As the handheld's Delete Game. This can't be undone." }),
		h("div", { class: "p-foot" }, said, cancel, go));
	$("del-veil").hidden = false;
	go.focus();
}
// One game after another, as the handheld deletes them; Stop between games
async function delRun(said, cancel, go) {
	const g = state.games, card = gamesCard();
	if (!card) return;
	del.running = true;
	go.disabled = true;
	cancel.textContent = "Stop";
	let done = 0, bytes = 0, files = 0;
	const failed = [];
	for (const x of del.list) {
		if (del.stop) break;
		said.className = "s-said";
		said.textContent = "Deleting " + (done + failed.length + 1) + " of " + del.list.length + ": " + x.name;
		try {
			const r = await invoke("card_delete", { card: card.id, tag: x.tag, folder: x.folder, file: x.file });
			done++;
			bytes += r.done.bytes;
			files += r.done.failed;
			g.cardOn.delete(ckey(x));
			g.cardSel.delete(ckey(x));
		} catch (e) {
			failed.push(x.name + " (" + sentence(String(e)).replace(/\.$/, "") + ")");
		}
	}
	del.running = false;
	g.cardAsk++;
	render();
	said.className = "s-said" + (failed.length || files ? " bad" : "");
	said.textContent = (done ? "Deleted " + gamesN(done) + ": " + size(bytes) + " freed." : "Nothing deleted.")
		+ (del.stop && done + failed.length < del.list.length ? " Stopped." : "")
		+ (files ? " " + plural(files, "file", "files") + " couldn't be deleted." : "")
		+ (failed.length ? " Not deleted: " + failed.join("; ") + "." : "");
	cancel.remove();
	const done_ = h("button", { type: "button", class: "go", text: "Done", onclick: delClose });
	go.replaceWith(done_);
	done_.focus();
}
document.addEventListener("keydown", (e) => {
	if (e.key !== "Escape" || $("del-veil").hidden) return;
	e.stopImmediatePropagation();
	e.preventDefault();
	if (!del.running) delClose();
}, true);

// The games selected don't fit, said over the table. (No card, a locked
// one or another card: the Card step's note, the flow back there)
function renderCardNote() {
	const g = state.games, note = $("card-note");
	const text = state.step === "games" && gamesCard() && g.view === "add" && renderSpace.over
		? "The card is full. Delete games on Card, or select fewer games to add." : null;
	note.hidden = !text;
	note.textContent = text || "";
}

for (const b of document.querySelectorAll(".gt-view [data-view]")) {
	b.addEventListener("click", () => {
		state.games.view = b.dataset.view;
		render();
	});
}
for (const b of document.querySelectorAll(".gt-sort[data-csort]")) {
	b.addEventListener("click", () => sortClick(state.games.cardSort, b.dataset.csort, ["size", "added", "media", "saves"]));
}

// ---- a game's info sheet ----------------------------------------------------

// An element: its tag, its attributes (class, text, on<event>), its children
function h(tag, attrs, ...kids) {
	const e = document.createElement(tag);
	for (const [k, v] of Object.entries(attrs || {})) {
		if (v == null || v === false) continue;
		if (k === "class") e.className = v;
		else if (k === "text") e.textContent = v;
		else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
		else e.setAttribute(k, v === true ? "" : v);
	}
	for (const c of kids.flat()) if (c != null && c !== false) e.append(c);
	return e;
}

const sheet = { list: [], at: 0, card: false, info: null, ask: 0, urls: [] };
const dateText = (secs, year) => secs == null ? "—" : new Date(secs * 1000).toLocaleDateString("en-US", year === false
	? { month: "short", day: "numeric" } : { month: "short", day: "numeric", year: "numeric" });
const minutes = (s) => s < 60 ? "under a minute" : s < 3600 ? Math.round(s / 60) + " min" : (s / 3600).toFixed(1).replace(/\.0$/, "") + " h";
const SLOT_NAME = { battery: "Battery save", auto: "Auto state", undo: "Undo state" };

// The info sheet of the game `at` of `list` (the rows shown): the card's
// games or the computer's
function sheetOpen(list, at, card) {
	// over the page: a pane open on it closes (its ⓘ's click stops short of
	// the page's own, which closes them)
	popClose();
	Object.assign(sheet, { list, at, card });
	$("sheet-veil").hidden = false;
	sheetDraw();
	$("sheet").querySelector(".s-close").focus({ preventScroll: true });
}
function sheetClose() {
	closeUpShut();
	$("sheet-veil").hidden = true;
	sheetFree();
	$("sheet").replaceChildren();
}
function sheetFree() {
	sheet.ask++;
	sheetStop();
	for (const u of sheet.urls) URL.revokeObjectURL(u);
	sheet.urls = [];
}
function sheetStep(by) {
	const to = sheet.at + by;
	if (to < 0 || to >= sheet.list.length) return;
	sheet.at = to;
	sheetDraw();
}

// Bytes from a command as a URL the page may show: a data: URL for a
// picture, a blob: one for a video
async function bytesUrl(cmd, args, type) {
	let b = await invoke(cmd, args);
	if (!(b instanceof ArrayBuffer)) b = new Uint8Array(b).buffer;
	const blob = new Blob([b], { type });
	if (type.startsWith("video/")) { const u = URL.createObjectURL(blob); sheet.urls.push(u); return u; }
	return new Promise((ok) => { const r = new FileReader(); r.onload = () => ok(r.result); r.readAsDataURL(blob); });
}

// A picture box: box art, or a video, read by `load` (a URL), or none.
// One there: a click (or Return) opens its close-up, `open` given its URL;
// the video a still of its start, played in the close-up. None: `links`,
// what puts one there, in its empty box
function picBox(name, has, video, load, open, links) {
	const box = h("div", { class: "s-pic-box" + (has ? "" : " empty") }, h("span", { class: "s-none", text: has ? "Loading…" : "No " + name.toLowerCase() }));
	if (has) load().then((u) => {
		box.replaceChildren(video
			? h("video", { src: u + "#t=0.1", muted: true, preload: "metadata", playsinline: true, tabindex: -1, onerror: () => box.replaceChildren(h("span", { class: "s-none", text: "Can't be played" })) })
			: h("img", { src: u, alt: "" }));
		if (!open) return;
		box.classList.add("s-pic-open");
		if (video) box.classList.add("s-pic-vid");
		box.tabIndex = 0;
		box.setAttribute("role", "button");
		box.setAttribute("aria-label", name + ": close-up");
		box.title = name + ": click for a close-up";
		box.addEventListener("click", () => open(u));
		box.addEventListener("keydown", (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); open(u); } });
	}, () => box.replaceChildren(h("span", { class: "s-none", text: "Can't be read" })));
	else if (links && links.length) box.append(h("div", { class: "s-pic-acts" }, links));
	return h("figure", { class: "s-pic" + (video ? "" : " tall") }, box, h("figcaption", { text: name + (has ? " · " + size(has) : "") }));
}

// A picture or video close up, over the sheet: its size and where it is on
// the card, what can be done with it (Delete asking first, in place of the
// others), and full screen. Esc leaves full screen, then the close-up
const closeUp = { el: null, full: null };
function closeUpShut() {
	closeUp.full?.remove();
	closeUp.el?.remove();
	closeUp.full = closeUp.el = null;
}
const FS_ICON = ['<path d="M2 6V2h4M10 2h4v4M14 10v4h-4M6 14H2v-4"', '<path d="M6 2v4H2M14 6h-4V2M10 14v-4h4M2 10h4v4"'];
function fsButton(out, run) {
	const b = h("button", { type: "button", class: "cu-fs", title: out ? "Exit full screen (Esc)" : "Full screen", "aria-label": out ? "Exit full screen" : "Full screen",
		onclick: (e) => { e.stopPropagation(); run(); } });
	b.innerHTML = '<svg viewBox="0 0 16 16" aria-hidden="true">' + FS_ICON[out ? 1 : 0] + ' fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/></svg>';
	return b;
}
// `o`: title, bytes, where (on the card), url, video, acts ([text, run(said),
// warn, the question asked first]), note
function closeUpOpen(o) {
	closeUpShut();
	const media = () => o.video ? h("video", { src: o.url, controls: true, loop: true, muted: true, autoplay: true, playsinline: true }) : h("img", { src: o.url, alt: "" });
	const full = () => {
		closeUp.full = h("div", { class: "cu-full", role: "dialog", "aria-label": o.title + ", full screen",
			onclick: (e) => { if (!e.target.closest("video")) { closeUp.full.remove(); closeUp.full = null; } } },
			media(), fsButton(true, () => { closeUp.full.remove(); closeUp.full = null; }));
		document.body.append(closeUp.full);
		closeUp.full.querySelector(".cu-fs").focus({ preventScroll: true });
	};
	const said = h("p", { class: "s-said cu-said", role: "status", text: o.note || "" });
	const row = h("div", { class: "cu-acts" });
	const link = (text, onclick, warn) => h("button", { type: "button", class: "link" + (warn ? " warn" : ""), text, onclick });
	const go = (run) => { closeUp.el.querySelectorAll(".cu-acts button, .cu-said button").forEach((b) => { b.disabled = true; }); run(said); };
	for (const [text, run, warn, ask] of (o.acts || []).filter(Boolean)) row.append(link(text, () => {
		if (!ask) return go(run);
		row.hidden = true;
		said.className = "s-said cu-said";
		said.replaceChildren(ask + " ", link(text, () => go(run), true), " ", link("Cancel", () => { said.textContent = o.note || ""; row.hidden = false; }));
	}, warn));
	const card = h("div", { class: "cu-card", role: "dialog", "aria-label": o.title },
		h("div", { class: "cu-top" }, h("b", { text: o.title }), o.bytes ? h("span", { text: size(o.bytes) }) : null,
			link("Close", closeUpShut)),
		h("div", { class: "cu-big" }, media(), fsButton(false, full)),
		o.where ? h("div", { class: "cu-where", text: o.where }) : null,
		row.childElementCount ? row : null, said);
	closeUp.el = h("div", { class: "cu-veil", onclick: (e) => { if (e.target === closeUp.el) closeUpShut(); } }, card);
	document.body.append(closeUp.el);
	card.querySelector(".cu-top .link").focus({ preventScroll: true });
}

// What the sheet can do with the game: icons under its pictures, each
// opening its own pane over the sheet (sheetPane); Delete set apart
const CHECKABLE = new Set(["hive", "chd", "m3u"]);
const isMac = /Mac/.test(navigator.userAgent);
const ICONS = {
	ren: ["Rename. Its box art, video, saves, states, achievements and settings on the handheld follow it.", '<path d="M4 14.5V16h1.5l8.4-8.4-1.5-1.5L4 14.5Zm11.2-7.8a.6.6 0 0 0 0-.9l-1-1a.6.6 0 0 0-.9 0l-.8.8 1.9 1.9.8-.8Z"/>'],
	compress: ["Compress, to .chd or a Beehive pack. Shows the space it frees first.", '<path d="M7 3v4H3m10-4v4h4M7 17v-4H3m10 4v-4h4" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/>'],
	replace: ["Replace the game file with another version. Its box art, video and saves stay with it.", '<path d="M15.5 8A6 6 0 0 0 4.6 6.3M4.5 12a6 6 0 0 0 10.9 1.7M4.4 3.5v3h3m8.2 10v-3h-3" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/>'],
	backup: [(isMac ? "Copy to this Mac" : "Copy to this computer") + ": the game, box art, video, achievements and saves, to a folder you choose.", '<path d="M10 3.5v8m-3.2-3.2L10 11.5l3.2-3.2M4 13v3h12v-3" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/>'],
	finder: [isMac ? "Show in Finder." : "Show in its folder.", '<path d="M3 5.5h5l1.5 1.5H17v8.5H3z" fill="none" stroke="currentColor" stroke-width="1.4" stroke-linejoin="round"/><circle cx="10" cy="11.3" r="2" fill="none" stroke="currentColor" stroke-width="1.3"/>'],
	del: ["Delete from the card, with its box art, video, achievements, saves and states, as the handheld's Delete Game.", '<path d="M5.5 5.5l9 9m0-9-9 9" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/>'],
};
function icon(id, onclick, label) {
	const b = h("button", { type: "button", class: "s-ico" + (label ? " s-ico-l" : ""), "data-i": id, title: ICONS[id][0], "aria-label": ICONS[id][0], onclick });
	b.innerHTML = '<svg viewBox="0 0 20 20" aria-hidden="true">' + ICONS[id][1] + "</svg>";
	if (label) b.append(label);
	return b;
}
// The game's icons, under its name in the sheet's head: apart from its
// pictures, which have their own
function headActs(acts) {
	acts.classList.add("s-head-acts");
	$("sheet").querySelector(".s-head > div").append(acts);
}
function sheetActs(card, path, ext, x, info) {
	const ask = sheet.ask;
	const said = h("p", { class: "s-said s-msg", role: "status", text: sheet.said || "" });
	sheet.said = "";
	const show = () => invoke("show_game", { card, path }).catch((e) => { said.className = "s-said s-msg bad"; said.textContent = sentence(String(e)); });
	if (!(card && x && info)) return h("div", { class: "s-acts" }, h("div", { class: "s-icons" }, icon("finder", show, isMac ? "Show in Finder" : "Show in folder")), said);
	const comp = icon("compress", null);
	comp.hidden = true;
	invoke("card_compress_offer", { card, tag: x.tag, folder: x.folder, file: x.file }).then((o) => {
		if (ask !== sheet.ask || !o.makes.length) return;
		comp.hidden = false;
		comp.onclick = () => sheetPane("Compress", x, sheetCompress(x, info, o));
	}, () => {});
	const row = h("div", { class: "s-icons" },
		icon("ren", () => sheetPane("Rename", x, sheetRenameAsk(x))),
		comp,
		/\.m3u$/i.test(x.file) ? null : icon("replace", () => sheetPane("Replace the game file", x, sheetReplace(x, info))),
		icon("backup", () => sheetPane(isMac ? "Copy to this Mac" : "Copy to this computer", x, sheetBackup(x, info))),
		icon("finder", show),
		h("span", { class: "s-gap" }),
		icon("del", () => sheetPane("Delete from the card", x, sheetDeleteAsk(x, info))));
	// Replace asked for from a problem's box
	if (sheet.then === "replace") {
		sheet.then = null;
		queueMicrotask(() => row.querySelector('[data-i="replace"]')?.click());
	}
	return h("div", { class: "s-acts" }, row, said);
}

// Check: a facts row for a .hive or .chd (or a .m3u of them), read whole
// and every hash compared, as Beehive's Check does
function checkFact(card, path, ext) {
	ext = (ext || "").replace(/^\./, "");
	if (!CHECKABLE.has(ext)) return null;
	const ask = sheet.ask;
	const say = h("span", { text: "Not checked yet" });
	const go = h("button", { type: "button", class: "link", text: "Check now", title: "Reads the whole file and compares every hash, as Beehive's Check does.", onclick: () => {
		go.hidden = true;
		say.className = "";
		say.textContent = "Checking…";
		invoke("game_check", { card, path }).then((r) => {
			if (ask !== sheet.ask) return;
			say.textContent = "No damage found" + (r.tracks ? ": " + plural(r.tracks, "track", "tracks") + (r.codec ? ", " + r.codec : "") : "") + ".";
		}, (e) => {
			if (ask !== sheet.ask) return;
			say.className = "bad";
			say.textContent = "Damaged: " + sentence(String(e));
		}).finally(() => { go.hidden = false; go.textContent = "Check again"; });
	} });
	return fact("Check", h("span", null, say, " · ", go));
}

// An action's own pane over the sheet: its title, the game's name, what it
// asks, then its buttons; Esc or × is its Cancel (none while it runs)
function sheetPane(title, x, row) {
	for (const p of $("sheet").querySelectorAll(".s-pane")) p.remove();
	row.classList.add("p-body");
	row.lastElementChild.classList.add("p-foot");
	const pane = h("div", { class: "s-pane", role: "dialog", "aria-label": title },
		h("div", { class: "p-head" }, h("h3", { text: title }), h("span", { class: "p-of", text: x.name }),
			h("button", { type: "button", class: "s-nav s-close", "aria-label": "Cancel", title: "Cancel (Esc)", onclick: () => paneEsc(pane) }, "×")),
		row);
	$("sheet").append(pane);
	const f = row.querySelector("input:not([disabled]), select:not([disabled])") || row.querySelector(".p-foot button:not([disabled])");
	if (f) { f.focus({ preventScroll: true }); if (f.select && f.type === "text") f.select(); }
	return pane;
}
function paneClose(el) {
	const p = el.closest(".s-pane");
	if (p) p.remove();
	const b = $("sheet").querySelector(".s-ico");
	if (b) b.focus({ preventScroll: true });
}
// (its Cancel, or Done once it's done; nothing while it runs)
function paneEsc(p) {
	const c = p.querySelector("[data-cancel]");
	if (c && !c.disabled) c.click();
}
function cancelBtn(text = "Cancel") {
	const b = h("button", { type: "button", "data-cancel": "", text });
	b.onclick = () => paneClose(b);
	return b;
}

// Rename: the name it has, to change; Return renames
function sheetRenameAsk(x) {
	const ext = (x.file.match(/\.[^.\/]*$/) || [""])[0];
	const input = h("input", { type: "text", class: "p-in", value: x.name, spellcheck: "false", "aria-label": "New name" });
	const go = h("button", { type: "button", class: "go", text: "Rename", onclick: () => sheetRename(x, input.value, row) });
	input.addEventListener("keydown", (e) => { if (e.key === "Enter") { e.preventDefault(); go.click(); } });
	const row = h("div", null,
		h("p", null, input, h("span", { class: "p-ext", text: ext })),
		h("p", { class: "s-note", text: "Its box art, video, saves, states, achievements and settings on the handheld are renamed with it, so they stay linked." }),
		h("div", null, h("span", { class: "s-said", role: "status" }), cancelBtn(), go));
	return row;
}

// Delete: what goes with it, asked first
function sheetDeleteAsk(x, info) {
	// (the handheld's Delete takes its own .media; a scraped list's stay)
	const own = (at) => !!at && at.split("/")[2] === ".media";
	const also = [own(info.art_at) && "box art", own(info.video_at) && "video", (info.set_bytes || info.pack_bytes) && "achievements", info.saves.length && plural(info.saves.length, "save", "saves")].filter(Boolean);
	const said = h("span", { class: "s-said", role: "status" });
	const go = h("button", { type: "button", class: "go warn", text: "Delete", onclick: () => sheetDelete(x, said, row) });
	const row = h("div", null,
		h("p", null, "Delete ", h("b", { text: x.name }), " from the card?"),
		also.length ? h("p", { class: "s-note", text: "Also deleted: its " + also.join(", ") + ", and its states." }) : null,
		h("p", { class: "s-note", text: "As the handheld's Delete Game. This can't be undone." }),
		h("div", null, said, cancelBtn(), go));
	return row;
}

// Compress: the formats the shelf takes with the space each frees, then
// the job, made on this computer, copied to the card and checked there
function sheetCompress(x, info, o) {
	const ask = sheet.ask;
	let make = o.makes.includes("chd") ? "chd" : o.makes[0];
	let preset = o.no_flac && state.games.preset === "archival" ? "high" : state.games.preset;
	const after = () => make === "chd" ? o.chd : o.hive[preset];
	const line = h("span");
	let measuring = o.makes.includes("hive");
	const draw = () => {
		const a = after();
		line.textContent = size(o.bytes) + " → about " + size(a) + (o.bytes > a ? " · frees about " + size(o.bytes - a) : "")
			+ (measuring && make === "hive" ? " · measuring…" : "");
	};
	// The .hive sizes measured from the game's own music and data, as the
	// Computer list's Compress measures one
	if (measuring) invoke("card_compress_offer", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, measure: true })
		.then((m) => { o.hive = m.hive; o.no_flac = m.no_flac; }, () => {})
		.finally(() => { measuring = false; if (ask === sheet.ask) draw(); });
	const opts = h("div", { class: "s-bks" }, o.makes.map((m) => h("label", { class: "s-bk" },
		h("input", { type: "radio", name: "s-make", value: m, checked: m === make, onchange: () => { make = m; qual.hidden = m !== "hive"; draw(); } }), " " + MAKE_NAME[m])));
	const qual = h("label", { hidden: make !== "hive" }, "Music quality ",
		h("select", { class: "s-name", style: "width:auto", onchange: (e) => { preset = e.target.value; draw(); } },
			QUALITY.filter((q) => !(o.no_flac && q.id === "archival")).map((q) => h("option", { value: q.id, text: q.name, selected: q.id === preset }))));
	const said = h("span", { class: "s-said", role: "status" });
	const cancel = cancelBtn();
	const go = h("button", { type: "button", class: "go", text: "Compress", onclick: () => {
		row.querySelectorAll("input, select, button").forEach((e) => { e.disabled = true; });
		const stop = h("button", { type: "button", class: "warn", text: "Stop", onclick: () => { stop.disabled = true; invoke("card_compress_stop"); } });
		go.replaceWith(stop);
		said.className = "s-said";
		said.textContent = "Compressing…";
		const off = listen("compress-progress", (e) => {
			if (ask === sheet.ask) said.textContent = (e.payload.step === "make" ? "Compressing… " : "Copying to the card and checking… ") + Math.floor(e.payload.done * 100) + "%";
		});
		invoke("card_compress", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, make, preset }).then((r) => {
			if (r.new_file !== x.file) {
				x.path = x.path.slice(0, x.path.length - x.file.length) + r.new_file;
				x.file = r.new_file;
			}
			state.games.cardAsk++;
			render();
			if (ask !== sheet.ask) return;
			sheet.said = "Compressed: " + size(r.before) + " → " + size(r.after) + (r.before > r.after ? ", " + size(r.before - r.after) + " freed." : ".")
				+ (r.failed ? " " + plural(r.failed, "old file", "old files") + " couldn't be deleted." : "");
			sheetDraw();
		}, (e) => {
			if (ask !== sheet.ask) return;
			stop.replaceWith(go);
			row.querySelectorAll("input, select, button").forEach((el) => { el.disabled = false; });
			said.className = "s-said" + (/^Stopped/.test(String(e)) ? "" : " bad");
			said.textContent = sentence(String(e));
		}).finally(() => Promise.resolve(off).then((f) => f && f()));
	} });
	const row = h("div", { class: "s-ask s-backup" },
		opts, qual, h("p", null, line),
		h("p", { class: "s-note", text: "Made on this " + (isMac ? "Mac" : "computer") + ", copied to the card and checked there. Only then are the old files deleted. Saves, states and box art stay with it." }),
		h("div", null, said, cancel, go));
	draw();
	return row;
}

// Replace: a file chosen on this computer, what it would copy shown, then
// the copy, checked, and the old files deleted
function sheetReplace(x, info) {
	const ask = sheet.ask;
	const picked = h("span", { class: "s-note", text: "No file chosen." });
	const cmp = h("div");
	const said = h("span", { class: "s-said", role: "status" });
	const cancel = cancelBtn();
	const args = { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file };
	const go = h("button", { type: "button", class: "go", text: "Replace", disabled: true, onclick: () => {
		row.querySelectorAll("button").forEach((e) => { e.disabled = true; });
		const stop = h("button", { type: "button", class: "warn", text: "Stop", onclick: () => { stop.disabled = true; invoke("card_replace_stop"); } });
		go.replaceWith(stop);
		said.className = "s-said";
		said.textContent = "Copying to the card…";
		const off = listen("replace-progress", (e) => { if (ask === sheet.ask) said.textContent = "Copying to the card and checking… " + Math.floor(e.payload * 100) + "%"; });
		invoke("card_replace", args).then((r) => {
			if (r.new_file !== x.file) {
				x.path = x.path.slice(0, x.path.length - x.file.length) + r.new_file;
				x.file = r.new_file;
			}
			state.games.cardAsk++;
			render();
			if (ask !== sheet.ask) return;
			sheet.said = "Replaced." + (r.failed ? " " + plural(r.failed, "file", "files") + " couldn't be moved." : "");
			sheetDraw();
		}, (e) => {
			if (ask !== sheet.ask) return;
			stop.replaceWith(go);
			row.querySelectorAll("button").forEach((el) => { el.disabled = false; });
			said.className = "s-said" + (/^Stopped/.test(String(e)) ? "" : " bad");
			said.textContent = sentence(String(e));
		}).finally(() => Promise.resolve(off).then((f) => f && f()));
	} });
	const choose = h("button", { type: "button", text: "Choose a file…", onclick: () => invoke("pick_replace_file", { tag: x.tag }).then((p) => {
		if (!p || ask !== sheet.ask) return;
		picked.textContent = p.split(/[\\/]/).pop();
		go.disabled = true;
		cmp.replaceChildren();
		said.className = "s-said";
		said.textContent = "";
		return invoke("card_replace_preview", args).then((v) => {
			if (ask !== sheet.ask) return;
			cmp.replaceChildren(h("table", { class: "s-facts" },
				fact("Now", x.file + " · " + size(v.old_bytes)),
				fact("New", v.files.map((f) => f[0]).join(", ") + " · " + size(v.bytes))));
			go.disabled = false;
		}, (e) => { if (ask === sheet.ask) { said.className = "s-said bad"; said.textContent = sentence(String(e)); } });
	}) });
	const row = h("div", { class: "s-ask s-backup" },
		h("p", null, choose, " ", picked), cmp,
		h("p", { class: "s-note", text: "The new file takes this game's name, so its box art, video and saves stay with it. It's copied to the card and checked before the old files are deleted." }),
		h("div", null, said, cancel, go));
	return row;
}

// Copy to Mac: what to copy and where, then the copy with its progress
function sheetBackup(x, info) {
	const ask = sheet.ask, saves = info.saves.length, sets = (info.set_bytes || 0) + (info.pack_bytes || 0);
	const filesBytes = info.files.reduce((n, f) => n + (f.bytes || 0), 0);
	const box = (k, label, bytes, on) => h("label", { class: "s-bk" }, h("input", { type: "checkbox", "data-k": k, checked: on, onchange: count }), " " + label + " · " + size(bytes));
	const kinds = h("div", { class: "s-bks" },
		box("game", "The game", filesBytes, true),
		info.art ? box("art", "Box art", info.art, true) : null,
		info.video ? box("video", "Video", info.video, true) : null,
		sets ? box("cheevos", "Achievements", sets, true) : null,
		saves ? box("saves", plural(saves, "save", "saves"), info.saves.reduce((n, v) => n + v.bytes, 0), true) : null);
	const where = h("span", { class: "s-mono", text: "…" });
	let dest = null;
	invoke("backup_folder").then((d) => { dest = d; where.textContent = d || "Choose a folder."; count(); });
	const choose = h("button", { type: "button", text: "Choose…", onclick: () => invoke("pick_backup_folder").then((d) => { if (d) { dest = d; where.textContent = d; count(); } }) });
	const said = h("span", { class: "s-said", role: "status" });
	const cancel = cancelBtn();
	const what = () => Object.fromEntries(["game", "art", "video", "cheevos", "saves"].map((k) => [k, !!(kinds.querySelector(`[data-k=${k}]`) || {}).checked]));
	const go = h("button", { type: "button", class: "go", text: "Copy", onclick: () => {
		row.querySelectorAll("input, button").forEach((e) => { e.disabled = true; });
		const stop = h("button", { type: "button", class: "warn", text: "Stop", onclick: () => { stop.disabled = true; invoke("card_backup_stop"); } });
		go.replaceWith(stop);
		said.className = "s-said";
		said.textContent = "Copying…";
		const off = listen("backup-progress", (e) => { if (ask === sheet.ask && e.payload.total) said.textContent = "Copying… " + Math.floor(e.payload.done / e.payload.total * 100) + "%"; });
		invoke("card_backup", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, name: x.name, own: !!x.own, what: what(), dest }).then((b) => {
			if (ask !== sheet.ask) return;
			stop.remove();
			cancel.textContent = "Done";
			cancel.disabled = false;
			said.replaceChildren("Copied " + plural(b.files, "file", "files") + ", " + size(b.bytes) + ", to " + b.dir + ". ",
				h("button", { type: "button", class: "link", text: isMac ? "Show in Finder" : "Show in folder", onclick: () => invoke("show_backup", { dir: b.dir }) }));
		}, (e) => {
			if (ask !== sheet.ask) return;
			stop.replaceWith(go);
			row.querySelectorAll("input, button").forEach((el) => { el.disabled = false; });
			count();
			said.className = "s-said" + (/^Stopped/.test(String(e)) ? "" : " bad");
			said.textContent = /^Stopped/.test(String(e)) ? "Stopped. Nothing was kept." : sentence(String(e));
		}).finally(() => Promise.resolve(off).then((f) => f && f()));
	} });
	function count() {
		const w = what();
		if (go) go.disabled = !dest || !Object.values(w).some(Boolean);
	}
	const row = h("div", { class: "s-ask s-backup" },
		kinds,
		h("p", null, "To ", where, " ", choose),
		h("p", { class: "s-note", text: "In a folder named after the game, at their paths on the card." }),
		h("div", null, said, cancel, go));
	count();
	return row;
}

// The game renamed on the card, its sheet read again under its new name
function sheetRename(x, typed, row) {
	const ask = sheet.ask, was = x.name;
	let said = row.querySelector(".s-said");
	if (!said) row.append(" ", said = h("span", { class: "s-said", role: "status" }));
	said.className = "s-said";
	said.textContent = "Renaming…";
	row.querySelectorAll("button, input").forEach((e) => { e.disabled = true; });
	invoke("card_rename", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, name: typed }).then((r) => {
		const d = r.done;
		if (!r.shown) {
			x.path = x.path.slice(0, x.path.length - x.file.length) + r.new_file;
			x.file = r.new_file;
			x.name = r.new_name;
		}
		state.games.cardAsk++;
		render();
		if (ask !== sheet.ask) return;
		sheet.said = r.shown ? "Shown on the handheld as " + typed.trim() + ". Its file keeps its name."
			: "Renamed " + was + "." + (d.failed ? " " + plural(d.failed, "file", "files") + " couldn't be renamed." : "");
		sheetDraw();
	}, (e) => {
		if (ask !== sheet.ask) return;
		row.querySelectorAll("button, input").forEach((el) => { el.disabled = false; });
		said.className = "s-said bad";
		said.textContent = sentence(String(e));
		row.querySelector("input").focus();
	});
}

// The game deleted from the card, then the next one's sheet, the card read again
function sheetDelete(x, said, row) {
	const ask = sheet.ask;
	row.querySelectorAll("button").forEach((e) => { e.disabled = true; });
	said.className = "s-said";
	said.textContent = "Deleting…";
	invoke("card_delete", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file }).then((r) => {
		const d = r.done;
		const left = d.failed ? " " + plural(d.failed, "file", "files") + " couldn't be deleted." : "";
		const text = "Deleted " + x.name + ": " + size(d.bytes) + " freed." + left;
		state.games.cardAsk++;
		render();
		if (ask !== sheet.ask) return;
		sheet.list = sheet.list.filter((y) => y !== x);
		if (!sheet.list.length) return sheetClose();
		sheet.at = Math.min(sheet.at, sheet.list.length - 1);
		sheet.said = text;
		sheetDraw();
	}, (e) => {
		if (ask !== sheet.ask) return;
		row.querySelectorAll("button").forEach((el) => { el.disabled = false; });
		said.className = "s-said bad";
		said.textContent = sentence(String(e));
	});
}

// The game's music (a .hive's tracks, a .chd's CD audio): a list, each
// track played by its ▶ or a double-click, and a small player under the
// sheet that goes on to the next track (Space plays or pauses)
function sheetMusic(body, card, path, ext) {
	ext = (ext || "").replace(/^\./, "");
	const ask = sheet.ask, at = h("div");
	body.append(at);
	if (ext !== "hive" && ext !== "chd") return;
	invoke("game_tracks", { card, path }).then((list) => {
		if (ask !== sheet.ask || !list.length) return;
		const total = list.reduce((n, t) => n + t[1], 0);
		sm.list = list.map(([number, secs]) => ({ hive: path, number, secs }));
		sm.rows = list.map(([n, secs], i) => {
			const b = h("button", { type: "button", class: "s-play", "aria-label": "Play track " + n, title: "Play this track.", text: "▶", onclick: () => smToggle(i) });
			return h("tr", { class: "s-track", ondblclick: () => smPlay(i, 0) },
				h("td", null, b), h("td", { class: "num", text: String(n) }), h("td", { text: "Track " + n }), h("td", { class: "num", text: clock(secs) }));
		});
		at.replaceChildren(sec("Music (" + list.length + ")", false, h("table", { class: "s-parts s-tracks" },
			h("tr", null, h("th"), h("th", { class: "num", text: "#" }), h("th", { text: "Track" }), h("th", { class: "num", text: "Length" })), sm.rows),
			h("span", null, clock(total) + " in all", ext === "hive" ? [" · ", musicSave(card, path)] : null)));
		$("sheet").append(smBar());
		smDraw();
	}, () => {});
	sheetInside(body, card, path, ext);
}

// Save all to Mac: the game's music into a new folder where Copy to Mac
// puts games, as Beehive saves a playlist's (game_save_music)
function musicSave(card, path) {
	const ask = sheet.ask, x = sheet.list[sheet.at];
	const b = h("button", { type: "button", class: "link", text: "Save all to " + (isMac ? "Mac" : "computer"), title: "Save every track into a new folder, with a playlist, as stored: Ogg Vorbis or FLAC." });
	b.onclick = (e) => {
		e.preventDefault();
		b.disabled = true;
		b.textContent = "Saving…";
		invoke("backup_folder").then((dest) => invoke("game_save_music", { card, path, game: x.name, dest })).then((dir) => {
			if (ask !== sheet.ask) return;
			b.replaceWith(h("span", null, "Saved. ", h("button", { type: "button", class: "link", text: isMac ? "Show in Finder" : "Show in its folder", onclick: (e) => { e.preventDefault(); invoke("show_backup", { dir }); } })));
		}, (err) => { if (ask !== sheet.ask) return; b.disabled = false; b.textContent = sentence(String(err)); b.classList.add("bad"); });
	};
	return b;
}

// Files inside a .hive, as Beehive's info lists them, read when opened
function sheetInside(body, card, path, ext) {
	if (ext !== "hive") return;
	const ask = sheet.ask, at = h("div", null, h("p", { class: "s-note", text: "Reading…" }));
	const s = sec("Files inside", false, at);
	let read = false;
	s.addEventListener("toggle", () => {
		if (!s.open || read) return;
		read = true;
		invoke("game_parts", { card, path }).then((parts) => {
			if (ask !== sheet.ask) return;
			s.querySelector("summary").firstChild.textContent = "Files inside (" + parts.length + ")";
			at.replaceChildren(h("table", { class: "s-parts" },
				h("tr", null, h("th"), h("th", { text: "Stored as" }), h("th", { class: "num", text: "Size" }), h("th", { class: "num", text: "Uncompressed" })),
				parts.map((p) => h("tr", null, h("td", { text: p.label }), h("td", { class: "s-mono", text: p.entry }), h("td", { class: "num", text: size(p.bytes) }), h("td", { class: "num", text: p.original ? size(p.original) : "" })))));
		}, (e) => { if (ask === sheet.ask) at.replaceChildren(h("p", { class: "s-note bad", text: sentence(String(e)) })); });
	});
	body.append(s);
}

// The sheet's player: Beehive's way of playing a track (musicLoad's pieces,
// scheduled a few seconds ahead), apart from the installer's own music,
// which it pauses
const sm = { list: [], rows: [], index: -1, td: null, playing: false, cursor: 0, at: 0, segs: [], timer: 0, endT: 0, out: null, vol: 0.8, bar: null };
function smBar() {
	const range = (cls, label, max, value, on) => h("input", { type: "range", class: cls, min: "0", max, value, "aria-label": label, title: label + ".", oninput: on });
	const pos = range("mp-pos", "Move through the track", "1000", "0", (e) => {
		const it = sm.list[sm.index < 0 ? 0 : sm.index];
		if (!it) return;
		const to = Math.min(it.secs - 0.1, e.target.value / 1000 * it.secs);
		if (sm.playing) smPlay(Math.max(0, sm.index), to); else { if (sm.index < 0) sm.index = 0; sm.cursor = to; smDraw(); }
	});
	sm.bar = h("div", { class: "s-mp" },
		h("button", { type: "button", class: "mp-prev", title: "Previous track.", "aria-label": "Previous track", text: "⏮", onclick: () => smSkip(-1) }),
		h("button", { type: "button", class: "mp-big", title: "Play or pause (Space).", "aria-label": "Play", text: "▶", onclick: () => smToggle(Math.max(0, sm.index)) }),
		h("button", { type: "button", class: "mp-next", title: "Next track.", "aria-label": "Next track", text: "⏭", onclick: () => smSkip(1) }),
		h("span", { class: "mp-name" }), pos, h("span", { class: "mp-t" }),
		h("span", { class: "mp-v", "aria-hidden": "true", text: "🔈" }),
		range("mp-vol", "Volume", "100", String(Math.round(sm.vol * 100)), (e) => { sm.vol = e.target.value / 100; if (sm.out) sm.out.gain.value = sm.vol; }));
	return sm.bar;
}
function smDraw() {
	if (!sm.bar || !sm.bar.isConnected) return;
	const i = Math.max(0, sm.index), it = sm.list[i], p = sm.playing ? smPos() : sm.cursor;
	const big = sm.bar.querySelector(".mp-big");
	big.textContent = sm.playing ? "❚❚" : "▶";
	big.setAttribute("aria-label", sm.playing ? "Pause" : "Play");
	sm.bar.querySelector(".mp-prev").disabled = sm.index <= 0 && !sm.playing;
	sm.bar.querySelector(".mp-next").disabled = i >= sm.list.length - 1;
	sm.bar.querySelector(".mp-name").textContent = it ? "Track " + it.number : "";
	sm.bar.querySelector(".mp-t").textContent = it ? clock(p) + " / " + clock(it.secs) : "";
	const pos = sm.bar.querySelector(".mp-pos");
	if (document.activeElement !== pos) pos.value = it ? Math.round(p / it.secs * 1000) : 0;
	sm.rows.forEach((r, k) => {
		const on = k === sm.index && (sm.playing || sm.cursor > 0);
		r.classList.toggle("on", on);
		r.style.setProperty("--p", on ? Math.min(100, p / sm.list[k].secs * 100).toFixed(1) + "%" : "0%");
		const b = r.querySelector(".s-play");
		b.textContent = k === sm.index && sm.playing ? "❚❚" : "▶";
		b.title = k === sm.index && sm.playing ? "Pause." : "Play this track.";
	});
}
function smToggle(i) {
	if (i === sm.index && sm.playing) smPause();
	else smPlay(i, i === sm.index ? sm.cursor : 0);
}
function smClear() {
	for (const s of sm.segs) { try { s.src.stop(); } catch (e) { /* not started */ } s.src.disconnect(); }
	sm.segs = [];
	clearTimeout(sm.endT);
	sm.endT = 0;
}
function smPos() {
	if (!sm.segs.length) return sm.cursor;
	const now = musicAudio().currentTime;
	const s = sm.segs.find((x) => x.start <= now && now < x.end);
	if (s) return s.pos + (now - s.start);
	return now < sm.segs[0].start ? sm.segs[0].pos : sm.cursor;
}
function smFill() {
	const td = sm.td;
	if (!td || !sm.playing) return;
	const ctx = musicAudio();
	while (sm.at < ctx.currentTime + AHEAD) {
		const frame = Math.floor(sm.cursor * RATE + 1e-6);
		let ci = -1;
		for (let i = td.chunks.length - 1; i >= 0; i--) if (td.starts[i] <= frame) { ci = frame < td.starts[i] + td.chunks[i].length ? i : -1; break; }
		if (ci < 0) {
			// its end: the next track once this one has played out
			if ((td.done || td.error) && !sm.endT) sm.endT = setTimeout(() => { sm.endT = 0; smSkip(1, true); }, (Math.max(sm.at, ctx.currentTime) - ctx.currentTime) * 1000);
			return;
		}
		if (sm.at < ctx.currentTime) sm.at = ctx.currentTime + 0.02;
		const buf = td.chunks[ci], cs = td.starts[ci] / RATE;
		const dur = cs + buf.duration - sm.cursor;
		if (dur <= 1e-5) { sm.cursor = cs + buf.duration; continue; }
		const src = ctx.createBufferSource();
		src.buffer = buf;
		src.connect(sm.out);
		src.start(sm.at, sm.cursor - cs, dur);
		sm.segs.push({ src, start: sm.at, end: sm.at + dur, pos: sm.cursor });
		sm.at += dur;
		sm.cursor += dur;
	}
}
function smPlay(index, pos) {
	const it = sm.list[index];
	if (!it) return;
	const ctx = musicAudio();
	if (music.playing) musicPause();
	smClear();
	if (!sm.out) { sm.out = ctx.createGain(); sm.out.connect(ctx.destination); }
	sm.out.gain.value = sm.vol;
	if (sm.index !== index || !sm.td) {
		if (sm.td) sm.td.closed = true;
		sm.index = index;
		sm.td = musicLoad(it);
	}
	sm.cursor = Math.max(0, Math.min(pos, it.secs));
	sm.at = ctx.currentTime + 0.05;
	sm.playing = true;
	if (ctx.state === "suspended") ctx.resume();
	smFill();
	clearInterval(sm.timer);
	sm.timer = setInterval(() => {
		if (!sm.playing) { clearInterval(sm.timer); return; }
		smFill();
		smDraw();
	}, 250);
	smDraw();
}
function smPause() {
	sm.cursor = smPos();
	smClear();
	sm.playing = false;
	clearInterval(sm.timer);
	smDraw();
}
function smSkip(by, ended) {
	const to = sm.index + by;
	if (to < 0) return smPlay(Math.max(0, sm.index), 0);
	if (to >= sm.list.length) {
		if (ended) { smPause(); sm.cursor = 0; smDraw(); }
		return;
	}
	if (sm.td) { sm.td.closed = true; sm.td = null; }
	if (sm.playing) smPlay(to, 0);
	else { sm.index = to; sm.cursor = 0; smDraw(); }
}
// The sheet closed or another game's drawn: it stops
function sheetStop() {
	smClear();
	if (sm.td) sm.td.closed = true;
	clearInterval(sm.timer);
	Object.assign(sm, { list: [], rows: [], index: -1, td: null, playing: false, cursor: 0, bar: null });
}

function fact(k, v, mono) {
	return h("tr", null, h("th", { text: k }), h("td", { class: mono ? "s-mono" : null }, v));
}
function sec(title, open, body, side) {
	return h("details", { class: "s-sec", open }, h("summary", null, title, side ? h("span", { class: "s-sa" }, side) : null), body);
}
function stars(n) {
	const f = Math.round(n / 4);
	return h("span", { class: "s-stars", title: "Score: " + n + " of 20" }, "★".repeat(f), h("i", { text: "★".repeat(5 - f) }));
}

// The SHA-1 of the game's file, worked out as the sheet opens; a big one
// only when asked, as it reads the whole file
function sha1Cell(card, path, bytes) {
	const td = h("span", { text: "Reading…" });
	const ask = sheet.ask;
	const read = () => {
		td.textContent = "Reading…";
		invoke("game_sha1", { card, path }).then((v) => { if (ask === sheet.ask) td.textContent = v; },
			(e) => { if (ask === sheet.ask) td.textContent = sentence(String(e)); });
	};
	if (bytes > 256e6) td.replaceChildren(h("button", { type: "button", class: "link", text: "Read it (" + size(bytes) + ")", onclick: read }));
	else read();
	return td;
}

function sheetDraw() {
	closeUpShut();
	sheetFree();
	const x = sheet.list[sheet.at];
	if (!x) return sheetClose();
	const t = typeOf(x), card = sheet.card;
	const head = h("div", { class: "s-head" },
		h("div", null,
			h("div", { class: "s-eyebrow" }, systemChip(x.tag, x), h("span", { class: "s-vchip", text: t.ext || "—" }),
				card ? null : h("label", { class: "s-copy", title: "Selected: copied to the card." },
					h("input", { type: "checkbox", id: "s-copy", checked: state.games.on.has(x.id),
						onchange: (e) => { tickAll([x.id], e.target.checked); render(); } }), "Copy to the card")),
			h("h2", { id: "sheet-name" }, card ? h("span", { class: "s-fav", id: "s-fav", hidden: true, title: "A favorite on the handheld." }, "★ ") : null, x.name)),
		h("div", { class: "s-navs" },
			h("button", { type: "button", class: "s-nav", title: "Previous game (←)", "aria-label": "Previous game", disabled: sheet.at === 0, onclick: () => sheetStep(-1) }, "‹"),
			h("span", { class: "s-pos", text: (sheet.at + 1).toLocaleString() + " of " + sheet.list.length.toLocaleString() }),
			h("button", { type: "button", class: "s-nav", title: "Next game (→)", "aria-label": "Next game", disabled: sheet.at >= sheet.list.length - 1, onclick: () => sheetStep(1) }, "›"),
			h("button", { type: "button", class: "s-nav s-close", title: "Close (Esc)", "aria-label": "Close", onclick: sheetClose }, "×")));
	const body = h("div", { class: "s-scroll" });
	$("sheet").replaceChildren(head, body);
	if (card) sheetCard(x, body); else sheetComputer(x, body, t);
}

// A computer's game: what it is, where, and what it takes on the card
function sheetComputer(x, body, t) {
	const s = savingOf(x);
	const facts = h("table", { class: "s-facts" },
		fact("Location", x.path, true),
		fact("Type", t.kind + (t.ext ? " · " + t.ext : "")),
		fact("Size", size(x.bytes) + (x.files > 1 ? " · " + plural(x.files, "file", "files") : "")),
		s ? fact("Compressed", "About " + size(s.bytes) + " as a ." + s.make + ", " + s.pct + "% less") : null,
		fact("On the card", x.card === "same" ? (x.card_as ? "Yes, as ." + x.card_as : "Yes, the same file") : x.card === "different" ? "A different file of this name" : "Not yet"),
		willTake(x, s),
		checkFact(null, x.path, t.ext),
		fact("SHA-1", sha1Cell(null, x.path, x.bytes), true));
	const files = x.disc_names && x.disc_names.length ? x.disc_names : [x.path.split(/[\\/]/).pop()];
	const m = x.media || {}, scan = state.games.scan.id;
	const open = (title, bytes, video) => (url) => closeUpOpen({ title, bytes, url, video });
	const left = h("div", { class: "s-left" },
		h("div", { class: "s-pics" },
			picBox("Box art", m.covers, false, () => bytesUrl("scan_media", { scan, id: x.id, video: false }, "image/png"), open("Box art", m.covers, false)),
			picBox("Video", m.videos, true, () => bytesUrl("scan_media", { scan, id: x.id, video: true }, "video/mp4"), open("Video", m.videos, true))));
	headActs(sheetActs(null, x.path, t.ext));
	// Details, from its folder's gamelist.xml, as the handheld will import them
	const det = h("div", null, h("p", { class: "s-note", text: m.entry ? "Reading…" : "No details: no gamelist.xml entry names it." }));
	const ask = sheet.ask;
	if (m.entry) invoke("scan_details", { scan, id: x.id }).then((d) => {
		if (ask !== sheet.ask) return;
		det.replaceChildren(...(d ? [h("table", { class: "s-facts" },
			d.title ? fact("Name in gamelist.xml", d.title) : null, d.year ? fact("Year", d.year) : null, d.developer ? fact("Developer", d.developer) : null,
			d.publisher ? fact("Publisher", d.publisher) : null, d.genres ? fact("Genre", d.genres) : null, d.players ? fact("Players", d.players) : null,
			d.score != null ? fact("Score", stars(d.score)) : null),
			d.synopsis ? h("p", { class: "s-text", text: d.synopsis }) : null,
			h("p", { class: "s-note", text: "From gamelist.xml. The handheld shows them once the game is on the card." })]
			: [h("p", { class: "s-note", text: "Its gamelist.xml entry has no details." })]));
	}, () => det.replaceChildren(h("p", { class: "s-note", text: "The details couldn't be read." })));
	body.append(h("div", { class: "s-top" }, left, h("div", { class: "s-right" }, sec("Details", true, det), facts)));
	sheetMusic(body, null, x.path, t.ext);
	body.append(sec("Files (" + files.length + ")", false, h("table", { class: "s-parts" },
			h("tr", null, h("th", { text: "Name" })), files.map((n) => h("tr", null, h("td", { class: "s-mono", text: n }))))));
}

// " with its box art, video and saves": what of those there is, or nothing
function withIts(parts) {
	const p = parts.filter(Boolean);
	return p.length ? " with its " + (p.length > 1 ? p.slice(0, -1).join(", ") + " and " + p[p.length - 1] : p[0]) : "";
}

// What it takes on the card, as it'll be copied: the game (compressed, if
// it's to be), and the box art and video switched on
function willTake(x, s) {
	const w = state.games.media, m = x.media || {};
	const game = s ? s.bytes : x.bytes;
	const art = w.covers ? m.covers || 0 : 0, vid = w.videos ? m.videos || 0 : 0;
	return fact("Will take", (s ? "About " : "") + size(game + art + vid) + withIts([art && "box art", vid && "video"]));
}

// A card's game: what the handheld keeps of it, read from the card
function sheetCard(x, body) {
	const ask = sheet.ask;
	body.append(h("p", { class: "s-note", text: "Reading the card…" }));
	invoke("card_game_info", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, name: x.name, own: !!x.own }).then(
		(info) => { if (ask === sheet.ask) sheetCardInfo(x, body, info); },
		(e) => { if (ask === sheet.ask) body.replaceChildren(h("p", { class: "s-note", text: sentence(String(e)) })); });
}

// A card game's box art and video. Box art: downloaded, or a picture chosen
// on this computer, put where the handheld looks first; a video chosen, put
// in ZyperOS's own .media as it is. Each there: a click for its close-up,
// where it's changed or deleted (only ZyperOS's own .media one, as the
// handheld's Delete Game deletes it). Each missing: its links in its box
function sheetCardPics(x, info, cardId) {
	const ask = sheet.ask, where = isMac ? "Mac" : "computer", media = "Roms/" + x.folder + "/.media/" + x.name;
	const ownArt = info.art_at === media + ".png", ownVid = info.video_at === media + ".mp4";
	const said = h("p", { class: "s-said", role: "status" });
	const at = { card: cardId, tag: x.tag, folder: x.folder, file: x.file, name: x.name };
	// a change: said where it was asked for, the sheet drawn again once done
	const run = (out, busy, job, done) => {
		out.className = "s-said" + (out === said ? "" : " cu-said");
		out.textContent = busy;
		return job().then(() => { state.games.cardAsk++; render(); if (ask !== sheet.ask) return; closeUpShut(); sheet.said = done; sheetDraw(); },
			(e) => { if (ask !== sheet.ask) return; out.className = "s-said bad" + (out === said ? "" : " cu-said"); out.textContent = sentence(String(e)); });
	};
	const artDownload = (out) => run(out, "Downloading…", () => invoke("card_art_put", { ...at, download: true }), "Box art downloaded.");
	const artFile = async (out) => {
		const p = await invoke("pick_art_file").catch((e) => { out.className = "s-said bad"; out.textContent = sentence(String(e)); });
		if (p) return run(out, "Copying to the card…", () => invoke("card_art_put", { ...at, download: false }), "Box art added.");
		closeUp.el?.querySelectorAll("button").forEach((b) => { b.disabled = false; });
	};
	const artDelete = (out) => run(out, "Deleting…", () => invoke("card_art_remove", { card: cardId, folder: x.folder, name: x.name }), "Box art deleted.");
	const vidFile = async (out) => {
		const p = await invoke("pick_video_file").catch((e) => { out.className = "s-said bad"; out.textContent = sentence(String(e)); });
		if (p) return run(out, "Copying to the card…", () => invoke("card_video_put", { card: cardId, folder: x.folder, name: x.name }), "Video added.");
		closeUp.el?.querySelectorAll("button").forEach((b) => { b.disabled = false; });
	};
	const vidDelete = (out) => run(out, "Deleting…", () => invoke("card_video_remove", { card: cardId, folder: x.folder, name: x.name }), "Video deleted.");
	const theirs = (what) => "This " + what + " came with the shelf's gamelist.xml. Only ZyperOS's own can be deleted here.";
	// a missing one's links: off while one runs, on again if it changed nothing
	const link = (text, title, job) => h("button", { type: "button", class: "link", text, title, onclick: (e) => {
		const box = e.currentTarget.parentElement, all = (on) => box.querySelectorAll("button").forEach((b) => { b.disabled = !on; });
		all(false);
		Promise.resolve(job(said)).then(() => all(true));
	} });
	const load = (video) => () => bytesUrl("card_media", { card: cardId, folder: x.folder, file: x.file, name: x.name, video }, video ? "video/mp4" : "image/png");
	const art = picBox("Box art", info.art, false, load(false),
		(url) => closeUpOpen({ title: "Box art", bytes: info.art, where: info.art_at, url, video: false,
			acts: [["Download again", artDownload], ["Choose a file…", artFile], ownArt ? ["Delete", artDelete, true, "Delete this box art from the card?"] : null],
			note: ownArt ? "" : theirs("box art") }),
		[link("Download", "Download box art from the free box art library and put it on the card.", artDownload),
			link("Choose a file…", "Choose a PNG or JPEG on this " + where + " and put it on the card.", artFile)]);
	const vid = picBox("Video", info.video, true, load(true),
		(url) => closeUpOpen({ title: "Video", bytes: info.video, where: info.video_at, url, video: true,
			acts: [["Choose a file…", vidFile], ownVid ? ["Delete", vidDelete, true, "Delete this video from the card?"] : null],
			note: ownVid ? "" : theirs("video") }),
		[link("Choose a file…", "Choose an MP4 on this " + where + " and put it on the card.", vidFile)]);
	return h("div", { class: "s-pics" }, art, vid, said);
}

function sheetCardInfo(x, body, info) {
	const cardId = gamesCard().id, t = typeOf(x), r = info.record, d = r && r.details, shelf = SHELF_NAME[x.tag] || x.tag;
	$("s-fav").hidden = !(r && r.favorite);
	// Pictures: box art and video, from the card; the game's icons in the head
	const left = h("div", { class: "s-left" }, sheetCardPics(x, info, cardId));
	headActs(sheetActs(cardId, x.path, t.ext, x, info));
	// Details, as the handheld downloaded or imported them
	const region = (x.name.match(/\(((?:USA|Japan|Europe|World|Asia|Korea|Brazil|Germany|France|Spain|Italy)[^)]*)\)/) || [])[1];
	const detail = d ? [h("table", { class: "s-facts" },
		d.year ? fact("Year", d.year) : null, d.developer ? fact("Developer", d.developer) : null, d.publisher ? fact("Publisher", d.publisher) : null,
		d.genres ? fact("Genre", d.genres) : null, d.players ? fact("Players", d.players) : null, region ? fact("Region", region) : null,
		d.score != null ? fact("Score", stars(d.score)) : null, d.esrb ? fact("Rating", d.esrb) : null,
		d.es ? fact("Name in gamelist.xml", d.es) : null, d.scraped ? fact("Downloaded", dateText(d.scraped)) : null),
		d.synopsis ? h("p", { class: "s-text", text: d.synopsis }) : null]
		: [h("p", { class: "s-note", text: r ? "No details yet." : "The card has no library yet: the handheld makes it at its first start." })];
	if (r && r.ss_miss) detail.push(h("p", { class: "s-note", text: "Not found by the handheld's scraper, " + dateText(r.ss_miss) + "." }));
	// What it takes on the card: its files, pictures, list and saves
	const savesBytes = info.saves.reduce((n, v) => n + v.bytes, 0);
	const filesBytes = info.files.reduce((n, f) => n + (f.bytes || 0), 0);
	const all = filesBytes + (info.art || 0) + (info.video || 0) + (info.set_bytes || 0) + (info.pack_bytes || 0) + savesBytes;
	const facts = h("table", { class: "s-facts" },
		fact("Location", x.folder + "/" + x.file, true),
		fact("Type", t.kind + (t.ext ? " · " + t.ext : "")),
		fact("Size", size(filesBytes) + (info.files.length > 1 ? " · " + plural(info.files.length, "file", "files") : "")),
		fact("Added", dateText(x.added)),
		fact("On the card", size(all) + withIts([info.art && "box art", info.video && "video", info.set_bytes && "achievements", info.saves.length && "saves"])),
		checkFact(cardId, x.path, t.ext),
		fact("SHA-1", sha1Cell(cardId, x.path, x.bytes), true));
	const hist = detHist(x), detSec = sec("Details", true, detail, r && d ? [
		hist.length ? h("button", { type: "button", class: "link", text: "Undo", title: "Put back the details as they were before your last change.", onclick: (e) => { e.preventDefault(); detWrite(x, hist[hist.length - 1], "Undone.", () => hist.pop()); } }) : null,
		h("button", { type: "button", class: "link", text: "Edit", onclick: (e) => { e.preventDefault(); detEdit(x, d, detSec); } })] : null);
	body.replaceChildren(h("div", { class: "s-top" }, left, h("div", { class: "s-right" }, sheetProb(x), detSec, facts)));
	// On the handheld: its own settings, or its shelf's, changed as its rows change them
	if (r) body.append(...sheetHand(x, info));
	sheetMusic(body, cardId, x.path, t.ext);
	// Its files, then what goes with it
	const rows = info.files.map((f) => [f === info.files[0] ? "Game" : "", f.name, f.bytes]);
	// (from the shelf's folder: its own .media, or a scraped list's folder)
	const inShelf = (at) => at.replace(/^Roms\/[^/]+\//, "");
	if (info.art) rows.push(["Box art", inShelf(info.art_at), info.art]);
	if (info.video) rows.push(["Video", inShelf(info.video_at), info.video]);
	if (info.set_bytes) rows.push(["Achievements", ".cheevos/" + x.name + ".set", info.set_bytes]);
	if (info.pack_bytes) rows.push(["Badges", ".cheevos/badges/" + x.name + ".pack", info.pack_bytes]);
	body.append(sec("Files (" + rows.length + ")", false, h("table", { class: "s-parts" },
		h("tr", null, h("th"), h("th", { text: "Name" }), h("th", { text: "Size" })),
		rows.map(([w, n, b]) => h("tr", { class: b == null ? "bad" : null }, h("td", { text: w }), h("td", { class: "s-mono", text: n }), h("td", { class: "num", text: b == null ? "Missing" : size(b) }))))));
	body.append(sec("Saves (" + info.saves.length + ")", false, info.saves.length
		? h("table", { class: "s-parts" }, h("tr", null, h("th", { text: "Name" }), h("th", { text: "Kind" }), h("th", { text: "Date" }), h("th", { text: "Size" })),
			info.saves.map((v) => h("tr", null, h("td", { class: "s-mono", text: v.path.split("/").pop() }),
				h("td", { text: SLOT_NAME[v.kind] || "Save state " + v.kind }), h("td", { text: dateText(v.modified) }), h("td", { class: "num", text: size(v.bytes) }))))
		: h("p", { class: "s-note", text: "No saves." })));
}

// The details' undo list, for this run of the installer, by card and game
const DET_HIST = new Map();
function detHist(x) {
	const k = gamesCard().id + "\n" + x.folder + "\n" + x.file;
	if (!DET_HIST.has(k)) DET_HIST.set(k, []);
	return DET_HIST.get(k);
}
const DET_FIELDS = [["year", "Year", 7], ["developer", "Developer", 95], ["publisher", "Publisher", 95], ["genres", "Genre", 127], ["players", "Players", 7]];
const detOf = (d) => ({ year: d.year, publisher: d.publisher, developer: d.developer, players: d.players, genres: d.genres, synopsis: d.synopsis, es: d.es || null });

// The details written to the card, then the sheet read again
function detWrite(x, details, said, done) {
	const ask = sheet.ask;
	invoke("card_details", { card: gamesCard().id, folder: x.folder, file: x.file, details }).then(() => {
		if (done) done();
		if (ask !== sheet.ask) return;
		sheet.said = said;
		sheetDraw();
	}, (e) => {
		if (ask !== sheet.ask) return;
		const m = $("s-det-said");
		if (m) {
			m.className = "s-said bad";
			m.textContent = sentence(String(e));
			m.closest(".s-edit").querySelectorAll("input, textarea, button").forEach((el) => { el.disabled = false; });
		}
		else { sheet.said = sentence(String(e)); sheetDraw(); }
	});
}

// Edit: the details as fields, saved to the card's library
function detEdit(x, d, secEl) {
	const ins = DET_FIELDS.map(([k, label, max]) => [k, h("input", { type: "text", class: "s-name", value: d[k] || "", maxlength: max, "aria-label": label, spellcheck: "false" })]);
	const text = h("textarea", { class: "s-name s-syn", rows: 5, maxlength: 4095, "aria-label": "Description" });
	text.value = d.synopsis || "";
	const back = () => sheetDraw();
	const save = () => {
		const now = detOf(d), want = { ...Object.fromEntries(ins.map(([k, el]) => [k, el.value.trim()])), synopsis: text.value.trim(), es: null };
		if (DET_FIELDS.every(([k]) => want[k] === (now[k] || "")) && want.synopsis === (now.synopsis || "")) return back();
		form.querySelectorAll("input, textarea, button").forEach((e) => { e.disabled = true; });
		detWrite(x, want, "Details saved.", () => detHist(x).push(now));
	};
	const form = h("div", { class: "s-ask s-edit" },
		h("table", { class: "s-facts" }, ins.map(([k, el]) => fact(DET_FIELDS.find((f) => f[0] === k)[1], el)), fact("Description", text)),
		d.es ? h("p", { class: "s-note", text: "Once saved, gamelist.xml no longer updates these." }) : null,
		h("p", null, h("button", { type: "button", class: "link", text: "Save", onclick: save }), " ", h("button", { type: "button", class: "link", text: "Cancel", onclick: back }), " ",
			h("span", { class: "s-said", id: "s-det-said", role: "status" })));
	form.addEventListener("keydown", (e) => {
		if (e.key === "Escape") { e.preventDefault(); back(); }
		else if (e.key === "Enter" && e.target.tagName === "INPUT") { e.preventDefault(); save(); }
	});
	secEl.open = true;
	secEl.querySelector(".s-sa").hidden = true;
	[...secEl.children].slice(1).forEach((c) => c.remove());
	secEl.append(form);
	ins[0][1].focus();
}

const RUMBLE = { off: "Off", low: "Low", medium: "Medium", full: "Full" };
const PAK = { memory: "Controller Pak", rumble: "Rumble Pak" };

// The game's settings on the handheld and its play history, as sections
// that read the card again after each change
function sheetHand(x, info) {
	const r = info.record, hd = info.hand, shelf = SHELF_NAME[x.tag] || x.tag, ask = sheet.ask;
	const said = h("p", { class: "s-said", role: "status" });
	const parts = [];
	const again = () => invoke("card_game_info", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, name: x.name, own: !!x.own }).then((i) => {
		if (ask !== sheet.ask) return;
		const open = parts.map((p) => p.open);
		const fresh = sheetHand(x, i);
		fresh.forEach((p, k) => { if (p.tagName === "DETAILS" && open[k] != null) p.open = open[k]; });
		parts[0].before(...fresh);
		parts.forEach((p) => p.remove());
		$("s-fav").hidden = !(i.record && i.record.favorite);
		return fresh;
	});
	const set = (change, value, done) => {
		parts[0].querySelectorAll("select, input, button").forEach((e) => { e.disabled = true; });
		invoke("card_set", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, change: value === undefined ? { what: change } : { what: change, value } })
			.then(() => again().then((f) => { if (f && done) (f[0].querySelector(".s-said") || {}).textContent = done; }), (e) => {
				if (ask !== sheet.ask) return;
				again().then((f) => { const m = f && f[0].querySelector(".s-said"); if (m) { m.className = "s-said bad"; m.textContent = sentence(String(e)); } });
			});
	};
	const select = (label, value, opts, change) => h("select", { "aria-label": label, onchange: (e) => set(change, e.target.value) },
		opts.map(([v, t]) => h("option", { value: v, text: t, selected: v === value })));
	const link = (text, onclick, warn) => h("button", { type: "button", class: "link" + (warn ? " warn" : ""), text, onclick });
	// The name the shelf shows, the file keeping its own (db_user_title)
	const title = (name, done) => {
		parts[0].querySelectorAll("select, input, button").forEach((e) => { e.disabled = true; });
		invoke("card_title", { card: gamesCard().id, tag: x.tag, folder: x.folder, file: x.file, name }).then(() => { state.games.cardAsk++; render(); return again(); },
			(e) => { e = String(e); return again().then((f) => { const m = f && f[0].querySelector(".s-said"); if (m) { m.className = "s-said bad"; m.textContent = sentence(e); } }); })
			.then((f) => { if (f && !f[0].querySelector(".s-said.bad")) f[0].querySelector(".s-said").textContent = done; });
	};
	const nameLink = (text) => {
		const b = link(text, () => {
			const input = h("input", { type: "text", class: "s-name", value: r.user_title || x.name, maxlength: 255, "aria-label": "Name" });
			const save = () => title(input.value, input.value.trim() ? "Name saved." : "The shelf shows the file's name again.");
			input.addEventListener("keydown", (e) => { if (e.key === "Enter") { e.preventDefault(); save(); } else if (e.key === "Escape") { e.stopPropagation(); again(); } });
			// (an .s-ask: Esc is this edit's Cancel, not the sheet's close)
			b.closest("td").replaceChildren(h("span", { class: "s-ask" }, input, " ", link("Save", save), " ", link("Cancel", () => again())));
			input.select();
		});
		b.title = "Type the name the shelf shows. The file keeps its name.";
		return b;
	};
	const cores = hd.cores.length > 1 ? select("Core", hd.core_differs ? "differs" : hd.core || "",
		[...(hd.core_differs ? [["differs", "Differs by handheld"]] : []), ...hd.cores.map((c) => [c, c ? c : "Shelf's choice (" + hd.shelf_core + ")"])], "core") : null;
	const rows = h("table", { class: "s-facts s-hand" },
		fact("Favorite", h("label", null, h("input", { type: "checkbox", checked: r.favorite, onchange: (e) => set("favorite", e.target.checked) }), " Show on Favorites")),
		fact("Core", cores || (hd.core || hd.shelf_core || "—")),
		fact("Name", r.user_title ? h("span", null, r.user_title + " ", nameLink("Edit"), " ", link("Use the file's", () => title("", "The shelf shows the file's name again.")))
			: h("span", null, "The file's ", nameLink("Give it a name"))),
		fact("Buttons", r.own_buttons ? h("span", null, "Its own ", link("Use " + shelf + "'s", () => set("reset_buttons", undefined, "Its buttons are " + shelf + "'s again."))) : "Same as " + shelf),
		fact("Rumble", select("Rumble", r.rumble || "", [["", "Same as " + shelf], ...Object.entries(RUMBLE)], "rumble")),
		x.tag === "N64" ? fact("Pak", select("Pak", r.pak || "", [["", "Same as " + shelf], ...Object.entries(PAK)], "pak")) : null);
	const note = hd.no_handheld ? h("p", { class: "s-note", text: "No handheld has started from this card yet: Core can't be saved." }) : null;
	// Play history, then Achievements: what the handheld keeps of its play
	const hist = h("div", { class: "s-hist" });
	const ss = r.sessions;
	if (ss.length) {
		const total = ss.reduce((n, v) => n + v.seconds, 0), by = ss.slice().sort((a, b) => a.start - b.start);
		const table = h("table", { class: "s-facts" },
			fact("Times played", ss.length.toLocaleString()),
			fact("Play time", minutes(total) + " · about " + minutes(total / ss.length) + " a time"),
			fact("First played", dateText(by[0].start)),
			fact("Last played", dateText(by[by.length - 1].start)),
			fact("Recent", by.slice(-5).reverse().map((v) => dateText(v.start, false) + ", " + minutes(v.seconds)).join(" · ")));
		const clear = link("Clear", () => {
			const row = h("p", { class: "s-ask" }, "Clear the play history of " + x.name + "? ",
				link("Clear", () => { row.querySelectorAll("button").forEach((b) => { b.disabled = true; }); set("clear_plays", undefined, "Play history cleared."); }, true), " ",
				link("Cancel", () => row.remove()));
			hist.querySelector(".s-ask")?.remove();
			hist.append(row);
		}, true);
		hist.append(h("div", { class: "s-hist-h" }, "Play history", h("span", { class: "s-sa" }, clear)), table);
	} else hist.append(h("div", { class: "s-hist-h" }, "Play history"), h("p", { class: "s-note", text: "Never played." }));
	parts.push(sec("On the handheld", false, h("div", null, rows, note, said, hist, sheetAch(x, info))));
	return parts;
}

// Achievements, from the card's list and what the library says is earned
function sheetAch(x, info) {
	if (!(info.set && info.set.achievements.length)) return null;
	const list = info.set.achievements, got = list.filter((a) => a.earned).length;
	const shown = h("div", { hidden: true });
	const toggle = h("button", { type: "button", class: "link", text: "Show", onclick: () => {
		shown.hidden = !shown.hidden;
		toggle.textContent = shown.hidden ? "Show" : "Close";
		if (!shown.hidden && !shown.childElementCount) shown.append(achList(x, list, gamesCard().id));
	} });
	return h("div", { class: "s-hist" },
		h("div", { class: "s-ach-h" }, "Achievements: " + got + " of " + list.length + " earned", h("span", { class: "s-sa" }, toggle)),
		h("div", { class: "s-ach-bar" }, h("i", { style: "width:" + Math.round(got / list.length * 100) + "%" })), shown);
}

// The list of achievements, their badges read from the card as shown
function achList(x, list, cardId) {
	const grid = h("div", { class: "s-ach-list" });
	for (const a of list) {
		const img = h("img", { class: "s-badge", alt: "" });
		if (a.badge) bytesUrl("card_badge", { card: cardId, folder: x.folder, name: x.name, badge: a.badge }, "image/png").then((u) => { img.src = u; }, () => {});
		grid.append(h("div", { class: "s-ach" + (a.earned ? "" : " locked"), title: a.description },
			img, h("div", null, h("b", { text: a.title }), a.description),
			h("em", null, String(a.points), a.earned ? h("small", { text: "Earned" }) : null)));
	}
	return h("div", null, h("p", { class: "s-note", text: "From the card: .cheevos/" + x.name + ".set. A badge missing from the card shows blank." }), grid);
}

$("sheet-veil").addEventListener("click", (e) => { if (e.target.id === "sheet-veil") sheetClose(); });
// Opening it: a row's ⓘ, a double-click on a row, or Return on the
// highlighted one
for (const [body, card] of [["gt-body", false], ["ct-body", true]]) {
	$(body).addEventListener("click", (e) => {
		const b = e.target.closest("[data-info]");
		if (!b) return;
		e.stopPropagation();
		openSheetFor(card, +b.dataset.info);
	}, true);
	$(body).addEventListener("dblclick", (e) => {
		const r = e.target.closest(card ? "[data-cid]" : "[data-id]");
		if (!r || e.target.closest("input, label, button")) return;
		openSheetFor(card, +(card ? r.dataset.cid : r.dataset.id));
	});
}
// Return on the table, or ⌘I anywhere on Add Files, opens the highlighted
// game's (the one the arrows and clicks last chose); nothing with several
// highlighted, as the right-click menu has no Info… then
function sheetKey(e) {
	const card = state.games.view === "card";
	if ((card ? state.games.cardSel : state.games.sel).size > 1) return false;
	const id = card ? (cardShown().find((x) => ckey(x) === state.games.cardAnchor) || {}).id : state.games.anchor;
	if (id == null) return false;
	e.preventDefault();
	openSheetFor(card, id);
	return true;
}
for (const body of ["gt-body", "ct-body"]) $(body).addEventListener("keydown", (e) => {
	if (e.key === "Enter" && !e.target.closest("input, button")) sheetKey(e);
});
document.addEventListener("keydown", (e) => {
	if (state.step !== "games" || !$("sheet-veil").hidden || !(e.metaKey || e.ctrlKey) || e.key.toLowerCase() !== "i") return;
	if (e.target.closest && e.target.closest("input[type=search], input[type=text], textarea")) return;
	sheetKey(e);
});
document.addEventListener("keydown", (e) => {
	if ($("sheet-veil").hidden) return;
	// A close-up over it: Esc leaves its full screen, then it; the sheet's
	// keys wait
	if (closeUp.el) {
		if (e.key !== "Escape") return;
		e.preventDefault();
		e.stopPropagation();
		if (closeUp.full) { closeUp.full.remove(); closeUp.full = null; } else closeUpShut();
		return;
	}
	// (Esc in a rename's name is that rename's Cancel)
	const pane = $("sheet").querySelector(".s-pane");
	if (e.key === " " && !pane && sm.list.length && !(e.target.closest && e.target.closest("input, select, textarea, button, video, summary"))) {
		e.preventDefault();
		smToggle(Math.max(0, sm.index));
		return;
	}
	if (e.key === "Escape" && pane) { e.preventDefault(); e.stopPropagation(); paneEsc(pane); }
	else if (pane) return;
	else if (e.key === "Escape" && !(e.target.closest && e.target.closest(".s-ask"))) { e.preventDefault(); e.stopPropagation(); sheetClose(); }
	else if ((e.key === "ArrowLeft" || e.key === "ArrowRight") && !(e.target.closest && e.target.closest("input, select, textarea, video"))) {
		e.preventDefault();
		sheetStep(e.key === "ArrowLeft" ? -1 : 1);
	}
}, true);

// The EmulationStation lists over the games selected (games.rs's media): how
// many lists, how many games have media, and the covers' and videos' bytes;
// a list whose every game is selected brings all its media (esmedia.rs)
function mediaOf() {
	const scan = state.games.scan;
	const out = { lists: 0, games: 0, entries: 0, covers: 0, videos: 0 };
	if (!scan || !scan.lists) return out;
	const on = picked().filter((x) => x.game.card !== "same" && x.game.media);
	const by = new Map();
	for (const x of on) {
		const li = x.game.media.list;
		if (!by.has(li)) by.set(li, []);
		by.get(li).push(x.game);
	}
	for (const [li, games] of by) {
		const all = scan.games.filter((x) => x.media && x.media.list === li).length;
		out.lists++;
		out.games += games.length;
		if (games.length === all) {
			const l = scan.lists[li];
			out.entries += l.entries;
			out.covers += l.covers;
			out.videos += l.videos;
		} else {
			out.entries += games.filter((x) => x.media.entry).length;
			out.covers += games.reduce((n, x) => n + x.media.covers, 0);
			out.videos += games.reduce((n, x) => n + x.media.videos, 0);
		}
	}
	return out;
}

// What the media step asks the job for (esmedia.rs's Bring)
function mediaPick() {
	const w = state.games.media;
	return { details: w.details, covers: w.covers, videos: w.videos,
		coverLevel: w.coverShrink ? w.coverLevel : null,
		videoLevel: w.videoShrink && state.games.encoder ? w.videoLevel : null };
}

// What the media step brings, in bytes, for the space bar
function mediaBytes() {
	const w = state.games.media, m = mediaOf();
	return (w.covers ? m.covers : 0) + (w.videos ? m.videos : 0);
}

// Each level's words (shrink.rs's CoverLevel, VideoLevel): a cover shrunk
// to the 512 ZyperOS draws it at, at most (src/artshrink.c); a video fitted
// inside its box at its own shape, 30 frames a second at most
const COVER_LEVELS = {
	lossless: "Shrunk to the size ZyperOS draws a cover at, 512 on its longest edge, every color kept.",
	sharp: "Shrunk to the size ZyperOS draws it at, 256 colors at high quality. A JPEG at 88.",
	balanced: "Shrunk to the size ZyperOS draws it at, 256 colors, as pngquant's quality 40–60. On a handheld's screen you can't tell them apart.",
	smallest: "Shrunk to the size ZyperOS draws it at, the fewest colors pngquant's quality 20–45 allows: some banding in skies.",
};
// (box, video kbit/s, sound kbit/s): shrink.rs's VideoLevel::how
// The same, in a line under the pane's switches
// (all drawn at the size ZyperOS shows a cover, 512 on its longest edge)
const COVER_SHORT = { lossless: "512 px, every color", sharp: "512 px, 256 colors", balanced: "512 px, 256 colors", smallest: "512 px, fewest colors" };
const VIDEO_LEVELS = { light: ["640×480", 1500, 128], balanced: ["640×480", 900, 96], small: ["480×360", 500, 96], smallest: ["320×240", 300, 96] };

function renderMedia() {
	const w = state.games.media, m = mediaOf();
	const g = state.games;
	// From the start, and with no game folder: what to bring is chosen
	// before the look, which reads only what's switched on
	$("media-pane").hidden = false;
	renderFolds();
	renderMediaLooking();
	const looked = mediaLooked();
	if (g.encoder === undefined) {
		// none until it answers; one that can't answer has none to offer
		g.encoder = null;
		invoke("video_encoder").then((e) => { g.encoder = e; renderMedia(); }, () => {});
	}
	const enc = g.encoder;
	// Before a look, or one that didn't read it: nothing to say yet
	const known = (k) => g.scan && picked().length && looked[k] && w[k];
	// Found: how many of the selected games have each, its size in its hover
	const sel = picked().filter((x) => x.game.card !== "same" && x.game.media).map((x) => x.game.media);
	const n = { details: sel.filter((d) => d.entry).length, covers: sel.filter((d) => d.covers).length, videos: sel.filter((d) => d.videos).length };
	const what = {
		details: !known("details") ? "" : String(n.details),
		covers: !known("covers") ? "" : String(n.covers),
		videos: !known("videos") ? "" : String(n.videos),
	};
	const whatTip = {
		details: !known("details") ? "" : m.lists ? "From " + plural(m.lists, "game list", "game lists") + "." : "No game lists found.",
		covers: !known("covers") ? "" : m.covers ? size(m.covers) + " of box art." : "None found.",
		videos: !known("videos") ? "" : m.videos ? size(m.videos) + " of videos." : "None found.",
	};
	for (const b of document.querySelectorAll("#media-pane [data-media]")) {
		const k = b.dataset.media;
		// (one read and not there can't be brought; else it can be chosen)
		const has = !known(k) || (k === "details" ? !!m.lists : !!m[k]);
		b.disabled = !has;
		b.setAttribute("aria-checked", has && w[k]);
		b.closest(".media-row").classList.toggle("off", !has || !w[k]);
		const wh = b.closest(".media-row").querySelector("[data-what]");
		wh.textContent = what[k];
		wh.title = whatTip[k];
	}
	$("media-pane").querySelector("[data-media=details]").title = "Merged into the card's own game list, paths fixed for games compressed to .chd or .hive.";
	const cl = $("cover-level");
	cl.hidden = false;
	cl.disabled = !w.covers;
	cl.value = w.coverShrink ? w.coverLevel : "";
	cl.title = w.coverShrink ? COVER_LEVELS[w.coverLevel] : "As they are in the games' folders.";
	const vl = $("video-level");
	vl.hidden = false;
	vl.disabled = !w.videos;
	for (const o of vl.options) if (o.value) o.disabled = !enc;
	vl.value = enc && w.videoShrink ? w.videoLevel : "";
	const [box, vbr, abr] = VIDEO_LEVELS[w.videoLevel];
	vl.title = !enc ? "Making them smaller needs ffmpeg, and it isn't installed." : !w.videoShrink ? "As they are in the games' folders."
		: "H.264 at 30 frames a second, fitted inside " + box + " the way each is shaped, never stretched or padded."
		+ (enc === "AVFoundation" ? " About " + Math.round((vbr + abr) * 60 / 8 / 100) / 10 + " MB a minute, by the Mac's own encoder." : " By ffmpeg.");
	const say = [];
	if (w.covers && w.coverShrink) say.push("box art " + COVER_SHORT[w.coverLevel]);
	if (w.videos && enc && w.videoShrink) say.push("videos " + box + ", " + Math.round((vbr + abr) * 60 / 8 / 100) / 10 + " MB a minute");
	$("media-level-what").textContent = say.length ? "Smaller: " + say.join(" · ") : "";
	$("media-note").textContent = w.videos && enc === null ? "Videos stay Original: making them smaller needs ffmpeg." : "";
	renderDl();
	$("media-head").title = "Manuals and screenshots stay behind: ZyperOS shows neither. Each cover and video made smaller is kept, so a second card takes them from there.";
}

// The games selected against the card's free room, and what compressing
// saves of it
function renderSpace() {
	const g = state.games;
	const card = selected();
	const on = picked().filter((x) => x.game.card !== "same");
	const need = on.reduce((n, x) => n + x.bytes, 0) + mediaBytes() + extrasBytes();
	const saved = on.reduce((n, x) => n + Math.max(0, x.game.bytes - x.bytes), 0);
	const box = $("gt-free");
	// A card about to be erased: the room ZyperOS will leave for games
	const room = gamesFirst() && card ? gamesRoom(card) : null;
	renderSpace.over = false;
	box.hidden = $("gt-tools").hidden || !card || (room ? false : card.free_bytes == null);
	renderDelete();
	renderProbs();
	if (box.hidden) return renderCardNote();
	const total = card.size_bytes, free = room ? room.bytes : card.free_bytes, used = total - free;
	const pct = (n) => Math.max(0, Math.min(100, n / total * 100)) + "%";
	const bar = h("span", { class: "free-bar" }, h("i", { style: "width:" + pct(used) }));
	let text, tip;
	if (g.view === "card") {
		const sel = cardPicked(), frees = sel.reduce((t, x) => t + x.bytes + (x.art || 0) + (x.video || 0), 0);
		text = sel.length ? size(free) + " free · deleting " + sel.length.toLocaleString() + " frees " + size(frees) : size(free) + " free of " + size(total);
		tip = "Space on the card. Deleting the selected games frees their files, box art, videos and saves.";
	} else {
		renderSpace.over = need > free;
		bar.append(h("i", { class: "need", style: "left:" + pct(used) + ";width:" + pct(Math.min(need, free)) }));
		const of = room ? (room.exact ? "" : "about ") + size(free) + " for games" : size(free) + " free";
		text = renderSpace.over ? "Needs " + size(need) + ", " + of : of + " · selected need " + size(need);
		tip = (room ? "The room ZyperOS leaves for games on the card" : "Space on the card") + ", and what the selected games take, compressed where they will be"
			+ (saved > 0 ? ". Compressing saves about " + size(saved) : "") + ".";
	}
	box.classList.toggle("over", renderSpace.over);
	box.replaceChildren(bar, text);
	box.title = tip;
	renderCardNote();
}

// The room for games ZyperOS leaves on `card` once erased ({bytes, exact}):
// worked out from the image the write takes once it is here (games_room),
// and till then about the card's size less the last image seen for this
// handheld; asked once for each card, image and size
function gamesRoom(card) {
	const g = state.games;
	const image = state.source === "file" && state.image ? state.image.path : null;
	const key = [state.device, card.id, card.size_bytes, image, !!(state.prefetch && state.prefetch.ready)].join("|");
	if (g.roomKey !== key) {
		g.roomKey = key;
		invoke("games_room", { device: state.device, size: card.size_bytes, image }).then((r) => {
			if (g.roomKey !== key || r == null) return;
			g.room = { key, bytes: r };
			try { localStorage.setItem(SYSTEM_BYTES + state.device, String(card.size_bytes - r)); } catch (_) {}
			render();
		}, () => {});
	}
	if (g.room && g.room.key === key) return { bytes: g.room.bytes, exact: true };
	let system = 0;
	try { system = Number(localStorage.getItem(SYSTEM_BYTES + state.device)) || 0; } catch (_) {}
	return { bytes: Math.max(0, card.size_bytes - system), exact: false };
}

// What can't be added, and why: a game no shelf is known for, a file left
// out, a game refused when it was checked
function cantAdd() {
	const g = state.games;
	const scan = g.scan;
	if (!scan) return [];
	const inPaths = (p) => g.paths.some((r) => under(p, r));
	const out = [];
	for (const x of scan.games) {
		if (!inPaths(x.path)) continue;
		if (!x.tag) out.push({ path: x.path, name: x.name, why: x.choices.length
			? "could be for " + x.choices.map((t) => SHELF_NAME[t]).join(", ") + ": move it to a folder named for its system, then add the folder again"
			: "is for no shelf the card has" });
		else if (g.refused.has(x.id)) out.push({ path: x.path, name: x.name, why: g.refused.get(x.id) });
	}
	for (const l of scan.left_out) if (inPaths(l.path)) out.push({ path: l.path, name: l.path.split(/[\\/]/).pop(), why: l.why });
	return out;
}

// Rows by place, for the Finder-like choosing
function tableIds() {
	return (renderTable.games || []).map((x) => x.id);
}

function chooseRow(id, e) {
	const g = state.games;
	const ids = tableIds();
	if (e.shiftKey && g.anchor != null && ids.includes(g.anchor)) {
		const a = ids.indexOf(g.anchor), b = ids.indexOf(id);
		if (!(e.metaKey || e.ctrlKey)) g.sel.clear();
		for (const k of ids.slice(Math.min(a, b), Math.max(a, b) + 1)) g.sel.add(k);
	} else if (e.metaKey || e.ctrlKey) {
		if (g.sel.has(id)) g.sel.delete(id); else g.sel.add(id);
		g.anchor = id;
	} else {
		g.sel = new Set([id]);
		g.anchor = id;
	}
}

// Ticks a set of games all one way: on unless every one is on already
function tickAll(ids, on) {
	const g = state.games;
	if (on === undefined) on = ids.some((id) => !g.on.has(id));
	for (const id of ids) if (on) g.on.add(id); else g.on.delete(id);
}

// A pick closes the pane it came from; Cancel leaves it open
function pickedGames(paths) {
	if (paths && paths.length) popClose();
	addGamePaths(paths);
}
$("games-folders").addEventListener("click", async () => {
	try { pickedGames(await invoke("pick_games", { folders: true })); } catch (e) { state.games.error = String(e); render(); }
});
// PICO-8: the same picker and check as Extras' row; PortMaster: on, its
// release asked for again if GitHub didn't answer before
// Add PICO-8 picks the zip; PICO-8 ✓ (or !) takes it off again
$("games-pico8").addEventListener("click", async () => {
	if (state.pico8Checking) return;
	if (state.pico8) { state.pico8 = null; return render(); }
	let path;
	try { path = await invoke("pick_pico8"); } catch (e) { state.games.error = String(e); render(); return; }
	if (path) usePico8(path);
});
$("games-pm").addEventListener("click", () => {
	state.portmaster = !state.portmaster;
	if (state.portmaster && !state.pmRelease) findPortMaster();
	render();
});
$("games-files").addEventListener("click", async () => {
	try { pickedGames(await invoke("pick_games", { folders: false })); } catch (e) { state.games.error = String(e); render(); }
});
$("game-sources").addEventListener("click", (e) => {
	const x = e.target.closest("[data-path]");
	if (x) removeGamePath(x.dataset.path);
});
$("gt-search").addEventListener("input", (e) => { state.games.search = e.target.value; render(); });
$("gt-hide-there").addEventListener("change", (e) => { state.games.hideThere = e.target.checked; render(); });
$("gt-all").addEventListener("change", (e) => {
	tickAll(shownGames().map((x) => x.id), e.target.checked);
	render();
});
for (const b of document.querySelectorAll(".gt-sort[data-sort]")) {
	b.addEventListener("click", () => sortClick(state.games.sort, b.dataset.sort, ["size", "made"]));
}
for (const b of ["gt-body", "ct-body"]) $(b).addEventListener("mousedown", (e) => { if (e.shiftKey) e.preventDefault(); });
$("gt-body").addEventListener("click", (e) => {
	const g = state.games;
	const discs = e.target.closest("[data-discs]");
	if (discs) {
		const id = +discs.dataset.discs;
		if (g.discsOpen.has(id)) g.discsOpen.delete(id); else g.discsOpen.add(id);
		return render();
	}
	const groupTick = e.target.closest("[data-group-tick]");
	if (groupTick) {
		const tag = groupTick.dataset.groupTick;
		tickAll(shownGames().filter((x) => x.tag === tag).map((x) => x.id), groupTick.checked);
		return render();
	}
	const group = e.target.closest(".gt-group");
	if (group) {
		if (e.target.closest(".gt-tick")) return;
		const tag = group.dataset.group;
		if (g.open.has(tag)) g.open.delete(tag); else g.open.add(tag);
		return render();
	}
	const row = e.target.closest(".gt-game");
	if (!row) return;
	const id = +row.dataset.id;
	const tick = e.target.closest("[data-tick]");
	if (tick) {
		// A box of a game among several chosen ticks them all; shift-click
		// ticks every game from the last box clicked, as Beehive's queue
		const ids = tableIds();
		if (g.sel.has(id) && g.sel.size > 1) tickAll([...g.sel], tick.checked);
		else if (e.shiftKey && g.tickAnchor != null && ids.includes(g.tickAnchor)) {
			const a = ids.indexOf(g.tickAnchor), b = ids.indexOf(id);
			tickAll(ids.slice(Math.min(a, b), Math.max(a, b) + 1), tick.checked);
		} else tickAll([id], tick.checked);
		g.tickAnchor = id;
		return render();
	}
	if (e.target.closest(".gt-tick")) return;
	chooseRow(id, e);
	$("gt-body").focus({ preventScroll: true });
	render();
});
// ⌘A chooses every game shown; Space ticks (or unticks) the games chosen;
// the arrows move the choice, shift with them adding to it
$("gt-body").addEventListener("keydown", (e) => {
	const g = state.games;
	const ids = tableIds();
	if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === "a") {
		e.preventDefault();
		g.sel = new Set(ids);
		return render();
	}
	if (e.key === " " && g.sel.size) {
		e.preventDefault();
		tickAll([...g.sel]);
		return render();
	}
	if ((e.key === "ArrowDown" || e.key === "ArrowUp") && ids.length) {
		e.preventDefault();
		const at = ids.indexOf(g.anchor);
		const next = ids[Math.max(0, Math.min(ids.length - 1, at < 0 ? 0 : at + (e.key === "ArrowDown" ? 1 : -1)))];
		if (e.shiftKey) g.sel.add(next); else g.sel = new Set([next]);
		g.anchor = next;
		render();
		const el = $("gt-body").querySelector('[data-id="' + next + '"]');
		if (el) el.scrollIntoView({ block: "nearest" });
	}
});

function renderGames(card) {
	$("skip-games").hidden = !state.afterWrite;
	if (state.step !== "games") return;
	renderBios();
	const g = state.games;
	// The card's files read once, as Add Files opens or the card changes:
	// each folder's games are looked for in them (cardindex.rs)
	// (none for a card about to be erased: nothing on it)
	const first = gamesFirst();
	if (first) card = null;
	cardIndexFor(card);
	cardGamesFor(card);
	$("card-changed").hidden = !g.cardChanged;
	$("games-table").classList.toggle("erased", first);
	$("gt-hide-there").closest("label").hidden = first;
	$("games-pico8").hidden = !extrasHere();
	$("games-pm").hidden = !extrasHere() || !PORTS[state.device];
	renderExtraLinks();
	// Looked through for another card: again, for this one
	if (g.scan && (card ? g.scanCard !== card.id : g.scanCard != null) && !g.scanning) scanGames();
	// The folders picked, each with its x
	const sources = $("game-sources");
	const key = JSON.stringify(g.paths);
	if (sources.dataset.key !== key) {
		sources.replaceChildren(...g.paths.map((path) => {
			const r = document.createElement("div");
			r.className = "game-source";
			const t = document.createElement("span");
			t.textContent = path;
			const x = document.createElement("button");
			x.className = "x";
			x.type = "button";
			x.dataset.path = path;
			x.title = "Remove";
			x.setAttribute("aria-label", "Remove " + path);
			x.innerHTML = "&times;";
			t.title = path;
			r.append(t, x);
			return r;
		}));
		sources.dataset.key = key;
	}
	$("games-drop").textContent = TAURI ? "folders or files, or drop them on this window" : "folders or files";
	$("drop-hint").textContent = $("games-drop").textContent;
	$("drop-sub").textContent = gamesWithUpdate() ? "Optional. Choose Next to update the card without adding any."
		: "Each game is copied to its system's shelf, and each BIOS file to the card's Bios folder.";
	const status = $("games-status");
	const scan = g.scan;
	status.hidden = !scan;
	if (scan) {
		const all = addable(), on = picked();
		status.textContent = gamesN(all.length) + " · " + on.length.toLocaleString() + " selected" + (scan.cut ? " · The look stopped at 500,000 files: pick fewer folders." : "");
	}
	renderFolds();
	renderWait();
	renderTable();
	// With the table, the count goes on its search line
	const tools = !$("gt-tools").hidden;
	$("gt-count").textContent = !tools ? "" : g.view === "card" ? (g.cardGames ? cardMatching().length.toLocaleString() + " on the card"
		+ " · " + cardMatching().filter((x) => g.cardOn.has(ckey(x))).length.toLocaleString() + " selected" + (justN() ? " · " + justN() + " just added" : "") : "") : status.textContent;
	renderHl();
	if (tools) status.hidden = true;
	// What can't be added, and why
	const left = cantAdd();
	$("games-left").hidden = !left.length;
	$("games-left-title").textContent = plural(left.length, "file", "files") + " can't be added";
	const leftKey = JSON.stringify([left.length, left[0] && left[0].path, left[left.length - 1] && left[left.length - 1].why]);
	const ul = $("games-left-list");
	if (ul.dataset.key !== leftKey) {
		ul.replaceChildren(...left.slice(0, 500).map((l) => {
			const li = document.createElement("li");
			li.textContent = l.name + " " + l.why;
			li.title = l.path;
			return li;
		}));
		ul.dataset.key = leftKey;
	}
}

// ---- choices ---------------------------------------------------------------

// The device, chosen by hand or named by a card or an image file: what to do
// is chosen again for it
function setDevice(id, byHand) {
	state.device = id;
	// (the card said its handheld past the handheld page: gone on with it)
	if (FLOW.indexOf(state.step) > FLOW.indexOf("device")) state.deviceOk = id;
	state.deviceByHand = byHand;
	state.action = defaultAction(selected());
	state.actionByHand = false;
	if (byHand) try { localStorage.setItem(LAST_HANDHELD, id); } catch (_) { /* not kept */ }
}

// The handheld last chosen by hand, chosen again when the installer opens.
// Not as by hand: a card put in that says its handheld still chooses it
const LAST_HANDHELD = "zyperos-installer.handheld";
function lastHandheld() {
	let id = null;
	try { id = localStorage.getItem(LAST_HANDHELD); } catch (_) { /* none kept */ }
	return id && offered().includes(id) ? id : null;
}

// A card chosen: its device, unless the device was chosen by hand or isn't
// offered; and what to do, again
function cardChanged() {
	const card = selected();
	// GitHub asked again for a Flash Drive's update, once it couldn't answer
	for (const k of Object.keys(state.drive)) if (state.drive[k].error) delete state.drive[k];
	const d = cardDevice(card);
	if (d && !state.deviceByHand && offered().includes(d)) state.device = d;
	state.action = defaultAction(card);
	state.actionByHand = false;
	render();
}

async function refresh() {
	// One look at a time: a look that takes longer than the two seconds
	// between them is waited for, not piled on
	// The finished screen of a send the card's removal stopped looks too,
	// for the card coming back
	// (on the finished page: the card the Eject is for, taken out without it)
	const waiting = () => (state.screen === "finished" && (state.games.rest || (state.finishedEject && !state.finishedEject.done)))
		|| (state.screen === "working" && state.chain);
	if ((state.screen !== "main" && !waiting()) || state.looking) return;
	state.looking = true;
	let cards;
	try { cards = await invoke("list_cards"); } catch (_) { return; } finally { state.looking = false; }
	const looked = state.listed;
	state.listed = true;
	if (waiting()) {
		state.cards = cards;
		if (state.chain) return chainCard(cards.find((c) => c.id === state.chain.job.card.id));
		renderRest();
		ejectRender();
		return;
	}
	if (state.screen !== "main") return;
	const before = state.cardId;
	// A card put in or taken out since the last look (not the first look's)
	if (looked) {
		const was = new Set(state.cards.map((c) => c.id)), now = new Set(cards.map((c) => c.id));
		if (cards.some((c) => !was.has(c.id))) sfx("cardIn");
		else if (state.cards.some((c) => !now.has(c.id))) sfx("cardOut");
	}
	state.cards = cards;
	// Up to the Card step, the only card is chosen; with several, none until
	// one is clicked. Past it, the card chosen stays chosen while it is out,
	// and nothing else is chosen in its place
	if (!cards.some((c) => c.id === state.cardId) && FLOW.indexOf(state.step) <= FLOW.indexOf("card"))
		state.cardId = cards.length === 1 && choosable(cards[0]) ? cards[0].id : null;
	if (state.cardId !== before) cardChanged(); else render();
}

// A zip chosen or dropped: checked (check_pico8), "Checking the zip"
// meanwhile. Only the latest one counts
let pico8Asked = 0;
async function usePico8(path) {
	if (!path) return;
	const ask = ++pico8Asked;
	state.pico8 = null;
	state.pico8Checking = path.split(/[\\/]/).pop();
	render();
	let z;
	try {
		z = await invoke("check_pico8", { path });
	} catch (e) {
		z = { path, name: state.pico8Checking, version: "", refused: String(e) };
	}
	if (ask !== pico8Asked) return;
	state.pico8Checking = null;
	state.pico8 = z;
	// A PICO-8 added is one to play: on the home, until turned off there
	if (pico8Ok()) state.systemsOff.delete("PICO8");
	render();
}

// An image file chosen or dropped. On the Handheld step (or before one is
// chosen) the handheld becomes the file's; later, a file for another
// handheld says so on the ZyperOS step, and nothing chosen changes by itself
// The file chooser, then the file read (check_image): the row says which
// file is being read, and takes no click, until it is done
async function pickImage() {
	if (state.imageReading || state.imagePicking) return;
	let path;
	state.imagePicking = true;
	try { path = await invoke("pick_image"); } catch (e) {
		state.imageError = String(e);
		return render();
	} finally { state.imagePicking = false; }
	if (path) useImage(invoke("check_image", { path }), path);
}

async function useImage(promise, path) {
	state.imageError = null;
	// The file is the choice at once, lit, while it is read (an .xz is
	// unpacked from its start to read it, which takes a few seconds)
	if (path) { state.imageReading = path.split(/[\\/]/).pop(); state.source = "file"; render(); }
	try { await readImage(promise); } finally { state.imageReading = null; render(); }
	// Next clicked while it was read: on now, unless the file stops it
	if (state.nextAfterRead) {
		state.nextAfterRead = false;
		if (state.step === "source" && state.screen === "main" && !blocker(selected())) next();
		else render();
	}
}

async function readImage(promise) {
	try {
		const img = await promise;
		if (!img) return;
		state.image = img;
		state.source = "file";
		if ((state.step === "device" || !state.device) && !imageFor(img, state.device)) setDevice(img.device, true);
	} catch (e) {
		state.image = null;
		state.source = "file";
		state.imageError = String(e);
	}
}

// A handheld chosen: its picture grows into the hero's, where the web view
// can (a view transition between the two, named alike for the moment)
document.querySelector("[data-group=device]").addEventListener("click", (e) => {
	const b = e.target.closest("[data-value]");
	if (!b || b.disabled) return;
	const go = () => { setDevice(b.dataset.value, true); render(); };
	const from = b.querySelector(".pick-poster");
	if (!document.startViewTransition || !from || b.dataset.value === state.device
		|| matchMedia("(prefers-reduced-motion: reduce)").matches) return go();
	from.style.viewTransitionName = "handheld";
	document.startViewTransition(() => {
		from.style.viewTransitionName = "";
		go();
		$("hero-poster").style.viewTransitionName = "handheld";
	}).finished.finally(() => { $("hero-poster").style.viewTransitionName = ""; });
});
$("cards").addEventListener("click", (e) => {
	const b = e.target.closest("[data-id]");
	if (!b || b.disabled) return;
	state.cardId = b.dataset.id;
	cardChanged();
});
document.querySelector("[data-group=action]").addEventListener("click", (e) => {
	const b = e.target.closest("[data-value]");
	if (!b || b.disabled) return;
	state.action = b.dataset.value;
	state.actionByHand = true;
	render();
});
document.querySelector("[data-group=setup]").addEventListener("click", (e) => {
	const b = e.target.closest("[data-value]");
	if (!b) return;
	state.setup = b.dataset.value;
	render();
});
$("motor-row").addEventListener("click", () => {
	state.motor = !state.motor;
	render();
});
$("boards").addEventListener("click", (e) => {
	const b = e.target.closest("[data-value]");
	if (!b) return;
	state.board = b.dataset.value;
	render();
});
document.querySelector("[data-group=source]").addEventListener("click", (e) => {
	const b = e.target.closest("[data-value]");
	if (!b || b.disabled) return;
	if (b.dataset.value === "file" && (!state.image || state.source === "file")) {
		pickImage();
		return;
	}
	state.source = b.dataset.value;
	state.imageError = null;
	render();
});
// What of the games' lists and media a look reads: the switches on
function mediaLook() {
	const w = state.games.media;
	return { details: w.details, covers: w.covers, videos: w.videos };
}
// What the look read of them (all, from one that doesn't say)
function mediaLooked() {
	const s = state.games.scan;
	return (s && s.looked) || { details: true, covers: true, videos: true };
}
$("media-pane").addEventListener("click", (e) => {
	const b = e.target.closest("[data-media]");
	if (!b) return;
	const g = state.games, w = g.media, k = b.dataset.media;
	w[k] = !w[k];
	// Switched on, and the folders looked through without it: that read
	// now, and only that (main.rs keeps each folder's games)
	if (w[k] && g.scan && !mediaLooked()[k] && !g.scanning) return scanGames();
	render();
});
// Original, or made smaller at a level
for (const [id, on, level] of [["cover-level", "coverShrink", "coverLevel"], ["video-level", "videoShrink", "videoLevel"]]) {
	$(id).addEventListener("change", (e) => {
		const w = state.games.media;
		w[on] = !!e.target.value;
		if (e.target.value) w[level] = e.target.value;
		render();
	});
}

// A system's box turned over, or a group's All or None
document.querySelector("[data-step=systems]").addEventListener("change", (e) => {
	const box = e.target.closest(".sys input");
	if (!box) return;
	if (box.checked) state.systemsOff.delete(box.value);
	else state.systemsOff.add(box.value);
	render();
});
document.querySelector("[data-step=systems]").addEventListener("click", (e) => {
	const b = e.target.closest("[data-sys]");
	if (!b) return;
	const apps = b.closest(".group").querySelector("#sys-apps") !== null;
	for (const s of SYSTEMS) {
		if (!!s.app !== apps) continue;
		if (b.dataset.sys === "all") state.systemsOff.delete(s.tag);
		else state.systemsOff.add(s.tag);
	}
	render();
});

$("check-copies").addEventListener("change", (e) => {
	state.games.checkCopies = e.target.checked;
	render();
});
$("erase-check").addEventListener("change", (e) => {
	state.eraseFor = e.target.checked ? eraseKey(selected()) : null;
	render();
});
// The review's choices two to a line, each column as wide as its values
// need; one to a line when two would cut a value short, as the window's
// width and the values have it
function fitSummary() {
	const sum = $("summary");
	sum.classList.remove("one");
	if ([...sum.querySelectorAll(".row:not(.wide) b")].some((b) => b.scrollWidth > b.clientWidth)) sum.classList.add("one");
}
new ResizeObserver(fitSummary).observe($("summary"));

$("summary").addEventListener("click", (e) => {
	const b = e.target.closest("[data-goto]");
	if (b) go(b.dataset.goto);
});
$("track-list").addEventListener("click", (e) => {
	const b = e.target.closest("[data-step]");
	if (b && !b.disabled) go(b.dataset.step);
});
$("next").addEventListener("click", next);
// The clicks that start adding games, any of them making a .hive: the sound
// woken by them (musicWake), as WebKit asks, for the music to start itself
document.addEventListener("click", (e) => {
	const starts = (state.screen === "main" && state.step === "review") || e.target.closest("#games-ask, #finished-rest");
	if (starts && state.games.scan && picked().some((x) => x.make === "hive")) musicWake();
}, true);
$("back").addEventListener("click", back);

// ---- screens -------------------------------------------------------------

function show(name) {
	for (const s of ["main", "working", "finished"]) $(s).hidden = s !== name;
	$("bottom").hidden = name === "finished";
	if (name !== "working") { musicFadeOut(); scenes.stop(); }
	if (name === "working") compressPaused = false;
	state.screen = name;
	renderFoot();
	renderUpdate();
	renderTrack(selected());
	renderModel();
}

// ---- the write -----------------------------------------------------------

const STEPS = ["get", "pico8", "portmaster", "make", "write", "check"];
// Add games': PortMaster's download first, then the games, and PICO-8 and
// PortMaster copied after them (main.rs's Job::Games)
const GAME_STEPS = ["get", "make", "write", "pico8", "portmaster", "check"];
function stepOrder() {
	return state.job && state.job.action === "games" ? GAME_STEPS : STEPS;
}
// The steps row in the job's order
function orderSteps() {
	const ol = $("steps");
	for (const s of stepOrder()) ol.append(ol.querySelector(`[data-step="${s}"]`));
}
const STEP_OF = { reading: "get", fetching: "get", downloading: "get", verifying: "get", pmdownload: "get", pico8: "pico8",
	pico8check: "pico8", pmcopy: "portmaster", pmcheck: "portmaster", seed: "get", writing: "write", checking: "check", gamecopy: "write", gameart: "write", gamemake: "make",
	formatting: "check" };

function step(now) {
	// Add games compresses and copies at once: both lit while both go
	if ((now === "make" || now === "write") && (beeOn || sendOn)) now = sendOn ? "write" : "make";
	const order = stepOrder();
	const at = order.indexOf(now);
	const both = now === "write" && beeOn;
	for (const li of $("steps").children) {
		const i = order.indexOf(li.dataset.step);
		const on = i === at || (both && li.dataset.step === "make");
		li.classList.toggle("done", i < at && !on);
		li.classList.toggle("now", on);
	}
}

// Where the PICO-8 step says the files go
function pico8Where(job) {
	return job.rides ? "Copies to the boot partition. The first start moves it to Bios/PICO-8."
		: "Copies to Bios/PICO-8 on " + cardName(job.card) + ".";
}

// Asks, below the review, what to do (Beehive's inline questions): `text`,
// and buttons [label, answer, primary]. Resolves the answer
function askInline(text, buttons) {
	return new Promise((resolve) => {
		const box = document.createElement("div");
		box.className = "what inline-ask";
		const q = document.createElement("p");
		q.textContent = text;
		const row = document.createElement("div");
		row.className = "ask-actions";
		let first = null;
		for (const [label, answer, primary] of buttons) {
			const b = document.createElement("button");
			b.type = "button";
			b.textContent = label;
			if (primary) { b.className = "go"; first = b; }
			b.addEventListener("click", () => { box.remove(); resolve(answer); });
			row.append(b);
		}
		box.append(q, row);
		$("games-ask").replaceChildren(box);
		sfx("warn");
		(first || row.firstChild).focus();
	});
}

// Add games, before the send: as Beehive's Send to Device asks, each game
// on the card already (Skip first; Skip all and Overwrite all when there
// are several), each compressed game already in the folder kept (use it,
// or make it again), and the room. Returns the picks, or null to go back
// `resume`, carrying on an unfinished session: {reuse}, the games on the
// card skipped and, with reuse, those compressed used, with no question
async function askGames(card, c, resume) {
	const g = state.games;
	// BIOS files only: nothing to check
	if (!c.games.length) return [];
	const picks = c.games.map((x) => ({ id: x.id, tag: x.tag, make: x.make, preset: x.preset, overwrite: false, reuse: false, ...artFor(x.game) }));
	let check;
	try {
		check = await invoke("games_check", { scan: g.scan.id, picks, card: card.id, keep: c.keepDir, erased: c.action === "fresh" && !!c.gamesNow });
	} catch (e) {
		g.error = String(e);
		render();
		return null;
	}
	// A game that can't be sent: listed with the games that can't be added,
	// and the rest go on without it
	const refused = check.refused.map((why, i) => (why ? i : -1)).filter((i) => i >= 0);
	if (refused.length) {
		for (const i of refused) { g.refused.set(picks[i].id, check.refused[i]); g.on.delete(picks[i].id); }
		const ok = check.refused.map((why) => !why);
		const keep = (_, i) => ok[i];
		for (const k of ["onCard", "madeThere", "bytes", "refused"]) check[k] = check[k].filter(keep);
		const left = picks.filter(keep);
		c.games = c.games.filter(keep);
		picks.length = 0;
		picks.push(...left);
		if (!picks.length) { render(); return null; }
	}
	$("next").disabled = true;
	try {
		const many = check.onCard.filter(Boolean).length > 1;
		let all = null;
		for (let i = 0; i < picks.length; i++) {
			if (!check.onCard[i]) continue;
			// resumed: sent before the stop, skipped with no question
			if (resume) continue;
			let a = all || await askInline(c.games[i].name + " is already on the card.",
				[...(many ? [["Overwrite all", "overwriteAll"], ["Skip all", "skipAll"]] : []), ["Overwrite", "overwrite"], ["Skip", "skip", true]]);
			if (a === "skipAll" || a === "overwriteAll") { all = a === "skipAll" ? "skip" : "overwrite"; a = all; }
			picks[i].overwrite = a === "overwrite";
		}
		let same = null;
		for (let i = 0; i < picks.length; i++) {
			if (!check.madeThere[i]) continue;
			if (resume && resume.reuse) { picks[i].reuse = true; continue; }
			let a = same || await askInline("This game is already compressed: " + c.games[i].name + " is in " + c.keepDir + ".",
				[["Use it, and the same for the others", "useAll"], ["Make it again", "again"], ["Use it", "use", true]]);
			if (a === "useAll") { same = "use"; a = "use"; }
			picks[i].reuse = a === "use";
		}
		// Room on the card for what isn't there yet, and PICO-8's files and
		// PortMaster's going with them
		const p8 = c.pico8 || c.gamesPico8;
		const extras = (p8 && p8.bytes || 0) + ((c.portmaster || c.gamesPm) && state.pmRelease ? state.pmRelease.bytes : 0);
		const need = check.bytes.reduce((n, b, i) => n + (check.onCard[i] && !picks[i].overwrite ? 0 : b), 0) + extras;
		if (check.free != null && need > check.free) {
			const go = await askInline((extras ? "What's selected needs about " : "These games need about ") + size(need) + ", and only " + size(check.free)
				+ " is free on the card. Copying would stop when it fills up.", [["Cancel", false], ["Send anyway", true, true]]);
			if (!go) return null;
		}
		return picks;
	} finally {
		$("games-ask").replaceChildren();
		render();
	}
}

async function begin() {
	const card = selected();
	if (!card || blocker(card) || state.step !== "review") return;
	const c = planFor(card);
	let picks = null;
	if (c.action === "games" || c.gamesNow) {
		// The rest of a send the card's removal stopped, as asked then
		const rest = state.games.rest;
		state.games.rest = null;
		if (rest) c.games = c.games.filter((x) => rest.picks.some((p) => p.id === x.id));
		const r = state.session.resume;
		const resume = r && r.carry ? { reuse: resumeMakesSame() } : null;
		picks = rest ? rest.picks : await askGames(card, c, resume);
		if (!picks) return;
		c.resume = !!(resume && resume.reuse);
		// The session's send under way: unfinished until every game is on
		state.session.resume = null;
		sessionMark(true);
		state.games.lastPicks = picks;
		c.bios = biosPicks();
		c.made = picks.filter((p) => (p.make === "hive" || p.make === "chd" || p.make === "zip" || p.make === "unpack") && !p.reuse).length;
	}
	const drive = c.action === "drive";
	const games = c.action === "games";
	// (and Add games now's games, beside the write)
	const sends = games || !!c.gamesNow;
	const local = !drive && !games && state.source === "file" && state.image;
	state.lastFlow = flow(card);
	state.job = { ...c, picks, local: !!local, wrote: false, copied: false, pmCopied: false, phase: null, samples: [],
		// Which ZyperOS, for the finished page (an image file's isn't known)
		release: drive ? c.version : games || local ? null : state.release };
	state.games.copied = null;
	state.job.started = Date.now();
	if (sends && c.games.length) queueStart(c); else { state.queue = null; state.lanes = null; $("lanes").hidden = true; }
	if (c.gamesNow && state.queue) $("copy-now").textContent = "Copied after ZyperOS is written";
	$("working").classList.toggle("games", !!games && c.games.length > 0);
	// (an erase with games added now compresses them during the write: the
	// music can start then)
	$("auto-music-row").hidden = !(sends && c.games.length > 0);
	$("working-title").textContent = games ? (c.games.length ? "Adding your games" : c.pico8 || c.portmaster ? "Adding " + [c.pico8 && "PICO-8", c.portmaster && "PortMaster"].filter(Boolean).join(" and ") : "Copying your BIOS files") : c.action === "fresh" ? "Installing ZyperOS" : drive ? "Copying the update" : "Updating the card";
	$("working-card").textContent = cardName(c.card) + " · " + size(c.card.size_bytes) + " · for " + THE[c.device];
	// A local image without a SHA256SUMS has nothing to check first; Add
	// games and more gets PortMaster only
	const unchecked = local && !state.image.checksum;
	$("step-get").textContent = local && !c.portmaster ? "Check" : "Download";
	sceneStop();
	$("bar-fill").style.width = "0";
	if (games) gamesScreen(c, !!c.portmaster);
	else {
		orderSteps();
		const li = (name) => $("steps").querySelector(`[data-step="${name}"]`);
		li("get").hidden = unchecked && !c.portmaster;
		li("pico8").hidden = !c.pico8;
		li("portmaster").hidden = !c.portmaster;
		// Update over Flash Drive's files are checked as they download, onto
		// the card: no write or read-back of their own
		li("write").hidden = drive;
		$("step-write").textContent = "Write";
		li("check").hidden = drive;
		li("make").hidden = true;
		step(c.portmaster ? "get" : unchecked ? (c.pico8 ? "pico8" : "write") : "get");
		$("phase").textContent = c.portmaster ? "Getting PortMaster"
			: local ? "Opening the card" : drive ? "Getting ZyperOS " + c.version : "Getting " + zyperos();
		$("detail").textContent = c.portmaster ? "" : unchecked ? "Your computer may ask for your password to write the card." : "";
	}
	$("cancel").disabled = false;
	// The image downloaded while the player chose is the write's now: it
	// says how the rest of it goes
	if (!drive && !games && !local) state.prefetch = null;
	show("working");
	renderStatus();
	try {
		// the downloads this copy takes: done with once it ends well (finish)
		state.games.art.sent = games ? [...picks.filter((p) => p.cover).map((p) => artKey(state.games.scan.games[p.id], false)),
			...cardArtList().map((a) => "k\n" + a.folder + "\n" + a.file)] : [];
		await invoke("start", { card: c.card.id, size: c.card.size_bytes, device: c.device,
			action: c.later ? "fresh-later" : c.action,
			image: local ? state.image.path : null, pico8: c.pico8 ? c.pico8.path : null,
			portmaster: !!c.portmaster || !!c.gamesPm, board: boardValue(c.board, c.motor), systemsOff: c.systemsOff,
			games: picks, keep: sends ? c.keepDir : null, bios: sends ? c.bios : null, resume: sends ? !!c.resume : null,
			scan: sends && state.games.scan ? state.games.scan.id : null,
			media: sends ? mediaPick() : null, check: sends ? state.games.checkCopies : null,
			cardArt: games ? cardArtList() : null });
	} catch (e) {
		finish({ ok: false, cancelled: false, message: String(e) });
	}
}

// Speed over the last few seconds of a phase, in bytes a second
function rate(job, done) {
	const now = performance.now();
	job.samples.push([now, done]);
	while (job.samples.length > 2 && now - job.samples[0][0] > 3000) job.samples.shift();
	const [t0, d0] = job.samples[0];
	return now - t0 > 400 ? ((done - d0) * 1000) / (now - t0) : 0;
}

function eta(seconds) {
	if (!isFinite(seconds) || seconds <= 0) return "";
	if (seconds < 60) return " · about " + Math.max(5, Math.round(seconds / 5) * 5) + " s left";
	return " · about " + Math.round(seconds / 60) + " min left";
}

const WORDS = {
	reading: ["Reading the image",
		"Reads the list of graphics and Wi-Fi files this image needs."],
	fetching: ["Getting the graphics and Wi-Fi files",
		"Downloads each file from its source. ZyperOS can't include these files itself."],
	downloading: ["Downloading", "Downloads ZyperOS from GitHub."],
	verifying: ["Checking the image", "Verifies the image before anything is written."],
	writing: ["Writing", null],
	checking: ["Reading back", "Reads back everything written and compares it."],
	seed: ["Reading ZyperOS from the image", "Reads ZyperOS's files from the image, to write them to the card."],
	gamecopy: ["Copying games", "Copies each game to its system's folder in Roms/."],
	gamemake: ["Compressing", "Converts each game to .hive or .chd on this computer and verifies it before copying."],
	gameart: ["Getting box art", "Downloads cover art from libretro-thumbnails and adds it to each system's game list."],
	formatting: ["Making the games partition",
		"Formats the remaining space on the card as ZYPEROS, writes ZyperOS's files to it, and reads them back to verify."],
};

// Zyper on the working screen, doing what the installer is: running for
// what comes from the internet, carrying the card while it is written, a
// game while games are copied, walking while things are checked, wagging
// over box art. Lying down, tired, while there is a long way to go
const WORK_ZYPER = {
	downloading: "run", fetching: "run", pmdownload: "run",
	writing: "carry-card", formatting: "carry-card", seed: "carry-card", pico8: "carry-card", pmcopy: "carry-card",
	gamecopy: "carry-game", gameart: "wag",
};
// A scene of his for each long wait (scenes.js): the paper fetched while
// something downloads, a bone buried while the card is written, the hydrant
// inspected while it is read back, a sock stolen while the games partition
// is made. The
// paper's headline names what is downloading. Adding games has its queue
// here, and the bees and Zyper in the bottom bar
const WORK_SCENE = {
	downloading: "paper", fetching: "paper", pmdownload: "paper",
	writing: "bone", seed: "bone", pico8: "bone", pmcopy: "bone",
	reading: "hydrant", verifying: "hydrant", checking: "hydrant", pico8check: "hydrant", pmcheck: "hydrant",
	formatting: "sock",
};
const SCENE_WHAT = { downloading: "ZYPEROS", fetching: "WI-FI FILES", pmdownload: "PORTMASTER" };
const TIRED_AFTER = 10 * 60;   // seconds left
function workZyper(phase, left) {
	// a scene where there is one (none for those who'd rather nothing moved)
	const kind = !stillZyper.matches && WORK_SCENE[phase];
	$("work-lane").hidden = !!kind;
	if (kind) return scenes.start(kind);
	scenes.stop();
	const pose = left > TIRED_AFTER ? "tired" : WORK_ZYPER[phase] || "walk";
	const zy = $("work-zy");
	if (zy.dataset.zy === pose) return;
	zy.dataset.zy = pose;
	zy.setAttribute("src", "zyper/" + pose + "-0.svg");
	const lane = $("work-lane");
	lane.classList.toggle("still", pose === "tired" || pose === "wag");
	lane.classList.toggle("fast", pose === "run");
}

function progress(p) {
	const job = state.job;
	if (!job || state.screen !== "working") return;
	// Add games: its two panels only (the bar and Zyper's lane are hidden)
	if ((job.action === "games" || job.gamesNow) && state.queue && state.queue.length && (p.phase === "gamemake" || p.phase === "gamecopy" || p.phase === "gameart")) {
		if (p.phase === "gamecopy" && p.done > 0) job.wrote = true;
		return laneProgress(p);
	}
	workZyper(p.phase, 0);
	if (p.phase !== job.phase) {
		job.phase = p.phase;
		job.samples = [];
	}
	// On Linux the writer reads the image's list again itself, after PICO-8
	// or PortMaster may have gone onto the card: the steps never go back
	const now = STEP_OF[p.phase];
	// How much was written (or, onto a Flash Drive, copied), for the
	// finished page
	if (p.total && (p.phase === "writing" || (job.action === "drive" && p.phase === "downloading"))) job.written = p.total;
	if (p.phase !== "reading" || stepOrder().indexOf(now) >= stepOrder().indexOf(job.step)) job.step = now;
	step(job.step);
	const bar = $("bar-fill");
	if (p.phase === "writing" || p.phase === "checking" || p.phase === "formatting" || (p.phase === "gamecopy" && p.done > 0)) job.wrote = true;
	const part = p.total ? p.done / p.total : 0;
	bar.style.width = part * 100 + "%";
	scenes.progress(part * 100, SCENE_WHAT[p.phase]);
	// The player's PICO-8, by its two files: copied (into Bios/PICO-8, or the
	// image's boot partition), then read back from Bios/PICO-8
	if (p.phase === "pico8" || p.phase === "pico8check") {
		const add = job.action === "games";
		if (p.phase === "pico8check" && p.done === p.total) job.copied = true;
		$("phase").textContent = p.phase === "pico8check" ? "Reading back · 2 files"
			: p.done === 0 ? "Copying pico8_64 · 1 of 2" : "Copying pico8.dat · 2 of 2";
		$("detail").textContent = p.phase !== "pico8check" ? pico8Where(job)
			: add ? "Compares each file with the zip."
			// Copied: next the card is opened, which asks for the password
			: p.done === p.total && !job.portmaster ? "Your computer may ask for your password to write the card."
				: pico8Where(job);
		return;
	}
	// PortMaster's file: downloaded (or the one kept from before), copied
	// to the card, read back
	if (p.phase === "pmdownload" || p.phase === "pmcopy" || p.phase === "pmcheck") {
		if (p.phase === "pmcheck" && p.done === p.total) job.pmCopied = true;
		const speed = rate(job, p.done);
		const verb = { pmdownload: "Downloading PortMaster", pmcopy: "Copying PortMaster", pmcheck: "Reading back" }[p.phase];
		$("phase").textContent = verb + " · " + MB(p.done) + " of " + MB(p.total) + " MB"
			+ (speed > 0 ? " · " + (speed / 1e6).toFixed(1) + " MB/s" + eta((p.total - p.done) / speed) : "");
		$("detail").textContent = {
			pmdownload: "Downloads the full installer from PortMaster's GitHub. Kept on this computer for the next card.",
			pmcopy: "Copies to " + PM_FOLDER + " on " + cardName(job.card) + ".",
			pmcheck: "Reads back from the card and compares.",
		}[p.phase];
		// Add games: PortMaster's file got (or found kept) before the games,
		// the games' headline and step again
		if (p.phase === "pmdownload" && p.done === p.total && job.action === "games") {
			job.step = job.made && !makeOver() ? "make" : "write";
			step(job.step);
			gamesHead(job);
		}
		// Copied and read back: next the card is opened, which asks for the
		// password
		if (p.phase === "pmcheck" && p.done === p.total && job.action === "update")
			$("detail").textContent = "Your computer may ask for your password to write the card.";
		return;
	}
	// Add games: its two panels, not the bar and Zyper's lane
	if (job.action === "games" && state.queue && state.queue.length) return laneProgress(p);
	const speed = rate(job, p.done);
	if (speed > 0) workZyper(p.phase, (p.total - p.done) / speed);
	const [verb, what] = WORDS[p.phase];
	// The games partition's bytes go on, then are read back: said, as the
	// MB count both (writer.rs's write_volume)
	const twice = p.phase === "formatting" ? (p.done * 2 < p.total ? " · writing" : " · checking") : "";
	$("phase").textContent = verb + " · " + MB(p.done) + " of " + MB(p.total) + " MB" + twice
		+ (speed > 0 ? " · " + (speed / 1e6).toFixed(1) + " MB/s" + eta((p.total - p.done) / speed) : "");
	$("detail").textContent = what || (job.action === "fresh"
		? "Writes ZyperOS to the whole card."
		: "Writes the system partition only. Games, music and saves are not touched.");
	// The download is checked (and the image's graphics and Wi-Fi files got,
	// for a Brick or a Smart Pro): next the card is opened, which asks for the
	// password. A phase after it says its own words at once
	if (job.action === "games") return laneProgress(p);
	if (job.action === "drive") {
		$("detail").textContent = p.phase === "fetching" ? WORDS.fetching[1]
			: "Copies the update to the handheld's card.";
		return;
	}
	if (["downloading", "verifying", "reading", "fetching", "seed"].includes(p.phase) && p.done === p.total)
		$("detail").textContent = "Your computer may ask for your password to write the card.";
}

// Beehive's bee animations on the Write screen (beehive/): its Compress
// page's while games are compressed, its Send to Device's while they are
// copied
// Each top-level part of a scene in its own SVG, stacked on the others at
// the same place and size. WebKit lays out and repaints an SVG whole when
// any part of it moves: in one SVG, every bee's step was every pixel of the
// meadow again (some 3,000 squares a scene, all on the main thread, so the
// window and the music stuttered). Apart, a bee's step is that bee's. The
// parts keep their order, classes and ids (the <use>s find their <defs> in
// the first), so the scenes' styles and code are as they were
function splitLayers(scene) {
	const svg = scene.querySelector("svg");
	const parts = [...svg.children].filter((c) => c.tagName.toLowerCase() !== "defs");
	let after = svg;
	for (const part of parts) {
		const layer = svg.cloneNode(false);
		layer.append(part);
		after.after(layer);
		after = layer;
	}
	scene.classList.add("layered");
}
splitLayers($("bee-scene"));
splitLayers($("send-scene"));
const bee = new BeeScene($("bee-scene"));
const send = new SendScene($("send-scene"));
// Each on its panel, both at once: the bees compressing, the bees copying
let beeOn = false, sendOn = false;
// The compressing over while the copy goes on: Zyper naps by the bees' hive
let makeRested = false;
function sceneStop() {
	if (beeOn) bee.stop();
	if (sendOn) send.stop();
	beeOn = sendOn = false;
	makeRested = false;
	frolic.stop();
	$("bee-scene").classList.add("idle");
	$("send-scene").classList.add("idle");
	renderFoot();
}

// ---- the bottom bar ----------------------------------------------------
// On the steps: Back, the note, Next. While a job runs: Stop, and Pause
// while games are compressed, with what they control over them, and the bees
// compressing beside them. Beehive's credit and its bee, left of Next, on
// the page about compressing and while games are made or their music plays
function renderFoot() {
	const working = state.screen === "working";
	// Add games' compressing or copying: Pause holds both
	const adding = working && !!state.job && state.job.action === "games" && !!state.queue && state.queue.length > 0;
	const making = working && beeOn;
	$("back").hidden = working;
	$("next").hidden = working;
	// (its room kept, between the job's buttons and Beehive's credit)
	$("note").classList.toggle("gone", working);
	$("work-ctl").hidden = !working;
	frolic.nap((making && compressPaused) || (working && makeRested));
	const pause = $("pause");
	pause.hidden = !adding;
	pause.classList.toggle("paused", adding && compressPaused);
	pause.title = compressPaused ? "Go on" : "Pause";
	pause.setAttribute("aria-label", pause.title);
	$("work-what").textContent = !adding ? "" : compressPaused ? "Paused" : making ? "Compressing and copying…" : "Copying…";
	const beehive = (state.screen === "main" && state.step === "compress" && state.games.compress)
		|| making || (working && music.list.length > 0);
	$("powered").hidden = !beehive;
	$("beehive-mark").hidden = !beehive;
}

// Pausing the compressing: the game being made waits where it is (main.rs,
// pause_compressing), and the bees with it; Stop still stops
let compressPaused = false;
const frolic = new Frolic($("make-scene"));
const scenes = new Scenes($("scene-lane"));
$("pause").addEventListener("click", async () => {
	const to = !compressPaused;
	try { await invoke("pause_compressing", { paused: to }); } catch (e) { return; }
	compressPaused = to;
	// Compressing's clock stops while paused (makeClock)
	const mk = state.lanes && state.lanes.make;
	if (mk) {
		if (to) mk.pauseAt = performance.now();
		else if (mk.pauseAt != null) { mk.pausedMs = (mk.pausedMs || 0) + performance.now() - mk.pauseAt; mk.pauseAt = null; }
	}
	sfx(to ? "pause" : "resume");
	$("bee-scene").classList.toggle("paused", to);
	$("send-scene").classList.toggle("paused", to);
	renderFoot();
});

// ---- the music player -------------------------------------------------
// Each game made into a .hive with music joins the list as it is finished
// (games-step "made"); its tracks play while the rest are made, as Beehive's
// Music Player plays a pack's (gui/ui/player.js): the Rust side decodes a
// track a few seconds at a time (track_open, track_read) and the pieces are
// played back to back, through an analyser the dancing bee listens to
// (beehive/dance.js). It starts by itself with the first game's music:
// WebKit lets a page's sound start only from a click, so the click that
// starts a job making a .hive wakes the sound then (musicWake), silent
// until there is music; a sound suspended since (another app's, a headset
// unplugged) waits for Play
const RATE = 44100, FIRST_PIECE = RATE, PIECE = RATE * 3, AHEAD = 6;
const music = { list: [], index: -1, playing: false, ctx: null, an: null, td: null, segs: [], cursor: 0, at: 0, timer: 0 };
// What dance.js reads: the player and its one setting
const player = { get ctx() { return music.ctx; }, get an() { return music.an; }, get playing() { return music.playing; },
	current() { return music.list[music.index]; } };
const settings = { danceBee: true, autoMusic: true, sfx: true };
// Kept between runs: whether a game's music plays as it comes (the music
// note in the header, and the switch on the Adding games page), and the
// sound effects (the speaker), the ending's sounds with them
try {
	settings.autoMusic = localStorage.getItem("zyperos-installer.auto-music") !== "off";
	settings.sfx = localStorage.getItem("zyperos-installer.sfx") !== "off";
} catch (_) { /* none kept */ }
function renderSound() {
	$("auto-music").checked = settings.autoMusic;
	for (const [id, on, what] of [["tg-music", settings.autoMusic, "Music"], ["tg-sfx", settings.sfx, "Sound effects"]]) {
		$(id).setAttribute("aria-pressed", String(on));
		$(id).title = what + ": " + (on ? "on" : "off");
	}
}
function setMusic(on) {
	settings.autoMusic = on;
	try { localStorage.setItem("zyperos-installer.auto-music", on ? "on" : "off"); } catch (_) { /* not kept */ }
	// at once: the music there started, or stopped
	if (on && !music.playing && music.list.length) { musicWake(); musicPlayFrom(music.index, music.cursor); }
	else if (!on && music.playing) musicPause();
	renderSound();
}
$("auto-music").addEventListener("change", (e) => setMusic(e.target.checked));
$("tg-music").addEventListener("click", () => setMusic(!settings.autoMusic));
$("tg-sfx").addEventListener("click", () => {
	settings.sfx = !settings.sfx;
	try { localStorage.setItem("zyperos-installer.sfx", settings.sfx ? "on" : "off"); } catch (_) { /* not kept */ }
	renderSound();
	sfx("tick");
});
renderSound();
// A tick for each tick box and choice the player makes, on its click. Not on
// "change": a box whose own click handler redraws its list is off the page
// by then, and gets no "change". Caught on the way down, before any handler:
// a label's click and Space come as the box's
document.addEventListener("click", (e) => { if (e.target.matches("input[type=checkbox], input[type=radio]")) sfx("tick"); }, true);
document.addEventListener("click", (e) => { if (e.target.closest("[data-group] [data-value], [role=radio]")) sfx("tick"); });

// A sound effect (sfx.js), when they're on. WebKit lets audio start only in
// something the player did (a click, a key, a box selected): the audio is made,
// or woken, in such a sound, not only when the music plays; once it runs, the
// ones that come by themselves (a card put in) play too. One wanted before it
// can start is left out, not saved up to play late
function sfx(name) {
	if (!settings.sfx) return;
	const now = !navigator.userActivation || navigator.userActivation.isActive;
	if (!music.ctx && !now) return;
	const ctx = musicAudio();
	if (ctx.state !== "running") {
		if (!now) return;
		ctx.resume();
	}
	Sfx.play(ctx, ctx.destination, name);
}
for (const ev of ["pointerdown", "keydown"]) document.addEventListener(ev, () => {
	const ctx = musicAudio();
	if (ctx.state === "suspended") ctx.resume().catch(() => {});
}, { capture: true, once: true });

function musicAudio() {
	if (!music.ctx) {
		music.ctx = new AudioContext({ sampleRate: RATE });
		music.an = music.ctx.createAnalyser();
		music.an.fftSize = 1024;
		music.an.smoothingTimeConstant = 0.3;
		// the music's own level, to fade it out at the end
		music.out = music.ctx.createGain();
		music.an.connect(music.out).connect(music.ctx.destination);
	}
	return music.ctx;
}

// The end of a write or a send (ending.js): gone well, the quest fanfare
// and a big dog's happy barks; gone wrong, the losing tune, a low bell and
// the dog whimpering
const ENDING = { tune: "quest", bark: "happy", size: 0.65 };
const FAILING = { after: "both", size: 0.65 };
const FADE = 2;

// A write or a send over, `won` or not: the music faded out over FADE
// seconds and its list gone, then its ending, at once if no music was playing
function musicFinale(won) {
	const ctx = musicAudio();
	if (ctx.state === "suspended") ctx.resume().catch(() => {});
	const now = ctx.currentTime;
	const fading = musicFadeOut();
	const at = fading ? now + FADE : now + 0.05;
	if (!settings.sfx) return;
	if (won) Ending.play(ctx, ctx.destination, { ...ENDING, at });
	else Ending.sad(ctx, ctx.destination, { ...FAILING, at });
}

// The job over: the track playing fades out, and the player goes. Whether
// one was playing
function musicFadeOut() {
	if (!music.list.length && !music.td) return false;
	const ctx = musicAudio();
	if (ctx.state === "suspended") ctx.resume().catch(() => {});
	const now = ctx.currentTime;
	const fading = music.playing && music.segs.length > 0;
	if (fading) {
		Ending.fade(ctx, music.out, FADE);
		for (const s of music.segs) {
			s.src.onended = () => s.src.disconnect();
			s.src.stop(now + FADE);
		}
		music.segs = [];
	}
	musicClose();
	return fading;
}

// From the click that starts the job: the sound woken, to play by itself
function musicWake() {
	const ctx = musicAudio();
	if (ctx.state === "suspended") ctx.resume().catch(() => {});
}

function musicAdd(st) {
	const m = st.music;
	// A game whose music came while ZyperOS was written, made again by the
	// send that takes it: only its cover, which the send put in it
	const had = music.list.filter((t) => t.job === st.job);
	if (had.length) {
		if (m.cover) for (const t of had) { t.cover = m.cover; t.art = null; }
		if (m.cover && had.includes(music.list[music.index])) musicCover(music.list[music.index]);
		renderPlayer();
		renderMusicMenu();
		return;
	}
	const first = !music.list.length;
	m.tracks.forEach(([number, secs], n) => music.list.push({ hive: m.path, number, secs, name: st.name, n: n + 1, of: m.tracks.length, cover: m.cover, art: null, job: st.job }));
	if (first) {
		music.index = 0;
		musicCover(music.list[0]);
		if (settings.autoMusic && music.ctx && music.ctx.state === "running") musicPlayFrom(0, 0);
	}
	renderPlayer();
	renderMusicMenu();
	renderFoot();
}

// Every pack's music so far, to choose from: a pack's first track each
function renderMusicMenu() {
	const menu = $("player-menu");
	const packs = [];
	music.list.forEach((it, i) => { if (it.n === 1) packs.push(i); });
	const key = packs.length + ":" + music.index + ":" + packs.map((i) => music.list[i].art ? 1 : 0).join("");
	if (menu.dataset.key === key) return;
	menu.dataset.key = key;
	const now = music.list[music.index];
	menu.replaceChildren(...packs.map((i) => {
		const it = music.list[i];
		const b = document.createElement("button");
		b.setAttribute("role", "menuitem");
		b.dataset.at = i;
		b.classList.toggle("on", !!now && now.hive === it.hive);
		const art = it.art ? Object.assign(document.createElement("img"), { src: it.art, alt: "" }) : Object.assign(document.createElement("i"), { className: "none" });
		const name = document.createElement("span");
		name.textContent = it.name;
		const n = document.createElement("small");
		n.textContent = plural(it.of, "track", "tracks");
		b.append(art, name, n);
		return b;
	}));
}
function musicMenu(open) {
	const menu = $("player-menu");
	if (open == null) open = menu.hidden;
	if (open) renderMusicMenu();
	menu.hidden = !open;
	$("player-name").setAttribute("aria-expanded", String(open));
}
$("player-name").addEventListener("click", (e) => { e.stopPropagation(); musicMenu(); });
$("player-menu").addEventListener("click", (e) => {
	const b = e.target.closest("button[data-at]");
	if (!b) return;
	musicMenu(false);
	const to = +b.dataset.at;
	if (music.td) { music.td.closed = true; music.td = null; }
	musicPlayFrom(to, 0);
});
document.addEventListener("click", (e) => { if (!e.target.closest("#player-menu")) musicMenu(false); });
document.addEventListener("keydown", (e) => { if (e.key === "Escape" && !$("player-menu").hidden) musicMenu(false); });

// Scrubbing: dragging along the bar shows where it goes, and it plays from
// there when let go; the arrow keys move 5 seconds
let scrubbing = null;
function scrubAt(e) {
	const r = $("scrub").getBoundingClientRect(), it = music.list[music.index];
	return it ? Math.max(0, Math.min(1, (e.clientX - r.left) / r.width)) * it.secs : 0;
}
$("scrub").addEventListener("pointerdown", (e) => {
	if (!music.list[music.index]) return;
	$("scrub").setPointerCapture(e.pointerId);
	scrubbing = scrubAt(e);
	renderPlayer();
});
$("scrub").addEventListener("pointermove", (e) => { if (scrubbing != null) { scrubbing = scrubAt(e); renderPlayer(); } });
const scrubEnd = (e) => {
	if (scrubbing == null) return;
	const to = Math.min(scrubAt(e), music.list[music.index].secs - 0.1);
	scrubbing = null;
	if (music.playing) musicPlayFrom(music.index, to); else { music.cursor = to; renderPlayer(); }
};
$("scrub").addEventListener("pointerup", scrubEnd);
$("scrub").addEventListener("pointercancel", () => { scrubbing = null; renderPlayer(); });
$("scrub").addEventListener("keydown", (e) => {
	const by = e.key === "ArrowRight" ? 5 : e.key === "ArrowLeft" ? -5 : 0;
	if (!by || !music.list[music.index]) return;
	e.preventDefault();
	const to = Math.max(0, Math.min(musicPos() + by, music.list[music.index].secs - 0.1));
	if (music.playing) musicPlayFrom(music.index, to); else { music.cursor = to; renderPlayer(); }
});

// Its box art, as the page may show it (a data: URL; the page takes no others)
async function musicCover(it) {
	if (!it.cover || it.art) return;
	try {
		let b = await invoke("cover_bytes", { path: it.cover });
		if (!(b instanceof ArrayBuffer)) b = new Uint8Array(b).buffer;
		const url = await new Promise((ok) => { const r = new FileReader(); r.onload = () => ok(r.result); r.readAsDataURL(new Blob([b], { type: "image/png" })); });
		for (const x of music.list) if (x.cover === it.cover) x.art = url;
	} catch (e) { /* no cover: the plain square */ }
	renderPlayer();
}

// A track opened and read a piece at a time, as Beehive's loadTrack
function musicLoad(it) {
	const td = { it, chunks: [], starts: [], loaded: 0, done: false, closed: false, error: null };
	(async () => {
		let id = null;
		try {
			const r = await invoke("track_open", { path: it.hive, number: it.number });
			id = r.id;
			while (!td.done && !td.closed) {
				let data = await invoke("track_read", { id, frames: td.chunks.length ? PIECE : FIRST_PIECE });
				if (!(data instanceof ArrayBuffer)) data = new Uint8Array(data).buffer;
				if (td.closed) break;
				if (!data.byteLength) { td.done = true; break; }
				const f = new Float32Array(data), n = f.length / 2;
				const buf = musicAudio().createBuffer(2, n, RATE);
				buf.copyToChannel(f.subarray(0, n), 0);
				buf.copyToChannel(f.subarray(n), 1);
				td.starts.push(td.loaded);
				td.chunks.push(buf);
				td.loaded += n;
				musicFill();
			}
		} catch (e) {
			td.error = String(e);
		} finally {
			if (id !== null) invoke("track_close", { id });
		}
	})();
	return td;
}

// Schedules the decoded pieces back to back, a few seconds ahead
function musicFill() {
	const td = music.td;
	if (!td || !music.playing) return;
	const ctx = music.ctx;
	while (music.at < ctx.currentTime + AHEAD) {
		const frame = Math.floor(music.cursor * RATE + 1e-6);
		let ci = -1;
		for (let i = td.chunks.length - 1; i >= 0; i--) if (td.starts[i] <= frame) { ci = frame < td.starts[i] + td.chunks[i].length ? i : -1; break; }
		if (ci < 0) {
			// Its end: the next track when this one has played out
			if (td.done || td.error) {
				const end = Math.max(music.at, ctx.currentTime);
				if (!music.endTimer) music.endTimer = setTimeout(() => { music.endTimer = 0; musicSkip(1, true); }, (end - ctx.currentTime) * 1000);
			}
			return;
		}
		if (music.at < ctx.currentTime) music.at = ctx.currentTime + 0.02;
		const buf = td.chunks[ci], cs = td.starts[ci] / RATE;
		const dur = cs + buf.duration - music.cursor;
		if (dur <= 1e-5) { music.cursor = cs + buf.duration; continue; }
		const src = ctx.createBufferSource();
		src.buffer = buf;
		src.connect(music.an);
		src.start(music.at, music.cursor - cs, dur);
		music.segs.push({ src, start: music.at, end: music.at + dur, pos: music.cursor });
		music.at += dur;
		music.cursor += dur;
	}
}

function musicClear() {
	for (const s of music.segs) { try { s.src.stop(); } catch (e) { /* not started */ } s.src.disconnect(); }
	music.segs = [];
	clearTimeout(music.endTimer);
	music.endTimer = 0;
}

// Where in the track it is, in seconds
function musicPos() {
	if (!music.ctx || !music.segs.length) return music.cursor;
	const now = music.ctx.currentTime;
	const s = music.segs.find((x) => x.start <= now && now < x.end);
	if (s) return s.pos + (now - s.start);
	return now < music.segs[0].start ? music.segs[0].pos : music.cursor;
}

// Plays list item `index` from `pos` seconds
function musicPlayFrom(index, pos) {
	const ctx = musicAudio();
	musicClear();
	const it = music.list[index];
	if (!it) return;
	if (music.index !== index || !music.td) {
		if (music.td) music.td.closed = true;
		music.index = index;
		music.td = musicLoad(it);
		musicCover(it);
	}
	music.cursor = Math.max(0, Math.min(pos, it.secs));
	music.at = ctx.currentTime + 0.05;
	music.playing = true;
	// (at full level again, after an ending's fade)
	music.out.gain.cancelScheduledValues(ctx.currentTime);
	music.out.gain.setValueAtTime(1, ctx.currentTime);
	if (ctx.state === "suspended") ctx.resume();
	musicFill();
	musicTick();
	renderPlayer();
	// (the game playing marked in the list, whichever way it changed)
	if (state.queue) renderLanes();
	if (typeof danceUpdate === "function") danceUpdate();
}

function musicPause() {
	music.cursor = musicPos();
	musicClear();
	music.playing = false;
	renderPlayer();
	if (typeof danceUpdate === "function") danceUpdate();
}

// The track before or after; at the list's end it stops
function musicSkip(by, ended) {
	const to = music.index + by;
	if (to < 0) return musicPlayFrom(music.index, 0);
	if (to >= music.list.length) {
		if (ended) { musicPause(); music.cursor = 0; renderPlayer(); }
		return;
	}
	if (music.td) { music.td.closed = true; music.td = null; }
	if (music.playing) musicPlayFrom(to, 0);
	else { music.index = to; music.cursor = 0; musicCover(music.list[to]); renderPlayer(); }
}

// While it plays: the next pieces scheduled, and the time shown
function musicTick() {
	clearInterval(music.timer);
	music.timer = setInterval(() => {
		if (!music.playing) { clearInterval(music.timer); music.timer = 0; return; }
		musicFill();
		renderPlayer();
	}, 250);
}

// The job over: the music stops and the list goes
function musicClose() {
	if (!music.list.length && !music.td) return;
	musicClear();
	if (music.td) music.td.closed = true;
	music.td = null;
	music.list = [];
	music.index = -1;
	music.playing = false;
	music.cursor = 0;
	clearInterval(music.timer);
	music.timer = 0;
	renderPlayer();
	if (typeof danceUpdate === "function") danceUpdate();
}

const clock = (s) => Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0");
function renderPlayer() {
	const it = music.list[music.index];
	$("player").hidden = !it || state.screen !== "working";
	if (!it) return;
	$("player-name").textContent = it.name;
	const packs = new Set(music.list.map((x) => x.hive)).size;
	$("player-sub").textContent = "Track " + it.n + " of " + it.of + (packs > 1 ? " · " + packs + " games' music to choose from" : " · from its finished .hive");
	const at = scrubbing != null ? scrubbing : Math.min(musicPos(), it.secs);
	const share = (it.secs ? at / it.secs * 100 : 0) + "%";
	$("player-at").textContent = clock(at);
	$("player-len").textContent = clock(it.secs);
	$("player-bar").style.width = share;
	$("scrub-knob").style.left = share;
	$("scrub").setAttribute("aria-valuetext", clock(at) + " of " + clock(it.secs));
	$("player-art").hidden = !it.art;
	if (it.art && $("player-art").src !== it.art) $("player-art").src = it.art;
	$("player-none").hidden = !!it.art;
	const play = $("pl-play");
	play.classList.toggle("on", music.playing);
	play.title = music.playing ? "Pause" : "Play";
	play.setAttribute("aria-label", play.title);
	$("pl-prev").disabled = music.index <= 0 && at < 2;
	$("pl-next").disabled = music.index >= music.list.length - 1;
}
$("pl-play").addEventListener("click", () => music.playing ? musicPause() : musicPlayFrom(music.index, music.cursor));
$("pl-prev").addEventListener("click", () => musicPos() > 2 ? (music.playing ? musicPlayFrom(music.index, 0) : (music.cursor = 0, renderPlayer())) : musicSkip(-1));
$("pl-next").addEventListener("click", () => musicSkip(1));
for (const [id, by] of [["pl-rew", -10], ["pl-ff", 10]]) $(id).addEventListener("click", () => {
	const to = Math.max(0, Math.min(musicPos() + by, music.list[music.index].secs - 0.1));
	if (music.playing) musicPlayFrom(music.index, to); else { music.cursor = to; renderPlayer(); }
});
// ---- Add games: compressing and copying at once ------------------------
//
// Two panels (index.html, lanes): compressing, one game at a time, and
// copying, the games that need nothing first, then each compressed one as
// it is ready (main.rs, add_games). Each has its scene, what it is at, a bar
// for all of it and one for this game, its speed and time left, and its
// queue behind Details: a row a game, Waiting, then at work, then Done or
// Failed (games.rs's failed, by name, at the end). games-step names the
// game by its place in the picks

const Q_ICON = { wait: "○", run: "●", ok: "✓", bad: "✗" };
const LANES = ["make", "copy"];

function laneNew() {
	return { at: null, k: 0, n: 0, base: 0, bytes: 0, done: 0, total: 0, samples: [], shown: null, follow: false, open: false, over: false };
}

function queueStart(c) {
	state.queue = c.games.map((x) => ({ name: x.name, tag: x.tag, sub: SHELF_NAME[x.tag] + " · " + MAKE_NAME[x.make]
		+ (x.make === "hive" ? ", " + (QUALITY.find((q) => q.id === x.preset) || { name: "" }).name : ""),
		make: x.make !== "same", bytes: x.bytes || 0, mk: "wait", cp: "wait", share: 0 }));
	state.lanes = { make: laneNew(), copy: laneNew() };
	const making = state.queue.some((r) => r.make);
	$("lanes").hidden = !state.queue.length;
	$("lanes").classList.toggle("one", !making);
	$("lane-make").hidden = !making;
	for (const k of LANES) {
		$(k + "-rows").hidden = true;
		$(k + "-rows").scrollTop = 0;
		$(k + "-more").textContent = "Details…";
		$(k + "-more").setAttribute("aria-expanded", "false");
		$(k + "-all").style.width = "0";
		$(k + "-one").style.width = "0";
		$(k + "-figs").textContent = "";
	}
	for (const id of ["make-all-eta", "make-one-eta", "copy-all-eta"]) setEta(id, 0);
	$("make-now").textContent = "Starting";
	$("copy-head").textContent = "Copying to the card";
	$("copy-all").parentElement.classList.remove("busy");
	makeRested = false;
	$("copy-now").textContent = making ? "Waiting for a game to copy" : "Starting";
	renderLanes();
}

// A game's compressing done, on its row
function madeOk(r) {
	if (r.mk === "run") r.mk = "ok";
}

// A games stage, on its panel: a game starting to compress or to copy, or
// the BIOS files, covers and videos, box art at the end of the copy
function laneStep(st) {
	const q = state.queue, L = state.lanes;
	if (!q || !L) return;
	const r = st.job != null ? q[st.job] : null;
	if (st.stage === "make") {
		const before = L.make.at != null ? q[L.make.at] : null;
		if (before && before !== r) madeOk(before);
		if (!r) return;
		r.mk = "run";
		r.share = 0;
		L.make.at = st.job;
		L.make.k = st.index;
		L.make.n = st.total;
		$("make-now").textContent = r.name + " · " + (st.index + 1) + " of " + st.total;
		return renderLanes();
	}
	// The copy: the game before it done, this one at work
	const before = L.copy.at != null ? q[L.copy.at] : null;
	if (before && before !== r && before.cp === "run") before.cp = "ok";
	L.copy.at = r ? st.job : null;
	if (r) {
		// (a game copied the moment it is compressed: its compressing done;
		// one copied already, its box art after: still counted done)
		madeOk(r);
		if (r.cp !== "ok" && r.cp !== "bad") r.cp = "run";
		r.cpStage = st.stage;
	}
	if (st.stage === "wait") {
		$("copy-now").textContent = "Waiting for compression";
		figText("copy-figs", "");
		$("copy-one").style.width = "0";
		L.copy.bytes = 0;
		return renderLanes();
	}
	// While the copy waits for the compressing: the covers and videos of a
	// game on the card already, or its box art, in the copy's own lane
	if (st.stage === "side" || st.stage === "side-art") {
		$("copy-now").textContent = (st.stage === "side" ? "Covers and videos · " : "Box art · ") + st.name;
		figText("copy-figs", st.stage === "side" && st.total > 1 ? (st.index + 1) + " of " + st.total + " files" : "");
		$("copy-one").style.width = (st.total ? st.index / st.total * 100 : 0) + "%";
		L.copy.bytes = 0;
		return renderLanes();
	}
	if (st.stage === "send") {
		L.copy.base = L.copy.done;
		L.copy.bytes = st.bytes || 0;
		$("copy-one").style.width = "0";
		$("copy-now").textContent = (SHELF_NAME[r.tag] || r.tag) + " · " + r.name;
	} else {
		// After the games: covers and videos, box art, the BIOS files, a part
		// of its own, its bars from its own start (not the games' full bar)
		if (!L.copy.extras) {
			L.copy.extras = true;
			setEta("copy-all-eta", 0);
			$("copy-head").textContent = "Covers, videos and BIOS";
			figText("copy-figs", "");
			$("copy-all").style.width = "0";
		}
		const all = $("copy-all").parentElement;
		all.classList.toggle("busy", st.stage === "bios");
		if (st.stage === "bios") {
			$("copy-now").textContent = plural(st.total, "BIOS file", "BIOS files") + " into Bios";
			$("copy-one").style.width = "0";
		} else if (st.stage === "media") {
			const [k, n] = st.of || [0, 1];
			const part = st.total ? st.index / st.total : 0;
			$("copy-now").textContent = "Covers and videos for " + (SHELF_NAME[st.name] || st.name) + (n > 1 ? " · list " + (k + 1) + " of " + n : "");
			$("copy-all").style.width = (k + part) / n * 100 + "%";
			$("copy-one").style.width = part * 100 + "%";
			figText("copy-figs", st.index.toLocaleString() + " of " + st.total.toLocaleString() + " files");
		} else if (st.stage === "art") {
			$("copy-now").textContent = "Box art for " + st.name + " · " + (st.index + 1) + " of " + st.total;
			$("copy-one").style.width = "0";
		}
	}
	renderLanes();
}

// Its speed from the last few seconds: bytes a second
function laneRate(lane, x) {
	const now = performance.now();
	lane.samples.push([now, x]);
	while (lane.samples.length > 2 && now - lane.samples[0][0] > 4000) lane.samples.shift();
	const [t0, x0] = lane.samples[0];
	return now - t0 > 400 ? ((x - x0) * 1000) / (now - t0) : 0;
}

// Its bytes and speed (its time left is beside its bar: laneTimes)
function laneFigs(id, done, total, speed) {
	figText(id, MB(done) + " of " + MB(total) + " MB" + (speed > 0 ? " · " + (speed / 1e6).toFixed(1) + " MB/s" : ""));
}
// Each lane's figures line: what it moved, then its times left (setEta),
// as the write's line has them ("… · about 5 s left")
const FIGS = { "make-figs": { text: "", all: "", one: "" }, "copy-figs": { text: "", all: "", one: "" } };
function figText(id, text) {
	FIGS[id].text = text;
	laneFigsShow(id);
}
function laneFigsShow(id) {
	const f = FIGS[id];
	const t = [f.text, f.all && (f.all === "…" ? f.all : "about " + f.all + " left"), f.one && f.one !== "…" && "this game about " + f.one]
		.filter(Boolean).join(" · ");
	if ($(id).textContent !== t) $(id).textContent = t;
}

// ---- the lanes' times left --------------------------------------------------

// Compressing's speed: the bytes of game compressed so far (as they were
// before) over the time it has been compressing, a pause left out (the
// whole time, so a CD game, whose share moves only as each of its tracks
// is done, counts as it really goes). Copying's: the bytes on the card over
// the time spent copying them, the waits for the compressing left out (its
// progress comes a few times a second while it copies; a longer gap is a
// wait or a pause)
function makeClock(lane) {
	const now = performance.now();
	if (lane.t0 == null) lane.t0 = now;
	const paused = (lane.pausedMs || 0) + (compressPaused && lane.pauseAt != null ? now - lane.pauseAt : 0);
	return (now - lane.t0 - paused) / 1000;
}
function copyClock(lane, done) {
	const now = performance.now();
	if (lane.lastT != null && now - lane.lastT < 2000 && done >= lane.lastX) {
		lane.ms = (lane.ms || 0) + (now - lane.lastT);
		lane.moved = (lane.moved || 0) + (done - lane.lastX);
	}
	lane.lastT = now;
	lane.lastX = done;
	return lane.ms > 1500 && lane.moved > 0 ? lane.moved / (lane.ms / 1000) : 0;
}

// A time left, short, for beside a bar: "~40 s", "~12 min", "~1 h 5 min";
// "…" while there's no speed to go on yet
function shortTime(seconds) {
	if (seconds === 0) return "";
	if (!isFinite(seconds) || seconds < 0) return "…";
	if (seconds < 60) return "~" + Math.max(5, Math.round(seconds / 5) * 5) + " s";
	const m = Math.round(seconds / 60);
	return m < 60 ? "~" + m + " min" : "~" + Math.floor(m / 60) + " h " + (m % 60) + " min";
}
// A lane's time left ("make-all-eta", "make-one-eta", "copy-all-eta"),
// into its figures line
function setEta(id, seconds) {
	const t = shortTime(seconds);
	const [lane, which] = id.split("-");
	FIGS[lane + "-figs"][which] = t && t !== "…" ? t.slice(1) : t;
	laneFigsShow(lane + "-figs");
}

// Each lane's times, again: Compressing, all and this game; Copying, all:
// the bytes still to copy at the card's speed, or, while games are still
// being compressed, the compressing left and then about a game's copy,
// whichever is later
function laneTimes() {
	const q = state.queue, L = state.lanes;
	if (!q || !L) return;
	const mk = L.make, cp = L.copy;
	const making = q.some((x) => x.make) && !mk.over;
	if (making) {
		const rows = q.filter((x) => x.make);
		const all = rows.reduce((a, x) => a + x.bytes, 0);
		const done = rows.reduce((a, x) => a + (x.mk === "ok" || x.mk === "bad" ? x.bytes : x.mk === "run" ? x.bytes * x.share : 0), 0);
		const secs = makeClock(mk);
		const rate = secs > 3 && done > 0 ? done / secs : 0;
		const r = mk.at != null ? q[mk.at] : null;
		mk.left = rate ? (all - done) / rate : Infinity;
		setEta("make-all-eta", mk.left);
		setEta("make-one-eta", r && r.mk === "run" ? (rate ? r.bytes * (1 - r.share) / rate : Infinity) : 0);
	} else {
		mk.left = 0;
		setEta("make-all-eta", 0);
		setEta("make-one-eta", 0);
	}
	if (cp.extras || !cp.total) return setEta("copy-all-eta", cp.extras ? 0 : Infinity);
	const left = cp.total - cp.done;
	if (left <= 0) return setEta("copy-all-eta", 0);
	if (!cp.rate) return setEta("copy-all-eta", Infinity);
	const games = Math.max(1, q.filter((x) => x.cp !== "ok" && x.cp !== "bad" && x.cp !== "skip").length);
	setEta("copy-all-eta", Math.max(left / cp.rate, making ? mk.left + left / games / cp.rate : 0));
}

// The two progresses, on their panels. Compressing's is the games to make,
// a thousand each: in bytes, the games' sizes before, for its speed
function laneProgress(p) {
	const q = state.queue, L = state.lanes;
	if (!q || !L || !p.total) return;
	if (p.phase === "gamemake") {
		const lane = L.make;
		const r = lane.at != null ? q[lane.at] : null;
		if (r) {
			r.share = Math.max(0, Math.min(1, p.done / 1000 - lane.k));
			$("make-one").style.width = r.share * 100 + "%";
		}
		// The bar by bytes of game, as its time left counts them: a big CD
		// game moves it more than a small cartridge
		const rows = q.filter((x) => x.make);
		const all = rows.reduce((a, x) => a + x.bytes, 0);
		const done = rows.reduce((a, x) => a + (x.mk === "ok" || x.mk === "bad" ? x.bytes : x.mk === "run" ? x.bytes * x.share : 0), 0);
		const part = p.done >= p.total ? 1 : all ? done / all : p.done / p.total;
		$("make-all").style.width = part * 100 + "%";
		laneFigs("make-figs", done, all, laneRate(lane, done));
		laneTimes();
		if (beeOn) bee.progress(part);
		// All made: the bees' work is done, the copy goes on
		if (p.done >= p.total && !lane.over) {
			lane.over = true;
			if (r) madeOk(r);
			lane.at = null;
			$("make-now").textContent = "All compressed";
			figText("make-figs", "");
			// The bees' victory loop, then the finished meadow left still and
			// Zyper napping in front of it while the copy goes on
			if (beeOn) { bee.gameDone(); bee.finish(true); beeOn = false; frolic.cheer(); setTimeout(() => { if (lane.over) { makeRested = true; renderFoot(); } }, 3600); }
			step(sendOn ? "write" : "make");
			// (Add games' own job; an erase's headline is the write's)
			if (state.job && state.job.action === "games") gamesHead(state.job);
			renderFoot();
		}
		return renderLanesSoon();
	}
	if (p.phase === "gameart") {
		$("copy-all").parentElement.classList.remove("busy");
		$("copy-all").style.width = p.done / p.total * 100 + "%";
		return;
	}
	if (p.phase === "gamecopy") {
		const lane = L.copy;
		if (lane.extras) return;
		lane.done = p.done;
		lane.total = p.total;
		lane.rate = copyClock(lane, p.done) || lane.rate || 0;
		laneTimes();
		$("copy-all").style.width = p.done / p.total * 100 + "%";
		if (lane.bytes) $("copy-one").style.width = Math.min(1, (p.done - lane.base) / lane.bytes) * 100 + "%";
		laneFigs("copy-figs", p.done, p.total, laneRate(lane, p.done));
		if (sendOn) send.overall(p.done / p.total);
	}
}

// The times left again each second while games are added: between a CD
// game's progress, which comes as each of its tracks is done, time still
// passes
setInterval(() => { if (state.screen === "working" && state.queue) laneTimes(); }, 1000);

// The queue lists in view drawn at most once a frame
let lanesFrame = 0;
function renderLanesSoon() {
	if (!lanesFrame) lanesFrame = requestAnimationFrame(() => { lanesFrame = 0; renderLanes(); });
}

function renderLanes() {
	const q = state.queue;
	if (!q) return;
	const made = q.filter((r) => r.make);
	const count = (rows, key) => {
		const done = rows.filter((r) => r[key] === "ok").length, bad = rows.filter((r) => r[key] === "bad").length, left = rows.length - done - bad;
		return [done && done.toLocaleString() + " done", bad && bad + " failed", left && left.toLocaleString() + " to go"].filter(Boolean).join(" · ");
	};
	$("make-count").textContent = count(made, "mk");
	$("copy-count").textContent = count(q, "cp");
	for (const k of LANES) if (!$(k + "-rows").hidden) renderLaneRows(k);
}

// A queue draws only the rows in view, each at its place in a box as tall
// as the whole list, so two thousand games cost what a dozen do: a row's
// height and the gap under it (style.css, .q-row)
const Q_ROW = 46, Q_GAP = 4;
function renderLaneRows(kind) {
	const q = state.queue, lane = state.lanes[kind];
	const list = kind === "make" ? q.map((r, i) => i).filter((i) => q[i].make) : q.map((r, i) => i);
	const box = $(kind + "-rows");
	let space = box.firstElementChild;
	if (!space || !space.classList.contains("q-space")) { box.replaceChildren(); space = document.createElement("div"); space.className = "q-space"; box.append(space); }
	space.style.height = Math.max(0, list.length * (Q_ROW + Q_GAP) - Q_GAP) + "px";
	// The one at work in view, once when it changes (the player may scroll)
	const atPos = lane.at != null ? list.indexOf(lane.at) : -1;
	if (atPos >= 0 && (lane.follow || lane.shown !== lane.at)) {
		lane.shown = lane.at;
		lane.follow = false;
		box.scrollTop = atPos * (Q_ROW + Q_GAP) - box.clientHeight / 2 + Q_ROW / 2;
	}
	const first = Math.max(0, Math.floor(box.scrollTop / (Q_ROW + Q_GAP)) - 2);
	const last = Math.min(list.length, Math.ceil((box.scrollTop + (box.clientHeight || 200)) / (Q_ROW + Q_GAP)) + 2);
	const need = Math.max(0, last - first);
	while (space.children.length < need) {
		const r = document.createElement("div");
		r.innerHTML = '<span class="q-ic"></span><div class="q-name"><div></div><div class="q-sub"></div></div><div class="q-st"></div>';
		space.append(r);
	}
	while (space.children.length > need) space.lastChild.remove();
	// A game made into a .hive: click it to listen to it (its first track)
	const now = music.list[music.index];
	for (let k = 0; k < need; k++) {
		const i = list[first + k], x = q[i], el = space.children[k];
		const st = kind === "make" ? x.mk : x.cp;
		const can = music.list.some((t) => t.job === i);
		el.className = "q-row " + st + (can ? " can-play" : "") + (now && now.job === i ? " playing" : "");
		el.dataset.job = i;
		el.title = can ? (now && now.job === i ? "Playing now" : "Click to listen") : "";
		el.style.top = (first + k) * (Q_ROW + Q_GAP) + "px";
		el.style.setProperty("--sys", SYS_COLOR.get(x.tag) || "var(--text-dim)");
		el.querySelector(".q-ic").textContent = Q_ICON[st];
		el.querySelector(".q-name div").textContent = x.name;
		// (a game compressed: what it was, what it is now, and the share saved)
		const subEl = el.querySelector(".q-sub");
		if (st !== "bad" && x.sizes) {
			const [before, after] = x.sizes;
			const pct = before ? Math.round((1 - after / before) * 100) : 0;
			const saved = document.createElement("span");
			saved.className = "q-saved";
			saved.textContent = size(before) + " → " + size(after) + (pct > 0 ? " · saves " + pct + "%" : "");
			subEl.replaceChildren(x.sub + " · ", saved);
		} else subEl.textContent = st === "bad" ? x.why : x.sub;
		const stEl = el.querySelector(".q-st");
		if (kind === "make" && st === "run") {
			stEl.replaceChildren(Math.round(x.share * 100) + "%");
			const bar = document.createElement("div");
			bar.className = "q-mini";
			bar.innerHTML = '<i style="width:' + x.share * 100 + '%"></i>';
			stEl.append(bar);
		} else if (kind === "make") {
			stEl.textContent = st === "ok" ? "Compressed" : st === "bad" ? "Failed" : "Waiting";
		} else {
			stEl.textContent = st === "run" ? (x.cpStage === "art" ? "Box art" : "Copying")
				: st === "ok" ? (x.skipped ? "On the card, skipped" : "Done") : st === "bad" ? "Failed"
				: x.make && x.mk === "ok" ? "Compressed, to copy" : x.make ? "To compress" : "Waiting";
		}
	}
}

for (const k of LANES) {
	$(k + "-more").addEventListener("click", () => {
		const rows = $(k + "-rows");
		rows.hidden = !rows.hidden;
		$(k + "-more").textContent = rows.hidden ? "Details…" : "Hide details";
		$(k + "-more").setAttribute("aria-expanded", String(!rows.hidden));
		if (!rows.hidden && state.lanes) { state.lanes[k].follow = true; renderLaneRows(k); }
	});
	$(k + "-rows").addEventListener("scroll", () => renderLaneRows(k), { passive: true });
	$(k + "-rows").addEventListener("click", (e) => {
		const row = e.target.closest(".q-row.can-play");
		if (!row) return;
		const at = music.list.findIndex((t) => t.job === Number(row.dataset.job));
		if (at < 0) return;
		// (the click wakes the sound, as WebKit asks)
		musicWake();
		musicPlayFrom(at, 0);
	});
}

// The send's failures, on their rows: by name, compressing's or copying's
function laneFailed(failed) {
	const q = state.queue;
	if (!q) return;
	for (const [n, why] of failed || []) {
		const r = q.find((x) => x.name === n && x.cp !== "ok");
		if (!r) continue;
		if (r.make && r.mk !== "ok") r.mk = "bad"; else r.cp = "bad";
		if (r.mk === "bad") r.cp = "bad";
		r.why = why;
	}
	for (const r of q) { if (r.mk === "run") r.mk = "ok"; if (r.cp === "run") r.cp = "ok"; }
	renderLanes();
}

// A games stage's words, saying the read-back when the Review page's switch
// asked for it
function copyWords(phase) {
	return WORDS[phase][1] + (phase === "gamecopy" && state.games.checkCopies ? " Reads back each file and compares it before it is put in place." : "");
}

// The Done screen after games are added: Zyper flying through confetti, and
// three boxes, games added, the room compressing saved (what they were less
// what went on the card) where any was made, and the time it took
function doneScene(job, sent) {
	const boxes = [[sent.copied.toLocaleString(), sent.copied === 1 ? "game added" : "games added"]];
	const saved = sent.sourceBytes - sent.bytes;
	if (sent.made && saved > 0) boxes.push([size(saved), "saved by compressing"]);
	if (job.started) boxes.push([took(Date.now() - job.started), "start to finish"]);
	doneTiles(boxes);
}

// ZyperOS installed or updated (or its update copied to a Flash Drive):
// Zyper flies, with which ZyperOS, how much was written, and how long
function systemScene(job) {
	const boxes = [];
	if (job.release) boxes.push([job.release, "ZyperOS"]);
	if (job.written) boxes.push([size(job.written), job.action === "drive" ? "copied" : "written"]);
	if (job.started) boxes.push([took(Date.now() - job.started), "start to finish"]);
	doneTiles(boxes);
}

// The confetti, Zyper flying, and the tiles under the title: [value, what]
function doneTiles(boxes) {
	const colors = ["var(--mark)", "#f6b40f", "#7cc4e4", "#ff8a6e", "#c08cf0"];
	const conf = $("confetti");
	if (!conf.children.length) {
		for (let i = 0; i < 26; i++) {
			const p = document.createElement("i");
			p.style.left = (i * 37) % 100 + "%";
			p.style.background = colors[i % colors.length];
			p.style.animationDuration = 2 + (i % 5) * 0.4 + "s";
			p.style.animationDelay = (i % 7) * 0.3 + "s";
			conf.append(p);
		}
	}
	$("done-stage").hidden = false;
	$("zyper").hidden = true;
	const grid = $("finished-sum");
	grid.replaceChildren(...boxes.map(([n, what]) => {
		const d = document.createElement("div");
		const b = document.createElement("b");
		b.textContent = n;
		const s = document.createElement("span");
		s.textContent = what;
		d.append(b, s);
		return d;
	}));
	grid.hidden = false;
}

function took(ms) {
	const s = Math.max(1, Math.round(ms / 1000));
	return s < 60 ? s + " s" : s < 3600 ? Math.round(s / 60) + " min" : Math.floor(s / 3600) + " h " + Math.round(s % 3600 / 60) + " min";
}

function gamesStep(st) {
	if (st.stage === "made") return musicAdd(st);
	const q = state.queue;
	// Add games now, while ZyperOS is written: the compressing on its panel
	// only (the steps and Zyper's lane are the write's)
	const job = state.job || {};
	if (job.gamesNow && job.action !== "games" && (st.stage === "make" || st.stage === "sized")) {
		if (st.stage === "sized") { if (q && q[st.job]) q[st.job].sizes = st.sizes; renderLanes(); return; }
		// the bees over the compressing, as Add games has them: the day
		// moving with it, their ending when it's done (laneProgress), stopped
		// with the job (sceneStop)
		if (!beeOn) { bee.start(); beeOn = true; } else bee.gameDone();
		return laneStep(st);
	}
	// The copy after the write taking the games compressed while it was
	// written, all of them: their compressing is over, its panel left done
	if (st.stage === "make" && state.lanes && state.lanes.make.over) return;
	// A game the card has, skipped as asked: not compressed, not copied
	if (st.stage === "skipped") {
		const r = q && q[st.job];
		if (r) { r.cp = "ok"; r.skipped = true; r.make = false; renderLanes(); }
		return;
	}
	// A game's copy over: counted now (its row "bad" until the end says why)
	if (st.stage === "sent" || st.stage === "unsent") {
		const r = q && q[st.job];
		if (r && r.cp !== "bad") { r.cp = st.stage === "sent" ? "ok" : "bad"; renderLanes(); }
		return;
	}
	// A game just compressed: its real sizes, before and after, on its row
	if (st.stage === "sized") {
		if (q && q[st.job]) { q[st.job].sizes = st.sizes; renderLanes(); }
		return;
	}
	state.games.step = st;
	if (st.stage === "bios" && (!q || !q.length)) {
		$("phase").textContent = "Copying " + plural(st.total, "BIOS file", "BIOS files") + " to Bios";
		$("detail").textContent = "Copies to the card's Bios folder.";
		return;
	}
	laneStep(st);
	if (st.stage === "make") {
		if (!beeOn) { bee.start(); beeOn = true; frolic.start(); renderFoot(); }
		else { bee.gameDone(); frolic.cheer(); }
		return;
	}
	if (!sendOn && st.stage !== "wait") { send.start(q ? q.filter((r) => !r.skipped).length : st.total); sendOn = true; renderFoot(); }
	if (st.stage !== "wait") step("write");
	if (st.stage === "send") send.game(st.index);
}

function finish(f) {
	const job = state.job || {};
	// ZyperOS on the card, on to its games: the ending as it goes
	if (f.ok && (job.action === "fresh" || job.action === "update") && job.gamesNow) return chainGames();
	if (f.ok && job.action === "fresh" && !job.later && !job.skipped) { musicFinale(true); return toGames(); }
	if (job.action === "games") state.afterWrite = false;
	// The card, still in: the Eject button's (ejectRender), whatever the end
	const ejCard = job.card || selected();
	state.finishedEject = ejCard ? { id: ejCard.id, flash: job.action === "drive" || !!ejCard.flash_drive, ok: !!f.ok, done: false, error: "" } : null;
	const takeOut = job.action === "drive" || (ejCard && ejCard.flash_drive) ? "Eject the Flash Drive before you unplug the cable."
		: "Eject the card before you remove it.";
	const zy = $("zyper");
	zy.classList.remove("hop", "tilt");
	zy.hidden = false;
	$("done-stage").hidden = true;
	$("finished-sum").hidden = true;
	const head = $("finished-head");
	head.classList.remove("bad");
	const where = THE[job.device] || "the handheld";
	const yours = job.pico8 ? "your " + p8(job.pico8.version) : "";
	// Only an update's copies (into Bios/PICO-8, and PortMaster's file) are
	// on the card before its write
	const copied = [job.copied && yours, job.pmCopied && "PortMaster's file"].filter(Boolean);
	const onlyCopies = copied.length > 0 && job.action !== "games" && !job.wrote;
	const copiedLine = "Only " + copied.join(" and ") + (copied.length > 1 ? " were" : " was") + " copied.";
	const sent = state.games.copied;
	if (job.action === "games") {
		const flash = job.card && job.card.flash_drive;
		// Beehive's words for a send: what went, what was there, what failed
		const parts = [];
		if (sent && sent.copied) parts.push("Sent " + gamesN(sent.copied) + " (" + size(sent.bytes) + ")");
		if (sent && sent.made) parts.push(sent.made + " compressed");
		if (sent && sent.alreadyThere) parts.push(sent.alreadyThere + " already there");
		const md = sent && sent.media;
		const covers = (sent ? sent.covers : 0) + (md ? md.covers : 0);
		if (covers) parts.push(plural(covers, "cover", "covers") + " added");
		if (md && md.videos) parts.push(plural(md.videos, "video", "videos") + " added");
		if (md && md.entries) parts.push(plural(md.entries, "game list entry", "game list entries") + " merged");
		if (md && md.bytesBefore > md.bytesAfter) parts.push("covers and videos " + size(md.bytesBefore - md.bytesAfter) + " smaller");
		if (sent && sent.bios && sent.bios.length) parts.push(plural(sent.bios.length, "BIOS file", "BIOS files") + " copied");
		// PICO-8 and PortMaster: copied after the games, so on when it ended well
		const p8z = job.pico8 || job.gamesPico8, pmOn = job.portmaster || job.gamesPm;
		if (f.ok && p8z) parts.push("your " + p8(p8z.version) + " in Bios/PICO-8");
		if (f.ok && pmOn) parts.push("PortMaster's file in " + PM_FOLDER);
		const failed = sent ? sent.failed : [];
		// Games with no cover, and why: none that fits, or GitHub not reached
		const noCover = sent && sent.noCover && sent.noCover.length ? " No box art for " + sent.noCover.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		const biosLine = sent && sent.biosFailed && sent.biosFailed.length ? " Not copied to Bios: "
			+ sent.biosFailed.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		const mediaLine = md && md.failed && md.failed.length ? " Not copied: "
			+ md.failed.slice(0, 5).map(([n, why]) => n.split("/").pop() + " (" + why + ")").join("; ")
			+ (md.failed.length > 5 ? " and " + (md.failed.length - 5) + " more" : "") + "." : "";
		const asWas = md && md.asTheyWere && md.asTheyWere.length ? " Copied without compressing: "
			+ md.asTheyWere.slice(0, 3).map(([n, why]) => n.split("/").pop() + " (" + why + ")").join("; ")
			+ (md.asTheyWere.length > 3 ? " and " + (md.asTheyWere.length - 3) + " more" : "") + "." : "";
		const failLine = failed.length ? " " + plural(failed.length, "game", "games") + " couldn't be added: "
			+ failed.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		laneFailed(failed);
		if (sendOn) { if (f.ok && !failed.length) send.done(); else send.stop(f.ok ? "failed" : sent && (sent.cardRemoved || sent.cardFull) ? "removed" : "user"); }
		if (beeOn) { if (f.ok) bee.finish(); else bee.stop(); }
		beeOn = sendOn = false;
		makeRested = false;
		frolic.stop();
		if (f.ok) {
			head.textContent = takeOut;
			const biosOnly = sent && !sent.copied && sent.bios && sent.bios.length;
			$("finished-title").textContent = job.updated ? (sent && sent.copied ? "ZyperOS is updated and your games are copied" : "ZyperOS is updated")
				: job.installed ? (sent && sent.copied ? "ZyperOS and your games are on the card" : "ZyperOS is on the card")
				: biosOnly && !p8z && !pmOn ? "The BIOS files are on the card"
				: !sent || !sent.copied ? (p8z || pmOn ? [p8z && "PICO-8", pmOn && "PortMaster"].filter(Boolean).join(" and ") + (p8z && pmOn ? " are" : " is") + " on the card"
					: failed.length ? "No games were added" : "Already on the device")
				: "Your games have been added to your ZyperOS card.";
			$("finished-what").textContent = (parts.length ? parts.join(" · ") + "." : "") + failLine + biosLine + mediaLine + asWas + noCover
				+ (sent && sent.copied ? (flash ? " They're on their systems' shelves on " + where + "." : " Insert the card in " + where + " and turn it on: the games are on their systems' shelves.") : "");
			// Games on the card: Zyper flies, and what it came to
			if (sent && sent.copied) {
				doneScene(job, sent);
				zy.hidden = true;
			}
			state.games.scan = null;
			state.games.bios = {};
			state.games.biosFound = [];
			state.games.biosInfoFor = undefined;
			for (const id in state.usage) delete state.usage[id];
			state.games.biosSkip = new Set();
			void zy.offsetWidth;
			zy.classList.add(failed.length ? "tilt" : "hop");
		} else if (sent && sent.cardFull) {
			// The card filled up: stopped cleanly, the rest named
			$("finished-title").textContent = "The card is full";
			head.textContent = (parts.length ? parts.join(" · ") + " · " : "") + gamesN(sent.cardFull.length)
				+ (sent.cardFull.length === 1 ? " wasn't" : " weren't") + " copied: there's no room left for "
				+ (sent.cardFull.length === 1 ? "it" : "them") + ". Make room on the card, or use a bigger one, and add "
				+ (sent.cardFull.length === 1 ? "it" : "them") + " again.";
			head.classList.add("bad");
			$("finished-what").textContent = failLine.trim();
			zy.classList.add("tilt");
		} else if (sent && sent.cardRemoved) {
			// The card went away: when it is back, the rest can be sent
			$("finished-title").textContent = "The card was removed";
			head.textContent = (parts.length ? parts.join(" · ") + " · " : "") + gamesN(sent.cardRemoved.length)
				+ (sent.cardRemoved.length === 1 ? " wasn't" : " weren't") + " copied. Insert it again to continue.";
			head.classList.add("bad");
			$("finished-what").textContent = failLine.trim();
			state.games.rest = { card: job.card.id, picks: sent.cardRemoved.map((i) => state.games.lastPicks[i]), job };
			zy.classList.add("tilt");
		} else {
			$("finished-title").textContent = f.cancelled ? "Stopped" : "That didn't work";
			head.textContent = f.cancelled ? (parts.length ? "Stopped: " + parts.join(" · ") + "." : "Nothing was written.")
				: f.message || "Something went wrong.";
			head.classList.toggle("bad", !f.cancelled);
			$("finished-what").textContent = failLine.trim() + (failLine ? " " : "") + "A game cut short leaves nothing behind. Go back to add the remaining games.";
			state.games.scan = null;
			if (!f.cancelled) zy.classList.add("tilt");
		}
		$("finished-back").textContent = f.ok ? "Done" : "Back";
		renderRest();
		// The downloads it took are on the card now
		if (f.ok) for (const k of state.games.art.sent || []) state.games.art.dl.delete(k);
		state.games.art.sent = [];
		// The games copied: marked "just added" on Card, for this card
		if (sent && sent.copied && job.card) {
			const bad = new Set((failed || []).map((x) => Array.isArray(x) ? x[0] : x));
			state.games.just = new Set((job.games || []).filter((x) => !bad.has(x.name)).map((x) => x.tag + "\n" + x.name));
			state.games.justCard = job.card.id;
			state.games.justFirst = new Map();
		}
		state.finishedOk = !!f.ok;
		state.job = null;
		// (stopped by the player: neither)
		if (f.ok && sent && sent.copied && !failed.length) musicFinale(true);
		// Every game on the card (sent, or there already): nothing left to resume
		if (f.ok && !failed.length) sessionMark(false);
		else if (!f.ok && !f.cancelled) musicFinale(false);
		ejectRender();
		show("finished");
		return;
	}
	if (f.ok && job.action === "drive") {
		// The card stays in the handheld, its Flash Drive ejected with the
		// finished page's Eject
		head.textContent = takeOut;
		$("finished-title").textContent = "ZyperOS is ready to update";
		$("finished-what").textContent = "On " + where + ", open MENU > System Update, choose Install, then Restart Now. "
			+ "The games, music and saves are kept.";
		systemScene(job);
	} else if (f.ok) {
		head.textContent = takeOut;
		$("finished-title").textContent = job.action === "fresh" ? "ZyperOS is installed" : "ZyperOS is updated";
		$("finished-what").textContent = "Insert the card in " + where + " and turn it on."
			+ (job.action === "fresh" && job.later
				? " The first start sets up the card in about a minute. Then insert the card here again and choose"
					+ " Add games and more to copy games and files."
				: job.action === "fresh" ? " It starts directly into ZyperOS's setup."
				: " The games, music and saves are kept.")
			+ (job.board ? " If the screen stays black, pick another board and install again." : "");
		systemScene(job);
	} else if (f.cancelled && onlyCopies) {
		$("finished-title").textContent = "Stopped";
		head.textContent = copiedLine;
		$("finished-what").textContent = "The system on the card is unchanged. Go back to try again.";
	} else if (f.cancelled && !job.wrote) {
		$("finished-title").textContent = "Stopped";
		head.textContent = "Nothing was written.";
		$("finished-what").textContent = "The card is unchanged. Go back to try again.";
	} else if (f.cancelled) {
		$("finished-title").textContent = "Stopped partway";
		head.textContent = job.action === "fresh" ? "The card has no system on it now."
			: "The card won't start until the update is finished.";
		$("finished-what").textContent = job.action === "fresh" ? "Go back and install again to finish."
			: "Go back and update again. The games, music and saves are still there.";
	} else {
		$("finished-title").textContent = "That didn't work";
		head.textContent = f.message || "Something went wrong.";
		head.classList.add("bad");
		$("finished-what").textContent = job.action === "drive" ? "Nothing of the update is left on the card. Go back to try again."
			: job.wrote ? "Nothing on the card is to be trusted now. Go back and install again."
			: onlyCopies ? copiedLine + " The system on the card is unchanged. Go back to try again."
				: "Nothing was written to the card. Go back to try again.";
		zy.classList.add("tilt");
	}
	$("finished-back").textContent = f.ok ? "Done" : "Back";
	state.finishedOk = !!f.ok;
	state.job = null;
	// The system written (an erase and install, or an update by card or by
	// cable): the same ending as games added
	if (["fresh", "update", "drive"].includes(job.action) && !f.cancelled) musicFinale(!!f.ok);
	ejectRender();
	show("finished");
}

$("cancel").addEventListener("click", () => {
	$("cancel").disabled = true;
	$("phase").textContent = "Stopping";
	invoke("cancel");
});
// A send the card's removal stopped: once the card is back, Send the rest
// (Beehive's), the games not copied, as they were asked about
function renderRest() {
	const r = state.games.rest;
	const back = r && (state.cards || []).some((c) => c.id === r.card && c.volume);
	$("finished-rest").hidden = !back;
	if (back) $("finished-what").textContent = "The card is back: " + gamesN(r.picks.length) + " still to send.";
}
// The finished page's Eject: the card still in, ejected when the player
// says, the only eject there is. One that couldn't be says why, and stays
function ejectRender() {
	const e = state.finishedEject;
	const there = !!e && !e.done && (state.cards || []).some((c) => c.id === e.id);
	const b = $("finished-eject");
	b.hidden = !there;
	b.textContent = e && e.busy ? "Ejecting" : e && e.flash ? "Eject the Flash Drive" : "Eject the card";
	b.disabled = !!(e && e.busy);
	b.classList.toggle("go", !!e && e.ok);
	$("finished-back").classList.toggle("go", !there || !e.ok);
	const note = $("finished-ejected");
	const text = !e ? "" : e.error || (e.done && !e.ok ? (e.flash ? "The Flash Drive is ejected." : "The card is ejected.") : "");
	note.hidden = !text;
	note.textContent = text;
	note.classList.toggle("bad", !!(e && e.error));
}
$("finished-eject").addEventListener("click", async () => {
	const e = state.finishedEject;
	if (!e || e.busy) return;
	e.busy = true;
	e.error = "";
	ejectRender();
	try {
		await invoke("eject_card", { card: e.id });
		e.done = true;
		if (e.ok) $("finished-head").textContent = e.flash ? "The Flash Drive is ejected. You can unplug the cable."
			: "The card was safely ejected from your computer. You can remove it now.";
	} catch (err) {
		e.error = sentence(String(err));
	}
	e.busy = false;
	ejectRender();
});
$("finished-rest").addEventListener("click", () => {
	state.step = "review";
	show("main");
	render();
	begin();
});

// Done: the next card, for the same handheld. Back (a stop, a problem): the
// review again, every choice as it was
$("finished-back").addEventListener("click", () => {
	state.games.rest = null;
	state.deviceOk = state.device;
	if (state.finishedOk) {
		state.cardId = null;
		state.action = null;
		state.step = "card";
		state.reached = FLOW.indexOf("card");
	} else {
		state.step = "review";
		// The look was let go once games went on the card (finish): read
		// the folders again, for what is on the card now
		const g = state.games;
		if (applies("games") && g.paths.length && !g.scan && !g.scanning) scanGames();
	}
	state.eraseFor = null;
	show("main");
	render();
	refresh();
});

// ---- an image or a PICO-8 zip dropped on the window ----------------------

const isZip = (path) => /\.zip$/i.test(path || "");

function dropEvents(handler) {
	const wv = TAURI && TAURI.webview && TAURI.webview.getCurrentWebview && TAURI.webview.getCurrentWebview();
	if (wv && wv.onDragDropEvent) return wv.onDragDropEvent((e) => handler(e.payload));
	// Plain browser: nothing to drop paths from
}
dropEvents((p) => {
	if (state.screen !== "main") return;
	const games = state.step === "games";
	if (p.type === "enter" && p.paths && p.paths.length)
		$("drop-what").textContent = games ? "Drop your games to add them"
			: isZip(p.paths[0]) ? "Drop your PICO-8 zip to use it" : "Drop the card image to use it";
	if (p.type === "enter" || p.type === "over") $("drop").hidden = false;
	else $("drop").hidden = true;
	if (p.type !== "drop" || !p.paths || !p.paths.length) return;
	// On the Games step, anything dropped is where games are
	if (games) return addGamePaths(p.paths);
	// A .zip is the player's PICO-8; an .img or .img.xz the card image
	if (isZip(p.paths[0])) usePico8(p.paths[0]);
	else useImage(invoke("check_image", { path: p.paths[0] }), p.paths[0]);
});

// ---- the installer's own update ------------------------------------------
//
// One look on open (installer_update). Nothing shows while it runs, when this
// is the newest installer, or when GitHub can't be asked: a notice, never in
// the way. A newer one is a chip in the header:
// - "Update to 1.0.7" where the installer can replace itself (macOS, Windows):
//   it downloads the new one and checks its signature ("Downloading 1.0.7 ·
//   42%", a line under the words), then waits for "Restart to update", so it
//   never restarts under the hand. That click puts the new one in place and
//   opens it.
// - "Installer 1.0.7 is out" where it can't (Linux's packages; a Mac app
//   macOS runs from a read-only copy, when the original can't be found): the
//   releases page, as before.
// - An update that didn't work says so, and its click is the releases page
//   too.
// Never during a write: the chip is hidden on the working screen, and the app
// refuses to restart while a card is being written.

const update = { state: null, version: null, part: null, error: null, why: null };

function renderUpdate() {
	const chip = $("newer");
	const u = update;
	chip.hidden = !u.state || state.screen === "working";
	if (!u.state) return;
	const v = u.version;
	chip.classList.toggle("ready", u.state === "ready");
	chip.classList.toggle("failed", u.state === "failed");
	chip.classList.toggle("loading", u.state === "downloading");
	chip.disabled = u.state === "downloading" || u.state === "installing";
	chip.style.setProperty("--part", (u.part || 0) * 100 + "%");
	chip.textContent = {
		available: "Update to " + v,
		downloading: "Downloading " + v + (u.part != null ? " · " + Math.floor(u.part * 100) + "%" : ""),
		ready: "Restart to update",
		installing: "Installing " + v,
		failed: "Couldn't update · Get " + v + " on GitHub",
		page: "Installer " + v + " is out",
	}[u.state];
	chip.title = {
		available: "Downloads ZyperOS Installer " + v + ", checks its signature, then asks to restart into it.",
		downloading: "The card choices still work meanwhile.",
		ready: "ZyperOS Installer " + v + " is downloaded and its signature checked. Restart to use it.",
		installing: "",
		failed: u.error || "",
		page: u.why || "Opens the releases page, to download it.",
	}[u.state];
}

async function downloadUpdate() {
	update.state = "downloading";
	update.part = null;
	renderUpdate();
	try {
		await invoke("download_update");
		update.state = "ready";
	} catch (e) {
		update.state = "failed";
		update.error = String(e);
	}
	renderUpdate();
}

async function restartToUpdate() {
	update.state = "installing";
	renderUpdate();
	render();
	try {
		// Ends this window when it works
		await invoke("restart_to_update");
	} catch (e) {
		// A card being written: the restart waits for it, still offered
		if (/being written/.test(String(e))) update.state = "ready";
		else { update.state = "failed"; update.error = String(e); }
	}
	renderUpdate();
	render();
}

$("newer").addEventListener("click", () => {
	switch (update.state) {
	case "available": return downloadUpdate();
	case "ready": return restartToUpdate();
	case "failed": case "page": return invoke("open_installer_releases");
	}
});
listen("update-progress", (e) => {
	if (update.state !== "downloading") return;
	update.part = e.payload.total ? Math.min(1, e.payload.done / e.payload.total) : null;
	renderUpdate();
});

async function findUpdate() {
	let offer = null;
	try { offer = await invoke("installer_update"); } catch (_) { return; }
	if (!offer) return;
	update.version = offer.version;
	update.why = offer.why || null;
	update.state = offer.in_place ? "available" : "page";
	renderUpdate();
}

// ---- the handheld's model ------------------------------------------------
//
// The handheld the card is for, as zyperos.com shows it, from the site's own
// files: its renderer (3d/pixel2.js), each handheld's model and poster, the
// ZyperOS screen the site puts on it, and the list that frames and lights
// each one (3d/devices.json), all copied from site/ by tools/site-3d.py. On
// the Handheld step each card has its poster, all to scale, and the chosen
// card's picture is its model; no other step has one. In its card it turns
// slowly, as on the site: a drag turns it,
// a hover pauses it, and reduced motion, a hidden window or a model out of
// sight stop it. One canvas and one WebGL context, moved to where the model
// is: three.js and each model are loaded the first time they are needed,
// then kept (pixel2.js's show()). The poster shows until the model draws,
// and stays when the web view has no WebGL or a model can't load: the window
// never waits for it.

const site = {
	// The site's list by id, once it is read; null until then, and when it
	// can't be: the cards have only their names then
	info: null,
	// The view (pixel2.js's mount()) once it is up, and its promise meanwhile
	view: null,
	mounting: null,
	// Handhelds whose model can't be drawn here: their poster stays
	broken: new Set(),
	// The handheld asked for, and the one the view shows
	shown: null,
	drawn: null,
};

// A handheld's poster frame and the body in it, in millimetres, as
// mk/site_devices.py's frame() has them, for the pictures to scale
function frameOf(d) {
	const [pw, ph] = d.model.poster_px;
	const fh = d.model.frame_mm;
	return { fw: fh * pw / ph, fh, bw: d.size_mm[0], bh: d.size_mm[1], ratio: pw / ph };
}
// The screen the site's model shows first (site/landing.js, shot()): the
// handheld's own home capture, or the page's own. From pixel2.js's folder
function homeShot(d) {
	const name = (d.swap && d.swap.systems) || "systems";
	return "img/" + (d.captures ? d.captures + "/" : "") + name + ".png";
}

// The site's list: each card's poster
async function readSite() {
	try {
		const r = await fetch("3d/devices.json");
		if (!r.ok) return;
		site.info = Object.fromEntries((await r.json()).devices.map((d) => [d.id, d]));
		state.siteTests = Object.values(site.info).filter((d) => d.test).map((d) => d.id);
	} catch (_) { return; }
	for (const b of document.querySelectorAll("[data-group=device] [data-value]")) {
		const d = site.info[b.dataset.value];
		if (!d) continue;
		const shot = b.querySelector(".shot");
		const img = document.createElement("img");
		img.className = "pick-poster";
		img.src = "3d/" + d.model.poster;
		img.alt = "";
		img.draggable = false;
		shot.replaceChildren(img);
		b.classList.add("pictured");
	}
	render();
}

// The model is in the hero's picture on the Handheld step; nowhere else. It
// shows once that handheld's model has drawn, over its poster
const modelCanvas = document.createElement("canvas");
modelCanvas.id = "model-canvas";
modelCanvas.setAttribute("role", "img");
function renderModel() {
	const id = state.device;
	const d = id && site.info ? site.info[id] || null : null;
	if (!d) {
		$("hero").classList.remove("ready");
		return;
	}
	if (state.screen !== "main" || state.step !== "device") return;
	if (site.shown !== id) {
		site.shown = id;
		modelCanvas.setAttribute("aria-label", d.model.label + " running ZyperOS. Drag it to turn it.");
		drawModel(id, d);
	}
	const host = $("hero-shot");
	if (modelCanvas.parentNode !== host) host.append(modelCanvas);
	$("hero").classList.toggle("ready", site.drawn === id);
	// The card's name says it all
	modelCanvas.setAttribute("aria-hidden", "true");
	if (site.view) site.view.setFrameRate(0);
}

async function drawModel(id, d) {
	if (site.broken.has(id)) return;
	const options = { glb: d.model.glb, frameMm: d.model.frame_mm, studio: d.model.studio, shots: [homeShot(d)] };
	try {
		if (!site.view) {
			site.mounting = site.mounting || import("./3d/pixel2.js")
				.then((m) => m.mount(modelCanvas, options));
			site.view = await site.mounting;
		}
		if (!(await site.view.show(options))) return;
	} catch (_) {
		// No WebGL, no import maps, or a model that can't load: its poster
		site.mounting = null;
		site.broken.add(id);
		return;
	}
	if (site.shown !== id) return;
	site.drawn = id;
	renderModel();
}

// Arrow keys go from card to card; Enter or Space chooses the one in focus
document.querySelector("[data-group=device]").addEventListener("keydown", (e) => {
	const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
	if (!step) return;
	const picks = [...document.querySelectorAll("[data-group=device] [data-value]")].filter((b) => !b.hidden);
	const i = picks.indexOf(document.activeElement);
	if (i < 0) return;
	e.preventDefault();
	picks[(i + step + picks.length) % picks.length].focus();
});


// ---- Zyper -----------------------------------------------------------------

// His poses, as tools/installer-zyper.py draws them into zyper/: how many
// frames each has and how long a frame shows, ms. An <img data-zy="pose">
// on screen goes through them; with less motion asked for, its first stays
const ZYPER = {
	walk: [8, 110], "carry-card": [8, 110], "carry-game": [8, 110], run: [8, 70], wag: [6, 110],
	sleep: [6, 400], fly: [6, 90], jump: [8, 70], dig: [6, 90], tired: [6, 320],
};
const stillZyper = matchMedia("(prefers-reduced-motion: reduce)");
setInterval(() => {
	if (stillZyper.matches) return;
	const now = performance.now();
	for (const img of document.querySelectorAll("img[data-zy]")) {
		if (!img.offsetParent) continue;
		const [n, ms] = ZYPER[img.dataset.zy];
		const src = "zyper/" + img.dataset.zy + "-" + Math.floor(now / ms) % n + ".svg";
		if (img.getAttribute("src") !== src) img.setAttribute("src", src);
	}
}, 40);


// ---- hover boxes -----------------------------------------------------------

// What each control does, where its own code gives it no hover text
const TIPS = [
	["#src-files", "Add the folders or files your games are in, see them, or remove one."],
	["#src-bios", "BIOS files the selected games need, those already on the card, and optional ones."],
	["#src-media", "Box art, videos and game details to copy to the card with the games."],
	["[data-addmenu]", "Add game folders (every game inside them) or single game files."],
	["#games-folders", "Choose folders: every game inside them is listed."],
	["#games-files", "Choose single game files."],
	["#game-sources [data-path]", "Remove from the list. Nothing is deleted."],
	['[data-media="details"]', "Copy game names, descriptions and other details from gamelist.xml files in the added game folders to the card."],
	['[data-media="covers"]', "Copy box art images found in the added game folders to the card."],
	['[data-media="videos"]', "Copy video previews found in the added game folders to the card."],
	['[data-view="add"]', "Games in the added folders and files, to copy to the card."],
	['[data-view="card"]', "Games already on the card."],
	["#gt-search", "Show only games whose name contains this text."],
	["#gt-hide-there", "Hide games that are already on the card."],
	["#bios-all", "BIOS files no selected game needs. Some games use them when present."],
	["#next", "Go on to the next step."],
	["#back", "Back to the step before."],
];
function applyTips(root) {
	for (const [q, t] of TIPS) {
		for (const el of root.querySelectorAll(q)) if (!el.title && !el.dataset.tip) el.title = t;
	}
	// A media row's name says what its switch does
	for (const row of root.querySelectorAll(".media-row")) {
		const sw = row.querySelector(".sw"), nm = row.querySelector(".media-name");
		if (sw && nm) nm.dataset.tip = sw.title || sw.dataset.tip || "";
	}
}
// The browser's own hover box never shows: every title, set at load, by a
// redraw or on a new row, becomes this box's text at once, shown after a
// second, one at a time
const untitle = (n) => {
	if (n.nodeType !== 1) return;
	for (const el of [n, ...n.querySelectorAll("[title]")]) {
		if (!el.hasAttribute("title")) continue;
		const t = el.getAttribute("title");
		if (t) {
			el.dataset.tip = t;
			// (still named for a screen reader where it had no other name)
			if (!el.hasAttribute("aria-label") && !el.textContent.trim()) el.setAttribute("aria-label", t);
		} else delete el.dataset.tip;
		el.removeAttribute("title");
	}
};
const tip = document.createElement("div");
tip.className = "tip";
tip.setAttribute("role", "tooltip");
tip.hidden = true;
document.body.append(tip);
let tipT = 0, tipEl = null;
function tipHide() { clearTimeout(tipT); tip.hidden = true; tipEl = null; }
function tipArm(el) {
	if (el === tipEl) return;
	tipHide();
	if (!el || !el.dataset.tip) return;
	tipEl = el;
	tipT = setTimeout(() => {
		if (!el.isConnected || !el.dataset.tip) return;
		tip.textContent = el.dataset.tip;
		tip.hidden = false;
		const r = el.getBoundingClientRect(), t = tip.getBoundingClientRect();
		const below = r.bottom + 6 + t.height < innerHeight;
		tip.style.left = Math.max(6, Math.min(innerWidth - t.width - 6, r.left + r.width / 2 - t.width / 2)) + "px";
		tip.style.top = (below ? r.bottom + 6 : r.top - 6 - t.height) + "px";
	}, 1000);
}
function tipsStart() {
	applyTips(document.body);
	untitle(document.body);
	new MutationObserver((ms) => {
		for (const m of ms) {
			if (m.type === "attributes") untitle(m.target);
			else m.addedNodes.forEach((n) => { if (n.nodeType === 1) { applyTips(n.parentNode || n); untitle(n); } });
		}
	}).observe(document.body, { subtree: true, childList: true, attributes: true, attributeFilter: ["title"] });
	document.addEventListener("mouseover", (e) => tipArm(e.target.closest("[data-tip]")));
	document.addEventListener("focusin", (e) => { if (e.target.matches(":focus-visible")) tipArm(e.target.closest("[data-tip]")); });
	for (const ev of ["mousedown", "keydown", "scroll", "focusout"]) document.addEventListener(ev, (e) => { if (ev !== "keydown" || e.key !== "Shift") tipHide(); }, true);
}
tipsStart();

// ---- start ---------------------------------------------------------------

// Which ZyperOS the release row installs, and for which devices, asked once;
// again every half minute while GitHub can't be reached. No release at all:
// the image file is the way, and is chosen.
async function findRelease() {
	try {
		const latest = await invoke("latest_zyperos");
		state.release = latest.version;
		state.devices = latest.devices;
		state.releaseError = null;
	} catch (e) {
		state.releaseError = String(e);
		if (state.source === "release") state.source = "file";
		if (!/no release/.test(state.releaseError)) setTimeout(findRelease, 30000);
	}
	if (state.screen === "main") render();
}

// PortMaster's latest release, for its row: asked once, and again when the
// row is turned on while GitHub hasn't answered
let pmAsked = 0;
async function findPortMaster() {
	const ask = ++pmAsked;
	state.pmError = null;
	try {
		const r = await invoke("portmaster_latest");
		if (ask !== pmAsked) return;
		state.pmRelease = r;
	} catch (e) {
		if (ask !== pmAsked) return;
		state.pmError = String(e);
	}
	if (state.screen === "main") render();
}

// What a look through the folders is doing now, a count that moves at
// every stage (games.rs's ScanProgress): finding files, reading each game
// found, then sorting them and looking at the card
// The folders still to look through, as main.rs counts them down: said
// where there was more than one
function foldersText() {
	const g = state.games;
	if (!(g.foldersAll > 1) || g.foldersLeft == null) return "";
	return g.foldersLeft > 1 ? " · " + g.foldersLeft + " folders left" : " · last folder";
}

function scanText(p) {
	return scanStage(p) + foldersText();
}

function scanStage(p) {
	if (!p || p.stage === "looking") return "Looking through your folders · " + ((p && p.files) || 0).toLocaleString() + " files found so far.";
	// (led by the system of the game at, where the look knows it)
	const sys = p.system ? (SHELF_NAME[p.system] || p.system) + " · " : "";
	const of = p.total ? " · " + (p.done + 1).toLocaleString() + " of " + p.total.toLocaleString() : "";
	if (p.stage === "reading") return sys + "Reading your games" + of + " · " + p.name;
	if (p.stage === "checking") return sys + "Checking which games your card has already" + of;
	if (p.stage === "media") return sys + "Finding covers and videos" + of + ". This can take a while.";
	// multi-disc games joined, and all of them sorted by name, at once
	return "Processing " + gamesN(p.games) + ".";
}

// The look's stage as it began, to say how long the rest takes: its count
// then and when, from which its pace (stages with a count of a total only)
function scanPace(p) {
	const g = state.games, now = Date.now();
	if (!g.pace || g.pace.stage !== p.stage) g.pace = { stage: p.stage, at: now, from: p.done || 0 };
	const went = p.done - g.pace.from, took = (now - g.pace.at) / 1000;
	return p.total && went >= 3 && took >= 1.5 ? ((p.total - p.done) * took) / went : 0;
}

// The covers and videos look, in their pane, while the table is up: how far
// it has got, and about how long is left
function renderMediaLooking() {
	const g = state.games, p = g.progress;
	const box = $("media-looking");
	box.hidden = !g.mediaLooking;
	if (!g.mediaLooking) return;
	const counted = !!(p && p.stage === "media" && p.total);
	$("media-looking-what").textContent = counted
		? "Finding them · " + (p.done + 1).toLocaleString() + " of " + gamesN(p.total) + foldersText() + eta(scanPace(p))
		: "Finding them" + foldersText();
	const bar = $("media-looking-bar");
	bar.parentElement.classList.toggle("unknown", !counted);
	bar.style.width = counted ? ((p.done + 1) / p.total * 100) + "%" : "";
}

// Please wait, where the games will be: the look's stage, its bar, about how
// long is left, with Zyper digging
function renderWait() {
	const g = state.games, p = g.progress;
	const box = $("games-wait");
	box.hidden = !g.scanning;
	if (!g.scanning) return;
	const stage = (p && p.stage) || "looking";
	const counted = stage === "reading" || stage === "checking" || stage === "media";
	$("wait-title").textContent = "Please wait: " + (stage === "looking" ? "finding your games"
		: stage === "reading" ? "reading your games" : stage === "checking" ? "checking your card"
		: stage === "media" ? "finding covers and videos" : "almost there");
	$("wait-what").textContent = scanText(p) + (counted ? eta(scanPace(p)) : "");
	const bar = $("wait-bar");
	bar.parentElement.classList.toggle("unknown", !counted);
	bar.style.width = counted ? ((p.done + 1) / p.total * 100) + "%" : "";
}

listen("progress", (e) => progress(e.payload));
listen("scan-folders", (e) => {
	const g = state.games;
	g.foldersLeft = e.payload;
	if (g.foldersAll == null) g.foldersAll = e.payload;
	if (state.step === "games") renderWait();
});
// The card changed under the installer: the page asks to read it again
listen("card-changed", () => {
	state.games.cardChanged = true;
	render();
});
listen("pm-prefetch", (e) => {
	// (one stopped since says nothing)
	if (!state.pmFetchOn) return;
	state.pmFetch = e.payload;
	renderStatus();
});
listen("prefetch", (e) => {
	// one stopped since (another handheld picked) says nothing
	if (e.payload.image !== state.prefetchFor || state.prefetch === null && state.screen !== "main") return;
	const p = e.payload;
	if (!state.prefetch || !state.prefetch.at || p.done < state.prefetch.from) p.at = Date.now(), p.from = p.done;
	else p.at = state.prefetch.at, p.from = state.prefetch.from;
	state.prefetch = p;
	renderStatus();
	renderReviewDl();
});
listen("scanning", (e) => {
	state.games.progress = e.payload;
	if (state.step === "games") { renderWait(); renderMediaLooking(); }
});
listen("games-copied", (e) => { state.games.copied = e.payload; });
listen("games-step", (e) => gamesStep(e.payload));
listen("finished", (e) => finish(e.payload));
// The version, and a test build's number (main.rs, test_build): "1.0.6 · test 2"
if (TAURI) Promise.all([TAURI.app.getVersion(), invoke("test_build").catch(() => null)])
	.then(([v, test]) => { $("ver").textContent = test ? v + " · test " + test : v; });
findUpdate();
findRelease();
findPortMaster();
readSite();
for (const d of DEVICES.filter((d) => d.boards)) {
	invoke("boards", { device: d.id }).then((boards) => { state.boards[d.id] = boards; render(); }, () => {});
}
if (lastHandheld()) setDevice(lastHandheld(), false);
render();
refresh();
setInterval(refresh, 2000);
sessionLaunch();

// ---- sessions ----------------------------------------------------------------

// The Add games session, kept as the player goes (session.rs), so a quit
// or a crash loses nothing: the handheld, the card (its games partition's
// id, so the same card is known again), the folders, the games selected and
// each game's shelf and own choice (by where it is: numbers change from
// one look to the next), the BIOS picks, and the compress and send
// choices. `unfinished` from a send's start till every game is on the
// card. At launch an unfinished one is asked about (Resume, Start fresh);
// any other is a quiet link on the first page
const SESSION_V = 1;

function sessionCard(c) {
	return { name: c.name, size: c.size_bytes, volume: c.volume_id || null };
}
// The card the session was for: by its games partition's id; one with no
// id to read (none was read then) by its name and size
function sameCard(want, c) {
	if (!want || !c || !c.volume) return false;
	return want.volume ? c.volume_id === want.volume : c.name === want.name && c.size_bytes === want.size;
}
// A card known again once taken out and put back (its disk's name, disk4,
// can go to the next card put in)
function cardKey(c) {
	return c.volume_id || c.name + " " + c.size_bytes;
}
function sessionCardName(want) {
	return (want.name || "the card") + ", " + size(want.size);
}

// What is chosen now, or null when there is no Add games session to keep
function sessionNow() {
	const g = state.games, card = selected();
	if (state.action !== "games" || !g.paths.length || !card || !g.scan || g.scanning) return null;
	const at = new Map(g.scan.games.map((x) => [String(x.id), x.path]));
	const byPath = (o) => Object.fromEntries(Object.entries(o).map(([id, v]) => [at.get(id), v]).filter(([p]) => p));
	return {
		v: SESSION_V, unfinished: state.session.unfinished, at: Date.now(),
		device: state.device, board: state.board, card: sessionCard(card),
		paths: g.paths, ticked: [...g.on].map((id) => at.get(String(id))).filter(Boolean),
		shelf: byPath(g.shelf), own: byPath(g.own), bios: g.bios, biosSkip: [...g.biosSkip], biosAll: g.biosAll,
		compress: g.compress, make: g.make, preset: g.preset, keep: g.keep, keepDir: g.keepDir,
		media: g.media, checkCopies: g.checkCopies, hideThere: g.hideThere,
	};
}

function sessionWrite(s, now) {
	const text = JSON.stringify(now);
	if (text === s.last) return;
	s.last = text;
	s.saved = now;
	invoke("session_save", { text }).catch((e) => console.error("Keeping the session: " + e));
}

// After each render: the session kept when it changed, and a resume
// carried along (the card found, the look done)
function sessionTick() {
	const s = state.session;
	const offer = !s.held && s.offer && !s.resume && state.step === "device" && !state.deviceByHand;
	$("restore-last").hidden = !offer;
	if (offer) {
		const when = new Date(s.offer.at).toLocaleDateString(undefined, { month: "short", day: "numeric" });
		$("restore-last-what").textContent = gamesN((s.offer.ticked || []).length) + " for " + sessionCardName(s.offer.card) + ", " + when + ".";
		// The games compressed for it and kept, with a way to delete them
		if (s.kept === undefined) {
			s.kept = null;
			invoke("made_kept").then((b) => { s.kept = b; render(); }, (e) => { s.kept = null; console.error("Measuring the kept games: " + e); });
		}
	}
	$("restore-kept").hidden = !(offer && s.kept);
	if (offer && s.kept) $("restore-kept-what").textContent = s.keptError ? "Its compressed games, " + size(s.kept) + ", couldn't be deleted: " + sentence(s.keptError)
		: "Its compressed games are kept for it, " + size(s.kept) + ".";
	// Waiting for the card: Zyper says so (renderCardSay, the empty
	// list's words), and these answer him
	const waiting = resuming();
	$("resume-card").hidden = !waiting || state.step !== "card";
	$("resume-card-other").hidden = !waiting || !wrongCards(waiting);
	if (s.held) return;
	if (s.resume) return resumeStep();
	const now = sessionNow();
	if (!now) return;
	// The player's own new session: the last is no longer offered
	s.offer = null;
	sessionWrite(s, now);
}

// A send of it starting (unfinished) or every game on the card
function sessionMark(unfinished) {
	const s = state.session;
	s.unfinished = unfinished;
	const now = sessionNow() || (s.saved && { ...s.saved, unfinished });
	if (now) sessionWrite(s, now);
}

async function sessionLaunch() {
	const s = state.session;
	let saved = null;
	try {
		const text = await invoke("session_load");
		saved = text ? JSON.parse(text) : null;
	} catch (e) {
		console.error("Reading the last session: " + e);
	}
	if (!saved || saved.v !== SESSION_V || !(saved.paths || []).length || !saved.card) {
		s.held = false;
		return render();
	}
	s.saved = saved;
	if (!saved.unfinished) {
		s.held = false;
		s.offer = saved;
		return render();
	}
	const n = (saved.ticked || []).length;
	const lines = [
		"Adding " + gamesN(n) + " to " + sessionCardName(saved.card) + (DEVICE[saved.device] ? ", for " + THE[saved.device] : "") + ".",
		"It stopped before every game was on the card. Resume continues where it left off: games already on the card are skipped, and games already compressed aren't compressed again.",
	];
	$("resume-what").replaceChildren(...lines.map((t) => Object.assign(document.createElement("span"), { className: "line", textContent: t })));
	$("resume-ask").hidden = false;
	$("resume-go").focus();
}

$("resume-go").addEventListener("click", () => {
	$("resume-ask").hidden = true;
	sessionRestore(state.session.saved, true);
});
$("resume-fresh").addEventListener("click", () => {
	$("resume-ask").hidden = true;
	sessionFresh();
});
$("restore-last-go").addEventListener("click", () => {
	sfx("next");
	sessionRestore(state.session.offer, false);
});
$("resume-card-fresh").addEventListener("click", () => sessionFresh());
// The kept games deleted, the session's choices kept: a restore compresses
// them again
$("restore-kept-delete").addEventListener("click", async () => {
	const s = state.session;
	try {
		await invoke("made_clear");
		s.kept = 0;
		s.keptError = null;
	} catch (e) {
		s.keptError = String(e);
	}
	render();
});
// The card in isn't the one: out with it, and the next one put in looked at
$("resume-card-other").addEventListener("click", () => {
	const r = state.session.resume;
	if (!r) return;
	for (const c of state.cards) r.tried.add(cardKey(c));
	state.cardId = null;
	render();
});

// Start fresh: nothing chosen, the session gone, and the games the cache
// compressed for it (never a folder kept)
function sessionFresh() {
	const s = state.session, g = state.games;
	s.held = false;
	s.resume = null;
	s.offer = null;
	s.saved = null;
	s.last = "";
	s.unfinished = false;
	g.restore = null;
	g.paths = [];
	g.scan = null;
	g.on = new Set();
	g.bios = {};
	g.biosSkip = new Set();
	if (state.action === "games") state.action = null;
	invoke("session_clear", { made: true }).catch((e) => console.error("Starting fresh: " + e));
	render();
}

// The session's choices back. `carry`: an unfinished send, carried on
// from the review; else its choices only, from the games
function sessionRestore(saved, carry) {
	if (!saved) return;
	const s = state.session, g = state.games;
	s.held = false;
	s.offer = null;
	s.unfinished = !!saved.unfinished;
	state.device = saved.device;
	state.deviceOk = saved.device;
	state.deviceByHand = true;
	if (saved.board) state.board = saved.board;
	state.action = "games";
	state.actionByHand = true;
	Object.assign(g, {
		compress: saved.compress, make: saved.make, preset: saved.preset, keep: !!saved.keep, keepDir: saved.keepDir || null,
		media: { ...g.media, ...saved.media }, checkCopies: !!saved.checkCopies, hideThere: !!saved.hideThere,
		bios: saved.bios || {}, biosSkip: new Set(saved.biosSkip || []), biosAll: !!saved.biosAll,
	});
	g.paths = [];
	g.scan = null;
	g.restore = { ticked: new Set(saved.ticked || []), shelf: saved.shelf || {}, own: saved.own || {}, carry };
	s.resume = { stage: "card", card: saved.card, paths: saved.paths.slice(), carry, tried: new Set(), makes: makesKey(saved) };
	state.cardId = null;
	state.step = "card";
	state.reached = Math.max(state.reached, FLOW.indexOf("card"));
	show("main");
	render();
}

// The resume waiting for its card, if one is
function resuming() {
	const r = state.session.resume;
	return r && r.stage === "card" ? r : null;
}
// The cards in that aren't its card, less those the player said to try
// another for
function wrongCards(r) {
	return state.cards.filter((c) => !c.flash_drive && !r.tried.has(cardKey(c)) && !sameCard(r.card, c)).length;
}

// What the compressed files were made as: reused on Carry on only when
// these are as they were
function makesKey(o) {
	return JSON.stringify([o.compress, o.make, o.preset, o.keep, o.keepDir, o.own]);
}
function resumeMakesSame() {
	const r = state.session.resume, g = state.games, s = sessionNow();
	return !!(r && s) && makesKey({ ...g, own: s.own }) === r.makes;
}

// A resume, a step at a time: the card (asked for by name; one that isn't
// it said so), then the look through the folders, then the review (carry
// on) or the games (restored)
function resumeStep() {
	const s = state.session, r = s.resume, g = state.games;
	if (r.stage === "card") {
		const right = state.cards.find((c) => sameCard(r.card, c));
		if (right) {
			state.cardId = right.id;
			// What to do goes with no card chosen (render): Add games again
			state.action = "games";
			state.actionByHand = true;
			r.stage = "scan";
			g.paths = r.paths.slice();
			// render() again from the look, not from within this one
			queueMicrotask(scanGames);
			return;
		}
		return;
	}
	if (r.stage === "scan") {
		if (g.scanning || g.mediaLooking || !g.scan || r.going) return;
		r.going = true;
		queueMicrotask(() => {
			r.stage = "done";
			go(r.carry ? "review" : "games");
		});
		return;
	}
	// Done: the review's Carry on until the send starts or the player goes
	// off it; then it's a session like any
	if (r.carry && state.step === "review") return;
	s.resume = null;
	sessionTick();
}

// ---- demo: the page in a plain browser -----------------------------------

// bios.rs's table, the rows the demo's games show
const DEMO_BIOS = [
	{ key: "SEGACD-disc", tag: "SEGACD", names: ["bios_CD_U.bin"], sizes: [131072], what: "Sega CD games", optional: false },
	{ key: "PS1-disc", tag: "PS1", names: ["scph5501.bin"], sizes: [524288], what: "PlayStation games", optional: false },
	{ key: "GB-boot", tag: "GB", names: ["gb_bios.bin"], sizes: [256], what: "the Game Boy's start-up logo", optional: true },
];

function demo() {
	if (demo.api) return demo.api;
	const handlers = {};
	const emit = (name, payload) => (handlers[name] || []).forEach((h) => h({ payload }));
	const q = new URLSearchParams(location.search);
	// ?cardbios: the card's Sega CD BIOS, and the Game Boy's the wrong size;
	// each gone once deleted
	demo.biosGone = new Set();
	const demoBiosOnCard = () => (q.has("cardbios") ? [["SEGACD-disc", "bios_CD_U.bin", true], ["GB-boot", "gb_bios.bin", false]] : [])
		.filter(([k]) => !demo.biosGone.has(k));
	// ?no3d: a web view with no WebGL (as WebKitGTK can be), so the cards
	// show each handheld's poster
	if (q.has("no3d")) {
		const get = HTMLCanvasElement.prototype.getContext;
		HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
			return /webgl/.test(type) ? null : get.call(this, type, ...rest);
		};
	}
	// ?more: a started Brick card with PICO-8 and PortMaster's file on it, a
	// new R36S card, a Pixel 2 card whose games partition isn't mounted, a
	// locked card and a handheld's Flash Drive, beside the two; ?flash: the
	// Flash Drive alone, as a handheld on the cable with no card reader shows.
	// ?handheld: its handheld's note on it, a Pixel 2 with 1.1.1 on Stable
	// (?handheld=test for Test, =off for one that takes no update, =brick
	// for a Brick), for Update over Flash Drive
	const hh = q.get("handheld");
	const flash = { id: "disk35", name: "ZYPEROS", size_bytes: 59861106688, reader: "Games partition", locked: false,
		flash_drive: true, device: null, os: null, version: null, games: 0, songs: 0, books: 0, volume: null, started: true,
		handheld: hh === null ? null : { device: hh === "brick" ? "brick" : "pixel2", version: "1.1.1", system: "1.1.1",
			slots: true, test: hh === "test", off: hh === "off"
				? "This handheld's system has no key to check an update with, so it takes none this way. Put its card in a card reader to update it."
				: null } };
	if (flash.handheld) flash.volume = "/Volumes/ZYPEROS";
	const cards = q.has("nocard") ? [] : q.has("flash") ? [flash] : [
		{ id: "disk29", name: "ZYPEROS", size_bytes: 31914983424, reader: "USB3.0 CRW -SD", locked: false, device: "pixel2",
			os: "ZyperOS", version: "0.1.0", games: 142, songs: 380, books: 3, volume: "/Volumes/ZYPEROS", free_bytes: 21474836480, started: true,
				portmaster: false, volume_id: "1ADACA77-0EAE-3D21-9E34-981E24EB9DC4" },
		{ id: "disk28", name: "ROMS", size_bytes: 127865454592, reader: "Built In SDXC Reader", locked: false, device: null,
			os: null, version: null, games: 0, songs: 0, books: 0, volume: "/Volumes/ROMS", free_bytes: 51539607552, started: true, volume_id: "5E1F-09A2" },
	].concat(!q.has("more") ? [] : [
		{ id: "disk31", name: "ZYPEROS", size_bytes: 63864569856, reader: "Card Reader", locked: false, device: "brick",
			os: "ZyperOS", version: "0.1.0", games: 57, songs: 0, books: 0, volume: "/Volumes/ZYPEROS 1", started: true,
			pico8: "0.2.6", portmaster: true },
		{ id: "disk32", name: "R36SBOOT", size_bytes: 31914983424, reader: "USB Reader", locked: false, device: "r36s",
			os: "ZyperOS", version: "0.1.0", games: 0, songs: 0, books: 0, volume: null, started: false },
		{ id: "disk33", name: "ZYPEROS", size_bytes: 15931539456, reader: "USB Reader 2", locked: false, device: "pixel2",
			os: "ZyperOS", version: "0.1.0", games: 12, songs: 0, books: 0, volume: null, started: true },
		{ id: "disk34", name: "NO NAME", size_bytes: 7948206080, reader: "USB Reader 3", locked: true, device: null,
			os: null, version: null, games: 0, songs: 0, books: 0, volume: null, started: true },
		flash,
	]);
	let stop = false;
	// The R36S's boards for the demo: r36s.rs's BOARDS, as JSON
	const boards = /* r36s-boards */[
		{"id": "not-sure", "name": "Not sure", "group": "common", "panel": null},
		{"id": "v12-panel4", "name": "R36S-V12 · panel 4", "group": "common", "panel": "4"},
		{"id": "v12-panel0", "name": "R36S-V12 · panel 0", "group": "common", "panel": "0"},
		{"id": "v21", "name": "R36S-V21", "group": "common", "panel": "4v22"},
		{"id": "v21-2537", "name": "R36S-V21 2537 or 2547", "group": "common", "panel": "4"},
		{"id": "v22", "name": "R36S-V22", "group": "common", "panel": "4v22"},
		{"id": "v30", "name": "R36S-V30", "group": "common", "panel": "4v22"},
		{"id": "plus-v20", "name": "R36S Plus-V20", "group": "common", "panel": "plus"},
		{"id": "rgb20s", "name": "Powkiddy RGB20S", "group": "common", "panel": "rgb20s", "parts": "rgb20s"},
		{"id": "hl-r36h-v20", "name": "HL-R36H-V20", "group": "common", "panel": "4", "handheld": "r36h"},
		{"id": "hl-r36h-v21", "name": "HL-R36H-V21", "group": "common", "panel": "4v22", "handheld": "r36h"},
		{"id": "hl-r46h-v20", "name": "HL-R46H-V20", "group": "common", "panel": "r46h", "handheld": "r46h", "parts": "r46h"},
		{"id": "hl-r46h-v22", "name": "HL-R46H-V22", "group": "common", "panel": "r46hv22", "handheld": "r46h", "parts": "r46hv22"},
		{"id": "y02", "name": "R36S-Y02", "group": "other", "panel": "0"},
		{"id": "r36xx-v21", "name": "R36XX-V21", "group": "other", "panel": "4v22", "parts": "r36xx"},
		{"id": "rk3326-d3", "name": "RK3326-D3", "group": "other", "panel": "4"},
		{"id": "v1p3a", "name": "R36S-V12 Variant 1 · Panel 3 A", "group": "clone", "panel": null, "clone": "v1p3a"},
		{"id": "v1p8a", "name": "R36S-V12 Variant 1 · Panel 8 A", "group": "clone", "panel": null, "clone": "v1p8a"},
		{"id": "v2p1", "name": "R36S-V12 Variant 2 · Panel 1", "group": "clone", "panel": null, "clone": "v2p1", "tested": true},
		{"id": "v2p1a", "name": "R36S-V12 Variant 2 · Panel 1 A", "group": "clone", "panel": null, "clone": "v2p1a"},
		{"id": "v3p3", "name": "R36S-V12 Variant 3 · Panel 3", "group": "clone", "panel": null, "clone": "v3p3", "tested": true},
		{"id": "v3pa", "name": "R36S-V12 Variant 3 · Panel A", "group": "clone", "panel": null, "clone": "v3pa", "tested": true},
		{"id": "g80p8", "name": "G80C-MB or G80CA-MB · Panel 8", "group": "clone", "panel": null, "clone": "g80p8", "tested": true},
		{"id": "g80p9", "name": "G80C-MB or G80CA-MB · Panel 9", "group": "clone", "panel": null, "clone": "g80p9"},
		{"id": "eep1", "name": "R36S-V12 EE clone · Panel 1", "group": "clone", "panel": null, "clone": "eep1"},
		{"id": "k36p1", "name": "K36 · Panel 1", "group": "clone", "panel": null, "clone": "k36p1"},
		{"id": "k36p4", "name": "K36 · Panel 4", "group": "clone", "panel": null, "clone": "k36p4"},
		{"id": "ultrav1", "name": "R36 Ultra · V1", "group": "clone", "panel": null, "clone": "ultrav1"},
		{"id": "ultrav2", "name": "R36 Ultra · V2", "group": "clone", "panel": null, "clone": "ultrav2"},
		{"id": "ss2551", "name": "Y3506_V05_20251215 · 2551 (Panel 3)", "group": "clone", "panel": null, "clone": "ss2551"},
		{"id": "ss2601", "name": "Y3506_V05_20251215 · 2601 (Panel 5)", "group": "clone", "panel": null, "clone": "ss2601"},
		{"id": "ssp1", "name": "Y3506 · Panel 1", "group": "clone", "panel": null, "clone": "ssp1"},
		{"id": "ssp2", "name": "Y3506 · Panel 2", "group": "clone", "panel": null, "clone": "ssp2"},
		{"id": "ssp4", "name": "Y3506 · Panel 4", "group": "clone", "panel": null, "clone": "ssp4"},
		{"id": "panel-0", "name": "Panel 0", "group": "panel", "panel": "0"},
		{"id": "panel-1", "name": "Panel 1", "group": "panel", "panel": "1"},
		{"id": "panel-2", "name": "Panel 2", "group": "panel", "panel": "2"},
		{"id": "panel-3", "name": "Panel 3", "group": "panel", "panel": "3"},
		{"id": "panel-4", "name": "Panel 4", "group": "panel", "panel": "4"},
		{"id": "panel-4v22", "name": "Panel 4v22", "group": "panel", "panel": "4v22"},
		{"id": "panel-plus", "name": "Panel Plus (720x720)", "group": "panel", "panel": "plus"},
		{"id": "panel-r46h", "name": "Panel R46H (1024x768)", "group": "panel", "panel": "r46h"},
		{"id": "panel-r46hv22", "name": "Panel R46H V22", "group": "panel", "panel": "r46hv22"}
	]/* /r36s-boards */;
	$("ver").textContent = q.get("ver") || "1.0.6";
	demo.api = {
		listen: (name, h) => { (handlers[name] = handlers[name] || []).push(h); return Promise.resolve(); },
		invoke: (cmd, args) => {
			switch (cmd) {
			case "list_cards": return Promise.resolve(cards);
			// ?release for a release to download, the Pixel 2's only; with
			// ?brick, the Brick's too
			case "latest_zyperos": return q.has("release")
				? Promise.resolve({ version: "0.1.0", devices: q.has("brick") ? ["pixel2", "brick"] : ["pixel2"] })
				: Promise.reject("ZyperOS has no release to download yet. Choose an image file instead.");
			// ?update=available (or page, for Linux's chip) shows a newer
			// installer; downloading, ready, installing and failed show that
			// state and stay in it, for a look at each
			case "installer_update": {
				const u = q.get("update");
				if (!u) return Promise.resolve(null);
				if (["downloading", "ready", "installing", "failed"].includes(u)) {
					setTimeout(() => {
						Object.assign(update, { state: u, part: 0.42,
							error: "The download's signature didn't match ZyperOS's key, so it wasn't used." });
						renderUpdate();
						render();
					});
				}
				return Promise.resolve({ version: "1.0.7", in_place: u !== "page" });
			}
			case "download_update":
				return new Promise((resolve) => {
					const total = 6.1e6;
					let done = 0;
					const tick = () => {
						done = Math.min(total, done + total / 25);
						emit("update-progress", { done, total });
						if (done < total) setTimeout(tick, 80); else resolve();
					};
					tick();
				});
			case "restart_to_update":
				setTimeout(() => { location.search = q.has("release") ? "?release" : ""; }, 700);
				return new Promise(() => {});
			// PortMaster's latest release; ?pm=offline for GitHub not answering
			case "portmaster_latest": return q.get("pm") === "offline"
				? Promise.reject("Couldn't reach GitHub, where PortMaster is downloaded from: no network")
				: Promise.resolve({ version: "2026.11.17-0700", bytes: 663978984 });
			// ?zip=windows for a zip that isn't the Raspberry Pi one
			case "pick_pico8":
				return Promise.resolve("/tmp/pico-8_0.2.7_" + (q.get("zip") === "windows" ? "windows" : "raspi") + ".zip");
			case "check_pico8": {
				const name = args.path.split("/").pop();
				return new Promise((resolve) => setTimeout(() => resolve(/windows/.test(name)
					? { path: args.path, name, version: "", bytes: 0, refused: "This is PICO-8 for Windows. Choose the Raspberry Pi zip: only it has pico8_64, the build the handheld runs." }
					: { path: args.path, name, version: "0.2.7", refused: null, bytes: 4.1e6 }), 600));
			}
			// ?r36s: the image file is the R36S's test card; ?image=smartpro,
			// the TrimUI Smart Pro's (a device offered only for its file);
			// ?image=brickpro, a Brick image that carries the TrimUI Brick
			// Pro (offered for it); ?image=bad, a file that isn't ZyperOS's
			// (?ejectfail: another app holding a file on it)
			case "eject_card":
				return new Promise((ok, no) => setTimeout(() => q.has("ejectfail")
					? no("Another app is using a file on the card. Close it, then eject again.") : ok(), 500));
			// The compressing waits while paused (the ticks below)
			case "pause_compressing":
				demo.paused = args.paused;
				return Promise.resolve();
			// A made game's music: a drum beat at 120 to 150 a minute, for the
			// player and the dancing bee
			case "video_encoder": return Promise.resolve(q.get("encoder") === "none" ? null : "AVFoundation");
			case "track_open": {
				const id = (demo.tracks = demo.tracks || []).length;
				demo.tracks.push({ at: 0, frames: 44100 * 40, bpm: 120 + 10 * (args.number % 4) });
				return Promise.resolve({ id, frames: 44100 * 40 });
			}
			case "track_read": {
				const t = demo.tracks[args.id];
				const n = Math.max(0, Math.min(args.frames, t.frames - t.at));
				const f = new Float32Array(n * 2), beat = 44100 * 60 / t.bpm;
				for (let i = 0; i < n; i++) {
					const k = (t.at + i) % beat, d = Math.exp(-k / 1800);
					const v = 0.5 * d * Math.sin(2 * Math.PI * 60 * k / 44100) + 0.04 * Math.sin(2 * Math.PI * 220 * (t.at + i) / 44100);
					f[i] = v; f[n + i] = v;
				}
				t.at += n;
				return Promise.resolve(f.buffer);
			}
			case "track_close":
				return Promise.resolve();
			case "cover_bytes":
				return Promise.reject("no cover in the demo");
			// The session in the browser's storage: ?session=clear starts
			// with none
			case "session_load":
				if (q.get("session") === "clear") localStorage.removeItem("zyperos-installer.demo-session");
				return Promise.resolve(localStorage.getItem("zyperos-installer.demo-session"));
			case "session_save":
				localStorage.setItem("zyperos-installer.demo-session", args.text);
				return Promise.resolve();
			case "session_clear":
				localStorage.removeItem("zyperos-installer.demo-session");
				return Promise.resolve();
			case "made_kept":
				return Promise.resolve(localStorage.getItem("zyperos-installer.demo-cleared") ? 0 : 1288490189);
			case "made_clear":
				localStorage.setItem("zyperos-installer.demo-cleared", "1");
				return Promise.resolve();
			case "card_usage":
				return Promise.resolve({ systems: [["PS1", 6.2e9], ["SFC", 1.1e9], ["GBA", 0.9e9], ["MD", 0.5e9], ["GB", 0.2e9], ["NES", 0.08e9], ["other", 0.05e9]], bios: 0.03e9 });
			// The room an erase leaves for games, once the image is here
			case "games_room": return new Promise((r) => setTimeout(() => r(args.size - 1.8e9), 700));
			// Measured: smaller than the first guess, as a disc's data mostly is
			case "measure_game": return new Promise((r) => setTimeout(() => {
				const i = demo.lastScan.games[args.id].info;
				r({ ...i, hive: Object.fromEntries(Object.entries(i.hive || {}).map(([k, v]) => [k, Math.round(v * 0.6)])) });
			}, 800));
			case "bios_info":
				return Promise.resolve({ known: DEMO_BIOS, on_card: demoBiosOnCard() });
			case "card_bios_delete":
				demo.biosGone.add(args.key);
				return new Promise((r) => setTimeout(r, 300));
			case "find_bios":
				return new Promise((resolve) => setTimeout(() => resolve([
					{ key: "SEGACD-disc", name: "bios_CD_U.bin", path: "/Users/you/BIOS/Sega/bios_CD_U.bin", bytes: 131072, good: true },
					{ key: "GB-boot", name: "gb_bios.bin", path: "/Users/you/BIOS/Nintendo/gb_bios.bin", bytes: 256, good: true },
				]), 600));
			case "pick_bios": {
				const sizes = { "SEGACD-disc": 131072, "PS1-disc": 524288, "GB-boot": 256 };
				const name = { "SEGACD-disc": "bios_CD_U.bin", "PS1-disc": "scph5501.bin", "GB-boot": "gb_bios.bin" }[args.key];
				return Promise.resolve({ key: args.key, name, path: "/Users/you/Downloads/" + name, bytes: sizes[args.key], good: true });
			}
			case "open_games": {
				const c = cards.find((x) => x.id === args.card);
				if (q.get("open") === "fail")
					return Promise.reject("This computer can't see the card's ZYPEROS partition. Remove the card, insert it again, and choose Add games and more.");
				if (c) Object.assign(c, { os: "ZyperOS", version: "1.1.1", volume: "/Volumes/ZYPEROS", free_bytes: c.size_bytes - 2e9 });
				return Promise.resolve();
			}
			case "pick_image":
				return Promise.resolve("/tmp/" + (q.get("image") === "bad" ? "photo.img" : "ZyperOS-v0.1.0-pixel2.img.xz"));
			case "check_image":
				if (q.get("image") === "bad")
					return Promise.reject("photo.img isn't a ZyperOS card image: it has no ZyperOS boot partition.");
				if (q.get("image") === "brickpro")
					return Promise.resolve({ path: "/tmp/ZyperOS-v0.1.0-brick.img.xz", name: "ZyperOS-v0.1.0-brick.img.xz",
						file_bytes: 92e6, image_bytes: 1610612736, device: "brick", carries: ["brickpro"], checksum: true });
				if (q.get("image") === "smartpro")
					return Promise.resolve({ path: "/tmp/ZyperOS-v0.1.0-smartpro.img.xz", name: "ZyperOS-v0.1.0-smartpro.img.xz",
						file_bytes: 90e6, image_bytes: 1610612736, device: "smartpro", checksum: false });
				return Promise.resolve(q.has("r36s")
					? { path: "/tmp/ZyperOS-v0.1.0-r36s.img.xz", name: "ZyperOS-v0.1.0-r36s.img.xz",
						file_bytes: 71e6, image_bytes: 1090519040, device: "r36s", checksum: true }
					: { path: "/tmp/ZyperOS-v0.1.0-pixel2.img.xz", name: "ZyperOS-v0.1.0-pixel2.img.xz",
						file_bytes: 74e6, image_bytes: 352321536, device: "pixel2", checksum: true });
			// r36s.rs's BOARDS, as the app gives them (its test
			// the_pages_demo_has_the_same_boards keeps the two the same)
			case "boards": return Promise.resolve(args.device === "r36s" ? boards : []);
			case "cancel": stop = true; return Promise.resolve();
			// The image downloaded while the player chooses (main.rs, prefetch):
			// 352 MB over about 15 s; ?fail=prefetch stops it part way
			case "prefetch": {
				if (demo.pfFor === args.device) return Promise.resolve();
				clearInterval(demo.pf);
				demo.pfFor = args.device;
				const total = 352e6, image = args.device;
				let done = 0;
				const tell = (x) => emit("prefetch", { image, version: "0.1.0", done, total, ready: false, error: null, ...x });
				tell({});
				demo.pf = setInterval(() => {
					done = Math.min(total, done + total / 75);
					if (q.get("fail") === "prefetch" && done > total * 0.4) { clearInterval(demo.pf); demo.pfFor = null; return tell({ error: "GitHub stopped answering" }); }
					if (done >= total) { clearInterval(demo.pf); return tell({ ready: true }); }
					tell({});
				}, 200);
				return Promise.resolve();
			}
			case "prefetch_stop": clearInterval(demo.pf); demo.pfFor = null; return Promise.resolve();
			// PortMaster's download: a few seconds, as the image's is
			case "pm_prefetch": {
				clearInterval(demo.pm);
				let d = 0; const total = 664e6;
				demo.pm = setInterval(() => {
					d = Math.min(total, d + 40e6);
					emit("pm-prefetch", { version: "2026.11.17-0700", done: d, total, ready: d >= total, error: null });
					if (d >= total) clearInterval(demo.pm);
				}, 250);
				return Promise.resolve();
			}
			case "pm_prefetch_stop": clearInterval(demo.pm); return Promise.resolve();
			// Add games: two made-up folders, and what a look through them
			// finds, a few files at a time; ?games=none for nothing found
			case "pick_games": return Promise.resolve(args.folders ? ["/Users/you/Games/SNES", "/Users/you/Games/PlayStation"]
				: ["/Users/you/Downloads/Tetris (World).gb"]);
			case "stop_scan": return Promise.resolve();
			case "game_on_card": return Promise.resolve("new");
			// A card game's sheet (cardinfo.rs): Chrono Trigger with everything,
			// the others with little
			case "card_game_info": {
				const full = args.name.startsWith("Chrono");
				const now = Math.floor(Date.now() / 1000);
				return Promise.resolve({
					record: { details: full ? { title: "Chrono Trigger", year: "1995", publisher: "Square", developer: "Square", players: "1", genres: "Role-playing", esrb: "E", score: 19,
						synopsis: "A boy, a princess and a robot travel through time to stop the end of the world.", scraped: now - 86400 * 30, es: "" } : null,
						user_title: full ? "Chrono Trigger MSU" : null, favorite: full, ss_miss: full ? null : now - 86400 * 3,
						sessions: full ? [1, 3, 8, 12].map((d) => ({ start: now - 86400 * d, seconds: 1800 + d * 300 })) : [],
						rumble: full ? "low" : null, pak: null, own_buttons: full, ...(demo.set && demo.set[args.file]) },
					set: full ? { game: 319, achievements: [1, 2, 3, 4, 5].map((i) => ({ id: i, points: i * 5, title: "Achievement " + i, description: "Do thing " + i + ".", badge: "b" + i, earned: i < 3 })) } : null,
					files: full ? [{ name: args.file, bytes: 43e6 }] : [{ name: args.file, bytes: 3e6 }, ...(args.file.endsWith(".m3u") ? [{ name: "Disc 1.chd", bytes: 6e8 }, { name: "Disc 2.chd", bytes: null }] : [])],
					art: demo.art && args.name in demo.art ? demo.art[args.name] || null : full ? 300e3 : null,
					video: demo.vid && args.name in demo.vid ? demo.vid[args.name] || null : full ? 4.2e6 : null, set_bytes: full ? 6e3 : null, pack_bytes: full ? 40e3 : null,
					art_at: (demo.art && args.name in demo.art ? demo.art[args.name] : full) ? "Roms/" + args.folder + "/.media/" + args.name + ".png" : null,
					video_at: (demo.vid && args.name in demo.vid ? demo.vid[args.name] : full) ? "Roms/" + args.folder + "/.media/" + args.name + ".mp4" : null,
					hand: { core: (demo.set && demo.set[args.file] && demo.set[args.file].core) || null, core_differs: false, cores: args.tag === "SFC" ? ["", "snes9x", "bsnes"] : [], shelf_core: args.tag === "SFC" ? "snes9x" : "", no_handheld: false, ...(demo.set && demo.set[args.file] && demo.set[args.file].hand) },
					saves: full ? [{ path: "Saves/Chrono Trigger (USA).srm", kind: "battery", bytes: 8192, modified: now - 86400 }, { path: ".userdata/shared/.zyperos/SNES/Chrono Trigger (USA).hive.1.state", kind: "1", bytes: 28e3, modified: now - 86400 * 2 }] : [],
				});
			}
			// a card's video: two seconds of colors, made once (a picture else)
			case "card_media": if (args.video) return demo.video || (demo.video = new Promise((ok) => {
				const c = document.createElement("canvas");
				c.width = 320; c.height = 240;
				const x = c.getContext("2d"), rec = new MediaRecorder(c.captureStream(30)), parts = [];
				let t = 0;
				const tick = setInterval(() => { x.fillStyle = "hsl(" + (t += 6) + ",50%,40%)"; x.fillRect(0, 0, 320, 240); }, 33);
				rec.ondataavailable = (e) => parts.push(e.data);
				rec.onstop = () => { clearInterval(tick); new Blob(parts).arrayBuffer().then(ok); };
				rec.start();
				setTimeout(() => rec.stop(), 2000);
			}));
			// falls through
			case "card_badge": return new Promise((ok) => {
				const c = document.createElement("canvas");
				c.width = 60; c.height = 80;
				const x = c.getContext("2d");
				x.fillStyle = cmd === "card_badge" ? "#c8a040" : "#3a6ea5"; x.fillRect(0, 0, 60, 80);
				c.toBlob((b) => b.arrayBuffer().then(ok), "image/png");
			});
			case "game_tracks": return Promise.resolve(/Chrono|\.chd$/.test(args.path) ? [1, 2, 3, 4, 5].map((n) => [n, 60 + n * 17.5]) : []);
			case "game_check": return new Promise((ok, no) => setTimeout(() => /Final/.test(args.path) ? no("disc 2: hunk 812 doesn't match its CRC") : ok({ tracks: 5, codec: "opus", bytes: 43e6 }), 400));
			case "show_game": return Promise.resolve();
			case "card_compress_offer": return Promise.resolve(/\.(m3u|cue|chd)$/.test(args.file)
				? { makes: args.tag === "PS1" ? ["chd"] : args.file.endsWith(".chd") ? ["hive"] : ["hive", "chd"], chd: 1.3e9, hive: { smallest: 6e8, tiny: 6.2e8, small: 6.4e8, handheld: 6.8e8, balanced: 7.4e8, high: 8e8, archival: 1.5e9 }, bytes: 1.9e9, no_flac: true }
				: { makes: [], chd: 0, hive: {}, bytes: 0, no_flac: false });
			case "card_compress_stop": demo.compStop = true; return Promise.resolve();
			case "card_compress": return new Promise((ok, no) => {
				demo.compStop = false;
				let n = 0;
				const tick = setInterval(() => {
					n += 1;
					emit("compress-progress", { step: n <= 6 ? "make" : "copy", done: n <= 6 ? n / 6 : (n - 6) / 4 });
					if (demo.compStop) { clearInterval(tick); no("Stopped. The card is as it was."); }
					else if (n === 10) {
						clearInterval(tick);
						const nf = args.file.endsWith(".m3u") ? args.file : args.file.replace(/\.[^.]*$/, "." + args.make);
						if (nf !== args.file) (demo.renamed = demo.renamed || {})[args.file] = nf;
						ok({ new_file: nf, before: 1.9e9, after: args.make === "chd" ? 1.3e9 : 6.8e8, rows: 2, lists: 0, kept: 0, failed: 0 });
					}
				}, 80);
			});
			case "pick_replace_file": return Promise.resolve(args.tag === "PS1" ? "/Users/you/Games/PlayStation/Other.cue" : "/Users/you/Games/SNES/Super Metroid (Japan, USA) (Rev 1).smc");
			case "card_replace_preview": return new Promise((ok, no) => setTimeout(() => args.tag === "PS1"
				? no("Other.bin is on the card already, and isn't this game's.")
				: ok({ new_file: args.file.replace(/\.[^.]*$/, ".smc"), files: [[args.file.replace(/\.[^.]*$/, ".smc"), 3145728]], bytes: 3145728, old_bytes: 3145728 }), 150));
			case "card_replace_stop": demo.repStop = true; return Promise.resolve();
			case "card_replace": return new Promise((ok, no) => {
				demo.repStop = false;
				let n = 0;
				const tick = setInterval(() => {
					n += 1;
					emit("replace-progress", n / 8);
					if (demo.repStop) { clearInterval(tick); no("Stopped. The card is as it was."); }
					else if (n === 8) {
						clearInterval(tick);
						const nf = args.file.replace(/\.[^.]*$/, ".smc");
						(demo.renamed = demo.renamed || {})[args.file] = nf;
						ok({ new_file: nf, bytes: 3145728, old_bytes: 3145728, rows: 1, failed: 0 });
					}
				}, 80);
			});
			case "backup_folder": return Promise.resolve("/Users/you/Documents/ZyperOS backups");
			case "scan_details": return Promise.resolve(args.id === 0 ? { title: "", synopsis: "Crono travels through time to save the world.", year: "1995", genres: "Role-playing", players: "1", developer: "Square", publisher: "Square", score: 18 } : null);
			case "game_parts": return new Promise((ok) => setTimeout(() => ok([
				{ label: "Table of contents", entry: "manifest.json", bytes: 6338, original: null },
				{ label: "Disc data track", entry: "disc/data.zst", bytes: 5787367, original: 13002752 },
				...[2, 3, 4].map((n) => ({ label: "Track " + n, entry: "tracks/" + n + ".ogg", bytes: 1.4e6, original: 4.2e7 }))]), 200));
			case "game_save_music": return new Promise((ok) => setTimeout(() => ok(args.dest + "/" + args.game), 500));
			case "pick_backup_folder": return Promise.resolve("/Users/you/Desktop");
			case "card_backup_stop": demo.bakStop = true; return Promise.resolve();
			case "show_backup": return Promise.resolve();
			case "card_backup": return new Promise((ok, no) => {
				demo.bakStop = false;
				let n = 0;
				const tick = setInterval(() => {
					n += 1;
					emit("backup-progress", { done: n * 10, total: 100 });
					if (demo.bakStop) { clearInterval(tick); no("Stopped."); }
					else if (n === 10) { clearInterval(tick); ok({ dir: args.dest + "/" + args.name, files: Object.values(args.what).filter(Boolean).length, bytes: 43e6 }); }
				}, 80);
			});
			case "card_details": return new Promise((ok, no) => setTimeout(() => {
				if (args.details.year.length > 7) return no("Year is too long: 7 characters at most.");
				const g = ((demo.set = demo.set || {})[args.file] = demo.set[args.file] || {});
				g.details = { title: "Chrono Trigger", esrb: "E", score: 19, scraped: Math.floor(Date.now() / 1000) - 86400 * 30, ...args.details, es: args.details.es || "" };
				ok();
			}, 200));
			case "card_set": return new Promise((ok, no) => setTimeout(() => {
				const g = ((demo.set = demo.set || {})[args.file] = demo.set[args.file] || {}), c = args.change;
				if (c.what === "rumble" && /Final/.test(args.file)) return no("The card couldn't be written: attempt to write a readonly database");
				if (c.what === "favorite") g.favorite = c.value;
				else if (c.what === "core") g.hand = { core: c.value || null };
				else if (c.what === "rumble") g.rumble = c.value || null;
				else if (c.what === "pak") g.pak = c.value || null;
				else if (c.what === "reset_buttons") g.own_buttons = false;
				else if (c.what === "clear_plays") g.sessions = [];
				ok();
			}, 200));
			case "card_title": return new Promise((ok) => setTimeout(() => {
				((demo.set = demo.set || {})[args.file] = demo.set[args.file] || {}).user_title = args.name.trim().replace(/\s+/g, " ") || null;
				ok();
			}, 200));
			case "card_rename": return new Promise((ok, no) => setTimeout(() => {
				const t = args.name.trim();
				if (!t && /Chrono/.test(args.file)) {
					((demo.set = demo.set || {})[args.file] = demo.set[args.file] || {}).user_title = null;
					return ok({ done: { game_moved: false, moved: 0, copied: 0, failed: 0, es_list: false }, new_file: args.file, new_name: args.file.replace(/\.[^.]*$/, ""), rows: 1, lists: 0, shown: true });
				}
				if (!t || /[\/\\:*?"<>|]/.test(t) || /^\.|\.$/.test(t)) return no("That name can't be a file's: no / \\ : * ? \" < > |, and no dot first or last.");
				if (t === args.file.replace(/\.[^.]*$/, "")) return no("That's its name already.");
				if (/^tetris/i.test(t)) return no("Another game, or one of its files, has that name.");
				if (/mslug/.test(args.file)) return ok({ done: { game_moved: false, moved: 0, copied: 0, failed: 0, es_list: false }, new_file: args.file, new_name: "mslugx", rows: 1, lists: 0, shown: true });
				const ext = (args.file.match(/\.[^.]*$/) || [""])[0];
				(demo.renamed = demo.renamed || {})[args.file] = t + ext;
				ok({ done: { game_moved: true, moved: 5, copied: 0, failed: 0, es_list: false }, new_file: t + ext, new_name: t, rows: 3, lists: 0, shown: false });
			}, 300));
			case "card_delete": return new Promise((ok, no) => setTimeout(() => /mslug/.test(args.file) ? no("mslugx is a BIOS set the other games need. It stays.")
				: (demo.deleted = (demo.deleted || new Set()).add(args.file), ok({ done: { game_gone: true, files: 6, folders: 1, bytes: 43e6, failed: 0, kept: 0 }, rows: 4, lists: 0 })), 300));
			case "scan_media": return new Promise((ok) => {
				const c = document.createElement("canvas");
				c.width = 60; c.height = 80;
				const x = c.getContext("2d");
				x.fillStyle = "#6a8f3a"; x.fillRect(0, 0, 60, 80);
				c.toBlob((b) => b.arrayBuffer().then(ok), "image/png");
			});
			case "game_sha1": return new Promise((ok) => setTimeout(() => ok("a9993e364706816aba3e25717850c26c9cd0d89d"), 300));
			// The card's games: a few of each kind (cardgames.rs)
			// Box art downloads: one a moment, none for arcade boards
			case "art_fetch": return new Promise((ok) => setTimeout(() => {
				demo.kept = (demo.kept ?? 182e6) + 120e3;
				ok(args.tag === "ARCADE" ? null : ["/Users/you/Library/Caches/zyperos/art/" + args.name + ".png", 120e3]);
			}, 250));
			case "art_kept": return Promise.resolve(demo.kept ?? 182e6);
			case "pick_art_file": return Promise.resolve("/Users/you/Pictures/cover.jpg");
			case "card_art_put": return new Promise((ok, no) => setTimeout(() => {
				if (args.download && args.tag === "ARCADE") return no("The free box art library has none for this game.");
				((demo.art = demo.art || {})[args.name] = 150000); ok(150000);
			}, 400));
			case "card_art_remove": (demo.art = demo.art || {})[args.name] = 0; return Promise.resolve();
			case "pick_video_file": return Promise.resolve("/Users/you/Movies/preview.mp4");
			case "card_video_put": return new Promise((ok) => setTimeout(() => { (demo.vid = demo.vid || {})[args.name] = 3.1e6; ok(3.1e6); }, 400));
			case "card_video_remove": (demo.vid = demo.vid || {})[args.name] = 0; return Promise.resolve();
			case "art_forget": demo.kept = 0; return Promise.resolve();
			case "card_games": return Promise.resolve([
				["SFC", "SNES", "Super Metroid (Japan, USA).sfc", "Super Metroid (Japan, USA)", 3145728, 1, 1, 1734300000],
				["SFC", "SNES", "Chrono Trigger (USA).hive", "Chrono Trigger (USA)", 43e6, 1, 1, 1765800000],
				["PS1", "PlayStation", "Final Fantasy VII (USA).m3u", "Final Fantasy VII (USA)", 1.9e9, 4, 3, 1765900000],
				["PCE", "TurboGrafx-16", "Ys Book I & II (Japan).chd", "Ys Book I & II (Japan)", 380e6, 1, 1, 1765700000],
				["GB", "Game Boy", "Tetris (World).gb", "Tetris (World)", 32768, 1, 1, 1700000000],
				["N64", "Nintendo 64", "Super Mario 64 (USA).z64", "Super Mario 64 (USA)", 8388608, 1, 1, 1760000000],
				["SEGACD", "Sega CD", "Lunar - The Silver Star (USA).cue", "Lunar - The Silver Star (USA)", 612e6, 21, 1, 1765600000],
				["ARCADE", "Arcade", "mslugx.zip", "mslugx", 50e6, 1, 1, 1765000000],
			].filter((r) => !(demo.deleted && demo.deleted.has(r[2]))).map((r) => demo.renamed && demo.renamed[r[2]] ? [r[0], r[1], demo.renamed[r[2]], demo.renamed[r[2]].replace(/\.[^.]*$/, ""), ...r.slice(4)] : r).map(([tag, folder, file, name, bytes, files, discs, added], i) => ({ tag, folder, file, name, path: "/Volumes/ZYPEROS/Roms/" + folder + "/" + file, bytes, files, discs, added,
				art: i % 3 === 2 ? null : 180000 + i * 41000, video: i < 2 ? 4.2e6 + i * 1e6 : null, saves: [2, 0, 5, 1, 0, 3, 0][i] || 0, favorite: i === 0 || i === 3,
				// a sheet naming files the card hasn't (cardprob.rs)
				missing: /\.cue$/.test(file) ? ["Lunar - The Silver Star (USA) (Track 14).bin", "Lunar - The Silver Star (USA) (Track 15).bin"].filter((n) => !(demo.added || new Set()).has(n)) : [] })));
			case "pick_missing_file": return Promise.resolve("/Users/you/Games/" + args.name.split("/").pop());
			case "card_add_missing": return new Promise((ok) => setTimeout(() => { (demo.added = demo.added || new Set()).add(args.name); ok(); }, 400));
			case "pick_keep_folder": return Promise.resolve("/Users/you/Games/Compressed");
			// What the card has: the games found on it, and 2 GB free
			// (?full for 200 MB)
			case "games_check": return Promise.resolve({
				refused: args.picks.map((p) => q.has("refuse") && demo.lastScan.games[p.id].tag === "GB" ? "Tetris (World) can't be copied to that shelf." : null),
				onCard: args.picks.map((p) => !args.erased && demo.lastScan.games[p.id].card !== "new"),
				madeThere: args.picks.map(() => false),
				bytes: args.picks.map((p) => demo.lastScan.games[p.id].bytes),
				// (none for a card about to be erased, as main.rs has it)
				free: args.erased ? null : q.has("full") ? 2e8 : 2e9 });
			case "scan_games": return new Promise((resolve) => {
				let files = 0, done = 0;
				// What to bring: none on the first look (app.js, scanGames), the
				// covers and videos after, from games already read (main.rs)
				const m = args.media || { details: true, covers: true, videos: true };
				const any = m.details || m.covers || m.videos;
				if (any && demo.lastScan) files = 300, done = 10;
				const tick = () => {
					if (files < 300) {
						files += 37;
						emit("scanning", { stage: "looking", files });
						return setTimeout(tick, 120);
					}
					if (done < 10) {
						emit("scanning", { stage: "reading", done, total: 10, name: ["Tetris (World)", "Chrono Trigger (USA)", "Sonic CD (USA)"][done % 3], system: ["GB", "SNES", null][done % 3] });
						done += 1;
						return setTimeout(tick, 250);
					}
					if (any && demo.lastScan) {
						if (done < 22) {
							emit("scanning", { stage: "media", done: done - 10, total: 12, system: ["PCE", "SNES", "MD"][done % 3] });
							done += 1;
							return setTimeout(tick, 400);
						}
					} else {
						emit("scanning", { stage: "sorting", games: 10 });
						for (let k = 0; k < 10; k++) setTimeout(() => emit("scanning", { stage: "checking", done: k, total: 10, system: ["PCE", "SNES", "MD"][k % 3] }), 150 * k);
					}
					// What each can be made into (games.rs's makes, convert.rs's
					// info): Beehive's sizes for a .hive at each step, a .chd
					const hive = (fixed, hours) => Object.fromEntries(QUALITY.map((st, i) =>
						[st.id, Math.round(fixed + hours * 3600 * [6000, 10200, 12300, 16500, 23500, 32000, 111000][i])]));
					const EXT = { SFC: "sfc", PS1: "cue", SEGACD: "cue", N64: "7z", PSP: "iso", GB: "gb", PCE: "pce" };
					const g = (name, tag, bytes, extra = {}) => ({ name, tag, choices: tag ? [tag] : [], why: tag ? "by its folder, " + SHELF_NAME[tag] : "",
						bytes, files: 1, discs: 1, card: "new", makes: { [tag]: ["same"] }, disc_names: [],
						path: "/Users/you/Games/" + (tag ? SHELF_NAME[tag] : "Misc") + "/" + name + "." + (extra.ext || EXT[tag] || "a26"),
						info: { makes: [], hive: {}, chd: 0, unpacked: 0, noFlac: false }, ...extra });
					const games = q.get("games") === "none" ? [] : [
						g("Chrono Trigger (USA)", "SFC", 4194304),
						g("Zelda no Densetsu (Japan)", "NES", 131000, { ext: "zip", why: "by its folder, NES", needs: { NES: "NES-fds" } }),
						g("Super Metroid (Japan, USA)", "SFC", 3145728, { card: "same" }),
						g("Zelda - A Link to the Past (MSU-1)", "SFC", 1048576 * 312, { files: 64, why: "by its .sfc", msu: { kind: "MSU-1", tracks: 62 },
							makes: { SFC: ["same", "hive"] }, info: { makes: ["hive"], hive: hive(1.2e6, 1.6), chd: 0, unpacked: 0, noFlac: false } }),
						g("Final Fantasy VII (USA)", "PS1", 2101e6, { discs: 3, files: 6, why: "read from the disc", needs: { PS1: "PS1-disc" },
							disc_names: ["Final Fantasy VII (USA) (Disc 1).cue", "Final Fantasy VII (USA) (Disc 2).cue", "Final Fantasy VII (USA) (Disc 3).cue"],
							makes: { PS1: ["same", "chd"] }, info: { makes: ["chd"], hive: {}, chd: 1366e6, unpacked: 0, noFlac: true } }),
						g("Castlevania - Symphony of the Night (USA)", "PS1", 734e6, { files: 3, why: "read from the disc", card: "different", needs: { PS1: "PS1-disc" },
							makes: { PS1: ["same", "chd"] }, info: { makes: ["chd"], hive: {}, chd: 470e6, unpacked: 0, noFlac: true } }),
						g("Sonic CD (USA)", "SEGACD", 562e6, { files: 36, why: "read from the disc", needs: { SEGACD: "SEGACD-disc" },
							makes: { SEGACD: ["same", "hive", "chd"] }, info: { makes: ["hive", "chd"], hive: hive(90e6, 0.75), chd: 330e6, unpacked: 0, noFlac: true } }),
						g("Super Mario 64 (USA)", "N64", 4.2e6, { why: "by its folder, Nintendo 64", makes: { N64: ["zip"] },
							info: { makes: ["zip", "unpack"], hive: {}, chd: 0, unpacked: 8388608, noFlac: false } }),
						g("Daxter (USA)", "PSP", 1.1e9, { why: "read from the disc", makes: { PSP: ["same", "chd"] },
							info: { makes: ["chd"], hive: {}, chd: 0.8e9, unpacked: 0, noFlac: true } }),
						g("Tetris (World)", "GB", 32768, { why: "by its .gb" }),
						g("Bonk's Adventure (USA)", "PCE", 393216, { why: "by its .pce" }),
						g("Dracula X - Rondo of Blood (Japan)", "PCE", 612e6, { ext: "cue", files: 24, why: "read from the disc", needs: { PCE: "PCE-disc" },
							makes: { PCE: ["same", "hive", "chd"] }, info: { makes: ["hive", "chd"], hive: hive(60e6, 0.9), chd: 380e6, unpacked: 0, noFlac: true } }),
						g("Sonic CD (USA)", "SEGACD", 410e6, { ext: "chd", path: "/Users/you/Games/Sega CD/chd/Sonic CD (USA).chd", why: "read from the disc", needs: { SEGACD: "SEGACD-disc" } }),
						g("Pitfall!", null, 4096, { choices: ["A2600", "COLECO", "A5200", "VECTREX", "A7800", "MD"] }),
					].map((x, id) => ({ id, ...x }));
					// EmulationStation lists beside the SNES and PlayStation
					// games (games.rs's media, esmedia.rs)
					const MEDIA = { SFC: 0, PS1: 1 };
					for (const x of games) if (any && x.tag in MEDIA)
						x.media = { list: MEDIA[x.tag], entry: true, covers: 180000 + x.id * 7000, videos: x.tag === "PS1" ? 6.2e6 : 3.1e6 };
					const lists = [
						{ dir: "/Users/you/Games/Super Nintendo", entries: 412, covers: 74e6, videos: 1.2e9 },
						{ dir: "/Users/you/Games/PlayStation", entries: 96, covers: 21e6, videos: 640e6 },
					];
					demo.lastScan = { games };
					demo.scanId = (demo.scanId || 0) + 1;
					if (!any) lists.length = 0;
					resolve({ id: demo.scanId, games, lists, looked: m, bios_known: DEMO_BIOS, bios_on_card: demoBiosOnCard(), other: 12, cut: false, left_out: q.get("games") === "none" ? [] : [
						{ path: "/Users/you/Games/PlayStation/Broken.cue", why: "names Broken.bin, which isn't there" },
					] });
				};
				setTimeout(tick, 120);
			});
			// The release a Flash Drive's handheld takes: 1.1.2 on Stable,
			// 1.1.3-rc.2 on Test; ?offline for GitHub not answering
			case "handheld_release": return q.has("offline")
				? Promise.reject("Couldn't reach GitHub: no network")
				: new Promise((resolve) => setTimeout(() => resolve(args.test ? "1.1.3-rc.2" : "1.1.2"), 400));
			// ?fail=get for a download that fails before anything is
			// written, ?fail=write for a write that fails partway
			case "start": {
				stop = false;
				let phase = 0, done = 0;
				const p8 = args.pico8 ? ["pico8", "pico8check"] : [];
				const closed = CLOSED[args.device] ? ["reading", "fetching"] : [];
				// (those compressed beside the write, Add games now, taken as they are)
				const made = args.action === "games" ? args.games.filter((p) => p.make !== "same" && !p.reuse && !(args.resume && demo.ahead && demo.ahead.has(p.id))) : [];
				// Add games now: the games compressed beside the write, as
				// main.rs's Ahead, one at a time until the send takes over
				if ((args.action === "fresh" || args.action === "update") && args.games && args.games.length) {
					demo.ahead = new Set();
					const toMake = args.games.filter((p) => p.make !== "same");
					let k = 0, d = 0;
					const ahead = () => {
						if (stop || k >= toMake.length || demo.aheadStop) return;
						if (demo.paused) return setTimeout(ahead, 120);
						const p = toMake[k], g = demo.lastScan.games[p.id], i = args.games.indexOf(p);
						if (d === 0) emit("games-step", { stage: "make", index: k, total: toMake.length, name: g.name, job: i });
						d = Math.min(1000, d + 20);
						emit("progress", { phase: "gamemake", done: k * 1000 + d, total: toMake.length * 1000 });
						if (d < 1000) return setTimeout(ahead, 120);
						emit("games-step", { stage: "sized", index: k, total: toMake.length, name: g.name, job: i, sizes: [g.bytes, Math.round(g.bytes * (p.make === "hive" ? 0.19 : 0.65))] });
						// its music to the player now, as main.rs's Ahead gives it
						if (p.make === "hive") emit("games-step", { stage: "made", index: k, total: toMake.length, name: g.name, job: i,
							music: { path: "/demo/" + p.id + ".hive", cover: null, tracks: [[2, 40], [3, 40], [4, 40]] } });
						demo.ahead.add(p.id);
						k++; d = 0;
						setTimeout(ahead, 120);
					};
					demo.aheadStop = false;
					setTimeout(ahead, 300);
				}
				if (args.action === "games") demo.aheadStop = true;
				// Add games: compressing and copying at once, as main.rs's
				// add_games: the games as they are copied first, each made
				// one as it is ready; ?fail=full for a card that fills up
				if (args.action === "games" && args.games.length) {
					const G = (p) => demo.lastScan.games[p.id];
					const job = (p) => args.games.indexOf(p);
					const asIs = args.games.filter((p) => !made.includes(p));
					const ready = asIs.slice();
					const est = (p) => made.includes(p) ? G(p).bytes * (p.make === "hive" ? 0.19 : 0.65) : G(p).bytes;
					let total = args.games.reduce((a, p) => a + est(p), 0), copied = 0, sentN = 0, mk = 0, mkDone = 0;
					let cur = null, curAt = 0, makeOver = !made.length, copyOver = false, waiting = false;
					const sent = { copied: 0, alreadyThere: 0, bytes: 0, failed: [], stopped: false, cardRemoved: null, cardFull: null, made: 0,
						bios: (args.bios || []).map((b) => b.path.split("/").pop()), biosFailed: [], sourceBytes: 0,
						media: args.media ? { entries: args.media.details ? 4 : 0, covers: args.media.covers ? 4 : 0, videos: args.media.videos ? 4 : 0, failed: [] } : null };
					const end = () => {
						if (stop) return emit("finished", { ok: false, cancelled: true, message: "cancelled" });
						emit("games-copied", sent);
						if (sent.cardFull) return emit("finished", { ok: false, cancelled: false, message: "" });
						emit("finished", { ok: true, cancelled: false, message: "" });
					};
					// After the games: two lists' covers and videos, a file at a
					// time, then the BIOS files
					const extras = () => {
						const lists = args.media ? ["snes", "psx"] : [];
						let li = 0, f = 0;
						const tick = () => {
							if (stop) return end();
							if (li < lists.length) {
								emit("games-step", { stage: "media", index: f, total: 12, name: lists[li], job: null, of: [li, lists.length] });
								if (++f > 12) { li++; f = 0; }
								return setTimeout(tick, 120);
							}
							if ((args.bios || []).length) {
								emit("games-step", { stage: "bios", index: 0, total: args.bios.length, name: "", job: null });
								return setTimeout(end, 1200);
							}
							end();
						};
						tick();
					};
					const makeTick = () => {
						if (stop || copyOver) return;
						if (demo.paused) return setTimeout(makeTick, 120);
						if (mkDone === 0) emit("games-step", { stage: "make", index: mk, total: made.length, name: G(made[mk]).name, job: job(made[mk]) });
						mkDone = Math.min(1000, mkDone + 25);
						emit("progress", { phase: "gamemake", done: mk * 1000 + mkDone, total: made.length * 1000 });
						if (mkDone < 1000) return setTimeout(makeTick, 120);
						const p = made[mk], g = G(p), after = Math.round(est(p));
						emit("games-step", { stage: "sized", index: mk, total: made.length, name: g.name, job: job(p), sizes: [g.bytes, after] });
						if (p.make === "hive") emit("games-step", { stage: "made", index: mk, total: made.length, name: g.name, job: job(p),
							music: { path: "/demo/" + p.id + ".hive", cover: null, tracks: [[2, 40], [3, 40], [4, 40]] } });
						sent.made++;
						ready.push(p);
						mk++; mkDone = 0;
						if (mk < made.length) setTimeout(makeTick, 120); else makeOver = true;
					};
					let side = 0;
					const copyTick = () => {
						if (stop) return end();
						if (demo.paused) return setTimeout(copyTick, 120);
						if (!cur) {
							if (!ready.length) {
								if (makeOver) { copyOver = true; return extras(); }
								// The copy's spare time: the last game's covers and video, as main.rs's Side
								if (sentN && side < sentN) {
									const n = Math.floor(Date.now() / 256) % 3;
									emit("games-step", { stage: "side", index: n, total: 3, name: "Game " + sentN, job: null });
									if (n === 2) side = sentN;
									return setTimeout(copyTick, 300);
								}
								if (!cur && sentN && !waiting) { waiting = true; emit("games-step", { stage: "wait", index: 0, total: 0, name: "", job: null }); }
								return setTimeout(copyTick, 120);
							}
							waiting = false;
							cur = ready.shift(); curAt = 0;
							if (q.get("fail") === "full" && sentN === Math.floor(args.games.length / 2)) {
								sent.media = null;
								sent.cardFull = args.games.filter((p) => p === cur || ready.includes(p) || (made.includes(p) && made.indexOf(p) >= mk)).map(job);
								copyOver = true;
								return end();
							}
							emit("games-step", { stage: "send", index: sentN++, total: args.games.length, name: G(cur).name, job: job(cur), bytes: Math.round(est(cur)) });
						}
						const b = Math.round(est(cur));
						const step = Math.max(1, total / 60);
						curAt = Math.min(b, curAt + step);
						emit("progress", { phase: "gamecopy", done: copied + curAt, total });
						if (curAt >= b) {
							copied += b; sent.copied++; sent.bytes += b; sent.sourceBytes += G(cur).bytes;
							cur = null;
						}
						setTimeout(copyTick, 120);
					};
					if (made.length) setTimeout(makeTick, 300);
					setTimeout(copyTick, 300);
					return Promise.resolve();
				}
				const phases = args.action === "games" ? (made.length ? ["gamemake"] : []).concat(["gamecopy"])
					: args.action === "drive" ? (CLOSED[args.device] ? ["fetching"] : []).concat(["downloading"])
					// (PortMaster's file only downloaded: copied with the games, after)
					: (args.portmaster ? ["pmdownload"] : []).concat(["verifying"], closed, p8,
						args.action === "fresh" ? ["seed", "writing", "checking", "formatting"] : ["writing", "checking"]);
				const fail = q.get("fail");
				const tick = () => {
					if (stop) return emit("finished", { ok: false, cancelled: true, message: "cancelled" });
					if (fail === "get" && phase === 0 && done > 0)
						return emit("finished", { ok: false, cancelled: false,
							message: "Couldn't download from GitHub: the connection was cut. Check the network and try again." });
					if (fail === "write" && phases[phase] === "writing" && done > 0)
						return emit("finished", { ok: false, cancelled: false,
							message: "The card stopped answering while it was written (Input/output error). Try another reader or card." });
					if (demo.paused && phases[phase] === "gamemake") return setTimeout(tick, 120);
					// PICO-8's two files, PortMaster's file, or the image's bytes
					const total = phases[phase].startsWith("pico8") ? 2 : phases[phase].startsWith("pm") ? 663978984 : 352321536;
					done = Math.min(total, done + (total === 2 ? 1 : total / (phases[phase] === "gamemake" ? 240 : phase === 0 ? 8 : 40)));
					// Add games: which game is being compressed or sent, for
					// the bees
					if (args.action === "games" && args.games.length) {
						const list = phases[phase] === "gamemake" ? made : args.games;
						const i = Math.min(list.length - 1, Math.floor(done / total * list.length));
						if (i !== demo.gameAt || phases[phase] !== demo.stageAt) {
							// The game before made into a .hive: its music
							const was = demo.stageAt === "gamemake" && demo.gameAt != null ? made[demo.gameAt] : null;
							if (was) emit("games-step", { stage: "sized", index: demo.gameAt, total: made.length, name: demo.lastScan.games[was.id].name,
								job: args.games.indexOf(was), sizes: [demo.lastScan.games[was.id].bytes, Math.round(demo.lastScan.games[was.id].bytes * (was.make === "hive" ? 0.19 : 0.65))] });
							if (was && was.make === "hive")
								emit("games-step", { stage: "made", index: demo.gameAt, total: made.length, name: demo.lastScan.games[was.id].name,
									job: args.games.indexOf(was), music: { path: "/demo/" + was.id + ".hive", cover: null,
										tracks: [[2, 40], [3, 40], [4, 40]] } });
							demo.gameAt = i; demo.stageAt = phases[phase];
							emit("games-step", { stage: phases[phase] === "gamemake" ? "make" : "send", index: i, total: list.length,
								name: demo.lastScan.games[list[i].id].name, job: args.games.indexOf(list[i]) });
						}
					}
					emit("progress", { phase: phases[phase], done, total });
					if (done >= total) { phase++; done = 0; }
					if (phase < phases.length) return setTimeout(tick, 120);
					if (args.action === "games") {
						demo.gameAt = demo.stageAt = null;
						const skipped = args.games.filter((p) => demo.lastScan.games[p.id].card !== "new" && !p.overwrite).length;
						emit("games-copied", { copied: args.games.length - skipped, alreadyThere: skipped, bytes: 3e9, failed: [],
							stopped: false, cardRemoved: null, made: made.length,
							bios: (args.bios || []).map((b) => b.path.split("/").pop()), biosFailed: [], sourceBytes: 4.6e9,
							media: args.media ? { entries: args.media.details ? 4 : 0, covers: args.media.covers ? 4 : 0, videos: args.media.videos ? 4 : 0, failed: [] } : null });
					}
					// Set up here (Add games now): the card stays in, as a Mac
					// leaves it after a write, its volumes unmounted; open_games
					// mounts its ZYPEROS, and then it reads as ZyperOS's
					if (args.action === "fresh") {
						const c = cards.find((x) => x.id === args.card);
						if (c) Object.assign(c, { device: args.device, os: null, version: null, name: "ZYPEROS", games: 0, songs: 0,
							books: 0, volume: null, started: true });
						return emit("finished", { ok: true, cancelled: false, message: "" });
					}
					emit("finished", { ok: true, cancelled: false, message: "" });
				};
				setTimeout(tick, 300);
				return Promise.resolve();
			}
			default: return Promise.resolve(null);
			}
		},
	};
	return demo.api;
}
