// What a finished job came to, for the page it ends on (play.js draws it): the title, a box for each thing done with its count,
// what was not copied and why, and what to do next. Everything in it is from the job itself; nothing is shown that is not known.
// `say`: the words finish() has for this ending (app.js). After app.js.
// the systems BIOS files are for, by the app's own list of them: two by name, more counted; none known, one or two files by name
function biosFor(files) {
	const known = window.zBiosKnown && window.zBiosKnown() || [], at = new Set(files.map((x) => x.split("/").pop().toLowerCase()));
	const l = [...new Set(known.filter((b) => b.names.some((n) => at.has(n.split("/").pop().toLowerCase()))).map((b) => SHELF_NAME[b.tag] || b.tag))];
	return l.length > 2 ? plural(l.length, "system", "systems") : l.join(" · ") || (files.length < 3 ? files.map((x) => x.split("/").pop()).join(" · ") : "");
}
function endOf(say, f, job, sent, mig) {
	const s = sent || {}, md = s.media || {}, card = job.card, flash = job.action === "drive" || !!(card && card.flash_drive), hh = DEVICE[job.device] || "handheld", games = job.games || [], n0 = (n) => n.toLocaleString();
	const time = job.started ? took(Date.now() - job.started) : "", audio = job.audio || [], ver = (v) => String(v || "").replace(/^v/, "");
	const bad = [...(s.failed || []), ...(s.biosFailed || []), ...(s.audioFailed || []), ...(md.failed || [])], at = s.failedAt || [];
	// the systems of the games copied: two by name with how many, more only counted
	const left = new Set([...at, ...(s.left || []), ...(s.cardRemoved || []), ...(s.cardFull || [])]), by = new Map();
	games.forEach((g, i) => { if (!left.has(i)) by.set(g.tag, (by.get(g.tag) || 0) + 1); });
	const systems = by.size > 2 || s.alreadyThere ? by.size > 1 ? plural(by.size, "system", "systems") : SHELF_NAME[[...by.keys()][0]] || "" : [...by].map(([t, n]) => SHELF_NAME[t] + (by.size > 1 ? " " + n : "")).join(" · ");
	const tiles = [], put = (n, what, small = "", cls = "") => tiles.push([typeof n === "number" ? n0(n) : n, what, small, cls]);
	const osOn = job.installed || f.ok && ["fresh", "update", "drive"].includes(job.action), updated = job.updated || job.action === "update";
	if (osOn) put(ver(job.release) || (updated ? "Updated" : "Installed"), "ZyperOS", job.action === "drive" ? "Copied to the card" : (updated ? "Updated" : "Installed") + (updated || job.verify !== false ? " · Verified" : ""));
	if (s.copied) put(s.copied, s.copied === 1 ? "game" : "games", systems);
	if (s.audio) put(s.audio, s.audio === 1 ? "audio or video file" : "audio and video files", (s.audioFailed || []).length || s.audioThere ? "" : size(audio.reduce((n, a) => n + a.after, 0)));
	if (mig && mig.saves) put(mig.saves, mig.saves === 1 ? "save" : "saves", mig.backups ? plural(mig.backups, "older save", "older saves") + " kept as .bak" : "");
	// (the player's own and the ones migrated, together; what else a migration takes is behind Details)
	const bios = [...new Set([...(s.bios || []), ...(mig && mig.bios || []).map((x) => x.replace(/^Bios\//i, ""))])];
	if (bios.length) put(bios.length, bios.length === 1 ? "BIOS file" : "BIOS files", biosFor(bios));
	const was = (s.made ? s.sourceBytes : 0) + (s.audioMade ? s.audioBytesBefore : 0), now = (s.made ? s.bytes : 0) + (s.audioMade ? s.audioBytesAfter : 0), saved = Math.max(0, was - now);
	if (saved > 0) put(size(saved), "saved by compressing", size(was) + " is now " + size(now));
	const art = (s.covers || 0) + (md.covers || 0);
	if (art) put(art, art === 1 ? "box art picture" : "box art pictures", md.bytesBefore > md.bytesAfter ? size(md.bytesBefore - md.bytesAfter) + " smaller" : "");
	if (md.videos) put(md.videos, md.videos === 1 ? "game video" : "game videos");
	if (f.ok && (job.pico8 || job.gamesPico8)) put("PICO-8", "copied", "");
	if (f.ok && (job.portmaster || job.gamesPm)) put("PortMaster", "copied", "");
	if (s.alreadyThere || s.audioThere) put((s.alreadyThere || 0) + (s.audioThere || 0), "already on the card", "Not copied again");
	if (updated && f.ok) put("Kept", "games, music and saves", "Nothing was changed");
	if (f.ok && job.written && tiles.length < 6) put(size(job.written), job.action === "drive" ? "copied" : "written", "");
	const known = tiles.length;
	if (time && f.ok && known < 2) put(time, "start to finish");	// (one that stopped has it under its title)
	const end = { ok: !!f.ok, calm: !!f.cancelled, title: say.title, device: job.device, hh, flash, loud: false, time, points: 0, tiles: tiles.slice(0, bad.length ? 4 : 6), rows: [], again: false, details: say.lines, notes: say.notes, more: false, problem: null,
		eject: state.finishedEject, cardId: card && card.id };
	end.points = Math.min(500, 25 + 5 * (s.copied || 0)) * (f.ok ? 1 : 0);
	// for the achievements: what really went on a card
	const kinds = (k) => (s.audioFailed || []).length ? 0 : s.audio ? new Set(audio.filter((a) => a.kind === k).map((a) => k === "videos" ? a.item : a.path)).size : 0;
	end.tally = { install: job.installed && !job.updated || f.ok && job.action === "fresh" ? 1 : 0, update: updated && osOn ? 1 : 0, hand: job.device, games: s.copied || 0, systems: s.copied ? [...by.keys()] : [], saved, movies: kinds("videos"), songs: kinds("music"), migrated: mig && mig.copied ? 1 : 0 };
	// how full the card is: read again whenever the list of cards is
	const free0 = card && card.free_bytes, looked = state.cards;
	end.card = () => {
		// (not before a look since the copy ended)
		if (state.cards === looked) return null;
		const c = (state.cards || []).find((x) => card && x.id === card.id), total = c && c.size_bytes, free = c && c.free_bytes;
		if (!total || free == null) return null;
		const added = job.action === "games" && free0 != null ? Math.max(0, free0 - free) : 0;
		return { total, free, added, had: Math.max(0, total - free - added), label: job.installed && !job.updated || job.action === "fresh" ? "ZyperOS" : "Already on it" };
	};
	if (f.ok) {
		const n = s.copied || 0;
		end.sub = [bad.length ? plural(bad.length, "file was not copied", "files were not copied") : mig && mig.copied ? "Copied from " + window.zFrom() + " to your " + hh + " card" : n && !job.installed ? gamesN(n) + " copied to your " + hh + " card" : "Your " + hh + " card is ready", time].filter(Boolean).join(" · ");
		// (not all of it went on: not titled as though it did)
		if (bad.length && /^Files /.test(end.title)) end.title = "Some Files Were Not Copied";
		end.rows = bad; end.again = at.length > 0 && !!say.scan;
		if (mig && mig.copied) end.notes = [...(end.notes || []), window.zFrom().replace(/^t/, "T") + " was not changed. Keep it until you have checked the games and saves on the handheld."];
		end.more = !flash && !job.later;
		const yours = n || s.alreadyThere ? "Your games are in its menu." : s.audio || s.audioThere ? "SELECT opens MP4, its music and video player." : "Your files are ready to use.";
		const last = job.action === "drive" ? ["Install the update", "Open MENU > System Update, choose Install, then Restart Now."]
			: flash ? ["Play", yours]
			: ["Turn it on", job.later ? "The first start sets up the card in about a minute." : end.tally.install ? "It starts directly into ZyperOS's setup." : updated ? "The games, music and saves are kept." : yours];
		// (a game that needs a BIOS file the card has not: a box above the results, as Review's, before it's tried)
		const need = job.action === "drive" ? [] : job.biosLeft || [], stuck = need.reduce((t, x) => t + x[2], 0);
		if (need.length) end.bios = { head: plural(stuck, "game", "games") + " will not start", say: window.zBiosSay(need) };
		end.steps = [flash ? ["Eject the Flash Drive", "Before you unplug the cable"] : ["Eject the card", "Before you remove it"], flash ? ["Unplug the cable", "Then your " + hh + " can use the card again"] : ["Insert it in your " + hh, "With the handheld turned off"], last];
		return end;
	}
	// ---- it stopped before the end
	const p = say.problem || {}, names = (l) => { const a = l.map((i) => (job.picksOf ? job.picksOf(i) : (games[i] || {}).name)).filter(Boolean); return a.slice(0, 2).join(a.length === 2 ? " and " : ", ") + (a.length > 2 ? " and " + plural(a.length - 2, "more", "more") : ""); };
	const gone = s.cardRemoved, full = s.cardFull, stop = s.left || [], rest = gone || full || stop, all = games.length;
	end.sub = [all && sent ? n0(s.copied || 0) + " of " + gamesN(all) + ((s.copied || 0) === 1 ? " was copied" : " were copied") : f.cancelled ? "You stopped it" : "", time && "after " + time].filter(Boolean).join(" · ");
	if (rest.length && end.tiles.length < 6) end.tiles.push([n0(rest.length), rest.length === 1 ? "game not copied" : "games not copied", size(rest.reduce((n, i) => n + (games[i] ? games[i].bytes : 0), 0)), f.cancelled ? "" : "warn"]);
	if (full && end.card()) end.tiles.push([size(end.card().free), "free on the card", cardGB(end.card().total) + " card", ""]);
	// (the audio and video come after the games: those not reached, said with them)
	// (then what a migration takes besides: saves, settings, art)
	const migLeft = mig ? 0 : job.migItems || 0;
	const avLeft0 = Math.max(0, audio.length - (s.audio || 0) - (s.audioThere || 0) - (s.audioFailed || []).length), avSaid0 = avLeft0 ? plural(avLeft0, "audio or video file", "audio and video files") : "", migSaid = migLeft ? plural(migLeft, "save or other file", "saves and other files") : "", avSaid = [avSaid0, migSaid].filter(Boolean).join(" and "), avLeft = avLeft0 + migLeft;
	if (migLeft && end.tiles.length < 6) end.tiles.push([n0(migLeft), migLeft === 1 ? "save or other file not copied" : "saves and other files not copied", "", f.cancelled ? "" : "warn"]);
	if (avLeft0 && end.tiles.length < 6) end.tiles.push([n0(avLeft0), avLeft0 === 1 ? "audio or video file not copied" : "audio and video files not copied", size(audio.slice(audio.length - avLeft0).reduce((n, a) => n + a.after, 0)), f.cancelled ? "" : "warn"]);
	// (every game there, their covers and videos cut short)
	const bare = (s.bare || []).length, none = !rest.length && bare, avOnly = !rest.length && !bare && avLeft, bareSaid = "Every game was copied. Box art and videos were not copied for " + gamesN(bare) + ".";
	end.problem = none && (gone || f.cancelled) ? { kind: gone ? "removed" : "rest", head: gone ? "Insert the card again" : "Box art and videos are still to copy", say: bareSaid, go: say.scan || gone ? "Copy the Remaining Files" : "" }
		: avOnly && (gone || f.cancelled) ? { kind: gone ? "removed" : "rest", head: gone ? "Insert the card again" : avSaid + " still to copy", say: gone ? avSaid + " not copied." : games.length ? "Every game was copied." : "", go: "Copy the Remaining Files" }
		: gone ? { kind: "removed", head: "Insert the card again", say: (gone.length === 1 ? "1 game was not copied yet: " : gamesN(gone.length) + " were not copied yet: ") + names(gone) + "." + (avSaid ? " Also not copied: " + avSaid + "." : ""), go: avSaid ? "Copy the Remaining Files" : "Copy the Remaining Games" }
		: full && avOnly ? { kind: "full", head: avSaid + (avLeft === 1 ? " does not fit" : " do not fit"), say: "There is no room left on the card.", go: "Make Room…" }
		: full ? { kind: "full", head: gamesN(full.length) + (full.length === 1 ? " does not fit" : " do not fit"), say: "There is no room left on the card for " + names(full) + "." + (avSaid ? " Also not copied: " + avSaid + "." : ""), go: "Make Room…" }
		: f.cancelled && stop.length ? { kind: "rest", head: gamesN(stop.length) + (stop.length === 1 ? " is" : " are") + " still to copy", say: "A game cut short leaves nothing behind. Not copied: " + names(stop) + "." + (avSaid ? " Also not copied: " + avSaid + "." : ""), go: say.scan ? avSaid ? "Copy the Remaining Files" : "Copy the Remaining Games" : "" }
		: { kind: "failed", head: say.head, say: say.what, go: f.cancelled ? "" : "Try Again" };
	Object.assign(end.problem, p);
	return end;
}
