import { auth, db } from "./firebase-config.js";
import { watchAuth, getProfile, formatSiteTimeDuration, getResolvedProfileSiteTime } from "./auth.js";
import { ensurePanategwaToast } from "./toast.js";

import {
  doc,
  runTransaction,
  serverTimestamp
} from "https://www.gstatic.com/firebasejs/10.12.5/firebase-firestore.js";

const $ = (id) => document.getElementById(id);
const DAY_MS = 24 * 60 * 60 * 1000;
const WEEKDAY_LABELS = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"];

let currentUser = null;
let currentProfile = null;
let viewingMonthKey = "";
let midnightTimer = null;
let countdownTimer = null;
let streakBound = false;
let streakUnsubs = [];
let streakTimers = [];
// Set while a claim is in flight. The button is not disabled between renders,
// and currentProfile only refreshes after the write lands, so two clicks in
// that window both passed the "already claimed" check and both awarded.
let claimingStreak = false;

function userRef(uid) {
  return doc(db, "privateUsers", uid);
}

function streakKey(uid) {
  return `ptg_streak_${uid}`;
}

function pad(value) {
  return String(value).padStart(2, "0");
}

function dateFromKey(key) {
  const [year, month, day] = String(key || "").split("-").map((value) => Number(value || 0));
  return new Date(year, Math.max(0, month - 1), Math.max(1, day || 1), 0, 0, 0, 0);
}

function localDateKey(date = new Date()) {
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())}`;
}

function localMonthKey(date = new Date()) {
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}`;
}

function monthDate(monthKey) {
  const [year, month] = String(monthKey || "").split("-").map((value) => Number(value || 0));
  return new Date(year, Math.max(0, month - 1), 1, 0, 0, 0, 0);
}

function shiftMonth(monthKey, delta) {
  const date = monthDate(monthKey);
  date.setMonth(date.getMonth() + delta);
  return localMonthKey(date);
}

function monthLabel(monthKey) {
  return monthDate(monthKey).toLocaleString([], {
    month: "long",
    year: "numeric"
  });
}

function compareMonthKeys(a, b) {
  const left = monthDate(a).getTime();
  const right = monthDate(b).getTime();
  if (left === right) return 0;
  return left < right ? -1 : 1;
}

function toMs(value) {
  if (!value) return 0;
  if (typeof value.toMillis === "function") return value.toMillis();
  if (typeof value.seconds === "number") return value.seconds * 1000;
  if (typeof value === "number") return value;
  if (value instanceof Date) return value.getTime();
  return 0;
}

function loadBackup(uid) {
  try {
    const raw = localStorage.getItem(streakKey(uid));
    if (!raw) return null;
    return JSON.parse(raw);
  } catch {
    return null;
  }
}

function saveBackup(uid, data) {
  try {
    localStorage.setItem(streakKey(uid), JSON.stringify(data));
  } catch {}
}

function normalizeHistory(history = {}) {
  if (!history || typeof history !== "object" || Array.isArray(history)) return {};

  const next = {};
  for (const [key, value] of Object.entries(history)) {
    const cleanKey = String(key || "").trim();
    if (!cleanKey || !value || typeof value !== "object") continue;
    next[cleanKey] = {
      reward: Number(value.reward || 0),
      streakDay: Number(value.streakDay || 0),
      claimedAt: value.claimedAt || null
    };
  }
  return next;
}

function normalizedState(profile, uid) {
  // The server document is the only source of truth when it is available.
  // The localStorage copy is a display fallback for a missing profile only:
  // merging it with server data let a stale or edited local copy bring back
  // old history or claim days. The claim transaction also reads only from
  // the server document.
  const hasProfile = !!profile && typeof profile === "object";
  const backup = hasProfile ? {} : (loadBackup(uid) || {});
  const history = hasProfile ? normalizeHistory(profile?.streakHistory) : normalizeHistory(backup.history);

  const lastClaimAt = toMs(profile?.streak?.lastClaimAt) || Number(backup.lastClaimAt || 0);
  const current = hasProfile ? Number(profile?.streak?.current || 0) : Number(backup.streak || 0);
  const longest = hasProfile
    ? Number(profile?.longestStreak || profile?.streak?.longest || current || 0)
    : Number(backup.longestStreak || current || 0);

  return {
    current,
    longest,
    lastClaimAt,
    lastClaimDay: String((hasProfile ? profile?.streak?.lastClaimDay : backup.lastClaimDay) || ""),
    history
  };
}

function rewardForDay(day) {
  return Math.min(5, Math.max(1, Math.ceil(Number(day || 0) / 7)));
}

function daysBetween(fromKey, toKey) {
  if (!fromKey || !toKey) return Infinity;
  const from = dateFromKey(fromKey);
  const to = dateFromKey(toKey);
  // Round, do not floor. dateFromKey builds local midnights, and on a
  // spring-forward day two local midnights one calendar day apart are only 23h
  // apart, so floor() reported 0 and isMissed() missed the missed day. Two days
  // apart is 47h, which floors to 1 - the same bug one day further out.
  return Math.round((to.getTime() - from.getTime()) / DAY_MS);
}

function isMissed(state, todayKey = localDateKey()) {
  return daysBetween(state.lastClaimDay, todayKey) > 1;
}

function effectiveCurrentStreak(state, todayKey = localDateKey()) {
  return isMissed(state, todayKey) ? 0 : Number(state.current || 0);
}

function nextReward(state, todayKey = localDateKey()) {
  const nextDay = effectiveCurrentStreak(state, todayKey) + 1;
  return rewardForDay(nextDay);
}

function createdMonthKey(profile) {
  const createdAt = toMs(profile?.createdAt);
  return createdAt ? localMonthKey(new Date(createdAt)) : localMonthKey(new Date());
}

function prettyDateTime(value) {
  const ms = toMs(value);
  if (!ms) return "--";
  return new Date(ms).toLocaleString([], {
    month: "short",
    day: "numeric",
    hour: "numeric",
    minute: "2-digit"
  });
}

function resolvedOwnSiteTimeMs(profile, user = currentUser) {
  const uid = String(user?.uid || profile?.uid || "").trim();
  return getResolvedProfileSiteTime(profile || {}, uid);
}

function clearCountdownTimer() {
  if (!countdownTimer) return;
  window.clearInterval(countdownTimer);
  countdownTimer = null;
}

function msUntilLocalMidnight() {
  const now = new Date();
  const next = new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1, 0, 0, 0, 0);
  return Math.max(0, next.getTime() - now.getTime());
}

function formatCountdown(ms) {
  const totalSeconds = Math.max(0, Math.ceil(ms / 1000));
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  return `${pad(hours)}:${pad(minutes)}:${pad(seconds)}`;
}

function renderCountdown() {
  const value = $("streak-countdown-value");
  if (!value) return;
  value.textContent = formatCountdown(msUntilLocalMidnight());
}

function startCountdown() {
  clearCountdownTimer();
  renderCountdown();
  countdownTimer = window.setInterval(renderCountdown, 1000);
}

function monthBounds(monthKey) {
  const start = monthDate(monthKey);
  const end = new Date(start.getFullYear(), start.getMonth() + 1, 0, 0, 0, 0, 0);
  return { start, end };
}

function firstGridOffset(monthKey) {
  const weekday = monthDate(monthKey).getDay();
  return weekday === 0 ? 6 : weekday - 1;
}

function dayCard(dayDate, state, createdAtMs) {
  const todayKey = localDateKey();
  const key = localDateKey(dayDate);
  const entry = state.history[key];
  const past = dayDate.getTime() < dateFromKey(todayKey).getTime();
  const future = dayDate.getTime() > dateFromKey(todayKey).getTime();
  const beforeJoin = createdAtMs && dayDate.getTime() < new Date(new Date(createdAtMs).getFullYear(), new Date(createdAtMs).getMonth(), new Date(createdAtMs).getDate()).getTime();

  if (beforeJoin || future) {
    return `
      <div class="month-day month-day-muted">
        <div class="month-day-number">${dayDate.getDate()}</div>
        <div class="month-day-state">--</div>
      </div>
    `;
  }

  if (entry) {
    return `
      <div class="month-day claimed" title="${prettyDateTime(entry.claimedAt)}">
        <div class="month-day-number">${dayDate.getDate()}</div>
        <div class="month-day-state">Claimed</div>
        <div class="month-day-reward">+${entry.reward} XP</div>
      </div>
    `;
  }

  if (key === todayKey) {
    return `
      <div class="month-day today">
        <div class="month-day-number">${dayDate.getDate()}</div>
        <div class="month-day-state">Today</div>
        <div class="month-day-reward">Ready</div>
      </div>
    `;
  }

  if (past) {
    return `
      <div class="month-day missed">
        <div class="month-day-number">${dayDate.getDate()}</div>
        <div class="month-day-state">Missed</div>
        <div class="month-day-reward">0 XP</div>
      </div>
    `;
  }

  return `
    <div class="month-day month-day-muted">
      <div class="month-day-number">${dayDate.getDate()}</div>
      <div class="month-day-state">--</div>
    </div>
  `;
}

function renderMonthGrid(profile, state) {
  const { start, end } = monthBounds(viewingMonthKey);
  const createdAtMs = toMs(profile?.createdAt);
  const cells = [];

  for (let i = 0; i < firstGridOffset(viewingMonthKey); i += 1) {
    cells.push(`<div class="month-day month-day-spacer" aria-hidden="true"></div>`);
  }

  for (let day = 1; day <= end.getDate(); day += 1) {
    const date = new Date(start.getFullYear(), start.getMonth(), day, 0, 0, 0, 0);
    cells.push(dayCard(date, state, createdAtMs));
  }

  return `
    <div class="month-grid-head">
      ${WEEKDAY_LABELS.map((label) => `<div class="month-grid-label">${label}</div>`).join("")}
    </div>
    <div class="month-grid">
      ${cells.join("")}
    </div>
  `;
}

async function claimStreak() {
  if (!currentUser || claimingStreak) return;
  ensurePanategwaToast();

  const today = localDateKey();
  const state = normalizedState(currentProfile, currentUser.uid);
  const toastWith = (config) => {
    if (typeof window.PanategwaToast === "function") window.PanategwaToast(config);
  };
  if (state.lastClaimDay === today) {
    toastWith({
      title: "Streak",
      body: "You already claimed today.",
      href: `${window.PanategwaRoot || ""}main-pages/streak/streak-page.html`,
      duration: 5000,
      persist: false,
      kind: "streak"
    });
    return;
  }

  claimingStreak = true;
  setClaimButtonDisabled(true);

  try {
    // A transaction, so the read and the write cannot be interleaved with a
    // second claim from another tab or device. The next day, reward and
    // history are built from the freshly read server document only. The
    // local profile and the localStorage copy can be older than a claim made
    // on another device.
    const outcome = await runTransaction(db, async (tx) => {
      const snap = await tx.get(userRef(currentUser.uid));
      if (!snap.exists()) return { missing: true };
      const liveProfile = snap.data() || {};

      if (String(liveProfile?.streak?.lastClaimDay || "") === today) {
        return { alreadyClaimed: true };
      }

      const liveState = normalizedState({ ...liveProfile, uid: currentUser.uid }, currentUser.uid);
      const nextDay = effectiveCurrentStreak(liveState, today) + 1;
      const reward = rewardForDay(nextDay);
      const nextHistory = {
        ...liveState.history,
        [today]: {
          reward,
          streakDay: nextDay,
          claimedAt: Date.now()
        }
      };
      const currentXp = Number(liveProfile?.xp || 0);
      const longest = Math.max(
        Number(liveProfile?.longestStreak || 0),
        Number(liveProfile?.streak?.longest || 0),
        nextDay
      );

      tx.set(userRef(currentUser.uid), {
        xp: currentXp + reward,
        longestStreak: longest,
        streak: {
          current: nextDay,
          longest,
          lastClaimAt: Date.now(),
          lastClaimDay: today
        },
        streakHistory: nextHistory,
        updatedAt: serverTimestamp()
      }, { merge: true });

      return { alreadyClaimed: false, longest, nextDay, reward, history: nextHistory };
    });

    if (outcome.missing) {
      throw new Error("Your profile is not ready yet. Try again in a moment.");
    }

    if (outcome.alreadyClaimed) {
      toastWith({
        title: "Streak",
        body: "You already claimed today.",
        href: `${window.PanategwaRoot || ""}main-pages/streak/streak-page.html`,
        duration: 5000,
        persist: false,
        kind: "streak"
      });
      return;
    }

    saveBackup(currentUser.uid, {
      streak: outcome.nextDay,
      longestStreak: outcome.longest,
      lastClaimAt: Date.now(),
      lastClaimDay: today,
      history: outcome.history
    });

    currentProfile = await getProfile(currentUser.uid);
    renderPage();

    toastWith({
      title: "Streak claimed",
      body: `You claimed ${outcome.reward} XP from your day ${outcome.nextDay} streak.`,
      href: `${window.PanategwaRoot || ""}main-pages/streak/streak-page.html`,
      duration: 5000,
      persist: true,
      kind: "streak",
      notificationId: `streak:${today}`
    });
  } catch (error) {
    console.error("Could not claim the streak:", error);
    toastWith({
      title: "Streak",
      body: "Could not claim today's streak. Please try again.",
      duration: 6000,
      persist: false,
      kind: "streak"
    });
  } finally {
    claimingStreak = false;
    setClaimButtonDisabled(false);
  }
}

function setClaimButtonDisabled(disabled) {
  const button = $("claim-streak-btn");
  if (button) button.disabled = !!disabled;
}

function scheduleMidnightRefresh() {
  if (midnightTimer) {
    window.clearTimeout(midnightTimer);
    midnightTimer = null;
  }

  const now = new Date();
  const next = new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1, 0, 0, 1, 0);
  midnightTimer = window.setTimeout(() => {
    renderPage();
    scheduleMidnightRefresh();
  }, Math.max(1000, next.getTime() - now.getTime()));
  streakTimers.push(midnightTimer);
}

function renderPage() {
  const root = $("streak-root");
  if (!root) return;

  if (!currentUser) {
    clearCountdownTimer();
    root.innerHTML = `
      <div class="streak-card">
        <h1>Streak</h1>
        <p>Log in first.</p>
      </div>
    `;
    return;
  }

  const profile = currentProfile || {};
  const state = normalizedState(profile, currentUser.uid);
  const today = localDateKey();
  const current = effectiveCurrentStreak(state, today);
  const longest = Math.max(Number(profile?.longestStreak || 0), Number(state.longest || 0), current);
  const reward = nextReward(state, today);
  const joinedMonth = createdMonthKey(profile);
  const latestMonth = localMonthKey(new Date());

  if (!viewingMonthKey) viewingMonthKey = latestMonth;
  if (compareMonthKeys(viewingMonthKey, joinedMonth) < 0) viewingMonthKey = joinedMonth;
  if (compareMonthKeys(viewingMonthKey, latestMonth) > 0) viewingMonthKey = latestMonth;

  const alreadyClaimed = state.lastClaimDay === today;
  const prevDisabled = compareMonthKeys(viewingMonthKey, joinedMonth) <= 0;
  const nextDisabled = compareMonthKeys(viewingMonthKey, latestMonth) >= 0;
  const countdownNote = alreadyClaimed ? "until the next streak day" : "left to claim today's streak";

  root.innerHTML = `
    <div class="streak-card">
      <div class="streak-head">
        <div>
          <h1>Streak</h1>
          <p>Each local midnight starts a new streak day. Miss a day and your next claim resets to 1 XP.</p>
        </div>
        <button id="claim-streak-btn" type="button" ${alreadyClaimed || claimingStreak ? "disabled" : ""}>${alreadyClaimed ? "Claimed today" : `Claim ${reward} XP`}</button>
      </div>

      <div class="streak-summary">
        <div class="setting-card">
          <div class="setting-title">Current streak</div>
          <div class="setting-desc">${current} day${current === 1 ? "" : "s"}</div>
        </div>

        <div class="setting-card">
          <div class="setting-title">Longest streak</div>
          <div class="setting-desc">${longest} day${longest === 1 ? "" : "s"}</div>
        </div>

        <div class="setting-card">
          <div class="setting-title">Next reward</div>
          <div class="setting-desc">${reward} XP</div>
        </div>

        <div class="setting-card">
          <div class="setting-title">On the site for</div>
          <div class="setting-desc" id="streak-site-time-value">${formatSiteTimeDuration(resolvedOwnSiteTimeMs(profile), { includeSeconds: true })}</div>
        </div>

        <div class="setting-card">
          <div class="setting-title">Time left today</div>
          <div id="streak-countdown-value" class="setting-desc streak-countdown-value">--:--:--</div>
          <div class="setting-desc streak-countdown-note">${countdownNote}</div>
        </div>
      </div>

      <div class="month-panel">
        <div class="month-toolbar">
          <button id="streak-prev-month" type="button" ${prevDisabled ? "disabled" : ""}>Previous month</button>
          <div>
            <div class="setting-title" style="margin-bottom:4px;">${monthLabel(viewingMonthKey)}</div>
            <div class="setting-desc">Viewing history from ${monthLabel(joinedMonth)} onward</div>
          </div>
          <button id="streak-next-month" type="button" ${nextDisabled ? "disabled" : ""}>Next month</button>
        </div>

        ${renderMonthGrid(profile, state)}
      </div>
    </div>
  `;

  $("claim-streak-btn")?.addEventListener("click", claimStreak);
  $("streak-prev-month")?.addEventListener("click", () => {
    viewingMonthKey = shiftMonth(viewingMonthKey, -1);
    renderPage();
  });
  $("streak-next-month")?.addEventListener("click", () => {
    viewingMonthKey = shiftMonth(viewingMonthKey, 1);
    renderPage();
  });

  startCountdown();
}

function disposeStreakModule() {
  clearCountdownTimer();
  if (midnightTimer) {
    window.clearTimeout(midnightTimer);
    midnightTimer = null;
  }
  for (let i = 0; i < streakUnsubs.length; i++) {
    try { streakUnsubs[i](); } catch (e) { console.error("Streak disposal error:", e); }
  }
  streakUnsubs = [];
  for (let i = 0; i < streakTimers.length; i++) {
    try { window.clearTimeout(streakTimers[i]); } catch (e) {}
    try { window.clearInterval(streakTimers[i]); } catch (e) {}
  }
  streakTimers = [];
  streakBound = false;
}

// The client-side router navigates without a document load, so nothing else
// would ever call the dispose above. The countdown interval in particular has
// to be cleared, or a second one starts every time you return to this page.
window.PanategwaRouteDispose = window.PanategwaRouteDispose || {};
window.PanategwaRouteDispose.streak = disposeStreakModule;

function start() {
  const root = $("streak-root");
  if (!root) return;
  if (streakBound) disposeStreakModule();
  streakBound = true;
  streakUnsubs = [];
  streakTimers = [];
  ensurePanategwaToast();

  const watchAuthUnsub = watchAuth(async (user, profile) => {
    currentUser = user;
    currentProfile = user ? {
      ...(profile || {}),
      siteTimeMs: getResolvedProfileSiteTime(profile || {}, user.uid)
    } : null;
    viewingMonthKey = localMonthKey(new Date());

    renderPage();
    scheduleMidnightRefresh();
  });
  if (typeof watchAuthUnsub === "function") streakUnsubs.push(watchAuthUnsub);

  function __streakSiteTimeListener(event) {
    const detail = event?.detail || {};
    const uid = String(detail.uid || "").trim();
    if (!uid || currentUser?.uid !== uid || !currentProfile) return;
    currentProfile = {
      ...currentProfile,
      siteTimeMs: Number(detail.siteTimeMs || 0)
    };

    // This event fires once a second. Re-rendering the whole page rebuilt the
    // month grid and destroyed and recreated #claim-streak-btn and the month
    // arrows, so a click whose mousedown and mouseup straddled a rebuild was
    // swallowed. Update just the one line that actually changed.
    const value = $("streak-site-time-value");
    if (value) {
      value.textContent = formatSiteTimeDuration(currentProfile.siteTimeMs, { includeSeconds: true });
    }
  }
  window.addEventListener("panategwa:sitetimechange", __streakSiteTimeListener);
  streakUnsubs.push(() => window.removeEventListener("panategwa:sitetimechange", __streakSiteTimeListener));
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", function () {
    start();
  });
} else {
  start();
}
