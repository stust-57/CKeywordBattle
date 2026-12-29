"use strict";

const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");

const MIME = {
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".svg": "image/svg+xml",
  ".png": "image/png",
  ".jpg": "image/jpeg",
  ".jpeg": "image/jpeg",
  ".ico": "image/x-icon",
  ".woff2": "font/woff2",
  ".txt": "text/plain; charset=utf-8"
};

function createLanWebServer({ root, host = "0.0.0.0", port = 8080 } = {}) {
  if (!root) throw new TypeError("root is required");
  const rootPath = path.resolve(root);

  const server = http.createServer((req, res) => {
    if (req.method !== "GET" && req.method !== "HEAD") {
      res.writeHead(405, { allow: "GET, HEAD", "cache-control": "no-store" });
      return res.end();
    }

    let pathname;
    try {
      pathname = decodeURIComponent(new URL(req.url, "http://localhost").pathname);
    } catch {
      res.writeHead(400, { "cache-control": "no-store" });
      return res.end("Bad Request");
    }

    if (pathname.includes("\0") || pathname.includes("\\")) {
      res.writeHead(400, { "cache-control": "no-store" });
      return res.end("Bad Request");
    }

    const relative = pathname === "/" ? "index.html" : pathname.replace(/^\/+/, "");
    const filePath = path.resolve(rootPath, relative);
    if (filePath !== rootPath && !filePath.startsWith(rootPath + path.sep)) {
      res.writeHead(403, { "cache-control": "no-store" });
      return res.end("Forbidden");
    }

    fs.stat(filePath, (err, stat) => {
      if (err || !stat.isFile()) {
        res.writeHead(404, { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" });
        return res.end("Not Found");
      }
      res.writeHead(200, {
        "content-type": MIME[path.extname(filePath).toLowerCase()] || "application/octet-stream",
        "content-length": stat.size,
        "x-content-type-options": "nosniff",
        "cache-control": "no-store"
      });
      if (req.method === "HEAD") return res.end();
      fs.createReadStream(filePath).pipe(res);
    });
  });

  return {
    server,
    listen() {
      return new Promise((resolve, reject) => {
        server.once("error", reject);
        server.listen(port, host, () => {
          server.removeListener("error", reject);
          resolve(server.address());
        });
      });
    },
    close() {
      return new Promise((resolve, reject) => {
        if (!server.listening) return resolve();
        server.close(err => err ? reject(err) : resolve());
      });
    }
  };
}

if (require.main === module) {
  const root = process.env.CKB_WEB_ROOT || path.resolve(__dirname, "../web");
  const host = process.env.CKB_WEB_HOST || "0.0.0.0";
  const port = Number(process.env.CKB_WEB_PORT) || 8080;
  const app = createLanWebServer({ root, host, port });
  app.listen().then(address => {
    console.log("[ckb-web] Serving " + root + " on http://" + address.address + ":" + address.port);
  }).catch(err => {
    console.error("[ckb-web] Failed to start:", err.message);
    process.exitCode = 1;
  });
}

module.exports = { createLanWebServer };
