// Note: Firebase API keys are public by design in client-side apps.
// Keep the project config here. Do NOT put service account keys or secrets in this file.

import { getApp, getApps, initializeApp } from "https://www.gstatic.com/firebasejs/10.12.5/firebase-app.js";
import {
  getAuth,
  setPersistence,
  indexedDBLocalPersistence,
  browserLocalPersistence,
  GoogleAuthProvider,
  onAuthStateChanged
} from "https://www.gstatic.com/firebasejs/10.12.5/firebase-auth.js";
import { getFirestore } from "https://www.gstatic.com/firebasejs/10.12.5/firebase-firestore.js";

const firebaseConfig = {
  apiKey: "AIzaSyCatgiEb0Z-y34QjFi6O2xMJhFnIdfA34E",
  authDomain: "panategwa-hub.firebaseapp.com",
  projectId: "panategwa-hub",
  storageBucket: "panategwa-hub.firebasestorage.app",
  messagingSenderId: "20208045595",
  appId: "1:20208045595:web:9f3718d8df5b7f449d32be",
  measurementId: "G-48SXW4KW45"
};

// One account per browser, like a normal website.
export const app = getApps().some((entry) => entry.name === "[DEFAULT]")
  ? getApp()
  : initializeApp(firebaseConfig);
export const auth = getAuth(app);
export const db = getFirestore(app);
export const googleProvider = new GoogleAuthProvider();
googleProvider.setCustomParameters({ prompt: "select_account" });

export const authReady = (async () => {
  auth.useDeviceLanguage();
  try {
    await setPersistence(auth, indexedDBLocalPersistence);
  } catch (indexedDbError) {
    console.warn("IndexedDB auth persistence unavailable; trying browser persistence.", indexedDbError);
    try {
      await setPersistence(auth, browserLocalPersistence);
    } catch (localError) {
      console.error("Could not enable local auth persistence.", localError);
    }
  }
  try {
    if (typeof auth.authStateReady === "function") await auth.authStateReady();
  } catch (error) {
    console.warn("Auth state restore check failed.", error);
  }
  return auth;
})();

const activeAuthCallbacks = new Set();

export function observeActiveAuth(callback) {
  if (typeof callback !== "function") return () => {};
  activeAuthCallbacks.add(callback);
  let cancelled = false;
  let authUnsub = null;
  authReady.then(() => {
    if (cancelled) return;
    authUnsub = onAuthStateChanged(auth, callback);
  }).catch((error) => console.error("Could not watch the account:", error));
  return () => {
    cancelled = true;
    activeAuthCallbacks.delete(callback);
    if (authUnsub) authUnsub();
  };
}

// Re-run the account watchers with the current user, after an explicit reload.
export function notifyActiveAuthObservers() {
  activeAuthCallbacks.forEach((callback) => {
    try { callback(auth.currentUser || null); } catch (error) { console.error("Account refresh failed:", error); }
  });
}
