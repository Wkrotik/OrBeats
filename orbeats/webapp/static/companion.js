const $ = (id) => document.getElementById(id);
const escapeHTML = (v) =>
	String(v ?? "").replace(
		/[&<>"']/g,
		(c) =>
			({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[
				c
			],
	);
const state = {
	page: 0,
	maps: [],
	archiveChecks: new Map(),
	songs: [],
	selectedSongs: new Set(),
	editingSelection: false,
	removing: false,
	libraryLoading: false,
	libraryReady: false,
	confirming: false,
	busy: false,
	jobId: null,
	lineIndex: 0,
	rawLog: "",
	logFollowing: true,
	logRunning: false,
	queue: { pending: [], history: [], active: null, paused: true },
	queueError: "",
	adding: new Set(),
	selected: null,
};
const duration = (s) =>
	Number.isFinite(Number(s))
		? `${Math.floor(Number(s) / 60)}:${String(Math.floor(Number(s) % 60)).padStart(2, "0")}`
		: "—";
const number = (n) =>
	n !== null && n !== undefined && n !== "" && typeof n !== "boolean" && Number.isFinite(Number(n)) ? Number(n).toLocaleString() : "—";
function mediaURL(value) {
	try {
		const u = new URL(value);
		return u.protocol === "https:" &&
			(u.hostname === "beatsaver.com" || u.hostname.endsWith(".beatsaver.com"))
			? u.href
			: null;
	} catch {
		return null;
	}
}
function imageURL(value) {
	return mediaURL(value) || "/static/map-placeholder.svg";
}
const previewAudio = new Audio();
previewAudio.preload = "none";
function artwork(title, cover, preview) {
	return `<button class="art-button" type="button" data-preview="${escapeHTML(preview || "")}" data-title="${escapeHTML(title)}" aria-label="${preview ? "Play preview of" : "No preview available for"} ${escapeHTML(title)}" aria-pressed="false" ${preview ? "" : "disabled"}><img class="art" src="${escapeHTML(cover)}" alt="${escapeHTML(title)} cover" loading="lazy" referrerpolicy="no-referrer">${preview ? '<span class="preview-icon" aria-hidden="true">▶</span>' : ""}</button>`;
}
function installedArtwork(title, id) {
	return `<img class="art installed-art" src="/api/orbis/library/${encodeURIComponent(id)}/cover" alt="${escapeHTML(title)} cover" loading="lazy">`;
}
function updatePreviewButtons() {
	for (const button of document.querySelectorAll("[data-preview]")) {
		if (!button.dataset.preview) continue;
		const playing = !previewAudio.paused && new URL(button.dataset.preview, location.href).href === previewAudio.src;
		button.setAttribute("aria-pressed", String(playing));
		button.setAttribute("aria-label", `${playing ? "Stop" : "Play"} preview of ${button.dataset.title}`);
		button.querySelector(".preview-icon").textContent = playing ? "Ⅱ" : "▶";
	}
}
for (const name of ["play", "pause", "ended"]) previewAudio.addEventListener(name, updatePreviewButtons);
async function togglePreview(button) {
	const src = new URL(button.dataset.preview, location.href).href;
	if (!previewAudio.paused && previewAudio.src === src) {
		previewAudio.pause();
		previewAudio.currentTime = 0;
		return;
	}
	previewAudio.pause();
	previewAudio.src = src;
	try {
		await previewAudio.play();
	} catch (e) {
		if (e.name !== "AbortError") notify("Preview unavailable. Check your connection and try again.");
	}
	updatePreviewButtons();
}
function relativeDate(value, now = Date.now()) {
	const t = Date.parse(value);
	if (!Number.isFinite(t)) return "Unknown upload date";
	const days = Math.max(0, Math.floor((now - t) / 86400000));
	if (days === 0) return "Today";
	if (days === 1) return "Yesterday";
	const [count, unit] = days < 7 ? [days, "day"] : days < 30 ? [Math.floor(days / 7), "week"] : days < 365 ? [Math.max(1, Math.floor(days / 30.4375)), "month"] : [Math.max(1, Math.floor(days / 365.25)), "year"];
	return `${count} ${unit}${count === 1 ? "" : "s"} ago`;
}
function positionNotice() {
	const notice = $("notice");
	if (notice.hidden) return;
	// Outside a modal, even a top-layer popover is inert. Keep the toast
	// within the frontmost modal's subtree so its close button remains usable.
	const host = [...document.querySelectorAll("dialog[open]")].filter(d => d.matches(":modal")).at(-1) || document.body;
	if (notice.parentElement !== host) {
		if (typeof notice.hidePopover === "function" && notice.matches(":popover-open")) notice.hidePopover();
		host.append(notice);
	}
	if (typeof notice.showPopover === "function" && !notice.matches(":popover-open")) notice.showPopover();
}
function notify(text) {
	$("notice").hidden = false;
	$("notice-message").textContent = text;
	positionNotice();
}
new MutationObserver((records) => {
	if (records.some(record => record.target instanceof HTMLDialogElement)) positionNotice();
}).observe(document.body, {subtree: true, attributes: true, attributeFilter: ["open"]});
$("dismiss-notice").onclick = () => {
	const notice = $("notice");
	if (typeof notice.hidePopover === "function" && notice.matches(":popover-open")) notice.hidePopover();
	notice.hidden = true;
	$("notice-message").textContent = "";
};
// Other browsers and plain-HTTP phone sessions have no asynchronous clipboard.
async function copyText(text) {
	if (navigator.clipboard) return navigator.clipboard.writeText(text);
	const area = document.createElement("textarea");
	area.value = text;
	area.className = "sr-only";
	([...document.querySelectorAll("dialog[open]")].at(-1) || document.body).append(area);
	area.select();
	const copied = document.execCommand("copy");
	area.remove();
	if (!copied) throw Error("Copying is not available in this browser.");
}
function confirmAction(title, message, action, {items = [], question = ""} = {}) {
	const dialog = $("confirm-action");
	// close is queued by the browser. Do not reopen before its previous close
	// event resolves, or a cancelled prompt can inherit the next returnValue.
	if (state.confirming || dialog.open) return Promise.resolve(false);
	state.confirming = true;
	$("confirm-title").textContent = title;
	$("confirm-message").textContent = message;
	$("confirm-accept").textContent = action;
	$("confirm-list").hidden = !items.length;
	$("confirm-list").replaceChildren(...items.map(text => Object.assign(document.createElement("li"), {textContent: text})));
	$("confirm-question").hidden = !question;
	$("confirm-question").textContent = question;
	dialog.returnValue = "";
	return new Promise((resolve) => {
		const closed = () => {
			const accepted = dialog.returnValue === "confirm";
			state.confirming = false;
			resolve(accepted);
		};
		dialog.addEventListener("close", closed, { once: true });
		try { dialog.showModal(); }
		catch {
			dialog.removeEventListener("close", closed);
			state.confirming = false;
			resolve(false);
		}
	});
}
async function api(path, options = {}) {
	const r = await fetch(path, {
		...options,
		headers: {
			...(options.body ? { "Content-Type": "application/json" } : {}),
			...options.headers,
		},
	});
	let data;
	try {
		data = await r.json();
	} catch {
		throw Error(`Server returned ${r.status}`);
	}
	if (r.status === 401) location.replace("/"); // This phone was signed out: show the pairing page.
	if (!r.ok)
		throw Error(
			typeof data.detail === "string"
				? data.detail
				: JSON.stringify(data.detail || data),
		);
	return data;
}
function safely(action) {
	return async (event) => {
		try {
			await action(event);
		} catch (e) {
			notify(e.message);
		}
	};
}
function setTab(name) {
	previewAudio.pause();
	for (const e of document.querySelectorAll(".page")) e.hidden = e.id !== name;
	for (const b of document.querySelectorAll("nav button")) {
		if (b.dataset.tab === name) b.setAttribute("aria-current", "page");
		else b.removeAttribute("aria-current");
	}
	location.hash = name;
	if (name === "library" && !state.songs.length)
		loadLibrary().catch((e) => notify(e.message));
}
function themeColour() {
	document.querySelector('meta[name="theme-color"]').content = document.documentElement.dataset.theme === "dark" ? "#101714" : "#f5f5f1";
}
function theme() {
	const current = document.documentElement.dataset.theme;
	document.documentElement.dataset.theme =
		current === "dark" ? "light" : "dark";
	themeColour();
	try {
		localStorage.setItem("orbis-theme", document.documentElement.dataset.theme);
	} catch {}
}
function diffBadges(diffs) {
 const values = new Map();
 for (const d of diffs) if (typeof d?.difficulty === "string") values.set(`${d.characteristic || "Standard"}/${d.difficulty}`,d);
 return [...values.values()].map(d => `<span class="badge diff-${escapeHTML(d.difficulty)}">${escapeHTML((d.characteristic && d.characteristic !== "Standard" ? d.characteristic + " " : "") + d.difficulty.replace("ExpertPlus", "Expert+"))}</span>`).join("");
}
function installedCharts(s) {
 const labels=["Easy","Normal","Hard","Expert","ExpertPlus"];
 return [["Standard",s], ...Object.entries(s.modes || {})].flatMap(([mode,entry]) => labels.flatMap((name,i) => entry.mask & (1 << i) ? [{characteristic:mode,difficulty:name,stats:entry.stats[i]}] : []));
}
function mapData(map) {
	const meta = map.metadata || {},
		v = map.versions?.[0] || {},
		stats = map.stats || {};
	return {
		meta,
		v,
		stats,
		title: meta.songName || map.name || "Untitled map",
		artist: meta.songAuthorName || "Unknown artist",
		mapper: meta.levelAuthorName || map.uploader?.name || "Unknown mapper",
		diffs: v.diffs || [],
	};
}
// These flags can reveal problems, not prove that an archive will convert. The archive check
// before queueing decides; keep these hints aligned with tools/additive_adapt.py.
function compatibility(map) {
	const diffs = map.versions?.[0]?.diffs;
	const checked = state.archiveChecks.get(map.versions?.[0]?.hash);
	if (checked?.blockers.length) return {status: "unsupported", label: "Not compatible", reason: checked.blockers.join("; ")};
	if (checked?.changes?.length) return {status: "changes", label: "Installs with changes", reason: checked.changes.join("; ")};
	if (checked) return {status: "likely", label: "Converts 1:1", reason: "This exact version was converted without changes. The final song bundle is still verified while installing."};
	if (!Array.isArray(diffs) || !diffs.length) return {status: "unknown", label: "Needs validation", reason: "Chart metadata is missing. The archive will be validated before installation."};
	const blocked = new Set(), cosmetic = new Set();
	let incomplete = false, playable = 0;
	const gameplayMods = {ne: "Noodle Extensions", me: "Mapping Extensions"}, visualMods = {chroma: "Chroma", cinema: "Cinema"};
	for (const d of diffs) {
		if (!d || typeof d !== "object") { incomplete = true; continue; }
		const problems = [];
		if (d.characteristic && !["Standard", "OneSaber", "NoArrows", "90Degree", "360Degree"].includes(d.characteristic)) problems.push(`${d.characteristic} charts are not available on PS4`);
		if (!d.characteristic || !["Easy", "Normal", "Hard", "Expert", "ExpertPlus"].includes(d.difficulty)) incomplete = true;
		for (const [key, label] of Object.entries(gameplayMods)) {
			if (d[key] === true) problems.push(`${label} charts need that mod to be playable`);
			else if (d[key] !== false) incomplete = true;
		}
		if (Array.isArray(d.requirements) && d.requirements.some(name => !Object.values(visualMods).includes(name))) problems.push("Some charts require other mods");
		if (problems.length) { problems.forEach(text => blocked.add(text)); continue; }
		playable++;
		for (const [key, label] of Object.entries(visualMods)) {
			if (d[key] === true) cosmetic.add(key === "chroma" ? "Chroma lights would be redrawn with PS4 colours where possible, and other Chroma effects removed" : `${label} effects would be removed`);
			else if (d[key] !== false) incomplete = true;
		}
	}
	if (blocked.size && !playable) return {status: "unsupported", label: "Not compatible", reason: [...blocked].join("; ") + ". No chart of this map can be played without mods."};
	if (blocked.size || cosmetic.size) return {status: "changes", label: "Installs with changes", reason: [...[...blocked].map(text => text + " and would be left out"), ...cosmetic].join("; ") + ". You see the exact list before anything is queued."};
	return incomplete ? {status: "unknown", label: "Needs validation", reason: "Some compatibility flags are missing. The archive will be validated before installation."} : {status: "likely", label: "No known blockers", reason: "Metadata check only, not a compatibility guarantee. The downloaded archive is checked before it is queued."};
}
function compatibilityBadge(map) {
	const c = compatibility(map), icon = {unsupported: "✕", likely: "✓", changes: "±"}[c.status] || "?";
	return `<span class="compatibility compatibility-${c.status}" title="${escapeHTML(c.reason)}">${icon} ${c.label}</span>`;
}
function votes(stats) {
	return [stats.upvotes, stats.downvotes].every(n => Number.isSafeInteger(n) && n >= 0) && Number.isSafeInteger(stats.upvotes + stats.downvotes) ? stats.upvotes + stats.downvotes : null;
}
function rating(stats) {
	const count = votes(stats);
	const score = Number.isFinite(stats.score) && stats.score >= 0 && stats.score <= 1 && count !== 0 ? `${Math.round(stats.score * 100)}%` : "—";
	return `<span class="rating" title="BeatSaver score · total up/down votes">♡ ${score} · ${count === null ? "— votes" : `${number(count)} ${count === 1 ? "vote" : "votes"}`}</span>`;
}
function card(map, index) {
	const { meta, v, stats, title, artist, mapper, diffs } = mapData(map);
	const c = compatibility(map);
	return `<article class="card">${artwork(title, imageURL(v.coverURL), mediaURL(v.previewURL))}<h3 title="${escapeHTML(title)}">${escapeHTML(title)}</h3><p class="artist">${escapeHTML(artist)}</p><p class="mapper">Mapped by ${escapeHTML(mapper)}</p><div class="meta"><span>◷ ${duration(meta.duration)}</span><span>♫ ${number(meta.bpm)} BPM</span>${rating(stats)}</div><div class="diffs">${diffBadges(diffs)}</div>${compatibilityBadge(map)}<div class="meta"><span title="${escapeHTML(map.uploaded || v.createdAt || "Upload time unavailable")}">${relativeDate(map.uploaded || v.createdAt)}</span></div><div class="card-bottom"><button data-detail="${index}">View details</button><button class="primary" data-install="${escapeHTML(map.id)}" data-unsupported="${c.status === "unsupported"}" title="${escapeHTML(c.reason)}">Add to queue ＋</button></div></article>`;
}
async function search(reset = true) {
	if (reset) state.page = 0;
	$("results").innerHTML = '<div class="empty">Finding your next beat…</div>';
	const q = $("query").value.trim(),
		match = q.match(
			/^(?:https:\/\/beatsaver.com\/maps\/)?([0-9a-f]{1,12})\/?$/i,
		);
	let maps;
	if (match) {
		maps = [await api("/api/orbis/map/" + match[1])];
	} else {
		const p = new URLSearchParams({
			q,
			sort: $("sort").value,
			period: $("period").value,
			page: state.page,
		});
		const r = await api("/api/orbis/search?" + p);
		maps = r.docs || [];
	}
	state.maps = maps;
	renderDiscovery();
}
function renderDiscovery() {
	const maps = state.maps;
	let hidden = 0;
	const cards = maps.map((map, index) => {
		if ($("hide-incompatible").checked && compatibility(map).status === "unsupported") {
			hidden++;
			return "";
		}
		return card(map, index);
	}).join("");
	$("results").innerHTML = cards || `<div class="empty">${maps.length ? "No maps shown. Try another page or turn off the incompatibility filter." : "No maps found. Try another search."}</div>`;
	$("compatibility-summary").textContent = hidden ? `${hidden} ${hidden === 1 ? "map" : "maps"} hidden on this page because no chart can be played without mods.` : "";
	$("page-number").textContent = "Page " + (state.page + 1);
	$("previous").disabled = state.page === 0;
	$("next").disabled = maps.length < 20;
	updateQueueButtons();
}
async function checkArchive(key, hash = null) {
	const known = hash && state.archiveChecks.get(hash);
	if (known) return known;
	const result = await api(`/api/orbis/map/${encodeURIComponent(key)}/check`, {method: "POST"});
	if (hash && result.hash !== hash) throw Error("The map was updated. Search again before checking this version.");
	state.archiveChecks.set(result.hash, result);
	renderDiscovery();
	return result;
}
function showDetails(index, installedId = null) {
	const map = state.maps[index];
	if (!map) return;
	const { meta, v, stats, title, artist, mapper, diffs } = mapData(map);
	state.selected = map;
	const bool = (v) => (v ? "Yes" : "No");
	const c = compatibility(map);
	$("detail-content").innerHTML =
		`<div class="detail-top">${installedId ? installedArtwork(title, installedId) : artwork(title, imageURL(v.coverURL), mediaURL(v.previewURL))}<div><span class="eyebrow">BEATSAVER ${escapeHTML(map.id)}</span><h2>${escapeHTML(title)}</h2><p>${escapeHTML(artist)}<br>Mapped by ${escapeHTML(mapper)}</p><div class="diffs">${diffBadges(diffs)}</div>${installedId ? `<button class="danger" data-remove="${escapeHTML(installedId)}">Remove from PS4</button>` : `<button class="primary" data-install="${escapeHTML(map.id)}" data-unsupported="${c.status === "unsupported"}" title="${escapeHTML(c.reason)}">Add to queue ＋</button>`}</div></div><div class="stats"><div><strong>${duration(meta.duration)}</strong><small>DURATION</small></div><div><strong>${number(meta.bpm)}</strong><small>BPM</small></div><div>${rating(stats)}<small>BEATSAVER SCORE</small></div><div><strong>${number(stats.upvotes)} / ${number(stats.downvotes)}</strong><small>UP / DOWN VOTES</small></div></div>${map.orbeatsChanges?.length ? `<h3>Changed when it was installed</h3><ul class="change-list">${map.orbeatsChanges.map(text => `<li>${escapeHTML(text)}</li>`).join("")}</ul>` : installedId ? "" : `<p>${compatibilityBadge(map)}</p><p class="hint">${escapeHTML(c.reason)}</p>`}<button type="button" id="check-map">Check this map (downloads archive)</button><p id="map-check-result" class="hint" aria-live="polite">${escapeHTML(state.archiveChecks.get(v.hash)?.message || "Runs the same conversion as an installation, without contacting your PS4 or installing anything.")}</p><p title="${escapeHTML(map.uploaded || v.createdAt || "")}">Uploaded ${escapeHTML(relativeDate(map.uploaded || v.createdAt))}<br>Curated: ${bool(map.curatedAt)} · Ranked: ${bool(map.ranked || map.blRanked)} · Tags: ${escapeHTML((map.tags || []).join(", "))}</p><p class="description">${escapeHTML(map.description || "No mapper description supplied.")}</p><div class="table-wrap"><table><thead><tr><th>Chart</th><th>Notes / bombs / walls</th><th>NPS</th><th>NJS</th><th>Stars</th><th>Requirements</th></tr></thead><tbody>${diffs.map((d) => `<tr><td>${escapeHTML(d.characteristic)} ${escapeHTML(d.difficulty)}</td><td>${number(d.notes)} / ${number(d.bombs)} / ${number(d.obstacles)}</td><td>${number(d.nps)}</td><td>${number(d.njs)}</td><td>${number(d.stars || d.blStars)}</td><td>${escapeHTML([d.ne && "Noodle Extensions", d.me && "Mapping Extensions", d.chroma && "Chroma", d.cinema && "Cinema"].filter(Boolean).join(", ") || "Vanilla")}</td></tr>`).join("")}</tbody></table></div><p class="hint">Notes, arcs, chains, walls, lighting and jump speeds from map formats 2, 3 and 4 are converted 1:1 for Standard, One Saber, No Arrows, 90° and 360° charts. Anything that cannot be converted is listed for your approval first.</p><details><summary>Complete BeatSaver API data</summary><pre>${escapeHTML(JSON.stringify(map, null, 2))}</pre></details><p><a href="https://beatsaver.com/maps/${escapeHTML(map.id)}" target="_blank" rel="noopener noreferrer">Open on BeatSaver ↗</a></p>`;
	updateQueueButtons();
	$("check-map").onclick = safely(async () => {
		const button = $("check-map");
		button.disabled = true;
		$("map-check-result").textContent = "Downloading and converting the exact archive…";
		try {
			const result = await checkArchive(map.id, v.hash);
			if (state.selected !== map || !button.isConnected) return;
			$("map-check-result").textContent = result.blockers.length ? result.blockers.join("; ") : result.changes?.length ? "Can be installed with these changes: " + result.changes.join("; ") : [result.message, ...(result.notices || [])].join(" ");
			for (const install of $("detail-content").querySelectorAll("[data-install]")) {
				install.dataset.unsupported = String(compatibility(map).status === "unsupported");
				install.title = compatibility(map).reason;
			}
			updateQueueButtons();
		} catch (e) {
			if (button.isConnected) $("map-check-result").textContent = `Not checked: ${e.message}`;
		} finally { button.disabled = false; }
	});
	$("details").showModal();
}
function cleanLogLine(line) {
	const text = String(line).replace(/^\s*\[additive\]\s*/i, "").trim();
	if (!text || /^Project:/i.test(text) || /^Retaining \d+ (library entries|other songs)/i.test(text) || /OrBeats Pipeline \d/.test(text)) return null;
	return text;
}
function updateLogControls() {
	const open = !$('diagnostics').hidden;
	$('toggle-log').textContent = open ? 'Hide log' : 'Show log';
	$('toggle-log').setAttribute('aria-expanded', String(open));
	$('log-title').textContent = state.logRunning ? 'Installation log' : 'Last installation log';
	$('log-follow').textContent = state.logFollowing ? 'Following latest' : 'Reading earlier output';
	$('log-latest').hidden = state.logFollowing;
}
function followLogTail() {
	// Never scroll the dialog/page or steal focus. Closed panels retain the
	// reader's follow preference; recheck it when the animation frame runs.
	if (state.logFollowing && !$('diagnostics').hidden && $('downloads').open) {
		requestAnimationFrame(() => {
			if (state.logFollowing && !$('diagnostics').hidden && $('downloads').open)
				$('log').scrollTop = $('log').scrollHeight;
		});
	}
}
function setLogOpen(open) {
	$('diagnostics').hidden = !open;
	updateLogControls();
	followLogTail();
}
function logLines(lines) {
	if (!lines.length) return;
	state.rawLog += lines.join("\n") + "\n";
	const clean = lines.map(cleanLogLine).filter(Boolean);
	if (clean.length) {
		$("log").textContent += clean.join("\n") + "\n";
		$("job-stage").textContent = clean.at(-1);
		followLogTail();
	}
}
function updateQueueButtons() {
	const queued = new Set([...state.queue.pending, ...(state.queue.active ? [state.queue.active] : [])].map(e => e.map_id));
	for (const button of document.querySelectorAll("[data-install]")) {
		button.disabled = button.dataset.unsupported === "true" || state.removing || queued.has(button.dataset.install) || state.adding.has(button.dataset.install);
		button.textContent = queued.has(button.dataset.install) ? "Queued ✓" : state.adding.has(button.dataset.install) ? "Checking…" : button.dataset.unsupported === "true" ? "Not supported" : "Add to queue ＋";
	}
	for (const button of document.querySelectorAll("[data-retry-map]")) {
		const key = button.dataset.retryMap;
		button.disabled = state.removing || queued.has(key) || state.adding.has(key);
		button.textContent = queued.has(key) ? "Queued ✓" : state.adding.has(key) ? "Checking…" : "Retry";
	}
}
function renderQueue(queue) {
	state.queue = queue;
	const count = queue.pending.length + (queue.active ? 1 : 0);
	const failed = Boolean(state.queueError || queue.error || (queue.paused && (queue.history[0]?.status === "failed" || queue.history[0]?.status === "cancelled")));
	$("download-count").hidden = !count;
	$("download-count").textContent = String(count);
	$("download-activity").hidden = !state.busy && !failed;
	$("download-activity").classList.toggle("failed", failed);
	$("open-downloads").classList.toggle("is-active", state.busy);
	$("open-downloads").setAttribute("aria-label", `Downloads, ${count} maps${failed ? ", attention needed" : state.busy ? ", installation in progress" : ""}`);
	$("queue-message").textContent = state.queueError || queue.message || "Add maps from Discover, then start when Beat Saber is closed.";
	$("queue-start").disabled = state.removing || !queue.pending.length || (!queue.paused && Boolean(queue.active));
	$("queue-start").textContent = queue.history.length ? "Resume queue" : "Start queue";
	$("queue-pause").disabled = queue.paused || !count;
	$("queue-clear").disabled = !queue.pending.length;
	$("queue-total").textContent = String(queue.pending.length);
	const signature = JSON.stringify([queue.pending, queue.history]);
	if (state.queueSignature !== signature) {
		state.queueSignature = signature;
		$("queue-list").innerHTML = queue.pending.length ? queue.pending.map((entry, i) => `<li><span class="queue-number">${i + 1}</span><div><strong>${escapeHTML(entry.title)}</strong><small>BeatSaver ${escapeHTML(entry.map_id)} · Waiting${entry.changes ? " · With changes" : ""}</small></div><button data-queue-remove="${escapeHTML(entry.id)}" aria-label="Remove ${escapeHTML(entry.title)} from queue">×</button></li>`).join("") : '<li class="queue-empty">Your next beat starts in Discover.</li>';
		$("queue-history").innerHTML = queue.history.length ? queue.history.map(entry => `<li><span class="queue-result ${escapeHTML(entry.status)}">${entry.status === "complete" ? "✓" : "!"}</span><div><strong>${escapeHTML(entry.title)}</strong><small>${escapeHTML(entry.status)}${entry.changes ? " · With changes" : ""}${entry.error ? ` · ${escapeHTML(entry.error)}` : ""}</small></div>${["failed", "cancelled"].includes(entry.status) ? `<button type="button" data-queue-retry="${escapeHTML(entry.id)}" data-retry-map="${escapeHTML(entry.map_id)}" aria-label="Retry ${escapeHTML(entry.title)}">Retry</button>` : ""}</li>`).join("") : '<li class="queue-empty">Completed installations will appear here.</li>';
	}
	updateQueueButtons();
	updateLibraryControls();
}
async function install(key, retryTitle = null) {
	if (state.removing) return;
	if (state.adding.has(key) || state.queue.pending.some(e => e.map_id === key) || state.queue.active?.map_id === key) return;
	state.adding.add(key);
	updateQueueButtons();
	try {
		const map = state.maps.find(m => m.id === key) || (state.selected?.id === key ? state.selected : null);
		const title = retryTitle ?? (map ? mapData(map).title : key);
		if (map && compatibility(map).status === "unsupported") throw Error(compatibility(map).reason);
		const check = await checkArchive(key, map ? mapData(map).v.hash : null);
		if (check.blockers.length) throw Error(`${title} cannot be installed. ${check.blockers.join("; ")}`);
		const changes = check.changes || [];
		// Another map may be asking already. Wait for that answer instead of dropping this one.
		while (changes.length && (state.confirming || $("confirm-action").open)) await new Promise(resolve => setTimeout(resolve, 150));
		if (changes.length && !await confirmAction("This map can’t be converted 1:1",
			`To install ${title}, OrBeats has to change it:`, "Add with changes",
			{items: changes, question: "Everything else stays as the mapper made it. Do you want to proceed?"})) return;
		await api("/api/install-queue", { method: "POST", body: JSON.stringify({ map_id: key, title, ...(changes.length ? {approval: check.approval, changes} : {}) }) });
		state.queueError = "";
		renderQueue(await api("/api/install-queue"));
	} catch (e) {
		notify(e.message);
	} finally {
		state.adding.delete(key);
		updateQueueButtons();
	}
}
async function queueAction(action, entryId = null) {
	if (action === "start" && state.removing) return;
	try {
		if (action === "start" && !await confirmAction("Start installation queue?", "Keep Beat Saber fully closed and GoldHEN FTP on until the queue finishes. Failed maps are skipped; other maps continue. Pause or Cancel stops the queue.", "Start queue")) return;
		const path = entryId ? "/api/install-queue/" + encodeURIComponent(entryId) : "/api/install-queue/" + action;
		state.queueError = "";
		renderQueue(await api(path, { method: entryId ? "DELETE" : "POST" }));
	} catch (e) {
		state.queueError = e.message;
		renderQueue(state.queue);
	}
}
async function pollActivity() {
	try {
		const [progress, queue] = await Promise.all([
			api(`/api/jobs/lines?after=${state.lineIndex}&job_id=${encodeURIComponent(state.jobId || "")}`),
			api("/api/install-queue"),
		]);
		state.busy = progress.running || Boolean(queue.active);
		state.logRunning = Boolean(progress.running);
		if (progress.job) {
			if (state.jobId !== progress.job.id) {
				state.jobId = progress.job.id;
				state.rawLog = "";
				$("log").textContent = "";
				$("job-stage").textContent = "";
				$("log-feedback").textContent = "";
				state.logFollowing = true;
			}
			state.lineIndex = progress.index;
			logLines(progress.lines);
			$("job").hidden = false;
			$("job-title").textContent = progress.running ? (queue.active?.title || "Installation in progress") : progress.job.cancelled ? "Installation cancelled" : progress.job.exit_code === 0 ? "Installation complete" : "Installation stopped";
			$("cancel-job").disabled = !progress.running;
			$("progress").classList.toggle("complete", !progress.running && progress.job.exit_code === 0);
			$("progress").classList.toggle("stopped", !progress.running && progress.job.exit_code !== 0);
			$("progress").setAttribute("aria-valuetext", progress.running ? "Working; exact progress unavailable" : progress.job.exit_code === 0 ? "Installation complete" : "Installation stopped");
		}
		updateLogControls();
		state.queueError = state.queueError === "Connection interrupted. Refresh or wait to reconnect; do not retry installations blindly." ? "" : state.queueError;
		renderQueue(queue);
	} catch {
		state.queueError = "Connection interrupted. Refresh or wait to reconnect; do not retry installations blindly.";
		renderQueue(state.queue);
	} finally {
		setTimeout(pollActivity, document.hidden ? 5000 : 900);
	}
}
function removalBlockReason() {
	if (state.busy || state.queue.active)
		return "A job is running. Wait for it to finish before removing maps.";
	const n = state.queue.pending.length;
	return n ? `${n} ${n === 1 ? "map is" : "maps are"} waiting in Downloads${state.queue.paused ? " (queue paused)" : ""}. Finish the queue or clear pending maps in Downloads before removing songs.` : "";
}
function updateLibraryControls() {
	const selected = state.selectedSongs.size;
	const reason = removalBlockReason();
	$("library-guard").hidden = !reason;
	$("library-guard-message").textContent = reason;
	$("library-selection").hidden = !state.editingSelection || !state.songs.length;
	$("edit-selection").hidden = !state.songs.length;
	$("edit-selection").textContent = state.editingSelection ? "Done editing" : "Edit selection";
	$("edit-selection").setAttribute("aria-pressed", String(state.editingSelection));
	$("edit-selection").disabled = state.removing || state.libraryLoading || !state.libraryReady;
	$("installed").classList.toggle("editing-selection", state.editingSelection);
	$("selection-count").textContent = `${selected} selected`;
	$("remove-selected").textContent = `Remove selected${selected ? ` (${selected})` : ""}`;
	$("remove-selected").disabled = !selected || state.removing || state.libraryLoading || !state.libraryReady || Boolean(reason);
	$("select-all-songs").disabled = state.removing || state.libraryLoading || !state.libraryReady || !state.songs.length;
	$("clear-selection").disabled = state.removing || state.libraryLoading || !selected;
	$("refresh-library").disabled = state.removing || state.libraryLoading;
	for (const tile of document.querySelectorAll("[data-song-tile]")) {
		const selected = state.selectedSongs.has(tile.dataset.songTile);
		tile.classList.toggle("is-selected", state.editingSelection && selected);
		tile.tabIndex = state.editingSelection ? 0 : -1;
		if (state.editingSelection) {
			tile.setAttribute("role", "checkbox");
			tile.setAttribute("aria-checked", String(selected));
			tile.setAttribute("aria-disabled", String(state.removing || state.libraryLoading || !state.libraryReady));
		} else {
			tile.removeAttribute("role");
			tile.removeAttribute("aria-checked");
			tile.removeAttribute("aria-disabled");
		}
	}
	for (const button of document.querySelectorAll("[data-remove]")) {
		button.disabled = state.removing || state.libraryLoading || !state.libraryReady || Boolean(reason);
		button.title = reason || "Remove this custom map from your PS4";
	}
}
async function loadLibrary() {
	if (state.libraryLoading) return;
	state.libraryLoading = true;
	updateLibraryControls();
	$("installed").innerHTML =
		'<div class="empty">Reading maps directly from your PS4…</div>';
	try {
		const result = await api("/api/orbis/library");
		state.songs = result.songs;
		state.libraryReady = true;
		if (!state.songs.length) state.editingSelection = false;
		state.selectedSongs = new Set([...state.selectedSongs].filter(id => state.songs.some(s => s.id === id)));
		const labels = ["Easy", "Normal", "Hard", "Expert", "ExpertPlus"];
		$("installed").innerHTML = state.songs.length
			? state.songs
					.map(
						(s, i) =>
							`<article class="card" data-song-tile="${escapeHTML(s.id)}" aria-label="${escapeHTML(s.title)}">${installedArtwork(s.title, s.id)}<h3>${escapeHTML(s.title)}</h3><p class="artist">${escapeHTML(s.author)}</p><p class="mapper">${escapeHTML(s.info?.metadata?.levelAuthorName || "Mapper not recorded for this older install")}</p><div class="meta"><span>◷ ${duration(s.duration)}</span><span>♫ ${number(s.bpm)} BPM</span><span>${(s.bytes / 1048576).toFixed(1)} MB</span></div><div class="diffs">${diffBadges(installedCharts(s))}</div><div class="card-bottom"><button data-installed-info="${i}">Map information</button><button class="danger" data-remove="${escapeHTML(s.id)}">Remove</button></div></article>`,
					)
					.join("")
			: '<div class="empty">Your library is empty. Find a map in Discover to start a new session.</div>';
	} catch (e) {
		state.libraryReady = false;
		$("installed").innerHTML =
			'<div class="empty">Your PS4 is unreachable. Turn it on, enable GoldHEN FTP and check the connection in Settings.</div>';
		throw e;
	} finally {
		state.libraryLoading = false;
		updateLibraryControls();
	}
}
function installedInfo(index) {
	const s = state.songs[index];
	if (s.info?.metadata) {
		state.maps.push(s.info);
		showDetails(state.maps.length - 1, s.id);
		updateLibraryControls();
		return;
	}
	const names = ["Easy", "Normal", "Hard", "Expert", "ExpertPlus"];
	$("detail-content").innerHTML =
		`<div class="detail-top">${installedArtwork(s.title, s.id)}<div><h2>${escapeHTML(s.title)}</h2><p>${escapeHTML(s.author)} · ${duration(s.duration)} · ${number(s.bpm)} BPM</p></div></div><p class="hint">BeatSaver metadata was not saved by this older import. These are the verified native-library values, not guessed online details.</p><div class="table-wrap"><table><tr><th>Difficulty</th><th>Notes</th><th>Bombs</th><th>Walls</th><th>NJS</th></tr>${installedCharts(s).map(d => `<tr><td>${escapeHTML(d.characteristic + " " + d.difficulty)}</td>${d.stats.slice(0,4).map(v=>`<td>${number(v)}</td>`).join("")}</tr>`).join("")}</table></div><details><summary>Installed descriptor</summary><pre>${escapeHTML(JSON.stringify(s, null, 2))}</pre></details>`;
	updateQueueButtons();
	$("details").showModal();
}
async function removeMap(id) {
	return removeMaps([id]);
}
async function removeMaps(ids) {
	if (state.removing || state.libraryLoading || $("confirm-action").open) return;
	$("library-feedback").textContent = "";
	if (!state.libraryReady) { notify("Refresh the library before removing maps."); return; }
	const blocked = removalBlockReason();
	if (blocked) {
		notify(blocked);
		updateLibraryControls();
		return;
	}
	const songs = [...new Set(ids)].map(id => state.songs.find(s => s.id === id));
	if (!songs.length || songs.some(s => !s)) return;
	const plural = songs.length !== 1;
	if (!await confirmAction(plural ? `Remove ${songs.length} maps?` : "Remove map?",
		`${songs.map(s => s.title).join("; ")}\n\nOnly these custom maps will be removed. Keep Beat Saber fully closed and FTP enabled. The selection is removed in one locked library update, then its owned files are cleaned up.`,
		plural ? `Remove ${songs.length} maps` : "Remove")) return;
	if (state.removing) return;
	if ($("details").open) $("details").close();
	previewAudio.pause();
	state.removing = true;
	updateLibraryControls();
	renderQueue(state.queue);
	let completed = 0, cleanup = 0, resultMessage = "";
	try {
		const reason = removalBlockReason();
		if (reason) throw Error(reason);
		$("library-feedback").textContent = `Removing ${songs.length} selected maps in one library update…`;
		const result = await api("/api/orbis/library/remove", { method: "POST", body: JSON.stringify({ids: songs.map(s => s.id)}) });
		completed = result.removed.length;
		cleanup = result.cleanup_pending?.length || 0;
		for (const id of result.removed) state.selectedSongs.delete(id);
		resultMessage = `${completed === 1 ? "Map removed" : `${completed} maps removed`}.${cleanup ? " Some unreferenced files need cleanup." : ""} Changes appear on the next game launch.`;
	} catch (e) {
		resultMessage = `Could not confirm removal. ${e.message} Refresh the library before retrying: a lost response does not prove the update failed.`;
	} finally {
		try { await loadLibrary(); }
		catch (e) { resultMessage += ` Could not refresh the library: ${e.message}`; }
		state.removing = false;
		$("library-feedback").textContent = "";
		updateLibraryControls();
		renderQueue(state.queue);
		notify(resultMessage);
	}
}
async function loadSettings() {
	const s = await api("/api/orbis/settings");
	$("ip").value = s.ip;
	$("template").value = s.template;
	$("updates").textContent = s.updates.message;
	// Phone access and local file paths are managed on the computer itself.
	$("phone-settings").hidden = $("seed-settings").hidden = Boolean(s.phone);
	if (!s.phone) await phoneRequest();
}
let phoneRequests = 0;
async function phoneRequest(action = "", body = null) {
	const request = ++phoneRequests;
	const status = await api("/api/orbis/phone" + (action && "/" + action), action ? {method: "POST", body: JSON.stringify(body || {})} : {});
	if (request === phoneRequests) renderPhone(status); // A slower earlier answer must not undo this one.
}
function renderPhone(status) {
	state.phone = status;
	$("phone-toggle").textContent = status.enabled ? "Turn off phone access" : "Turn on phone access";
	$("phone-toggle").classList.toggle("primary", !status.enabled);
	$("phone-pairing").hidden = !status.enabled;
	$("phone-pairing").classList.toggle("no-code", !status.code);
	$("phone-url").textContent = status.url;
	$("phone-code").textContent = status.code;
	if ($("phone-qr").dataset.code !== status.code) {
		$("phone-qr").dataset.code = status.code;
		$("phone-qr").innerHTML = status.qr; // SVG generated by this computer's own backend.
	}
	$("phone-expiry").textContent = status.code ? `Works once, for the next ${Math.max(1, Math.ceil(status.expires_in / 60))} min.` : "No active code. Show a new one to pair another phone.";
	$("phone-list").replaceChildren(...status.phones.map(phone => {
		const row = document.createElement("li"), label = document.createElement("span"), button = document.createElement("button");
		label.textContent = `${phone.name} · paired ${relativeDate(new Date(phone.paired * 1000).toISOString()).toLowerCase()}`;
		button.type = "button";
		button.textContent = "Sign out";
		button.setAttribute("aria-label", `Sign out ${phone.name}`);
		button.onclick = safely(() => phoneRequest("forget", {id: phone.id}));
		row.append(label, button);
		return row;
	}));
	if (status.error) $("phone-expiry").textContent = status.error;
}
function initialTab(setup, queue, hash) {
	// Import history avoids re-onboarding older profiles; it is not template-validation proof.
	const installedBefore = queue.history.some(entry => entry.status === "complete");
	if (setup.unavailable || setup.cleanup_required || (!setup.complete && !installedBefore)) return "setup";
	return ["library", "settings"].includes(hash) ? hash : "discover";
}
async function initialize() {
	try {
		document.documentElement.dataset.theme =
			localStorage.getItem("orbis-theme") ||
			(matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
	} catch {
		document.documentElement.dataset.theme = "light";
	}
	themeColour();
	for (const b of document.querySelectorAll("nav button"))
		b.addEventListener("click", () => setTab(b.dataset.tab));
	$("setup-settings").onclick = () => setTab("settings");
	$("open-setup").onclick = () => setTab("setup");
	$("recover-install-lock").onclick = safely(async () => {
		if (!await confirmAction("Remove an interrupted installation lock?",
			"Only continue if Beat Saber is fully closed and OrBeats imports, updates, setup and CLI scripts are stopped on EVERY computer. Clearing a lock during active work can corrupt the library. This app cannot reliably detect another computer's work. Only an empty lock with stable, readable state and no pending files will be removed; songs, plugins and backups stay untouched.",
			"All writers stopped — remove empty lock")) return;
		const button = $("recover-install-lock");
		button.disabled = true;
		$("recovery-status").textContent = "Inspecting lock and library state. Do not start any imports or updates…";
		try {
			const result = await api("/api/orbis/recovery/install-lock", {method: "POST", body: JSON.stringify({confirm_all_writers_stopped: true})});
			$("recovery-status").textContent = result.message;
			notify(result.message);
		} catch (e) {
			$("recovery-status").textContent = "Recovery not confirmed: " + e.message;
			throw e;
		} finally { button.disabled = false; }
	});
	for (const action of ["request", "collect", "finish"]) {
		$("setup-" + action).onclick = safely(async () => {
			if (action !== "collect" && !await confirmAction(
				action === "request" ? "Prepare first-time extraction?" : "Restore extraction settings?",
				"Beat Saber must be fully closed. Only this setup's request and feature settings are changed, with readback and local recovery. You must launch and close the game yourself.",
				action === "request" ? "Prepare extraction" : "Restore settings")) return;
			const buttons = ["request", "collect", "finish"].map(a => $("setup-" + a));
			buttons.forEach(b => { b.disabled = true; });
			const started = Date.now();
			setupActivity(action === "collect" ? "Reading and validating your template. No PS4 files are changed…" : "Checking that Beat Saber is closed, then applying the scoped transaction…", {busy: true, started});
			$("setup-activity").scrollIntoView({block: "nearest"});
			let polling = false, watching = true;
			const progress = setInterval(async () => {
				if (polling) return;
				polling = true;
				try {
					const status = await api("/api/orbis/setup");
					const phase = status.activity?.phase || "Waiting for setup response";
					if (watching) setupActivity(phase, {busy: true, started});
				} catch {
					// A missed poll is not completion; keep activity visible.
					if (watching) setupActivity("Waiting for a status update. The setup operation has not reported completion.", {busy: true, started});
				}
				finally { polling = false; }
			}, 1000);
			try {
				const result = await api("/api/orbis/setup/" + action, {method: "POST", body: "{}"});
				watching = false;
				clearInterval(progress);
				const status = await api("/api/orbis/setup");
				setupControls(status);
				setupActivity((result.message || "Setup state checked.") + (status.complete ? " Ready to install songs." : status.cleanup_required ? " Close Beat Saber and finalize after the template is fetched." : " Complete the remaining steps before installing songs."), {complete: status.complete});
				await loadSettings();
			} catch (e) {
				watching = false;
				setupActivity("Setup not completed: " + e.message, {failed: true});
				throw e;
			} finally {
				watching = false;
				clearInterval(progress);
				try { setupControls(await api("/api/orbis/setup")); }
				catch { setupControls(state.setupStatus || {}); }
			}
		});
	}
	$("open-downloads").onclick = () => { if (!$("downloads").open) $("downloads").showModal(); followLogTail(); };
	$("close-downloads").onclick = () => $("downloads").close();
	// Share the geometry/gesture guard across panels: padding is not backdrop,
	// and a drag starting inside must never dismiss a dialog on release outside.
	for (const dialog of [$("downloads"), $("details")]) {
		let backdropPress = false;
		const outside = (e) => {
			const r = dialog.getBoundingClientRect();
			return e.target === dialog &&
				(e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom);
		};
		dialog.addEventListener("pointerdown", (e) => {
			backdropPress = e.isPrimary && e.button === 0 && outside(e);
		});
		dialog.addEventListener("pointercancel", () => { backdropPress = false; });
		dialog.addEventListener("close", () => { backdropPress = false; });
		dialog.addEventListener("click", (e) => {
			if (backdropPress && outside(e)) dialog.close();
			backdropPress = false;
		});
	}
	$("queue-start").onclick = () => queueAction("start");
	$("queue-pause").onclick = () => queueAction("pause");
	$("queue-clear").onclick = () => queueAction("clear");
	$("theme-settings").onclick = theme;
	$("close-details").onclick = () => $("details").close();
	$("search-form").onsubmit = safely(async (e) => {
		e.preventDefault();
		await search();
	});
	for (const id of ["sort", "period"]) $(id).onchange = safely(() => search());
	$("hide-incompatible").onchange = renderDiscovery;
	$("previous").onclick = safely(async () => {
		if (state.page) state.page--;
		await search(false);
	});
	$("next").onclick = safely(async () => {
		state.page++;
		await search(false);
	});
	$("refresh-library").onclick = safely(loadLibrary);
	$("edit-selection").onclick = () => {
		if (state.removing || state.libraryLoading || !state.libraryReady) return;
		state.editingSelection = !state.editingSelection;
		state.selectedSongs.clear();
		updateLibraryControls();
	};
	$("library-downloads").onclick = () => { if (!$("downloads").open) $("downloads").showModal(); followLogTail(); };
	$("select-all-songs").onclick = () => {
		if (state.removing || state.libraryLoading) return;
		state.selectedSongs = new Set(state.songs.map(s => s.id));
		updateLibraryControls();
	};
	$("clear-selection").onclick = () => {
		if (state.removing || state.libraryLoading) return;
		state.selectedSongs.clear();
		updateLibraryControls();
	};
	$("remove-selected").onclick = safely(() => removeMaps([...state.selectedSongs]));
	const toggleTile = (e) => {
		const tile = e.target.closest("[data-song-tile]");
		if (!tile || !state.editingSelection || state.removing || state.libraryLoading || !state.libraryReady) return;
		if (state.selectedSongs.has(tile.dataset.songTile)) state.selectedSongs.delete(tile.dataset.songTile);
		else state.selectedSongs.add(tile.dataset.songTile);
		updateLibraryControls();
	};
	$("installed").addEventListener("click", toggleTile);
	$("installed").addEventListener("keydown", e => {
		if (e.target.matches("[data-song-tile]") && state.editingSelection && [" ", "Enter"].includes(e.key)) {
			e.preventDefault(); toggleTile(e);
		}
	});
	document.addEventListener(
		"click",
		safely(async (e) => {
			const b = e.target.closest("button");
			if (!b || (state.editingSelection && b.closest("#installed"))) return;
			if (b.dataset.preview) await togglePreview(b);
			if (b.dataset.detail !== undefined) showDetails(Number(b.dataset.detail));
			if (b.dataset.install) await install(b.dataset.install);
			if (b.dataset.queueRemove) await queueAction("remove", b.dataset.queueRemove);
			if (b.dataset.remove) await removeMap(b.dataset.remove);
			if (b.dataset.installedInfo !== undefined)
				installedInfo(Number(b.dataset.installedInfo));
		}),
	);
	$("connection").onsubmit = safely(async (e) => {
		e.preventDefault();
		const body = { ip: $("ip").value.trim() };
		await api("/api/orbis/settings", {
			method: "POST",
			body: JSON.stringify(body),
		});
		notify(
			"Connection saved. Test it with your PS4 on and GoldHEN FTP enabled.",
		);
	});
	$("template-settings").onsubmit = safely(async (e) => {
		e.preventDefault();
		await api("/api/orbis/settings", {method: "POST", body: JSON.stringify({ip: $("ip").value.trim(), template: $("template").value.trim()})});
		notify("Conversion seed saved. No files were uploaded.");
	});
	$("test-connection").onclick = safely(async () => {
		const button = $("test-connection");
		button.disabled = true;
		try {
			const result = await api("/api/orbis/connection/test", {
				method: "POST",
				body: JSON.stringify({ip: $("ip").value.trim()}),
			});
			notify(`FTP connected to ${result.ip}:2121. Save connection to use this address. Library setup was not checked.`);
		} finally {
			button.disabled = false;
		}
	});
	async function checkPluginVersion() {
        const target = $("plugin-version");
        target.textContent = "Checking the installed plugin binary…";
        try {
            const r = await api("/api/orbis/plugin");
            const installed = !r.installed ? "Not installed" : r.installed_version || "Unknown binary";
            const checks = r.capability_matches && r.declared_version_matches ? "Capability matches" : "Capability needs review";
            const registration = r.registration === "registered_once" ? "Registered once" : "Registration needs review";
            target.textContent = `Installed: ${installed} · Available: ${r.available_version || "Not built"}. ${checks} · ${registration}${r.max_songs ? ` · ${r.max_songs}-song profile` : ""}. Version read from disk, not a running-game check.`;
        } catch (e) {
            target.textContent = "Version check failed. Check the PS4 connection and try again.";
            throw e;
        }
    }
    $("check-plugin-version").onclick = safely(checkPluginVersion);
	$("deploy-plugin").onclick = safely(async () => {
		if (state.busy) throw Error("Wait for the active job.");
		if (
			!await confirmAction("Update plugin?", "Beat Saber must be closed. Other plugins are preserved. Recovery backups stay on this computer.", "Update")
		)
			return;
		notify(
			"Installing OrBeats with readback and local recovery. Keep Beat Saber closed.",
		);
		const r = await api("/api/orbis/plugin", { method: "POST" });
		notify(r.message);
        await checkPluginVersion();
	});
    async function checkExtrasVersion() {
        const r = await api("/api/orbis/extras");
        $("extras-version").textContent = `Installed: ${r.installed_version || (r.installed ? "Unknown binary" : "Not installed")} · Bundled: ${r.available_version || "Unavailable"} · ${r.registration}. Disk check, not an in-game check.`;
    }
    $("check-extras-version").onclick = safely(checkExtrasVersion);
    $("deploy-extras").onclick = safely(async () => {
        if (state.busy) throw Error("Wait for the active job.");
        if (!await confirmAction("Install Extras?", "Beat Saber must be fully closed. Extras will be enabled for CUSA12878. Existing songs and health settings are preserved.", "Install")) return;
        notify("Installing Extras with readback and local recovery. Keep Beat Saber closed.");
        const r = await api("/api/orbis/extras", {method: "POST"});
        notify(r.message); await checkExtrasVersion();
    });
    $("check-updates").onclick = safely(async () => {
        $("updates").textContent = "Checking official GitHub release…";
        const r = await api("/api/orbis/updates");
        $("updates").textContent = r.message + (r.versions ? " " + Object.entries(r.versions).map(([k,v]) => `${k}: bundled ${v.current || "unknown"}, latest ${v.latest}${v.update_available ? " (update available)" : ""}`).join(" · ") : "");
    });
    $("phone-toggle").onclick = safely(async () => {
        $("phone-toggle").disabled = true;
        try { await phoneRequest(state.phone?.enabled ? "disable" : "enable"); }
        finally { $("phone-toggle").disabled = false; }
    });
    $("phone-code-new").onclick = safely(() => phoneRequest("code"));
    // Notice a finished pairing while its code is on screen.
    setInterval(() => {
        if (state.phone?.code && !$("settings").hidden && !document.hidden) phoneRequest().catch(() => {});
    }, 2000);
    $("copy-release-link").onclick = safely(async () => { await copyText("https://github.com/Wkrotik/OrBeats/releases/latest"); notify("Official download link copied."); });
    for (const kind of ["main", "extras"]) $("release-" + kind).onclick = safely(async () => {
        if (state.busy) throw Error("Wait for the active job.");
        if (!await confirmAction("Install latest " + kind + "?", "Download from the official GitHub release, verify its SHA-256, then install with readback and local recovery. Beat Saber must be fully closed.", "Download and install")) return;
        notify("Downloading and verifying official plugin. Keep Beat Saber closed.");
        const r = await api("/api/orbis/updates/" + kind, {method:"POST"}); notify(r.message);
        await (kind === "main" ? checkPluginVersion() : checkExtrasVersion());
    });
	$("cancel-job").onclick = safely(async () => {
		await api("/api/jobs/cancel", { method: "POST" });
		$("queue-message").textContent = "Stopping installation. The queue is paused; wait for the process to stop.";
	});
	$('toggle-log').onclick = () => setLogOpen($('diagnostics').hidden);
	$('log-latest').onclick = () => {
		state.logFollowing = true;
		updateLogControls();
		followLogTail();
	};
	$('log').addEventListener('scroll', () => {
		if ($('diagnostics').hidden || !$('downloads').open) return;
		const log = $('log');
		state.logFollowing = log.scrollHeight - log.clientHeight - log.scrollTop <= 4;
		updateLogControls();
	});
	updateLogControls();
	$("copy-log").onclick = safely(async () => {
		await copyText(state.rawLog);
		$("log-feedback").textContent = "Copied full diagnostic log.";
	});
	$("save-log").onclick = () => {
		const url = URL.createObjectURL(
			new Blob([state.rawLog], { type: "text/plain" }),
		);
		const a = document.createElement("a");
		a.href = url;
		a.download = "orbeats-install-report.txt";
		a.click();
		URL.revokeObjectURL(url);
	};
	await loadSettings();
	let setup = {complete: false};
	try {
		setup = await api("/api/orbis/setup"); // Local state only; never auto-connect.
		setupControls(setup);
		setupActivity(setup.complete ? "Setup complete. Keep Beat Saber closed for song installation." : setup.cleanup_required ? "Extraction settings await restoration. Follow the fetch and close/finalize steps." : "No validated local template yet. Check an existing library first, or prepare the one-time extraction.", {complete: setup.complete});
	} catch (e) {
		setup.unavailable = true;
		setupActivity("Could not verify local setup: " + e.message, {failed: true});
	}
	await pollActivity(); // Reads this computer's job history, never the PS4.
	setTab(initialTab(setup, state.queue, location.hash.slice(1)));
	await search();
}
function setupActivity(message, {busy = false, started = 0, failed = false, complete = false} = {}) {
	const panel = $("setup-activity");
	panel.dataset.state = busy ? "running" : failed ? "failed" : complete ? "complete" : "idle";
	panel.setAttribute("aria-busy", String(busy));
	$("setup-activity-title").textContent = busy ? "Setup is working" : failed ? "Setup needs attention" : complete ? "Setup complete" : "Setup status";
	$("setup-status").textContent = message;
	$("setup-progress").hidden = !busy;
	$("setup-activity-hint").hidden = !busy;
	$("setup-elapsed").hidden = !busy;
	$("setup-elapsed").textContent = busy ? `${Math.floor((Date.now() - started) / 1000)}s elapsed` : "";
}
function setupControls(status) {
	state.setupStatus = status;
	const busy = !!status.activity?.busy;
	$("setup-request").disabled = busy || !!status.ready || !!status.cleanup_required;
	$("setup-collect").disabled = busy;
	$("setup-collect").textContent = status.ready ? "Use verified local template" : "Check existing setup / Fetch template";
	$("setup-finish").disabled = busy || !status.cleanup_required;
	$("setup-next").textContent = status.ready
		? status.cleanup_required ? "Template verified. Skip extraction. Fully close Beat Saber, then restore extraction settings below."
		: "Setup complete: a verified template is saved on this computer. Skip extraction and finalization; keep Beat Saber closed to install songs."
		: status.cleanup_required ? "Extraction is prepared. Fetch the template after the game notification, then close Beat Saber and restore settings. You can also restore without fetching to cancel extraction."
		: "First check the existing library. Only prepare extraction if no usable template was found. Steps 3 and 4 are not required when that check succeeds.";
}

document.addEventListener("click", (event) => {
	const button = event.target.closest("[data-queue-retry]");
	if (!button || button.disabled) return;
	const entry = state.queue.history.find(e => e.id === button.dataset.queueRetry);
	if (entry && ["failed", "cancelled"].includes(entry.status)) install(entry.map_id, entry.title);
});
document.addEventListener(
	"error",
	(event) => {
		const img = event.target;
		if (!(img instanceof HTMLImageElement) || img.src.endsWith("/static/map-placeholder.svg")) return;
		const url = new URL(img.src);
		if (url.pathname.startsWith("/api/orbis/library/") && !img.dataset.retried) {
			img.dataset.retried = "true";
			url.searchParams.set("retry", "1");
			setTimeout(() => { if (img.isConnected) img.src = url.href; }, 500);
			return;
		}
		img.src = "/static/map-placeholder.svg";
	},
	true,
);
initialize().catch((e) => notify(e.message));
