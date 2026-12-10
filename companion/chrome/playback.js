(() => {
  'use strict';
  let lastPlaying;
  const mediaEvents = ['playing', 'pause', 'ended', 'waiting', 'emptied', 'stalled', 'loadeddata'];

  function report(force = false) {
    const playing = [...document.querySelectorAll('audio, video')].some(
      medium => !medium.paused && !medium.ended && medium.readyState >= HTMLMediaElement.HAVE_CURRENT_DATA
    );
    if (!force && playing === lastPlaying) return;
    lastPlaying = playing;
    chrome.runtime.sendMessage({ playing }).catch(() => {});
  }

  for (const event of mediaEvents) document.addEventListener(event, () => report(), true);
  window.addEventListener('pagehide', () => chrome.runtime.sendMessage({ playing: false }).catch(() => {}));
  setInterval(() => report(true), 6_000);
  report(true);
})();
