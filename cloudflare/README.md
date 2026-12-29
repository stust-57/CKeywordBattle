# C Keyword Battle — Cloudflare backend

This directory is the isolated Cloudflare Workers + Durable Objects backend.
The static client remains hosted by GitHub Pages.

## Stage 1 status

This commit establishes the Worker entry point, the SQLite-backed Durable
Object binding, local tooling, type-checking, and a minimal Worker test suite.
It deliberately does **not** expose room creation, join, token issuance, or
gameplay yet. Those endpoints must not be advertised as production-ready until
the room authorization and authoritative game protocol stages are complete.

## Requirements

- Node.js 20.0 or newer
- npm
- A Cloudflare account is only needed for a later remote deployment.
- No Cloudflare resource is created by local development or CI.

## Local development

```sh
cd cloudflare
npm install
npm run typecheck
npm test
npm run dev
```

Copy `.dev.vars.example` to `.dev.vars` only if local environment values
are needed. Never commit `.dev.vars` or production secrets.

## Architecture

- Worker: HTTP API boundary, CORS/origin policy, room allocation and token
  issuance (to be implemented in subsequent stages).
- One `GameRoom` Durable Object per room: atomic room membership, authoritative
  game state, WebSocket connections, scoreboard and room disposal.
- Native WebSocket replaces MQTT in the final architecture.
- Durable Object WebSocket Hibernation API will be used for idle connection
  efficiency.
- No user accounts, email login, permanent profiles, personal scores or
  match history.

## Deployment

Remote deployment is intentionally disabled until the implementation and
security tests are complete. Before deployment, configure the Worker name,
allowed Pages origin, Durable Object migration and production secrets.
