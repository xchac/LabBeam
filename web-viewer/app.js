/*
 * LabBeam 阶段 2 静态观看页逻辑（无框架、无构建链）。
 *
 * 链路：
 *   1) 点击「开始观看」后，优先 WHEP（非 trickle）：
 *      RTCPeerConnection 添加 recvonly video+audio transceiver → createOffer → setLocalDescription
 *      → 等待 ICE gathering 完成（有超时）→ POST application/sdp 到 webrtc_<房间>/whep
 *      → 仅接受 HTTP 201，以其 SDP 作为 answer setRemoteDescription → 等待视频帧真正推进。
 *   2) WHEP 失败/超时/无帧：明确记录原因，回退 HLS 原路径 room_<房间>/index.m3u8（hls.js）。
 *   3) 播放中媒体中断：WHEP 断开先尝试回退 HLS；HLS 也失败则进入「媒体中断 / 离线」明确状态。
 *
 * 本文件不伪造状态：所有“播放中 / 回退 / 失败 / 离线”都来自浏览器真实的连接、网络与画面推进结果。
 */
(function () {
  'use strict';

  // ---------- 常量 ----------
  const ROOM_RE = /^[A-Za-z0-9_-]{1,32}$/;
  const HOST_RE = /^[A-Za-z0-9.\-:\[\]]+$/;
  const WHEP_PATH_RE = /^[A-Za-z0-9_\-/]{1,64}$/;
  const DEFAULT_PORTS = { whep: 8889, hls: 8888 };
  const TIMING = {
    whepIceGatherMs: 3000,       // 等待 ICE gathering 完成的上限
    whepRequestMs: 8000,         // WHEP POST SDP 请求超时
    whepPlayMs: 12000,           // WHEP 返回 201 后等待首批可播放画面的上限
    hlsProbeMs: 4000,            // 回退前预检 HLS 清单的上限
    hlsPlayMs: 15000,            // hls.js 开始出帧的上限
    whepDisconnectGraceMs: 5000, // WebRTC disconnected 宽限
    whepStallMs: 7000,           // 播放中超过该时长无新画面 → 视为中断
    hlsStallMs: 8000,
    audioDetectMs: 5000,         // 超过该时长仍无音频数据 → 显示“未检测到音频”
    hlsLogThrottleMs: 4000,
    hlsManifestRetry: 1,
    hlsLevelRetry: 2,
    hlsFragRetry: 2,
  };
  const MAX_LOG_ITEMS = 60;

  const HLS_DETAIL_TEXT = {
    manifestLoadError: 'HLS 清单加载失败',
    manifestLoadTimeOut: 'HLS 清单加载超时',
    manifestParsingError: 'HLS 清单解析失败',
    levelLoadError: 'HLS 码率层加载失败',
    levelLoadTimeOut: 'HLS 码率层加载超时',
    levelEmptyError: 'HLS 码率层为空',
    fragLoadError: 'HLS 分片加载失败',
    fragLoadTimeOut: 'HLS 分片加载超时',
    fragParsingError: 'HLS 分片解析失败',
    bufferAppendError: 'HLS 缓冲追加失败',
    bufferStalledError: 'HLS 缓冲停滞',
    bufferNudgeOnStall: 'HLS 缓冲停滞',
    keyLoadError: 'HLS 密钥加载失败',
  };

  // ---------- DOM ----------
  const els = {
    media: document.getElementById('media'),
    stage: document.getElementById('stage'),
    modeBadge: document.getElementById('modeBadge'),
    modeBadgeText: document.getElementById('modeBadgeText'),
    stageRoom: document.getElementById('stageRoom'),
    stageOverlay: document.getElementById('stageOverlay'),
    overlayTitle: document.getElementById('overlayTitle'),
    overlayDesc: document.getElementById('overlayDesc'),
    overlayStart: document.getElementById('overlayStart'),
    overlayResume: document.getElementById('overlayResume'),
    overlayRetry: document.getElementById('overlayRetry'),
    liveHint: document.getElementById('liveHint'),
    liveHintText: document.getElementById('liveHintText'),
    metaResolution: document.getElementById('metaResolution'),
    metaAudio: document.getElementById('metaAudio'),
    statusPill: document.getElementById('statusPill'),
    statusText: document.getElementById('statusText'),
    modeText: document.getElementById('modeText'),
    roomInput: document.getElementById('roomInput'),
    hostInput: document.getElementById('hostInput'),
    whepPortInput: document.getElementById('whepPortInput'),
    hlsPortInput: document.getElementById('hlsPortInput'),
    whepPathInput: document.getElementById('whepPathInput'),
    btnStart: document.getElementById('btnStart'),
    btnStop: document.getElementById('btnStop'),
    btnRetry: document.getElementById('btnRetry'),
    formError: document.getElementById('formError'),
    reasonBox: document.getElementById('reasonBox'),
    reasonList: document.getElementById('reasonList'),
    whepUrl: document.getElementById('whepUrl'),
    hlsUrl: document.getElementById('hlsUrl'),
    hostSummary: document.getElementById('hostSummary'),
    eventLog: document.getElementById('eventLog'),
    emptyLog: document.getElementById('emptyLog'),
    btnClearLog: document.getElementById('btnClearLog'),
  };

  // ---------- 运行时状态 ----------
  let session = null; // 当前观看会话（同一时间只允许一个）
  let sessionSeq = 0;

  // ---------- 通用工具 ----------
  function pad2(value) {
    return String(value).padStart(2, '0');
  }

  function clockText() {
    const d = new Date();
    return pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + ':' + pad2(d.getSeconds());
  }

  function errorText(err) {
    if (!err) return '未知错误';
    return err.message ? String(err.message) : String(err);
  }

  function normalizeWhitespace(text) {
    return String(text == null ? '' : text).replace(/\s+/g, ' ').trim();
  }

  function truncate(text, max) {
    const s = normalizeWhitespace(text);
    if (s.length <= max) return s;
    return s.slice(0, Math.max(0, max - 1)) + '…';
  }

  function cancelledError() {
    const err = new Error('已取消');
    err.cancelled = true;
    return err;
  }

  function isCurrent(s) {
    return session === s && !s.cancelled;
  }

  function throwIfStale(s) {
    if (!isCurrent(s)) throw cancelledError();
    if (s.fatal) throw s.fatal;
  }

  function formatHost(host) {
    const h = String(host || '').trim();
    if (h.includes(':') && !h.startsWith('[')) return '[' + h + ']'; // IPv6 字面量
    return h;
  }

  function buildEndpoints(cfg) {
    const host = formatHost(cfg.host);
    const whepPath = cfg.whepPath || 'webrtc_' + cfg.room;
    return {
      host,
      whepPath,
      whep: 'http://' + host + ':' + cfg.whepPort + '/' + whepPath + '/whep',
      hls: 'http://' + host + ':' + cfg.hlsPort + '/room_' + cfg.room + '/index.m3u8',
    };
  }

  // ---------- 配置读取与校验 ----------
  function parseUrlConfig() {
    const params = new URLSearchParams(window.location.search);
    return {
      room: (params.get('room') || '').trim(),
      host: (params.get('host') || window.location.hostname || '127.0.0.1').trim(),
      whepPortRaw: (params.get('whepPort') || params.get('webrtcPort') || String(DEFAULT_PORTS.whep)).trim(),
      hlsPortRaw: (params.get('hlsPort') || String(DEFAULT_PORTS.hls)).trim(),
      whepPath: (params.get('whepPath') || '').trim(),
    };
  }

  function readFormConfig() {
    return validateConfig({
      room: els.roomInput.value,
      host: els.hostInput.value,
      whepPortRaw: els.whepPortInput.value,
      hlsPortRaw: els.hlsPortInput.value,
      whepPath: els.whepPathInput.value,
    });
  }

  function parsePort(raw, label, errors) {
    const text = String(raw == null ? '' : raw).trim();
    if (!/^\d{1,5}$/.test(text)) {
      errors.push(label + ' 端口需为 1–65535 的整数。');
      return 0;
    }
    const value = Number(text);
    if (value < 1 || value > 65535) {
      errors.push(label + ' 端口需为 1–65535 的整数。');
      return 0;
    }
    return value;
  }

  function validateConfig(raw) {
    const errors = [];
    const room = String(raw.room == null ? '' : raw.room).trim();
    const host = String(raw.host == null ? '' : raw.host).trim();
    const whepPath = String(raw.whepPath == null ? '' : raw.whepPath).trim();

    if (!room) {
      errors.push('请输入房间号（也可在地址栏使用 ?room=<房间号>）。');
    } else if (!ROOM_RE.test(room)) {
      errors.push('房间号需为 1–32 位字母、数字、下划线或连字符（A–Z、a–z、0–9、_、-）。');
    }

    if (!host) {
      errors.push('请填写 MediaMTX 主机（默认 127.0.0.1）。');
    } else if (/^[a-z][a-z0-9+.-]*:\/\//i.test(host) || /[\/\s]/.test(host) || !HOST_RE.test(host)) {
      errors.push('MediaMTX 主机只填写主机名或 IP（例如 127.0.0.1），不要包含 http://、路径或端口。');
    }

    const whepPort = parsePort(raw.whepPortRaw, 'WHEP', errors);
    const hlsPort = parsePort(raw.hlsPortRaw, 'HLS', errors);

    if (whepPath && !WHEP_PATH_RE.test(whepPath)) {
      errors.push('WHEP 路径（调试）只能包含字母、数字、下划线、连字符或斜杠，最长 64 位。');
    }

    if (errors.length) return { ok: false, errors: errors };
    return {
      ok: true,
      cfg: { room: room, host: host, whepPort: whepPort, hlsPort: hlsPort, whepPath: whepPath },
    };
  }

  function syncUrl(cfg) {
    try {
      const url = new URL(window.location.href);
      url.searchParams.set('room', cfg.room);
      url.searchParams.set('host', cfg.host);
      if (cfg.whepPort !== DEFAULT_PORTS.whep) url.searchParams.set('whepPort', String(cfg.whepPort));
      else url.searchParams.delete('whepPort');
      url.searchParams.delete('webrtcPort');
      if (cfg.hlsPort !== DEFAULT_PORTS.hls) url.searchParams.set('hlsPort', String(cfg.hlsPort));
      else url.searchParams.delete('hlsPort');
      if (cfg.whepPath) url.searchParams.set('whepPath', cfg.whepPath);
      else url.searchParams.delete('whepPath');
      window.history.replaceState(null, '', url);
    } catch (err) {
      /* file:// 或受限环境忽略地址栏同步 */
    }
  }

  // ---------- 界面更新 ----------
  function updateViewerAttrs(state, mode) {
    document.body.dataset.viewerState = state;
    document.body.dataset.viewerMode = mode || 'none';
    els.stage.dataset.stageState = state;
  }

  function setModeBadge(mode, state, text) {
    els.modeBadge.dataset.mode = mode; // idle | whep | hls | error
    els.modeBadge.dataset.state = state; // idle | connecting | playing | waiting | error
    els.modeBadgeText.textContent = text;
  }

  function setStatus(tone, pill, detail) {
    els.statusPill.dataset.tone = tone;
    els.statusPill.textContent = pill;
    els.statusText.textContent = detail;
  }

  function setModeText(text) {
    els.modeText.textContent = text;
  }

  function setLiveHint(text, tone) {
    els.liveHint.dataset.tone = tone || 'idle';
    els.liveHintText.textContent = text;
  }

  function setFormError(message) {
    els.formError.textContent = message;
    els.formError.hidden = false;
  }

  function clearFormError() {
    els.formError.textContent = '';
    els.formError.hidden = true;
  }

  function setRoomLabels(room) {
    els.stageRoom.textContent = room ? '房间 ' + room : '房间 —';
    els.stageRoom.title = room || '';
    document.title = room ? 'LabBeam 观看端 · ' + room : 'LabBeam 观看端';
  }

  function showOverlay(kind, title, desc) {
    els.stageOverlay.hidden = false;
    els.stageOverlay.dataset.kind = kind;
    els.overlayTitle.textContent = title;
    els.overlayDesc.textContent = desc;
    els.overlayStart.hidden = !(kind === 'idle' || kind === 'stopped');
    els.overlayResume.hidden = kind !== 'waiting';
    els.overlayRetry.hidden = kind !== 'error';
  }

  function hideOverlay() {
    els.stageOverlay.hidden = true;
  }

  function setControls(state) {
    const active = state === 'connecting' || state === 'playing' || state === 'waiting';
    els.btnStart.disabled = active;
    els.btnStop.disabled = state === 'idle';
    els.btnRetry.disabled = state === 'idle' || state === 'connecting';
    // 连接/播放中锁定地址参数，避免与当前会话不一致；失败后允许改房间/地址再重试。
    els.roomInput.disabled = active;
    els.hostInput.disabled = active;
    els.whepPortInput.disabled = active;
    els.hlsPortInput.disabled = active;
    els.whepPathInput.disabled = active;
  }

  function audioLabel(state) {
    if (state === 'yes') return '音轨：有音频';
    if (state === 'no') return '音轨：未检测到音频';
    if (state === 'unknown') return '音轨：检测中…';
    return '音轨：—';
  }

  function updateMediaMeta() {
    const v = els.media;
    els.metaResolution.textContent = v.videoWidth > 0 ? v.videoWidth + '×' + v.videoHeight : '分辨率 —';
  }

  function getReasons(s) {
    const list = [];
    if (s.whepFailure) list.push({ tag: 'WHEP', text: s.whepFailure });
    if (s.hlsFailure) list.push({ tag: 'HLS', text: s.hlsFailure });
    return list;
  }

  function renderReasons(s) {
    const list = getReasons(s);
    els.reasonList.textContent = '';
    if (!list.length) {
      els.reasonBox.hidden = true;
      return;
    }
    list.forEach(function (item) {
      const li = document.createElement('li');
      const tag = document.createElement('span');
      tag.className = 'reason-tag';
      tag.textContent = item.tag;
      const text = document.createElement('span');
      text.className = 'reason-text';
      text.textContent = item.text;
      li.appendChild(tag);
      li.appendChild(text);
      els.reasonList.appendChild(li);
    });
    els.reasonBox.hidden = false;
  }

  function clearReasons() {
    els.reasonList.textContent = '';
    els.reasonBox.hidden = true;
  }

  function log(message, level) {
    const li = document.createElement('li');
    li.className = 'log-item';
    li.dataset.level = level || 'info';
    const dot = document.createElement('span');
    dot.className = 'log-dot';
    dot.setAttribute('aria-hidden', 'true');
    const time = document.createElement('span');
    time.className = 'log-time';
    time.textContent = clockText();
    const text = document.createElement('span');
    text.className = 'log-text';
    text.textContent = message;
    li.appendChild(dot);
    li.appendChild(time);
    li.appendChild(text);
    els.eventLog.appendChild(li);
    while (els.eventLog.children.length > MAX_LOG_ITEMS) {
      els.eventLog.removeChild(els.eventLog.firstElementChild);
    }
    els.emptyLog.hidden = true;
    els.eventLog.scrollTop = els.eventLog.scrollHeight;
  }

  function refreshPreview() {
    const parsed = validateConfig({
      room: els.roomInput.value,
      host: els.hostInput.value,
      whepPortRaw: els.whepPortInput.value,
      hlsPortRaw: els.hlsPortInput.value,
      whepPath: els.whepPathInput.value,
    });
    const active = session && session.phase !== 'error';
    if (parsed.ok) {
      const ep = buildEndpoints(parsed.cfg);
      els.whepUrl.textContent = ep.whep;
      els.hlsUrl.textContent = ep.hls;
      els.hostSummary.textContent = ep.host + ':' + parsed.cfg.whepPort + '（WHEP） / ' + parsed.cfg.hlsPort + '（HLS）';
      els.whepUrl.classList.remove('is-empty');
      els.hlsUrl.classList.remove('is-empty');
      if (!active) {
        setRoomLabels(parsed.cfg.room);
        updateIdleOverlay(parsed.cfg.room);
      }
    } else {
      els.whepUrl.textContent = '—';
      els.hlsUrl.textContent = '—';
      els.hostSummary.textContent = '—';
      els.whepUrl.classList.add('is-empty');
      els.hlsUrl.classList.add('is-empty');
      if (!active) {
        const room = String(els.roomInput.value || '').trim();
        setRoomLabels(ROOM_RE.test(room) ? room : '');
        updateIdleOverlay(ROOM_RE.test(room) ? room : '');
      }
    }
  }

  function updateIdleOverlay(room) {
    if (document.body.dataset.viewerState !== 'idle') return;
    if (room) {
      showOverlay('idle', '准备观看房间 ' + room, '点击「开始观看」加入房间。优先 WebRTC（WHEP），不可用时自动回退 HLS。');
    } else {
      showOverlay('idle', '准备观看', '填写房间号（或在地址栏加 ?room=<房间号>），然后点击「开始观看」。优先 WebRTC（WHEP），不可用时自动回退 HLS。');
    }
  }

  // ---------- 视频元素 ----------
  function resetVideoElement() {
    const v = els.media;
    try { v.pause(); } catch (err) { /* 忽略 */ }
    try { v.srcObject = null; } catch (err) { /* 忽略 */ }
    if (v.hasAttribute('src')) v.removeAttribute('src');
    try { v.load(); } catch (err) { /* 忽略 */ }
  }

  async function attemptPlay(s) {
    if (!isCurrent(s)) return false;
    try {
      await els.media.play();
      if (s.playBlocked) {
        // 后续事件触发的播放意外成功（例如用户已授予自动播放权限），解除等待
        s.playBlocked = false;
        s.playbackDeadline = Math.max(s.playbackDeadline || 0, performance.now() + 5000);
      }
      return true;
    } catch (err) {
      if (s.cancelled || !isCurrent(s) || (err && err.name === 'AbortError')) return false;
      if (err && err.name === 'NotAllowedError') {
        markPlayBlocked(s);
        return false;
      }
      log('播放调用失败：' + ((err && err.name) || 'Error') + (err && err.message ? '（' + err.message + '）' : ''), 'warn');
      return false;
    }
  }

  function markPlayBlocked(s) {
    if (!isCurrent(s) || s.playBlocked || s.phase === 'playing') return;
    s.playBlocked = true;
    const mode = s.mode === 'hls' ? 'hls' : 'whep';
    log('浏览器自动播放策略阻止了带声音播放（NotAllowedError），需用户点击「继续播放」', 'warn');
    setModeBadge(mode, 'waiting', mode === 'hls' ? 'HLS 回退 · 待播放' : 'WebRTC · 待播放');
    setStatus('warn', '待播放', '浏览器阻止了带声音的自动播放，请点击「继续播放」');
    setLiveHint('等待点击「继续播放」', 'warn');
    showOverlay('waiting', '需要点击才能播放', '浏览器自动播放策略阻止了带声音播放。点击「继续播放」继续当前媒体连接。');
    updateViewerAttrs(mode + '-waiting', mode);
    setControls('waiting');
  }

  async function resumePlayback() {
    const s = session;
    if (!s || s.cancelled) return;
    try {
      await els.media.play();
      s.playBlocked = false;
      s.playbackDeadline = Math.max(s.playbackDeadline || 0, performance.now() + 5000);
      log('已点击「继续播放」，等待画面推进');
      if (s.phase !== 'playing') {
        const mode = s.mode === 'hls' ? 'hls' : 'whep';
        setModeBadge(mode, 'connecting', mode === 'hls' ? 'HLS 回退连接中' : 'WebRTC 连接中');
        setStatus('info', '缓冲中', '已请求播放，等待画面推进…');
        setLiveHint('正在缓冲…', 'info');
        updateViewerAttrs(mode + '-connecting', mode);
        showOverlay('connecting', '正在播放…', '等待画面推进；若仍无画面，页面会继续等待或给出失败原因。');
      }
    } catch (err) {
      if (err && err.name === 'NotAllowedError') {
        log('继续播放仍被浏览器阻止（NotAllowedError），请再次点击「继续播放」', 'warn');
      } else if (!s.cancelled) {
        log('继续播放失败：' + ((err && err.name) || 'Error') + (err && err.message ? '（' + err.message + '）' : ''), 'warn');
      }
    }
  }

  /*
   * 等待“真实出帧”：要求视频没有暂停、分辨率已知、currentTime 连续推进。
   * s.fatal 由连接失败 / HLS 致命错误设置，可让等待立即失败并进入回退或错误状态。
   * 若 s.playBlocked（浏览器拦截自动播放），截止时间顺延，等待用户点击「继续播放」。
   */
  function waitForPlayback(s, timeoutMs, label) {
    return new Promise(function (resolve, reject) {
      let lastTime = -1;
      let advances = 0;
      let settled = false;
      s.playbackDeadline = performance.now() + timeoutMs;

      function finish(fn, value) {
        if (settled) return;
        settled = true;
        clearInterval(timer);
        s.playbackDeadline = 0;
        fn(value);
      }

      const timer = setInterval(function () {
        if (!isCurrent(s)) { finish(reject, cancelledError()); return; }
        if (s.fatal) { finish(reject, s.fatal); return; }
        const v = els.media;
        if (!v.paused && v.readyState >= 2 && v.videoWidth > 0) {
          const t = v.currentTime;
          if (t > 0.02 && t > lastTime + 0.01) advances += 1;
          if (t > lastTime) lastTime = t;
          if (advances >= 2) { finish(resolve, true); return; }
        }
        const now = performance.now();
        if (s.playBlocked) s.playbackDeadline = Math.max(s.playbackDeadline, now + 1500);
        if (now > s.playbackDeadline) {
          finish(reject, new Error(label + '：' + Math.round(timeoutMs / 1000) + ' 秒内未收到可播放画面'));
        }
      }, 100);
    });
  }

  // ---------- 音频检测 ----------
  function setAudioState(s, state) {
    if (s.audioState === state) return;
    const prev = s.audioState;
    s.audioState = state;
    els.metaAudio.textContent = audioLabel(state);
    if (state === 'yes' && prev !== 'yes') {
      log('音轨检测：检测到音频数据（浏览器已解码音频）', 'info');
    } else if (state === 'no' && prev === 'unknown') {
      log('音轨检测：' + Math.round(TIMING.audioDetectMs / 1000) + ' 秒内未检测到音频数据（源可能无音频，或 WebRTC 未协商音频）', 'warn');
    }
  }

  function stopAudioMonitor(s) {
    if (s && s.audioTimer) {
      clearInterval(s.audioTimer);
      s.audioTimer = null;
    }
  }

  function startAudioMonitor(s) {
    stopAudioMonitor(s);
    s.audioState = 'unknown';
    els.metaAudio.textContent = audioLabel('unknown');
    const startedAt = performance.now();

    async function tick() {
      if (!isCurrent(s) || s.phase !== 'playing') return;
      const v = els.media;
      let decoded = 0;
      try { decoded = Number(v.webkitAudioDecodedByteCount || 0); } catch (err) { decoded = 0; }
      if (decoded > 0 || v.mozHasAudio === true) {
        if (s.audioState !== 'yes') setAudioState(s, 'yes');
        return;
      }
      if (s.mode === 'whep' && s.pc) {
        // 协商结果没有音频（例如原路径 WHEP 只有 H.264）时立即给出“未检测到音频”
        try {
          const transceivers = s.pc.getTransceivers();
          const audioTr = transceivers.find(function (t) {
            return t.receiver && t.receiver.track && t.receiver.track.kind === 'audio';
          });
          if (audioTr) {
            const dir = audioTr.currentDirection;
            if (dir === 'inactive' || dir === 'stopped' || dir === 'sendonly') {
              if (s.audioState !== 'no') setAudioState(s, 'no');
              return;
            }
          }
        } catch (err) { /* 忽略 */ }
        try {
          const stats = await s.pc.getStats();
          let audioBytes = 0;
          stats.forEach(function (report) {
            if (report.type === 'inbound-rtp' && report.kind === 'audio') {
              audioBytes += Number(report.bytesReceived || 0);
              if (Number(report.framesDecoded || 0) > 0) audioBytes = Math.max(audioBytes, 1);
            }
          });
          if (audioBytes > 0) {
            if (s.audioState !== 'yes') setAudioState(s, 'yes');
            return;
          }
        } catch (err) { /* getStats 失败不影响播放 */ }
      }
      if (performance.now() - startedAt > TIMING.audioDetectMs && s.audioState === 'unknown') {
        setAudioState(s, 'no');
      }
    }

    tick();
    s.audioTimer = setInterval(tick, 600);
  }

  // ---------- 播放中看守（防止静默假死） ----------
  function stopWatchdog(s) {
    if (s && s.watchdogTimer) {
      clearInterval(s.watchdogTimer);
      s.watchdogTimer = null;
    }
  }

  function startWatchdog(s, stallMs) {
    stopWatchdog(s);
    const v = els.media;
    s.lastMediaTime = v.currentTime;
    s.lastProgressAt = performance.now();
    s.stallMs = stallMs;
    s.watchdogTimer = setInterval(function () {
      if (!isCurrent(s) || s.phase !== 'playing') return;
      const t = v.currentTime;
      if (t > s.lastMediaTime + 0.01) {
        s.lastMediaTime = t;
        s.lastProgressAt = performance.now();
        return;
      }
      if (v.paused) {
        s.lastProgressAt = performance.now();
        return;
      }
      const stalledFor = performance.now() - s.lastProgressAt;
      if (stalledFor < s.stallMs) return;
      const secs = Math.round(stalledFor / 1000);
      log('媒体画面停止推进（约 ' + secs + ' 秒无新帧）', 'warn');
      if (s.mode === 'whep') {
        interruptWhep(s, '超过 ' + secs + ' 秒未收到新画面');
      } else {
        s.interrupted = true;
        s.hlsFailure = '播放中断：超过 ' + secs + ' 秒未收到新画面（房间可能已停止推流，或网络中断）';
        log('HLS 播放中断：' + s.hlsFailure, 'error');
        cleanupHls(s);
        failSession(s);
      }
    }, 1000);
  }

  // ---------- WHEP ----------
  function waitForIceGathering(pc, timeoutMs) {
    return new Promise(function (resolve) {
      if (pc.iceGatheringState === 'complete') {
        resolve({ complete: true });
        return;
      }
      let done = false;
      let timer = null;
      function finish(complete) {
        if (done) return;
        done = true;
        pc.removeEventListener('icegatheringstatechange', onStateChange);
        pc.removeEventListener('icecandidate', onCandidate);
        if (timer) clearTimeout(timer);
        resolve({ complete: complete });
      }
      function onStateChange() {
        if (pc.iceGatheringState === 'complete') finish(true);
      }
      function onCandidate(event) {
        // 某些实现用 candidate=null 表示收集结束；最终以 iceGatheringState 为准
        if (!event.candidate && pc.iceGatheringState === 'complete') finish(true);
      }
      pc.addEventListener('icegatheringstatechange', onStateChange);
      pc.addEventListener('icecandidate', onCandidate);
      timer = setTimeout(function () {
        finish(pc.iceGatheringState === 'complete');
      }, timeoutMs);
    });
  }

  function onWhepConnectionState(s, pc) {
    const state = pc.connectionState;
    if (s.phase === 'connecting') {
      if (state === 'failed') {
        s.fatal = new Error('WebRTC 连接失败（connectionState=failed，ICE ' + pc.iceConnectionState + '）');
        if (s.abort) {
          try { s.abort.abort(); } catch (err) { /* 忽略 */ }
        }
      } else if (state === 'connected') {
        log('WHEP：connectionState=connected');
      }
      return;
    }
    if (s.phase !== 'playing') return;
    if (state === 'failed') {
      interruptWhep(s, 'WebRTC 连接失败（connectionState=failed，ICE ' + pc.iceConnectionState + '）');
    } else if (state === 'disconnected') {
      if (!s.disconnectTimer) {
        setStatus('warn', '中断等待', 'WebRTC 连接中断，等待恢复…');
        setLiveHint('WebRTC 连接中断，等待恢复…', 'warn');
        log('WHEP：connectionState=disconnected，等待 ' + TIMING.whepDisconnectGraceMs / 1000 + ' 秒恢复', 'warn');
        s.disconnectTimer = setTimeout(function () {
          s.disconnectTimer = null;
          if (isCurrent(s) && s.pc === pc && s.phase === 'playing' && s.mode === 'whep' && pc.connectionState === 'disconnected') {
            interruptWhep(s, 'WebRTC 连接中断超过 ' + TIMING.whepDisconnectGraceMs / 1000 + ' 秒未恢复');
          }
        }, TIMING.whepDisconnectGraceMs);
      }
    } else if (state === 'connected') {
      if (s.disconnectTimer) {
        clearTimeout(s.disconnectTimer);
        s.disconnectTimer = null;
        log('WHEP：连接已恢复');
        setStatus('ok', '播放中', '播放中（WebRTC）');
        setLiveHint('WebRTC 直播中', 'ok');
      }
    }
  }

  function interruptWhep(s, reason) {
    if (!isCurrent(s) || s.phase !== 'playing' || s.mode !== 'whep' || s.interrupted) return;
    s.interrupted = true;
    s.whepFailure = '播放中断：' + reason;
    log('WebRTC 播放中断：' + reason, 'warn');
    stopWatchdog(s);
    stopAudioMonitor(s);
    cleanupWhep(s);
    fallbackToHls(s, s.whepFailure);
  }

  function cleanupWhep(s) {
    if (!s) return;
    if (s.disconnectTimer) {
      clearTimeout(s.disconnectTimer);
      s.disconnectTimer = null;
    }
    if (s.abort) {
      try { s.abort.abort(); } catch (err) { /* 忽略 */ }
      s.abort = null;
    }
    const locationUrl = s.whepLocation;
    s.whepLocation = null;
    const pc = s.pc;
    s.pc = null;
    if (pc) {
      pc.onconnectionstatechange = null;
      pc.oniceconnectionstatechange = null;
      pc.ontrack = null;
    }
    if (s.remoteStream) {
      s.remoteStream.getTracks().forEach(function (track) {
        try { track.stop(); } catch (err) { /* 忽略 */ }
      });
      s.remoteStream = null;
    }
    if (els.media.srcObject) {
      try { els.media.srcObject = null; } catch (err) { /* 忽略 */ }
    }
    try { els.media.pause(); } catch (err) { /* 忽略 */ }

    // 释放 WHEP 会话：先发 DELETE，等它返回（最多 1.2 秒）再关闭 RTCPeerConnection。
    // 若先关连接，MediaMTX 会立刻判定会话结束，DELETE 反而会收到 404（会话已不存在）。
    if (!pc) return;
    if (!locationUrl) {
      try { pc.close(); } catch (err) { /* 忽略 */ }
      return;
    }
    let pcClosed = false;
    function closePc() {
      if (pcClosed) return;
      pcClosed = true;
      try { pc.close(); } catch (err) { /* 忽略 */ }
    }
    const releaseTimer = setTimeout(closePc, 1200);
    try {
      fetch(locationUrl, { method: 'DELETE', mode: 'cors', credentials: 'omit', keepalive: true })
        .then(function (res) {
          if (res.ok) log('WHEP：已释放会话（DELETE → HTTP ' + res.status + '）', 'info');
          else log('WHEP：释放会话返回 HTTP ' + res.status + '（会话可能已由服务端关闭）', 'info');
        })
        .catch(function () { /* 释放失败不影响停止/回退 */ })
        .finally(function () {
          clearTimeout(releaseTimer);
          closePc();
        });
    } catch (err) {
      clearTimeout(releaseTimer);
      closePc();
    }
  }

  async function runWhep(s) {
    s.mode = 'whep';
    s.phase = 'connecting';
    s.fatal = null;
    s.wasPlaying = false;
    s.interrupted = false;
    s.playBlocked = false;
    s.whepFailure = null;
    s.hlsFailure = null;
    s.whepLocation = null;
    s.hls = null;
    s.audioState = 'unknown';

    const pc = new RTCPeerConnection({ iceServers: [] });
    s.pc = pc;
    const remoteStream = new MediaStream();
    s.remoteStream = remoteStream;

    // 只接收：视频 + 音频。非 trickle 模式下候选随 offer 一并 POST。
    pc.addTransceiver('video', { direction: 'recvonly' });
    pc.addTransceiver('audio', { direction: 'recvonly' });

    pc.ontrack = function (event) {
      if (!isCurrent(s) || s.pc !== pc) return;
      if (event.track) {
        remoteStream.addTrack(event.track);
        log('WHEP：收到远端' + (event.track.kind === 'audio' ? '音频' : '视频') + '轨道');
      }
      if (els.media.srcObject !== remoteStream) els.media.srcObject = remoteStream;
      attemptPlay(s);
    };

    pc.onconnectionstatechange = function () {
      if (!isCurrent(s) || s.pc !== pc) return;
      onWhepConnectionState(s, pc);
    };
    pc.oniceconnectionstatechange = function () {
      if (!isCurrent(s) || s.pc !== pc) return;
      if (s.phase === 'playing' && pc.iceConnectionState === 'failed') {
        interruptWhep(s, 'ICE 连接失败（iceConnectionState=failed）');
      }
    };

    log('WHEP：创建 RTCPeerConnection（recvonly video+audio，非 trickle）');
    const offer = await pc.createOffer();
    throwIfStale(s);
    await pc.setLocalDescription(offer);
    throwIfStale(s);

    const gathering = await waitForIceGathering(pc, TIMING.whepIceGatherMs);
    throwIfStale(s);
    if (gathering.complete) {
      log('WHEP：ICE gathering 完成（等待上限 ' + TIMING.whepIceGatherMs / 1000 + ' 秒），携带已收集候选发送 offer');
    } else {
      log('WHEP：ICE gathering 等待 ' + TIMING.whepIceGatherMs / 1000 + ' 秒未完成，使用已收集候选继续（非 trickle）', 'warn');
    }
    const localSdp = pc.localDescription && pc.localDescription.sdp;
    if (!localSdp || localSdp.indexOf('v=0') === -1) throw new Error('WHEP：未能生成本地 SDP offer');

    // POST application/sdp
    const controller = new AbortController();
    s.abort = controller;
    let timedOut = false;
    const requestTimer = setTimeout(function () {
      timedOut = true;
      controller.abort();
    }, TIMING.whepRequestMs);
    let response;
    try {
      response = await fetch(s.endpoints.whep, {
        method: 'POST',
        mode: 'cors',
        credentials: 'omit',
        cache: 'no-store',
        headers: { 'Content-Type': 'application/sdp', 'Accept': 'application/sdp' },
        body: localSdp,
        signal: controller.signal,
      });
    } catch (err) {
      if (s.cancelled || !isCurrent(s)) throw cancelledError();
      if (s.fatal) throw s.fatal;
      if (err && err.name === 'AbortError') {
        if (timedOut) throw new Error('WHEP 请求超时（' + TIMING.whepRequestMs / 1000 + ' 秒未响应）');
        throw cancelledError();
      }
      throw new Error('WHEP 请求失败（网络不可达或跨源被拒绝）：' + errorText(err));
    } finally {
      clearTimeout(requestTimer);
      if (s.abort === controller) s.abort = null;
    }
    throwIfStale(s);

    if (response.status !== 201) {
      let detail = '';
      try { detail = normalizeWhitespace(await response.text()); } catch (err) { /* 忽略正文读取失败 */ }
      let hint = '';
      if (response.status === 404) hint = '（WHEP 路径 ' + s.endpoints.whepPath + ' 尚未发布或已下线，边车可能未运行）';
      else if (response.status === 400) hint = '（SDP / 编解码协商被拒绝）';
      throw new Error('WHEP 返回 HTTP ' + response.status + hint + (detail ? '：' + truncate(detail, 140) : ''));
    }

    const answerSdp = await response.text();
    throwIfStale(s);
    if (!answerSdp || answerSdp.indexOf('v=0') === -1) throw new Error('WHEP 响应 201 但未返回有效 SDP answer');
    const locationHeader = response.headers.get('Location') || response.headers.get('location');
    if (locationHeader) {
      try { s.whepLocation = new URL(locationHeader, s.endpoints.whep).href; } catch (err) { s.whepLocation = locationHeader; }
    }
    log('WHEP：POST ' + s.endpoints.whep + ' → HTTP 201，已收到 answer SDP');
    try {
      await pc.setRemoteDescription({ type: 'answer', sdp: answerSdp });
    } catch (err) {
      if (s.fatal) throw s.fatal;
      throw new Error('WHEP：设置远端 answer SDP 失败：' + errorText(err));
    }
    throwIfStale(s);
    log('WHEP：已设置远端 answer，等待 ICE 连通与视频帧');

    await waitForPlayback(s, TIMING.whepPlayMs, 'WHEP');
    throwIfStale(s);

    const connState = pc.connectionState;
    if (connState === 'failed' || connState === 'closed') {
      throw new Error('WebRTC 连接失败（connectionState=' + connState + '，ICE ' + pc.iceConnectionState + '）');
    }
  }

  // ---------- HLS ----------
  async function probeHlsManifest(s, url) {
    const controller = new AbortController();
    s.abort = controller;
    let timedOut = false;
    const timer = setTimeout(function () {
      timedOut = true;
      controller.abort();
    }, TIMING.hlsProbeMs);
    try {
      const response = await fetch(url, {
        method: 'GET',
        mode: 'cors',
        credentials: 'omit',
        cache: 'no-store',
        signal: controller.signal,
      });
      let text = '';
      try { text = await response.text(); } catch (err) { /* 忽略正文读取失败 */ }
      if (!response.ok) {
        if (response.status === 404) return { ok: false, reason: 'HTTP 404（房间尚未推流或已离线）' };
        return { ok: false, reason: 'HTTP ' + response.status };
      }
      if (text.indexOf('#EXTM3U') === -1) return { ok: false, reason: '响应不是 HLS 清单（HTTP ' + response.status + '）' };
      return { ok: true, status: response.status };
    } catch (err) {
      if (s.cancelled || !isCurrent(s)) throw cancelledError();
      if (timedOut) return { ok: false, reason: '请求超时（' + TIMING.hlsProbeMs / 1000 + ' 秒）' };
      return { ok: false, reason: '请求失败（MediaMTX 不可达或跨源被拒绝）：' + errorText(err) };
    } finally {
      clearTimeout(timer);
      if (s.abort === controller) s.abort = null;
    }
  }

  function describeHlsError(data) {
    if (!data) return '未知 HLS 错误';
    const parts = [];
    parts.push(HLS_DETAIL_TEXT[data.details] || data.details || 'HLS 错误');
    const code = data.response && data.response.code;
    if (code) parts.push('HTTP ' + code);
    if (data.details) parts.push('details=' + data.details);
    if (data.frag && data.frag.url) {
      try {
        const fragUrl = new URL(data.frag.url, window.location.href);
        parts.push('分片 ' + fragUrl.pathname);
      } catch (err) { /* 忽略 */ }
    }
    const msg = data.error && data.error.message;
    if (msg && msg !== data.details) parts.push(truncate(msg, 100));
    return parts.join('，');
  }

  function onHlsError(s, data) {
    if (!data) return;
    if (data.fatal) {
      const reason = describeHlsError(data);
      if (s.phase === 'connecting') {
        if (!s.fatal) s.fatal = new Error(reason);
        return;
      }
      if (s.phase === 'playing') {
        if (s.handlingFatal) return;
        s.handlingFatal = true;
        s.interrupted = true;
        s.hlsFailure = '播放中断：' + reason;
        log('HLS 播放中断：' + reason, 'error');
        cleanupHls(s);
        failSession(s);
      }
      return;
    }
    // 非致命错误：hls.js 会自动重试；节流记录，避免事件区刷屏
    const details = data.details || 'unknown';
    const now = performance.now();
    if (now - (s.hlsWarnAt[details] || 0) > TIMING.hlsLogThrottleMs) {
      s.hlsWarnAt[details] = now;
      const code = data.response && data.response.code ? '（HTTP ' + data.response.code + '）' : '';
      log('HLS 重试中：' + (HLS_DETAIL_TEXT[details] || details) + code, 'warn');
    }
  }

  function cleanupHls(s) {
    if (!s) return;
    if (s.hls) {
      const hls = s.hls;
      s.hls = null;
      try { if (typeof hls.off === 'function') hls.off(); } catch (err) { /* 忽略 */ }
      try { hls.destroy(); } catch (err) { /* 忽略 */ }
    }
    if (s.nativeErrorHandler) {
      els.media.removeEventListener('error', s.nativeErrorHandler);
      s.nativeErrorHandler = null;
    }
    s.nativeHls = false;
    const v = els.media;
    if (v.hasAttribute('src')) {
      v.removeAttribute('src');
      try { v.load(); } catch (err) { /* 忽略 */ }
    }
    try { v.pause(); } catch (err) { /* 忽略 */ }
  }

  async function runHls(s) {
    s.mode = 'hls';
    s.phase = 'connecting';
    s.fatal = null;
    s.hlsFailure = null;
    s.playBlocked = false;
    s.handlingFatal = false;
    s.hlsWarnAt = {};
    s.audioState = 'unknown';

    const url = s.endpoints.hls;
    const HlsCtor = window.Hls;

    log('HLS：预检清单 ' + url);
    const probe = await probeHlsManifest(s, url);
    throwIfStale(s);
    if (!probe.ok) throw new Error('HLS 清单不可用：' + probe.reason);
    log('HLS：清单可访问（HTTP ' + probe.status + '）');

    resetVideoElement();

    if (HlsCtor && typeof HlsCtor.isSupported === 'function' && HlsCtor.isSupported()) {
      const hls = new HlsCtor({
        lowLatencyMode: true, // MediaMTX 默认 hlsVariant: lowLatency（LL-HLS）
        enableWorker: true,
        backBufferLength: 30,
        maxBufferLength: 10,
        manifestLoadingMaxRetry: TIMING.hlsManifestRetry,
        manifestLoadingRetryDelay: 500,
        levelLoadingMaxRetry: TIMING.hlsLevelRetry,
        levelLoadingRetryDelay: 500,
        fragLoadingMaxRetry: TIMING.hlsFragRetry,
        fragLoadingRetryDelay: 500,
      });
      s.hls = hls;

      hls.on(HlsCtor.Events.ERROR, function (event, data) {
        if (!isCurrent(s) || s.hls !== hls) return;
        onHlsError(s, data);
      });
      hls.on(HlsCtor.Events.MANIFEST_PARSED, function () {
        if (!isCurrent(s) || s.hls !== hls) return;
        log('HLS：已解析清单（hls.js ' + (HlsCtor.version || '?') + '，' + (hls.levels ? hls.levels.length : 0) + ' 个码率层）');
        attemptPlay(s);
      });

      log('HLS：启动 hls.js（lowLatencyMode=true）并加载清单');
      hls.loadSource(url);
      hls.attachMedia(els.media);

      await waitForPlayback(s, TIMING.hlsPlayMs, 'HLS');
      throwIfStale(s);
      return;
    }

    // Safari 等原生 HLS 兜底（Chromium/Edge 不走这里）
    if (typeof els.media.canPlayType === 'function' && els.media.canPlayType('application/vnd.apple.mpegurl')) {
      log('HLS：浏览器不支持 MediaSource，改用原生 HLS 播放');
      s.nativeHls = true;
      s.nativeErrorHandler = function () {
        if (!isCurrent(s)) return;
        const mediaErr = els.media.error;
        s.fatal = new Error('浏览器原生 HLS 播放失败' + (mediaErr && mediaErr.message ? '（' + mediaErr.message + '）' : ''));
      };
      els.media.addEventListener('error', s.nativeErrorHandler);
      els.media.src = url;
      els.media.load();
      attemptPlay(s);
      await waitForPlayback(s, TIMING.hlsPlayMs, 'HLS（浏览器原生）');
      throwIfStale(s);
      return;
    }

    throw new Error('当前浏览器不支持 HLS（MediaSource 不可用，且无原生 HLS 支持）');
  }

  // ---------- 会话流程 ----------
  function createSession(cfg) {
    return {
      id: ++sessionSeq,
      cfg: cfg,
      endpoints: buildEndpoints(cfg),
      cancelled: false,
      mode: 'whep', // whep | hls
      phase: 'connecting', // connecting | playing | error
      wasPlaying: false,
      interrupted: false,
      playBlocked: false,
      playbackDeadline: 0,
      fatal: null,
      pc: null,
      remoteStream: null,
      whepLocation: null,
      hls: null,
      nativeHls: false,
      nativeErrorHandler: null,
      abort: null,
      disconnectTimer: null,
      watchdogTimer: null,
      lastMediaTime: 0,
      lastProgressAt: 0,
      stallMs: 0,
      audioTimer: null,
      audioState: 'unknown',
      whepFailure: null,
      hlsFailure: null,
      handlingFatal: false,
      hlsWarnAt: {},
    };
  }

  function stopSession() {
    const s = session;
    if (!s) return;
    session = null;
    s.cancelled = true;
    stopWatchdog(s);
    stopAudioMonitor(s);
    cleanupWhep(s);
    cleanupHls(s);
    resetVideoElement();
  }

  async function connectSession(s) {
    // 阶段一：WHEP（webrtc_<房间>/whep）
    setModeBadge('whep', 'connecting', 'WebRTC 连接中');
    setStatus('info', '连接中', '正在建立 WebRTC 连接（WHEP）…');
    setModeText('WebRTC（WHEP，' + s.endpoints.whepPath + '）· 连接中');
    setLiveHint('正在连接 WebRTC…', 'info');
    updateViewerAttrs('whep-connecting', 'whep');
    showOverlay('connecting', '正在连接房间 ' + s.cfg.room, 'WHEP 优先：等待 ICE 收集并协商 SDP；失败将自动回退 HLS。');
    renderReasons(s);
    log('开始观看房间 ' + s.cfg.room + '（WHEP 优先，HLS 回退）');
    log('WHEP 地址：' + s.endpoints.whep);

    try {
      await runWhep(s);
      if (!isCurrent(s)) return;
      enterPlaying(s, 'whep');
    } catch (err) {
      if (s.cancelled || !isCurrent(s) || (err && err.cancelled)) return;
      if (s.phase === 'playing') return;
      const reason = errorText(err);
      s.whepFailure = reason;
      log('WHEP 失败：' + reason, 'warn');
      cleanupWhep(s);
      await fallbackToHls(s, reason);
    }
  }

  async function fallbackToHls(s, whepReason) {
    if (!isCurrent(s)) return;
    s.whepFailure = whepReason || s.whepFailure || 'WHEP 不可用';
    s.hlsFailure = null;
    s.mode = 'hls';
    s.phase = 'connecting';
    s.fatal = null;
    s.playBlocked = false;
    s.hls = null;
    s.nativeHls = false;

    setModeBadge('hls', 'connecting', 'HLS 回退连接中');
    setStatus('warn', '回退中', 'WHEP 不可用，正在回退 HLS…');
    setModeText('HLS 回退（原路径 room_' + s.cfg.room + '）· 连接中');
    setLiveHint('回退 HLS…', 'warn');
    updateViewerAttrs('hls-connecting', 'hls');
    showOverlay('connecting', 'WHEP 不可用，正在回退 HLS', '原因：' + s.whepFailure + '。正在尝试原路径 HLS（room_' + s.cfg.room + '）。');
    renderReasons(s);
    log('回退 HLS：' + s.endpoints.hls);

    try {
      await runHls(s);
      if (!isCurrent(s)) return;
      enterPlaying(s, 'hls');
    } catch (err) {
      if (s.cancelled || !isCurrent(s) || (err && err.cancelled)) return;
      const reason = errorText(err);
      s.hlsFailure = reason;
      log('HLS 失败：' + reason, 'error');
      cleanupHls(s);
      failSession(s);
    }
  }

  function enterPlaying(s, mode) {
    if (!isCurrent(s) || s.phase === 'playing') return;
    s.phase = 'playing';
    s.mode = mode;
    s.playBlocked = false;
    s.wasPlaying = true;

    if (mode === 'whep') {
      setModeBadge('whep', 'playing', 'WebRTC');
      setStatus('ok', '播放中', '播放中（WebRTC）');
      setModeText('WebRTC（WHEP，' + s.endpoints.whepPath + '）');
      setLiveHint('WebRTC 直播中', 'ok');
    } else {
      setModeBadge('hls', 'playing', 'HLS 回退');
      setStatus('warn', 'HLS 回退', '播放中（HLS 回退）');
      setModeText('HLS 回退（原路径 room_' + s.cfg.room + '）');
      setLiveHint('HLS 回退直播中', 'warn');
    }
    updateViewerAttrs(mode + '-playing', mode);
    hideOverlay();
    renderReasons(s); // 回退播放时保留 WHEP 失败原因
    log(mode === 'whep' ? 'WHEP：已出帧，进入播放（WebRTC）' : 'HLS：已出帧，进入播放（HLS 回退）', 'ok');
    updateMediaMeta();
    setControls('playing');
    startAudioMonitor(s);
    startWatchdog(s, mode === 'whep' ? TIMING.whepStallMs : TIMING.hlsStallMs);
  }

  function failSession(s) {
    if (!isCurrent(s) || s.phase === 'error') return;
    const interrupted = !!s.interrupted;
    s.phase = 'error';
    s.playBlocked = false;
    stopWatchdog(s);
    stopAudioMonitor(s);
    if (s.abort) {
      try { s.abort.abort(); } catch (err) { /* 忽略 */ }
      s.abort = null;
    }
    cleanupWhep(s);
    cleanupHls(s);
    resetVideoElement();

    renderReasons(s);
    setModeBadge('error', 'error', '离线');
    setModeText('未建立媒体连接（WHEP 与 HLS 均不可用）');
    updateViewerAttrs('error', 'error');
    if (interrupted) {
      setStatus('err', '已中断', '媒体中断：房间可能已停止推流，或 MediaMTX 不可达');
      showOverlay('error', '媒体已中断', '播放过程中媒体流中断；房间可能已停止推流，或 MediaMTX 不可达。点击「重试」可重新建立连接。');
      setLiveHint('媒体中断', 'err');
      log('观看结束：媒体流中断，WHEP 与 HLS 均不可用', 'error');
    } else {
      setStatus('err', '离线', '无法播放：WHEP 与 HLS 均失败（房间可能尚未推流或已离线）');
      showOverlay('error', '无法播放', '房间可能尚未推流、已停止推流，或 MediaMTX 不可达。请确认房间号与 MediaMTX 地址后点击「重试」。');
      setLiveHint('房间离线或媒体不可用', 'err');
      log('观看失败：WHEP 与 HLS 均不可用（房间离线或 MediaMTX 不可达）', 'error');
    }
    els.metaResolution.textContent = '分辨率 —';
    els.metaAudio.textContent = audioLabel('none');
    setControls('error');
  }

  function start() {
    clearFormError();
    const parsed = readFormConfig();
    if (!parsed.ok) {
      setFormError(parsed.errors[0]);
      log('参数校验失败：' + parsed.errors[0], 'warn');
      return;
    }
    const cfg = parsed.cfg;

    // 规整表单并写回地址栏（?room=...&host=...&whepPort=...&hlsPort=...）
    els.roomInput.value = cfg.room;
    els.hostInput.value = cfg.host;
    els.whepPortInput.value = String(cfg.whepPort);
    els.hlsPortInput.value = String(cfg.hlsPort);
    els.whepPathInput.value = cfg.whepPath;
    syncUrl(cfg);

    if (session) stopSession(); // 重试/重新开始：静默释放旧会话
    const s = createSession(cfg);
    session = s;
    setRoomLabels(cfg.room);
    const ep = s.endpoints;
    els.whepUrl.textContent = ep.whep;
    els.hlsUrl.textContent = ep.hls;
    els.hostSummary.textContent = ep.host + ':' + cfg.whepPort + '（WHEP） / ' + cfg.hlsPort + '（HLS）';
    els.whepUrl.classList.remove('is-empty');
    els.hlsUrl.classList.remove('is-empty');

    connectSession(s).catch(function (err) {
      if (!isCurrent(s)) return;
      log('内部错误：' + errorText(err), 'error');
      if (!s.hlsFailure && !s.whepFailure) s.hlsFailure = '内部错误：' + errorText(err);
      cleanupWhep(s);
      cleanupHls(s);
      failSession(s);
    });
  }

  function stop() {
    const hadSession = !!session;
    if (session) stopSession();
    clearReasons();
    setModeBadge('idle', 'idle', '未连接');
    setStatus('idle', hadSession ? '已停止' : '未开始', hadSession ? '已停止观看；点击「开始观看」可重新连接' : '尚未开始观看');
    setModeText('未建立媒体连接');
    setLiveHint('已停止观看', 'idle');
    updateViewerAttrs('idle', 'none');
    showOverlay('stopped', '已停止观看', '媒体连接已释放。点击「开始观看」可重新连接当前房间。');
    els.metaResolution.textContent = '分辨率 —';
    els.metaAudio.textContent = audioLabel('none');
    setControls('idle');
    if (hadSession) log('已停止观看，释放媒体连接', 'info');
  }

  function retry() {
    start();
  }

  function releaseOnPageHide() {
    const s = session;
    if (!s) return;
    session = null;
    s.cancelled = true;
    stopWatchdog(s);
    stopAudioMonitor(s);
    cleanupWhep(s);
    cleanupHls(s);
  }

  // ---------- 只读验收快照（供浏览器自动化读取；不改变页面状态） ----------
  async function acceptanceSnapshot() {
    const s = session;
    const v = els.media;
    const snapshot = {
      viewerState: document.body.dataset.viewerState,
      mode: document.body.dataset.viewerMode,
      room: s ? s.cfg.room : String(els.roomInput.value || '').trim(),
      phase: s ? s.phase : 'idle',
      whepUrl: s ? s.endpoints.whep : null,
      hlsUrl: s ? s.endpoints.hls : null,
      whepFailure: s ? s.whepFailure : null,
      hlsFailure: s ? s.hlsFailure : null,
      audioState: s ? s.audioState : 'none',
      video: {
        readyState: v.readyState,
        paused: v.paused,
        currentTime: v.currentTime,
        videoWidth: v.videoWidth,
        videoHeight: v.videoHeight,
        webkitAudioDecodedByteCount: Number(v.webkitAudioDecodedByteCount || 0),
        hasSrc: v.hasAttribute('src'),
        hasSrcObject: !!v.srcObject,
        audioTracks: v.srcObject && v.srcObject.getAudioTracks
          ? v.srcObject.getAudioTracks().map(function (t) { return { muted: t.muted, readyState: t.readyState, enabled: t.enabled }; })
          : [],
      },
    };
    if (s && s.pc) {
      const pc = s.pc;
      snapshot.pc = {
        connectionState: pc.connectionState,
        iceConnectionState: pc.iceConnectionState,
        iceGatheringState: pc.iceGatheringState,
        signalingState: pc.signalingState,
      };
      try {
        snapshot.transceivers = pc.getTransceivers().map(function (t) {
          return {
            kind: t.receiver && t.receiver.track ? t.receiver.track.kind : 'unknown',
            currentDirection: t.currentDirection,
            desiredDirection: t.direction,
          };
        });
      } catch (err) { /* 忽略 */ }
      try {
        const stats = await pc.getStats();
        const inbound = [];
        stats.forEach(function (report) {
          if (report.type === 'inbound-rtp') {
            inbound.push({
              kind: report.kind,
              packetsReceived: report.packetsReceived,
              bytesReceived: report.bytesReceived,
              framesDecoded: report.framesDecoded,
              framesPerSecond: report.framesPerSecond,
              audioLevel: report.audioLevel,
              totalAudioEnergy: report.totalAudioEnergy,
            });
          }
        });
        snapshot.rtcInbound = inbound;
      } catch (err) {
        snapshot.rtcStatsError = errorText(err);
      }
    }
    return snapshot;
  }

  window.LabBeamViewer = Object.freeze({ snapshot: acceptanceSnapshot });

  // ---------- 初始化 ----------
  function renderIdle() {
    clearReasons();
    setModeBadge('idle', 'idle', '未连接');
    setStatus('idle', '未开始', '尚未开始观看');
    setModeText('未建立媒体连接');
    setLiveHint('等待开始', 'idle');
    updateViewerAttrs('idle', 'none');
    const room = String(els.roomInput.value || '').trim();
    updateIdleOverlay(ROOM_RE.test(room) ? room : '');
    els.metaResolution.textContent = '分辨率 —';
    els.metaAudio.textContent = audioLabel('none');
    setControls('idle');
  }

  function init() {
    const initial = parseUrlConfig();
    els.roomInput.value = initial.room;
    els.hostInput.value = initial.host;
    els.whepPortInput.value = initial.whepPortRaw;
    els.hlsPortInput.value = initial.hlsPortRaw;
    els.whepPathInput.value = initial.whepPath;

    refreshPreview();
    renderIdle();
    log('页面就绪：等待点击「开始观看」（阶段 2 静态观看页，WHEP 优先 / HLS 回退）');
    if (initial.room && !ROOM_RE.test(initial.room)) {
      log('地址栏中的房间号不合法（需 1–32 位字母、数字、下划线或连字符）', 'warn');
    }
    const parsed = validateConfig(initial);
    if (parsed.ok) {
      const ep = buildEndpoints(parsed.cfg);
      log('房间 ' + parsed.cfg.room + '：WHEP ' + ep.whep);
      log('HLS 回退地址：' + ep.hls);
    }
  }

  // ---------- 事件绑定 ----------
  els.btnStart.addEventListener('click', start);
  els.btnStop.addEventListener('click', stop);
  els.btnRetry.addEventListener('click', retry);
  els.overlayStart.addEventListener('click', start);
  els.overlayRetry.addEventListener('click', retry);
  els.overlayResume.addEventListener('click', resumePlayback);

  els.btnClearLog.addEventListener('click', function () {
    els.eventLog.textContent = '';
    els.emptyLog.hidden = false;
  });

  [els.roomInput, els.hostInput, els.whepPortInput, els.hlsPortInput, els.whepPathInput].forEach(function (input) {
    input.addEventListener('input', function () {
      clearFormError();
      refreshPreview();
    });
  });

  els.roomInput.addEventListener('keydown', function (event) {
    if (event.key === 'Enter') {
      event.preventDefault();
      start();
    }
  });

  els.media.addEventListener('resize', updateMediaMeta);

  els.media.addEventListener('waiting', function () {
    const s = session;
    if (!s || s.cancelled || s.phase !== 'playing') return;
    setLiveHint(s.mode === 'whep' ? 'WebRTC 缓冲中…' : 'HLS 缓冲中…', 'warn');
  });

  els.media.addEventListener('playing', function () {
    const s = session;
    if (!s || s.cancelled || s.phase !== 'playing') return;
    setLiveHint(s.mode === 'whep' ? 'WebRTC 直播中' : 'HLS 回退直播中', s.mode === 'whep' ? 'ok' : 'warn');
  });

  window.addEventListener('pagehide', releaseOnPageHide);

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
