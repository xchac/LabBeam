#!/usr/bin/env node
/*
 * LabBeam 观看页本地静态服务（仅开发 / 验收用；阶段 3 由 signaling 在 :8080/ 托管）。
 *
 * 用法：
 *   node web-viewer/dev-server.mjs [--port 8081] [--bind 127.0.0.1]
 *   pwsh -File scripts/serve-web-viewer.ps1 -Port 8081
 *
 * 仅使用 Node 内置模块，无第三方依赖；只托管 web-viewer/ 目录，禁用缓存，拒绝目录穿越。
 */
import { createServer } from 'node:http';
import { createReadStream, statSync } from 'node:fs';
import { extname, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(fileURLToPath(new URL('.', import.meta.url)));

function readArg(name, fallback) {
  const index = process.argv.indexOf('--' + name);
  if (index >= 0 && process.argv[index + 1]) return process.argv[index + 1];
  return fallback;
}

const port = Number(readArg('port', process.env.PORT || '8081'));
const bind = readArg('bind', process.env.BIND || '127.0.0.1');

if (!Number.isInteger(port) || port < 1 || port > 65535) {
  console.error('端口不合法：' + readArg('port', process.env.PORT || '8081'));
  process.exit(2);
}

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.map': 'application/json; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
  '.md': 'text/markdown; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

function sendText(res, status, text) {
  const body = Buffer.from(text, 'utf8');
  res.writeHead(status, {
    'Content-Type': 'text/plain; charset=utf-8',
    'Content-Length': body.length,
    'Cache-Control': 'no-store',
  });
  res.end(body);
}

const server = createServer((req, res) => {
  try {
    if (req.method !== 'GET' && req.method !== 'HEAD') {
      res.writeHead(405, { 'Content-Type': 'text/plain; charset=utf-8', Allow: 'GET, HEAD' });
      res.end('仅支持 GET / HEAD');
      return;
    }
    const url = new URL(req.url, 'http://localhost');
    let pathname;
    try {
      pathname = decodeURIComponent(url.pathname);
    } catch {
      sendText(res, 400, '非法路径');
      return;
    }
    if (pathname.endsWith('/')) pathname += 'index.html';
    if (pathname.includes('\0')) {
      sendText(res, 400, '非法路径');
      return;
    }

    const target = resolve(ROOT, '.' + pathname);
    if (target !== ROOT && !target.startsWith(ROOT + sep)) {
      sendText(res, 403, '禁止访问');
      return;
    }

    let stats;
    try {
      stats = statSync(target);
    } catch {
      sendText(res, 404, '404 未找到：' + pathname);
      return;
    }
    if (stats.isDirectory()) {
      res.writeHead(302, { Location: url.pathname + '/' + url.search });
      res.end();
      return;
    }

    res.writeHead(200, {
      'Content-Type': MIME[extname(target).toLowerCase()] || 'application/octet-stream',
      'Content-Length': stats.size,
      'Cache-Control': 'no-store',
      'X-Content-Type-Options': 'nosniff',
    });
    if (req.method === 'HEAD') {
      res.end();
      return;
    }
    const stream = createReadStream(target);
    stream.on('error', () => {
      try { res.destroy(); } catch { /* 忽略 */ }
    });
    stream.pipe(res);
  } catch (err) {
    sendText(res, 500, '静态服务内部错误：' + (err && err.message ? err.message : err));
  }
});

server.on('error', (err) => {
  console.error('静态服务启动失败：' + (err && err.message ? err.message : err));
  process.exitCode = 1;
});

server.listen(port, bind, () => {
  const base = 'http://' + bind + ':' + port + '/';
  console.log('LabBeam 观看页静态服务已启动（仅开发 / 验收用，无第三方依赖）');
  console.log('  根目录：' + ROOT);
  console.log('  页面：  ' + base);
  console.log('  示例：  ' + base + '?room=s2viewer&host=127.0.0.1');
  console.log('  参数：  room=<房间号>  host=<MediaMTX 主机>  whepPort=8889  hlsPort=8888  whepPath=<调试用覆盖>');
  console.log('按 Ctrl+C 停止。');
});

function shutdown() {
  server.close(() => process.exit(0));
  setTimeout(() => process.exit(0), 800).unref();
}
process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
