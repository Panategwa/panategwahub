import {
  createAccount,
  login,
  loginWithGoogle,
  requestPasswordReset
} from "./auth.js";

const byId = (id) => document.getElementById(id);

function setAuthStatus(message, kind = "info") {
  const status = byId("auth-status");
  if (!status) return;
  status.textContent = message;
  status.dataset.kind = kind;
}

function setAuthMode(mode = "login") {
  const next = mode === "signup" ? "signup" : "login";
  const loginActive = next === "login";
  document.body.dataset.authMode = next;

  document.querySelectorAll("[data-auth-mode]").forEach((button) => {
    button.classList.toggle("active", button.dataset.authMode === next);
    button.setAttribute("aria-pressed", String(button.dataset.authMode === next));
  });
  document.querySelectorAll("[data-auth-panel]").forEach((panel) => {
    panel.classList.toggle("active", panel.dataset.authPanel === next);
    panel.hidden = panel.dataset.authPanel !== next;
  });

  const heading = byId("auth-mode-heading");
  const copy = byId("auth-mode-copy");
  const switchCopy = byId("auth-switch-copy");
  const switchButton = byId("auth-switch-btn");
  if (heading) heading.textContent = loginActive ? "Log in" : "Create account";
  if (copy) copy.textContent = loginActive
    ? "Use your email and password, or continue with Google."
    : "Pick a username, email, and password.";
  if (switchCopy) switchCopy.textContent = loginActive ? "New here?" : "Already have an account?";
  if (switchButton) switchButton.textContent = loginActive ? "Create account" : "Log in";
}

export function initializeLoginUI() {
  const removers = [];
  const bind = (element, eventName, handler) => {
    if (!element) return;
    element.addEventListener(eventName, handler);
    removers.push(() => element.removeEventListener(eventName, handler));
  };
  const setMode = (mode) => setAuthMode(mode);
  const toggleMode = () => setMode(document.body.dataset.authMode === "signup" ? "login" : "signup");

  window.PanategwaSetAuthMode = setMode;
  window.PanategwaToggleAuthMode = toggleMode;
  setMode(document.body.dataset.authMode || "login");

  document.querySelectorAll("[data-auth-mode]").forEach((button) => {
    bind(button, "click", () => setMode(button.dataset.authMode));
  });
  bind(byId("auth-switch-btn"), "click", toggleMode);

  bind(byId("login-form"), "submit", async (event) => {
    event.preventDefault();
    const button = byId("login-btn");
    if (button) button.disabled = true;
    try {
      setAuthStatus("Signing you in...", "info");
      await login(byId("login-email")?.value || "", byId("login-password")?.value || "");
      setAuthStatus("Signed in.", "success");
    } catch (error) {
      setAuthStatus(error?.message || "Could not sign you in. Check your details and try again.", "error");
    } finally {
      if (button) button.disabled = false;
    }
  });

  bind(byId("signup-form"), "submit", async (event) => {
    event.preventDefault();
    const button = byId("signup-btn");
    const password = byId("signup-password")?.value || "";
    const confirmation = byId("signup-password-confirm")?.value || "";
    if (password !== confirmation) {
      setAuthStatus("Those passwords do not match.", "error");
      byId("signup-password-confirm")?.focus();
      return;
    }

    if (button) button.disabled = true;
    try {
      setAuthStatus("Creating your account...", "info");
      await createAccount(
        byId("signup-email")?.value || "",
        password,
        byId("signup-username")?.value || ""
      );
      setAuthStatus("Account created. You are signed in.", "success");
      setMode("login");
      byId("signup-form")?.reset();
    } catch (error) {
      setAuthStatus(error?.message || "Could not create your account. Please try again.", "error");
    } finally {
      if (button) button.disabled = false;
    }
  });

  bind(byId("google-btn"), "click", async () => {
    const button = byId("google-btn");
    if (button) button.disabled = true;
    try {
      setAuthStatus("Connecting to Google...", "info");
      await loginWithGoogle();
      setAuthStatus("Signed in with Google.", "success");
    } catch (error) {
      setAuthStatus(error?.message || "Google sign-in could not be completed.", "error");
    } finally {
      if (button) button.disabled = false;
    }
  });

  bind(byId("reset-password-btn"), "click", async () => {
    const email = byId("login-email")?.value || byId("signup-email")?.value || "";
    if (!email.trim()) {
      setAuthStatus("Enter your email address first, and we will send a reset link.", "error");
      byId("login-email")?.focus();
      return;
    }
    try {
      setAuthStatus("Sending your password reset link...", "info");
      await requestPasswordReset(email);
      setAuthStatus("If that email has a Panategwa password, a reset link is on its way.", "success");
    } catch (error) {
      setAuthStatus(error?.message || "Could not send a reset link.", "error");
    }
  });

  return () => {
    removers.forEach((remove) => remove());
    if (window.PanategwaSetAuthMode === setMode) delete window.PanategwaSetAuthMode;
    if (window.PanategwaToggleAuthMode === toggleMode) delete window.PanategwaToggleAuthMode;
  };
}
