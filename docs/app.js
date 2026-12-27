(() => {
  "use strict";

  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

  /* ------------------------------------------------------------------
     Preview display customizer
     Affects only this page. Menu feature values / presets are untouched.
     ------------------------------------------------------------------ */
  const DISPLAY_KEY = "warrr-preview-display-v2";
  const DISPLAY_DEFAULTS = {
    theme: "drafting",
    width: 820,
    density: "regular",
    columns: 2,
    radius: 5,
    accent: "#73c3f5",
    grid: true,
    bounds: false
  };

  const menu = $("#menu");
  const menuClosed = $("#menuClosed");
  const menuFrame = $("#menuFrame");
  const canvas = $("#canvas");
  const widthRange = $("#widthRange");
  const radiusRange = $("#radiusRange");
  const accentPicker = $("#accentPicker");
  const gridToggle = $("#gridToggle");
  const boundsToggle = $("#boundsToggle");
  const savedState = $("#savedState");
  let display = loadDisplay();

  function validHex(v) { return typeof v === "string" && /^#[0-9a-f]{6}$/i.test(v); }
  function loadDisplay() {
    const next = { ...DISPLAY_DEFAULTS };
    try {
      const raw = localStorage.getItem(DISPLAY_KEY);
      if (!raw) return next;
      const saved = JSON.parse(raw);
      if (!saved || typeof saved !== "object") return next;
      if (saved.theme === "drafting" || saved.theme === "night") next.theme = saved.theme;
      if (Number.isFinite(Number(saved.width))) next.width = Math.min(940, Math.max(600, Number(saved.width)));
      if (["compact", "regular", "roomy"].includes(saved.density)) next.density = saved.density;
      if (saved.columns === 1 || saved.columns === 2) next.columns = saved.columns;
      if (Number.isFinite(Number(saved.radius))) next.radius = Math.min(8, Math.max(0, Number(saved.radius)));
      if (validHex(saved.accent)) next.accent = saved.accent.toLowerCase();
      if (typeof saved.grid === "boolean") next.grid = saved.grid;
      if (typeof saved.bounds === "boolean") next.bounds = saved.bounds;
    } catch (_) { /* file:// or storage blocked — use defaults */ }
    return next;
  }

  function accentInk(hex) {
    const n = parseInt(hex.slice(1), 16);
    const r = (n >> 16) & 255, g = (n >> 8) & 255, b = n & 255;
    // perceived luminance; dark ink on bright accents, light ink on dark ones
    const lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255;
    return lum > 0.48 ? "#08131d" : "#f2f7fd";
  }

  function saveDisplay() {
    try { localStorage.setItem(DISPLAY_KEY, JSON.stringify(display)); } catch (_) {}
    if (savedState) {
      savedState.textContent = "saved";
      clearTimeout(saveDisplay._t);
      saveDisplay._t = setTimeout(() => { savedState.textContent = "auto-saved"; }, 1000);
    }
  }

  function applyDisplay(save = false) {
    document.documentElement.dataset.theme = display.theme;
    menuFrame.style.setProperty("--panel-w", display.width + "px");
    menu.dataset.density = display.density;
    menu.dataset.columns = String(display.columns);
    menu.style.setProperty("--radius", display.radius + "px");
    menu.style.setProperty("--menu-accent", display.accent);
    menu.style.setProperty("--menu-accent-ink", accentInk(display.accent));
    canvas.classList.toggle("show-grid", display.grid);
    canvas.classList.toggle("show-bounds", display.bounds);

    // Sync inspector controls.
    $$("#themeSeg button").forEach(b => b.classList.toggle("active", b.dataset.themeSet === display.theme));
    $$("#densitySeg button").forEach(b => b.classList.toggle("active", b.dataset.densitySet === display.density));
    $$("#columnsSeg button").forEach(b => b.classList.toggle("active", Number(b.dataset.columnsSet) === display.columns));
    widthRange.value = display.width;
    radiusRange.value = display.radius;
    accentPicker.value = display.accent;
    gridToggle.checked = display.grid;
    boundsToggle.checked = display.bounds;
    $("#outWidth").textContent = display.width + " px";
    $("#outRadius").textContent = display.radius + " px";
    $("#outAccent").textContent = display.accent;
    $$(".swatch").forEach(s => s.setAttribute("aria-pressed", s.dataset.accent.toLowerCase() === display.accent.toLowerCase()));
    $("#measureX").textContent = display.width + " px preview";
    $("#sizeReadout").innerHTML = `<b>${display.width} px</b> preview · in-game cell 1000×1280 (0.52 m)`;

    const isDefault = Object.keys(DISPLAY_DEFAULTS).every(k => display[k] === DISPLAY_DEFAULTS[k]);
    $("#layoutStatus").textContent = isDefault ? "defaults" : "custom display settings";
    if (save) saveDisplay();
  }

  // Display controls
  $$("#themeSeg button").forEach(b => b.addEventListener("click", () => {
    display.theme = b.dataset.themeSet;
    applyDisplay(true);
  }));
  $$("#densitySeg button").forEach(b => b.addEventListener("click", () => {
    display.density = b.dataset.densitySet;
    applyDisplay(true);
  }));
  $$("#columnsSeg button").forEach(b => b.addEventListener("click", () => {
    display.columns = Number(b.dataset.columnsSet);
    applyDisplay(true);
  }));
  widthRange.addEventListener("input", () => {
    display.width = Number(widthRange.value);
    applyDisplay(true);
  });
  radiusRange.addEventListener("input", () => {
    display.radius = Number(radiusRange.value);
    applyDisplay(true);
  });
  accentPicker.addEventListener("input", () => {
    display.accent = accentPicker.value.toLowerCase();
    applyDisplay(true);
  });
  $$(".swatch").forEach(sw => sw.addEventListener("click", () => {
    display.accent = sw.dataset.accent.toLowerCase();
    applyDisplay(true);
  }));
  gridToggle.addEventListener("change", () => {
    display.grid = gridToggle.checked;
    applyDisplay(true);
  });
  boundsToggle.addEventListener("change", () => {
    display.bounds = boundsToggle.checked;
    applyDisplay(true);
  });
  $("#resetDisplay").addEventListener("click", () => {
    display = { ...DISPLAY_DEFAULTS };
    try { localStorage.removeItem(DISPLAY_KEY); } catch (_) {}
    applyDisplay(false);
    if (savedState) savedState.textContent = "defaults restored";
    setAction("Display settings reset");
  });

  async function copyText(text) {
    try {
      await navigator.clipboard.writeText(text);
      return true;
    } catch (_) {
      const ta = document.createElement("textarea");
      ta.value = text;
      ta.style.position = "fixed";
      ta.style.opacity = "0";
      document.body.appendChild(ta);
      ta.select();
      let ok = false;
      try { ok = document.execCommand("copy"); } catch (_) {}
      ta.remove();
      return ok;
    }
  }
  $("#copyConfig").addEventListener("click", async () => {
    const btn = $("#copyConfig");
    const ok = await copyText(JSON.stringify(display, null, 2));
    btn.textContent = ok ? "Copied" : "Copy failed";
    setTimeout(() => { btn.textContent = "Copy config"; }, 1300);
  });

  /* ------------------------------------------------------------------
     Menu preview
     ------------------------------------------------------------------ */
  const tabs = $$(".tab");
  const pages = $$(".mpage");
  function selectTab(name) {
    const tab = tabs.find(t => t.dataset.tab === name) || tabs[0];
    tabs.forEach(t => {
      const on = t === tab;
      t.classList.toggle("active", on);
      t.setAttribute("aria-selected", on ? "true" : "false");
    });
    pages.forEach(p => p.classList.toggle("active", p.dataset.page === tab.dataset.tab));
  }
  tabs.forEach(t => t.addEventListener("click", () => selectTab(t.dataset.tab)));
  const initialTab = new URLSearchParams(location.search).get("tab");
  if (initialTab) selectTab(initialTab);

  const lastActionEl = $("#lastAction");
  function setAction(text) { if (lastActionEl) lastActionEl.textContent = text; }

  function syncToggle(btn) {
    const on = btn.getAttribute("aria-pressed") === "true";
    const pill = btn.querySelector(".pill");
    if (pill) pill.textContent = on ? "ON" : "OFF";
  }
  $$(".tog").forEach(btn => {
    syncToggle(btn);
    btn.addEventListener("click", () => {
      const next = btn.getAttribute("aria-pressed") !== "true";
      btn.setAttribute("aria-pressed", next ? "true" : "false");
      syncToggle(btn);
      updateDerivedUi();
      const label = (btn.querySelector(".lbl")?.textContent || "Toggle").replace("NEW", "").trim();
      setAction(`${label}: ${next ? "ON" : "OFF"}`);
    });
  });

  function formatSlider(input) {
    const out = document.getElementById(input.dataset.output);
    if (!out) return;
    const decimals = Number(input.dataset.decimals || 0);
    out.textContent = Number(input.value).toFixed(decimals) + (input.dataset.suffix || "");
  }
  $$('.menu input[type="range"]').forEach(input => {
    formatSlider(input);
    input.addEventListener("input", () => { formatSlider(input); updateDerivedUi(); });
  });

  $$(".seg").forEach(seg => {
    $$("button", seg).forEach(btn => btn.addEventListener("click", () => {
      $$("button", seg).forEach(b => b.classList.toggle("active", b === btn));
      setAction(`${seg.getAttribute("aria-label") || "Option"}: ${btn.textContent.trim()}`);
    }));
  });

  const itemGrid = $("#itemGrid");
  if (itemGrid) {
    itemGrid.addEventListener("click", e => {
      const btn = e.target.closest(".item");
      if (!btn) return;
      $$(".item", itemGrid).forEach(b => b.classList.toggle("selected", b === btn));
      $("#selectedItem").textContent = btn.dataset.name;
      $("#selectedType").textContent = btn.dataset.type;
      setAction(`Selected ${btn.dataset.name} (index ${btn.dataset.type})`);
    });
  }

  function getTog(role) { return $(`.tog[data-role="${role}"]`); }
  function isOn(role) { return getTog(role)?.getAttribute("aria-pressed") === "true"; }
  function setTog(role, on) {
    const btn = getTog(role);
    if (!btn) return;
    btn.setAttribute("aria-pressed", on ? "true" : "false");
    syncToggle(btn);
  }
  function setSlider(id, value) {
    const el = document.getElementById(id);
    if (!el) return;
    el.value = value;
    formatSlider(el);
  }
  function updateDerivedUi() {
    const dmg = $("#dmgMult");
    const sum = $("#weaponSum");
    if (sum && dmg) {
      sum.textContent = `rapid ${isOn("rapid") ? "ON" : "off"} · inf ${isOn("infammo") ? "ON" : "off"} · ${Number(dmg.value).toFixed(1)}x dmg`;
    }

    const aimTogs = $$('.mpage[data-page="aimbot"] .tog');
    const note = $("#aimLockNote");
    if (note && aimTogs.length >= 2) {
      const aimOn = aimTogs[0].getAttribute("aria-pressed") === "true";
      const wallOn = aimTogs[1].getAttribute("aria-pressed") === "true";
      if (!aimOn) {
        note.innerHTML = "LOCK: <b>none inside FOV</b> — enable AIMBOT to try the silent aim preview.";
      } else if (wallOn) {
        note.innerHTML = "LOCK: <b>VECTOR · 4.2°</b> — silent aim wallbang ON, shots pass through walls.";
      } else {
        note.innerHTML = "LOCK: <b>VECTOR · 4.2°</b> — silent aim ON, walls still block shots.";
      }
    }
  }

  // Presets: keep the existing game-menu presets unchanged.
  $("#maxGunBtn")?.addEventListener("click", () => {
    ["rapid", "infammo", "norecoil", "nospread"].forEach(r => setTog(r, true));
    setSlider("fireDelay", 0.025);
    setSlider("dmgMult", 25);
    setSlider("knockback", 5);
    setSlider("gunRange", 3);
    setSlider("extraPellets", 4);
    updateDerivedUi();
    setAction("MAX GUN preset applied");
  });

  $("#rageBtn")?.addEventListener("click", () => {
    const aimTogs = $$('.mpage[data-page="aimbot"] .tog');
    [0, 1, 2].forEach(i => {
      if (!aimTogs[i]) return;
      aimTogs[i].setAttribute("aria-pressed", "true");
      syncToggle(aimTogs[i]);
    });
    ["rapid", "infammo", "norecoil", "nospread", "autoheal"].forEach(r => setTog(r, true));
    setSlider("fireDelay", 0.025);
    setSlider("dmgMult", 25);
    setSlider("knockback", 5);
    setSlider("gunRange", 3);
    setSlider("extraPellets", 4);
    setSlider("speedMult", 2.5);
    setSlider("jumpMult", 2);
    setSlider("longArms", 1.5);
    updateDerivedUi();
    setAction("RAGE MODE applied");
  });

  $("#allOffBtn")?.addEventListener("click", () => {
    $$(".tog").forEach(btn => {
      btn.setAttribute("aria-pressed", "false");
      syncToggle(btn);
    });
    // Keep the visual/aim toggles that are not part of the preset.
    $$('.mpage[data-page="visuals"] .tog').forEach((btn, i) => {
      const on = i !== 7; // SNAPLINES is off by default
      btn.setAttribute("aria-pressed", on ? "true" : "false");
      syncToggle(btn);
    });
    const aimTogs = $$('.mpage[data-page="aimbot"] .tog');
    [3, 5].forEach(i => { // TARGET HEAD, IGNORE TEAMMATES
      if (!aimTogs[i]) return;
      aimTogs[i].setAttribute("aria-pressed", "true");
      syncToggle(aimTogs[i]);
    });
    ["norecoil", "nospread", "newacct"].forEach(r => setTog(r, true));
    setSlider("fireDelay", 0.035);
    setSlider("dmgMult", 1);
    setSlider("knockback", 1);
    setSlider("gunRange", 1);
    setSlider("extraPellets", 0);
    setSlider("speedMult", 1);
    setSlider("jumpMult", 1);
    setSlider("longArms", 1);
    setSlider("flySpeed", 12);
    setSlider("reach", 6);
    setSlider("gameVol", 100);
    setSlider("voiceVol", 2);
    setSlider("loudnessGame", 100);
    setSlider("loudnessMix", 100);
    setSlider("opDamage", 2000);
    setSlider("giftAmount", 100);
    setSlider("rocketCount", 8);
    setSlider("auraRange", 8);
    setSlider("auraDamage", 500);
    setSlider("auraInterval", 0.5);
    const badge = $("#badgeSelect");
    if (badge) badge.value = "-1";
    updateDerivedUi();
    setAction("Defaults restored");
  });

  // Action buttons: spawner, refill, room
  $$("[data-action]").forEach(btn => btn.addEventListener("click", () => {
    const action = btn.dataset.action;
    const selected = itemGrid?.querySelector(".item.selected");
    const name = selected?.dataset.name || "GLOCK 17";
    if (action === "spawn") {
      const mode = btn.dataset.mode || "spawn at pointer (all)";
      setAction(`${mode}: ${name}`);
    } else if (action === "reset") {
      itemGrid?.querySelector(".item")?.click();
      setAction("Selection reset");
    } else if (action === "refill") {
      setAction("Refilled held gun");
    } else if (action === "joinroom") {
      const code = ($("#roomCode")?.value || "").trim().toUpperCase();
      if (!code) { setAction("Enter a room code first"); return; }
      setAction(`Joining room ${code}`);
    } else if (action === "randomroom") {
      setAction("Joining random room");
    } else if (action === "leaveroom") {
      setAction("Leaving room");
    } else if (action === "annihilate") {
      setAction("Annihilate all players");
    } else if (action === "jumpscareall") {
      setAction("Jumpscare all players");
    } else if (action === "smiteall") {
      setAction("Smite all players");
    } else if (action === "bringall") {
      setAction("Bring all players to pointer");
    } else if (action === "giftkills") {
      setAction("Gift kills to all players");
    } else if (action === "rocketstorm") {
      setAction(`Rocket storm ×${$("#rocketCount")?.value || 8}`);
    } else if (action === "endwin") {
      setAction("End match: win");
    } else if (action === "endlose") {
      setAction("End match: lose");
    }
  }));

  $("#badgeSelect")?.addEventListener("change", e => {
    setAction(`Badge spoof: ${e.target.selectedOptions[0]?.textContent || "OFF (REAL)"}`);
  });
  $("#roomCode")?.addEventListener("input", e => {
    e.target.value = e.target.value.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 10);
  });

  // Y-only menu toggle
  let menuOpen = true;
  function setMenuOpen(open) {
    menuOpen = open;
    menu.hidden = !open;
    menuClosed.hidden = open;
    setAction(open ? "Menu reopened" : "Menu closed — left Y reopens");
  }
  function toggleMenu() { setMenuOpen(!menuOpen); }
  $("#yKeyBtn")?.addEventListener("click", toggleMenu);
  $("#reopenBtn")?.addEventListener("click", () => setMenuOpen(true));
  $("#closeMenuBtn")?.addEventListener("click", () => setMenuOpen(false));
  window.addEventListener("keydown", e => {
    if (e.repeat || e.ctrlKey || e.metaKey || e.altKey) return;
    const tag = e.target?.tagName?.toLowerCase();
    const type = (e.target?.getAttribute?.("type") || "").toLowerCase();
    if (tag === "textarea" || tag === "select" || e.target?.isContentEditable) return;
    if (tag === "input" && type !== "checkbox" && type !== "range") return;
    if (e.key === "y" || e.key === "Y") {
      e.preventDefault();
      toggleMenu();
    }
  });

  // Build info (falls back to embedded values when offline / file://)
  $("#copyHash")?.addEventListener("click", async () => {
    const hash = ($("#buildHash")?.textContent || "").trim();
    const btn = $("#copyHash");
    const ok = await copyText(hash);
    if (btn) {
      btn.textContent = ok ? "COPIED" : "FAILED";
      setTimeout(() => { btn.textContent = "COPY"; }, 1200);
    }
  });

  const fallbackBuild = {
    game_version: "1.29",
    patch_count: 46,
    apk_size: 231222395,
    apk_sha256: "a3f649f1b44e34ae26e1be9f7e7692731a666b1b12ab345a0ebae592b8e984b2",
    built_at: "2026-12-27 13:52 UTC"
  };
  function applyBuildInfo(bi) {
    if (!bi) return;
    const version = bi.game_version || fallbackBuild.game_version;
    const patches = Number(bi.patch_count || fallbackBuild.patch_count);
    const size = Number(bi.apk_size || fallbackBuild.apk_size);
    $("#buildVersion").textContent = `${version} / code 29`;
    $("#buildPatches").textContent = `${patches} / ${patches} verified`;
    $("#buildSize").textContent = size.toLocaleString("en-US") + " bytes";
    $("#buildTime").textContent = bi.built_at || fallbackBuild.built_at;
    $("#buildHash").textContent = bi.apk_sha256 || fallbackBuild.apk_sha256;
    $("#topMeta").textContent = `${patches}/${patches} patches · v${version}`;
  }
  applyBuildInfo(fallbackBuild);
  Promise.any([
    fetch("build_info.json", { cache: "no-store" }).then(r => { if (!r.ok) throw new Error("no"); return r.json(); }),
    fetch("../build_info.json", { cache: "no-store" }).then(r => { if (!r.ok) throw new Error("no"); return r.json(); })
  ]).then(applyBuildInfo).catch(() => {});

  applyDisplay(false);
  updateDerivedUi();
})();
