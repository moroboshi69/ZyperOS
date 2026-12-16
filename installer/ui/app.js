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
// anything is written, and for an erase has a box to tick. A step with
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
// Under the clone boards' heading: how to tell one, and what has run on them
const CLONE_HINT = "A board with one RAM chip at the top left, beside the Rockchip chip, is a clone, even one printed "
	+ "R36S-V12 (a genuine V12 has two). The names are dArkOS's. None has run ZyperOS yet.";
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
const FLOW = ["device", "setup", "card", "action", "board", "source", "extras", "systems", "games", "compress", "review"];
const TRACK = { device: "Handheld", setup: "Games", card: "Card", action: "What to do", board: "Board", source: "ZyperOS",
	extras: "Extras", systems: "Systems", games: "Add Files", media: "Covers", compress: "Compress", review: "Review", write: "Write" };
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
	release: null,
	// The devices the release row installs (latest_zyperos): null until it
	// answers, and while GitHub can't be reached
	devices: null,
	releaseError: null,
	image: null,
	imageError: null,
	// The player's PICO-8 zip as check_pico8 found it ({path, name, version,
	// refused}), the name of one being checked, and why the file dialog
	// couldn't open
	pico8: null,
	pico8Checking: null,
	pico8Error: null,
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
	// The review's box, ticked for this card ("id size"), for an erase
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
	// Update over Flash Drive: the ZyperOS the handheld takes on its Update
	// Channel (handheld_release), by "<device> <channel>": {version} or
	// {error}, and the key being asked
	drive: {},
	driveAsking: null,
	// Add games (games.rs): the folders and files picked; the last look
	// through them (scan_games) and the card it was for; a look running and
	// how many files it has seen; the games ticked, by id; the shelf chosen
	// for a game that has none, and whether the card has it there; the
	// shelves open; what the last send did. Compressing, as Beehive's
	// Compress page asks it: whether to, what disc games are made into by
	// default, the quality on the slider, each game's own choice by id
	// ({make, preset}), and the folder the compressed files are kept in
	// (none: deleted once on the card)
	games: { paths: [], scan: null, scanCard: null, scanning: false, progress: null, error: null, on: new Set(),
		shelf: {}, there: {}, open: new Set(), copied: null, bios: {},
		sort: { key: "system", dir: 1 }, sel: new Set(), anchor: null, tickAnchor: null, search: "", hideThere: false,
		refused: new Map(), discsOpen: new Set(), biosFound: [], biosSkip: new Set(), biosAll: false, biosLooking: false, biosNote: null,
		compress: true, make: "hive", preset: "handheld", own: {}, keep: false, keepDir: null, rest: null,
		// What of the EmulationStation lists beside the games goes with them
		media: { details: true, covers: true, videos: true, coverShrink: true, coverLevel: "balanced", videoShrink: true, videoLevel: "balanced" },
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
// A message from the app as a sentence, its full stop added when it has none
const sentence = (t) => (/[.!?]$/.test(t) ? t : t + ".");
const NOT_MOUNTED = "The card's ZYPEROS volume is not mounted.";
// A handheld's Flash Drive (cards.rs's flash_drive): only the ZYPEROS part of
// the card in it, never the card. Shown with this, never chosen (cards.rs's
// FLASH_DRIVE, held to it by a test)
const FLASH_DRIVE = "A handheld's Flash Drive: only the ZYPEROS part of its card. To install or update, put the card in a card reader.";
const PM_FOLDER = "Roms/Ports/PortMaster-offline";
// Add's name on the What to do step, before its extras are chosen
const addName = (device) => (PORTS[device] ? "Add PICO-8 or PortMaster" : "Add PICO-8");
// "1 game", "12 games"
const gamesN = (n) => n.toLocaleString() + (n === 1 ? " game" : " games");
// What a card whose first start is still to come says of PortMaster's file
const pmLater = (device) => "PortMaster for use without Wi-Fi goes on after the card's first start: put the card back here then, and choose "
	+ addName(device) + ".";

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
function boardFor(device, action) {
	const boards = state.boards[device];
	if (action === "add" || !boards || !boards.length) return null;
	return boards.find((b) => b.id === state.board) || boards[0];
}

// The R36S's board by its name, with its panel where the name doesn't say it
// (a clone board's name always does)
function boardLabel(b) {
	return /panel/i.test(b.name) ? b.name : b.name + " · panel " + (b.panel || DEFAULT_PANEL);
}

// The board, in a sentence for the review
function boardLine(b) {
	return b ? " Board: " + boardLabel(b) + "." : "";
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
	if (card.flash_drive) return "To update the card itself, put it in a card reader.";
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

// A started card with ZyperOS: Add (PICO-8, PortMaster's file) is offered
// for it
function addable(card) {
	return !!(card && card.device && card.started && !card.flash_drive);
}

// Why Add can't be done on this card, which is addable(), or null if it can
function addBlocked(card) {
	if (!card) return null;
	if (!cardFor(card.device, state.device)) return otherDevice(card);
	if (!card.volume) return NOT_MOUNTED;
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

// No games now, after a card set up here: ejected, and the finished screen
// a fresh install's, ZyperOS on it and the handheld's setup next
$("skip-games-b").addEventListener("click", async () => {
	const card = selected();
	let ejected = false, error = "";
	try { await invoke("eject_card", { card: card ? card.id : "" }); ejected = true; } catch (e) { error = String(e); }
	state.afterWrite = false;
	state.job = { ...(state.job || {}), action: "fresh", skipped: true };
	finish({ ok: true, cancelled: false, message: "", ejected, eject_error: error });
});

// After a write that set the card up here (Add games now): on to Add games
// for the same card, still in. The track starts again from the games
function toGames() {
	state.afterWrite = true;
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

// Whether PICO-8 can go with this action onto this card: always into a card
// that never started (it rides along in the image's boot partition, and the
// first start moves it), as every fresh install is; into a started card's
// mounted ZYPEROS volume on an update or Add, and not when it isn't mounted
function p8Possible(card, action) {
	if (!card || !action) return false;
	if (action === "add") return addable(card) && !addBlocked(card);
	return action === "fresh" || !card.started || !!card.volume;
}
function carries(card, action) {
	return pico8Ok() && p8Possible(card, action);
}
function rides(card, action) {
	return action === "fresh" || !card.started;
}

// Whether PortMaster's file can go with this action onto this card: only
// into a started card's mounted ZYPEROS volume, on an update or Add, for a
// device that runs ports. A card whose first start is still to come has no
// ZYPEROS volume (pmLater()), and the file is far too big to ride in the
// image's boot partition as PICO-8 does
function pmPossible(card, action) {
	if (!PORTS[state.device] || !card || !card.device || !card.started || !card.volume) return false;
	return action === "add" ? !addBlocked(card) : action === "update" && !updateBlocked(card);
}

// PortMaster for use without Wi-Fi asked for, on a device that runs ports
function pmWanted() {
	return state.portmaster && !!PORTS[state.device];
}
function pmGoes(card, action) {
	return pmWanted() && pmPossible(card, action);
}

// Waiting for PortMaster's latest release, or why it can't be had and what
// to do
function pmWait() {
	return state.pmError ? { text: sentence(state.pmError) + " Turn it off to go on without it, or turn it on again to look again.", warn: true }
		: { text: "Looking for PortMaster on GitHub." };
}

// "664 MB"
function pmSize() {
	return state.pmRelease ? size(state.pmRelease.bytes) : "";
}

// What Add adds to the card, once its extras are chosen: the review's title
// and button, and the working screen's
function addTitle(card) {
	const pm = pmGoes(card, "add");
	if (pico8Ok() && pm) return "Add to card";
	if (pm) return "Add PortMaster";
	return "Add PICO-8";
}

// ---- the steps -------------------------------------------------------------

// Whether a step has anything to ask, for the choices made so far: the
// board for a device whose board is picked when a system is written; which
// ZyperOS when a system is written; the extras when PICO-8 or PortMaster can
// go on this card with this action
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
			// (all unticked there, the page stays, to tick one again)
			|| (state.games.compressScan === state.games.scan && !!(state.games.compressIds || []).length)));
	if (step === "games" || step === "compress") return false;
	switch (step) {
	// What to do: only where there is more than Erase to choose, a card
	// with a system of this installer's on it; a new card is erased
	case "action": return !card || !!card.device || !!card.flash_drive;
	case "board": return a !== "add" && !!BOARDS[state.device] && !!(state.boards[state.device] || []).length;
	case "source": return a !== "add";
	case "extras": return !card || !a || p8Possible(card, a) || pmPossible(card, a);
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
		if (!card && state.cardId) return { text: "The card isn't there anymore. Put it back in, or choose another.", warn: true };
		if (!state.cards.length) return { text: state.listed ? "Put a card in this computer." : "Looking for cards." };
		// A handheld's Flash Drive and no card that can be chosen: the card
		// itself has to go in a reader
		if (!card && !state.cards.some(choosable) && state.cards.some((c) => c.flash_drive))
			return { text: "Put the card in a card reader." };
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
			if (!offer) return { text: "Looking for ZyperOS on GitHub." };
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
			return state.openError ? { text: state.openError, warn: true } : { text: "Opening the card's ZYPEROS partition." };
		// Games, BIOS files, or both: BIOS files alone go on too
		const bios = biosPicks().length > 0;
		if (g.scanning) return { text: "Please wait while your games are looked through." };
		if (g.error) return { text: sentence(g.error), warn: true };
		if (!g.paths.length) return bios ? null : { text: "Add the folders your games are in, or find your BIOS files." };
		if (!g.scan) return { text: "Looking for games." };
		if (!g.scan.games.length) return bios ? null : { text: "No games were found there. Add another folder.", warn: true };
		if (!picked().length) return bios ? null : { text: "Tick the games to add." };
		const unsure = picked().find((x) => !x.tag);
		if (unsure) return { text: "Choose a shelf for " + unsure.name + ", or untick it.", warn: true };
		return null;
	}
	case "compress":
		if (state.games.compress && state.games.keep && !state.games.keepDir) return { text: "Choose the folder to keep the compressed games in." };
		return null;
	case "source":
		if (state.source === "release") {
			if (!state.release)
				return state.releaseError ? { text: state.releaseError, warn: true } : { text: "Looking for ZyperOS on GitHub." };
			// Offered for its image file, chosen while the release row is
			if (state.devices && !state.devices.includes(state.device))
				return { text: zyperos() + " has no card image for " + THE[state.device] + ". Choose an image file for it.", warn: true };
			return null;
		}
		if (state.imageReading) return { text: "Reading " + state.imageReading + "." };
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
	case "extras":
		// A zip that isn't PICO-8 for Raspberry Pi stops the write until it
		// is removed or another is chosen
		if (state.pico8Checking) return { text: "Checking the zip." };
		if (state.pico8 && state.pico8.refused)
			return { text: sentence(state.pico8.refused) + " Or remove it (×) to go on without PICO-8.", warn: true };
		if (state.action === "add" && !pico8Ok() && !pmGoes(card, "add"))
			return { text: PORTS[state.device] ? "Choose your PICO-8 zip, or turn on PortMaster." : "Choose your PICO-8 zip." };
		if (pmGoes(card, state.action) && !state.pmRelease) return pmWait();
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
		if (state.action === "fresh" && state.eraseFor !== eraseKey(card)) return { text: "Tick the box to erase this card." };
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
	if (blocker(card)) return;
	if (state.step === "review") return begin();
	const f = flow(card);
	const i = f.indexOf(state.step);
	if (i >= 0 && i + 1 < f.length) go(f[i + 1]);
}

function back() {
	const f = flow(selected());
	const i = f.indexOf(state.step);
	if (i > 0) go(f[i - 1]);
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
	device: () => ["Which handheld is the card for?", null],
	// With no card, the empty box says what to do
	setup: () => ["When will you add games?", "For a new install. Updating a card keeps its games as they are."],
	card: () => ["Which card?", state.cards.length ? "Cards show up here by themselves when you put them in." : null],
	action: (card) => ["What do you want to do?", card ? cardName(card) + " · " + size(card.size_bytes) : null],
	board: () => ["Which board is in your " + DEVICE[state.device] + "?",
		"Its name is printed on the board, under the back cover. It tells the card which screen panel to drive. "
		+ "One RAM chip at the top left, beside the Rockchip chip, means a clone board, even one printed R36S-V12: "
		+ "it is under Clone boards."],
	source: () => ["Which ZyperOS?", !state.release && state.releaseError ? "No release can be downloaded now: choose an image file."
		: state.release && state.devices && !state.devices.includes(state.device)
			? "The latest release has no card image for " + THE[state.device] + ": choose an image file for it."
			: "The latest release is right for most players."],
	extras: () => state.action === "add"
		? ["What do you want to add?", "Nothing else on the card changes."]
		: ["Anything else for this card?", "Optional. Choose Next to skip."],
	systems: () => ["Which systems go on the home?", "All of them are on. Turn off the ones you won't play, or choose Next to keep them all."],
	games: () => ["Add Files", "Add the folders your games and BIOS files are in. Each game goes on its system's shelf, each BIOS file into the card's Bios folder."],
	media: () => {
		const m = mediaOf();
		return ["Covers and videos", "Your folders have EmulationStation game lists (gamelist.xml) for "
			+ plural(m.games, "game", "games") + " you're adding. ZyperOS shows their names, details, covers and videos "
			+ "without scraping on the handheld."];
	},
	compress: () => {
		const n = picked().filter((x) => convertible(x.game)).length;
		return ["Compress " + (n === 1 ? "this disc game" : "these " + n.toLocaleString() + " games") + "?",
			"They take less room on the card, and play the same."];
	},
	review: (card) => [state.action === "add" ? addTitle(card) + "?" : state.action === "games" ? (picked().length ? "Add these games?" : "Copy these BIOS files?")
		: state.action === "fresh" ? "Erase this card?"
		: state.action === "drive" ? "Copy the update to the handheld?" : "Update this card?",
		"Check the card and your choices, then start."],
};

function render() {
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
	if (state.action === "add" && card && (!addable(card) || addBlocked(card))) state.action = null;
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
	renderPico8(card);
	renderPortMaster(card);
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
	nextB.disabled = !!stop;
	nextB.textContent = !review ? "Next" : state.action === "add" ? addTitle(card) : state.action === "games" ? (picked().length ? "Add games" : "Copy BIOS files")
		: state.action === "fresh" ? "Erase and install" : state.action === "drive" ? "Copy the update" : "Update card";
	nextB.classList.toggle("erase", review && state.action === "fresh");
	const note = $("note");
	note.classList.toggle("warn", !!(stop && stop.warn));
	// Set only when it changes: it is read out when it does
	const text = stop ? stop.text : "";
	if (note.textContent !== text) note.textContent = text;
	renderFoot();
	renderModel();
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
	const seen = items.map((s, i) => s !== "write" && (!main || FLOW.indexOf(s) <= state.reached || i < at));
	const ok = items.map((s, i) => seen[i] && (!main || !problem(s, card)));
	const bad = items.map((s, i) => main && i < at && !ok[i]);
	const open = items.map((s, i) => main && i !== at && seen[i] && (i < at || ok.slice(0, i).every(Boolean)));
	// Drawn again only when it changes, so the focus stays on its buttons
	// through the look for cards every two seconds
	const key = JSON.stringify([items, at, main, ok, open]);
	// The header says where: the step's number and name
	const where = Math.min(at, items.length - 1);
	$("where-n").textContent = "Step " + (where + 1) + " of " + items.length;
	$("where-name").textContent = TRACK[items[where]];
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
		b.title = TRACK[s];
		if (i === at) b.setAttribute("aria-current", "step");
		const n = document.createElement("span");
		n.className = "n";
		n.textContent = i + 1;
		const label = document.createElement("span");
		label.className = "label";
		label.textContent = TRACK[s];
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
		? "Good pick. It's still in testing on ZyperOS, so tell us how it goes."
		: "Good pick. Next, the card you'll put in it.";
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
	else $("step-sub").textContent = "Choose the one you want to put ZyperOS on.";
	$("step-sub").hidden = false;
}

function renderCards() {
	const list = $("cards");
	const key = JSON.stringify([state.cards, state.cardId]);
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
			const used = document.createElement("i");
			used.style.width = Math.max(0, Math.min(100, 100 * (1 - c.free_bytes / c.size_bytes))).toFixed(1) + "%";
			cap.append(used);
			const legend = document.createElement("span");
			legend.className = "legend";
			legend.textContent = size(c.free_bytes) + " free";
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
	$("no-card-title").textContent = state.listed ? "Put the card in this computer" : "Looking for cards";
	$("no-card-what").textContent = state.listed
		? "Zyper's bringing it over. It shows up here by itself. Only removable cards and drives are listed."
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
	let said;
	if (!c) said = n + " cards here. Which one is it?";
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
	$("update-what").textContent = blocked || "Writes the new system. Keeps the games, music and saves.";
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
	$("games-what").textContent = gamesWhy || "Copies your games onto the card, each on its system's shelf. Writes no system.";
	const offer = drive && state.drive[driveKey(card.handheld)];
	$("drive-value").textContent = offer && offer.version ? offer.version : "";
	const add = row("add");
	const why = addBlocked(card);
	add.hidden = !addable(card);
	add.disabled = add.hidden || !!why;
	$("add-title").textContent = addName(state.device);
	$("add-what").textContent = why || "Writes no system. Keeps everything else.";
	setOn("action", state.action);
	setOn("setup", state.setup);
}

// The R36S's boards as a list: the names printed on its boards, the most
// common first, then the rest, the clone boards, then each panel by its own
// name. "Not sure" is the card's own panel 4 and writes nothing
function renderBoards() {
	const box = $("boards");
	const boards = state.boards[state.device];
	if (!boards || !BOARDS[state.device]) return;
	if (box.dataset.device !== state.device) {
		box.replaceChildren();
		box.dataset.device = state.device;
		let list = null, group = null;
		for (const b of boards) {
			if (b.group !== group) {
				group = b.group;
				const g = document.createElement("div");
				g.className = "group";
				const head = document.createElement("h2");
				head.id = "board-group-" + b.group;
				head.textContent = BOARD_GROUPS[b.group] || b.group;
				list = document.createElement("div");
				list.className = "list boards";
				list.dataset.group = "board";
				list.setAttribute("role", "radiogroup");
				list.setAttribute("aria-labelledby", head.id);
				g.append(head);
				if (b.group === "clone") {
					const hint = document.createElement("p");
					hint.className = "hint group-hint";
					hint.textContent = CLONE_HINT;
					g.append(hint);
				}
				g.append(list);
				box.append(g);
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
	}
	for (const b of box.querySelectorAll("[data-value]")) {
		const on = b.dataset.value === state.board;
		b.classList.toggle("on", on);
		b.setAttribute("aria-checked", on);
	}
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

// The PICO-8 row: nothing chosen (or what the card has already), a zip being
// checked, a good one (on, as a chosen row), or one refused, in warning's
// color, until it is removed or another is chosen
function renderPico8(card) {
	const z = state.pico8;
	const row = $("pico8-row");
	let title, what, value = "Choose", on = false, warn = false;
	if (state.pico8Checking) {
		title = state.pico8Checking;
		what = "Checking the zip";
		value = "";
	} else if (z && z.refused) {
		title = z.name;
		what = z.refused;
		warn = true;
	} else if (z) {
		title = z.name;
		what = p8(z.version) + " · the Raspberry Pi build · "
			+ (card && state.action !== "add" && rides(card, state.action)
				? "rides in the card image, and its first start moves it to Bios/PICO-8" : "goes in Bios/PICO-8");
		value = "Change";
		on = true;
	} else if (card && typeof card.pico8 === "string") {
		title = p8(card.pico8) + " is on this card";
		what = "Choose a newer zip to replace it.";
	} else {
		title = "Your PICO-8";
		what = "The PICO-8 for Raspberry Pi zip you bought. Choose it, or drop it on this window.";
	}
	if (state.pico8Error && !state.pico8Checking) {
		what = state.pico8Error;
		warn = true;
	}
	$("pico8-title").textContent = title;
	const line = $("pico8-what");
	line.textContent = what;
	line.classList.toggle("warn", warn);
	$("pico8-value").textContent = value;
	row.classList.toggle("on", on);
	const x = !!z && !state.pico8Checking;
	row.classList.toggle("with-x", x);
	$("pico8-clear").hidden = !x;
}

// The PortMaster row, for a device that runs ports, on an update or Add of a
// started card: off until clicked; on, as a chosen row, with PortMaster's
// version and size and where it goes; GitHub not answering in warning's
// color. A card with the file already says so. On a card whose first start
// is still to come, a line says when it can go on instead
function renderPortMaster(card) {
	const possible = pmPossible(card, state.action);
	$("pm-group").hidden = !possible;
	const later = !!PORTS[state.device] && !possible && state.action !== "add" && !!card
		&& (state.action === "fresh" || !card.started);
	$("pm-later").hidden = !later;
	$("pm-later").textContent = later ? pmLater(state.device) : "";
	if (!possible) return;
	const row = $("pm-row");
	const r = state.pmRelease;
	const on = state.portmaster;
	let what, warn = false;
	if (!r) {
		what = state.pmError || "Looking for PortMaster's latest release.";
		warn = on && !!state.pmError;
	} else if (!on) {
		what = card.portmaster
			? "Its file is on this card. Turn on to put PortMaster " + r.version + " there instead."
			: "PortMaster's full installer, " + pmSize() + ", for its Install on the Ports shelf with no Wi-Fi.";
	} else {
		what = "PortMaster " + r.version + " · " + pmSize() + " · goes in " + PM_FOLDER;
	}
	const line = $("pm-what");
	line.textContent = what;
	line.classList.toggle("warn", warn);
	$("pm-value").textContent = on ? "On" : "Off";
	row.classList.toggle("on", on);
	row.setAttribute("aria-checked", on);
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
	note.hidden = !carries(card, "fresh");
	note.textContent = state.systemsOff.has("PICO8") ? "Your PICO-8 still goes on the card" : "On, for the PICO-8 you added";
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
// tick that names the card and its size
function renderReview(card) {
	if (state.step !== "review") return;
	for (const id of ["summary", "review-box", "review-hint"]) $(id).hidden = !card;
	if (!card) {
		$("review-name").textContent = "The card isn't there anymore";
		$("review-detail").textContent = "Put it back in, or go back to Card and choose another.";
		$("review-size").textContent = "";
		return;
	}
	const action = state.action;
	const add = action === "add";
	const fresh = action === "fresh";
	const drive = action === "drive";
	const games = action === "games";
	const plan = planFor(card);
	$("review-name").textContent = cardName(card);
	const [line] = describe(card);
	$("review-detail").textContent = [line, card.id].filter(Boolean).join(" · ");
	$("review-size").textContent = size(card.size_bytes);

	const rows = [
		["device", "Handheld", DEVICE[state.device] + (plan.board ? " · " + boardLabel(plan.board) : "")],
		["action", "What to do", add ? addTitle(card) : games ? "Add games" : fresh ? "Erase and install"
			: drive ? "Update over Flash Drive" : "Update card"],
	];
	if (fresh) rows.push(["action", "Games", plan.later ? "Later: your handheld sets up the card" : "Now: the card is set up here"]);
	if (games && plan.games.length) rows.push(["games", "Games", gamesN(plan.games.length) + " · " + size(plan.bytes)]);
	const bios = games ? biosPicks() : [];
	if (bios.length) rows.push(["games", "BIOS files", bios.length > 2 ? plural(bios.length, "file", "files") : bios.map((b) => b.path.split("/").pop()).join(", ")]);
	// The handheld's own Update Channel picks it: nothing to change here
	if (drive) rows.push([null, "ZyperOS", "ZyperOS " + driveVersion(card) + ", from GitHub · " + channel(card.handheld) + " channel"]);
	else if (!add && !games) rows.push(["source", "ZyperOS", state.source === "file" && state.image
		? state.image.name + (state.image.checksum ? "" : ", no SHA256SUMS beside it") : zyperos() + ", from GitHub"]);
	if (applies("extras", card)) {
		const ex = [];
		if (plan.pico8) ex.push("Your " + p8(plan.pico8.version));
		if (plan.portmaster) ex.push("PortMaster " + state.pmRelease.version + ", " + pmSize());
		rows.push(["extras", "Extras", ex.join(" · ") || "None"]);
	}
	if (applies("systems", card)) {
		const all = systemsFor(state.device).length, off = plan.systemsOff.length;
		rows.push(["systems", "Systems", off ? (all - off) + " of " + all + " on the home" : "All " + all]);
	}
	const sum = $("summary");
	const key = JSON.stringify(rows);
	if (sum.dataset.key !== key) sum.replaceChildren(...rows.map(([step, key, value]) => {
		const r = document.createElement("div");
		r.className = "row";
		const k = document.createElement("span");
		k.className = "key";
		k.textContent = key;
		const v = document.createElement("span");
		v.className = "text";
		const b = document.createElement("b");
		b.textContent = value;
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
	sum.dataset.key = key;

	const yours = plan.pico8 ? "Your " + p8(plan.pico8.version) : "";
	const pmLine = plan.portmaster ? " PortMaster's full installer, " + pmSize() + ", goes in " + PM_FOLDER + "." : "";
	const has = contents(card);
	let what = games
		? (plan.made ? gamesN(plan.made) + (plan.made === 1 ? " is" : " are") + " compressed first"
				+ (plan.keepDir ? ", and kept in " + plan.keepDir + "." : ", on this computer, and the compressed files deleted once on the card.") + " " : "")
			+ (plan.zips ? gamesN(plan.zips) + " in .7z files " + (plan.zips === 1 ? "is" : "are") + " repacked as .zip, which ZyperOS opens. " : "")
			+ (plan.games.length ? "Each game goes into its system's folder in Roms/ on the card, and is read back and compared before it is put in place. "
			+ "Games already on the card are asked about first. " : "")
			+ (bios.length ? (bios.length === 1 ? "The BIOS file goes" : "The BIOS files go") + " into the card's Bios folder. " : "")
			+ "Nothing else on the card changes, and no password is asked."
		: drive
		? "ZyperOS " + driveVersion(card) + "'s update goes in one folder on the handheld's card, each file checked against the release's SHA256SUMS. "
			+ "Nothing else on the card changes, and no password is asked. Then the Flash Drive is ejected."
		: add ? (plan.pico8 ? yours + " goes in Bios/PICO-8." : "") + pmLine + " Nothing else on the card changes, and no password is asked."
		: fresh
			? "Everything on it is erased" + (has.length ? ", " + has.join(", ") + " included" : "")
				+ ". Then " + zyperos() + " for " + THE[state.device] + " goes on." + (plan.pico8 ? " " + yours + " goes with it." : "")
			: zyperos() + " replaces the system on it. The games, music and saves stay."
				+ (plan.pico8 ? " " + yours + (plan.rides ? " goes with it." : " goes in Bios/PICO-8.") : "")
				+ pmLine;
	what = what.trim() + boardLine(plan.board);
	// What was chosen that can't go on this card, and why
	if (!add && !drive && !games && pico8Ok() && !plan.pico8) what += " Your PICO-8 is left out: " + lower(NOT_MOUNTED);
	if (!add && !drive && !games && pmWanted() && !plan.portmaster && card.started && !fresh) what += " PortMaster is left out: " + lower(NOT_MOUNTED);
	if (!add && !fresh && !games && card.started && !card.volume && !pico8Ok() && !pmWanted())
		what += " PICO-8 and PortMaster can't be added now: " + lower(NOT_MOUNTED);
	$("review-what").textContent = what;
	$("review-box").classList.toggle("erase", fresh);
	$("erase-row").hidden = !fresh;
	$("erase-check").checked = fresh && state.eraseFor === eraseKey(card);
	$("erase-text").textContent = "Erase " + cardName(card) + ", " + size(card.size_bytes);
	$("review-hint").textContent = add || drive || games ? "" : "Your computer may ask for your password to write the card.";
	$("review-hint").hidden = add || drive || games;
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
			pmLater: false, systemsOff: [], version: driveVersion(card) };
	// Add games takes nothing but the games
	if (action === "games") {
		const games = picked();
		return { card, device: state.device, action, pico8: null, rides: false, board: null, portmaster: false,
			pmLater: false, systemsOff: [], games, bytes: games.reduce((n, g) => n + g.bytes, 0),
			made: games.filter((g) => g.make === "hive" || g.make === "chd").length,
			zips: games.filter((g) => g.make === "zip" || g.make === "unpack").length,
			keepDir: state.games.compress && state.games.keep ? state.games.keepDir : null };
	}
	const add = action === "add";
	const withP8 = carries(card, action);
	const withPM = pmGoes(card, action);
	return { card, device: state.device, action, pico8: withP8 ? state.pico8 : null,
		rides: withP8 && !add && rides(card, action), board: boardFor(state.device, action),
		portmaster: withPM, pmLater: !!PORTS[state.device] && !add && !withPM && (action === "fresh" || !card.started),
		systemsOff: applies("systems", card) ? systemsOff(state.device) : [],
		// The handheld's first start sets the card up (install.rs's FreshLater)
		later: action === "fresh" && state.setup === "later" };
}

// ---- Add games -------------------------------------------------------------

// A game's shelf: the one found. One with no shelf known is with the games
// that can't be added
function shelfOf(g) {
	return g.tag || null;
}

// Whether the card has the game on its shelf
function thereOf(g) {
	return g.card;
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
	return g.scan.games.filter((x) => x.tag && g.paths.some((p) => under(x.path, p)) && !g.refused.has(x.id));
}

// The games ticked, each with its shelf, what it is made into there, at
// which quality, and about how big that is: {id, name, tag, make, preset, bytes}
function picked() {
	const g = state.games;
	if (!g.scan) return [];
	return addable().filter((x) => g.on.has(x.id)).map((x) => {
		const make = makeOf(x), preset = presetOf(x);
		return { id: x.id, name: x.name, tag: shelfOf(x), make, preset, bytes: estimateOf(x, make, preset), game: x };
	});
}

// ---- BIOS ---------------------------------------------------------------
//
// The BIOS the ticked games need on their shelves (games.rs's needs, from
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

// The BIOS rows: those the games ticked need, the optional ones of their
// shelves, then any other found among the player's files, suggested:
// [bios, games needing it]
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
	return known
		.filter((b) => (b.optional ? tags.has(b.tag) : need.has(b.key)) || found.has(b.key))
		.map((b) => [b, need.get(b.key) || 0]);
}

// Every BIOS the installer knows, and those on the card: the look's, else
// bios_info's, asked for the card chosen (the panel works with no game
// folder looked through)
function biosKnown() {
	const g = state.games, card = selected(), id = card ? card.id : null;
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

function renderBios() {
	const g = state.games;
	const rows = biosNeeded();
	const panel = $("bios-panel");
	// From the start, so the page says it's where BIOS files go too: what
	// the games ticked need once there are some
	panel.hidden = false;
	$("bios-sub").textContent = !(g.scan && g.scan.games.length)
		? "Some games start only with their system's BIOS file. Find yours with Look in a folder: they're copied to the card's Bios folder."
		: rows.length ? "The ones the games you tick need. The installer never downloads one: it copies yours."
		: "None of the games ticked needs one.";
	const look = $("bios-look");
	look.disabled = g.biosLooking;
	look.textContent = g.biosLooking ? "Looking…" : "Look in a folder";
	// The good copies found that the card hasn't, suggested
	const fresh = new Set(biosAllFound().filter((f) => f.good && !(biosOnCard(f.key) || {}).good && !g.biosSkip.has(f.key)).map((f) => f.key));
	const note = $("bios-found");
	note.textContent = g.biosNote || (fresh.size ? plural(fresh.size, "found to copy", "found to copy") : "");
	note.hidden = !note.textContent;
	note.classList.toggle("warn", !!g.biosNote);
	// The ones that need the player first: missing (and wanted), a wrong
	// copy, one found to copy; then those on the card. Never by its tick
	// box, so ticking one leaves it where it is. Four shown, the rest
	// behind Show all: the pane never scrolls
	const need = ([b]) => {
		const mine = biosMine(b.key), card = biosOnCard(b.key);
		if (mine && !mine.good) return 0;
		if (!mine && !(card && card.good)) return b.optional ? 3 : 0;
		if (mine && mine.good) return 1;
		return 2;
	};
	const all = rows.slice().sort((x, y) => need(x) - need(y));
	const SHOWN = 4;
	const more = $("bios-all");
	more.hidden = all.length <= SHOWN;
	more.textContent = g.biosAll ? "Show fewer ▴" : "Show all " + all.length + " ▾";
	const shown = g.biosAll ? all : all.slice(0, SHOWN);
	const key = JSON.stringify(shown.map(([b, n]) => [b.key, n, biosMine(b.key), biosOnCard(b.key), g.biosSkip.has(b.key)]));
	const box = $("bios-rows");
	if (box.dataset.key === key) return;
	box.dataset.key = key;
	box.replaceChildren(...shown.map(([b, n]) => {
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
		what.textContent = b.optional ? "Optional, for " + b.what : "For " + b.what + (n ? " · " + plural(n, "game", "games") + " ticked" : "");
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
		// Its box: ticked, the player's good copy goes onto the card (a new
		// one ticked); greyed with nothing of theirs good to copy
		const tick = document.createElement("input");
		tick.type = "checkbox";
		tick.className = "bios-tick";
		tick.dataset.biosTick = b.key;
		const can = !!(mine && mine.good);
		tick.disabled = !can;
		tick.checked = can && !skip;
		tick.title = can ? (skip ? "Not copied onto the card: tick to copy it" : "Copied onto the card: untick to leave it out")
			: "Nothing of yours to copy: click the row to choose your copy";
		tick.setAttribute("aria-label", "Copy " + biosFile(b) + " onto the card");
		r.append(tick, name, st, what);
		return r;
	}));
}

$("bios-all").addEventListener("click", () => {
	state.games.biosAll = !state.games.biosAll;
	render();
});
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
			g.biosNote = found.length ? null : "No BIOS files the installer knows were in that folder or its folders.";
		}
	} catch (err) {
		g.biosNote = sentence(String(err));
	} finally {
		g.biosLooking = false;
		render();
	}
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
	if (e.target.closest("[data-bios-tick]")) return;
	const b = e.target.closest("[data-bios]");
	if (!b) return;
	try {
		const f = await invoke("pick_bios", { key: b.dataset.bios });
		if (f) state.games.bios[f.key] = f;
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
const MAKE_NAME = { same: "As it is", hive: ".hive", chd: ".chd", zip: ".zip", unpack: "Unpacked" };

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
	const i = x.info || {};
	if (make === "hive") return (i.hive && i.hive[preset]) || x.bytes;
	if (make === "chd") return i.chd || x.bytes;
	if (make === "zip" || make === "unpack") return i.unpacked || x.bytes;
	return x.bytes;
}

function renderCompress() {
	if (state.step !== "compress") return;
	const g = state.games;
	const list = picked().filter((x) => convertible(x.game));
	// The games listed here: every one ticked that can be compressed, and
	// stays listed when unticked here (unticked: neither compressed nor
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
	const key = JSON.stringify(rowsOf.map((x) => [x.id, x.make, x.preset, g.own[x.id]]));
	if (box.dataset.key !== key) {
		box.dataset.key = key;
		box.replaceChildren(...rowsOf.map((x) => {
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
			const m = makesOf(x.game);
			const def = m.includes(g.make) ? g.make : m.find((k) => k === "hive" || k === "chd");
			fmt.append(new Option("Default (" + MAKE_NAME[def] + ")", ""), ...m.map((k) => new Option(MAKE_NAME[k], k)));
			fmt.value = own.make || "";
			row.append(name, fmt);
			if (x.make === "hive") {
				const q = document.createElement("select");
				q.dataset.id = x.id;
				q.dataset.what = "preset";
				q.setAttribute("aria-label", "Quality for " + x.name);
				q.append(new Option("Default (" + qualityName(presetOf({ ...x.game, id: -1 })) + ")", ""));
				for (const st of QUALITY) {
					const o = new Option(st.name, st.id);
					if (st.id === "archival" && x.game.info.noFlac) { o.disabled = true; o.textContent = "Lossless (not for this system)"; }
					q.append(o);
				}
				q.value = own.preset || "";
				row.append(q);
			}
			const meta = document.createElement("span");
			meta.className = "game-meta";
			meta.textContent = x.make === "same" ? size(x.game.bytes) : size(x.game.bytes) + " → about " + size(x.bytes);
			row.append(meta);
			return row;
		}));
	}
	// As ticked now: one unticked is greyed, its menus off
	for (const row of box.children) {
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
// forgotten, and the games ticked again as found (those the card has, and a
// different file of the same name, left unticked)
async function scanGames() {
	const g = state.games;
	const card = selected();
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
	// read), ticked as the player leaves them
	g.scanning = true;
	g.pace = null;
	g.progress = null;
	g.scanCard = card ? card.id : null;
	const asked = (scanGames.asked = (scanGames.asked || 0) + 1);
	render();
	try {
		const scan = await invoke("scan_games", { paths: g.paths, card: g.scanCard, media: mediaLook() });
		if (asked !== scanGames.asked) return;
		// What was ticked, by where each game is, as it is now (ticked or
		// unticked while the new folder was read), kept for each game found
		// again; numbers can change, so the rest goes
		const before = g.scan ? new Map(g.scan.games.map((x) => [x.path, g.on.has(x.id)])) : new Map();
		const wasOpen = g.scan ? g.open : null;
		g.scan = scan;
		g.on = new Set();
		g.sel = new Set();
		g.anchor = g.tickAnchor = null;
		g.refused = new Map();
		g.discsOpen = new Set();
		// Ticked as before for a game found before; a new one ticked when the
		// card hasn't it (nor a different file of its name)
		for (const x of scan.games) {
			if (!x.tag) continue;
			if (before.has(x.path) ? before.get(x.path) : x.card === "new") g.on.add(x.id);
		}
		// Few systems' games: every group open; many: the player opens each.
		// Groups the player opened stay open
		g.open = new Set(scan.games.length <= 60 ? scan.games.map((x) => x.tag || "") : []);
		if (wasOpen) for (const t of wasOpen) g.open.add(t);
	} catch (e) {
		if (asked !== scanGames.asked) return;
		g.error = String(e);
	}
	g.scanning = false;
	render();
}

// The folders picked are this run's only: a new run starts with none.
// (Those an older installer kept are forgotten.)
try { localStorage.removeItem("zyperos-installer.game-folders"); } catch (_) { /* none kept */ }

// Folders or files added to the ones picked, each once, and looked through
// again (what was ticked stays ticked)
function addGamePaths(paths) {
	const g = state.games;
	const fresh = paths.filter((p) => !g.paths.includes(p));
	if (!fresh.length) return;
	g.paths = g.paths.concat(fresh);
	scanGames();
}

// A folder taken away: its games go, with no new look, and every other
// game stays as it was ticked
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

function compareBy(key) {
	const name = (a, b) => a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
	switch (key) {
	case "system": return (a, b) => (SYS_ORDER.get(a.tag) ?? 999) - (SYS_ORDER.get(b.tag) ?? 999) || name(a, b);
	case "type": return (a, b) => typeOf(a).kind.localeCompare(typeOf(b).kind) || typeOf(a).ext.localeCompare(typeOf(b).ext) || name(a, b);
	case "size": return (a, b) => a.bytes - b.bytes || name(a, b);
	case "made": return (a, b) => ((savingOf(a) || { bytes: a.bytes }).bytes - (savingOf(b) || { bytes: b.bytes }).bytes) || name(a, b);
	case "saves": return (a, b) => ((savingOf(a) || { pct: 0 }).pct - (savingOf(b) || { pct: 0 }).pct) || name(a, b);
	case "card": return (a, b) => CARD_ORDER[a.card] - CARD_ORDER[b.card] || name(a, b);
	default: return name;
	}
}

// The rows in the order shown: by system in groups (a group closed shows
// only its heading), else one list sorted by the column chosen
function tableOrder() {
	const g = state.games;
	const list = shownGames().sort(compareBy(g.sort.key));
	if (g.sort.dir < 0) list.reverse();
	if (g.sort.key !== "system") return { rows: list.map((x) => ({ game: x })), games: list };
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

function systemChip(tag) {
	const c = cell("gt-sys", SHELF_NAME[tag] || tag);
	c.style.setProperty("--sys", SYS_COLOR.get(tag) || "var(--text-dim)");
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
		d.title = dups.get(x.id) + " games named " + x.name + " for " + SHELF_NAME[x.tag] + " were found: tick only the one you want.";
		name.append(d);
	}
	name.title = x.path + (x.why ? "\nFound " + x.why : "");
	const t = typeOf(x);
	const type = cell("gt-type");
	type.append(cell("gt-kind", t.kind), cell("gt-ext", t.ext));
	type.title = t.title || "";
	const s = savingOf(x);
	// compressed: its format and about how big; and the share it saves
	const made = cell("gt-made gt-num");
	const pct = cell("gt-pct gt-num");
	if (s) {
		made.append(cell("gt-can", "." + s.make), cell("gt-madesize", size(s.bytes)));
		made.title = "As a ." + s.make + (s.make === "hive" ? " at " + qualityName(s.preset) + " audio quality" : "")
			+ ": about " + size(s.bytes) + ". An estimate from how much music and data it has.";
		pct.textContent = s.pct + "%";
		pct.title = "About " + size(s.saves) + " less than " + size(x.bytes);
	} else {
		made.textContent = "—";
		pct.textContent = "—";
		pct.classList.add("none");
	}
	const card = cell("gt-card", x.card === "same" ? "On the card" : x.card === "different" ? "Different file there" : "");
	r.append(tick, name, systemChip(x.tag), type, cell("gt-size gt-num", size(x.bytes)), made, pct, card);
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
	r.className = "gt-row gt-group" + (g.open.has(tag) ? " open" : "");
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
	table.hidden = !scan || !addable().length;
	$("gt-tools").hidden = table.hidden;
	if (table.hidden) return;
	const dups = duplicates();
	const order = tableOrder();
	const body = $("gt-body");
	// (and what compressing makes of each, for its Compressed and Savings)
	const key = JSON.stringify([g.sort, g.search, g.hideThere, [...g.open], [...g.discsOpen], g.paths, scan.id, [...g.refused.keys()],
		g.compress, g.make, g.preset, g.own]);
	if (body.dataset.key !== key) {
		const kids = [];
		for (const row of order.rows) {
			if (row.group) kids.push(groupRow(row.group, row.list));
			else {
				kids.push(gameRow(row.game, dups));
				if (g.discsOpen.has(row.game.id)) kids.push(...discRows(row.game));
			}
		}
		body.replaceChildren(...kids);
		body.dataset.key = key;
		renderTable.games = order.games;
	}
	// Ticks, choices and counts, as they stand
	for (const r of body.children) {
		if (r.dataset.id != null) {
			const id = +r.dataset.id;
			r.querySelector("input").checked = g.on.has(id);
			r.classList.toggle("on", g.sel.has(id));
			r.classList.toggle("there", order.games.find((x) => x.id === id)?.card === "same");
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
	for (const b of document.querySelectorAll(".gt-sort")) {
		const on = b.dataset.sort === g.sort.key;
		b.setAttribute("aria-sort", on ? (g.sort.dir > 0 ? "ascending" : "descending") : "none");
		b.classList.toggle("on", on);
	}
	$("gt-hide-there").checked = g.hideThere;
	if ($("gt-search").value !== g.search) $("gt-search").value = g.search;
	renderSpace();
}

// The EmulationStation lists over the games ticked (games.rs's media): how
// many lists, how many games have media, and the covers' and videos' bytes;
// a list whose every game is ticked brings all its media (esmedia.rs)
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
	lossless: "Shrunk to the size ZyperOS draws a cover at, 512 on its longest edge, every colour kept.",
	sharp: "Shrunk to the size ZyperOS draws it at, 256 colours at high quality. A JPEG at 88.",
	balanced: "Shrunk to the size ZyperOS draws it at, 256 colours, as pngquant's quality 40–60. On a handheld's screen you can't tell them apart.",
	smallest: "Shrunk to the size ZyperOS draws it at, the fewest colours pngquant's quality 20–45 allows: some banding in skies.",
};
// (box, video kbit/s, sound kbit/s): shrink.rs's VideoLevel::how
// The same, in a line under the pane's switches
// (all drawn at the size ZyperOS shows a cover, 512 on its longest edge)
const COVER_SHORT = { lossless: "512 px, every colour", sharp: "512 px, 256 colours", balanced: "512 px, 256 colours", smallest: "512 px, fewest colours" };
const VIDEO_LEVELS = { light: ["640×480", 1500, 128], balanced: ["640×480", 900, 96], small: ["480×360", 500, 96], smallest: ["320×240", 300, 96] };

function renderMedia() {
	const w = state.games.media, m = mediaOf();
	const g = state.games;
	// From the start, and with no game folder: what to bring is chosen
	// before the look, which reads only what's switched on
	$("media-pane").hidden = false;
	const looked = mediaLooked();
	if (g.encoder === undefined) {
		// none until it answers; one that can't answer has none to offer
		g.encoder = null;
		invoke("video_encoder").then((e) => { g.encoder = e; renderMedia(); }, () => {});
	}
	const enc = g.encoder;
	// Before a look, or one that didn't read it: nothing to say yet
	const known = (k) => g.scan && picked().length && looked[k] && w[k];
	const what = {
		details: !known("details") ? "from game lists" : m.lists ? "from " + plural(m.lists, "game list", "game lists") : "no game lists found",
		covers: !known("covers") ? "" : m.covers ? size(m.covers) : "none found",
		videos: !known("videos") ? "" : m.videos ? size(m.videos) : "none found",
	};
	for (const b of document.querySelectorAll("#media-pane [data-media]")) {
		const k = b.dataset.media;
		// (one read and not there can't be brought; else it can be chosen)
		const has = !known(k) || (k === "details" ? !!m.lists : !!m[k]);
		b.disabled = !has;
		b.setAttribute("aria-checked", has && w[k]);
		b.closest(".media-row").classList.toggle("off", !has || !w[k]);
		b.closest(".media-row").querySelector("[data-what]").textContent = what[k];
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
	$("media-note").textContent = w.videos && enc === null ? "Videos go at full size: making them smaller needs ffmpeg." : "";
	$("media-head").title = "Manuals and screenshots stay behind: ZyperOS shows neither. Each cover and video made smaller is kept, so a second card takes them from there.";
}

// The games ticked against the card's free room, and what compressing
// saves of it
function renderSpace() {
	const g = state.games;
	const card = selected();
	const on = picked().filter((x) => x.game.card !== "same");
	const need = on.reduce((n, x) => n + x.bytes, 0) + mediaBytes();
	const saved = on.reduce((n, x) => n + Math.max(0, x.game.bytes - x.bytes), 0);
	const box = $("games-space");
	box.hidden = !g.scan || !card || card.free_bytes == null;
	if (box.hidden) return;
	const total = card.size_bytes, free = card.free_bytes, used = total - free;
	$("space-used").style.width = Math.min(100, used / total * 100) + "%";
	$("space-new").style.width = Math.max(0, Math.min(100 - used / total * 100, need / total * 100)) + "%";
	box.classList.toggle("over", need > free);
	$("space-text").textContent = (need > free ? "Too big: " : "") + "The games ticked need about " + size(need) + " of the "
		+ size(free) + " free on the card" + (saved > 0 ? " · compressing saves about " + size(saved) : "") + ".";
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
			? "could be for " + x.choices.map((t) => SHELF_NAME[t]).join(", ") + ": put it in a folder named for its system and look again"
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

$("games-folders").addEventListener("click", async () => {
	try { addGamePaths(await invoke("pick_games", { folders: true })); } catch (e) { state.games.error = String(e); render(); }
});
$("games-files").addEventListener("click", async () => {
	try { addGamePaths(await invoke("pick_games", { folders: false })); } catch (e) { state.games.error = String(e); render(); }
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
for (const b of document.querySelectorAll(".gt-sort")) {
	b.addEventListener("click", () => {
		const s = state.games.sort;
		if (s.key === b.dataset.sort) s.dir = -s.dir; else { s.key = b.dataset.sort; s.dir = b.dataset.sort === "size" || b.dataset.sort === "saves" ? -1 : 1; }
		render();
	});
}
$("gt-body").addEventListener("mousedown", (e) => { if (e.shiftKey) e.preventDefault(); });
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
$("gt-body").addEventListener("dblclick", (e) => {
	const row = e.target.closest(".gt-game");
	if (!row || e.target.closest(".gt-tick")) return;
	tickAll([+row.dataset.id]);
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
	// Looked through for another card: again, for this one
	if (g.scan && card && g.scanCard !== card.id && !g.scanning) scanGames();
	// The folders picked, each with its x
	const sources = $("game-sources");
	const add = sources.querySelector(".game-add");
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
			r.append(t, x);
			return r;
		}), add);
		sources.dataset.key = key;
	}
	$("games-drop").hidden = !TAURI;
	const status = $("games-status");
	const scan = g.scan;
	status.hidden = !scan;
	if (scan) {
		const all = addable(), on = picked();
		status.textContent = gamesN(all.length) + " found · " + on.length.toLocaleString() + " ticked, "
			+ size(on.reduce((n, x) => n + x.bytes, 0)) + (scan.cut ? " · The look stopped at 500,000 files: pick fewer folders." : "");
	}
	renderWait();
	renderTable();
	// With the table, the count goes on its search line
	const tools = !$("gt-tools").hidden;
	$("gt-count").textContent = tools ? status.textContent : "";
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
	state.deviceByHand = byHand;
	state.action = defaultAction(selected());
	state.actionByHand = false;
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
	const waiting = () => state.screen === "finished" && state.games.rest;
	if ((state.screen !== "main" && !waiting()) || state.looking) return;
	state.looking = true;
	let cards;
	try { cards = await invoke("list_cards"); } catch (_) { return; } finally { state.looking = false; }
	state.listed = true;
	if (waiting()) {
		state.cards = cards;
		renderRest();
		return;
	}
	if (state.screen !== "main") return;
	const before = state.cardId;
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
	state.pico8Error = null;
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
$("pico8-row").addEventListener("click", async () => {
	if (state.pico8Checking) return;
	let path;
	try { path = await invoke("pick_pico8"); } catch (e) {
		state.pico8Error = String(e);
		render();
		return;
	}
	usePico8(path);
});
$("pico8-clear").addEventListener("click", () => {
	state.pico8 = null;
	state.pico8Error = null;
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
// Full size, or made smaller at a level
for (const [id, on, level] of [["cover-level", "coverShrink", "coverLevel"], ["video-level", "videoShrink", "videoLevel"]]) {
	$(id).addEventListener("change", (e) => {
		const w = state.games.media;
		w[on] = !!e.target.value;
		if (e.target.value) w[level] = e.target.value;
		render();
	});
}

$("pm-row").addEventListener("click", () => {
	state.portmaster = !state.portmaster;
	// GitHub didn't answer before: asked again
	if (state.portmaster && !state.pmRelease) findPortMaster();
	render();
});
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

$("erase-check").addEventListener("change", (e) => {
	state.eraseFor = e.target.checked ? eraseKey(selected()) : null;
	render();
});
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
	if (name !== "working") { musicClose(); scenes.stop(); }
	if (name === "working") compressPaused = false;
	state.screen = name;
	renderFoot();
	renderUpdate();
	renderTrack(selected());
	renderModel();
}

// ---- the write -----------------------------------------------------------

const STEPS = ["get", "pico8", "portmaster", "make", "write", "check", "eject"];
const STEP_OF = { reading: "get", fetching: "get", downloading: "get", verifying: "get", pmdownload: "get", pico8: "pico8",
	pico8check: "pico8", pmcopy: "portmaster", pmcheck: "portmaster", seed: "get", writing: "write", checking: "check", gamecopy: "write", gameart: "write", gamemake: "make",
	formatting: "check", ejecting: "eject" };

function step(now) {
	const at = STEPS.indexOf(now);
	for (const li of $("steps").children) {
		const i = STEPS.indexOf(li.dataset.step);
		li.classList.toggle("done", i < at);
		li.classList.toggle("now", i === at);
	}
}

// Where the PICO-8 step says the files go
function pico8Where(job) {
	return job.rides ? "Into the card image's boot partition. The handheld's first start moves it to Bios/PICO-8."
		: "Into Bios/PICO-8 on " + cardName(job.card) + ". Only this card gets it.";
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
		(first || row.firstChild).focus();
	});
}

// Add games, before the send: as Beehive's Send to Device asks, each game
// on the card already (Skip first; Skip all and Overwrite all when there
// are several), each compressed game already in the folder kept (use it,
// or make it again), and the room. Returns the picks, or null to go back
async function askGames(card, c) {
	const g = state.games;
	// BIOS files only: nothing to check
	if (!c.games.length) return [];
	const picks = c.games.map((x) => ({ id: x.id, tag: x.tag, make: x.make, preset: x.preset, overwrite: false, reuse: false }));
	let check;
	try {
		check = await invoke("games_check", { scan: g.scan.id, picks, card: card.id, keep: c.keepDir });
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
			let a = all || await askInline(c.games[i].name + " is already on the card.",
				[...(many ? [["Overwrite all", "overwriteAll"], ["Skip all", "skipAll"]] : []), ["Overwrite", "overwrite"], ["Skip", "skip", true]]);
			if (a === "skipAll" || a === "overwriteAll") { all = a === "skipAll" ? "skip" : "overwrite"; a = all; }
			picks[i].overwrite = a === "overwrite";
		}
		let same = null;
		for (let i = 0; i < picks.length; i++) {
			if (!check.madeThere[i]) continue;
			let a = same || await askInline("This game is already compressed: " + c.games[i].name + " is in " + c.keepDir + ".",
				[["Use it, and the same for the others", "useAll"], ["Make it again", "again"], ["Use it", "use", true]]);
			if (a === "useAll") { same = "use"; a = "use"; }
			picks[i].reuse = a === "use";
		}
		// Room on the card for what isn't there yet
		const need = check.bytes.reduce((n, b, i) => n + (check.onCard[i] && !picks[i].overwrite ? 0 : b), 0);
		if (check.free != null && need > check.free) {
			const go = await askInline("These games need about " + size(need) + ", and only " + size(check.free)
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
	if (c.action === "games") {
		// The rest of a send the card's removal stopped, as asked then
		const rest = state.games.rest;
		state.games.rest = null;
		if (rest) c.games = c.games.filter((x) => rest.picks.some((p) => p.id === x.id));
		picks = rest ? rest.picks : await askGames(card, c);
		if (!picks) return;
		state.games.lastPicks = picks;
		c.bios = biosPicks();
		c.made = picks.filter((p) => (p.make === "hive" || p.make === "chd" || p.make === "zip" || p.make === "unpack") && !p.reuse).length;
	}
	const add = c.action === "add";
	const drive = c.action === "drive";
	const games = c.action === "games";
	const local = !add && !drive && !games && state.source === "file" && state.image;
	state.lastFlow = flow(card);
	state.job = { ...c, local: !!local, wrote: false, copied: false, pmCopied: false, phase: null, samples: [] };
	state.games.copied = null;
	state.job.started = Date.now();
	if (games) queueStart(c); else { state.queue = null; $("queue").hidden = true; }
	$("working-title").textContent = games ? (c.games.length ? "Adding your games" : "Copying your BIOS files") : add ? (c.portmaster ? (c.pico8 ? "Adding PICO-8 and PortMaster" : "Adding PortMaster")
		: "Adding your PICO-8") : c.action === "fresh" ? "Installing ZyperOS" : drive ? "Copying the update" : "Updating the card";
	$("working-card").textContent = cardName(c.card) + " · " + size(c.card.size_bytes) + " · for " + THE[c.device];
	// A local image without a SHA256SUMS has nothing to check first; Add
	// PICO-8 neither gets nor writes a system
	const unchecked = local && !state.image.checksum;
	$("step-get").textContent = local && !c.portmaster ? "Check" : "Download";
	const li = (name) => $("steps").querySelector(`[data-step="${name}"]`);
	li("get").hidden = ((add || unchecked) && !c.portmaster) || games;
	li("pico8").hidden = !c.pico8;
	li("portmaster").hidden = !c.portmaster;
	// Update over Flash Drive's files are checked as they download, onto
	// the card: no write or read-back of their own
	li("write").hidden = add || drive;
	$("step-write").textContent = games ? "Copy" : "Write";
	// Add's read-backs are each in its own step when PortMaster's is one;
	// each game's is in its copy
	li("check").hidden = (add && c.portmaster) || drive || games;
	li("make").hidden = !games || !c.made;
	sceneStop();
	step(games ? (c.made ? "make" : "write") : c.portmaster ? "get" : add ? "pico8" : unchecked ? (c.pico8 ? "pico8" : "write") : "get");
	$("bar-fill").style.width = "0";
	const biosOnly = games && !c.games.length;
	$("phase").textContent = biosOnly ? "Copying " + plural(c.bios.length, "BIOS file", "BIOS files") + " to Bios"
		: games ? (c.made ? "Compressing " + gamesN(c.made) : "Copying " + gamesN(c.games.length)) : c.portmaster ? "Getting PortMaster" : add ? "Copying pico8_64 · 1 of 2"
		: local ? "Opening the card" : drive ? "Getting ZyperOS " + c.version : "Getting " + zyperos();
	$("detail").textContent = biosOnly ? "Into the card's Bios folder, read back and compared." : games ? WORDS[c.made ? "gamemake" : "gamecopy"][1] : c.portmaster ? "" : add ? pico8Where(state.job)
		: unchecked ? "Your computer may ask for your password to write the card." : "";
	$("cancel").disabled = false;
	show("working");
	try {
		await invoke("start", { card: c.card.id, size: c.card.size_bytes, device: c.device,
			action: c.later ? "fresh-later" : c.action,
			image: local ? state.image.path : null, pico8: c.pico8 ? c.pico8.path : null,
			portmaster: !!c.portmaster, board: c.board ? c.board.id : null, systemsOff: c.systemsOff,
			games: picks, keep: games ? c.keepDir : null, bios: games ? c.bios : null,
			scan: games && state.games.scan ? state.games.scan.id : null,
			media: games ? mediaPick() : null });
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
		"For the list of graphics and Wi-Fi files its own system needs, so this card gets exactly those."],
	fetching: ["Getting the graphics and Wi-Fi files",
		"From where the image's list says they are published, each one checked against its checksum, then put on this card only. ZyperOS can't include them itself."],
	downloading: ["Downloading", "From GitHub, then checked against the release's SHA256SUMS."],
	verifying: ["Checking the image", "Against the SHA256SUMS beside it, before anything is written."],
	writing: ["Writing", null],
	checking: ["Reading back", "Everything written is read back and compared, to be sure the card holds it."],
	seed: ["Reading ZyperOS from the image", "Its own files, to go onto the card now, so the handheld's first start has nothing to copy."],
	gamecopy: ["Copying games", "Each one into its system's folder in Roms/, read back and compared before it is put in place."],
	gamemake: ["Compressing", "Each game made into a .hive or .chd on this computer, and read back and checked before it is copied."],
	gameart: ["Getting box art", "Each game's cover from libretro-thumbnails, into the .media folder beside it, and into its system's gamelist.xml where there is one."],
	formatting: ["Making the games partition",
		"ZYPEROS, over the rest of the card, with ZyperOS on it, then read back and compared. The handheld's first start goes straight to its setup."],
};

// Zyper on the working screen, doing what the installer is: running for
// what comes from the internet, carrying the card while it is written, a
// game while games are copied, walking while things are checked, wagging
// over box art. Lying down, tired, while there is a long way to go
const WORK_ZYPER = {
	downloading: "run", fetching: "run", pmdownload: "run",
	writing: "carry-card", formatting: "carry-card", seed: "carry-card", pico8: "carry-card", pmcopy: "carry-card",
	gamecopy: "carry-game", gameart: "wag", ejecting: "wag",
};
// A scene of his for each long wait (scenes.js): the paper fetched while
// something downloads, a bone buried while the card is written, the hydrant
// inspected while it is read back, a sock stolen while the games partition
// is made and while the card is ejected. The
// paper's headline names what is downloading. Adding games has its queue
// here, and the bees and Zyper in the bottom bar
const WORK_SCENE = {
	downloading: "paper", fetching: "paper", pmdownload: "paper",
	writing: "bone", seed: "bone", pico8: "bone", pmcopy: "bone",
	reading: "hydrant", verifying: "hydrant", checking: "hydrant", pico8check: "hydrant", pmcheck: "hydrant",
	formatting: "sock", ejecting: "sock",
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
	workZyper(p.phase, 0);
	if (p.phase !== job.phase) {
		job.phase = p.phase;
		job.samples = [];
	}
	// On Linux the writer reads the image's list again itself, after PICO-8
	// or PortMaster may have gone onto the card: the steps never go back
	const now = STEP_OF[p.phase];
	if (p.phase !== "reading" || STEPS.indexOf(now) >= STEPS.indexOf(job.step)) job.step = now;
	step(job.step);
	const bar = $("bar-fill");
	if (p.phase === "ejecting") {
		bar.style.width = "100%";
		const flash = job.action === "drive" || (job.card && job.card.flash_drive);
		$("phase").textContent = flash ? "Ejecting the Flash Drive" : "Ejecting the card";
		$("detail").textContent = job.action === "drive" ? "So the handheld has its card back, and finds the update."
			: flash ? "So the handheld has its card back, with the games on its shelves."
			: "So it can come out safely.";
		$("cancel").disabled = true;
		return;
	}
	if (p.phase === "writing" || p.phase === "checking" || p.phase === "formatting" || (p.phase === "gamecopy" && p.done > 0)) job.wrote = true;
	const part = p.total ? p.done / p.total : 0;
	bar.style.width = part * 100 + "%";
	scenes.progress(part * 100, SCENE_WHAT[p.phase]);
	// The player's PICO-8, by its two files: copied (into Bios/PICO-8, or the
	// image's boot partition), then read back from Bios/PICO-8 (Add PICO-8's
	// Read back step)
	if (p.phase === "pico8" || p.phase === "pico8check") {
		const add = job.action === "add";
		if (p.phase === "pico8check") {
			if (add && !job.portmaster) step("check");
			if (p.done === p.total) job.copied = true;
		}
		$("phase").textContent = p.phase === "pico8check" ? "Reading back · 2 files"
			: p.done === 0 ? "Copying pico8_64 · 1 of 2" : "Copying pico8.dat · 2 of 2";
		$("detail").textContent = p.phase !== "pico8check" ? pico8Where(job)
			: add ? "Each file is compared with the zip's."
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
			pmdownload: "Its full installer, from PortMaster's GitHub, checked against GitHub's checksum. Kept on this computer for the next card.",
			pmcopy: "Into " + PM_FOLDER + " on " + cardName(job.card) + ".",
			pmcheck: "Read back from the card and compared.",
		}[p.phase];
		// Copied and read back: next the card is opened, which asks for the
		// password
		if (p.phase === "pmcheck" && p.done === p.total && job.action === "update")
			$("detail").textContent = "Your computer may ask for your password to write the card.";
		return;
	}
	const speed = rate(job, p.done);
	if (speed > 0) workZyper(p.phase, (p.total - p.done) / speed);
	const [verb, what] = WORDS[p.phase];
	$("phase").textContent = verb + " · " + MB(p.done) + " of " + MB(p.total) + " MB"
		+ (speed > 0 ? " · " + (speed / 1e6).toFixed(1) + " MB/s" + eta((p.total - p.done) / speed) : "");
	$("detail").textContent = what || (job.action === "fresh"
		? "The whole card: ZyperOS and the system under it."
		: "The system part only. The games, music and saves stay.");
	// The download is checked (and the image's graphics and Wi-Fi files got,
	// for a Brick or a Smart Pro): next the card is opened, which asks for the
	// password. A phase after it says its own words at once
	if (job.action === "games") {
		queueShare(p);
		if (p.phase === "gamemake") {
			$("phase").textContent = "Compressing" + (state.games.step ? " " + state.games.step.name + " · " + (state.games.step.index + 1) + " of " + state.games.step.total : "");
			bee.progress(p.total ? p.done / p.total : 0);
		} else if (p.phase === "gamecopy" && sceneOn === "send") {
			send.overall(p.total ? p.done / p.total : 0);
		}
		$("detail").textContent = WORDS[p.phase === "gamemake" ? "gamemake" : "gamecopy"][1];
		return;
	}
	if (job.action === "drive") {
		$("detail").textContent = p.phase === "fetching" ? WORDS.fetching[1]
			: "From GitHub into one folder on the handheld's card, each file checked against the release's SHA256SUMS.";
		return;
	}
	if (["downloading", "verifying", "reading", "fetching", "seed"].includes(p.phase) && p.done === p.total)
		$("detail").textContent = "Your computer may ask for your password to write the card.";
}

// Beehive's bee animations on the Write screen (beehive/): its Compress
// page's while games are compressed, its Send to Device's while they are
// copied
const bee = new BeeScene($("bee-scene"));
const send = new SendScene($("send-scene"));
let sceneOn = null;
function sceneStop() {
	if (sceneOn === "make") bee.stop();
	if (sceneOn === "send") send.stop();
	sceneOn = null;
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
	const making = working && sceneOn === "make";
	const scene = working && (sceneOn === "make" || sceneOn === "send");
	$("back").hidden = working;
	$("next").hidden = working;
	// (its room kept, between the job's buttons and Beehive's credit)
	$("note").classList.toggle("gone", working);
	$("work-ctl").hidden = !working;
	const foot = $("foot-scene");
	if (foot.hidden === scene) { foot.hidden = !scene; if (scene) frolic.start(); else frolic.stop(); }
	foot.dataset.s = sceneOn || "";
	frolic.nap(making && compressPaused);
	const pause = $("pause");
	pause.hidden = !making;
	pause.classList.toggle("paused", making && compressPaused);
	pause.title = compressPaused ? "Go on" : "Pause";
	pause.setAttribute("aria-label", pause.title);
	$("work-what").textContent = !making ? "" : compressPaused ? "Compression paused" : "Compression in progress…";
	const beehive = (state.screen === "main" && state.step === "compress" && state.games.compress)
		|| making || (working && music.list.length > 0);
	$("powered").hidden = !beehive;
	$("beehive-mark").hidden = !beehive;
}

// Pausing the compressing: the game being made waits where it is (main.rs,
// pause_compressing), and the bees with it; Stop still stops
let compressPaused = false;
const frolic = new Frolic($("foot-scene"));
const scenes = new Scenes($("scene-lane"));
$("pause").addEventListener("click", async () => {
	const to = !compressPaused;
	try { await invoke("pause_compressing", { paused: to }); } catch (e) { return; }
	compressPaused = to;
	$("bee-scene").classList.toggle("paused", to);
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
const settings = { danceBee: true };

function musicAudio() {
	if (!music.ctx) {
		music.ctx = new AudioContext({ sampleRate: RATE });
		music.an = music.ctx.createAnalyser();
		music.an.fftSize = 1024;
		music.an.smoothingTimeConstant = 0.3;
		music.an.connect(music.ctx.destination);
	}
	return music.ctx;
}

// From the click that starts the job: the sound woken, to play by itself
function musicWake() {
	const ctx = musicAudio();
	if (ctx.state === "suspended") ctx.resume().catch(() => {});
}

function musicAdd(st) {
	const m = st.music;
	const first = !music.list.length;
	m.tracks.forEach(([number, secs], n) => music.list.push({ hive: m.path, number, secs, name: st.name, n: n + 1, of: m.tracks.length, cover: m.cover, art: null, job: st.job }));
	if (first) {
		music.index = 0;
		musicCover(music.list[0]);
		if (music.ctx && music.ctx.state === "running") musicPlayFrom(0, 0);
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
	if (ctx.state === "suspended") ctx.resume();
	musicFill();
	musicTick();
	renderPlayer();
	// (the game playing marked in the list, whichever way it changed)
	if (state.queue) renderQueue();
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
// ---- Add games' queue ---------------------------------------------------
//
// A row for each game picked, from the start: Waiting, then Compressing with
// its share, Copying, Box art, and Done or Failed (games.rs's failed, by
// name, at the end). games-step names the game by its place in the picks

const Q_ICON = { wait: "\u25CB", run: "\u25CF", ok: "\u2713", bad: "\u2717" };

function queueStart(c) {
	state.queue = c.games.map((x) => ({ name: x.name, tag: x.tag, sub: SHELF_NAME[x.tag] + " · " + MAKE_NAME[x.make]
		+ (x.make === "hive" ? ", " + (QUALITY.find((q) => q.id === x.preset) || { name: "" }).name : ""),
		make: x.make !== "same", st: "wait", share: 0 }));
	state.queueAt = null;
	// While compressing, only the games being compressed; at the copy, all
	state.queueView = state.queue.some((r) => r.make) ? "make" : "all";
	$("queue").hidden = !state.queue.length;
	$("q-rows").scrollTop = 0;
	renderQueue();
}

function queueStep(st) {
	const q = state.queue;
	// A stage for no game (the BIOS files, a list's covers and videos):
	// the game at work before it is done
	if (q && st.job == null && state.queueAt != null && q[state.queueAt].st === "run") {
		q[state.queueAt].st = "ok";
		renderQueue();
	}
	if (!q || st.job == null || !q[st.job]) return;
	// The one before, at work, finished that stage
	const before = state.queueAt != null ? q[state.queueAt] : null;
	if (before && before !== q[st.job] && before.st === "run")
		before.st = before.stage === "make" ? "made" : "ok";
	const r = q[st.job];
	r.st = "run";
	r.stage = st.stage;
	r.share = 0;
	state.queueAt = st.job;
	if (st.stage !== "make" && state.queueView !== "all") { state.queueView = "all"; state.queueFollow = true; }
	renderQueue();
}

// The share done of the game being compressed: compressing's progress is
// the games to make, an equal part each
function queueShare(p) {
	const q = state.queue, at = state.queueAt, st = state.games.step;
	if (!q || at == null || !st || q[at].stage !== "make" || p.phase !== "gamemake" || !p.total) return;
	q[at].share = Math.max(0, Math.min(1, p.done / p.total * st.total - st.index));
	renderQueue();
}

// The queue draws only the rows in view, each at its place in a box as tall
// as the whole list, so two thousand games cost what a dozen do: a row's
// height and the gap under it (style.css, .q-row)
const Q_ROW = 46, Q_GAP = 4;
function queueList() {
	const q = state.queue;
	return state.queueView === "make" ? q.map((r, i) => i).filter((i) => q[i].make) : q.map((r, i) => i);
}

function renderQueue() {
	const q = state.queue;
	if (!q) return;
	const list = queueList();
	const rows = list.map((i) => q[i]);
	const done = rows.filter((r) => r.st === "ok" || (state.queueView === "make" && r.st === "made")).length;
	const bad = rows.filter((r) => r.st === "bad").length;
	const at = state.queueAt != null ? q[state.queueAt] : null;
	$("q-stage").textContent = at && at.st === "run" ? { make: "Compressing", send: "Copying to the card", art: "Box art" }[at.stage] || "Adding" : "Your games";
	$("q-count").textContent = [done && done.toLocaleString() + " done", bad && bad + " failed", rows.length - done - bad && (rows.length - done - bad).toLocaleString() + " to go"].filter(Boolean).join(" · ");
	const box = $("q-rows");
	let space = box.firstElementChild;
	if (!space || !space.classList.contains("q-space")) { box.replaceChildren(); space = document.createElement("div"); space.className = "q-space"; box.append(space); }
	space.style.height = Math.max(0, rows.length * (Q_ROW + Q_GAP) - Q_GAP) + "px";
	// The one at work in view, once when it changes (the player may scroll)
	const atPos = state.queueAt != null ? list.indexOf(state.queueAt) : -1;
	if (atPos >= 0 && (state.queueFollow || state.queueShown !== state.queueAt)) {
		state.queueShown = state.queueAt;
		state.queueFollow = false;
		const top = atPos * (Q_ROW + Q_GAP);
		box.scrollTop = top - box.clientHeight / 2 + Q_ROW / 2;
	}
	const first = Math.max(0, Math.floor(box.scrollTop / (Q_ROW + Q_GAP)) - 2);
	const last = Math.min(rows.length, Math.ceil((box.scrollTop + (box.clientHeight || 220)) / (Q_ROW + Q_GAP)) + 2);
	const need = last - first;
	while (space.children.length < need) {
		const r = document.createElement("div");
		r.innerHTML = '<span class="q-ic"></span><div class="q-name"><div></div><div class="q-sub"></div></div><div class="q-st"></div>';
		space.append(r);
	}
	while (space.children.length > need) space.lastChild.remove();
	// A game made into a .hive: click it to listen to it (its first track)
	const now = music.list[music.index];
	for (let k = 0; k < need; k++) {
		const i = list[first + k], x = rows[first + k], el = space.children[k];
		const look = x.st === "made" ? (state.queueView === "make" ? "ok" : "wait") : x.st;
		const can = music.list.some((t) => t.job === i);
		el.className = "q-row " + look + (can ? " can-play" : "") + (now && now.job === i ? " playing" : "");
		el.dataset.job = i;
		el.title = can ? (now && now.job === i ? "Playing now" : "Click to listen") : "";
		el.style.top = (first + k) * (Q_ROW + Q_GAP) + "px";
		el.style.setProperty("--sys", SYS_COLOR.get(x.tag) || "var(--text-dim)");
		el.querySelector(".q-ic").textContent = x.st === "made" ? Q_ICON.ok : Q_ICON[look];
		el.querySelector(".q-name div").textContent = x.name;
		// (a game compressed: what it was, what it is now, and the share saved)
		const subEl = el.querySelector(".q-sub");
		if (x.st !== "bad" && x.sizes) {
			const [before, after] = x.sizes;
			const pct = before ? Math.round((1 - after / before) * 100) : 0;
			const saved = document.createElement("span");
			saved.className = "q-saved";
			saved.textContent = size(before) + " → " + size(after) + (pct > 0 ? " · saves " + pct + "%" : "");
			subEl.replaceChildren(x.sub + " · ", saved);
		} else subEl.textContent = x.st === "bad" ? x.why : x.sub;
		const st = el.querySelector(".q-st");
		if (x.st === "run" && x.stage === "make") {
			st.replaceChildren("Compressing · " + Math.round(x.share * 100) + "%");
			const bar = document.createElement("div");
			bar.className = "q-mini";
			bar.innerHTML = '<i style="width:' + x.share * 100 + '%"></i>';
			st.append(bar);
		} else {
			st.textContent = x.st === "run" ? (x.stage === "art" ? "Box art" : "Copying")
				: x.st === "made" ? (state.queueView === "make" ? "Compressed" : "Compressed, to copy") : x.st === "ok" ? "Done" : x.st === "bad" ? "Failed" : "Waiting";
		}
	}
}
$("q-rows").addEventListener("scroll", () => renderQueue(), { passive: true });
$("q-rows").addEventListener("click", (e) => {
	const row = e.target.closest(".q-row.can-play");
	if (!row) return;
	const at = music.list.findIndex((t) => t.job === Number(row.dataset.job));
	if (at < 0) return;
	// (the click wakes the sound, as WebKit asks)
	musicWake();
	musicPlayFrom(at, 0);
});

// The Done screen after games are added: Zyper flying through confetti, and
// three boxes, games added, the room compressing saved (what they were less
// what went on the card) where any was made, and the time it took
function doneScene(job, sent) {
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
	const boxes = [[sent.copied.toLocaleString(), sent.copied === 1 ? "game added" : "games added"]];
	const saved = sent.sourceBytes - sent.bytes;
	if (sent.made && saved > 0) boxes.push([size(saved), "saved by compressing"]);
	if (job.started) boxes.push([took(Date.now() - job.started), "start to finish"]);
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
	// A game just compressed: its real sizes, before and after, on its row
	if (st.stage === "sized") {
		if (state.queue && state.queue[st.job]) { state.queue[st.job].sizes = st.sizes; renderQueue(); }
		return;
	}
	state.games.step = st;
	queueStep(st);
	if (st.stage === "bios") {
		$("phase").textContent = "Copying " + plural(st.total, "BIOS file", "BIOS files") + " to Bios";
		$("detail").textContent = "Your own files, for the games that need them.";
		return;
	}
	if (st.stage === "make") {
		if (sceneOn !== "make") { sceneStop(); bee.start(); sceneOn = "make"; renderFoot(); }
		else { bee.gameDone(); frolic.cheer(); }
	} else {
		if (sceneOn === "make") { bee.gameDone(); bee.finish(); $("bee-scene").classList.add("idle"); sceneOn = null; compressPaused = false; renderFoot(); }
		if (sceneOn !== "send") { send.start(st.total); sceneOn = "send"; renderFoot(); }
		if (st.stage === "media") {
			$("phase").textContent = "Covers and videos for " + (SHELF_NAME[st.name] || st.name) + " · " + (st.index + 1) + " of " + st.total;
			$("detail").textContent = "From your games' gamelist.xml, read back and compared.";
			return;
		}
		if (st.stage === "art") {
			$("phase").textContent = "Box art for " + st.name + " · " + (st.index + 1) + " of " + st.total;
			$("detail").textContent = WORDS.gameart[1];
			return;
		}
		send.game(st.index);
		$("phase").textContent = "Copying " + st.name + " · " + (st.index + 1) + " of " + st.total;
	}
}

function finish(f) {
	const job = state.job || {};
	// Set up here for its games: not ejected, and on to them
	if (f.ok && job.action === "fresh" && !job.later && !job.skipped) return toGames();
	if (job.action === "games") state.afterWrite = false;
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
	const onlyCopies = copied.length > 0 && job.action !== "add" && !job.wrote;
	const copiedLine = "Only " + copied.join(" and ") + (copied.length > 1 ? " were" : " was") + " copied.";
	// Where PortMaster's file is now, and what takes it
	const pmDone = " PortMaster's file is in " + PM_FOLDER + ": Install on the Ports shelf's PortMaster takes it, with no Wi-Fi.";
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
		const failed = sent ? sent.failed : [];
		// Games with no cover, and why: none that fits, or GitHub not reached
		const noCover = sent && sent.noCover && sent.noCover.length ? " No box art for " + sent.noCover.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		const biosLine = sent && sent.biosFailed && sent.biosFailed.length ? " Not copied to Bios: "
			+ sent.biosFailed.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		const mediaLine = md && md.failed && md.failed.length ? " Not copied: "
			+ md.failed.slice(0, 5).map(([n, why]) => n.split("/").pop() + " (" + why + ")").join("; ")
			+ (md.failed.length > 5 ? " and " + (md.failed.length - 5) + " more" : "") + "." : "";
		const asWas = md && md.asTheyWere && md.asTheyWere.length ? " Copied as they were, not made smaller: "
			+ md.asTheyWere.slice(0, 3).map(([n, why]) => n.split("/").pop() + " (" + why + ")").join("; ")
			+ (md.asTheyWere.length > 3 ? " and " + (md.asTheyWere.length - 3) + " more" : "") + "." : "";
		const failLine = failed.length ? " " + plural(failed.length, "game", "games") + " couldn't be added: "
			+ failed.map(([n, why]) => n + " (" + why + ")").join("; ") + "." : "";
		if (sceneOn === "send") { if (f.ok && !failed.length) send.done(); else send.stop(f.ok ? "failed" : sent && sent.cardRemoved ? "removed" : "user"); }
		else if (sceneOn === "make") { if (f.ok) bee.finish(); else bee.stop(); }
		sceneOn = null;
		if (f.ok) {
			head.textContent = flash ? (f.ejected ? "The Flash Drive is ejected. You can unplug the cable."
				: "Eject the Flash Drive before you unplug the cable.")
				: f.ejected ? "The card was safely ejected from your computer. You can take it out." : "Eject the card before you take it out.";
			if (!f.ejected && f.eject_error) head.textContent += " " + f.eject_error;
			const biosOnly = sent && !sent.copied && sent.bios && sent.bios.length;
			$("finished-title").textContent = biosOnly ? "The BIOS files are on the card" : !sent || !sent.copied ? (failed.length ? "No games were added" : "Already on the device")
				: "Your games have been added to your ZyperOS card.";
			$("finished-what").textContent = (parts.length ? parts.join(" · ") + "." : "") + failLine + biosLine + mediaLine + asWas + noCover
				+ (sent && sent.copied ? (flash ? " They're on their systems' shelves on " + where + "." : " Put it in " + where + " and turn it on: they're on their systems' shelves.") : "");
			// Games on the card: Zyper flies, and what it came to
			if (sent && sent.copied) {
				doneScene(job, sent);
				zy.hidden = true;
			}
			state.games.scan = null;
			state.games.bios = {};
			state.games.biosFound = [];
			state.games.biosInfoFor = undefined;
			state.games.biosSkip = new Set();
			void zy.offsetWidth;
			zy.classList.add(failed.length ? "tilt" : "hop");
		} else if (sent && sent.cardRemoved) {
			// The card went away: when it is back, the rest can be sent
			$("finished-title").textContent = "The card was removed";
			head.textContent = (parts.length ? parts.join(" · ") + " · " : "") + gamesN(sent.cardRemoved.length)
				+ (sent.cardRemoved.length === 1 ? " wasn't" : " weren't") + " copied. Put it back to carry on.";
			head.classList.add("bad");
			$("finished-what").textContent = failLine.trim();
			state.games.rest = { card: job.card.id, picks: sent.cardRemoved.map((i) => state.games.lastPicks[i]), job };
			zy.classList.add("tilt");
		} else {
			$("finished-title").textContent = f.cancelled ? "Stopped" : "That didn't work";
			head.textContent = f.cancelled ? (parts.length ? "Stopped: " + parts.join(" · ") + "." : "Nothing was written.")
				: f.message || "Something went wrong.";
			head.classList.toggle("bad", !f.cancelled);
			$("finished-what").textContent = failLine.trim() + (failLine ? " " : "") + "A game cut short leaves nothing behind. Go back to add the rest.";
			state.games.scan = null;
			if (!f.cancelled) zy.classList.add("tilt");
		}
		$("finished-back").textContent = f.ok ? "Done" : "Back";
		renderRest();
		state.finishedOk = !!f.ok;
		state.job = null;
		show("finished");
		return;
	}
	if (f.ok && job.action === "drive") {
		// The card stays in the handheld: its Flash Drive ends with the eject
		head.textContent = f.ejected ? "The Flash Drive is ejected. You can unplug the cable."
			: "Eject the Flash Drive before you unplug the cable." + (f.eject_error ? " " + f.eject_error : "");
		$("finished-title").textContent = "The update is on the handheld's card";
		$("finished-what").textContent = "On " + where + ", open MENU > System Update and choose Install. "
			+ "Then choose Restart Now. The games, music and saves stay as they are.";
		void zy.offsetWidth;
		zy.classList.add("hop");
	} else if (f.ok) {
		head.textContent = f.ejected ? "The card was safely ejected from your computer. You can take it out."
			: "Eject the card before you take it out." + (f.eject_error ? " " + f.eject_error : "");
		if (job.action === "add") {
			$("finished-title").textContent = job.pico8 && job.portmaster ? "PICO-8 and PortMaster are on the card"
				: job.portmaster ? "PortMaster's file is on the card" : "Your PICO-8 is on the card";
			$("finished-what").textContent = "Put it in " + where + " and turn it on."
				+ (job.pico8 ? " PICO-8 carts open in it now, and Splore is the PICO-8 shelf's first entry." : "")
				+ (job.portmaster ? pmDone : "");
		} else {
			$("finished-title").textContent = job.action === "fresh" ? "ZyperOS is on the card" : "The card is updated";
			$("finished-what").textContent = "Put it in " + where + " and turn it on."
				+ (job.action === "fresh" && job.later
					? " Its first start sets up the card: it makes the ZYPEROS partition, where your games go, and puts ZyperOS"
						+ " on it, in about a minute. Then put the card back here and choose Add games."
						+ (job.pico8 ? " That start also moves your PICO-8 to Bios/PICO-8." : "")
					: job.action === "fresh"
					? " ZyperOS is already on its ZYPEROS partition, where your games go, so it starts straight into its setup."
						+ (job.pico8 ? " Its first start moves your PICO-8 to Bios/PICO-8." : "")
					: " The games, music and saves are as they were."
						+ (!job.pico8 ? "" : job.rides ? " Its first start moves " + yours + " to Bios/PICO-8."
							: " Your " + p8(job.pico8.version) + " is in Bios/PICO-8."))
				+ (job.portmaster ? pmDone : "")
				+ (job.pmLater ? " For PortMaster with no Wi-Fi, put the card back here after that first start, and choose "
					+ addName(job.device) + "." : "")
				+ (job.board ? " If the screen stays black, pick another board and install again." : "");
		}
		// This card has them now: the next card gets PICO-8 and PortMaster's
		// file only if they are chosen again
		if (job.pico8) state.pico8 = null;
		if (job.portmaster) state.portmaster = false;
		void zy.offsetWidth;
		zy.classList.add("hop");
	} else if (f.cancelled && onlyCopies) {
		$("finished-title").textContent = "Stopped";
		head.textContent = copiedLine;
		$("finished-what").textContent = "The system on the card is as it was. Go back to try again.";
	} else if (f.cancelled && !job.wrote) {
		$("finished-title").textContent = "Stopped";
		head.textContent = "Nothing was written.";
		$("finished-what").textContent = "The card is as it was. Go back to try again.";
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
			: onlyCopies ? copiedLine + " The system on the card is as it was. Go back to try again."
				: "Nothing was written to the card. Go back to try again.";
		zy.classList.add("tilt");
	}
	$("finished-back").textContent = f.ok ? "Done" : "Back";
	state.finishedOk = !!f.ok;
	state.job = null;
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
	if (state.finishedOk) {
		state.cardId = null;
		state.action = null;
		state.step = "card";
		state.reached = FLOW.indexOf("card");
	} else {
		state.step = "review";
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

const pickOf = (id) => document.querySelector(`[data-group=device] [data-value="${id}"]`);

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
function scanText(p) {
	if (!p || p.stage === "looking") return "Looking through your folders · " + ((p && p.files) || 0).toLocaleString() + " files found so far.";
	// (with the system of the game at, where the look knows it)
	const sys = p.system ? " · " + (SHELF_NAME[p.system] || p.system) : "";
	const of = p.total ? " · " + (p.done + 1).toLocaleString() + " of " + p.total.toLocaleString() : "";
	if (p.stage === "reading") return "Reading your games" + sys + of + " · " + p.name;
	if (p.stage === "checking") return "Checking which games your card has already" + sys + of;
	if (p.stage === "media") return "Finding game media" + sys + of + ". Over a network this can take a while.";
	return "Putting " + gamesN(p.games) + " together by system.";
}

// The look's stage as it began, to say how long the rest takes: its count
// then and when, from which its pace (stages with a count of a total only)
function scanPace(p) {
	const g = state.games, now = Date.now();
	if (!g.pace || g.pace.stage !== p.stage) g.pace = { stage: p.stage, at: now, from: p.done || 0 };
	const went = p.done - g.pace.from, took = (now - g.pace.at) / 1000;
	return p.total && went >= 3 && took >= 1.5 ? ((p.total - p.done) * took) / went : 0;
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
		: stage === "media" ? "finding game media" : "almost there");
	$("wait-what").textContent = scanText(p) + (counted ? eta(scanPace(p)) : "");
	const bar = $("wait-bar");
	bar.parentElement.classList.toggle("unknown", !counted);
	bar.style.width = counted ? ((p.done + 1) / p.total * 100) + "%" : "";
}

listen("progress", (e) => progress(e.payload));
listen("scanning", (e) => {
	state.games.progress = e.payload;
	if (state.step === "games") renderWait();
});
listen("games-copied", (e) => { state.games.copied = e.payload; });
listen("games-step", (e) => gamesStep(e.payload));
listen("finished", (e) => finish(e.payload));
if (TAURI) TAURI.app.getVersion().then((v) => { $("ver").textContent = v; });
findUpdate();
findRelease();
findPortMaster();
readSite();
for (const d of DEVICES.filter((d) => d.boards)) {
	invoke("boards", { device: d.id }).then((boards) => { state.boards[d.id] = boards; render(); }, () => {});
}
render();
refresh();
setInterval(refresh, 2000);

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
				portmaster: false },
		{ id: "disk28", name: "ROMS", size_bytes: 127865454592, reader: "Built In SDXC Reader", locked: false, device: null,
			os: null, version: null, games: 0, songs: 0, books: 0, volume: "/Volumes/ROMS", free_bytes: 51539607552, started: true },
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
		{"id": "panel-0", "name": "Panel 0", "group": "panel", "panel": "0"},
		{"id": "panel-1", "name": "Panel 1", "group": "panel", "panel": "1"},
		{"id": "panel-2", "name": "Panel 2", "group": "panel", "panel": "2"},
		{"id": "panel-3", "name": "Panel 3", "group": "panel", "panel": "3"},
		{"id": "panel-4", "name": "Panel 4", "group": "panel", "panel": "4"},
		{"id": "panel-4v22", "name": "Panel 4v22", "group": "panel", "panel": "4v22"},
		{"id": "panel-plus", "name": "Panel Plus (720x720)", "group": "panel", "panel": "plus"}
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
					? { path: args.path, name, version: "", refused: "This is PICO-8 for Windows. Choose the Raspberry Pi zip: only it has pico8_64, the build the handheld runs." }
					: { path: args.path, name, version: "0.2.7", refused: null }), 600));
			}
			// ?r36s: the image file is the R36S's test card; ?image=smartpro,
			// the TrimUI Smart Pro's (a device offered only for its file);
			// ?image=brickpro, a Brick image that carries the TrimUI Brick
			// Pro (offered for it); ?image=bad, a file that isn't ZyperOS's
			case "eject_card":
				return Promise.resolve();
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
			case "bios_info":
				return Promise.resolve({ known: DEMO_BIOS, on_card: q.has("cardbios") ? [["SEGACD-disc", "bios_CD_U.bin", true]] : [] });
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
					return Promise.reject("This computer doesn't see the card's ZYPEROS partition. Take the card out, put it back in, and choose Add games.");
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
			// Add games: two made-up folders, and what a look through them
			// finds, a few files at a time; ?games=none for nothing found
			case "pick_games": return Promise.resolve(args.folders ? ["/Users/you/Games/SNES", "/Users/you/Games/PlayStation"]
				: ["/Users/you/Downloads/Tetris (World).gb"]);
			case "stop_scan": return Promise.resolve();
			case "game_on_card": return Promise.resolve("new");
			case "pick_keep_folder": return Promise.resolve("/Users/you/Games/Compressed");
			// What the card has: the games found on it, and 2 GB free
			// (?full for 200 MB)
			case "games_check": return Promise.resolve({
				refused: args.picks.map((p) => q.has("refuse") && demo.lastScan.games[p.id].tag === "GB" ? "Tetris (World) can't go on that shelf." : null),
				onCard: args.picks.map((p) => demo.lastScan.games[p.id].card !== "new"),
				madeThere: args.picks.map(() => false),
				bytes: args.picks.map((p) => demo.lastScan.games[p.id].bytes),
				free: q.has("full") ? 2e8 : 2e9 });
			case "scan_games": return new Promise((resolve) => {
				let files = 0, done = 0;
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
					emit("scanning", { stage: "sorting", games: 10 });
					for (let k = 0; k < 10; k++) setTimeout(() => emit("scanning", { stage: "checking", done: k, total: 10, system: ["PCE", "SNES", "MD"][k % 3] }), 150 * k);
					for (let k = 0; k < 12; k++) setTimeout(() => emit("scanning", { stage: "media", done: k, total: 12, system: k < 10 ? ["PCE", "SNES", "MD"][k % 3] : null }), 1500 + 150 * k);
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
						g("Super Metroid (Japan, USA)", "SFC", 3145728, { card: "same" }),
						g("Zelda - A Link to the Past (MSU-1)", "SFC", 1048576 * 312, { files: 64, why: "by its .sfc",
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
					for (const x of games) if (x.tag in MEDIA)
						x.media = { list: MEDIA[x.tag], entry: true, covers: 180000 + x.id * 7000, videos: x.tag === "PS1" ? 6.2e6 : 3.1e6 };
					const lists = [
						{ dir: "/Users/you/Games/Super Nintendo", entries: 412, covers: 74e6, videos: 1.2e9 },
						{ dir: "/Users/you/Games/PlayStation", entries: 96, covers: 21e6, videos: 640e6 },
					];
					demo.lastScan = { games };
					demo.scanId = (demo.scanId || 0) + 1;
					const m = args.media || { details: true, covers: true, videos: true };
					if (!m.details && !m.covers && !m.videos) lists.length = 0;
					resolve({ id: demo.scanId, games, lists, looked: m, bios_known: DEMO_BIOS, bios_on_card: q.has("cardbios") ? [["SEGACD-disc", "bios_CD_U.bin", true]] : [], other: 12, cut: false, left_out: q.get("games") === "none" ? [] : [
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
				const pm = args.portmaster ? ["pmcopy", "pmcheck"] : [];
				const closed = CLOSED[args.device] ? ["reading", "fetching"] : [];
				const made = args.action === "games" ? args.games.filter((p) => p.make !== "same" && !p.reuse) : [];
				const phases = args.action === "games" ? (made.length ? ["gamemake"] : []).concat(["gamecopy"])
					: args.action === "drive" ? (CLOSED[args.device] ? ["fetching"] : []).concat(["downloading"])
					: args.action === "add" ? (args.portmaster ? ["pmdownload"] : []).concat(p8, pm)
					: (args.portmaster ? ["pmdownload"] : []).concat(["verifying"], closed, p8, pm,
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
						return emit("finished", { ok: true, cancelled: false, message: "", ejected: false, eject_error: "" });
					}
					emit("progress", { phase: "ejecting", done: 0, total: 0 });
					setTimeout(() => emit("finished", { ok: true, cancelled: false, message: "", ejected: true, eject_error: "" }), 600);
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
