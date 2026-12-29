import { env, SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";

describe("Cloudflare Worker scaffold", () => {
  it("reports a healthy scaffold without claiming multiplayer readiness", async () => {
    const response = await SELF.fetch("https://ckb.test/api/health");
    expect(response.status).toBe(200);
    await expect(response.json()).resolves.toMatchObject({
      ok: true,
      service: "ckb-game-backend",
      stage: "scaffold",
      multiplayerReady: false
    });
  });

  it("returns 404 for routes not implemented in this stage", async () => {
    const response = await SELF.fetch("https://ckb.test/api/rooms");
    expect(response.status).toBe(404);
  });

  it("has a Durable Object namespace binding", () => {
    expect(env.GAME_ROOMS).toBeDefined();
  });
});
