import {
  saveUsername,
  setAvatarPreset,
  AVATAR_PRESET_IDS,
  getAvatarPickerEntries,
  getAvatarPresetRequirementText,
  isAvatarPresetUnlocked,
  useDefaultProfilePicture,
  watchAuth,
  getProfile,
  logout,
  requestPasswordReset
} from "./auth.js";

const $ = (id) => document.getElementById(id);
const PRESET_IDS = [...AVATAR_PRESET_IDS];
const AVATAR_PICKER_ENTRIES = getAvatarPickerEntries();
const DEFAULT_AVATAR_ENTRY = AVATAR_PICKER_ENTRIES.find((entry) => entry.isDefault) || {
  id: "default",
  name: "Default pfp",
  requirementText: "None",
  previewUrl: "",
  hiddenRequirement: false,
  isDefault: true
};
const AVATAR_ENTRY_MAP = new Map(AVATAR_PICKER_ENTRIES.filter((entry) => !entry.isDefault).map((entry) => [entry.id, entry]));
let currentUser = null;
let currentProfile = null;
let settingsSyncedUid = "";
let settingsBound = false;
let settingsUnsubs = [];
let settingsWatchUnsub = null;

const SETTING_STATUS_IDS = ["profile", "avatar", "password", "actions"];

function escapeHtml(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

function setStatus(message, kind = "info") {
  const el = $("auth-status");
  if (!el) return;
  el.textContent = message;
  el.dataset.kind = kind;
}

function setScopedStatus(scope, message = "", kind = "info") {
  const el = $(`settings-${scope}-status`);
  if (!el) return;
  el.textContent = String(message || "").trim();
  el.dataset.kind = kind;
  el.classList.toggle("section-hidden", !el.textContent);
}

function clearScopedStatuses() {
  for (const scope of SETTING_STATUS_IDS) {
    setScopedStatus(scope, "");
  }
}

function syncForm(profile, user) {
  const usernameInput = $("profile-username");
  if (usernameInput && document.activeElement !== usernameInput) {
    usernameInput.value = profile?.username || user.displayName || "";
  }

  const hasPasswordProvider = (user.providerData || []).some((provider) => provider.providerId === "password");
  const resetPasswordButton = $("send-reset-email-btn");
  const resetPasswordNote = $("settings-password-note");
  if (resetPasswordButton) resetPasswordButton.disabled = !hasPasswordProvider || !user.email;
  if (resetPasswordNote) {
    resetPasswordNote.textContent = hasPasswordProvider
      ? "A password reset link can be sent to the email address on this account."
      : "This account uses Google sign-in. Manage its password in your Google Account.";
  }
}

function syncAvatarPresetLocks(profile) {
  const currentAvatarType = String(profile?.avatarType || "default");
  const currentAvatarPreset = String(profile?.avatarPreset || "default");
  const hasKnownPreset = currentAvatarType === "preset" && PRESET_IDS.includes(currentAvatarPreset);

  for (const presetId of PRESET_IDS) {
    const button = $(`avatar-preset-${presetId}-btn`);
    if (!button) continue;

    const entry = AVATAR_ENTRY_MAP.get(presetId);
    const unlocked = isAvatarPresetUnlocked(profile, presetId);
    const note = button.querySelector("[data-avatar-rank-note]");
    const name = button.querySelector("[data-avatar-name]");
    const image = button.querySelector("img");
    const selected = hasKnownPreset && currentAvatarPreset === presetId;

    button.disabled = !unlocked;
    button.dataset.locked = unlocked ? "false" : "true";
    button.classList.toggle("current", selected);
    button.setAttribute("aria-pressed", selected ? "true" : "false");
    button.title = unlocked
      ? `Unlocked: ${getAvatarPresetRequirementText(presetId, true)}`
      : `Locked: ${getAvatarPresetRequirementText(presetId, false)}`;

    if (image) {
      image.src = entry?.previewUrl || "";
      image.alt = `${entry?.name || "Avatar"} avatar preset`;
    }
    if (name) name.textContent = entry?.name || `Preset ${presetId}`;
    if (note) note.textContent = getAvatarPresetRequirementText(presetId, unlocked);
    if (entry?.hiddenRequirement) button.dataset.secretRequirement = "true";
    else delete button.dataset.secretRequirement;
  }

  const defaultButton = $("avatar-default-btn");
  if (defaultButton) {
    const image = defaultButton.querySelector("img");
    const note = defaultButton.querySelector("[data-avatar-rank-note]");
    const name = defaultButton.querySelector("[data-avatar-name]");
    const selected = !hasKnownPreset;
    if (image) {
      image.src = DEFAULT_AVATAR_ENTRY.previewUrl || "";
      image.alt = DEFAULT_AVATAR_ENTRY.name;
    }
    if (name) name.textContent = DEFAULT_AVATAR_ENTRY.name;
    if (note) note.textContent = DEFAULT_AVATAR_ENTRY.requirementText;
    defaultButton.dataset.selected = selected ? "true" : "false";
    defaultButton.classList.toggle("current", selected);
    defaultButton.setAttribute("aria-pressed", selected ? "true" : "false");
  }
}

function renderAvatarChoices() {
  const grid = document.querySelector(".avatar-grid");
  if (!grid) return;

  grid.innerHTML = `
    <button id="avatar-default-btn" type="button" class="avatar-choice avatar-choice-default">
      <img alt="" src="" />
      <span data-avatar-name>${escapeHtml(DEFAULT_AVATAR_ENTRY.name)}</span>
      <small class="avatar-requirements">
        <span class="avatar-requirements-label">Requirements:</span>
        <span class="avatar-requirements-text" data-avatar-rank-note>${escapeHtml(DEFAULT_AVATAR_ENTRY.requirementText)}</span>
      </small>
    </button>
    ${AVATAR_PICKER_ENTRIES.filter((entry) => !entry.isDefault).map((entry) => `
      <button id="avatar-preset-${escapeHtml(entry.id)}-btn" type="button" class="avatar-choice">
        <img alt="" src="" />
        <span data-avatar-name>${escapeHtml(entry.name)}</span>
        <small class="avatar-requirements">
          <span class="avatar-requirements-label">Requirements:</span>
          <span class="avatar-requirements-text" data-avatar-rank-note>${escapeHtml(entry.requirementText)}</span>
        </small>
      </button>
    `).join("")}
  `;
}

async function refreshSettingsProfileView() {
  if (!currentUser) return;
  currentProfile = (await getProfile(currentUser.uid)) || currentProfile || {};
  syncForm(currentProfile, currentUser);
  syncAvatarPresetLocks(currentProfile);
}

async function applyUsername() {
  const value = String($("profile-username")?.value || "").trim().slice(0, 20);
  if (!value) {
    setScopedStatus("profile", "Type a username first.", "error");
    return;
  }
  try {
    await saveUsername(value);
    await refreshSettingsProfileView();
    setScopedStatus("profile", "Username updated.", "success");
  } catch (error) {
    console.error(error);
    setScopedStatus("profile", error.message || "Could not save username.", "error");
  }
}

async function applyAvatarPreset(presetId) {
  try {
    await setAvatarPreset(presetId);
    await refreshSettingsProfileView();
    setScopedStatus("avatar", "Profile picture updated.", "success");
  } catch (error) {
    console.error(error);
    setScopedStatus("avatar", error.message || "Could not update profile picture.", "error");
  }
}

async function applyDefaultAvatar() {
  try {
    await useDefaultProfilePicture();
    await refreshSettingsProfileView();
    setScopedStatus("avatar", "Default profile picture restored.", "success");
  } catch (error) {
    console.error(error);
    setScopedStatus("avatar", error.message || "Could not reset profile picture.", "error");
  }
}

function bindButtons() {
  $("save-username-btn")?.addEventListener("click", applyUsername);
  for (const presetId of PRESET_IDS) {
    $(`avatar-preset-${presetId}-btn`)?.addEventListener("click", () => applyAvatarPreset(presetId));
  }
  $("avatar-default-btn")?.addEventListener("click", applyDefaultAvatar);

  $("send-reset-email-btn")?.addEventListener("click", async () => {
    const email = String(currentUser?.email || "").trim();
    const hasPasswordProvider = (currentUser?.providerData || []).some((provider) => provider.providerId === "password");
    if (!email || !hasPasswordProvider) {
      setScopedStatus("password", "This account uses Google sign-in, so it has no Panategwa password to reset.", "error");
      return;
    }
    try {
      await requestPasswordReset(email);
      setScopedStatus("password", "A reset link is on its way to your email.", "success");
    } catch (error) {
      console.error(error);
      setScopedStatus("password", error.message || "Could not send reset email.", "error");
    }
  });

  $("logout-btn")?.addEventListener("click", async () => {
    await logout();
    window.location.reload();
  });
}

function disposeSettingsModule() {
  for (let i = 0; i < settingsUnsubs.length; i++) {
    try { settingsUnsubs[i](); } catch (e) { console.error("Settings disposal error:", e); }
  }
  settingsUnsubs = [];
  settingsBound = false;
}

window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.accountSettings = disposeSettingsModule;

function start() {
  if (settingsBound) disposeSettingsModule();
  settingsBound = true;
  settingsUnsubs = [];

  renderAvatarChoices();
  bindButtons();
  syncAvatarPresetLocks({});

  settingsWatchUnsub = watchAuth(async (user, profile) => {
    settingsSyncedUid = user?.uid || "";
    currentUser = user || null;
    clearScopedStatuses();
    if (!user) {
      currentProfile = null;
      setStatus("Not logged in.", "info");
      return;
    }

    const nextProfile = profile || (await getProfile(user.uid)) || {};
    currentProfile = nextProfile;
    syncForm(nextProfile, user);
    syncAvatarPresetLocks(nextProfile);
    setStatus("Account settings", "info");
  });
  if (typeof settingsWatchUnsub === "function") settingsUnsubs.push(settingsWatchUnsub);
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", function () {
    start();
  });
} else {
  start();
}
