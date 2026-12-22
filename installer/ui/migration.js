// The Migration Assistant: games, saves, music and the rest copied from
// another system's SD card (or a backup of one) to a ZyperOS card. Over the
// app's own pages, as the agreed mockups have it (installer notes,
// 2026-12-20 and 21). It starts from Choose your handheld's switch (the new
// card after the old one, New Install or Add games and files) or from What to
// do's tile (a card that has ZyperOS already). Pages:
//   imp-new     the job, from the handheld switch: New Install or Add games
//   imp-src     the old card: one tile for each system that runs on a
//               handheld ZyperOS supports, its card in its slot when it's in;
//               Choose a folder…; Card Backup, for one reader
//   imp-backup  Card Backup: the old card copied to this computer, then the
//               ZyperOS card in its place
//   imp-sum     Migration Settings (Easy): what each kind becomes, a switch
//               each, the systems, the room; Advanced opens Add Files'
//               Advanced page, filled from the old card, with the Migration
//               tab last
//   imp-review  Review: the same rows, and the switches
// What is on the old card is read by the installer (otheros.rs, migplan.rs):
// a card this computer can't read (ext4) is read directly, read only.
"use strict";
(() => {
	const M = {
		picked: false,       // a migration under way
		later: false,        // from What to do (the card keeps its ZyperOS), not the handheld switch
		install: null,       // the new card: true = New Install, false = Add games and files
		from: null,          // the source picked (a card's, a folder's)
		one: null,           // "no": Card Backup, one reader
		backup: "ask",       // ask | running | swap | done
		pct: 0,
		adv: false,
		openMig: false,
		plan: null,          // import_plan's
		reading: false,
		error: null,
		on: { games: true, saves: true, bios: true, menu: true, music: true, videos: true, art: true, fav: true, coll: true },
		sys: {},             // a system folder on the new card turned off: false
		open: false,
	};
	const IMP = ["imp-src", "imp-backup", "imp-new", "imp-sum", "imp-review"];

	// ---- the systems the tiles show: those that run on a handheld ZyperOS supports (the user, 2026-12-20),
	// each with those handhelds (being checked against each project's list, research 3 and 4)
	const ON = { ArkOS: ["r36s", "rgb20s"], dArkOS: ["r36s", "g350"], AmberELEC: ["r36s", "g350", "rgb20s"], EmuELEC: ["r36s"],
		UnofficialOS: ["r36s", "g350", "rgb20s"], ROCKNIX: ["pixel2", "r36s", "g350", "rgb20s"], AURKNIX: ["pixel2", "r36s", "g350", "rgb20s"],
		Knulli: ["pixel2", "brick", "smartpro", "smartpros", "r36s", "g350"], muOS: ["pixel2", "brick", "brickpro", "smartpro", "g350"],
		MinUI: ["brick", "smartpro"], NextUI: ["brick", "brickpro", "smartpro", "smartpros"], spruceOS: ["brick", "brickpro", "smartpro", "smartpros"],
		TrimUI: ["brick", "brickpro", "smartpro", "smartpros"], CrossMix: ["smartpro"], ZyperOS: DEVICES.map((d) => d.id) };
	const DEVICE_NAME = Object.fromEntries(DEVICES.map((d) => [d.id, d.name]));
	const RUNS = Object.fromEntries(Object.entries(ON).map(([k, ids]) => [k, ids.map((i) => DEVICE_NAME[i] || i).join(", ")]));
	// a detection's name as a tile's: the family the signs can't split goes on its first member's tile
	const TILE_OF = { "Knulli or Batocera": "Knulli", Batocera: "Knulli", "ROCKNIX, AURKNIX or UnofficialOS": "ROCKNIX" };
	const tileOs = (n) => (n && (TILE_OF[n] || n)) || null;
	// the label a boot partition gives a card this computer can't read the rest of
	const BOOT = { ROCKNIX: "ROCKNIX", UNOFFICIALOS: "UnofficialOS", AURKNIX: "AURKNIX", EMUELEC: "EmuELEC" };
	const hueOf = (os) => [...(os || "?")].reduce((n, ch) => n + ch.charCodeAt(0) * 37, 0) % 360;
	const many = (n, one, more) => n.toLocaleString() + " " + (n === 1 ? one : more || one + "s");
	const gb = (b) => b < 1e9 ? Math.max(1, Math.round(b / 1e6)) + " MB" : (b / 1e9).toFixed(1) + " GB";

	const ICON = {
		saves: "M5 4h11l3 3v13H5z M8 4v5h7V4 M8 20v-6h8v6",
		compress: "M4 4l6 6 M10 5v5H5 M20 20l-6-6 M14 19v-5h5",
		states: "M4 7h16v12H4z M9 7l1.5-2.5h3L15 7 M12 10.5a3 3 0 1 0 .01 0",
		library: "M5 4h3v16H5z M10 4h3v16h-3z M15.5 4.6l2.9-.8 3.6 15.4-2.9.8z",
		settings: "M4 7h10 M18 7h2 M4 17h2 M10 17h10 M16 5v4 M8 15v4",
		wifi: "M3.5 9.5a12 12 0 0 1 17 0 M6.5 12.5a7.5 7.5 0 0 1 11 0 M9.5 15.5a3 3 0 0 1 5 0 M12 18.5v.2",
		accounts: "M12 12a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7z M5 20a7 7 0 0 1 14 0",
		fav: "M12 4.5l2.3 4.7 5.2.8-3.8 3.6.9 5.1L12 16.3l-4.6 2.4.9-5.1-3.8-3.6 5.2-.8z",
		card: "M7 3h8l4 4v13a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M10 3v4M13 3v4",
		folder: "M3.5 6.5a1.5 1.5 0 0 1 1.5-1.5h4l2 2h8a1.5 1.5 0 0 1 1.5 1.5v9a1.5 1.5 0 0 1-1.5 1.5H5a1.5 1.5 0 0 1-1.5-1.5z",
		skip: "M6 6l12 12M18 6L6 18",
		computer: "M3.5 5h17v11h-17z M9 20h6 M12 16v4",
		coll: "M4 6h11 M4 11h11 M4 16h7 M17 14v6 M14 17h6",
		chev: "M9 6l6 6-6 6",
		ports: "M4 8h16v10H4z M8 8V6h8v2 M9 13h6",
		warn: "M12 4l9 16H3z M12 10v4 M12 17v.2",
	};
	const icon = (k) => {
		if (BASIC_ICON[k]) return basicIcon(k);
		const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
		svg.setAttribute("viewBox", "0 0 24 24");
		svg.setAttribute("aria-hidden", "true");
		const p = document.createElementNS("http://www.w3.org/2000/svg", "path");
		p.setAttribute("d", ICON[k] || ICON.card);
		svg.append(p);
		return svg;
	};
	const glyph = (k) => h("span", { class: "mark-glyph", "aria-hidden": "true" }, icon(k));
	// (ref: the control it names, where its words alone don't find it; app.js's refTarget)
	const chip = (t, look, ref) => h("span", { class: "btn-ref" + (look ? " btn-ref-" + look : ""), text: t, "data-ref": ref || null });

	// ---- the old cards in the readers: what each is, read once a card ---------
	// key: the card's id and volume; value: { card, os, det, src, ext4, label }
	const seen = new Map();
	const sources = () => [...seen.values()].filter((s) => state.cards.some((c) => c.id === s.card.id));
	let looking = new Set();
	function lookAtCards() {
		for (const c of state.cards) {
			if (c.flash_drive) continue;
			const key = c.id + "\n" + (c.volume || "") + "\n" + (c.labels || []).join("/");
			if (seen.has(key) || looking.has(key)) continue;
			for (const [k, s] of seen) if (s.card.id === c.id) seen.delete(k);
			if (c.os === "ZyperOS" || c.os === "TortOS") {
				if (c.volume) seen.set(key, { key, card: c, os: "ZyperOS", src: { kind: "folder", path: c.volume }, det: null });
				continue;
			}
			if (!c.volume) {
				// a partition this computer can't read (ext4): named by its boot partition, read directly once picked
				const boot = (c.labels || []).map((l) => BOOT[l.toUpperCase()]).find(Boolean) || null;
				seen.set(key, { key, card: c, os: boot, ext4: true, src: null, det: null });
				continue;
			}
			looking.add(key);
			const src = { kind: "folder", path: c.volume };
			invoke("import_detect_in", { source: src, labels: c.labels || [] }).then((det) => {
				const top = det.candidates[0];
				seen.set(key, { key, card: c, os: tileOs(top && det.sure ? top.name : top ? top.name : null), det, src });
			}).catch(() => seen.set(key, { key, card: c, os: null, det: null, src })).finally(() => { looking.delete(key); render(); });
		}
	}
	const srcName = (s) => s ? (s.folder ? s.os || "Folder" : s.os || "Other card") : "";
	const srcSize = (s) => s && s.card ? Math.round(s.card.size_bytes / 1e9) + " GB" : s && s.bytes ? gb(s.bytes) : "";
	const srcLine = (s) => s.card ? (s.card.name || "") + " · " + s.card.reader : s.path;

	// ---- reading the source picked: its system, then its plan ---------------
	async function readSource(s) {
		M.from = s;
		M.plan = null;
		M.error = null;
		M.sys = {};
		M.reading = true;
		render();
		try {
			if (!s.src) {
				// the card's partitions read by the installer (a Mac asks for the password; Linux mounts them): its
				// ext4 ones, and an exFAT one this computer didn't mount (ROCKNIX's and AURKNIX's games partition, which
				// a Mac never mounts): with both, the games from the exFAT one and the system's own files from the
				// Linux one, as a split card (migsource.rs)
				const parts = await invoke("import_card_parts", { card: s.card.id });
				const at = (p) => p.mounted ? { kind: "folder", path: p.mounted } : { kind: p.fs, card: s.card.id, slot: p.slot };
				const linux = parts.filter((x) => x.fs === "ext4");
				const lp = linux.find((x) => /storage|games|roms|share/i.test(x.label)) || linux[linux.length - 1];
				const gp = parts.filter((x) => x.fs === "exfat").sort((a, b) => b.bytes - a.bytes)[0];
				if (!lp && !gp) throw new Error("This card has no partition the installer can read.");
				s.src = gp && lp ? { kind: "split", games: at(gp), linux: at(lp) } : at(gp || lp);
			}
			if (!s.det) s.det = await invoke("import_detect_in", { source: s.src, labels: (s.card && s.card.labels) || [] });
			const top = s.det.candidates[0];
			if (!s.os && top) s.os = tileOs(top.name);
			s.osKey = top ? top.os : null;
			s.games = s.det.games || "";
			M.plan = await invoke("import_plan", { source: s.split || s.src, os: s.osKey, games: s.games });
			s.bytes = M.plan.items.reduce((t, i) => t + i.bytes, 0);
		} catch (e) {
			M.error = sentence(String(e && e.message || e));
		}
		M.reading = false;
		render();
	}

	// what each switch's kind is, and the items it keeps
	const KIND = { game: "games", save: "saves", state: "states", library: "library", settings: "settings", accounts: "accounts", wifi: "wifi", bios: "bios", menumusic: "menu", music: "music", video: "videos", art: "art", gamelist: "fav", collection: "coll", vmu: "saves", pscard: "saves" };
	// the system folder on the new card an item is a shelf's: Roms/<it>/..., Saves/<it>/...
	const sysOf = (it) => /^(Roms|Saves)\//.test(it.to) ? it.to.split("/")[1] : null;
	const sysOn = (it) => { const s = sysOf(it); return !s || M.sys[s] !== false; };
	// Advanced, from a folder: Add Files sends the games, music and videos itself (its tabs list them)
	// (from an old card's Linux partition, its games: the Games tab lists them too, from_card in games.rs)
	const viaAddFiles = (it) => M.adv && M.from && M.from.src && (M.from.src.kind === "folder" ? ["game", "music", "menumusic", "video"].includes(it.kind)
		: ["game", "music", "menumusic", "video"].includes(it.kind));
	const kept = () => M.plan ? M.plan.items.filter((it) => M.on[KIND[it.kind]] !== false && sysOn(it)) : [];
	const need = () => kept().filter((it) => !viaAddFiles(it)).reduce((t, it) => t + it.bytes, 0)
		+ (M.adv ? picked().reduce((t, x) => t + x.bytes, 0) + avBytes() : 0);
	// the room on the new card: after New Install's erase, what ZyperOS leaves (app.js, gamesRoom)
	const free = () => { const c = selected(); return !c ? null : M.install ? gamesRoom(c).bytes : c.free_bytes != null ? c.free_bytes : null; };
	migrationSend = () => {
		if (!M.picked || !M.plan || !M.from || !M.from.src) return null;
		const items = kept().filter((it) => !viaAddFiles(it));
		return items.length ? { source: M.from.split || M.from.src, items } : null;
	};

	// the summary's rows: each kind, its count and size
	function kinds() {
		if (!M.plan) return [];
		const by = {};
		for (const it of M.plan.items.filter(sysOn)) (by[KIND[it.kind]] = by[KIND[it.kind]] || []).push(it);
		// (a save that is a folder, a PSP one, counted once: migplan.rs, Item.whole)
		// (a clock (.rtc) and a state's picture go with theirs, uncounted)
		// (a Dreamcast or PlayStation memory card, by the saves it holds: migplan.rs, Item.holds)
		const n = (k) => { const l = (by[k] || []).filter((it) => !/\.(rtc|bmp)$/i.test(it.to)); return l.filter((it) => !it.whole).reduce((t, it) => t + (it.holds || 1), 0) + new Set(l.filter((it) => it.whole).map((it) => it.whole)).size; };
		const b = (k) => (by[k] || []).reduce((t, it) => t + it.bytes, 0);
		const games = M.plan.rows.filter((r) => r.kind === "game");
		const gamesOn = games.filter((r) => M.sys[r.becomes.slice(5)] !== false);
		const files = gamesOn.reduce((t, r) => t + r.files, 0);
		const where = (k) => {
			const f = [...new Set((by[k] || []).map((it) => it.from.split("/").slice(0, -1).join("/") || "/"))].slice(0, 2);
			return "From the " + f.join(" and ") + (f.length > 1 ? " folders" : " folder");
		};
		const out = [];
		if (M.adv && picked().length) out.push(["games", "Games", "Selected in Advanced", many(picked().length, "game") + " · " + gb(picked().reduce((t, x) => t + x.bytes, 0))]);
		else if (games.length) out.push(["games", "Games", gamesOn.length + " of " + games.length + " systems", many(files, "game") + " · " + gb(b("games"))]);
		if (n("saves")) out.push(["saves", "Saves", "The newer save is kept", many(n("saves"), "save") + " · " + gb(b("saves"))]);
		if (n("states")) out.push(["states", "Save states", "The newer state is kept", many(n("states"), "state") + " · " + gb(b("states"))]);
		if (n("library")) out.push(["library", "Library", "Favorites, play time, achievements", "Merged with this card's"]);
		// a handheld's own, each to the same handheld's folder (migplan.rs, Kind::Settings): counted by handheld
		const hands = (k) => (by[k] || []).filter((it) => /\/zyperos\.db$|\/wpa_supplicant\.conf$/.test(it.to)).length;
		if (hands("settings")) out.push(["settings", "Settings", "For the same handheld", many(hands("settings"), "handheld")]);
		if (n("wifi")) out.push(["wifi", "Wi-Fi networks", "Added to this card's", many(hands("wifi"), "handheld")]);
		if (n("accounts")) out.push(["accounts", "Accounts", "RetroAchievements, ScreenScraper", many(n("accounts"), "handheld")]);
		if (n("bios")) out.push(["bios", "BIOS", where("bios"), many(n("bios"), "file") + " · " + gb(b("bios"))]);
		if (n("menu")) out.push(["menu", "Menu Music", where("menu"), many(n("menu"), "song") + " · " + gb(b("menu"))]);
		if (n("music")) out.push(["music", "Music", where("music"), many(n("music"), "song") + " · " + gb(b("music"))]);
		if (n("videos")) out.push(["videos", "Videos", where("videos"), many(n("videos"), "video") + " · " + gb(b("videos"))]);
		if (n("art")) out.push(["art", "Box art", "Beside the games", many(n("art"), "picture") + " · " + gb(b("art"))]);
		if (n("fav")) out.push(["fav", "Favorites", "From gamelist.xml", many(n("fav"), "list")]);
		if (n("coll")) out.push(["coll", "Collections", "Merged with this card's", many(n("coll"), "collection")]);
		return out;
	}
	// A ROCKNIX-type card read from its games partition (AURKNIX's GAMES, a ROCKNIX games card): DuckStation's memory
	// cards are on its Linux partition, read only when Read is clicked (a Mac asks for the password)
	const linuxToo = () => !!(M.from && M.from.card && M.from.src && M.from.src.kind === "folder" && M.from.osKey === "rocknix");
	async function readLinux() {
		const s = M.from;
		M.linuxBusy = true;
		render();
		try {
			const parts = (await invoke("import_card_parts", { card: s.card.id })).filter((x) => x.fs === "ext4");
			const p = parts.find((x) => /storage/i.test(x.label)) || parts[0];
			if (!p) throw new Error("This card has no Linux partition.");
			const linux = p.mounted ? { kind: "folder", path: p.mounted } : { kind: "ext4", card: s.card.id, slot: p.slot };
			const split = { kind: "split", games: s.src, linux };
			const plan = await invoke("import_plan", { source: split, os: s.osKey, games: s.games });
			if (M.from !== s) return;
			s.split = split;
			M.plan = plan;
		} catch (e) {
			M.error = sentence(String(e && e.message || e));
		}
		M.linuxBusy = false;
		render();
	}
	function linuxRow(gap) {
		if (!linuxToo()) return null;
		const s = M.from;
		const n = s.split ? M.plan.items.filter((it) => it.from.startsWith(".config/")).reduce((t, it) => t + (it.holds || 1), 0) : 0;
		return h("div", { class: "sum-row imp-row" },
			h("span", { class: "sum-k" }, h("span", { class: "imp-sw-gap" }), icon("saves"), "Memory cards"),
			h("span", { class: "sum-v", text: s.split ? "PlayStation, read from the card's Linux partition" : "PlayStation, on the card's Linux partition" }),
			h("span", { class: "sum-s" }, s.split ? (n ? many(n, "save") : "None there")
				: busySet(busyButton({ class: "link imp-linux-b", "data-imp-linux": "1" }, "Read", "Reading…"), !!M.linuxBusy)),
			gap ? h("span", { class: "imp-chev-gap" }) : null);
	}
	// what isn't copied, a line a reason
	function notRows() {
		if (!M.plan) return [];
		const by = new Map();
		for (const s of M.plan.skipped) {
			const e = by.get(s.reason) || { n: 0, files: 0, paths: [] };
			e.n++; e.files += s.files; e.paths.push(s.path);
			by.set(s.reason, e);
		}
		return [...by].map(([why, e]) => [why, e.paths.slice(0, 3).join(", ") + (e.paths.length > 3 ? " and " + (e.paths.length - 3) + " more" : ""), e.files ? many(e.files, "file") : ""]);
	}

	// ---- Choose your handheld: the switch that starts the Migration Assistant
	const migSw = h("button", { type: "button", class: "sw", role: "switch", "aria-checked": "false", id: "imp-mig-sw", "aria-labelledby": "imp-mig-l" });
	const mig = h("label", { class: "imp-mig" }, migSw, h("span", { id: "imp-mig-l", text: "I'll be migrating from another operating system" }));
	// (said in the marquee while the switch is on, marquee.js: under the switch it covered handhelds in the grid, the
	// user, 2026-12-21)
	const migNote = h("p", { class: "imp-mig-note", id: "imp-mig-note" }, h("span", { class: "imp-mig-i", "aria-hidden": "true" }, icon("card")), h("span", { text: "Uses a second SD card reader, backs up your old card to this computer first, or copies from an existing backup." }));
	const migBox = h("div", { class: "imp-mig-box" }, mig, migNote);
	// in Choose your handheld: over its top right; above the handhelds when they're all shown (no hero), in the flow
	const devStep = document.querySelector('.step[data-step="device"]');
	devStep.insertBefore(migBox, devStep.querySelector(".picks"));
	migSw.addEventListener("click", (e) => {
		e.preventDefault();
		M.picked = !M.picked;
		M.later = false;
		if (!M.picked) reset();
		sfx("tap");
		render();
	});
	function reset() {
		// (what Advanced put in Add Files from the old card goes with it)
		unfill();
		Object.assign(M, { from: null, one: null, install: null, plan: null, adv: false, backup: "ask", error: null, sys: {} });
		state.action = null;
	}

	// ---- What to do: the tile, for a card that has ZyperOS already ------------
	const tiles = document.querySelector("#add-pane .tiles");
	const tile = h("button", { class: "tile", "data-value": "import", role: "radio", type: "button", "aria-checked": "false" },
		h("span", { class: "tile-scene", "data-scene": "clone", "aria-hidden": "true" }), glyph("card"), h("b", { text: "Migration Assistant" }),
		h("span", { text: "Copies your games, saves and settings from another system." }),
		h("span", { class: "keeps" }, h("span", { text: "Games" }), h("span", { text: "Saves" }), h("span", { text: "Music" })));
	if (tiles) tiles.append(tile);
	// (capture: the app's own tile handler never sees this tile)
	document.addEventListener("click", (e) => {
		const t = e.target.closest && e.target.closest('[data-group="action"] [data-value]');
		if (!t) return;
		if (t === tile) {
			e.stopPropagation();
			M.picked = true;
			M.later = true;
			M.install = false;
			state.action = null;
			sfx("tap");
			render();
		} else if (M.later) { M.picked = false; M.later = false; reset(); }
	}, true);

	// ---- the app's flow, during a migration ------------------------------------
	const eh = extrasHere;
	extrasHere = () => eh() || (M.picked && M.adv && !!selected() && !selected().flash_drive);
	const ap = applies;
	applies = (s, c) => IMP.includes(s) || (M.picked && M.adv && (s === "games" || s === "compress")) || ap(s, c);
	const fl = flow;
	flow = (c) => {
		const f = fl(c);
		if (!M.picked) return f;
		if (M.later) return f.slice(0, f.indexOf("action") + 1).concat(["imp-src"], M.one === "no" ? ["imp-backup"] : [], [...(M.adv ? ["games", "compress"] : ["imp-sum"]), "imp-review"]);
		return ["device", "imp-new", ...(M.install ? ["source"] : []), "imp-src", ...(M.one === "no" ? ["imp-backup"] : []), "card", ...(M.adv ? ["games", "compress"] : ["imp-sum"]), "imp-review"];
	};
	const wn = writeName;
	writeName = () => M.picked ? (M.install ? "Install" : "Copy") : wn();
	Object.assign(TRACK, { "imp-src": "Migration Assistant", "imp-backup": "Card Backup", "imp-new": "What to do", "imp-sum": "Migration Settings", "imp-review": "Review" });
	const nextAfter = (step) => { const f = flow(selected()); return TRACK[f[f.indexOf(step) + 1]]; };
	HEADS["imp-src"] = () => ["Migration Assistant", "Select what you're migrating from, and click " + nextAfter("imp-src") + ". To copy straight from a card, insert it first."];
	HEADS["imp-backup"] = () => ["Card Backup", null];
	HEADS["imp-new"] = () => ["Choose What to Do", null];
	// (a card with no volume name, one a Mac doesn't mount, or one named as its system: said once)
	const fromLine = () => { const n = M.from && M.from.card && M.from.card.name; return "From: " + srcName(M.from) + (n && n !== srcName(M.from) ? " · " + n : "") + (srcSize(M.from) ? " · " + srcSize(M.from) : ""); };
	HEADS["imp-sum"] = () => ["Migration Settings", fromLine()];
	// what the old system is, said whole: its card, or its backup on this computer
	const fromWhat = () => !M.from ? "" : M.from.folder ? (M.from.os ? "the " + M.from.os + " backup" : "the backup")
		: M.from.os ? "the " + M.from.os + " card" : "the old card";
	HEADS["imp-review"] = () => ["Review the Migration", "Copy selected items from " + fromWhat() + " to the ZyperOS card."];
	const newCard = () => M.picked && !M.later;
	const hc = HEADS.card;
	HEADS.card = (c) => !newCard() ? hc(c)
		: ["Choose Your ZyperOS Destination Card", "Insert the card you're migrating to, select it from the choices below, and click " + nextAfter("card") + "."];
	const trackCard = TRACK.card;
	Object.defineProperty(TRACK, "card", { get: () => !newCard() ? trackCard : "Destination Card", configurable: true });
	const trackGames = TRACK.games;
	Object.defineProperty(TRACK, "games", { get: () => M.picked && M.adv ? "Migration Settings" : trackGames, configurable: true });

	// ---- the pages ----------------------------------------------------------
	const main = $("main");
	const sec = (name) => {
		const s = h("section", { class: "step imp", "data-step": name, hidden: true });
		main.insertBefore(s, document.querySelector('.step[data-step="review"]'));
		return s;
	};
	const S = Object.fromEntries(IMP.map((n) => [n, sec(n)]));
	const row = (k, name, what, total, cls) => h("div", { class: "sum-row" + (cls ? " " + cls : "") },
		h("span", { class: "sum-k" }, icon(k), name), h("span", { class: "sum-v", text: what, title: what }), h("span", { class: "sum-s", text: total || "" }));

	// a card this computer can't read: what to do if the computer offers to erase it (the user, 2026-12-21: "they need
	// to be told to definitely not format or fix the disk")
	const EXT4_WARN = "If this computer offers to initialize, format or fix this card, don't: it would erase it. Choose " + (isMac ? "Ignore" : "Cancel") + ".";
	// a system's tile: its handhelds, its card slot (filled when its card is in), its tint
	function osTile(os, s, extra) {
		const on = M.from && s && M.from === s, inn = !!s;
		const ids = ON[os] || [];
		const pics = h("span", { class: "imp-pics", "aria-hidden": "true" }, ...[...new Set(ids.map((i) => (DEVICES.find((d) => d.id === i) || {}).image || i))].slice(0, 3)
			.map((img) => h("img", { src: "3d/models/" + img + "-poster.webp", alt: "", draggable: "false" })));
		const zy = os === "ZyperOS";
		const slot = h("span", { class: "imp-slot", "aria-hidden": "true" }, inn ? h("span", { class: "sd" + (zy ? " zy" : " imp-label") }) : null);
		if (inn && !zy) slot.firstChild.style.setProperty("--hue", hueOf(os));
		const runs = zy ? "From another handheld, or a ZyperOS backup" : os && RUNS[os] ? "Runs on " + RUNS[os] : "Not recognized";
		const what = !inn ? "No card inserted" : s.ext4 ? "Don't format it" : (s.card.name || "") + " · " + Math.round(s.card.size_bytes / 1e9) + " GB";
		const t = h("button", { class: "tile imp-os" + (on ? " on" : "") + (inn ? " imp-in" : " imp-out") + (s && s.ext4 ? " imp-ext4" : ""), type: "button", role: "radio", "aria-checked": String(!!on),
			"data-imp": s ? s.key : "", "aria-disabled": !inn ? "true" : null,
			"data-tip": (os || "Other card") + "\n" + runs + "\n" + what + (s && s.ext4 ? "\n" + EXT4_WARN : "") + "\nNeeds 2 SD card readers",
			"aria-label": (os || "Other card") + ". " + runs + ". " + what + ". " + (s && s.ext4 ? EXT4_WARN + " " : "") + "Needs 2 SD card readers" },
			h("span", { class: "imp-sd", "aria-hidden": "true", text: "2 SD" }),
			pics,
			h("span", { class: "imp-os-body" },
				h("b", {}, h("span", { class: "imp-os-n", text: os || "Other card" })),
				h("span", { class: "imp-runs", text: zy ? runs : os && RUNS[os] ? RUNS[os] : "Read by its folders' names" }),
				h("span", { class: "imp-state" + (s && s.ext4 ? " imp-warn" : "") }, slot, h("span", { text: what }))));
		t.style.setProperty("--hue", zy ? 78 : hueOf(os));
		if (extra) t.classList.add(extra);
		return t;
	}
	// the destination card isn't an old card
	const oldCards = () => sources().filter((s) => !(M.later && state.cardId === s.card.id) && !(!M.later && state.step !== "imp-src" && state.cardId === s.card.id));
	function srcTiles() {
		const ss = oldCards();
		const byOs = new Map();
		for (const s of ss) if (s.os && ON[s.os] && !byOs.has(s.os)) byOs.set(s.os, s);
		const others = ss.filter((s) => !s.os || !ON[s.os] || byOs.get(s.os) !== s);
		const folderT = h("button", { class: "tile imp-os imp-in imp-folder-t" + (M.from && M.from.folder ? " on" : ""), type: "button", "data-imp": "folder",
			"data-tip": "Choose a folder…\nCopies a card's backup from this computer\nNeeds 1 SD card reader" },
			h("span", { class: "imp-sd", "aria-hidden": "true", text: "1 SD" }),
			h("span", { class: "imp-pics imp-folder-pic", "aria-hidden": "true" }, icon("folder")),
			h("span", { class: "imp-os-body" }, h("b", { text: M.from && M.from.folder ? srcName(M.from) + " backup" : "Choose a folder…" }),
				h("span", { class: "imp-runs", text: M.from && M.from.folder ? M.from.path : "Copies a card's backup from this computer" })));
		return [folderT, ...Object.keys(ON).map((os) => osTile(os, byOs.get(os))), ...others.map((s) => osTile(s.os, s))];
	}
	function drawSrc() {
		const s = S["imp-src"];
		const one = h("button", { class: "tile imp-os imp-in imp-folder-t" + (M.one === "no" ? " on" : ""), type: "button", role: "radio", "aria-checked": String(M.one === "no"), "data-imp-one": "no",
			"data-tip": "Card Backup\nBacks up the old card to this computer, then copies to the new card using the same reader.\nNeeds 1 SD card reader" },
			h("span", { class: "imp-sd", "aria-hidden": "true", text: "1 SD" }),
			h("span", { class: "imp-pics imp-folder-pic", "aria-hidden": "true" }, icon("computer")),
			h("span", { class: "imp-os-body" }, h("b", { text: "Card Backup" }), h("span", { class: "imp-runs", text: "Backs up the old card to this computer, then copies to the new card using the same reader." })));
		const [folderT, ...rest] = srcTiles();
		s.replaceChildren(h("div", { class: "tiles imp-tiles", role: "radiogroup", "aria-label": "Migrate from" }, folderT, one, ...rest),
			M.error ? h("p", { class: "imp-err", text: M.error }) : "");
	}

	function drawNew() {
		const s = S["imp-new"];
		const t = (v, scene, name, what) => h("button", { class: "tile" + (M.install === v ? " on" : ""), type: "button", role: "radio", "aria-checked": String(M.install === v), "data-imp-inst": String(v) },
			h("span", { class: "tile-scene", "data-scene": scene, "aria-hidden": "true" }), h("b", { text: name }), h("span", { text: what }));
		s.replaceChildren(h("div", { class: "tiles imp-new-tiles", role: "radiogroup", "aria-label": "Choose what to do" },
			t(true, "super", "New Install", "Erases everything on the card, then installs ZyperOS and copies your games, saves and settings."),
			t(false, "bones", "Add games and files", "Keeps ZyperOS and everything on a ZyperOS card, then copies your games, saves and settings.")));
	}

	// ---- Card Backup --------------------------------------------------------
	let parent = null;
	// the card to back up: the one old card in; with two in, none, until one is taken out (never a guess)
	const backupOlds = () => oldCards().filter((s) => s.os !== "ZyperOS");
	const backupOld = () => { const l = backupOlds(); return l.length === 1 ? l[0] : null; };
	async function backUp(s) {
		if (!s) return;
		M.backup = "running";
		M.pct = 0;
		M.error = null;
		render();
		try {
			if (!s.src) await readSource(s);
			if (!s.src) throw new Error(M.error || "The card couldn't be read.");
			if (!parent) parent = await invoke("import_backup_parent");
			const day = new Date().toISOString().slice(0, 10);
			const b = await invoke("import_backup", { source: s.src, parent: parent[0], name: (s.os || "Card") + " card " + day });
			// read from the backup from now on; the card may come out
			s.backedUp = b;
			s.src = { kind: "folder", path: b.path };
			M.backup = M.later || state.step === "imp-backup" ? "swap" : "done";
			notice = true;
			if (M.from === s) M.plan = await invoke("import_plan", { source: s.src, os: s.osKey, games: s.games });
		} catch (e) {
			M.backup = "ask";
			if (String(e) !== "cancelled") M.error = sentence(String(e && e.message || e));
		}
		render();
	}
	listen("migration-backup-progress", (e) => { M.pct = Math.floor(e.payload.done / Math.max(1, e.payload.total) * 100); if (M.backup === "running") { drawNow(); drawMig(); } });
	let notice = false;
	function drawBackup() {
		const s = S["imp-backup"];
		const st = M.backup;
		const old = M.from || backupOld();
		const at = { ask: 0, running: 1, swap: 2, done: 3 }[st];
		const name = old ? srcName(old) : "old";
		const steps = [["Insert the card for the system you're migrating from", at === 0 ? (old ? srcName(old) + " · " + (old.card ? old.card.name : "") : backupOlds().length > 1 ? backupOlds().length + " old cards are in. Remove all but the one to back up." : "Remove any other card first.") : srcName(old) + " · " + srcSize(old)],
			["Back up the " + (at === 0 ? "card" : name + " card"), at === 1 ? "Copying… " + M.pct + "%" : at > 1 && old && old.backedUp ? gb(old.backedUp.bytes) + " copied" : ""],
			[M.later ? "Insert the ZyperOS card" : "Insert the destination card", at === 2 ? "Remove the " + name + " card." : ""],
			[M.later ? "Migration Settings" : "Choose Your ZyperOS Destination Card", ""]];
		const bar = h("div", { class: "imp-bar" }, h("i"));
		bar.firstChild.style.width = M.pct + "%";
		s.replaceChildren(
			h("div", { class: "sum-table" },
				row("card", old ? name + " card" : "Old card", old ? srcLine(old) : backupOlds().length > 1 ? backupOlds().length + " inserted" : "Not inserted", old && old.card ? srcSize(old) : ""),
				row("computer", "This computer", "Saved to Documents/ZyperOS Backups", parent && parent[1] != null ? gb(parent[1]) + " free" : "")),
			h("ol", { class: "imp-steps" }, ...steps.map(([t, d], i) => h("li", { class: i < at ? "done" : i === at ? "now" : "" },
				h("b", { text: t }), d ? h("span", { text: d }) : ""))),
			at === 1 ? bar : "",
			M.error ? h("p", { class: "imp-err", text: M.error }) : "",
			h("p", { class: "sum-skip", text: "The backup can be kept or deleted after " + SAVE + "." }));
	}

	// ---- Migration Settings and Review -----------------------------------------
	function sumRows(review) {
		const rows = review ? [h("div", { class: "sum-row imp-row imp-heads" }, h("span", { class: "sum-k" }, h("span", { class: "imp-sw-gap" }), "Copied"),
			h("span", { class: "sum-v", text: "Details" }), h("span", { class: "sum-s", text: "Amount" }))] : [];
		for (const [k, name, what, total] of kinds()) {
			const off = M.on[k] === false;
			rows.push(h("div", { class: "sum-row imp-row" + (off ? " off" : "") },
				h("span", { class: "sum-k" }, review && !["saves", "states", "library", "settings", "wifi", "accounts", "fav"].includes(k) ? h("span", { class: "imp-sw-gap" }) : h("button", { type: "button", class: "sw", role: "switch", "aria-checked": String(!off), "aria-label": name, "data-imp-on": k }), icon(k), name),
				h("span", { class: "sum-v" }, what,
					k === "games" && !review && !M.adv ? h("button", { type: "button", class: "link imp-sys-b", "aria-expanded": String(M.open), "data-imp-open": "1", text: M.open ? "Hide systems" : "Systems" }) : null),
				h("span", { class: "sum-s", text: total })));
			if (k === "games" && M.open && !review && !M.adv) rows.push(h("div", { class: "imp-sys" },
				...M.plan.rows.filter((r) => r.kind === "game").map((r) => {
					const f = r.becomes.slice(5);
					return h("label", { class: "imp-sys-row" + (M.sys[f] === false ? " off" : "") },
						h("button", { type: "button", class: "sw", role: "switch", "aria-checked": String(M.sys[f] !== false), "aria-label": f, "data-imp-sys": f }),
						h("span", { text: f }), h("small", { text: many(r.files, "game") + " · " + gb(r.bytes) }));
				})));
		}
		if (!review) { const l = linuxRow(); if (l) rows.push(l); }
		return rows;
	}
	function room() {
		const n = need(), fr = free(), ok = fr == null || n <= fr, where = M.install ? "on the ZyperOS card after the install" : "on the ZyperOS card";
		const bar = h("i");
		bar.style.width = fr ? Math.min(100, n / fr * 100) + "%" : "0%";
		return h("div", { class: "imp-room" + (ok ? "" : " over") },
			h("span", { class: "imp-room-bar" }, bar),
			fr == null ? h("span", { text: gb(n) }) : ok ? h("span", { text: `${gb(n)} of ${gb(fr)} free ${where}` })
				// too much: what to copy, what's free, and where to turn some off (the user, 2026-12-21: say where the
				// Systems button is)
				: h("span", {}, `${gb(n)} to copy; ${gb(fr)} free ${where}. Turn off ${gb(n - fr)}: `,
					...(M.adv ? ["choose fewer games in the Games tab."]
						: ["switch off systems with ", chip("Systems", "link", ".imp-sys-b"), " in the Games row above, or choose games in ", h("span", { class: "btn-ref-toggle", "data-ref": '#add-mode [data-mode="adv"]', role: "img", "aria-label": "Easy | Advanced, Advanced selected" },
							h("span", { text: "Easy" }), h("span", { class: "on", text: "Advanced" })), "."])));
	}
	// The note on the room left, after a redraw: its height eased from what it was on the shared spring, so what's
	// under it glides, and its new words faded in (never a jump: the user, 2026-12-20)
	function roomEase(host) {
		const r = host.querySelector(".imp-room");
		if (!r) { delete host.dataset.roomH; return; }
		const hh = r.getBoundingClientRect().height, was = +host.dataset.roomH || 0, said = host.dataset.roomT, text = r.textContent;
		host.dataset.roomH = String(hh);
		host.dataset.roomT = text;
		if (!was || !hh || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
		if (Math.abs(was - hh) >= 2) r.animate([{ height: was + "px", overflow: "clip" }, { height: hh + "px", overflow: "clip" }], { duration: 420, easing: SPRING });
		if (said !== text) r.lastElementChild.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 180, easing: "ease-out" });
	}
	const busyLine = () => M.reading ? h("p", { class: "imp-reading", text: "Reading the " + srcName(M.from) + " card…" })
		: M.error ? h("p", { class: "imp-err", text: M.error }) : null;
	function drawSum() {
		const s = S["imp-sum"];
		const b = busyLine();
		if (b) return s.replaceChildren(b);
		s.replaceChildren(
			h("div", { class: "sum-table" }, ...sumRows()),
			room(),
			h("h2", { class: "cant-h", text: "Not copied" }),
			h("div", { class: "sum-table imp-not" }, ...notRows().map(([why, what, n]) => row("skip", why, what, n))));
		roomEase(s);
	}
	function drawReview() {
		const s = S["imp-review"];
		const flat = (k, name, what) => h("div", { class: "sum-row imp-row" }, h("span", { class: "sum-k" }, h("span", { class: "imp-sw-gap" }), icon(k), name),
			h("span", { class: "sum-v", text: what, title: what }), h("span", { class: "sum-s" }));
		const zy = M.install ? [flat("card", "ZyperOS", state.source === "file" && state.image ? state.image.name : "Latest release " + (state.release || ""))] : [];
		const p = picked(), made = M.adv ? p.filter((x) => x.make && x.make !== "same").length : 0;
		const comp = flat("compress", "Compression", made ? made + " of " + p.length.toLocaleString() + " games" : "None, copied as they are");
		const check = h("input", { type: "checkbox" });
		check.checked = !!state.games.checkCopies;
		check.addEventListener("change", () => { state.games.checkCopies = check.checked; });
		const card = state.cards.find((c) => c.id === state.cardId);
		const box = (to, label, name, line) => h("div", { class: "imp-ft-card" + (to ? " to" : "") }, h("small", { text: label }), h("b", { text: name }), h("span", { text: line, title: line }));
		const fromCard = M.from && M.from.card;
		const strip = h("div", { class: "imp-ft" },
			box(false, "From", fromWhat().replace(/^the /, "").replace(/^./, (c) => c.toUpperCase()),
				[fromCard ? fromCard.name : M.from && M.from.path, srcSize(M.from), fromCard ? "not changed" : ""].filter(Boolean).join(" · ")),
			h("span", { class: "imp-ft-arrow", "aria-hidden": "true", text: "→" }),
			box(true, "To", "ZyperOS card", card ? cardFull(card) + " · " + size(card.size_bytes) : ""));
		s.replaceChildren(
			strip,
			h("div", { class: "sum-table" }, ...zy, ...sumRows(true), comp),
			room(),
			M.install ? h("p", { class: "imp-erase", text: "Erases everything on the card." }) : "",
			h("label", { class: "check" }, check, h("span", { text: "Check each file after copying (slower)" })));
		roomEase(s);
	}

	// ---- Choose your card: the old card is left out (it can't be the new card)
	const rc = renderCards;
	renderCards = function () {
		const old = M.picked && !M.later && M.from && M.from.card ? M.from.card.id : null;
		if (old && state.cardId === old) state.cardId = null;
		const zyOnly = newCard() && M.install === false;
		if (zyOnly) { const c = state.cards.find((x) => x.id === state.cardId); if (c && !c.os) state.cardId = null; }
		cardLeftOut = (c) => (!!old && c.id === old) || (zyOnly && !c.os);
		const left = state.cards.filter((c) => !cardLeftOut(c));
		if ((old || zyOnly) && left.length === 1 && !state.cardId) state.cardId = left[0].id;
		rc();
		const shown = left.length;
		let none = $("imp-no-zy");
		if (!none) { none = h("p", { class: "imp-no-zy", id: "imp-no-zy", text: "No ZyperOS card is inserted. New Install puts ZyperOS on a card." }); $("cards").after(none); }
		none.hidden = !(zyOnly && shown === 0);
	};

	// ---- after each of the app's redraws: these pages and the footer ---------
	const drawers = { "imp-src": drawSrc, "imp-backup": drawBackup, "imp-new": drawNew, "imp-sum": drawSum, "imp-review": drawReview };
	const drawNow = () => { if (drawers[state.step]) drawers[state.step](); };
	const rn = renderNow;
	renderNow = function () {
		// from What to do's tile: the app's Add games and files, once past What to do (its tile isn't shown selected)
		if (M.picked && M.later) state.action = state.step === "action" ? null : "games";
		else if (M.picked && M.install !== null && state.step !== "device") {
			state.action = M.install ? "fresh" : "games";
			// New Install: the app's Add games now (the write, then the games and these files on the same screen)
			if (M.install) state.setup = "now";
		}
		rn();
		if (M.picked || state.step === "games") lookAtCards();
		const on = IMP.includes(state.step) && state.screen === "main";
		tile.classList.toggle("on", M.picked && M.later && state.step === "action");
		tile.setAttribute("aria-checked", String(M.picked && M.later));
		migSw.setAttribute("aria-checked", String(M.picked && !M.later));
		migBox.hidden = state.step !== "device" || state.screen !== "main";
		migNote.classList.toggle("on", M.picked && !M.later);
		// (on its pages the note below says what's chosen: the app's own line for that, a message of its own, stays empty)
		if (IMP.includes(state.step) || state.step === "action" && M.picked && M.later) $("note-pick").textContent = "";
		if (state.step === "action" && M.picked && M.later) {
			$("next").disabled = false;
			$("note").textContent = "Migration Assistant selected";
		}
		// Card Backup's swap: the old card out, a card to copy to in
		if (M.backup === "swap" && M.from && M.from.card && !state.cards.some((c) => c.id === M.from.card.id)
			&& state.cards.some((c) => !M.later || c.os === "ZyperOS")) M.backup = "done";
		drawMig();
		if (notice && M.from && M.from.card && !state.cards.some((c) => c.id === M.from.card.id)) notice = false;
		if (notice && (state.step === "games" || IMP.includes(state.step)) && M.picked && M.from && M.backup !== "swap") {
			const n = $("note"), t = "Switched to the " + srcName(M.from) + " backup. You can remove the " + srcName(M.from) + " SD card.";
			if (n.textContent !== t) { n.textContent = t; n.classList.remove("err", "warn"); }
		}
		if (!on) return;
		const key = JSON.stringify([state.step, M.picked, M.later, M.install, M.one, M.backup, M.pct, M.adv, M.on, M.sys, M.open, M.reading, M.error,
			M.from && M.from.key, M.from && M.from.src, M.from && M.from.split, M.linuxBusy, M.plan && M.plan.items.length, state.cardId, state.release, sources().map((s) => s.key + s.os),
			state.step === "imp-review" ? picked().map((x) => x.id + x.make) : 0, free()]);
		if (S[state.step].dataset.key !== key) {
			S[state.step].dataset.key = key;
			drawNow();
		}
		const nx = $("next");
		nx.hidden = false;
		$("back").hidden = false;
		$("back").disabled = false;
		if (state.step === "imp-src") {
			nx.disabled = !(M.from && (M.plan || M.from.ext4 && !M.reading)) && M.one !== "no";
			$("note").textContent = M.reading ? "Reading the " + srcName(M.from) + " card…" : M.one === "no" ? "Card Backup selected"
				: M.from ? srcName(M.from) + (M.from.folder ? " backup" : " card") + " selected" : "";
		} else if (state.step === "imp-backup") {
			if (M.backup !== "done") footLabel(nx, "Back Up", 1);
			nx.disabled = M.backup === "running" || M.backup === "swap" || (M.backup === "ask" && !backupOld());
			$("note").textContent = { ask: backupOld() ? "" : backupOlds().length > 1 ? "Remove all but one old card." : "Waiting for the old card…", running: "", swap: M.later ? "Waiting for the ZyperOS card…" : "Waiting for the destination card…", done: "" }[M.backup];
		} else if (state.step === "imp-new") {
			nx.disabled = M.install === null;
			$("note").textContent = M.install === null ? "" : (M.install ? "New Install" : "Add games and files") + " selected";
		} else if (state.step === "imp-sum") {
			nx.disabled = !M.plan || (free() != null && need() > free());
			$("note").textContent = "";
		} else {
			// (named by the app's footer, as its own Review)
			nx.disabled = !M.plan || nx.disabled;
			$("note").textContent = "";
		}
		drawMode();
	};
	// Easy | Advanced, where Add Files has it (the same switch): Advanced opens Add Files' Advanced page, filled in
	function drawMode() {
		if (state.step !== "imp-sum") return;
		$("add-mode").classList.remove("off");
		$("add-mode").hidden = false;
		for (const b of $("add-mode").querySelectorAll("button")) b.setAttribute("aria-pressed", String(b.dataset.mode === "basic"));
	}

	// ---- clicks --------------------------------------------------------------
	async function pickFolder() {
		const path = await invoke("import_pick_folder").catch((e) => { M.error = sentence(String(e)); return null; });
		if (!path) return render();
		const s = { key: "folder:" + path, folder: true, path, src: { kind: "folder", path }, card: null, os: null, det: null };
		s.det = await invoke("import_detect_in", { source: s.src, labels: [] }).catch(() => null);
		const top = s.det && s.det.candidates[0];
		s.os = top ? tileOs(top.name) : null;
		M.one = null;
		await readSource(s);
		if (state.step === "games") fillFromOld();
	}
	document.addEventListener("click", (e) => {
		const t = e.target;
		if (!t.closest) return;
		if (t.closest("#next") && state.step === "action" && M.picked && M.later) { e.stopPropagation(); sfx("next"); return go("imp-src"); }
		if (t.closest("#next") && IMP.includes(state.step)) {
			e.stopPropagation();
			if (state.step === "imp-backup" && M.backup !== "done") {
				if (M.backup !== "ask") return;
				sfx("next");
				const s = backupOld();
				M.from = s;
				return backUp(s);
			}
			if (state.step === "imp-review") {
				sfx("next");
				// New Install: the app's Add games now, the write started (installFirst), then Save to Card at once
				// (copyFiles): the working page waits for the write, and these files go on after it
				const b = begin();
				if (M.install && state.install) copyFiles();
				return b;
			}
			const f = flow(selected());
			sfx("next");
			// an ext4 card picked: read now (on a Mac, the password)
			if (state.step === "imp-src" && M.from && !M.plan && !M.reading) readSource(M.from);
			return go(f[f.indexOf(state.step) + 1]);
		}
		if (t.closest("#back") && IMP.includes(state.step)) {
			e.stopPropagation();
			sfx("back");
			const f = flow(selected());
			return go(f[f.indexOf(state.step) - 1]);
		}
		const ni = t.closest("[data-imp-inst]");
		if (ni) { M.install = ni.dataset.impInst === "true"; state.action = M.install ? "fresh" : "games"; sfx("tap"); return render(); }
		const c = t.closest("[data-imp]");
		if (c && (c.getAttribute("aria-disabled") === "true" || !c.dataset.imp)) return;
		if (c) {
			sfx("tap");
			if (c.dataset.imp === "folder") return pickFolder();
			const s = sources().find((x) => x.key === c.dataset.imp);
			if (!s) return;
			M.one = null;
			// a card this computer reads: read now; an ext4 one when Next is clicked (it may ask for the password)
			if (s.ext4 && !s.src) { M.from = s; M.plan = null; render(); }
			else readSource(s).then(() => { if (state.step === "games") fillFromOld(true); });
			return;
		}
		const o = t.closest("[data-imp-one]");
		if (o) { M.one = o.dataset.impOne; M.from = null; M.plan = null; sfx("tap"); return render(); }
		const on = t.closest("[data-imp-on]");
		if (on) { M.on[on.dataset.impOn] = M.on[on.dataset.impOn] === false; return render(); }
		const sy = t.closest("[data-imp-sys]");
		if (sy) { e.preventDefault(); M.sys[sy.dataset.impSys] = M.sys[sy.dataset.impSys] === false; return render(); }
		if (t.closest("[data-imp-open]")) { M.open = !M.open; return render(); }
		if (t.closest("[data-imp-linux]") && !M.linuxBusy) { sfx("tap"); readLinux(); return; }
		if (t.closest('#add-mode [data-mode="adv"]') && state.step === "imp-sum") { e.stopPropagation(); fillFromOld(); M.adv = true; M.openMig = true; state.basic = false; go("games"); return; }
		if (t.closest('#add-mode [data-mode="basic"]') && state.step === "games" && M.picked && M.adv) { e.stopPropagation(); popClose(); M.adv = false; unfill(); go("imp-sum"); return; }
	}, true);

	// ---- Advanced: Add Files' lists filled from the old card, once a source
	// (what it added, and only that, taken off again when Easy is chosen or the source changes: Easy sends them
	// itself, so left there they went twice, once as added files and once in the migration's own)
	let filledFrom = null, filled = { games: [], av: [] };
	function unfill() {
		for (const p of filled.games) removeGamePath(p);
		for (const [k, d] of filled.av) avRemoveSource(k, d);
		filled = { games: [], av: [] };
		filledFrom = null;
	}
	function fillFromOld(again) {
		if (!M.plan || !M.from || !M.from.src) return;
		if (filledFrom === M.from.key && !again) return;
		unfill();
		filledFrom = M.from.key;
		// a partition the installer reads itself (an old card's Linux one, an exFAT one this computer didn't
		// mount): its games looked through where the installer reads them into (main.rs, import_card_games),
		// named for the card
		if (M.from.src.kind !== "folder") {
			const from = M.from;
			const named = (srcName(from) || "Old") + " card";
			invoke("import_card_games", { source: from.src, games: from.games || "" }).then((at) => {
				if (filledFrom !== from.key) return;
				PATH_NAMES.set(at, named);
				if (!state.games.paths.includes(at)) { filled.games.push(at); addGamePaths([at]); }
			}).catch((e) => { M.error = sentence(String(e && e.message || e)); render(); });
			// its music, menu music and videos the same way: each folder they're in, the outermost
			const cardDirs = (kind) => [...new Set(M.plan.items.filter((it) => it.kind === kind).map((it) => it.from.split("/").slice(0, -1).join("/")))];
			const outer = (list) => list.filter((d) => !list.some((o) => o !== d && d.startsWith(o + "/")));
			for (const [k, kind] of [["music", "music"], ["menu", "menumusic"], ["videos", "video"]]) {
				for (const d of outer(cardDirs(kind))) {
					invoke("import_card_av", { source: from.src, dir: d }).then((at) => {
						if (filledFrom !== from.key) return;
						PATH_NAMES.set(at, named);
						if (state.av.paths[k].includes(at)) return;
						filled.av.push([k, at]);
						avAdd(k, [at]);
					}).catch((e) => { M.error = sentence(String(e && e.message || e)); render(); });
				}
			}
			return;
		}
		const root = M.from.src.path.replace(/\/+$/, "");
		const games = M.from.games ? String(M.from.games) : root;
		const gp = games.startsWith("/") || /^[A-Z]:/i.test(games) ? games : root + "/" + games;
		if (!state.games.paths.includes(gp)) { filled.games.push(gp); addGamePaths([gp]); }
		const dirs = (kind) => [...new Set(M.plan.items.filter((it) => it.kind === kind).map((it) => root + "/" + it.from.split("/").slice(0, -1).join("/")))];
		const top = (list) => list.filter((d) => !list.some((o) => o !== d && d.startsWith(o + "/")));
		for (const [k, kind] of [["music", "music"], ["menu", "menumusic"], ["videos", "video"]]) {
			const d = top(dirs(kind)).filter((x) => !state.av.paths[k].includes(x));
			for (const x of d) filled.av.push([k, x]);
			if (d.length) avAdd(k, d);
		}
	}

	// ---- the Migration tab: only in a migration's Advanced page, always the last tab (the user, 2026-12-21); Advanced
	// opens on it and it stays in the accent color
	const migBtn = h("button", { class: "src-btn src-mig", type: "button", id: "src-mig", role: "tab", "aria-selected": "false", hidden: true,
		"data-tip": "Saves, favorites and settings from the old card" },
		h("span", { class: "tab-i imp-mig-i", "aria-hidden": "true" }, icon("card")), "Migration ", h("span", { class: "scope", id: "mig-sum" }));
	$("src-media").after(migBtn);
	const migPanel = h("div", { class: "imp-mig-panel", id: "mig-panel", role: "tabpanel", "aria-label": "Migration", hidden: true });
	$("src-row").after(migPanel);
	let migTab = false, pick = false;
	const migOpen = new Set();
	const gamesStep = document.querySelector('.step[data-step="games"]');
	window.addEventListener("click", (e) => {
		if (!migTab || !e.target.closest) return;
		if (e.target.closest("#src-files, #src-av, #src-bios, #src-media")) { migTab = false; drawMig(); }
	}, true);
	migBtn.addEventListener("click", () => { popClose(); migTab = true; drawMig(); });
	const MIG_KEYS = ["saves", "states", "library", "settings", "wifi", "accounts", "fav", "coll", "art", "bios"];
	// Add Files' two views during a migration, named for what each lists (the user, 2026-12-21): the old card, its
	// backup or a folder | the new card. Two cards of one name told apart by their sizes (by neither, if those match
	// too). The new card's side not there on a New Install: it's erased before anything is copied. Outside a
	// migration, null: This computer | Manage SD card
	window.zMigViews = () => {
		if (!(M.picked && M.adv) || !M.from) return null;
		const c = M.from, card = selected();
		const oldWord = c.backedUp ? "Backup" : c.folder ? "Folder" : "Old card";
		const oldName = c.folder && !c.backedUp ? (c.path || "").replace(/\/+$/, "").split("/").pop() : srcName(c);
		const newName = card ? card.name || "SD card" : "";
		const oldGB = c.card ? Math.round(c.card.size_bytes / 1e9) : c.backedUp ? Math.round(c.backedUp.bytes / 1e9) : null;
		const newGB = card ? Math.round(card.size_bytes / 1e9) : null;
		const same = !!newName && oldName.toLowerCase() === newName.toLowerCase();
		const bySize = same && oldGB != null && newGB != null && oldGB !== newGB;
		const add = same ? oldWord + (bySize ? " · " + oldGB + " GB" : "") : oldWord + ": " + oldName;
		const onCard = M.install ? null : same ? "New card" + (bySize ? " · " + newGB + " GB" : "") : "New card: " + newName;
		const tipAdd = oldWord + ": " + oldName + (c.backedUp ? " · " + c.backedUp.path : c.folder ? " · " + c.path : c.card ? " · " + (c.card.reader || "") + " · " + srcSize(c) : "");
		const tipCard = card ? "New card: " + newName + " · " + (card.reader || "") + " · " + Math.round(card.size_bytes / 1e9) + " GB" : "";
		return { add, card: onCard, tipAdd, tipCard };
	};
	function drawMig() {
		// (only during a migration, its Advanced page: the user, 2026-12-21, reversing "always there in Advanced". Outside
		// one it was a second way into the same job that worked differently, and a migration left for Add games and files
		// opened on it, still selected)
		const flowing = M.picked && M.adv, on = state.step === "games" && state.screen === "main" && !state.basic && flowing;
		if (!on) migTab = false;
		migBtn.hidden = !on;
		migBtn.classList.toggle("mig-flow", flowing);
		if (on && M.openMig) { M.openMig = false; migTab = true; }
		if (on && migTab && !howSeen && flowing) setTimeout(howOpen, 350);
		const sel = on && migTab;
		migBtn.setAttribute("aria-selected", String(sel));
		migBtn.classList.toggle("mk-tabon", sel);
		gamesStep.classList.toggle("mig-on", sel);
		migPanel.hidden = !sel;
		if (!on) return;
		const rows = kinds().filter(([k]) => MIG_KEYS.includes(k));
		const none = !M.from && !flowing;
		$("mig-sum").textContent = none || !M.plan ? "" : rows.filter(([k]) => M.on[k] !== false).length + " of " + rows.length;
		const key = JSON.stringify([M.on, M.sys, M.from && M.from.key, M.from && M.from.src, M.from && M.from.split, M.linuxBusy, M.plan && M.plan.items.length, M.reading, M.error, M.backup, M.pct, pick, none,
			sources().map((s) => s.key + s.os), [...migOpen], free(),
			// (the room line counts the games selected in the other tabs: need)
			M.adv ? need() : 0]);
		if (migPanel.dataset.key === key) return;
		migPanel.dataset.key = key;
		if (none || !M.from) {
			migPanel.replaceChildren(
				h("p", { class: "imp-mig-empty", text: "Copy games, saves and settings from another system's SD card. Insert it, or choose a backup folder." }),
				h("div", { class: "tiles imp-tiles", role: "radiogroup", "aria-label": "Migrate from" }, ...srcTiles()));
			return;
		}
		const c = M.from, z = c.os === "ZyperOS";
		const bak = !!c.backedUp, gone = !!c.card && !state.cards.some((x) => x.id === c.card.id) && !bak;
		const slot = h("span", { class: "imp-slot" + (gone ? " empty" : ""), "aria-hidden": "true" },
			bak || c.folder ? h("span", { class: "imp-slot-pc" }, icon("computer")) : gone ? null : h("span", { class: "sd" + (z ? " zy" : " imp-label") }));
		if (!z && !bak && !gone && !c.folder) slot.firstChild.style.setProperty("--hue", hueOf(c.os));
		const name = srcName(c) + (bak || c.folder ? " backup" : "");
		const sub = bak ? c.backedUp.path + " · " + gb(c.backedUp.bytes) : c.folder ? c.path : gone ? "Not inserted" : srcLine(c) + " · " + srcSize(c);
		const lnk = (t, f) => { const b = h("button", { type: "button", class: "link", text: t }); b.addEventListener("click", (e) => { e.stopPropagation(); f(b); }); return b; };
		const others = sources().filter((x) => x !== c && !(state.cardId === x.card.id));
		const popEl = pick ? h("div", { class: "imp-pick-pop", role: "menu" },
			...others.map((x) => { const b = h("button", { type: "button", role: "menuitem" }, h("b", { text: srcName(x) }), h("small", { text: srcLine(x) + " · " + srcSize(x) }));
				b.addEventListener("click", (e) => { e.stopPropagation(); pick = false; readSource(x).then(() => fillFromOld(true)); });
				return b; }),
			(() => { const b = h("button", { type: "button", role: "menuitem" }, h("b", { text: "Choose a folder…" }), h("small", { text: "A card's backup on this computer" })); b.addEventListener("click", (e) => { e.stopPropagation(); pick = false; pickFolder(); }); return b; })(),
			others.length ? null : h("p", { class: "imp-pick-none", text: "Insert another card to see it here." })) : null;
		const busy = M.reading || M.backup === "running";
		const bar = h("span", { class: "imp-room-bar" }, (() => { const i = h("i"); i.style.width = M.pct + "%"; return i; })());
		const show = M.reading ? "read" : M.backup === "running" ? "run" : bak ? "done" : gone || c.folder ? "none" : "link";
		const bkLink = lnk("Back Up This Card…", () => backUp(c));
		const slotOf = (k, el) => { el.classList.add("imp-bk-st"); el.dataset.st = k; if (k !== show) { el.setAttribute("aria-hidden", "true"); if (el.tagName === "BUTTON") el.tabIndex = -1; } return el; };
		const bkSlot = h("span", { class: "imp-bk-slot", "data-show": show },
			slotOf("link", bkLink),
			slotOf("run", h("span", { class: "imp-bk-run" }, bar, h("span", { class: "imp-bk-pct", text: M.pct + "%" }))),
			slotOf("done", h("span", { class: "imp-mig-busy", text: "Backed Up" })),
			slotOf("read", h("span", { class: "imp-mig-busy", text: "Reading…" })),
			slotOf("none", h("span", {})));
		const change = lnk("Change Card…", () => { pick = !pick; drawMig(); });
		change.disabled = busy;
		const how = h("button", { type: "button", class: "imp-how-b", "aria-haspopup": "dialog" }, h("span", { class: "imp-how-q", "aria-hidden": "true", text: "?" }), "How It Works");
		how.addEventListener("click", (e) => { e.stopPropagation(); howOpen(); });
		const acts = h("span", { class: "imp-mig-acts" }, how, bkSlot, change);
		const strip = h("div", { class: "imp-mig-strip" + (gone ? " gone" : "") }, slot,
			h("span", { class: "imp-mig-strip-t" }, h("b", { text: name }),
				h("small", { text: sub }),
				h("small", { class: "imp-mig-runs", text: gone ? "Insert it again, or choose another card. Nothing from it can be copied until then."
					: c.ext4 && !bak ? EXT4_WARN : z ? "From another handheld, or a ZyperOS backup" : c.os && RUNS[c.os] ? "Runs on " + RUNS[c.os] : "Read by its folders' names" })),
			h("span", { class: "imp-mig-strip-r" }, acts),
			popEl);
		strip.style.setProperty("--hue", z ? 78 : hueOf(c.os));
		if (c.ext4 && !bak && !gone) strip.classList.add("imp-ext4");
		const b = busyLine();
		if (b) return migPanel.replaceChildren(strip, b);
		// a row's own list, opened by its arrow: what isn't copied, by reason, file by file
		const not = notRows();
		const LIST = Object.fromEntries(not.map(([why], i) => ["n" + i, M.plan.skipped.filter((s) => s.reason === why).slice(0, 40).map((s) => [s.path, "", s.files ? many(s.files, "file") : ""])]));
		const kids = (k) => LIST[k] ? h("div", { class: "imp-mx" + (migOpen.has(k) ? " open" : ""), id: "mx-" + k }, h("div", { class: "imp-mx-in" },
			...LIST[k].map(([n, w, t]) => h("div", { class: "imp-mx-row" }, h("span", { text: n }), h("small", { class: "imp-mx-w", text: w, title: w }), h("small", { text: t }))))) : null;
		const arrow = (k, nm) => LIST[k] ? h("button", { type: "button", class: "imp-chev", "aria-expanded": String(migOpen.has(k)), "aria-controls": "mx-" + k, "aria-label": nm, "data-mx": k }, icon("chev")) : h("span", { class: "imp-chev-gap" });
		migPanel.replaceChildren(strip,
			h("div", { class: "sum-table" }, ...rows.map(([k, nm, what, total]) => h("div", { class: "sum-row imp-row" + (M.on[k] === false ? " off" : "") },
				h("span", { class: "sum-k" }, h("button", { type: "button", class: "sw", role: "switch", "aria-checked": String(M.on[k] !== false), "aria-label": nm, "data-imp-on": k }), icon(k), nm),
				h("span", { class: "sum-v", text: what, title: what }),
				h("span", { class: "sum-s", text: total }), h("span", { class: "imp-chev-gap" }))), linuxRow(true)),
			h("h2", { class: "cant-h", text: "Not copied" }),
			h("div", { class: "sum-table imp-not" }, ...not.flatMap(([why, what, n], i) => [h("div", { class: "sum-row" },
				h("span", { class: "sum-k" }, h("span", { class: "imp-sw-gap" }), icon("skip"), why), h("span", { class: "sum-v", text: what, title: what }), h("span", { class: "sum-s", text: n }), arrow("n" + i, why)), kids("n" + i)])),
			room());
		roomEase(migPanel);
	}
	migPanel.addEventListener("click", (e) => {
		const b = e.target.closest("[data-mx]");
		if (!b) return;
		const open = b.getAttribute("aria-expanded") !== "true";
		b.setAttribute("aria-expanded", String(open));
		document.getElementById("mx-" + b.dataset.mx).classList.toggle("open", open);
		if (open) migOpen.add(b.dataset.mx); else migOpen.delete(b.dataset.mx);
	});

	// ---- How It Works: the steps with two SD card readers and with one, over the page, on the shared spring. Opens
	// on its own the first time the Migration tab opens during a migration (the user, 2026-12-20)
	let how = null, howSeen = false;
	const SPRING = (() => { const z = 0.6, wn = 8.5, wd = wn * Math.sqrt(1 - z * z), pts = []; for (let i = 0; i <= 60; i++) { const t = i / 60; pts.push((1 - Math.exp(-z * wn * t) * (Math.cos(wd * t) + (z * wn / wd) * Math.sin(wd * t))).toFixed(4)); } pts[60] = "1"; return "linear(" + pts.join(", ") + ")"; })();
	async function howOpen() {
		if (how) return;
		howSeen = true;
		const name = srcName(M.from) || "old";
		if (!parent) parent = await invoke("import_backup_parent").catch(() => null);
		const room = M.from && M.from.bytes ? gb(M.from.bytes) + (parent && parent[1] != null ? " of its " + gb(parent[1]) + " free" : "") : "";
		const steps = (list) => h("ol", { class: "imp-how-steps" }, ...list.map((li) => h("li", {}, ...li)));
		const close = h("button", { type: "button", class: "link", text: "Close" });
		const card = h("div", { class: "cu-card imp-how", role: "dialog", "aria-modal": "true", "aria-label": "How the migration works" },
			h("div", { class: "cu-top" }, h("b", { text: "How the migration works" }), close),
			h("p", { class: "imp-how-lead", text: "Your games, saves and settings are copied from the " + name + " card to your ZyperOS card. Nothing is copied until " + CLICK + ", and the " + name + " card is never changed." }),
			h("div", { class: "imp-how-cols" },
				h("section", {}, h("h3", {}, h("span", { class: "imp-how-n", text: "2" }), "With two SD card readers"),
					steps([["Insert the " + name + " card and the ZyperOS card."],
						["Choose the " + name + " card in the Migration tab. Every tab fills from it."],
						["Turn off anything you don't want copied."],
						["Click ", chip(SAVE), "."]])),
				h("section", {}, h("h3", {}, h("span", { class: "imp-how-n", text: "1" }), "With one SD card reader"),
					steps([["Insert the " + name + " card."],
						["Click ", chip("Back Up This Card…"), ". The card is copied to this computer, which needs room for it" + (room ? ": " + room : "") + "."],
						["When the footer says so, remove the " + name + " card and insert the ZyperOS card. The migration reads from the backup from then on."],
						["Turn off anything you don't want copied."],
						["Click ", chip(SAVE), ". Afterward, keep the backup or delete it."]]))),
			// (a card this computer can't read, or none chosen yet)
			!M.from || M.from.ext4 ? h("p", { class: "imp-how-warn" }, icon("warn"), h("span", { text: EXT4_WARN.replace("this card", "the " + name + " card") })) : "",
			h("p", { class: "imp-how-foot", text: "The installer can't tell how many readers this computer has, only which cards are in them." }));
		how = h("div", { class: "cu-veil imp-how-veil" }, card);
		const shut = () => {
			if (!how) return;
			const v = how; how = null;
			document.removeEventListener("keydown", key, true);
			v.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 220, easing: "ease-out" });
			card.animate([{ transform: "none" }, { transform: "translateY(8px) scale(.98)" }], { duration: 220, easing: "ease-out" }).onfinish = () => v.remove();
		};
		const key = (e) => { if (e.key === "Escape") { e.stopPropagation(); e.preventDefault(); shut(); } else if (!e.metaKey && !e.ctrlKey) e.stopPropagation(); };
		close.addEventListener("click", shut);
		how.addEventListener("click", (e) => { if (e.target === how) shut(); });
		document.addEventListener("keydown", key, true);
		document.body.append(how);
		how.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 260, easing: "ease-out" });
		card.animate([{ transform: "translateY(10px) scale(.97)" }, { transform: "none" }], { duration: 420, easing: SPRING });
		close.focus({ preventScroll: true });
	}

	// ---- after the copy: the backup kept or deleted (the user, 2026-12-20)
	listen("migration-copied", () => {
		const b = M.from && M.from.backedUp;
		if (!b) return;
		const keep = h("button", { type: "button", class: "link", text: "Keep Backup" });
		const del = h("button", { type: "button", class: "link", text: "Delete Backup" });
		const said = h("span", { class: "imp-bk-said" });
		const line = h("p", { class: "imp-bk-after" }, h("span", { text: "The " + srcName(M.from) + " card's backup is in " + b.path + ". " }), keep, " ", del, said);
		keep.addEventListener("click", () => line.remove());
		del.addEventListener("click", () => invoke("import_backup_delete", { path: b.path }).then(() => { said.textContent = " Deleted."; keep.remove(); del.remove(); })
			.catch((e) => { said.textContent = " " + sentence(String(e)); }));
		const fin = document.querySelector('[data-screen="done"]') || document.querySelector("#done") || document.body;
		setTimeout(() => (document.querySelector('[data-screen="done"]:not([hidden])') || fin).append(line), 0);
	});
})();
