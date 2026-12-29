"use strict";

function validRoomId(value) {
  return typeof value === "string" && /^\d{6}$/.test(value);
}

function parsePlayerTopic(topic) {
  if (typeof topic !== "string") return null;
  const match = topic.match(/^ckb\/v1\/rooms\/(\d{6})\/players\/([A-Za-z0-9_-]{1,24})\/(presence|answer)$/);
  if (!match) return null;
  return { roomId: match[1], playerId: match[2], kind: match[3] };
}

module.exports = { validRoomId, parsePlayerTopic };
