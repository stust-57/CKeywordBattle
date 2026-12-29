export interface RoomMetadata {
  roomId: string;
  phase: "LOBBY" | "COUNTDOWN" | "PLAYING" | "FINISHED";
  createdAt: number;
}

export class GameRoom implements DurableObject {
  private readonly state: DurableObjectState;

  constructor(state: DurableObjectState, _env: unknown) {
    this.state = state;
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);

    // Internal bootstrap endpoint used by the Worker during room allocation.
    // Public room creation/join authorization is intentionally implemented in
    // the next migration stage, not exposed by this scaffold.
    if (request.method === "GET" && url.pathname === "/internal/health") {
      const metadata = await this.state.storage.get<RoomMetadata>("metadata");
      return Response.json({ ok: true, initialized: Boolean(metadata) });
    }

    return Response.json({ error: "Not found" }, { status: 404 });
  }

  // WebSocket Hibernation API hooks are declared here for the later
  // authoritative game protocol. No socket is accepted in scaffold stage.
  webSocketMessage(_socket: WebSocket, _message: string | ArrayBuffer): void {}
  webSocketClose(_socket: WebSocket, _code: number, _reason: string, _wasClean: boolean): void {}
  webSocketError(_socket: WebSocket, _error: unknown): void {}
}
