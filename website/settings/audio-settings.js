import {
  clearPanategwaToasts,
  ensurePanategwaToast,
  getToastAudioSettings,
  setToastAudioChannelVolume,
  toggleToastAudioChannelMute
} from "../../auth/toast.js";

const $ = (id) => document.getElementById(id);

let audioBound = false;
let audioUnsubs = [];
let audioListeners = [];

function clampPercent(value, fallback = 0) {
  const next = Number(value);
  if (!Number.isFinite(next)) return fallback;
  return Math.max(0, Math.min(100, Math.round(next)));
}

function setScopedStatus(id, message = "", kind = "info") {
  const el = $(id);
  if (!el) return;
  el.textContent = String(message || "").trim();
  el.dataset.kind = kind;
  el.classList.toggle("section-hidden", !el.textContent);
}

function syncSliderVisual(slider, value) {
  if (!slider) return;
  slider.style.setProperty("--range-fill", `${clampPercent(value, 0)}%`);
}

function syncAudioControls(settings = getToastAudioSettings()) {
  const masterVolume = clampPercent(settings?.masterVolume, 100);
  const popupVolume = clampPercent(settings?.popupVolume, 70);
  const musicVolume = clampPercent(settings?.musicVolume, 70);
  const masterSlider = $("master-volume-slider");
  const popupSlider = $("popup-volume-slider");
  const musicSlider = $("music-volume-slider");

  if (masterSlider && document.activeElement !== masterSlider) {
    masterSlider.value = String(masterVolume);
  }
  if (popupSlider && document.activeElement !== popupSlider) {
    popupSlider.value = String(popupVolume);
  }
  if (musicSlider && document.activeElement !== musicSlider) {
    musicSlider.value = String(musicVolume);
  }

  syncSliderVisual(masterSlider, masterVolume);
  syncSliderVisual(popupSlider, popupVolume);
  syncSliderVisual(musicSlider, musicVolume);

  if ($("master-volume-value")) $("master-volume-value").textContent = `${masterVolume}%`;
  if ($("popup-volume-value")) $("popup-volume-value").textContent = `${popupVolume}%`;
  if ($("music-volume-value")) $("music-volume-value").textContent = `${musicVolume}%`;

  if ($("mute-master-volume-btn")) $("mute-master-volume-btn").textContent = masterVolume > 0 ? "Mute" : "Unmute";
  if ($("mute-popup-volume-btn")) $("mute-popup-volume-btn").textContent = popupVolume > 0 ? "Mute" : "Unmute";
  if ($("mute-music-volume-btn")) $("mute-music-volume-btn").textContent = musicVolume > 0 ? "Mute" : "Unmute";
}

function sendTestPopup() {
  ensurePanategwaToast();
  const title = String($("testing-toast-title")?.value || "").trim() || "Message title";
  const body = String($("testing-toast-body")?.value || "").trim() || "This is a test popup for your current audio settings.";

  if (typeof window.PanategwaToast === "function") {
    window.PanategwaToast({
      title,
      body,
      duration: 5000,
      persist: false,
      kind: "general",
      clearExisting: true
    });
  }

  setScopedStatus("testing-status", "Test popup sent.", "success");
}

function wipeAudioElementListeners() {
  for (let i = 0; i < audioListeners.length; i++) {
    const el = audioListeners[i];
    if (!el || !el.parentNode) continue;
    const clone = el.cloneNode(true);
    el.parentNode.replaceChild(clone, el);
    audioListeners[i] = clone;
  }
}

function bindAudioControls() {
  wipeAudioElementListeners();
  $("mute-master-volume-btn")?.addEventListener("click", () => {
    const next = toggleToastAudioChannelMute("masterVolume");
    syncAudioControls(next);
    setScopedStatus("audio-status", next.masterVolume > 0 ? "Master volume restored." : "Master volume muted.", "success");
  });

  $("mute-music-volume-btn")?.addEventListener("click", () => {
    const next = toggleToastAudioChannelMute("musicVolume");
    syncAudioControls(next);
    setScopedStatus("audio-status", next.musicVolume > 0 ? "Music volume restored." : "Music muted.", "success");
  });

  $("mute-popup-volume-btn")?.addEventListener("click", () => {
    const next = toggleToastAudioChannelMute("popupVolume");
    syncAudioControls(next);
    setScopedStatus("audio-status", next.popupVolume > 0 ? "Pop-up volume restored." : "Pop-up volume muted.", "success");
  });

  $("master-volume-slider")?.addEventListener("input", (event) => {
    const next = setToastAudioChannelVolume("masterVolume", event.target.value);
    syncAudioControls(next);
  });
  $("master-volume-slider")?.addEventListener("change", (event) => {
    setToastAudioChannelVolume("masterVolume", event.target.value);
    syncAudioControls();
    setScopedStatus("audio-status", "Master volume updated.", "success");
  });

  $("popup-volume-slider")?.addEventListener("input", (event) => {
    const next = setToastAudioChannelVolume("popupVolume", event.target.value);
    syncAudioControls(next);
  });
  $("popup-volume-slider")?.addEventListener("change", (event) => {
    setToastAudioChannelVolume("popupVolume", event.target.value);
    syncAudioControls();
    setScopedStatus("audio-status", "Popup sound volume updated.", "success");
  });

  $("music-volume-slider")?.addEventListener("input", (event) => {
    const next = setToastAudioChannelVolume("musicVolume", event.target.value);
    syncAudioControls(next);
  });
  $("music-volume-slider")?.addEventListener("change", (event) => {
    setToastAudioChannelVolume("musicVolume", event.target.value);
    syncAudioControls();
    setScopedStatus("audio-status", "Music volume updated.", "success");
  });

  $("clear-all-popups-btn")?.addEventListener("click", () => {
    clearPanategwaToasts();
    setScopedStatus("other-status", "All visible and queued popups were removed.", "success");
  });

  $("send-test-popup-btn")?.addEventListener("click", sendTestPopup);

  // Named and unsubscribed. These two live on window, so unlike the element
  // listeners above they are not taken down by the content being replaced --
  // and disposeAudioModule used to clear an empty audioUnsubs list, meaning
  // nothing was ever actually removed.
  const onAudioSettingsChange = (event) => {
    syncAudioControls(event?.detail?.settings || getToastAudioSettings());
  };

  const onStorageChange = () => {
    syncAudioControls(getToastAudioSettings());
  };

  window.addEventListener("panategwa:audio-settings-change", onAudioSettingsChange);
  window.addEventListener("storage", onStorageChange);
  audioUnsubs.push(() => window.removeEventListener("panategwa:audio-settings-change", onAudioSettingsChange));
  audioUnsubs.push(() => window.removeEventListener("storage", onStorageChange));

  // Track all interactive elements for disposal
  ["mute-master-volume-btn", "mute-music-volume-btn", "mute-popup-volume-btn",
   "master-volume-slider", "popup-volume-slider", "music-volume-slider",
   "clear-all-popups-btn", "send-test-popup-btn"].forEach(function (id) {
    var el = $(id);
    if (el) audioListeners.push(el);
  });
}

function disposeAudioModule() {
  wipeAudioElementListeners();
  for (var i = 0; i < audioUnsubs.length; i++) {
    try { audioUnsubs[i](); } catch (e) { console.error("Audio settings disposal error:", e); }
  }
  audioUnsubs = [];
  audioListeners = [];
  audioBound = false;
}

// The client-side router navigates without a document load, so nothing else
// would ever call the dispose above. Without it the slider listeners would be
// re-attached to detached inputs on every visit to the settings page.
window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.audioSettings = disposeAudioModule;

function start() {
  if (audioBound) {
    disposeAudioModule();
  }
  audioBound = true;
  audioUnsubs = [];
  audioListeners = [];
  syncAudioControls();
  bindAudioControls();
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", function () {
    start();
  });
} else {
  start();
}
