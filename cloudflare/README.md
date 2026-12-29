# C Keyword Battle — Cloudflare backend

This directory contains the isolated Cloudflare Workers + Durable Objects backend.
The static client remains hosted by GitHub Pages.

## Current implementation

- Worker health endpoint: \`GET /api/health\`.
- Create room: \`POST /api/rooms\` with \`{ "displayName": "Host" }\`.
- Join room: \`POST /api/rooms/123456/join\` with \`{ "displayName": "Player", "role": "player" }\`.
- Room codes are six numeric digits and are allocated with collision retries.
- One SQLite-backed Durable Object owns each room. Membership writes use a storage transaction and enforce eight total members, including host and spectators.
- New joins are accepted only while the room is in \`LOBBY\`.
- Worker issues room-scoped HMAC-SHA256 bearer tokens with a 15-minute lifetime.
- Browser API calls are restricted to the configured Pages origin.

## Stage boundaries

This stage implements room allocation, host/player/spectator membership and temporary token issuance. It does **not** yet implement WebSocket gameplay, host start-match authorization, token verification on a socket, authoritative scoring, final leaderboard delivery, or guaranteed room disposal. The health endpoint therefore continues to report \`multiplayerReady: false\`.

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

Remote deployment remains disabled until WebSocket/gameplay and security tests are complete. Configure the Worker name, allowed Pages origin, Durable Object migration and production secrets before deployment.
