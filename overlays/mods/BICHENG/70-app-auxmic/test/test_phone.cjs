const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { test } = require('node:test');

const html = fs.readFileSync(path.join(__dirname, '../root/usr/local/share/auxmic/phone.html'), 'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
new vm.Script(script);
const hooks = `globalThis.api = {
  fetchTimed, failTransport, reconnectTransport, pollServiceVersion, sendChunk, startCapture, stopCapture,
  worklet: WORKLET_SOURCE,
  seed() {
    audioContext = { state: 'running', close: async () => {} };
    lastTrack = { readyState: 'live', getSettings: () => ({ sampleRate: 48000 }) };
    wakeLock = { released: false, release: async () => {} };
    session = { token: 'old', status_url: '/old/status', chunk_url: '/old/chunk' };
    phoneRevision = 'loaded'; accepting = true;
  },
  state: () => ({ session, sequence, transportFailed, audioContext, wakeLock, phoneRevision, reloadPending }),
  captureEndHandler: () => recoverCapture.bind(null, captureGeneration),
  stopped() { audioContext = null; lastTrack = null; wakeLock = null; session = null; autoStartEnabled = false; captureGeneration++; },
};})();`;

function fixture(fetcher, browser = {}) {
  const timers = new Map();
  let timerId = 0;
  const element = { textContent: '', getContext: () => ({}), classList: { add() {} } };
  const context = vm.createContext({
    console, AbortController, TypeError, performance, Float32Array, Int16Array,
    navigator: { userAgent: 'test' },
    document: { hidden: false, getElementById: () => element, createElement: () => element },
    localStorage: { getItem: () => 'paired' },
    fetch: (...args) => fetcher(...args),
    setTimeout: callback => { timers.set(++timerId, callback); return timerId; },
    clearTimeout: id => timers.delete(id),
    ...browser,
  });
  context.window = context;
  vm.runInContext(script.slice(0, script.indexOf("  toggleButton.addEventListener('click'")) + hooks, context);
  return { api: context.api, timers };
}

function response(value, status = 200) {
  return { ok: status < 400, status, headers: { get: () => null }, text: async () => JSON.stringify(value) };
}

test('network refusal keeps microphone and reconnects after service restart', async () => {
  let online = false;
  const { api } = fixture(async url => {
    if (!online) throw new TypeError('Failed to fetch');
    return response(url === '/v1/mic/session'
      ? { token: 'new', status_url: '/new/status', chunk_url: '/new/chunk' }
      : { state: 'OPEN', sample_count: 12000 });
  });
  api.seed();
  const original = api.state();
  await assert.rejects(api.fetchTimed('/old/status'), error => {
    api.failTransport(error);
    return error.message === 'network';
  });
  assert.equal(api.state().audioContext, original.audioContext);
  assert.equal(api.state().wakeLock, original.wakeLock);
  online = true;
  await api.reconnectTransport();
  assert.equal(api.state().session.token, 'new');
  assert.equal(api.state().transportFailed, false);
  assert.equal(api.state().audioContext, original.audioContext);
});

test('request timeout covers a stalled response body', async () => {
  let reading;
  const started = new Promise(resolve => { reading = resolve; });
  const { api, timers } = fixture(async (_, options) => ({
    ok: true,
    text: () => new Promise((_, reject) => {
      reading();
      options.signal.addEventListener('abort', () => reject(Object.assign(new Error(), { name: 'AbortError' })));
    }),
  }));
  const request = api.fetchTimed('/stalled');
  await started;
  assert.equal(timers.size, 1);
  [...timers.values()][0]();
  await assert.rejects(request, /network/);
  assert.equal(timers.size, 0);
});

test('firmware page update preserves active capture and respects a deliberate stop', async () => {
  const { api } = fixture(async () => response({ phone_revision: 'updated', instance_id: 'rebooted' }));
  api.seed();
  api.failTransport(new Error('network'));
  await api.pollServiceVersion();
  assert.equal(api.state().reloadPending, false);
  assert.equal(api.state().phoneRevision, 'loaded');
  api.stopped();
  await api.pollServiceVersion();
  assert.equal(api.state().reloadPending, false);
});

test('late upload response cannot advance the replacement session', async () => {
  let release;
  const { api } = fixture(() => new Promise(resolve => { release = resolve; }));
  api.seed();
  const upload = api.sendChunk({ samples: new Float32Array(128), frame: 0, rate: 48000 });
  api.failTransport(new Error('network'));
  api.seed();
  release(response({ accepted: true }));
  await upload;
  assert.equal(api.state().sequence, 0);
});

test('stop during reconnect cannot resurrect capture', async () => {
  let release;
  const { api } = fixture(() => new Promise(resolve => { release = resolve; }));
  api.seed();
  api.failTransport(new Error('network'));
  const reconnect = api.reconnectTransport();
  api.stopped();
  release(response({ token: 'late' }));
  await reconnect;
  assert.equal(api.state().session, null);
  assert.equal(api.state().audioContext, null);
});

test('capture failure keeps the screen awake until the retry or a deliberate stop', async () => {
  const { api, timers } = fixture(() => { throw Error('unexpected fetch'); });
  api.seed();
  const original = api.state();
  const endCapture = api.captureEndHandler();
  endCapture();
  endCapture();
  assert.equal(api.state().audioContext, null);
  assert.equal(api.state().wakeLock, original.wakeLock);
  assert.equal(timers.size, 1);
  await api.stopCapture();
  assert.equal(api.state().wakeLock, null);
  assert.equal(timers.size, 0);
});

test('an audio context that never resumes releases the track and retries', async () => {
  const tracks = [], sessionRequests = [];
  let reachedResume, finishFirstResume, sessionRequested;
  const firstResume = new Promise(resolve => { reachedResume = resolve; });
  const firstSession = new Promise(resolve => { sessionRequested = resolve; });
  const { api, timers } = fixture(async url => {
    sessionRequests.push(url);
    sessionRequested();
    return response({ error: 'test ends at session creation' }, 400);
  }, {
    navigator: { userAgent: 'test', mediaDevices: { async getUserMedia() {
      const track = { readyState: 'live', stop() { this.readyState = 'ended'; } };
      tracks.push(track);
      return { getTracks: () => [track], getAudioTracks: () => [track] };
    } } },
    AudioWorkletNode: class {},
    AudioContext: class {
      sampleRate = 48000;
      audioWorklet = {};
      state = 'suspended';
      async resume() {
        if (tracks.length === 1) {
          reachedResume();
          await new Promise(resolve => { finishFirstResume = resolve; });
        }
        this.state = 'running';
      }
      async close() { this.state = 'closed'; }
    },
  });
  const opening = api.startCapture();
  await firstResume;
  assert.equal(timers.size, 1, 'a stalled native resume must have a deadline');
  assert.deepEqual(sessionRequests, []);
  [...timers.values()][0]();
  await opening;
  assert.equal(tracks[0].readyState, 'ended');
  assert.equal(api.state().audioContext, null);
  assert.equal(timers.size, 1);
  const [[retryID, retry]] = timers;
  timers.delete(retryID);
  retry();
  await firstSession;
  finishFirstResume();
  await new Promise(setImmediate);
  assert.equal(tracks.length, 2);
  assert.deepEqual(sessionRequests, ['/v1/mic/session']);
});

test('worklet exposes frame gaps without merging samples across them', () => {
  const { api } = fixture(() => { throw Error('unexpected fetch'); });
  const packets = [];
  let processor;
  const context = vm.createContext({
    sampleRate: 48000, currentFrame: 0,
    AudioWorkletProcessor: class {
      port = { postMessage: packet => packets.push(packet) };
    },
    registerProcessor: (_, implementation) => { processor = new implementation(); },
  });
  vm.runInContext(api.worklet, context);
  function capture(from, to, value) {
    for (let frame = from; frame < to; frame += 128) {
      context.currentFrame = frame;
      processor.process([[new Float32Array(128).fill(value)]], [[]]);
    }
  }
  capture(0, 12544, 0.5);
  capture(12672, 25088, -0.5);
  assert.deepEqual(packets.map(packet => packet.frame), [0, 12672]);
  assert.ok(new Float32Array(packets[1].samples).every(sample => sample === -0.5));
});
