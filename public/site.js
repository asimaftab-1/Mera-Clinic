// site.js - dark mode toggle and "please wait" buttons. Loaded on every page.
(function () {
  var d = document, root = d.documentElement;
  function get(k) { try { return localStorage.getItem(k); } catch (e) { return null; } }
  function set(k, v) { try { localStorage.setItem(k, v); } catch (e) {} }
  var theme = get("theme") === "dark" ? "dark" : "light";

  // Applied while the page is loading, so there is no flash of the wrong colours
  if (theme === "dark") { root.classList.add("dark"); d.write('<link id="darkcss" rel="stylesheet" href="/dark.css">'); }

  // Switching theme only swaps the stylesheet. The page is NOT reloaded, so a page that came
  // from a form (a verification result, a login error...) is never submitted a second time.
  function applyTheme(t, btn) {
    theme = t;
    var link = d.getElementById("darkcss");
    if (t === "dark") {
      root.classList.add("dark");
      if (!link) {
        link = d.createElement("link");
        link.id = "darkcss"; link.rel = "stylesheet"; link.href = "/dark.css";
        d.head.appendChild(link);
      }
    } else {
      root.classList.remove("dark");
      if (link) link.parentNode.removeChild(link);
    }
    btn.textContent = t === "dark" ? "Light mode" : "Dark mode";
  }

  function start() {
    var box = d.createElement("div");
    box.className = "sitectl";
    var b1 = d.createElement("button");
    b1.type = "button"; b1.textContent = theme === "dark" ? "Light mode" : "Dark mode";
    b1.onclick = function () {
      var next = theme === "dark" ? "light" : "dark";
      set("theme", next);
      applyTheme(next, b1);
    };
    box.appendChild(b1);
    d.body.appendChild(box);
  }
  if (d.readyState === "loading") d.addEventListener("DOMContentLoaded", start); else start();

  // A button that was pressed shows a small spinner, so nobody presses it twice
  d.addEventListener("submit", function (e) {
    var form = e.target;
    setTimeout(function () {
      if (e.defaultPrevented || !form || form.classList.contains("nobusy")) return;
      var b = e.submitter || form.querySelector("button");
      if (b && b.tagName === "BUTTON") b.classList.add("busy");
    }, 0);
  });
  window.addEventListener("pageshow", function () {
    d.querySelectorAll("button.busy").forEach(function (b) { b.classList.remove("busy"); });
  });
})();
