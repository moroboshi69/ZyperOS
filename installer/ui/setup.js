// The first pages as one, Setup: Handheld, Card, What to do, Games, Board and ZyperOS, a numbered step each, as the migration's cards; only
// the open one with its choices, a done one its answer on a line. A pick goes on to the next step by itself; leaving the
// page is always the footer's button. New Install's erase is its last step,
// never a window over the steps, with the app's own checkbox: a second click on Next can't erase a card.
// The app's own steps are kept: state.step is the open one, so every check it makes is made.
(() => {
	document.body.classList.add("su");
	const SU = ["device", "card", "action", "setup", "board", "source"], Z = window.zMig, main = $("main");
	const still = () => matchMedia("(prefers-reduced-motion: reduce)").matches;
	const sec = (s) => document.querySelector(`.step[data-step="${s}"]`);
	const ASK = { device: "Choose your handheld", card: "Choose your card", action: "Choose what to do", setup: "Add games now or later", board: "Choose the board", source: "Choose your ZyperOS" };
	const cardStep = sec("card"), mig = document.querySelector(".imp-mig");
	mig.classList.remove("imp-mig-foot"); 
	// the only way into a migration, so a panel with the two cards in it; What to do's tile is gone
	mig.querySelector("#imp-mig-l").replaceChildren(h("b", { text: "I'm migrating from another operating system" }), h("small", { text: "Copies games, saves, and settings to ZyperOS" }));
	mig.prepend(h("span", { class: "su-mig-p", "aria-hidden": "true" }, Z.sdPic("NextUI"), h("span", { class: "su-mig-a" }), Z.sdPic("ZyperOS")));
	{ const t = document.querySelector('#add-pane .tile[data-value="import"]'); if (t) t.remove(); }
	const li = (k, cls, ...kids) => h("li", { class: "wf-step wf-off " + (cls || ""), "data-su": k }, h("div", { class: "wf-w" }, ...kids));
	const X = SU.map((k) => {
		const x = { k, n: h("span", { class: "wf-n" }), t: h("span", { class: "wf-t", text: ASK[k] }), a: h("span", { class: "wf-a" }), in: h("div", { class: "wf-in" }), ch: h("span", { class: "wf-ch", text: "Change" }) };
		x.head = h("button", { type: "button", class: "wf-head", "data-su-go": k }, x.n, x.t, x.a, x.ch);
		x.in.append(sec(k)); x.li = li(k, "", x.head, h("div", { class: "wf-body" }, x.in)); x.body = x.li.querySelector(".wf-body");
		return x;
	}), G = (k) => X.find((x) => x.k === k);
	const migLi = li("mig", "su-mig", mig);
	const ol = h("ol", { class: "wf", id: "su" }, X[0].li, migLi, ...X.slice(1).map((x) => x.li)), after = h("div", { id: "su-after" });
	ol.style.setProperty("--spring", REF_SPRING);
	const er = { k: "erase", n: h("span", { class: "wf-n" }), t: h("span", { class: "wf-t", text: "Erase and install" }), a: h("span", { class: "wf-a" }), in: h("div", { class: "wf-in" }), ch: h("span", { class: "wf-ch" }) };
	er.head = h("button", { type: "button", class: "wf-head", disabled: true }, er.n, er.t, er.a, er.ch); er.li = li("erase", "", er.head, h("div", { class: "wf-body" }, er.in)); er.body = er.li.querySelector(".wf-body"); ol.append(er.li);
	const page = h("div", { id: "su-page" }, ol, after); main.querySelector(".head").after(page);

	// ---- the handheld: nine in a 3x3 grid; the one clicked large, the others a strip under it, and the footer's button goes on
	//

	// ---- the cards: small buttons with the card's picture, as the migration's; one with a lot to say,
	// a ZyperOS card's systems and sizes, twice as wide. Which it is is known before its sizes are read, so none grows
	const rc = renderCards; let migWas = null;
	renderCards = function () {
		const list = $("cards"), is = JSON.stringify([Z.newCard(), state.cards.map((c) => Z.osOf(c))]); if (is !== migWas) { migWas = is; list.dataset.key = ""; } // (its system, once read)
		rc();
		const many = state.cards.filter((c) => !cardLeftOut(c)).length > 1;
		for (const b of list.children) {
			const c = state.cards.find((x) => x.id === b.dataset.id); if (!c || b.classList.contains("su-card")) continue;
			const t = b.querySelector(".text"), name = b.querySelector(".text > b"), what = b.querySelector(".card-what"), os = c.device ? "ZyperOS" : Z.osOf(c), hh = c.device ? DEVICE[c.device] || "" : "";
			b.classList.add("su-card"); b.classList.toggle("wide", !!(c.device && c.volume && c.free_bytes != null && c.size_bytes));
			b.querySelector(".sd").replaceWith(h("span", { class: "su-card-pic", "aria-hidden": "true" }, Z.sdPic(os || "SD", "", hh && Z.shortOf(hh))));
			name.replaceChildren(h("span", { class: "card-name", text: c.flash_drive ? cardName(c) : os ? os + " card" : c.name || "SD card" }));
			// (which reader it's in only where there's another card to tell it from)
			const said = [hh && hh + (c.version ? " · " + c.version : ""), [(os || c.flash_drive) && c.name !== hh && c.name, Z.printedSize(c.size_bytes)].filter(Boolean).join(" · "), many && c.reader !== c.name && c.reader].filter(Boolean);
			name.after(...said.map((x) => h("span", { class: "card-id", text: x })));
			if (os && !c.device && what.textContent.startsWith("No ZyperOS")) what.textContent = contents(c).join(" · ");
			if (!what.textContent) what.remove();
			b.querySelector(".value").remove();
		}
	};

	// ---- which steps have been answered
	const seen = new Set(); let srcUp = false, srcWas = null, was = "", first = true;
	const inSetup = (s) => SU.includes(s);
	const setupOf = () => { const f = flow(selected()), l = []; for (const s of f) { if (!inSetup(s)) break; l.push(s); } return l; };
	const mine = () => gamesFirst() && !Z.M.picked;
	// (Review straight after Setup is a window over it: New Install, an update with no files)
	const revStep = () => { const f = flow(selected()), i = f.indexOf("review"); return state.step === "review" && i > 0 && inSetup(f[i - 1]); };
	const shown = () => state.screen === "main" && (inSetup(state.step) || revStep());
	const okd = (s) => s === "action" ? !!state.action && state.actionByHand : seen.has(s);
	const wrong = (s) => {
		// (the erase, not confirmed yet, is its own step's to say)
		const e = state.eraseFor; state.eraseFor = eraseKey(selected());
		try { const p = problem(s, selected()); return p && !(s === "source" && p.wait) ? p : null; } finally { state.eraseFor = e; }
	};
	// the erase's step is open: with games now on the ZyperOS step's page, its version settled; with none, on Review's
	const atErase = () => !Z.M.picked && !state.install && !!selected() && (revStep() || state.step === "source" && mine() && !srcUp && !wrong("source"));
	// on from a step just answered: to the first one after it not answered yet, or that no longer holds
	function on(from) {
		if (!shown()) return render();
		if (wrong(from)) return render();
		seen.add(from);
		const l = setupOf(), i = l.indexOf(from), next = l.slice(i + 1).find((s) => s === "source" ? wrong(s) : !okd(s) || wrong(s)) || (l.includes("source") ? !wrong("source") && flow(selected())[l.length] === "review" ? "review" : "source" : null);
		if (!next || next === from) return render();
		sfx("next"); go(next);
	}
	const go1 = go;
	go = (s) => {
		if (state.screen === "main" && inSetup(state.step)) { const f = flow(selected()), i = f.indexOf(s); if (i > f.indexOf(state.step)) for (const x of f.slice(0, i)) if (inSetup(x)) seen.add(x); if (i > f.indexOf("action") && state.action) state.actionByHand = true; }
		srcUp = s === "source" && state.step === "review";
		return go1(s);
	};
	const later = (fn) => setTimeout(fn, 0);
	document.addEventListener("click", (e) => {
		const t = e.target, hd = t.closest("[data-su-go]");
		if (hd) { if (hd.disabled) return; sfx("tap"); const k = hd.dataset.suGo; if (k === "source" && state.step === "source") { srcUp = !srcUp; return render(); } go(k); if (k === "source") { srcUp = true; render(); } return; }
		if (!shown() || Z.M.picked && state.step !== "device") return;
		if (state.step === "card" && t.closest("#cards [data-id], #card-ask button")) return later(() => { if (state.step === "card" && selected()) on("card"); });
		if (state.step === "action" && t.closest('[data-group="action"] [data-value]')) return later(() => { if (state.step === "action" && state.action) on("action"); });
		if (state.step === "setup" && t.closest('[data-group="setup"] [data-value]')) return later(() => on("setup"));
		if (state.step === "board" && t.closest("#boards [data-value]")) return later(() => on("board"));
		if (state.step === "source" && t.closest('[data-value="release"]')) { srcUp = false; return later(() => on("source")); }
	}, true); // (before the app's own handlers: they draw the list anew, and what was clicked is gone from the page)
	// (its version open to change: the footer's button settles it, and never erases from there)
	addEventListener("click", (e) => {
		if (!e.target.closest || !e.target.closest("#next") || !shown() || state.step !== "source" || !srcUp || !mine() || state.install) return;
		e.stopPropagation(); e.preventDefault(); if ($("next").disabled) return;
		sfx("next"); srcUp = false; render();
	}, true);

	// ---- the last step: what's erased. The steps above it say the card, the version and the games
	function eraseDraw() {
		const c = selected(), fresh = state.action === "fresh", left = $("review-left"), warn = left && !left.hidden ? left.textContent.trim() : "", on = state.eraseFor === eraseKey(c), key = JSON.stringify([c, fresh, warn, on, state.verifyData]);
		er.t.textContent = fresh ? "Erase and install" : "Review"; if (er.key === key) return; er.key = key;
		const has = contents(c), and = (l) => l.length > 1 ? l.slice(0, -1).join(", ") + " and " + l[l.length - 1] : l[0], f = document.activeElement && document.activeElement.id;
		const os = c.device ? "ZyperOS" : Z.osOf(c), name = (os ? "the " + os + " card" : c.name || "the SD card") + " (" + Z.printedSize(c.size_bytes) + ")";
		const box = (id, v, text, fn) => { const i = h("input", { type: "checkbox", id }); i.checked = v; i.addEventListener("change", () => { fn(i.checked); render(); }); return h("label", { class: "check" }, i, h("span", { text })); };
		er.in.replaceChildren(...[fresh ? h("div", { class: "imp-rev-erase su-erase" }, h("img", { src: "zyper/head-worried.svg", alt: "", width: 48, height: 48 }), h("div", {}, h("p", { text: "Erases everything on " + name + (has.length ? ", including " + and(has) : "") + "." }),
				box("su-erase", on, "Erase this card", (v) => { state.eraseFor = v ? eraseKey(selected()) : null; }))) : null,
			warn ? h("p", { class: "imp-rev-note", text: warn }) : null, fresh ? box("su-verify", !!state.verifyData, "Verify data after writing", (v) => { state.verifyData = v; }) : null,
			h("p", { class: "sa-note", text: (fresh ? "Once started, these steps can't be changed. " : "") + "Your computer may ask for your password." })].filter(Boolean));
		if (f && $(f)) $(f).focus({ preventScroll: true });
	}

	// ---- a done step's answer
	const ACT = { fresh: "New Install", update: "Update", games: "Add games and files", drive: "Update over Flash Drive" };
	function said(k) {
		const c = selected();
		if (k === "device") return DEVICE[state.device] || "";
		if (k === "card") return c ? [c.device ? "ZyperOS" : "", cardName(c), size(c.size_bytes)].filter((x, i, l) => x && l.findIndex((y) => y.toLowerCase() === x.toLowerCase()) === i).join(" · ") : "";
		if (k === "action") return ACT[state.action] || "";
		if (k === "setup") return state.setup === "now" ? "Games now" : "Games later";
		if (k === "board") { const b = sec("board").querySelector('[data-value][aria-checked="true"], [data-value].on'); return b ? b.dataset.tip || (b.querySelector("b") || b).textContent.trim() : ""; }
		return state.source === "file" ? state.image ? state.image.name : "" : state.release ? "Latest release " + state.release : "Latest release";
	}
	const mini = (k) => {
		if (k === "device") { const p = document.querySelector(`.pick[data-value="${state.device}"] .pick-poster`); return p && p.src ? h("img", { class: "su-mini", src: p.src, alt: "" }) : null; }
		if (k === "card") { const c = selected(); return h("span", { class: "wf-mini" + (c && c.device ? " zy" : " any") }); }
		return null;
	};
	function draw() {
		const open = shown(), M = Z.M;
		document.body.classList.toggle("su-on", open); page.hidden = !open && !(cardStep.parentElement === after && !cardStep.hidden);
		if (state.image !== srcWas) { srcWas = state.image; if (state.source === "file" && state.image) srcUp = false; }
		mig.classList.remove("off");
		// a migration's cards are steps of their own, right under the handheld
		const own = Z.newCard(), at = own ? after : G("card").in;
		if (cardStep.parentElement !== at) { at.append(cardStep); if (open && !still()) cardStep.animate([{ opacity: 0, transform: "translateY(10px)" }, { opacity: 1, transform: "none" }], { duration: 420, easing: "ease-out" }); }
		if (!open) { was = ""; return; }
		const l = setupOf(), last = atErase(), cur = last ? "erase" : state.step === "source" && !srcUp && !wrong("source") ? null : state.step, i = cur && !last ? l.indexOf(cur) : l.length;
		const start = !state.device || (state.step === "device" && !seen.has("device"));
		let n = 0;
		for (const x of X) {
			const idx = l.indexOf(x.k), act = l.indexOf("action"), known = act < 0 || okd("action") && seen.has("card");
			const has = idx >= 0 && !(own && x.k === "card") && (x.k === "device" || !start && (idx <= i || x.k === "card" || x.k === "action" || known)), isOn = has && x.k === cur, done = has && !isOn && (x.k === "source" ? !wrong("source") && l.slice(0, idx).every((s) => okd(s)) : idx < i || okd(x.k)) && !!said(x.k);
			const can = has && !isOn && (idx < i || done);
			if (has) { const t = String(++n); if (x.n.textContent !== t) x.n.textContent = t; }
			x.li.classList.toggle("wf-off", !has); x.li.inert = !has; x.li.classList.toggle("on", isOn); x.li.classList.toggle("done", done); x.li.classList.toggle("can", can);
			x.head.disabled = !can; x.head.setAttribute("aria-expanded", String(isOn)); x.body.inert = !isOn; if (isOn) x.head.setAttribute("aria-current", "step"); else x.head.removeAttribute("aria-current");
			const t = isOn && x.k === "device" ? $("step-sub").hidden || state.device && $("step-sub").textContent.startsWith("Last time") ? "" : $("step-sub").textContent : done ? said(x.k) : "", key = t + isOn + (done ? state.device + state.cardId : "");
			if (x.key !== key) { x.key = key; const m = done && !isOn ? mini(x.k) : null; x.a.classList.toggle("su-hint", isOn); x.a.replaceChildren(...(t ? [m, h("span", { text: t })].filter(Boolean) : [])); }
		}
		// (dim until it's its turn, with the steps after What to do)
		const erHas = !start && !M.picked && !own && state.action === "fresh" && okd("action") && seen.has("card") || last; er.li.classList.toggle("wf-off", !erHas); er.li.inert = !erHas; er.li.classList.toggle("on", last); er.body.inert = !last;
		if (erHas) { const t = String(++n); if (er.n.textContent !== t) er.n.textContent = t; if (selected()) eraseDraw(); }
		// (the switch is about which card, so it's there while the card is chosen; one place whether it's on or off)
		const sw = state.step === "card" && !M.later && !Z.bg(); migLi.classList.toggle("wf-off", !sw); migLi.inert = !sw;
		ol.classList.toggle("su-own", own);
		const key = cur + "|" + own; if (was !== key) { const flip = cur === "card" && /^card\|/.test(was || ""); was = key; if (flip) return; // (the switch, clicked: the page stays put)
		 if (first) { first = false; main.scrollTop = 0; } else if (!own) see(cur); }
	}
	// the open step in view: as little scrolling as shows all of its choices, on a spring with no overshoot
	let run = 0;
	function see(k) {
		const id = run = performance.now(), end = id + 1000; let v = 0, y = main.scrollTop, t0 = id;
		const f = (now) => {
			if (run !== id || !shown()) return;
			const x = k === "erase" ? er : k ? G(k) : null, a = main.getBoundingClientRect(); let want = 0;
			if (x) {
				let top = x.li.getBoundingClientRect().top; for (const s of X) { if (s === x) break; top -= s.li.classList.contains("on") ? 0 : s.body.getBoundingClientRect().height; }
				const low = top + x.head.offsetHeight + x.in.scrollHeight + 8; // (one too long for the window: from the step before it, so what was chosen, and the switch, stay in view)
				const pv = X.slice(0, x === er ? X.length : X.indexOf(x)).filter((s) => !s.li.classList.contains("wf-off")).pop(), up = pv ? top - pv.head.offsetHeight - (x.k === "card" ? migLi.offsetHeight : 0) - 24 : top;
				want = Math.max(0, Math.min(low - (a.bottom - 30), up - a.top - 10) + main.scrollTop);
			}
			if (Math.abs(main.scrollTop - y) > 1.5) { y = main.scrollTop; v = 0; }
			const dt = Math.min(20, Math.max(1, now - t0)) / 1000, w = 15; t0 = now; v += (w * w * (want - y) - 2 * w * v) * dt; y += v * dt;
			if (still() || Math.abs(want - y) < 1 && Math.abs(v) < 20) { y = want; v = 0; }
			main.scrollTop = y; if (now < end) requestAnimationFrame(f);
		};
		requestAnimationFrame(f);
	}
	for (const ev of ["wheel", "touchstart", "pointerdown"]) main.addEventListener(ev, () => { run = 0; }, { passive: true });
	const r0 = render; let deep = false;
	render = (...a) => {
		const r = r0(...a);
		if (deep) return r;
		deep = true;
		try {
			const nx = $("next");
			if (shown() && state.step === "source" && mine() && !state.install && srcUp) { footLabel(nx, "Next", 1); nx.classList.remove("erase", "dl"); nx.style.removeProperty("--fill"); nx.disabled = !!wrong("source"); if ($("note").classList.contains("warn") && !nx.disabled) { $("note").textContent = ""; $("note").classList.remove("warn"); } }
			draw();
		} finally { deep = false; }
		return r;
	};
	// (Back goes a step up; the first has none)
	render();
})();
