// A release in parts (src/release.js): GitHub's request writes it down, the
// timer does its work, and whatever comes twice or is cut short ends the same.
import { describe, it, expect, beforeEach, afterEach, vi } from "vitest";
import { env } from "cloudflare:workers";
import worker from "../src/index.js";
import { wipe, person, request, mailbox, signedIn, releaseTicks, ending } from "./helpers.js";
import { releasePart, releaseNow, PART } from "../src/release.js";
import { mailUpdates } from "../src/notify.js";
import { countCutShouts, dailyPost, queueShout } from "../src/discord.js";
import { line, controlRoomData, ALARM } from "../src/control-room.js";
import { controlRoomWords, words } from "../src/pages/control-room.js";
import { dayKey, newIsolate } from "../src/reads.js";

const MIN = 60000, HOUR = 60 * MIN, SECRET = "hooksecret", RID = "111111111111111111", ORIGIN = "222222222222222222";
const run = (sql, ...b) => env.DB.prepare(sql).bind(...b).run();
const all = async (sql, ...b) => (await env.DB.prepare(sql).bind(...b).all()).results;
const one = (sql, ...b) => env.DB.prepare(sql).bind(...b).first();
let silent, compares, pulls, dms, asked, box, posts, mentions, roles, delivery = 0;
beforeEach(async () => {
  await wipe();
  silent = new Set(); compares = []; pulls = {}; dms = []; asked = 0; box = mailbox(); posts = []; mentions = []; roles = {};
  vi.spyOn(globalThis, "fetch").mockImplementation(async (url, init = {}) => {
    const u = String(url), m = u.match(/\/compare\/(\w+)\.\.\.([^?]+)\?per_page=1&page=2$/);
    asked++;
    if (m) { compares.push(m[1]); if (silent.has(m[1])) throw new Error("no answer"); return Response.json({ status: m[1].startsWith("not") ? "diverged" : "ahead" }); }
    // One pull request as GitHub has it: 404 for one that a test does not give
    const p = u.match(/\/repos\/tarikbc\/ZyperOS\/pulls\/(\d+)$/);
    if (p) return pulls[p[1]] ? Response.json({ number: +p[1], ...pulls[p[1]] }) : new Response("", { status: 404 });
    // Zyper's server: #general, and who has which role
    if (u.endsWith("/channels/GEN/messages")) { const b = JSON.parse(init.body); posts.push(b.content); mentions.push(b.allowed_mentions); return Response.json({ id: "m" }); }
    const g = u.match(/\/guilds\/G\/(?:members\/(\d+)(?:\/roles\/(\w+))?|roles\/\w+)$/);
    if (g) {
      if (g[2]) roles[g[1]] = [...(roles[g[1]] || []).filter(x => x !== g[2]), ...(init.method === "PUT" ? [g[2]] : [])];
      return Response.json(g[1] && !g[2] ? { roles: roles[g[1]] || [] } : {});
    }
    if (u === "https://discord.com/api/v10/users/@me/channels") return Response.json({ id: JSON.parse(init.body).recipient_id });
    const dm = u.match(/^https:\/\/discord\.com\/api\/v10\/channels\/(\d+)\/messages$/);
    if (dm) { dms.push({ to: dm[1], content: JSON.parse(init.body).content }); return Response.json({ id: "m" }); }
    throw new Error("unexpected fetch " + u);
  });
});
afterEach(() => { vi.restoreAllMocks(); newIsolate(); });

const E = (o = {}) => ({ ...env, ORIGIN: "https://zyperos.com", GITHUB_WEBHOOK_SECRET: SECRET, GITHUB_TOKEN: "t", REPO: "tarikbc/ZyperOS", DISCORD_TOKEN: "bot", EMAIL: box, ...o });
const rel = (tag, o = {}) => ({ tag_name: tag, prerelease: tag.includes("-rc."), draft: false, published_at: new Date().toISOString(), body: "", ...o });
async function told(release, { id = "r" + (++delivery), action = "published", e = E() } = {}) {
  const body = JSON.stringify({ action, release }), enc = new TextEncoder();
  const k = await crypto.subtle.importKey("raw", enc.encode(SECRET), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  const sig = "sha256=" + [...new Uint8Array(await crypto.subtle.sign("HMAC", k, enc.encode(body)))].map(b => b.toString(16).padStart(2, "0")).join("");
  return worker.fetch(new Request("https://zyperos.com/board/hooks/github", { method: "POST", body, headers: { "X-GitHub-Event": "release", "X-GitHub-Delivery": id, "X-Hub-Signature-256": sig } }), e, { waitUntil() {} });
}
let pull = 100;
// An item whose fix is merged, with its followers
async function fixed(followers = [], { sha = "sha" + pull, ...o } = {}) {
  const id = await request({ status: "progress", kind: "bug", ...o });
  await run("INSERT INTO prs (number, request_id, rel, state, merge_sha, merged_at) VALUES (?, ?, 'fixes', 'merged', ?, 1)", pull++, id, sha);
  for (const p of followers) await run("INSERT INTO follows (request_id, person_id) VALUES (?, ?)", id, p);
  return id;
}
const onDiscord = async (name, did) => { const p = await person(name); await run("INSERT INTO identities (provider, provider_id, person_id) VALUES ('discord', ?, ?)", did, p); return p; };
const byMail = (name, o = {}) => person(name, { email: `${name}@example.com`, ...o });
const work = async v => JSON.parse((await one("SELECT value FROM settings WHERE key = ?", "release_work:" + v)).value);
const status = async id => (await one("SELECT status FROM requests WHERE id = ?", id)).status;
const later = (e = E(), t = 15 * MIN) => mailUpdates(e, Date.now() + t);

describe("GitHub's request", () => {
  it("writes the release down with the delivery's number, asks GitHub nothing and moves nothing", async () => {
    const id = await fixed([await person("fan")]);
    expect((await told(rel("v1.1.3"), { id: "one" })).status).toBe(200);
    expect(asked).toBe(0);
    expect(await status(id)).toBe("progress");
    expect(await all("SELECT * FROM updates")).toEqual([]);
    expect(await work("1.1.3")).toMatchObject({ tag: "v1.1.3", pre: false, step: "start", todo: [], n: 0 });
    expect(await one("SELECT value FROM settings WHERE key = 'versions'")).toEqual({ value: "1.1.3" });
    expect(await one("SELECT COUNT(*) AS n FROM webhook_deliveries WHERE id = 'one'")).toEqual({ n: 1 });
  });
  it("cut short before that, its number is not seen, and the same one again does the work", async () => {
    const id = await fixed(), log = vi.spyOn(console, "error").mockImplementation(() => {});
    const DB = { prepare: sql => env.DB.prepare(sql), batch: async () => { throw new Error("cut short"); } };
    expect((await told(rel("v1.1.3"), { id: "one", e: E({ DB }) })).status).toBe(500);
    expect(log).toHaveBeenCalled();
    expect(await one("SELECT COUNT(*) AS n FROM webhook_deliveries")).toEqual({ n: 0 });
    await told(rel("v1.1.3"), { id: "one" });
    await releaseTicks(E());
    expect(await status(id)).toBe("released");
  });
  it("keeps the versions a bug can be found on: an older release told late changes nothing", async () => {
    const kept = async () => (await one("SELECT value FROM settings WHERE key = 'versions'")).value;
    await told(rel("v1.1.3")); await told(rel("v1.1.4-rc.1")); await told(rel("v1.1.2"));
    expect(await kept()).toBe("1.1.3,1.1.4-rc.1");
    await told(rel("v1.1.4"));
    expect(await kept()).toBe("1.1.4");
  });
  it("test, cores and draft releases, and GitHub's other words for a release, begin nothing", async () => {
    await told(rel("test/v1.1.3")); await told(rel("cores-2026-12")); await told(rel("v1.1.3", { draft: true })); await told(rel("v1.1.3"), { action: "released" });
    expect(await all("SELECT key FROM settings WHERE key LIKE 'release_%'")).toEqual([]);
    expect(await releasePart(E())).toBe(false);
  });
});

describe("the parts", () => {
  it("80 items go over the ticks, few at each, and the season ends once, after the last", async () => {
    const fan = await byMail("fan"), ids = [];
    for (let i = 0; i < 80; i++) ids.push(await fixed(i < 5 ? [fan] : [], { sha: "sha" + i }));
    const open = await fixed([], { sha: "notyet" });
    await run("INSERT INTO prs (number, request_id, rel, state) VALUES (9999, ?, 'fixes', 'open')", open);
    await told(rel("v1.1.3"));
    let ticks = 0, before = 0;
    for (;;) {
      asked = 0;
      if (!(await releasePart(E()))) break;
      ticks++;
      const s = await work("1.1.3"), moved = (await one("SELECT COUNT(*) AS n FROM requests WHERE status = 'released'")).n;
      expect(moved - before).toBeLessThanOrEqual(PART.items);
      expect(asked).toBeLessThanOrEqual(PART.asks + 2);
      if (s.step === "items") { expect(s).toMatchObject({ n: moved, total: 80 }); expect(await one("SELECT 1 AS x FROM settings WHERE key = 'thanks:1.1.3'")).toBe(null); }
      before = moved;
    }
    // 10 of items, the close, the letters
    expect(ticks).toBe(12);
    for (const id of ids) expect(await status(id)).toBe("released");
    expect(await status(open)).toBe("progress");
    expect(compares).toHaveLength(80);
    expect(await work("1.1.3")).toMatchObject({ step: "done", n: 80, total: 80, todo: [], stuck: [] });
    expect(await one("SELECT value FROM settings WHERE key = 'thanks:1.1.3'")).toEqual({ value: "[]" });
  });
  it("one that the release does not have is looked at and stays; one merge of several items is asked for once", async () => {
    const no = await fixed([], { sha: "notinit" }), a = await fixed([], { sha: "same" }), b = await fixed([], { sha: "same" });
    await told(rel("v1.1.3")); await releaseTicks(E());
    expect([await status(no), await status(a), await status(b)]).toEqual(["progress", "released", "released"]);
    expect(compares.sort()).toEqual(["notinit", "same"]);
    expect(await work("1.1.3")).toMatchObject({ n: 3, total: 3 });
  });
  it("a merge that GitHub tells of while the parts run is told with the release", async () => {
    const fan = await onDiscord("fan", RID), a = await fixed([fan]), b = await fixed([fan]);
    await told(rel("v1.1.3")); await run("UPDATE prs SET state = 'open' WHERE request_id = ?", b);
    await releasePart(E());
    await run("UPDATE prs SET state = 'merged' WHERE request_id = ?", b);
    const { advance } = await import("../src/github.js");
    await advance(E(), null, b, [{ tag: "v1.1.3", pre: false, at: Date.now() }], {});
    expect(dms).toEqual([]);
    await releaseTicks(E());
    expect(await status(b)).toBe("released");
    expect(dms).toHaveLength(1);
    for (const id of [a, b]) expect(dms[0].content).toContain(`(<https://zyperos.com/board/${id}>)`);
  });
});

describe("what a release posts in #general", () => {
  const server = () => E({ DISCORD_GUILD_ID: "G", DISCORD_GENERAL_ID: "GEN" });
  const nine = day => worker.scheduled({ scheduledTime: Date.UTC(2027, 0, day, 9, 0) }, server(), { waitUntil() {} });
  it("150 items by 60 people are one post, with each person once and the version's page", async () => {
    const people = [];
    for (let i = 0; i < 60; i++) people.push(await onDiscord("p" + i, String(500000000000000000n + BigInt(i))));
    for (let i = 0; i < 150; i++) await fixed([people[i % 60]], { kind: "idea", person_id: people[i % 60], title: "Idea " + i, sha: "s" + i });
    // Enough for a new rank at the release, and one that waited since before it
    await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) SELECT id, 590, 'answer', 'x', 'ok', 1 FROM people");
    await run("INSERT INTO shouts (person_id, kind, ref, text, created_at) VALUES (?, 'toy', 'old', 'got the **Collar Tag**!', 1)", people[7]);
    await told(rel("v1.1.3")); await releaseTicks(server());
    expect((await work("1.1.3")).step).toBe("done");
    expect(posts).toHaveLength(1);
    expect(posts[0]).toMatch(/^\*\*1\.1\.3 is out!\*\* https:\/\/zyperos\.com\/board\/v\/1\.1\.3\n/);
    const who = posts[0].match(/<@\d+>/g);
    expect(new Set(who).size).toBe(who.length);
    expect(who.length).toBeGreaterThan(50);
    expect(posts[0].length).toBeLessThanOrEqual(2000);
    // The page it leads to is there, and says that the version is out
    const { call } = await import("./helpers.js"), v = await call("/board/v/1.1.3");
    expect([v.status, (await v.text()).includes("Released. What was planned for 1.1.3, and what came in it.")]).toEqual([200, true]);
    // Nothing is left for the days after it
    for (const day of [2, 3, 4]) await nine(day);
    expect(posts).toHaveLength(1);
    // And one message for each person
    expect(dms).toHaveLength(60);
  }, 120000);
  // The words that were approved for 1.1.3, whole: a change of one letter is seen here
  describe("its words", () => {
    const did = i => String(700000000000000000n + BigInt(i));
    // n people who helped, the first with the most bones; over: what is different for one of them
    const helpers = async (n, over = {}) => {
      const ids = [];
      for (let i = 0; i < n; i++) {
        const o = over[i] || {}, p = o.name ? await person(o.name) : await onDiscord("p" + i, did(i));
        await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, ?, 'answer', 'x', 'ok', 1)", p, 1000 - i);
        if (o.quiet) await run("UPDATE people SET shoutouts = 0 WHERE id = ?", p);
        ids.push(p);
      }
      return ids;
    };
    const post = async () => { await told(rel("v1.1.3")); await releaseTicks(server()); expect(posts).toHaveLength(1); return posts[0]; };
    const HEAD = "**1.1.3 is out!** https://zyperos.com/board/v/1.1.3\n", END = "\nThe next season starts now.";
    it("one person", async () => {
      await helpers(1);
      expect(await post()).toBe(`${HEAD}Thanks to the person who helped this season. The Gold Ball goes to <@${did(0)}>.${END}`);
      expect(mentions).toEqual([{ users: [did(0)] }]);
    });
    it("several: the top 3 have the Gold Ball, and the others are thanked, each once; one with no Discord is a name in bold", async () => {
      await helpers(6, { 4: { name: "kai_*" } });
      expect(await post()).toBe(`${HEAD}Thanks to the 6 people who helped this season. The Gold Ball goes to <@${did(0)}>, <@${did(1)}> and <@${did(2)}>. Thanks also to <@${did(3)}>, **kai\\_\\*** and <@${did(5)}>.${END}`);
      expect(mentions).toEqual([{ users: [0, 1, 2, 3, 5].map(did) }]);
    });
    it("more than one post holds: the list is cut, and says how many more", async () => {
      await helpers(90);
      const named = Array.from({ length: 60 }, (_, i) => `<@${did(i + 3)}>`).join(", ");
      const text = await post();
      expect(text).toBe(`${HEAD}Thanks to the 90 people who helped this season. The Gold Ball goes to <@${did(0)}>, <@${did(1)}> and <@${did(2)}>. Thanks also to ${named} and 27 more.${END}`);
      expect(text.length).toBeLessThanOrEqual(2000);
      expect(mentions[0].users).toHaveLength(63);
    });
    it("long names are cut by the length of the post", async () => {
      await helpers(60, Object.fromEntries(Array.from({ length: 60 }, (_, i) => [i, { name: `${"_".repeat(37)}${100 + i}` }])));
      const text = await post(), more = Number(text.match(/ and (\d+) more\.\nThe next season starts now\.$/)[1]);
      expect(text.length).toBeLessThanOrEqual(2000);
      expect(text.match(/\*\*(?:\\_)+\d+\*\*/g)).toHaveLength(60 - more);
      expect(mentions).toEqual([{ users: [] }]);
    });
    it("who wants no mention is counted and not named, in the top 3 too", async () => {
      await helpers(5, { 1: { quiet: true }, 4: { quiet: true } });
      expect(await post()).toBe(`${HEAD}Thanks to the 5 people who helped this season. The Gold Ball goes to <@${did(0)}> and <@${did(2)}>. Thanks also to <@${did(3)}>.${END}`);
      expect(mentions).toEqual([{ users: [0, 2, 3].map(did) }]);
    });
    it("nobody of the top 3 wants a mention", async () => {
      await helpers(4, { 0: { quiet: true }, 1: { quiet: true }, 2: { quiet: true } });
      expect(await post()).toBe(`${HEAD}Thanks to the 4 people who helped this season. Thanks to <@${did(3)}>.${END}`);
    });
  });
  it("what may not be said yet is not in it, and has its line in a later day's post: a rank on hold, and a young account's", async () => {
    const a = await onDiscord("held", RID), y = await onDiscord("young", "333333333333333333"), DAY = 24 * HOUR, t = Date.now();
    await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, 30, 'answer', 'x', 'ok', 1)", a);
    await run("UPDATE people SET seasoned_at = ? WHERE id = ?", t + 2 * DAY, y);
    await queueShout(server(), null, a, "rank", "Tracker", "is a **Tracker** now!", 7 * DAY);
    await queueShout(server(), null, a, "toy", "duck", "found a secret toy!");
    await queueShout(server(), null, y, "toy", "tag", "got the **Collar Tag**!");
    await told(rel("v1.1.3")); await releaseTicks(server());
    expect(posts).toHaveLength(1);
    await dailyPost(server(), t + DAY); expect(posts).toHaveLength(1);
    await dailyPost(server(), t + 3 * DAY); await dailyPost(server(), t + 8 * DAY); await dailyPost(server(), t + 9 * DAY);
    expect(posts.slice(1)).toEqual(["<@333333333333333333> got the **Collar Tag**!", `<@${RID}> is a **Tracker** now!`]);
  });
  // What the live Board holds when this code comes to it: lines that waited for a day of their own
  it("lines that wait from before the day's post: no tick but the 09:00 UTC one says them, in one post, and a release before it in none", async () => {
    const wait = async () => {
      const a = await onDiscord("busy", RID), y = await onDiscord("young", "333333333333333333"), [, m] = await signedIn("tarik", { github: "tarikbc", maint: true });
      await run("UPDATE people SET seasoned_at = 9e15 WHERE id = ?", y);
      for (let i = 0; i < 60; i++) await run("INSERT INTO shouts (person_id, kind, ref, text, created_at) VALUES (?, 'shipped', ?, ?, 1)", a, `${a}:req:${i}`, `'s idea **Idea ${i}** shipped in 1.1.2! 40 bones and the Frisbee.`);
      await run("INSERT INTO shouts (person_id, kind, ref, text, created_at, not_before) VALUES (?, 'rank', ?, 'is a **Tracker** now!', 1, 9e15)", a, `${a}:Tracker`);
      for (const p of [y, m]) await run("INSERT INTO shouts (person_id, kind, ref, text, created_at) VALUES (?, 'toy', ?, 'got the **Collar Tag**!', 1)", p, `${p}:tag`);
      return a;
    };
    const tick = (day, h, min) => worker.scheduled({ scheduledTime: Date.UTC(2027, 0, day, h, min) }, server(), { waitUntil() {} });
    await wait();
    await tick(2, 8, 45); await tick(2, 9, 15); await tick(2, 15, 0);
    expect(posts).toEqual([]);
    vi.spyOn(Date, "now").mockReturnValue(Date.UTC(2027, 0, 3, 9, 0)); await nine(3);
    expect(posts).toHaveLength(1);
    const lines = posts[0].split("\n");
    expect([lines[0], lines[1], posts[0].length <= 1800]).toEqual(["**News from the Pack**", `- <@${RID}>'s idea **Idea 0** shipped in 1.1.2! 40 bones and the Frisbee.`, true]);
    expect(mentions).toEqual([{ users: [RID] }]);
    vi.spyOn(Date, "now").mockReturnValue(Date.UTC(2027, 0, 4, 9, 0)); await nine(4);
    expect(posts).toHaveLength(2);
    expect(posts[1].split("\n")[1]).toContain(`**Idea ${lines.length - 1}**`);
    await wipe(); posts = [];
    const a = await wait();
    await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, 30, 'answer', 'x', 'ok', 1)", a);
    await told(rel("v1.1.3")); await releaseTicks(server()); await nine(5);
    expect(posts).toHaveLength(1);
    expect(posts[0]).toMatch(/^\*\*1\.1\.3 is out!\*\*/);
  });
  it("told again after its end, for an item that was left: no second post, and the news since the release keep their day", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const p = await onDiscord("rep", RID), id = await fixed([], { person_id: p });
    await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, 30, 'answer', 'x', 'ok', 1)", p);
    silent.add((await one("SELECT merge_sha AS s FROM prs WHERE request_id = ?", id)).s);
    await told(rel("v1.1.3")); await releaseTicks(server());
    expect([(await work("1.1.3")).stuck, posts.length]).toEqual([[id], 1]);
    await queueShout(server(), null, p, "toy", "duck", "found a secret toy!");
    silent.clear(); await told(rel("v1.1.3")); await releaseTicks(server());
    expect([await status(id), posts.length]).toEqual(["released", 1]);
    await nine(2);
    expect(posts.slice(1)).toEqual([`<@${RID}> found a secret toy!`]);
  });
  it("the day's post waits while a release's items move", async () => {
    const p = await onDiscord("rep", RID);
    for (let i = 0; i < 20; i++) await fixed([], { sha: "w" + i });
    await run("INSERT INTO shouts (person_id, kind, ref, text, created_at) VALUES (?, 'toy', 'old', 'got the **Collar Tag**!', 1)", p);
    await told(rel("v1.1.3")); await releasePart(server());
    await nine(2);
    expect(posts).toEqual([]);
  });
});

describe("what a person gets for a release", () => {
  it("their bones, toys and rank are in the release's one message, and one line on the bell", async () => {
    const [cookie, rep] = await signedIn("rep");
    await run("INSERT INTO identities (provider, provider_id, person_id) VALUES ('discord', ?, ?)", RID, rep);
    for (const t of ["One", "Two", "Three"]) await fixed([rep], { kind: "idea", person_id: rep, title: t });
    await told(rel("v1.1.3")); await releaseTicks(E());
    expect(dms).toHaveLength(1);
    expect(dms[0].content).toContain("Thank you for your help with 1.1.3. Your bones: 120. New toys: Frisbee, Gold Ball. Your rank: Barker.");
    // The bell counts the release once
    const { currentPerson } = await import("../src/auth/session.js"), { call } = await import("./helpers.js");
    expect((await currentPerson(new Request("https://zyperos.com/board", { headers: { cookie } }), E())).unread).toBe(1);
    const t = await (await call("/board/updates", { cookie })).text();
    expect(t.match(/<li class="unseen"/g)).toHaveLength(1);
    expect(t).toContain("1.1.3 is out, with news on 3 posts");
    expect(t).toContain('href="/board/v/1.1.3"');
    for (const x of ["One", "Two", "Three", "Your bones: 120."]) expect(t).toContain(x);
  });
  it("by email too, in the reader's language", async () => {
    const rep = await byMail("rep");
    await run("UPDATE people SET lang = 'de' WHERE id = ?", rep);
    for (const t of ["One", "Two"]) await fixed([rep], { kind: "idea", person_id: rep, title: t });
    await told(rel("v1.1.3")); await releaseTicks(E()); await later();
    expect(box.sent).toHaveLength(1);
    expect(box.sent[0].text).toContain("Goldener Ball");
    expect(box.sent[0].html).toContain("Goldener Ball");
  });
  it("who follows none of its items has it on the bell, with no message", async () => {
    const dev = await onDiscord("dev", RID);
    await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, 30, 'pr_merged', 'pr:1', 'ok', 1)", dev);
    await fixed();
    await told(rel("v1.1.3")); await releaseTicks(E());
    expect(dms).toEqual([]);
    expect(await all("SELECT text, request_id, seen FROM updates WHERE person_id = ?", dev)).toEqual([{ text: "Thank you for your help with 1.1.3. Your bones: 30. New toys: Gold Ball. Your rank: Pup.", request_id: null, seen: 0 }]);
  });
});

// 1.1.3-rc.1: its tag is on 571388c51. Pull request 1647's last commit, 7daabff77, is in it;
// 1647's merge into main, 60233c8e6, is beside it, and GitHub's compare says "diverged"
describe("a tag beside the merge", () => {
  const MERGE = "not60233c8e6", HEAD = "7daabff77", RC = "v1.1.3-rc.1";
  const merged = (o = {}) => ({ state: "closed", merged: true, merge_commit_sha: MERGE, head: { sha: HEAD }, ...o });
  const pr = async (n, id) => run("UPDATE prs SET number = ? WHERE request_id = ?", n, id);

  it("has the pull request by its own last commit: its items are ready to test, and GitHub is asked for it once", async () => {
    const fan = await onDiscord("fan", RID), a = await fixed([fan], { sha: MERGE }), b = await fixed([fan], { sha: MERGE });
    await pr(1647, a); await pr(1647, b); pulls[1647] = merged();
    await told(rel(RC)); await releaseTicks(E());
    expect([await status(a), await status(b)]).toEqual(["ready", "ready"]);
    expect(compares).toEqual([MERGE, HEAD]);
    expect(asked).toBe(5); // two compares, one pull request, one message on Discord (its channel, then its words)
    expect(dms).toHaveLength(1);
  });
  it("never by the last commit of one that was not merged, or that GitHub has with another merge", async () => {
    const open = await fixed([], { sha: MERGE }), closed = await fixed([], { sha: MERGE }), other = await fixed([], { sha: MERGE }), gone = await fixed([], { sha: MERGE });
    await pr(1, open); await pr(2, closed); await pr(3, other); await pr(4, gone);
    pulls[1] = merged({ state: "open", merged: false }); pulls[2] = merged({ merged: false }); pulls[3] = merged({ merge_commit_sha: "another" });
    await told(rel(RC)); await releaseTicks(E());
    for (const id of [open, closed, other, gone]) expect(await status(id)).toBe("progress");
    expect(compares).not.toContain(HEAD);
    // Closed on the Board too: it is no fix of the item, and GitHub is not asked
    const shut = await fixed([], { sha: MERGE }); await pr(5, shut); await run("UPDATE prs SET state = 'closed', merge_sha = NULL WHERE number = 5"); pulls[5] = merged();
    await told(rel("v1.1.3-rc.2")); await releaseTicks(E());
    expect(await status(shut)).toBe("progress");
  });
  it("a squash: the merge alone counts, since the last commit is in no tag", async () => {
    const inIt = await fixed([], { sha: "squashed" }), after = await fixed([], { sha: "notsquashed" });
    await pr(10, inIt); await pr(11, after);
    pulls[10] = merged({ merge_commit_sha: "squashed", head: { sha: "notabranch" } }); pulls[11] = merged({ merge_commit_sha: "notsquashed", head: { sha: "notabranch" } });
    await told(rel(RC)); await releaseTicks(E());
    expect([await status(inIt), await status(after)]).toEqual(["ready", "progress"]);
  });
  it("every fix of an item has to be in the tag, and one merged after the release is not asked about", async () => {
    const two = await fixed([], { sha: "in" }), late = await fixed([], { sha: MERGE });
    await run("INSERT INTO prs (number, request_id, rel, state, merge_sha, merged_at) VALUES (20, ?, 'fixes', 'merged', 'notthere', 1)", two); pulls[20] = merged({ merge_commit_sha: "notthere", head: { sha: "notthereeither" } });
    await pr(21, late); await run("UPDATE prs SET merged_at = ? WHERE number = 21", Date.now() + HOUR); pulls[21] = merged();
    await told(rel(RC)); await releaseTicks(E());
    expect([await status(two), await status(late)]).toEqual(["progress", "progress"]);
    expect(compares).not.toContain(HEAD);
  });
  it("no answer about the pull request: tried again, and not taken for a no", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const id = await fixed([], { sha: MERGE }); await pr(1647, id); pulls[1647] = merged();
    silent.add(HEAD);
    await told(rel(RC)); await releasePart(E());
    expect(await status(id)).toBe("progress");
    silent.clear(); await releaseTicks(E());
    expect(await status(id)).toBe("ready");
  });
  // A release whose parts ended before this rule: its row is taken away and the event sent again (README.md, "Forget a release")
  for (const tag of [RC, "v1.1.3"]) it(`${tag} worked again: only what had not moved moves, no note and no bone twice`, async () => {
    const rep = await onDiscord("rep", RID), dev = await person("dev"), final = tag === "v1.1.3";
    const had = await fixed([rep], { person_id: rep }), left = await fixed([rep], { person_id: rep, sha: MERGE });
    await pr(30, had); await pr(1647, left);
    for (const n of [30, 1647]) await run("INSERT INTO bones (person_id, amount, kind, ref, status, created_at) VALUES (?, 30, 'pr_merged', ?, 'ok', 1)", dev, `pr:${n}`);
    const again = async () => { await run("DELETE FROM settings WHERE key = ?", "release_work:" + tag.slice(1)); await told(rel(tag, { body: "## Please test\n\n1. **Start.** It starts.\n" }), { id: "same" }); await releaseTicks(E()); };
    const now = async () => ({ items: await all("SELECT id, status, ready_in, released_in, step_at FROM requests ORDER BY id"), events: await all("SELECT request_id, text FROM events ORDER BY id"), notes: await all("SELECT person_id, request_id, text, sent FROM updates ORDER BY id"),
      bones: await all("SELECT person_id, kind, ref, amount, status, season FROM bones ORDER BY id"), toys: await all("SELECT person_id, toy FROM toys ORDER BY person_id, toy"), tests: await all("SELECT version, n FROM tests"), runs: await all("SELECT version FROM runs"), dms: dms.length });
    // As the old rule left it: GitHub gives no pull request, so the merge alone counts
    await again();
    expect([await status(had), await status(left)]).toEqual([final ? "released" : "ready", "progress"]);
    const before = await now();
    expect(before.dms).toBe(1);
    pulls[1647] = merged(); await again();
    const moved = await now();
    expect(moved.items.find(x => x.id === had)).toEqual(before.items.find(x => x.id === had));
    expect(await status(left)).toBe(final ? "released" : "ready");
    expect(moved.dms).toBe(2);
    expect(dms[1].content).toContain(`/board/${left}`);
    expect(dms[1].content).not.toContain(`/board/${had}`);
    expect(moved.notes.filter(n => n.request_id === had)).toEqual(before.notes.filter(n => n.request_id === had));
    expect(moved.notes.filter(n => n.request_id === left)).toHaveLength(1);
    // Bones: the final's, once for each item and pull request. A test version gives none
    expect(moved.bones.filter(b => b.kind === "bug_fixed" || b.kind === "pr_released")).toHaveLength(final ? 4 : 0);
    expect([moved.tests, moved.runs]).toEqual([before.tests, before.runs]);
    await again();
    expect(await now()).toEqual(moved);
  });
});

describe("twice, or cut short", () => {
  // The whole state that a release leaves
  const state = async () => ({
    items: await all("SELECT id, status, ready_in, released_in FROM requests ORDER BY id"),
    events: await all("SELECT request_id, text, step FROM events WHERE text LIKE 'Released%' ORDER BY request_id"),
    updates: await all("SELECT person_id, request_id, text, sent FROM updates ORDER BY person_id, request_id"),
    bones: await all("SELECT person_id, kind, ref, amount, status, season FROM bones ORDER BY person_id, kind, ref"),
    toys: await all("SELECT person_id, toy FROM toys ORDER BY person_id, toy"),
    shouts: await all("SELECT kind, ref, text FROM shouts ORDER BY kind, ref"),
    ranks: await all("SELECT id, rank_role FROM people ORDER BY id"),
    thanks: await one("SELECT value FROM settings WHERE key = 'thanks:1.1.3'"),
    work: (({ step, n, total, stuck, todo }) => ({ step, n, total, stuck, todo }))(await work("1.1.3")),
  });
  const server = (o = {}) => E({ DISCORD_GUILD_ID: "G", DISCORD_GENERAL_ID: "GEN", ...o });
  const postsNow = async () => (await all("SELECT text, sent_at FROM shouts ORDER BY kind, ref")).map(s => ({ text: s.text, is: s.sent_at === null ? "waits" : s.sent_at > 0 ? "sent" : "cut" }));
  async function scene() {
    await run("INSERT INTO settings (key, value) VALUES ('discord_roles', ?)", JSON.stringify({ Fetcher: "RF", season: "RS" }));
    const rep = await onDiscord("rep", RID), dev = await person("dev"), tester = await person("tester");
    const a = await fixed([rep, dev], { kind: "idea", person_id: rep, title: "An idea" }), b = await fixed([], { origin_provider: "discord", origin_id: ORIGIN });
    const n = (await one("SELECT number FROM prs WHERE request_id = ?", a)).number;
    const bone = (p, kind, ref, amount, st = "ok", why = null) => run("INSERT INTO bones (person_id, amount, kind, ref, status, reason, created_at) VALUES (?, ?, ?, ?, ?, ?, 1)", p, amount, kind, ref, st, why);
    await bone(dev, "pr_merged", `pr:${n}`, 30); await bone(rep, "answer", "x", 200); await bone(tester, "verify", `req:${a}`, 5, "held", "proof");
    await told(rel("v1.1.3"));
    return { a, b, rep, dev };
  }
  it("wherever a tick is cut short, the next ones end in the same state, with nothing given or told twice", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const { rep } = await scene();
    await releaseTicks(server());
    const whole = { ...(await state()), roles }, off = s => JSON.stringify(s).replace(/"(id|person_id|request_id)":\d+/g, '"$1":0').replace(/(req|pr):\d+/g, "$1:0").replace(/\d+:(req|pr)/g, "0:$1");
    expect(whole.work).toEqual({ step: "done", n: 2, total: 2, stuck: [], todo: [] });
    expect(whole.toys.filter(t => t.person_id === rep).map(t => t.toy)).toEqual(["frisbee", "gold"]);
    expect(roles).toEqual({ [RID]: ["RF", "RS"] });
    expect((await postsNow()).map(s => s.is)).toEqual(["sent"]);
    expect(posts).toHaveLength(1);
    let cuts = 0, unsure = 0;
    for (let at = 1; at < 300; at++) {
      await wipe(); dms = []; posts = []; roles = {};
      await scene();
      const d = ending(at);
      let t = Date.now();
      // The ticks go on until the end comes in one of them
      try { while (!d.over() && await releasePart(server({ DB: d.DB }), t)) t += 15 * MIN; } catch {}
      if (!d.over()) break;
      cuts++;
      for (let i = 0; i < 30 && await releasePart(server(), t += 15 * MIN); i++);
      expect(off({ ...(await state()), roles }), `cut after ${at} queries`).toBe(off(whole));
      for (const to of [RID, ORIGIN]) expect(dms.filter(m => m.to === to).length, `messages after ${at}`).toBeLessThanOrEqual(1);
      // In #general each is there once, or it is said that nobody knows
      const said = await postsNow(), cut = said.filter(s => s.is === "cut").length;
      expect(posts.length, `posts after ${at}`).toBeLessThanOrEqual(1);
      expect(new Set(posts).size).toBe(posts.length);
      expect(said.filter(s => s.is === "waits")).toEqual([]);
      expect(posts.length).toBeGreaterThanOrEqual(1 - cut);
      await countCutShouts(server(), Date.now() + 20 * MIN);
      expect(await one("SELECT value FROM settings WHERE key = 'shouts_cut'")).toEqual(cut ? { value: String(cut) } : null);
      unsure += cut;
    }
    expect(unsure).toBeGreaterThan(0);
    // It went through a whole release, query by query
    expect(cuts).toBeGreaterThan(40);
  }, 120000);
  it("a reporter with no account whose items could not be read is still told, at the next tick", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    await scene();
    const DB = { prepare: sql => { if (sql.startsWith("SELECT id, title, lang, status")) throw new Error("cut short"); return env.DB.prepare(sql); }, batch: l => env.DB.batch(l) };
    let t = Date.now();
    await expect((async () => { while (await releasePart(E({ DB }), t)) t += 15 * MIN; })()).rejects.toThrow("cut short");
    expect(dms.filter(m => m.to === ORIGIN)).toEqual([]);
    for (let i = 0; i < 5 && await releasePart(E(), t += 15 * MIN); i++);
    expect(dms.filter(m => m.to === ORIGIN)).toHaveLength(1);
    expect((await work("1.1.3")).step).toBe("done");
  });
  it("the event again, at once and days later, and with the same number, changes nothing", async () => {
    await scene();
    await told(rel("v1.1.3"), { id: "same" }); await told(rel("v1.1.3"), { id: "same" });
    await releasePart(E());
    await told(rel("v1.1.3"));
    await releaseTicks(E());
    const before = await state(), sent = dms.length;
    await told(rel("v1.1.3"), { id: "same" }); await told(rel("v1.1.3"));
    expect(await releasePart(E())).toBe(false);
    expect(await state()).toEqual(before);
    expect(dms).toHaveLength(sent);
  });
  it("two ticks at once: one does the part", async () => {
    const { rep } = await scene();
    for (let i = 0; i < 6; i++) await Promise.all([releasePart(E()), releasePart(E())]);
    await releaseTicks(E());
    expect((await work("1.1.3")).step).toBe("done");
    expect(await all("SELECT request_id FROM updates WHERE person_id = ? AND request_id IS NOT NULL", rep)).toHaveLength(1);
    expect(await all("SELECT id FROM updates WHERE person_id = ? AND request_id IS NULL", rep)).toHaveLength(1);
    expect(dms.map(m => m.to).sort()).toEqual([RID, ORIGIN]);
  });
  it("a tick that still runs is left alone, and one that was cut short is taken over", async () => {
    await scene();
    const s = await work("1.1.3"), t = Date.now();
    await run("UPDATE settings SET value = ? WHERE key = 'release_work:1.1.3'", JSON.stringify({ ...s, busy: t }));
    expect(await releasePart(E(), t + MIN)).toBe(false);
    expect(await releasePart(E(), t + 15 * MIN)).toBe(true);
  });
  it("a test version and then the final: ready, then released, each told once, the run made and the season ended once", async () => {
    const fan = await onDiscord("fan", RID), id = await fixed([fan]);
    await told(rel("v1.1.3-rc.1", { published_at: new Date(Date.now() - HOUR).toISOString(), body: "Words\n\n## Please test\n\n1. **Start.** It starts.\n2. **Sleep.** It sleeps.\n\n## Other\n\n3. **No.** Not a test.\n" }));
    await told(rel("v1.1.3"));
    expect((await one("SELECT value FROM settings WHERE key = 'release_notes:1.1.3-rc.1'")).value).not.toContain("Words");
    await releaseTicks(E());
    expect(await one("SELECT status, ready_in, released_in FROM requests WHERE id = ?", id)).toEqual({ status: "released", ready_in: "1.1.3-rc.1", released_in: "1.1.3" });
    expect((await all("SELECT text FROM updates ORDER BY id")).map(u => u.text)).toEqual(["Ready to test in 1.1.3-rc.1. Install it, then tell us if it works.", "Released in 1.1.3."]);
    expect(dms).toHaveLength(2);
    expect(await all("SELECT version, title FROM tests ORDER BY n")).toEqual([{ version: "1.1.3-rc.1", title: "Start" }, { version: "1.1.3-rc.1", title: "Sleep" }]);
    expect(await all("SELECT key FROM settings WHERE key LIKE 'thanks:%' OR key LIKE 'release_notes:%'")).toEqual([{ key: "thanks:1.1.3" }]);
  });
  it("two finals: an item is of the first that has it, and each ends its own season", async () => {
    const id = await fixed();
    await told(rel("v1.1.4")); await told(rel("v1.1.3", { published_at: new Date(Date.now() - HOUR).toISOString() }));
    await releaseTicks(E());
    expect(await one("SELECT released_in FROM requests WHERE id = ?", id)).toEqual({ released_in: "1.1.3" });
    expect((await all("SELECT key FROM settings WHERE key LIKE 'thanks:%' ORDER BY key")).map(x => x.key)).toEqual(["thanks:1.1.3", "thanks:1.1.4"]);
  });
});

describe("an item that GitHub does not answer for", () => {
  it("is tried on later ticks, then left to a person; the others go on, and Redeliver tries it again", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const fan = await person("fan"), bad = await fixed([fan], { sha: "mute" }), good = await fixed([fan]);
    silent.add("mute");
    await told(rel("v1.1.3"), { id: "same" });
    await releasePart(E());
    expect([await status(good), await status(bad)]).toEqual(["released", "progress"]);
    // Once in a tick
    expect(compares.filter(s => s === "mute")).toHaveLength(1);
    await releaseTicks(E());
    expect(compares.filter(s => s === "mute")).toHaveLength(PART.tries);
    expect(await work("1.1.3")).toMatchObject({ step: "done", n: 1, total: 2, stuck: [bad] });
    expect(await one("SELECT 1 AS x FROM settings WHERE key = 'thanks:1.1.3'")).toEqual({ x: 1 });
    const [, pid] = await signedIn("tarik", { github: "tarikbc", maint: true }), me = await one("SELECT * FROM people WHERE id = ?", pid);
    const room = await controlRoomWords(E({ GITHUB_TOKEN: "", DISCORD_TOKEN: "" }), { ...me, roles: new Set(["maint", "mod"]), github: "tarikbc" });
    expect(room.release_out).toMatchObject({ version: "1.1.3", need_a_person: [bad], items_done: 1, items: 2 });
    const st = room.stations.find(s => s.id === "release");
    expect(st).toMatchObject({ lamp: "warn", for_you: 1 });
    expect(st.says).toContain(`#${bad}`);
    silent.clear();
    await told(rel("v1.1.3"), { id: "same" });
    await releaseTicks(E());
    expect(await status(bad)).toBe("released");
    expect(await work("1.1.3")).toMatchObject({ step: "done", n: 2, stuck: [] });
    expect(await all("SELECT text FROM updates WHERE person_id = ?", fan)).toHaveLength(2);
  });
});

describe("a test version", () => {
  it("has its test run from the first part, before its items have all moved", async () => {
    for (let i = 0; i < 9; i++) await fixed();
    await told(rel("v1.1.3-rc.1", { body: "## Please test\n\n1. **Start.** It starts.\n" }));
    const DB = { prepare: sql => { if (/^UPDATE requests SET status|INTO events/.test(sql)) throw new Error("cut short"); return env.DB.prepare(sql); }, batch: l => env.DB.batch(l) };
    vi.spyOn(console, "error").mockImplementation(() => {});
    // Not one item moves in this tick, and the run is there
    await releasePart(E({ DB }));
    expect(await one("SELECT COUNT(*) AS n FROM requests WHERE status = 'ready'")).toEqual({ n: 0 });
    expect(await all("SELECT version, title FROM tests")).toEqual([{ version: "1.1.3-rc.1", title: "Start" }]);
    expect(await one("SELECT 1 AS x FROM settings WHERE key = 'release_notes:1.1.3-rc.1'")).toBe(null);
    await releaseTicks(E());
    expect(await one("SELECT COUNT(*) AS n FROM requests WHERE status = 'ready'")).toEqual({ n: 9 });
    expect(await all("SELECT version FROM tests")).toHaveLength(1);
  });
});

describe("a person stops the parts", () => {
  it("no part runs until the value is taken away, and the station says since when", async () => {
    const id = await fixed(), since = Date.UTC(2026, 11, 29, 9, 30);
    await told(rel("v1.1.3"));
    await run("INSERT OR REPLACE INTO settings (key, value) VALUES ('release_stopped', ?)", String(since));
    expect(await releasePart(E())).toBe(false);
    expect(await status(id)).toBe("progress");
    // Hours later there is no alarm: a person holds it
    const r = await controlRoomData(E({ GITHUB_TOKEN: "", DISCORD_TOKEN: "" }), null, Date.now() + 5 * HOUR), st = words(r).stations.find(s => s.id === "release");
    expect(st).toMatchObject({ lamp: "warn", line: "The parts of a release are stopped by hand since 2026-12-29 09:30 UTC." });
    expect(st.says).toContain("stopped by hand since 2026-12-29 09:30 UTC");
    expect(words(r).alarms.find(a => a.key === "parts").on).toBe(false);
    await run("DELETE FROM settings WHERE key = 'release_stopped'");
    await releaseTicks(E());
    expect(await status(id)).toBe("released");
  });
  it("is said with no release in work too", async () => {
    await run("INSERT INTO settings (key, value) VALUES ('release_stopped', '1000')");
    const r = await controlRoomData(E({ GITHUB_TOKEN: "", DISCORD_TOKEN: "" }), null);
    expect(r.by.release.lamp).toBe("warn");
    expect(words(r).stations.find(s => s.id === "release").says).toContain("stopped by hand since 1970-01-01");
  });
  it("a release that is forgotten ends there, and can be written down again", async () => {
    const id = await fixed();
    await told(rel("v1.1.3"));
    await run("DELETE FROM settings WHERE key IN ('release_work:1.1.3', 'release_notes:1.1.3')");
    expect(await releasePart(E())).toBe(false);
    expect(await status(id)).toBe("progress");
    await told(rel("v1.1.3")); await releaseTicks(E());
    expect(await status(id)).toBe("released");
  });
});

describe("the timer", () => {
  const tick = (o = {}, h = 12) => worker.scheduled({ scheduledTime: Date.UTC(2026, 11, 29, h, 15) }, E({ DISCORD_TOKEN: "", GITHUB_TOKEN: "", ...o }), { waitUntil() {} });
  it("does a part at each tick, and not while the Board saves its reads", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    const id = await fixed();
    await told(rel("v1.1.3"));
    const sum = n => run("INSERT INTO settings (key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value", dayKey(Date.now()), JSON.stringify({ n, h: 0, now: 0, last: 0 }));
    newIsolate(); await sum(3100000);
    await tick();
    expect(await work("1.1.3")).toMatchObject({ step: "start", busy: 0 });
    expect(await status(id)).toBe("progress");
    await sum(1000); newIsolate();
    await tick();
    expect(await status(id)).toBe("released");
  });
});

describe("what people hear", () => {
  it("one letter for a person with ten items, once all have moved, and a line for each on the bell", async () => {
    const fan = await byMail("fan"), ids = [];
    for (let i = 0; i < 10; i++) ids.push(await fixed([fan], { title: "Post number " + i }));
    await told(rel("v1.1.3"));
    await releasePart(E());
    expect((await one("SELECT COUNT(*) AS n FROM updates WHERE seen = 0")).n).toBe(PART.items);
    await later();
    expect(box.sent).toHaveLength(0);
    await releaseTicks(E());
    await later(); await later(E(), 7 * HOUR);
    expect(box.sent).toHaveLength(1);
    expect(box.sent[0].subject).toMatch(/^1\.1\.3 is out, with news on 10 posts: #/);
    for (const id of ids) for (const k of ["text", "html"]) expect(box.sent[0][k]).toContain(`https://zyperos.com/board/${id}`);
    expect(await all("SELECT id FROM updates WHERE person_id = ?", fan)).toHaveLength(10);
  });
  it("one message on Discord for a person and for a reporter with no account; one item keeps its own words", async () => {
    const many = await onDiscord("many", RID), single = await onDiscord("single", "333333333333333333"), ids = [];
    for (let i = 0; i < 3; i++) ids.push(await fixed(i ? [many] : [many, single], { origin_provider: "discord", origin_id: ORIGIN, title: "Post [x](y) " + i }));
    await told(rel("v1.1.3")); await releaseTicks(E());
    const to = did => dms.filter(m => m.to === did).map(m => m.content);
    expect(to(RID)).toHaveLength(1);
    expect(to(RID)[0]).toMatch(/is out, with news on 3 posts\n- \[#/);
    expect(to(RID)[0]).toContain("Post \\[x\\]\\(y\\) 2");
    expect(to(ORIGIN)).toHaveLength(1);
    for (const id of ids) expect(to(ORIGIN)[0]).toContain(`/board/${id}>`);
    expect(to(ORIGIN)[0]).toContain("Sign in to the Board with Discord");
    expect(to("333333333333333333")).toEqual([`Released in 1.1.3.\nhttps://zyperos.com/board/${ids[0]}`]);
  });
  it("what was seen on the bell meanwhile is left out", async () => {
    const fan = await onDiscord("fan", RID);
    await fixed([fan]); await told(rel("v1.1.3")); await releasePart(E());
    await run("UPDATE updates SET seen = 1");
    await releaseTicks(E());
    expect(dms).toEqual([]);
    expect(await one("SELECT sent FROM updates")).toEqual({ sent: 1 });
  });
  it("the letters of a day are 40 at most, 10 at a tick, and the rest go the next day", async () => {
    const id = await fixed();
    for (let i = 0; i < 45; i++) await run("INSERT INTO follows (request_id, person_id) VALUES (?, ?)", id, await byMail("p" + i));
    await told(rel("v1.1.3")); await releaseTicks(E());
    for (let i = 1; i <= 6; i++) { await later(E(), i * 15 * MIN); expect(box.sent).toHaveLength(Math.min(40, i * 10)); }
    await later(E(), 26 * HOUR);
    expect(box.sent).toHaveLength(45);
  });
});

describe("the Control Room", () => {
  const T = Date.UTC(2026, 11, 29, 12), snap = (release, o = {}) => ({ now: T, items: [], states: new Map(), linked: new Set(), bot: { day: 0, cap: 40 }, drafts: 0, reports: 0, posts: [], lastDay: {}, planned: ["1.1.4"], final: "1.1.3", gh: null, machines: [], events: [], release, ...o });
  const out = (o = {}) => releaseNow([{ key: "release_work:1.1.3", value: JSON.stringify({ tag: "v1.1.3", pre: false, at: 1, since: 1, went: T - 10 * MIN, step: "items", todo: [[50, 0]], n: 42, total: 82, stuck: [], tries: 0, busy: 0, ...o }) }]);
  const said = r => words(r).stations.find(s => s.id === "release"), alarm = r => words(r).alarms.find(a => a.key === "parts");
  it("says how far a release's items are while the parts run, with the station's own bar", () => {
    const r = line(snap(out()));
    expect(r.by.release).toMatchObject({ n: "1.1.3", lamp: "ok", lvl: 42 / 82 });
    expect(said(r)).toMatchObject({ value: "1.1.3", unit: "42 of 82 items done" });
    expect(said(r).says).toContain("1.1.3 is out: 42 of 82 items done.");
    expect(alarm(r).on).toBe(false);
    // A test version's run came first, so after its items only the messages are left
    expect(said(line(snap(out({ step: "close" })))).says).toContain("the season's end");
    expect(said(line(snap(out({ step: "close", pre: true })))).says).not.toContain("the season's end");
    // Done: the station is of the next release again
    expect(line(snap(out({ step: "done", n: 82 }))).by.release).toMatchObject({ n: "1.1.4", lamp: "ok" });
  });
  it("is red with its alarm when the number stands still for an hour, and ends when the parts go on or are done", () => {
    const still = o => line(snap(out({ went: T - ALARM.partsMin * MIN, ...o })));
    const r = still();
    expect(r.by.release.lamp).toBe("bad");
    expect(alarm(r)).toMatchObject({ on: true, level: "bad", station: "release", detail: "1.1.3: 42 of 82 items done, nothing new for 1 hour" });
    expect(line(snap(out({ went: T - ALARM.partsMin * MIN + 1 }))).by.release.lamp).toBe("ok");
    expect(alarm(still({ went: T, n: 43 })).on).toBe(false);
    expect(alarm(still({ step: "done" })).on).toBe(false);
  });
  it("says that the parts wait while the Board saves its reads, with no alarm for that", () => {
    const r = line(snap(out({ went: T - 5 * HOUR }), { reads: { rows: 3100000, mode: "careful", next: null, writes: 1 } }));
    expect(alarm(r).on).toBe(false);
    expect(said(r).says).toContain("This waits until 2026-12-30 00:00 UTC, since the Board saves its database's reads.");
  });
  it("shows it from what is written down", async () => {
    for (let i = 0; i < 10; i++) await fixed();
    await told(rel("v1.1.3")); await releasePart(E());
    const r = await controlRoomData(E({ GITHUB_TOKEN: "" }), null);
    expect(r.release).toMatchObject({ v: "1.1.3", step: "items", done: 8, total: 10, stuck: [] });
  });
});
