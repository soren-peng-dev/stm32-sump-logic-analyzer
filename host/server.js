// N14 逻辑分析仪 · 本地静态服务器
// 作用：把 index.html 通过 http://127.0.0.1:8765 提供出去
// 为什么需要它：Web Serial（浏览器连串口）只在 127.0.0.1 或 https 下可用，
//               直接双击 index.html（file:// 开头）是拿不到串口权限的。

const http = require("http");
const fs = require("fs");
const path = require("path");
const { exec } = require("child_process");

const PORT = 8765;
const ROOT = __dirname;

const MIME = {
  ".html": "text/html; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".png": "image/png",
  ".svg": "image/svg+xml"
};

const server = http.createServer((req, res) => {
  let urlPath = decodeURIComponent((req.url || "/").split("?")[0]);
  if (urlPath === "/") urlPath = "/index.html";

  const filePath = path.join(ROOT, urlPath);
  const rel = path.relative(ROOT, filePath);
  if (rel.startsWith("..") || path.isAbsolute(rel)) {   // 防止 ../ 跳出目录（含同前缀兄弟目录）
    res.writeHead(403);
    res.end("forbidden");
    return;
  }

  fs.readFile(filePath, (err, data) => {
    if (err) {
      res.writeHead(404, { "Content-Type": "text/plain; charset=utf-8" });
      res.end("404 Not Found: " + urlPath);
      return;
    }
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { "Content-Type": MIME[ext] || "application/octet-stream" });
    res.end(data);
  });
});

server.on("error", (e) => {
  if (e.code === "EADDRINUSE") {
    console.log("");
    console.log("  端口 " + PORT + " 已被占用 —— 服务可能已经在运行了。");
    console.log("  直接用浏览器打开: http://127.0.0.1:" + PORT);
    console.log("");
    exec('cmd /c start "" "http://127.0.0.1:' + PORT + '/"');
    setTimeout(() => process.exit(0), 1500);
    return;
  }
  console.error(e);
  process.exit(1);
});

server.listen(PORT, "127.0.0.1", () => {
  const url = "http://127.0.0.1:" + PORT + "/";
  console.log("");
  console.log("  ============================================");
  console.log("   N14 逻辑分析仪 · 上位机服务已启动");
  console.log("   地址: " + url);
  console.log("  ============================================");
  console.log("");
  console.log("  浏览器会自动打开。若没有，手动访问上面的地址。");
  console.log("  关闭这个窗口 = 停止服务。");
  console.log("");

  exec('cmd /c start "" "' + url + '"');
});
