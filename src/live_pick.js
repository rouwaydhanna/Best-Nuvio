// The page on the phone where channels are chosen (live_pick.html). Served by the TV itself, so
// it has to do with what an old phone knows: no modules, no outside help.
(function () {
  "use strict";
  var $ = function (id) { return document.getElementById(id); };
  var say = $("say"), pick = $("pick"), foot = document.querySelector("footer"), keep = $("keep");
  var D = null, on = {}, away = 0, once = 0, own = [], low = [], inG = {}, tab = 0, show = 60, allG = false;
  var busy = false, dirty = false, ended = false, over = 0, missed = 0, timer = 0, loading = false;
  function n(v) { return String(v).replace(/\B(?=(\d{3})+(?!\d))/g, ","); }
  function some(v, one, many) { return n(v) + " " + (v === 1 ? one : many || one + "s"); }
  function plain(s) { s = s.toLowerCase(); return s.normalize ? s.normalize("NFD").replace(/[\u0300-\u036f]/g, "") : s; }

  // One thing to read instead of the choice: reading, failed, done.
  function tell(title, text, button, act) {
    var b = say.querySelector("button");
    pick.hidden = foot.hidden = true; say.hidden = false;
    say.querySelector("h1").textContent = title; say.querySelector("p").textContent = text || "";
    b.hidden = !button; b.textContent = button || ""; b.onclick = act || null;
  }
  function another() { location.href = location.pathname.replace(/\/pick$/, ""); }

  function rule(c) { return on[c[1]] && !(away >> c[2] & 1) && !(once && c[3]); }
  function wanted(i) { return own[i] ? own[i] > 0 : !!rule(D.c[i]); }

  function chip(box, name, count, isOn, act) {
    var b = document.createElement("button"), i = document.createElement("i");
    b.className = "chip"; b.textContent = name; i.textContent = n(count); b.appendChild(i);
    b.setAttribute("aria-pressed", isOn ? "true" : "false"); b.onclick = act; box.appendChild(b);
  }
  function changed() { draw(); dirty = true; clearTimeout(timer); timer = setTimeout(send, 250); }

  function draw() {
    var ofG = {}, ofK = {}, nOnce = 0, total = 0, singles = 0, none = !D.groups.some(function (g) { return on[g[0]]; }), i, c, box, q, hits = [], left, any, t;
    for (i = 0; i < D.c.length; i++) {
      c = D.c[i];
      var kind = !(away >> c[2] & 1), show1 = !(once && c[3]);
      if (wanted(i)) total++;
      if (own[i]) singles++;
      if (kind && show1) ofG[c[1]] = (ofG[c[1]] || 0) + 1;
      if ((none || on[c[1]]) && show1) ofK[c[2]] = (ofK[c[2]] || 0) + 1;
      if ((none || on[c[1]]) && kind && c[3]) nOnce++;
    }
    $("sum").textContent = some(total, "channel");
    $("of").textContent = "of " + n(D.c.length) + " from " + D.host;
    keep.disabled = !total; keep.textContent = total ? "Keep " + some(total, "channel") : "Choose at least one";
    $("once").setAttribute("aria-checked", once ? "true" : "false");
    $("once").querySelector("small").textContent = nOnce ? some(nOnce, "channel") + (nOnce === 1 ? " runs" : " run") + " the same show all day" : "There are none among these";

    // Countries, or the list's own groups.
    box = $("g"); box.textContent = ""; q = plain($("gq").value); any = 0; left = 0;
    D.groups.forEach(function (g) {
      if (q && plain(g[1]).indexOf(q) < 0) return;
      if (!q && !allG && any >= 14 && !on[g[0]]) { left++; return; }
      any++;
      chip(box, g[1], ofG[g[0]] || 0, on[g[0]], function () { on[g[0]] = !on[g[0]]; changed(); });
    });
    $("gmore").hidden = !left; $("gmore").textContent = "Show " + n(left) + " more";
    any = D.groups.some(function (g) { return !on[g[0]]; });
    $("gall").textContent = any ? "All" : "None";
    $("gall").onclick = function () { D.groups.forEach(function (g) { on[g[0]] = any; }); changed(); };

    box = $("k"); box.textContent = "";
    var anyK = D.kinds.some(function (k) { return away >> k[0] & 1; });
    D.kinds.forEach(function (k) { chip(box, k[1], ofK[k[0]] || 0, !(away >> k[0] & 1), function () { away ^= 1 << k[0]; changed(); }); });
    $("kall").textContent = anyK ? "All" : "None";
    $("kall").onclick = function () { away = 0; if (!anyK) D.kinds.forEach(function (k) { away |= 1 << k[0]; }); changed(); };
    $("kh").hidden = box.hidden = D.kinds.length < 2;

    // Single channels.
    box = $("tabs"); box.textContent = "";
    [["Kept", total], ["Left out", D.c.length - total]].forEach(function (t, k) {
      var b = document.createElement("button");
      b.textContent = t[0] + " " + n(t[1]); b.setAttribute("aria-pressed", tab === k ? "true" : "false");
      b.onclick = function () { tab = k; show = 60; draw(); }; box.appendChild(b);
    });
    q = plain($("q").value.trim());
    for (i = 0; i < D.c.length; i++) if ((q ? low[i].indexOf(q) >= 0 : wanted(i) === !tab)) hits.push(i);
    $("tabs").hidden = !!q;                     // a search looks through all of them
    box = $("c"); box.textContent = "";
    hits.slice(0, show).forEach(function (i) {
      var b = document.createElement("button"), s = document.createElement("span"), t = document.createElement("b"), m = document.createElement("small"), k = document.createElement("span");
      c = D.c[i]; b.className = "row"; k.className = "tick"; t.textContent = c[0];
      m.textContent = [inG[c[1]], kindName(c[2]), c[3] ? "One show all day" : ""].filter(Boolean).join(" · ");
      b.setAttribute("role", "checkbox"); b.setAttribute("aria-checked", wanted(i) ? "true" : "false");
      b.onclick = function () { single(i, !wanted(i)); changed(); };
      s.appendChild(t); s.appendChild(m); b.appendChild(s); b.appendChild(k); box.appendChild(b);
    });
    if (!hits.length) { t = document.createElement("p"); t.style.padding = "18px 0"; t.textContent = q ? "No channel is called that" : tab ? "Nothing is left out" : "Nothing is ticked yet"; box.appendChild(t); }
    $("more").hidden = hits.length <= show; $("more").textContent = "Show more of " + n(hits.length);
    any = q && hits.length > 1 && hits.length <= 3000;
    $("bulk").hidden = !any;
    if (any) {
      var all = hits.every(wanted);
      $("bulk").textContent = (all ? "Leave out" : "Keep") + " all " + n(hits.length) + " found";
      $("bulk").onclick = function () { hits.forEach(function (i) { single(i, !all); }); changed(); };
    }
    $("reset").hidden = !singles; $("reset").textContent = "Reset " + n(singles);
  }
  function kindName(t) { for (var i = 0; i < D.kinds.length; i++) if (D.kinds[i][0] === t && t) return D.kinds[i][1]; return ""; }
  function single(i, yes) { own[i] = !!rule(D.c[i]) === yes ? 0 : yes ? 1 : -1; }

  function body(what) {
    var g = [], a = [], b = [];
    D.groups.forEach(function (x) { if (on[x[0]]) g.push(x[0]); });
    own.forEach(function (v, i) { if (v > 0) a.push(i); else if (v < 0) b.push(i); });
    return "id=" + D.id + "&g=" + g + "&t=" + away + "&o=" + (once ? 1 : 0) + "&in=" + a + "&out=" + b + (what ? "&do=" + what : "");
  }
  function post(what, then) {
    var x = new XMLHttpRequest();
    busy = true; x.open("POST", "f"); x.timeout = 8000;
    x.onloadend = function () { busy = false; then(x.status === 204); };
    x.send(body(what));
  }
  function send() {
    if (busy || !D || ended) { if (dirty && !ended) timer = setTimeout(send, 200); return; }
    dirty = false;
    post("", function (ok) { if (!ok) dirty = true; });
  }
  keep.onclick = function () {
    var total = keep.textContent.replace("Keep ", "");
    clearTimeout(timer); keep.disabled = true; keep.textContent = "Saving…"; ended = true;
    (function go(left) {
      if (busy) { setTimeout(function () { go(left); }, 100); return; }
      post("keep", function (ok) {
        if (ok) { ended = false; over = D.id; tell("Done", total + (total === "1 channel" ? " is" : " are") + " on your TV. You can close this page."); return; }
        if (left) { setTimeout(function () { go(left - 1); }, 600); return; }
        ended = false; draw(); tell("Your TV doesn't answer", "Check that the page with the code is still open there, and that your phone is on the same Wi-Fi.", "Try again", function () { open_(); });
      });
    })(3);
  };
  function open_() { say.hidden = true; pick.hidden = foot.hidden = false; }

  $("once").onclick = function () { once = once ? 0 : 1; changed(); };
  $("gmore").onclick = function () { allG = true; draw(); };
  $("more").onclick = function () { show += 200; draw(); };
  $("reset").onclick = function () { own = own.map(function () { return 0; }); changed(); };
  $("gq").oninput = draw; $("q").oninput = function () { show = 60; draw(); };

  function load() {
    var x = new XMLHttpRequest();
    loading = true; x.open("GET", "d"); x.timeout = 30000;
    x.onloadend = function () {
      loading = false;
      if (x.status !== 200) return;
      try { D = JSON.parse(x.responseText); } catch (e) { return; }
      on = {}; inG = {}; away = 0; once = D.once; tab = 0; show = 60; allG = D.groups.length < 20; dirty = false;
      var lands = 0;
      D.groups.forEach(function (g) { on[g[0]] = !!g[2]; inG[g[0]] = g[1]; lands += g[3]; });
      D.kinds.forEach(function (k) { if (!k[2]) away |= 1 << k[0]; });
      own = D.c.map(function (c) { return c[4]; }); low = D.c.map(function (c) { return plain(c[0]); });
      $("gh").textContent = lands * 2 > D.groups.length ? "Countries" : "Groups"; $("gq").hidden = allG;
      $("gq").placeholder = lands * 2 > D.groups.length ? "Find a country" : "Find a group"; $("gq").setAttribute("aria-label", $("gq").placeholder);
      open_(); draw();
    };
    x.send();
  }
  // What the TV is doing. This is also how the TV knows that somebody is here.
  function look() {
    var x = new XMLHttpRequest();
    if (ended) { setTimeout(look, 500); return; }        // it is being saved
    x.open("GET", "s"); x.timeout = 4000;
    x.onloadend = function () {
      var s = null;
      if (ended) { setTimeout(look, 500); return; }
      try { if (x.status === 200) s = JSON.parse(x.responseText); } catch (e) { /* the TV is away */ }
      // Done here: the page waits quietly, in case the TV opens another choice.
      if (over) { if (!s || s.at !== "pick" || s.id === over) { setTimeout(look, 3000); return; } over = 0; }
      if (!s) { if (++missed > 3) tell("The TV has closed this page", "To change your channels again, open it on the TV and scan its new code."); }
      else {
        missed = 0;
        if (s.at === "read") tell("Reading the channels…", s.n ? n(s.n) + " so far" : "");
        else if (s.at === "fail") tell(s.title, s.text, "Send something else", another);
        else if (s.at === "pick") { if (!D || D.id !== s.id) { if (!loading) { tell("Almost there…", ""); load(); } } else if (pick.hidden) open_(); }
        else if (s.at === "tv") tell("You're choosing on the TV now", "", "Go on here", function () { here(s.id); });
        else if (s.at === "done") { over = D ? D.id : -1; tell("Done", "Your channels are on the TV. You can close this page."); }
        else tell("Nothing to choose from", "Send a link first.", "Send a link", another);
      }
      setTimeout(look, 1500);
    };
    x.send();
  }
  function here(id) { var x = new XMLHttpRequest(); x.open("POST", "f"); x.send("id=" + id + "&do=here"); }
  tell("One moment…", ""); look();
})();
