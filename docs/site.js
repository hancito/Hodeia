// Hodeia website: light/dark toggle, tabs and direct download links.
(function () {
  "use strict";

  // ── Theme toggle ──────────────────────────────────────────────
  // The initial theme is applied by an inline script in <head> (no flash);
  // this only wires the button.
  var root = document.documentElement;
  var toggle = document.getElementById("theme-toggle");

  function currentTheme() {
    var t = root.getAttribute("data-theme");
    if (t) return t;
    return window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  }

  if (toggle) {
    toggle.addEventListener("click", function () {
      var next = currentTheme() === "dark" ? "light" : "dark";
      root.setAttribute("data-theme", next);
      try { localStorage.setItem("hodeia-theme", next); } catch (e) { /* private mode */ }
    });
  }

  // ── Tabs ──────────────────────────────────────────────────────
  // [data-tabs]: a role="tablist" of buttons and their role="tabpanel"
  // panels.  Without this script every panel stays visible.  Arrow keys,
  // Home and End move between tabs (WAI-ARIA tabs pattern).
  document.querySelectorAll("[data-tabs]").forEach(function (box) {
    var tabs = Array.prototype.slice.call(box.querySelectorAll('[role="tab"]'));
    if (!tabs.length) return;

    function select(tab, focus) {
      tabs.forEach(function (t) {
        var on = t === tab;
        t.setAttribute("aria-selected", on ? "true" : "false");
        t.tabIndex = on ? 0 : -1;
        var panel = document.getElementById(t.getAttribute("aria-controls"));
        if (panel) panel.hidden = !on;
      });
      if (focus) tab.focus();
    }

    tabs.forEach(function (tab, i) {
      tab.addEventListener("click", function () { select(tab, false); });
      tab.addEventListener("keydown", function (e) {
        var next = null;
        if (e.key === "ArrowRight") next = tabs[(i + 1) % tabs.length];
        else if (e.key === "ArrowLeft") next = tabs[(i - 1 + tabs.length) % tabs.length];
        else if (e.key === "Home") next = tabs[0];
        else if (e.key === "End") next = tabs[tabs.length - 1];
        if (next) { e.preventDefault(); select(next, true); }
      });
    });

    var initial = tabs.find(function (t) { return t.getAttribute("aria-selected") === "true"; }) || tabs[0];
    select(initial, false);
    box.classList.add("is-ready");
  });

  // ── Latest release ────────────────────────────────────────────
  // Point the download buttons at the latest release's installer. Any
  // failure (rate limit, offline) leaves the default links to the releases
  // page untouched.
  var REPO = "hancito/Hodeia";
  var t = window.HODEIA_I18N || {};
  var isWindows = /Windows/i.test(navigator.userAgent);
  var isLinux = /Linux/i.test(navigator.userAgent) && !/Android/i.test(navigator.userAgent);

  var hero = document.getElementById("hero-download");
  if (hero && isLinux) {
    hero.href = "#download";
    hero.textContent = t.downloadLinux || hero.textContent;
  }

  fetch("https://api.github.com/repos/" + REPO + "/releases?per_page=10", {
    headers: { Accept: "application/vnd.github+json" }
  })
    .then(function (r) { return r.ok ? r.json() : Promise.reject(r.status); })
    .then(function (releases) {
      // App releases only: tags "v…" (models-1… holds the downloadable models).
      var rel = releases.find(function (r) { return !r.draft && /^v/.test(r.tag_name); });
      if (!rel) return;
      var exe = (rel.assets || []).find(function (a) { return /x64\.exe$/i.test(a.name); });
      var version = rel.tag_name + (rel.prerelease ? " (" + (t.preview || "preview") + ")" : "");

      document.querySelectorAll("[data-release-version]").forEach(function (el) {
        el.textContent = version;
        el.hidden = false;
      });

      // Linux: the main package (hodeia-cuda is on the release page).  The
      // .deb built on Ubuntu 24.04 runs on the most distros.
      var linuxAssets = [
        { id: "deb-download", re: /^hodeia_.*~ubuntu24\.04_amd64\.deb$/, label: t.downloadDeb || "Download the .deb" },
        { id: "rpm-download", re: /^hodeia-\d.*\.x86_64\.rpm$/, label: t.downloadRpm || "Download the .rpm" }
      ];
      linuxAssets.forEach(function (l) {
        var asset = (rel.assets || []).find(function (a) { return l.re.test(a.name); });
        var btn = document.getElementById(l.id);
        if (asset && btn) {
          btn.href = asset.browser_download_url;
          btn.textContent = l.label + " — " + rel.tag_name;
        }
      });

      if (exe) {
        var win = document.getElementById("windows-download");
        if (win) {
          win.href = exe.browser_download_url;
          win.textContent = (t.downloadWindows || "Download for Windows") + " — " + rel.tag_name;
        }
        if (hero && isWindows) {
          hero.href = exe.browser_download_url;
          hero.textContent = (t.downloadWindows || "Download for Windows") + " — " + rel.tag_name;
        }
      }
    })
    .catch(function () { /* keep default links */ });
})();
