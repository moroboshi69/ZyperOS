// Every handheld the launcher can be (config/handhelds, each by its profile's
// name) is one the Board knows: by the id in its codes (Report a Bug, Test This
// Build) and by its name in a test's title. A new handheld with a row in
// site/devices.json, or on the card of one that has it, is known by its id at
// once; its name joins NAMED in src/runs.js.
import { describe, it, expect, beforeEach } from "vitest";
import { env } from "cloudflare:workers";
import { wipe, call } from "./helpers.js";
import { parseTests, fits } from "../src/runs.js";
import { handhelds, BOARD_GROUPS, BOARD_HANDHELDS } from "../src/requests.js";
import { HANDHELD_IDS } from "../src/gen/devices.js";

beforeEach(wipe);
const ALL = JSON.parse(env.LAUNCHER_HANDHELDS), V = "1.1.3-rc.1";
const boards = BOARD_GROUPS.flatMap(g => g.names);
// On another's card and with no row of its own: its owner picks the card's handheld, then the board
const carried = ALL.filter(h => h.image !== h.id && HANDHELD_IDS[h.id] !== h.name);

describe("the codes of every handheld", () => {
  it("each id is one the Board has, and that the form offers", () => {
    expect(ALL.length).toBeGreaterThan(19);
    expect(ALL.filter(h => !HANDHELD_IDS[h.id]).map(h => h.id), "config/handhelds has these and the Board has no handheld for them: a row in site/devices.json, or the id of the handheld whose card runs it").toEqual([]);
    for (const h of ALL) expect(handhelds(), h.id).toContain(HANDHELD_IDS[h.id]);
    // One with no row of its own is a handheld whose board can be picked
    for (const h of carried) expect(BOARD_HANDHELDS, h.id).toContain(HANDHELD_IDS[h.id]);
  });
  it("Test This Build opens the tests of that handheld", async () => {
    for (const h of ALL) {
      const to = new URL((await call(`/board/t?h=${h.id}&v=${V}`)).headers.get("location"), "https://zyperos.com");
      expect([to.pathname, to.searchParams.get("hh")], h.id).toEqual([`/board/t/${V}`, HANDHELD_IDS[h.id]]);
    }
  });
  it("Report a Bug opens the form with the handheld and its own board", async () => {
    for (const [id, b, hh, board] of [["r36max", "r36maxt2", "R36S", "R36Max · Type 2"], ["k36", "k36p4", "R36S", "K36 · Panel 4"], ["r36xx", "r36xx-v21", "R36S", "R36XX-V21"],
      ["r36ultra", "ultrav1", "R36S", "R36 Ultra · V1"], ["r36pro", "r36prop4", "R36S", "XiFan R36 Pro (K36 · Panel 4 screen)"], ["rx6h", "rx6h", "R36S", "RX6H"],
      ["r46h", "hl-r46h-v22", "R36S", "HL-R46H-V22"], ["r36splus", "plus-v20", "R36S Plus", "R36S Plus-V20"]]) {
      const r = await call(`/board/r?h=${id}&v=${V}&b=${b}`), t = await (await call(r.headers.get("location"))).text();
      expect([...t.matchAll(/<option[^>]* selected>([^<]+)<\/option>/g)].map(m => m[1]), id).toEqual(expect.arrayContaining([hh, ...(BOARD_HANDHELDS.includes(hh) ? [board] : [])]));
      const to = new URL((await call(`/board/t?h=${id}&v=${V}&b=${b}`)).headers.get("location"), "https://zyperos.com");
      expect([to.searchParams.get("hh"), to.searchParams.get("b")], id).toEqual([hh, board]);
    }
  });
});

describe("the name of every handheld in a test's title", () => {
  const guess = title => parseTests(`## Please test\n1. **${title}:** does it start?\n`)[0].handhelds;
  it("one with a row is guessed as itself", () => {
    // "R36S" alone is left to the maintainer: its card runs many others
    const own = ALL.filter(h => !carried.includes(h) && h.id !== "r36s");
    expect(Object.fromEntries(own.map(h => [h.id, guess(h.name)]))).toEqual(Object.fromEntries(own.map(h => [h.id, h.name])));
  });
  it("one on another's card reaches its own boards, and no other's", () => {
    // "R36 Ultra" reaches the R36 Ultra X too, whose name starts with it
    const own = h => boards.filter(b => b.replace(/ \(.*\)$/, "").includes(h.name));
    for (const h of carried) {
      const t = { handhelds: guess(h.name) };
      expect(t.handhelds, h.id).not.toBe("all");
      expect(own(h).length, h.id).toBeGreaterThan(0);
      expect(boards.filter(b => fits(t, HANDHELD_IDS[h.id], b)).sort(), h.id).toEqual(own(h).filter(b => !b.startsWith("Panel ")).sort());
    }
  });
});
