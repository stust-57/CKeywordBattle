# C Keyword Battle — Cloudflare backend

This directory contains the isolated Cloudflare Workers + Durable Objects backend.
The static client remains hosted by GitHub Pages.

## Implemented API

- Health: \`GET /api/health\`.
- Create room: \`POST /api/rooms\` with \`{ "displayName": "Host" }\`.
- Join room: \`POST /api/rooms/123456/join\` with \`{ "displayName": "Player", "role": "player" }\`.
- Host start: \`POST /api/rooms/123456/start\` with the host token in \`Authorization: Bearer <token>\`.
- Submit answer: \`POST /api/rooms/123456/answer\` with a player token and \`{ "roundId": 1, "answerId": "answer_1", "answer": "int" }\`.

## Current architecture and rules

- Six-digit numeric room codes are allocated with collision retries.
- One SQLite-backed Durable Object owns each room. Membership writes use storage transactions and enforce eight total members, including host and spectators.
- New joins are accepted only while the room is in \`LOBBY\`.
- Worker issues room-scoped HMAC-SHA256 bearer tokens with a 15-minute lifetime. Tokens are verified before host start and player answer operations.
- Host-only match start is checked again by the room object against its stored host identity.
- The authoritative game core uses the existing 44 C11 keyword bank, four-choice questions, five rounds, a 3-second countdown, 12-second answer window, and 1.5-second round-end interval.
- Correct answers score 100 points plus a streak bonus capped at 50; wrong or timed-out answers reset the streak.
- Spectators and host tokens are read-only for answer submission. Answer IDs are deduplicated, round IDs are checked, and scores are computed only by the Durable Object.
- Scoreboards exclude host and spectators and sort by score, correct answers, then player ID.
- Game phase and score state are persisted in Durable Object storage. Alarms advance countdown, round timeout, round-end and final states.
- Browser API calls are restricted to the configured Pages origin.

## Real-time WebSocket transport

The backend supports native WebSocket connections using the Workers Hibernation API.

- Request a one-time 30-second ticket: POST /api/rooms/{roomId}/ws-ticket with Authorization: Bearer {token}.
- Upgrade: GET /ws/{roomId}?ticket={ticket} with the browser WebSocket API. The ticket is consumed once and cannot be replayed.
- Client messages: get_snapshot, ping, player-only answer (roundId, answerId, answer), and rename (displayName) which is accepted only while the room phase is LOBBY.
- Server messages: snapshot, final_result, answer_result, rename_result, error, and pong.
- Snapshots include a question prompt and four option IDs, but never expose the answer keyword ID or correct answer.
- The browser frontend requests a fresh ticket after reconnecting and restores room state from a new snapshot. The join response is cached in sessionStorage per room so a refreshed tab reuses its existing membership instead of creating a duplicate player; the token is not sent to any other origin.
- The final leaderboard is broadcast before the Durable Object clears room state.

## Stage boundaries

Stage 4 backend WebSocket implementation and CI acceptance are complete. Stage 5 migrates the Task 3 browser UI from MQTT topics to the native WebSocket protocol. Production deployment and Windows / Android / iPhone cross-device acceptance remain separate later stages. The health endpoint correctly continues to report multiplayerReady: false until those stages pass.

## Requirements and local development

- Node.js 22 or newer
- npm
- Copy \`.dev.vars.example\` to \`.dev.vars\` and set a random \`TOKEN_SECRET\` of at least 32 characters.
- Keep \`.dev.vars\` out of Git; never commit production secrets.

\`\`\`sh
cd cloudflare
npm install
npm run typecheck
npm test
npm run dev
\`\`\`

## Environment

- \`TOKEN_SECRET\`: required, minimum 32 characters, used to sign temporary room tokens.
- \`ALLOWED_ORIGIN\`: optional; defaults to \`https://stust-57.github.io\`.

For local development, configure both values in \`.dev.vars\`. For future remote deployment, configure them as Worker secrets/variables in Cloudflare before deployment. No Cloudflare resources are created by this repository change.

## Deployment

Remote deployment remains disabled until the frontend migration is complete and the combined build passes acceptance. Configure the Worker name, allowed Pages origin, Durable Object migration and production secrets before deployment; then test Windows, Android and iPhone browsers against the deployed service.
