'use strict';

const hostName = 'com.crowpanel.thumb';
const players = new Map();
let host;

function publish() {
  if (!host) {
    try {
      const port = chrome.runtime.connectNative(hostName);
      port.onDisconnect.addListener(() => {
        if (host === port) host = undefined;
        void chrome.runtime.lastError;
      });
      host = port;
    } catch (_) {
      return;
    }
  }
  const now = Date.now();
  for (const [id, player] of players) if (now - player.seen > 18_000) players.delete(id);
  try {
    host.postMessage({ playing: [...players.values()].some(player => player.playing) });
  } catch (_) {
    host = undefined;
  }
}

chrome.runtime.onMessage.addListener((message, sender) => {
  if (sender.origin !== 'https://music.youtube.com' || sender.frameId !== 0 ||
      !Number.isInteger(sender.tab?.id) || typeof message?.playing !== 'boolean') return;
  players.set(sender.tab.id, { playing: message.playing, seen: Date.now() });
  publish();
});
chrome.tabs.onRemoved.addListener(id => {
  if (players.delete(id)) publish();
});
chrome.tabs.onUpdated.addListener((id, change) => {
  if (change.url && !change.url.startsWith('https://music.youtube.com/') && players.delete(id)) publish();
});
