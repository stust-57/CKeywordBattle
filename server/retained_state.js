"use strict";

/*
 * C Keyword Battle - Persisted registry of rooms that own retained Broker data (ckb/v1).
 *
 * The authoritative service keeps room state only in memory (the `rooms` Map),
 * but the `state`/`scoreboard` messages it publishes are RETAINED, so they live
 * on the Broker (and, with mosquitto `persistence true`, on disk). When the
 * service restarts (crash, deploy, W2.5), those retained topics outlive the
 * process and would otherwise be replayed to the next joiner of the same room
 * id - a stale state/scoreboard that no live process will ever update.
 *
 * This module persists the set of room ids the service currently owns so a
 * fresh process can enumerate the retained topics the previous incarnation left
 * behind and clear them at startup (W2.5). It also records the room the moment
 * retained data starts to be published and drops it when a room is cleaned up,
 * so the on-disk set always matches what is actually retained on the Broker.
 *
 * Pure dependency injection: the read/write callbacks are injected, so the
 * unit tests exercise it without touching the filesystem.
 */

function parseRaw(raw) {
  if (raw == null || String(raw).trim() === "") return [];
  let obj;
  try { obj = JSON.parse(raw); } catch { return []; }
  const arr = Array.isArray(obj) ? obj : (obj && Array.isArray(obj.rooms) ? obj.rooms : []);
  return arr.filter((s) => typeof s === "string" && s.length > 0);
}

function createRetainedRegistry({ read, write, log = () => {}, logError = () => {} } = {}) {
  if (typeof read !== "function") throw new TypeError("read is required");
  if (typeof write !== "function") throw new TypeError("write is required");

  let ids = new Set();

  function persist() {
    try {
      write(JSON.stringify({ rooms: Array.from(ids) }));
    } catch (err) {
      logError(`[ckb-service] Failed to persist room registry: ${err.message}`);
      throw err;
    }
  }

  return {
    // Load the room ids the previous incarnation recorded. Returns them as an
    // Array so the caller can iterate to clean them up. The registry now owns
    // exactly that set until reset() is called.
    load() {
      let raw;
      try { raw = read(); } catch { raw = null; }
      ids = new Set(parseRaw(raw));
      log(`[ckb-service] Loaded room registry: ${ids.size} room(s) to reconcile at startup`);
      return Array.from(ids);
    },
    isTracked: (id) => ids.has(id),
    all: () => Array.from(ids),

    // Record a room the moment it starts publishing retained data. Idempotent.
    track(id) {
      if (typeof id !== "string" || id.length === 0 || ids.has(id)) return;
      ids.add(id);
      persist();
    },

    // Drop a room once its retained data has been cleared and credentials
    // revoked. Idempotent; only writes when the set actually changed.
    untrack(id) {
      if (!ids.has(id)) return;
      ids.delete(id);
      persist();
    },

    // Start the next incarnation from a clean slate (all stale rooms cleared).
    reset() {
      ids = new Set();
      persist();
    }
  };
}

module.exports = { createRetainedRegistry, parseRaw };
