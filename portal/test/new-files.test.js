// Files on the form of a new bug or idea: the field, and what the page's script
// (public/board/board.js) reads to send each file to the item it made
import { describe, it, expect, beforeEach } from "vitest";
import { env } from "cloudflare:workers";
import worker from "../src/index.js";
import { wipe, call, signedIn, request } from "./helpers.js";

beforeEach(wipe);
const text = async r => (await r).text();
const ask = (cookie, form) => {
  const body = new FormData();
  for (const [k, v] of Object.entries(form)) body.append(k, v);
  return worker.fetch(new Request("https://zyperos.com/board/new", { method: "POST", body, headers: { Origin: "https://zyperos.com", "x-zb-async": "1", ...(cookie ? { Cookie: cookie } : {}) } }),
    { ...env, ORIGIN: "https://zyperos.com" }, { waitUntil() {} });
};
const BUG = { kind: "bug", title: "The screen stays black after sleep", handheld: "GKD Pixel 2", found_on: "I don't know", told: "1" };
const one = (sql, ...b) => env.DB.prepare(sql).bind(...b).first();

describe("files on the form of a new post", () => {
  it("a bug and an idea have Add files, as a comment has it, right after the words", async () => {
    const [c] = await signedIn("sami");
    for (const kind of ["bug", "idea"]) {
      const h = await text(call(`/board/new?kind=${kind}`, { cookie: c }));
      const field = h.match(/<div class="field" data-files hidden>[\s\S]*?<\/div><\/div>[\s\S]*?<\/div>/)[0];
      expect(field).toContain("Pictures, video, logs or a .dtb file");
      expect(field).toMatch(/<input id="npics" class="sr" type="file" accept="image\/jpeg,[^"]*\.dtb,[^"]*" multiple><label class="addf" for="npics">/);
      expect(field).toContain("Logs are private");
      expect(h.indexOf('id="body"')).toBeLessThan(h.indexOf("data-files"));
      expect(h.indexOf("data-files")).toBeLessThan(h.indexOf('id="handheld"'));
      // The form that a browser with no script sends has no file in it
      expect(field).not.toMatch(/npics"[^>]* name=/);
      expect(h.replace(/<p class="filesnote"[^]*?<\/p>/, "")).not.toMatch(/after you send|once you have sent/);
      expect(h).toMatch(/<p class="filesnote" data-nofiles>You add pictures/);
    }
  });

  it("signed out, it asks to sign in first and comes back to the same form", async () => {
    const h = await text(call("/board/new?kind=bug&from=hh&hh=pixel2&v=1.1.2"));
    expect(h).not.toContain('id="npics"');
    const to = decodeURIComponent(h.match(/<a class="addf" href="\/board\/signin\?return=([^"]+)"/)[1]);
    expect(to).toMatch(/^\/board\/new\?kind=bug&(amp;)?from=hh&(amp;)?hh=pixel2&(amp;)?v=1\.1\.2$/);
    expect(h).toContain("What you wrote stays in this browser.");
  });

  it("the script gets the post's number, and its files go to that item", async () => {
    const [c] = await signedIn("sami");
    const r = await ask(c, BUG);
    expect(r.status).toBe(200);
    expect(r.headers.get("cache-control")).toBe("no-store");
    const { to } = await r.json(), id = Number(to.match(/^\/board\/(\d+)\?sent=1$/)[1]);
    expect((await one("SELECT title FROM requests WHERE id = ?", id)).title).toBe(BUG.title);
    const fd = new FormData(); fd.append("file", new File([new TextEncoder().encode("the log")], "zyperos-setup.txt"));
    const a = await worker.fetch(new Request(`https://zyperos.com/board/${id}/logs`, { method: "POST", body: fd, headers: { Origin: "https://zyperos.com", Cookie: c } }), { ...env, ORIGIN: "https://zyperos.com" }, { waitUntil() {} });
    expect(a.status).toBe(303);
    expect((await one("SELECT kind, name FROM media WHERE request_id = ?", id))).toEqual({ kind: "log", name: "zyperos-setup.txt" });
  });

  it("signed out, a refusal and a post like another keep nothing and say what to do", async () => {
    const out = await (await ask("", BUG)).json();
    expect(out.to).toMatch(/^\/board\/signin\?return=/);
    const [c] = await signedIn("sami");
    const no = await ask(c, { ...BUG, handheld: "" });
    expect(no.status).toBe(400);
    expect(await no.text()).toMatch(/<p class="err" role="alert">/);
    await request({ kind: "bug", status: "accepted", title: BUG.title });
    const like = await (await ask(c, BUG)).text();
    expect(like).toContain('<ul class="simc">');
    expect(like).toMatch(/<form method="post" action="\/board\/new">/);
    expect(like).toContain('<a class="back"');
    expect((await one("SELECT COUNT(*) AS n FROM requests")).n).toBe(1);
    // The answers keep the version, "I don't know" too: without it they are refused
    expect(like).toContain('name="found_on" value="I don&#39;t know"');
    // "This is mine too": the files go to the post that joins, not to the other item
    const other = (await one("SELECT id FROM requests")).id, joined = await (await ask(c, { ...BUG, confirm: "new", join: String(other) })).json();
    const mine = (await one("SELECT MAX(id) AS id FROM requests")).id;
    expect(mine).not.toBe(other);
    expect(joined.to).toBe(`/board/${other}?joined=${mine}`);
  });
});
