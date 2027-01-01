import path from "node:path";
import { readFileSync } from "node:fs";
import { cloudflareTest, readD1Migrations } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

export default defineConfig(async () => {
  const migrations = await readD1Migrations(path.join(import.meta.dirname, "migrations"));
  // What a handheld's own log pack can hold, from its own files: test/log-secrets.test.js
  const LOG_LIMITS = ["src/logcap.h", "src/logpack.h", "sd/zyperos/launch.sh"].map(f => readFileSync(path.join(import.meta.dirname, "..", f), "utf8")).join("\n");
  // Every handheld the launcher can be, from the one list, each by its profile's own name: test/handheld-ids.test.js
  const repo = f => readFileSync(path.join(import.meta.dirname, "..", f), "utf8");
  const LAUNCHER_HANDHELDS = JSON.stringify(repo("config/handhelds").split("\n").map(l => l.replace(/#.*/, "").trim()).filter(Boolean).map(l => {
    const [id, image] = l.split(/\s+/);
    return { id, image: image || id, name: repo(`src/device/${id}_profile.c`).match(/^\s*\.name = "([^"]+)"/m)[1] };
  }));
  return {
    plugins: [cloudflareTest({
      wrangler: { configPath: "./wrangler.test.toml" },
      miniflare: { bindings: { TEST_MIGRATIONS: migrations, LOG_LIMITS, LAUNCHER_HANDHELDS, ORIGIN: "https://zyperos.com" } },
    })],
    test: { setupFiles: ["./test/apply-migrations.js"] },
  };
});
