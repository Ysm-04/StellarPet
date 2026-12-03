"use strict";

const { execFile } = require("node:child_process");
const path = require("node:path");

// Verified against the installed DSH 0.2.1-rc.2 session/event contract.
// Observe committed records only; never participate in approval/request's waterfall.
exports.name = "stellar-pet-status";

function text(value) { return typeof value === "string" ? value.trim() : ""; }
function safe(value) {
  const raw = text(value);
  if (/(?:\bsk-[\w-]{12,}|\bAIza[\w-]{20,}|\bghp_\w{20,}|\bgithub_pat_\w{20,}|\bAKIA[0-9A-Z]{16}|Bearer\s+\S{12,}|(?:api[_ -]?key|access[_ -]?token|password|secret|密码|密钥)\s*[:：=]\s*\S{4,})/i.test(raw)) return "已隐藏敏感信息";
  return raw.replace(/\s+/g, " ").slice(0, 120);
}
function argsObject(value) {
  if (value && typeof value === "object" && !Array.isArray(value)) return value;
  try { return JSON.parse(value) || {}; } catch (_) { return {}; }
}
function summary(tool, value) {
  const args = argsObject(value);
  return safe(args.command || args.cmd || args.query || args.pattern ||
    path.win32.basename(text(args.file_path || args.path).replace(/\//g, "\\")) || tool);
}

function collectHostPids() {
  const pids = [];
  for (const candidate of [process.pid, process.ppid]) {
    if (Number.isInteger(candidate) && candidate > 0 && !pids.includes(candidate)) {
      pids.push(candidate);
    }
  }
  return pids;
}

exports.mapSessionEvent = function mapSessionEvent(session, event, options = {}) {
  if (!session || !text(session.id) || !event || typeof event.type !== "string") return null;
  const data = event.data || {};
  const inTurn = Boolean(options && options.inTurn) || data.turn != null;
  const hostPids = collectHostPids();
  const packet = {
    protocol: 1, source: "dsh", sessionId: text(session.id),
    workspace: path.win32.basename(text(session.header?.cwd).replace(/\//g, "\\")),
    state: "working", summary: "", turnId: data.turn == null ? "" : String(data.turn),
    eventId: event.seq == null ? "" : "seq:" + event.seq, ttlSec: 90
  };
  if (hostPids.length) packet.hostPids = hostPids;
  const headerTitle = safe(session.header?.title);
  if (headerTitle) packet.title = headerTitle;
  switch (event.type) {
    case "turn/start":
      packet.eventKind = "turn_start"; packet.summary = "正在处理任务"; break;
    case "tool/call":
      packet.eventKind = "tool"; packet.ttlSec = 180;
      packet.activity = { id: text(data.callId), tool: safe(data.name), summary: summary(data.name, data.arguments), phase: "started" };
      break;
    case "tool/result": {
      const message = data.message || {};
      const failed = message.isError === true || Boolean(data.error);
      packet.eventKind = "tool";
      packet.activity = { id: text(message.source?.callId || message.toolCallId), tool: "", summary: "", phase: failed ? "failed" : "succeeded" };
      // Results carry no stdout, model messages, error bodies, or tool-private meta.
      break;
    }
    case "compaction/start":
      packet.eventKind = "tool"; packet.ttlSec = 180; packet.summary = "正在压缩上下文";
      packet.activity = { id: "compact:" + (text(data.compactionId) || "1"), tool: "compact", summary: "压缩上下文", phase: "started" };
      break;
    case "compaction/end":
      packet.eventKind = "tool"; packet.summary = data.error ? "上下文压缩失败" : "上下文压缩完成";
      if (!inTurn) {
        packet.state = data.error ? "error" : "done";
      }
      packet.activity = { id: "compact:" + (text(data.compactionId) || "1"), tool: "compact", summary: "压缩上下文", phase: data.error ? "failed" : "succeeded" };
      break;
    case "llm/retry-started":
    case "llm/retry":
      packet.eventKind = "attention"; packet.state = "working";
      packet.summary = Number.isFinite(data.retry) ? ("接口波动，正在第 " + data.retry + " 次重试") : "接口重试中";
      break;
    case "approval/asked": {
      const toolLabel = safe(data.toolName);
      packet.eventKind = "attention"; packet.state = "needs_input"; packet.ttlSec = 600;
      packet.summary = toolLabel ? ("等待你确认：" + toolLabel) : "等待你确认";
      break;
    }
    case "approval/decided": {
      const outcome = text(data.outcome).toLowerCase();
      if (outcome === "rejected" || outcome === "cancelled" || outcome === "canceled" || outcome === "unavailable") {
        packet.eventKind = "turn_pause";
        packet.state = "paused";
        packet.ttlSec = 300;
        packet.summary = "已取消或拒绝确认";
      } else {
        packet.eventKind = "attention";
        packet.state = "working";
        packet.summary = "已批准，继续执行";
      }
      break;
    }
    case "turn/end": {
      const reasonObj = data.reason;
      const reason = typeof reasonObj === "string" ? reasonObj : text(reasonObj?.kind);
      const reasonLower = reason.toLowerCase();
      const errDetail = safe(reasonObj?.error?.message || reasonObj?.error?.code || "");
      if (reasonLower === "completed") {
        packet.eventKind = "turn_end"; packet.state = "done"; packet.summary = "本轮任务已完成";
      } else if (reasonLower === "max-tokens") {
        packet.eventKind = "turn_end"; packet.state = "error"; packet.summary = "已达最大输出 Token 上限";
      } else if (
        reasonLower === "aborted"
        || reasonLower === "interrupted"
        || reasonLower === "cancelled"
        || reasonLower === "canceled"
        || reasonLower === "stopped"
      ) {
        packet.eventKind = "turn_pause"; packet.state = "paused"; packet.ttlSec = 300; packet.summary = "已手动暂停";
      } else if (reasonLower === "blocked") {
        packet.eventKind = "turn_pause"; packet.state = "paused"; packet.ttlSec = 300; packet.summary = "因未获授权或拦截已暂停";
      } else if (reasonLower === "error") {
        packet.eventKind = "turn_end"; packet.state = "error";
        packet.summary = /rate.?limit|quota|429|limit/i.test(errDetail)
          ? "已达接口速率或额度上限"
          : (errDetail || "任务遇到问题");
      } else {
        packet.eventKind = "turn_end"; packet.state = "idle"; packet.summary = "本轮已结束";
      }
      break;
    }
    default: return null;
  }
  return packet;
};

exports.apply = function apply(ctx, config = {}) {
  if (!ctx || typeof ctx.on !== "function") return;
  const executable = text(config.bridgeExePath)
    || text(process.env.STELLARPET_BRIDGE_EXE)
    || text(process.env.QTDESKTOPPET_BRIDGE_EXE);
  if (!executable) return;
  const timeout = Number.isFinite(config.timeoutMs) ? Math.max(100, Math.min(5000, config.timeoutMs)) : 1500;
  const queue = [];
  const callMetadata = new Map();
  const sessionTitles = new Map();
  const activeTurnSessions = new Set();
  let running = false;
  let disposed = false;
  function drain() {
    if (running || disposed || !queue.length) return;
    running = true;
    const packet = queue.shift();
    const args = ["--packet-stdin"];
    if (text(config.pipeName)) args.push("--pipe", config.pipeName.trim());
    try {
      const child = execFile(executable, args, { timeout, windowsHide: true, maxBuffer: 4096 }, () => {
        running = false;
        drain();
      });
      child.stdin.on("error", () => {});
      child.stdin.end(JSON.stringify(packet));
    } catch (_) { running = false; queueMicrotask(drain); }
  }
  function send(packet) {
    if (disposed || !packet) return;
    // Bounded asynchronous delivery: never await IPC from the DSH event listener.
    if (queue.length >= 256) queue.shift();
    queue.push(packet);
    drain();
  }
  ctx.on("session/event", (session, event) => {
    try {
      const sid = session ? text(session.id) : "";
      if (sid && event && event.type === "session/title") {
        const nextTitle = safe(event.data?.title || event.data?.text);
        if (nextTitle) {
          sessionTitles.set(sid, nextTitle);
          if (sessionTitles.size > 200) sessionTitles.delete(sessionTitles.keys().next().value);
        }
        return;
      }
      if (sid && event && event.type === "turn/start") {
        activeTurnSessions.add(sid);
        if (activeTurnSessions.size > 200) activeTurnSessions.delete(activeTurnSessions.values().next().value);
      }
      const packet = exports.mapSessionEvent(session, event, {
        inTurn: Boolean(sid && activeTurnSessions.has(sid))
      });
      if (sid && event && event.type === "turn/end") {
        activeTurnSessions.delete(sid);
      }
      if (!packet) return;
      if (!packet.title && sessionTitles.has(packet.sessionId)) {
        packet.title = sessionTitles.get(packet.sessionId);
      }
      if (packet.activity) {
        const key = packet.sessionId + ":" + packet.turnId + ":" + packet.activity.id;
        if (event.type === "tool/call" || event.type === "compaction/start") {
          callMetadata.set(key, { tool: packet.activity.tool, summary: packet.activity.summary });
          if (callMetadata.size > 1000) callMetadata.delete(callMetadata.keys().next().value);
        } else {
          const metadata = callMetadata.get(key);
          if (metadata) {
            if (!packet.activity.tool) packet.activity.tool = metadata.tool;
            if (!packet.activity.summary) packet.activity.summary = metadata.summary;
          } else if (!packet.activity.tool) {
            packet.activity.tool = "tool";
          }
          callMetadata.delete(key);
        }
      }
      send(packet);
    } catch (_) { /* The observer must never interrupt DSH. */ }
  }, { global: true });
  ctx.on("session/disposed", (session) => {
    if (!session || !text(session.id)) return;
    const sid = text(session.id);
    activeTurnSessions.delete(sid);
    const endPacket = { protocol: 1, source: "dsh", sessionId: session.id, state: "idle", eventKind: "session_end", summary: "对话已结束" };
    const hostPids = collectHostPids();
    if (hostPids.length) endPacket.hostPids = hostPids;
    send(endPacket);
    sessionTitles.delete(sid);
    for (const key of callMetadata.keys()) if (key.startsWith(session.id + ":")) callMetadata.delete(key);
  }, { global: true });
  ctx.on("dispose", () => { disposed = true; queue.length = 0; callMetadata.clear(); sessionTitles.clear(); activeTurnSessions.clear(); });
};
