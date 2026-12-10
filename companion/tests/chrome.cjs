'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const register = {};
const native = [];
const chrome = {
  runtime: {
    onMessage: { addListener: handler => register.message = handler },
    connectNative: name => {
      assert.equal(name, 'com.crowpanel.thumb');
      return { onDisconnect: { addListener: handler => register.disconnect = handler },
               postMessage: fields => native.push(JSON.stringify(fields)) };
    }
  },
  tabs: { onUpdated: { addListener: handler => register.updated = handler },
          onRemoved: { addListener: handler => register.removed = handler } }
};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../chrome/service.js'), 'utf8'), { chrome });
const sender = id => ({ origin: 'https://music.youtube.com', frameId: 0, tab: { id } });
register.message({ playing: true }, { ...sender(1), origin: 'https://www.youtube.com' });
register.message({ playing: true }, { ...sender(1), frameId: 2 });
assert.equal(native.length, 0);
register.message({ playing: true, title: 'private' }, sender(1));
assert.equal(native.at(-1), '{"playing":true}');
register.message({ playing: false }, sender(2));
assert.equal(native.at(-1), '{"playing":true}');
register.removed(1);
assert.equal(native.at(-1), '{"playing":false}');
register.message({ playing: true }, sender(2));
register.updated(2, { url: 'https://example.org/' });
assert.equal(native.at(-1), '{"playing":false}');
register.disconnect();
register.message({ playing: true }, sender(3));
assert.equal(native.at(-1), '{"playing":true}');
console.log('Chrome origin filtering, play/pause, tab cleanup, and native reconnect passed.');

const handlers = {};
const flags = [];
const medium = { paused: true, ended: false, readyState: 4 };
vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../chrome/playback.js'), 'utf8'), {
  chrome: { runtime: { sendMessage: event => { flags.push(event.playing); return Promise.resolve(); } } },
  document: { querySelectorAll: () => [medium], addEventListener: (event, handler) => handlers[event] = handler },
  window: { addEventListener: (event, handler) => handlers[event] = handler },
  HTMLMediaElement: { HAVE_CURRENT_DATA: 2 },
  setInterval: handler => handlers.heartbeat = handler
});
assert.deepEqual(flags, [false]);
medium.paused = false; handlers.playing(); handlers.playing();
medium.paused = true; handlers.pause();
assert.deepEqual(flags, [false, true, false]);
medium.paused = false; handlers.heartbeat(); handlers.pagehide();
assert.deepEqual(flags, [false, true, false, true, false]);
console.log('YouTube Music playback events, heartbeat, and immediate pause passed.');
