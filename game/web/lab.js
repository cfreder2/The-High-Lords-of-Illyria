// The Tactics Lab's pages (game/src/mode_lab.cpp, game/src/lab_drills.cpp): the list of drills (the engine's:
// illyria_lab_drills), and over a drill being played its card from the mode's state (illyria_mode_hud): the set-up
// while the battle waits, the count while it is fought, the result when the lab calls it, beside what the runner
// measured. The title screen (title.js) finds "lab" in window.IllyriaModes: its menu() is the list, which starts a drill
// with IllyriaGame.startMode("lab", {drill, seed, side, watch}). The same words and keys as the desktop's (hud.cpp):
// Enter again, S swap sides, N next, W watch, Esc back.
(function () {
  "use strict";
  const css = `
  .lb-hidden { display: none !important; }
  .lb-panel { position: fixed; z-index: 6; background: rgba(20,17,13,0.92); border: 1px solid rgba(214,180,110,0.35); border-radius: 12px; color: #f3ead8; }
  #lbList { left: 50%; top: 50%; transform: translate(-50%,-50%); width: min(96vw, 860px); max-height: 88vh; overflow-y: auto; padding: 14px; z-index: 30; }
  #lbList h3 { margin: 0 0 4px; color: #d6b46e; font-size: 20px; font-weight: 600; letter-spacing: .04em; }
  #lbList p { margin: 0 0 8px; font-size: 13px; color: #c9bc9f; }
  #lbList table { width: 100%; border-collapse: collapse; font-size: 13px; }
  #lbList th { text-align: left; font-weight: 400; color: #c9bc9f; font-size: 11px; text-transform: uppercase; letter-spacing: .08em; padding: 2px 6px; }
  #lbList td { padding: 3px 6px; border-top: 1px solid rgba(214,180,110,0.15); vertical-align: middle; }
  #lbList td.shows { color: #c9bc9f; }
  #lbList button { min-height: 34px; }
  #lbList .side { text-align: left; width: 100%; }
  #lbList .foot { display: flex; gap: 8px; margin-top: 10px; }
  #lbCard { top: calc(56px + env(safe-area-inset-top,0px)); left: 50%; transform: translateX(-50%); padding: 10px 14px; max-width: min(96vw, 720px);
    text-align: center; font-size: 14px; z-index: 5; }
  #lbCard h3 { margin: 0 0 4px; color: #d6b46e; font-size: 20px; font-weight: 600; }
  #lbCard p { margin: 2px 0; }
  #lbCard .row { display: flex; gap: 8px; justify-content: center; flex-wrap: wrap; margin-top: 8px; }
  #lbCard.count { padding: 4px 12px; pointer-events: none; }
  body.lab-on #deploy { display: none !important; }
  `;
  const style = document.createElement("style");
  style.textContent = css;
  document.head.append(style);

  function call(name, ret, argTypes, args) {
    return typeof Module !== "undefined" && Module.ccall ? Module.ccall(name, ret, argTypes || [], args || []) : null;
  }
  const read = (name) => { try { return JSON.parse(call(name, "string") || "{}"); } catch (e) { return {}; } };
  const esc = (t) => String(t).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));

  let drills = [], sides = [], list = null, card = null, timer = 0, active = false, seed = 1, cardKey = "";

  // ---- The list ----
  function showList() {
    if (!drills.length) {
      try { drills = JSON.parse(call("illyria_lab_drills", "string") || "[]"); } catch (e) { drills = []; }
      sides = drills.map((d) => d.side);
    }
    if (!list) { list = document.createElement("div"); list.id = "lbList"; list.className = "lb-panel"; document.body.append(list); }
    const men = (d, own) => { const m = d.men.split(" v "); return own ? d.men : `${m[1]} v ${m[0]}`; };
    list.innerHTML = `<h3>Tactics Lab</h3><p>Short drills, six or twelve men a side. Each shows one thing.</p>` +
      `<table><tr><th>Drill</th><th>It shows</th><th>You command</th><th></th><th></th></tr>` +
      drills.map((d, i) => {
        const own = sides[i] === d.side;
        return `<tr><td>${i + 1}. ${esc(d.name)}</td><td class="shows">${esc(d.shows)}</td>` +
          `<td><button class="side" data-side="${i}" title="Change the side you command">${esc(own ? d.you : d.foe)} (${men(d, own)})</button></td>` +
          `<td><button data-play="${i}">Play</button></td><td><button data-watch="${i}">Watch</button></td></tr>`;
      }).join("") + `</table><div class="foot"><button data-back>Back</button></div>`;
    list.querySelectorAll("[data-side]").forEach((b) => { b.onclick = () => { sides[+b.dataset.side] ^= 1; showList(); }; });
    list.querySelectorAll("[data-play]").forEach((b) => { b.onclick = () => start(+b.dataset.play, sides[+b.dataset.play], false); });
    list.querySelectorAll("[data-watch]").forEach((b) => { b.onclick = () => start(+b.dataset.watch, -2, true); });
    list.querySelector("[data-back]").onclick = hideList;
    list.classList.remove("lb-hidden");
  }
  function hideList() { if (list) list.classList.add("lb-hidden"); }

  // ---- A drill ----
  // side: 0 or 1, or -2 for the drill's own. A new seed each time: no two fights alike.
  function start(drill, side, watch) {
    hideList();
    if (!window.IllyriaGame || !IllyriaGame.startMode("lab", { drill, seed: seed++, side, watch: watch ? 1 : 0 })) {
      if (window.IllyriaGame && IllyriaGame.toast) IllyriaGame.toast(call("illyria_mode_error", "string") || "The drill could not start.");
    }
  }
  function started() {
    active = true;
    if (window.IllyriaMatch) window.IllyriaMatch.active = true;  // (the page's own results sheet stands down: index.html)
    document.body.classList.add("lab-on");
    if (!card) { card = document.createElement("div"); card.id = "lbCard"; card.className = "lb-panel"; document.body.append(card); }
    cardKey = "";
    clearInterval(timer);
    timer = setInterval(update, 250);
    update();
  }
  function stopped() {
    active = false;
    if (window.IllyriaMatch) window.IllyriaMatch.active = false;
    document.body.classList.remove("lab-on");
    clearInterval(timer);
    if (card) card.classList.add("lb-hidden");
  }
  const upper = (t) => t.charAt(0).toUpperCase() + t.slice(1);
  const signed = (n) => (n >= 0 ? "+" : "") + n;
  function after(what) {
    const lab = read("illyria_mode_hud");
    if (!lab.lab) return;
    const n = Math.max(1, lab.drills);
    if (what === "again") start(lab.drill, lab.watch ? -2 : lab.side, lab.watch);
    else if (what === "swap") start(lab.drill, lab.watch ? -2 : 1 - lab.side, false);  // (from watching: to play it)
    else if (what === "next") start((lab.drill + 1) % n, -2, false);
    else if (what === "watch") start(lab.drill, -2, true);
    else { if (window.IllyriaGame) IllyriaGame.toMenu(false); showList(); }
  }
  function update() {
    if (!active || !card) return;
    const lab = read("illyria_mode_hud");
    if (!lab.lab) { card.classList.add("lb-hidden"); return; }
    const hud = read("illyria_hud");
    const b = lab.side === 1, mine = b ? lab.b : lab.a, theirs = b ? lab.a : lab.b;
    const myLeft = b ? lab.bLeft : lab.aLeft, myStart = b ? lab.bStart : lab.aStart, foeLeft = b ? lab.aLeft : lab.bLeft, foeStart = b ? lab.aStart : lab.bStart;
    const state = hud.deploy ? "setup" : lab.over ? "over" : "count";
    const key = state + ":" + lab.drill + ":" + lab.side + ":" + lab.watch + ":" + (state === "count" ? `${myLeft}:${foeLeft}:${lab.seconds}` : "");
    card.classList.remove("lb-hidden");
    card.classList.toggle("count", state === "count");
    if (key === cardKey) return;
    cardKey = key;
    if (state === "setup") {
      card.innerHTML = `<h3>${esc(lab.name)}</h3><p>Drill ${lab.drill + 1} of ${lab.drills}. It shows: ${esc(lab.shows)}</p>` +
        (lab.watch ? `<p>Watching: ${esc(mine)} against ${esc(theirs)}. Both sides are played by script.</p>`
                   : `<p>You command: ${esc(mine)}. Against: ${esc(theirs)}.</p><p>${esc(lab.brief)}</p>`) +
        (lab.choose ? `<p>Formation: the formation button, before or after you begin.</p>` : "") +
        `<div class="row"><button data-begin>Begin</button></div>`;
      card.querySelector("[data-begin]").onclick = () => call("illyria_begin_battle", null);
    } else if (state === "count") {
      card.innerHTML = lab.watch ? `${esc(lab.name)}: ${esc(mine)}: ${myLeft} of ${myStart} · ${esc(theirs)}: ${foeLeft} of ${foeStart} · ${lab.seconds} s of ${lab.limit}`
                                 : `${esc(lab.name)}: you ${myLeft} of ${myStart} · them ${foeLeft} of ${foeStart} · ${lab.seconds} s of ${lab.limit}`;
    } else {
      const won = lab.winner === (b ? "b" : "a"), drawn = lab.winner === "d", margin = myLeft - foeLeft;
      const title = lab.watch ? (drawn ? "Drawn." : `Won by: ${won ? mine : theirs}.`) : drawn ? "Drawn." : won ? "You won." : "You lost.";
      let html = `<h3>${esc(upper(title))}</h3>` +
        (lab.watch ? `<p>Men left: ${esc(mine)}: ${myLeft} of ${myStart}; ${esc(theirs)}: ${foeLeft} of ${foeStart}. Time ${lab.seconds} s.</p>`
                   : `<p>Men left: you ${myLeft} of ${myStart}, them ${foeLeft} of ${foeStart}. Time ${lab.seconds} s.</p>`);
      const sp = lab.spread;
      if (sp) {
        const q = sp.q;
        const where = margin < q[0] ? "in the lowest quarter" : margin < q[1] ? "below the middle" : margin === q[1] ? "at the middle" : margin <= q[2] ? "above the middle" : "in the top quarter";
        html += `<p>Measured, ${sp.fights} fights by script as ${esc(sp.as)}: won ${sp.won}, lost ${sp.lost}${sp.drawn > 0 ? ", drawn " + sp.drawn : ""}.</p>` +
          `<p>Margin in men over those fights, by quarters: ${signed(q[0])} / ${signed(q[1])} / ${signed(q[2])}.</p>` +
          `<p>${lab.watch ? "This fight" : "Yours"}: ${signed(margin)}, ${where}.</p>`;
      } else {
        html += `<p>Not measured for this side.</p>`;
      }
      html += `<p>It shows: ${esc(lab.shows)}</p><div class="row"><button data-after="again">Again</button><button data-after="swap">Swap sides</button>` +
        `<button data-after="next">Next</button><button data-after="watch">Watch</button><button data-after="back">Back</button></div>`;
      card.innerHTML = html;
      card.querySelectorAll("[data-after]").forEach((x) => { x.onclick = () => after(x.dataset.after); });
    }
  }
  // The result card's keys (as the desktop's): only while it is up.
  window.addEventListener("keydown", (e) => {
    if (!active || e.repeat || e.ctrlKey || e.metaKey || e.altKey) return;
    const lab = read("illyria_mode_hud");
    if (!lab.lab || !lab.over) return;
    const what = e.key === "Enter" ? "again" : e.key === "s" || e.key === "S" ? "swap" : e.key === "n" || e.key === "N" ? "next" : e.key === "w" || e.key === "W" ? "watch" : e.key === "Escape" ? "back" : "";
    if (!what) return;
    e.preventDefault();
    e.stopPropagation();
    after(what);
  }, true);

  window.IllyriaModes = window.IllyriaModes || {};
  window.IllyriaModes.lab = { available: true, menu: showList, started, stopped };
  window.IllyriaLab = { open: showList, start };
})();
