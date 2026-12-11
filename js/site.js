/* SPDX-License-Identifier: LicenseRef-Open-rFactor-Site */
/* Copyright (c) 2026 retromodding90 */
/* Open-rFactor's site: the menu, the start lights, the blocks that come in from their side, the titles' words, the
   eyebrows that decode like a timing screen, the pit board's plates hung one by one, the gauge's race, the photo's
   parallax, the band of the port's features (moved by the page's scrolling, never on its own), the screenshots'
   gallery (pinned and sliding sideways on a wide screen) and their large view, the features' pictures that lean toward
   the pointer, the magnetic buttons, the trailer (loaded from YouTube only when played), the copy buttons, the car
   that follows the reading.
   Without this script the page still shows everything, the right figures included: the motion simply is not there.
   For those who asked for less motion, none of it runs. Nothing loops: what moves by itself stops within a few
   seconds, the rest follows the page or the pointer. Only transform and opacity move, the scrolling ones in one
   frame loop. */
(function () {
  "use strict";
  var doc = document.documentElement;
  doc.classList.add("js");
  var still = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  var finePointer = window.matchMedia && window.matchMedia("(hover: hover) and (pointer: fine)").matches;
  var seen = "IntersectionObserver" in window;
  var $ = function (s, r) { return (r || document).querySelector(s); };
  var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };

  function whenSeen(el, fn, margin) {
    if (!seen) { fn(); return; }
    var io = new IntersectionObserver(function (entries) {
      entries.forEach(function (e) { if (e.isIntersecting) { io.disconnect(); fn(); } });
    }, { rootMargin: margin || "0px 0px -12% 0px" });
    io.observe(el);
  }

  /* ---- the menu: solid once the page scrolls, opened by its button on a phone ---- */
  var nav = $(".nav"), toggle = $(".nav-toggle");
  toggle.addEventListener("click", function () {
    var open = nav.classList.toggle("open");
    toggle.setAttribute("aria-expanded", open ? "true" : "false");
  });
  $$(".nav-links a").forEach(function (a) {
    a.addEventListener("click", function () { nav.classList.remove("open"); toggle.setAttribute("aria-expanded", "false"); });
  });

  /* ---- the start lights: five reds on one by one, then out together, once ---- */
  var lights = $(".lights");
  if (lights && !still) {
    var bulbs = $$("span", lights);
    lights.hidden = false;
    bulbs.forEach(function (b, i) { setTimeout(function () { b.classList.add("on"); }, 300 + i * 190); });
    setTimeout(function () { bulbs.forEach(function (b) { b.classList.remove("on"); }); lights.classList.add("gone"); },
               300 + bulbs.length * 190 + 420);
  }

  /* ---- blocks that come in from their side ---- */
  if (!still) {
    $$(".reveal").forEach(function (el, i) {
      el.style.transitionDelay = (i % 3) * 80 + "ms";
      whenSeen(el, function () { el.classList.add("in"); });
    });
  }

  /* ---- the section titles: their words come up one after another ---- */
  if (!still) {
    $$(".section-title > span").forEach(function (span) {
      var words = span.textContent.trim().split(/\s+/), title = span.parentNode;
      span.textContent = "";
      words.forEach(function (w, i) {
        var outer = document.createElement("span"), inner = document.createElement("span");
        outer.className = "w";
        inner.textContent = w;
        inner.style.setProperty("--d", i * 70 + "ms");
        outer.appendChild(inner);
        span.appendChild(outer);
        if (i < words.length - 1) span.appendChild(document.createTextNode(" "));
      });
      title.classList.add("split");
      whenSeen(title, function () { title.classList.add("in"); });
    });
  }

  /* ---- the eyebrows decode like a timing screen: random characters that settle from left to right ---- */
  var glyphs = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  function decode(el, ms) {
    var text = el.textContent, t0 = null;
    function step(t) {
      if (t0 === null) t0 = t;
      var k = Math.min(1, (t - t0) / ms), fixed = Math.floor(k * text.length), out = "";
      for (var i = 0; i < text.length; i++) {
        var c = text.charAt(i);
        out += i < fixed || c === " " ? c : glyphs.charAt((Math.random() * glyphs.length) | 0);
      }
      el.textContent = out;
      if (k < 1) requestAnimationFrame(step); else el.textContent = text;
    }
    requestAnimationFrame(step);
  }
  if (!still) $$(".eyebrow").forEach(function (el) { whenSeen(el, function () { decode(el, 700); }); });

  /* ---- the pit board: the plates hung one by one, each figure rolling before it settles ---- */
  var board = $(".board");
  if (board && !still) {
    var plates = $$(".plates i:not(.sep)", board);
    board.classList.add("waiting");
    plates.forEach(function (p, i) { p.style.setProperty("--d", 120 + i * 85 + "ms"); });
    whenSeen(board, function () {
      board.classList.remove("waiting");
      board.classList.add("hung");
      plates.forEach(function (p, i) {
        var final = p.textContent, n = 0;
        if (!/[0-9]/.test(final)) return;
        setTimeout(function roll() {
          if (n++ < 7) { p.textContent = String((Math.random() * 10) | 0); setTimeout(roll, 45); }
          else p.textContent = final;
        }, 120 + i * 85);
      });
    }, "0px 0px -18% 0px");
  }

  /* ---- the gauge's race: the lap counts up like a timing screen, the bar fills ---- */
  if (!still) {
    $$(".lap b[data-stat]").forEach(function (el) {
      var target = parseInt(el.textContent, 10);
      if (!target) return;
      el.textContent = "0";
      whenSeen(el, function () {
        var t0 = null;
        function step(t) {
          if (t0 === null) t0 = t;
          var k = Math.min(1, (t - t0) / 1600);
          el.textContent = String(Math.round(target * (1 - Math.pow(1 - k, 3))));
          if (k < 1) requestAnimationFrame(step);
        }
        requestAnimationFrame(step);
      });
    });
    var fill = $(".bar-fill"), paint = $(".bar-paint"), rcar = $(".race-car");
    if (fill && paint && rcar) {
      paint.style.transform = "scaleX(0)";
      rcar.style.translate = -fill.offsetWidth + "px 0";
      whenSeen(fill, function () {
        requestAnimationFrame(function () { paint.style.transform = ""; rcar.style.translate = ""; });
      });
    }
  }

  /* ---- the screenshots' gallery: a carousel; pinned and sliding sideways with the page on a wide screen ---- */
  var gallery = $(".gallery"), track = $(".carousel-track"), dots = $(".carousel-dots");
  var slides = track ? $$(".slide", track) : [];
  var current = 0, pinned = false, pinTop = 0, travel = 0, count = null, pace = 0.6;
  function mark(i) {
    current = i;
    Array.prototype.forEach.call(dots.children, function (d, k) { d.setAttribute("aria-selected", k === i ? "true" : "false"); });
    if (count) count.innerHTML = "<b>" + ("0" + (i + 1)).slice(-2) + "</b> / " + ("0" + slides.length).slice(-2);
  }
  function show(i) {
    current = (i + slides.length) % slides.length;
    var s = slides[current];
    if (pinned) {
      var k = (s.offsetLeft + s.offsetWidth / 2 - window.innerWidth / 2) / travel;
      window.scrollTo({ top: pinTop + Math.max(0, Math.min(1, k)) * travel * pace, behavior: "smooth" });
    } else {
      track.scrollTo({ left: s.offsetLeft - parseFloat(getComputedStyle(track).paddingLeft), behavior: still ? "instant" : "smooth" });
    }
    mark(current);
  }
  if (slides.length) {
    slides.forEach(function (s, i) {
      var d = document.createElement("button");
      d.type = "button";
      d.setAttribute("role", "tab");
      d.setAttribute("aria-label", "Screenshot " + (i + 1) + ": " + $("figcaption", s).textContent);
      d.addEventListener("click", function () { show(i); });
      dots.appendChild(d);
    });
    count = document.createElement("p");
    count.className = "gallery-count";
    count.setAttribute("aria-hidden", "true");
    $(".carousel-nav").appendChild(count);
    mark(0);
    $$(".carousel-btn").forEach(function (b) {
      b.addEventListener("click", function () { show(current + parseInt(b.getAttribute("data-dir"), 10)); });
    });
    track.addEventListener("keydown", function (e) {
      if (e.key === "ArrowRight") { e.preventDefault(); show(current + 1); }
      if (e.key === "ArrowLeft") { e.preventDefault(); show(current - 1); }
    });
    /* pinned, the row is moved by the page: a screenshot reached with the Tab key brings the page to it */
    var stage = $(".gallery-stage");
    stage.addEventListener("scroll", function () { if (pinned) stage.scrollLeft = 0; });
    track.addEventListener("focusin", function (e) {
      if (!pinned) return;
      stage.scrollLeft = 0;
      track.scrollLeft = 0;
      var s = e.target.closest(".slide"), i = slides.indexOf(s);
      if (i >= 0 && i !== current) show(i);
    });
    track.addEventListener("scroll", function () {
      if (pinned) { track.scrollLeft = 0; return; }
      var best = 0, gap = Infinity, left = track.scrollLeft + parseFloat(getComputedStyle(track).paddingLeft);
      slides.forEach(function (s, i) { var g = Math.abs(s.offsetLeft - left); if (g < gap) { gap = g; best = i; } });
      mark(best);
    }, { passive: true });
  }
  var pin = $(".gallery-pin");
  function layoutGallery() {
    var want = !still && window.innerWidth >= 1000 && window.innerHeight >= 560 && slides.length > 1;
    gallery.classList.toggle("pinned", want);
    pinned = want;
    if (!want) { pin.style.height = ""; track.style.removeProperty("--gx"); return; }
    travel = Math.max(0, track.scrollWidth - window.innerWidth);
    pin.style.height = window.innerHeight + travel * pace + "px";
    pinTop = pin.getBoundingClientRect().top + window.scrollY;
  }

  /* ---- the large view of a screenshot ---- */
  var box = $(".lightbox");
  if (box && typeof box.showModal === "function" && slides.length) {
    var big = $("img", box), cap = $("figcaption", box), at = 0;
    var open = function (i) {
      at = (i + slides.length) % slides.length;
      var s = slides[at];
      big.src = $("a", s).getAttribute("href");
      big.alt = $("img", s).alt;
      cap.textContent = $("figcaption", s).textContent;
    };
    slides.forEach(function (s, i) {
      $("a", s).addEventListener("click", function (e) { e.preventDefault(); open(i); box.showModal(); });
    });
    $(".prev", box).addEventListener("click", function () { open(at - 1); });
    $(".next", box).addEventListener("click", function () { open(at + 1); });
    $(".lightbox-close", box).addEventListener("click", function () { box.close(); });
    box.addEventListener("click", function (e) { if (e.target === box) box.close(); });
    box.addEventListener("keydown", function (e) {
      if (e.key === "ArrowRight") open(at + 1);
      if (e.key === "ArrowLeft") open(at - 1);
    });
    var x0 = null;
    box.addEventListener("touchstart", function (e) { x0 = e.touches[0].clientX; }, { passive: true });
    box.addEventListener("touchend", function (e) {
      if (x0 === null) return;
      var dx = e.changedTouches[0].clientX - x0;
      if (Math.abs(dx) > 50) open(at + (dx < 0 ? 1 : -1));
      x0 = null;
    });
  }

  /* ---- the features' pictures lean toward the pointer, a light following it; the docs' cards keep the light ---- */
  if (finePointer && !still) {
    $$(".feature-media").forEach(function (fig) {
      var pan = $(".pan", fig);
      fig.addEventListener("pointermove", function (e) {
        var r = fig.getBoundingClientRect(), x = (e.clientX - r.left) / r.width, y = (e.clientY - r.top) / r.height;
        pan.classList.add("live");
        pan.style.setProperty("--pnx", ((x - 0.5) * 2.4).toFixed(2) + "%");
        pan.style.setProperty("--pny", ((y - 0.5) * 2.4).toFixed(2) + "%");
        pan.style.setProperty("--pns", "1.05");
        pan.style.setProperty("--mx", (x * 100).toFixed(1) + "%");
        pan.style.setProperty("--my", (y * 100).toFixed(1) + "%");
        pan.style.setProperty("--glow", "1");
      });
      fig.addEventListener("pointerleave", function () {
        pan.classList.remove("live");
        ["--pnx", "--pny", "--pns", "--glow"].forEach(function (k) { pan.style.removeProperty(k); });
      });
    });
    $$(".doc").forEach(function (card) {
      card.addEventListener("pointermove", function (e) {
        var r = card.getBoundingClientRect();
        card.style.setProperty("--mx", e.clientX - r.left + "px");
        card.style.setProperty("--my", e.clientY - r.top + "px");
      });
    });
    /* the first screen's buttons are drawn a little toward the pointer */
    $$(".hero-cta .btn").forEach(function (b) {
      b.addEventListener("pointermove", function (e) {
        var r = b.getBoundingClientRect();
        b.classList.remove("magnet-out");
        b.style.setProperty("--bx", (e.clientX - r.left - r.width / 2) * 0.18 + "px");
        b.style.setProperty("--by", (e.clientY - r.top - r.height / 2) * 0.3 + "px");
      });
      b.addEventListener("pointerleave", function () {
        b.classList.add("magnet-out");
        b.style.removeProperty("--bx");
        b.style.removeProperty("--by");
      });
    });
  }

  /* ---- the band of the port's features: it moves only with the page, sideways, a seamless loop ---- */
  var band = $(".band"), bandTrack = $(".band-track"), bandW = 0;
  if (band && !still) {
    var list = $(".band-list", band), copy = list.cloneNode(true);
    copy.setAttribute("aria-hidden", "true");
    copy.removeAttribute("aria-label");
    bandTrack.appendChild(copy);
  } else band = null;

  /* ---- the car that follows the reading: a Formula ISI seen from above, nose down, along the right edge ---- */
  var scar = document.createElement("div"), sline = document.createElement("div"), sc = document.createElement("img");
  scar.className = "scrollcar";
  scar.setAttribute("aria-hidden", "true");
  sline.className = "scrollcar-line";
  sc.className = "scrollcar-car";
  sc.src = "media/car-top.png";
  sc.alt = "";
  sc.draggable = false;
  scar.appendChild(sline);
  scar.appendChild(sc);
  document.body.appendChild(scar);
  var dragging = false, grab = 0;
  function room() { return Math.max(1, scar.clientHeight - sc.offsetHeight); }
  function span() { return Math.max(1, doc.scrollHeight - window.innerHeight); }
  function scrollToCar(clientY, offset) {
    var r = scar.getBoundingClientRect(), k = (clientY - r.top - offset) / room();
    window.scrollTo({ top: Math.max(0, Math.min(1, k)) * span(), behavior: "instant" });
  }
  sline.addEventListener("click", function (e) { scrollToCar(e.clientY, sc.offsetHeight / 2); });
  sc.addEventListener("pointerdown", function (e) {
    dragging = true;
    grab = e.clientY - sc.getBoundingClientRect().top;
    scar.classList.add("dragging");
    doc.classList.add("car-drag");
    sc.setPointerCapture(e.pointerId);
    e.preventDefault();
  });
  sc.addEventListener("pointermove", function (e) { if (dragging) scrollToCar(e.clientY, grab); });
  function drop() { dragging = false; scar.classList.remove("dragging"); doc.classList.remove("car-drag"); }
  sc.addEventListener("pointerup", drop);
  sc.addEventListener("pointercancel", drop);

  /* ---- one frame loop for what follows the scrolling: the parallax, the gallery, the band, the car.
     Everything is measured first, then written, so the page is laid out once a frame. ---- */
  var para = still ? [] : $$("[data-parallax]").map(function (el) {
    return { el: el, box: el.closest(".feature-media, .hero") || el, k: parseFloat(el.getAttribute("data-parallax")) || 0.1,
             clamp: el.tagName === "IMG" };
  });
  var ticking = false;
  function frame() {
    ticking = false;
    var y = window.scrollY, vh = window.innerHeight, w = window.innerWidth, writes = [];
    /* the pictures move a little slower than the page; a feature's picture never shows its edge */
    para.forEach(function (p) {
      var r = p.box.getBoundingClientRect();
      if (r.bottom < -200 || r.top > vh + 200) return;
      var v = (r.top + r.height / 2 - vh / 2) * -p.k;
      if (p.clamp) v = Math.max(-r.height * 0.085, Math.min(r.height * 0.085, v));
      writes.push([p.el, "--py", v.toFixed(1) + "px"]);
    });
    /* the gallery's row slides sideways while its stage is held on the screen */
    if (pinned) {
      pinTop = pin.getBoundingClientRect().top + y;
      var k = travel ? Math.max(0, Math.min(1, (y - pinTop) / (travel * pace))) : 0, gx = -k * travel, best = 0, gap = Infinity;
      writes.push([track, "--gx", gx.toFixed(1) + "px"]);
      slides.forEach(function (s, i) {
        var c = s.offsetLeft + s.offsetWidth / 2 + gx - w / 2, d = Math.min(1, Math.abs(c) / (w * 0.6));
        writes.push([s, "--fs", (1 - 0.07 * d).toFixed(3)]);
        writes.push([s, "--fo", (1 - 0.45 * d).toFixed(3)]);
        if (Math.abs(c) < gap) { gap = Math.abs(c); best = i; }
      });
      if (best !== current) mark(best);
    }
    /* the band: a little sideways for every pixel scrolled, looping on the width of one list */
    var bandX = null;
    if (band) {
      var br = band.getBoundingClientRect();
      if (br.bottom > -100 && br.top < vh + 100) {
        bandW = bandW || list.getBoundingClientRect().width;
        bandX = bandW ? -((y * 0.6) % bandW) : 0;
      }
    }
    var carY = Math.round(Math.min(1, y / span()) * room());
    writes.forEach(function (wr) { wr[0].style.setProperty(wr[1], wr[2]); });
    if (bandX !== null) bandTrack.style.transform = "translate3d(" + bandX.toFixed(1) + "px,0,0)";
    sc.style.transform = "translateY(" + carY + "px)";
  }
  function soon() { if (!ticking) { ticking = true; requestAnimationFrame(frame); } }
  window.addEventListener("scroll", soon, { passive: true });
  window.addEventListener("resize", function () { bandW = 0; if (gallery) layoutGallery(); soon(); });
  sc.addEventListener("load", soon);
  if (gallery) layoutGallery();
  window.addEventListener("load", function () { bandW = 0; if (gallery) layoutGallery(); soon(); });
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(function () { bandW = 0; if (gallery) layoutGallery(); soon(); });
  soon();

  /* ---- the menu bar turns solid once the page scrolls ---- */
  function navState() { nav.classList.toggle("scrolled", window.scrollY > 40); }
  window.addEventListener("scroll", navState, { passive: true });
  navState();

  /* ---- the trailer: shown once its link is written in data-youtube; YouTube is reached only on play ---- */
  var trailer = document.getElementById("trailer");
  var link = trailer ? (trailer.getAttribute("data-youtube") || "").trim() : "";
  var id = (link.match(/(?:youtu\.be\/|[?&]v=|\/embed\/|\/shorts\/|\/live\/)([A-Za-z0-9_-]{11})/) || [])[1] ||
           (/^[A-Za-z0-9_-]{11}$/.test(link) ? link : "");
  if (trailer && id) {
    trailer.hidden = false;
    var play = $(".trailer-play", trailer);
    play.addEventListener("click", function () {
      var f = document.createElement("iframe");
      f.src = "https://www.youtube-nocookie.com/embed/" + id + "?autoplay=1&rel=0";
      f.title = "Open-rFactor: the trailer";
      f.allow = "autoplay; encrypted-media; picture-in-picture; fullscreen";
      f.allowFullscreen = true;
      play.replaceWith(f);
    });
  }

  /* ---- support: shown once the author's Patreon page is written in data-patreon (a plain link) ---- */
  var support = document.getElementById("support");
  var patreon = support ? (support.getAttribute("data-patreon") || "").trim() : "";
  if (support && /^https:\/\/(www\.)?patreon\.com\/[A-Za-z0-9_.\-\/?=&]+$/.test(patreon)) {
    $$("[data-support]").forEach(function (el) { el.hidden = false; });
    support.hidden = false;
    $$("[data-patreon-link]").forEach(function (a) { a.href = patreon; a.rel = "noopener"; });
    supporters();
  }

  /* ---- the supporters' names: supporters.txt beside the page (one a line), shown only when it holds a name; the row
     rolls when it is longer than the page, unless the visitor asks for less motion ---- */
  function supporters() {
    var box = $("[data-supporters]"), list = box && $(".supporters-list", box), roll = box && $(".supporters-roll", box);
    if (!box || !window.fetch) return;
    fetch("supporters.txt", { cache: "no-cache" }).then(function (r) { return r.ok ? r.text() : ""; }).then(function (text) {
      var seen = {}, names = [];
      text.split(/\r?\n/).forEach(function (line) {
        var n = line.replace(/[\u0000-\u001f\u007f-\u009f]/g, "").trim().slice(0, 64);
        if (n && n.charAt(0) !== "#" && !seen[n.toLowerCase()]) { seen[n.toLowerCase()] = 1; names.push(n); }
      });
      if (!names.length) return;
      function add(n, copy) {
        var li = document.createElement("li");
        li.textContent = n;
        if (copy) li.setAttribute("aria-hidden", "true");
        list.appendChild(li);
      }
      names.forEach(function (n) { add(n, false); });
      box.hidden = false;
      list.style.flexWrap = "nowrap";
      var long = list.scrollWidth > roll.clientWidth;
      list.style.flexWrap = "";
      if (!still && long) {
        names.forEach(function (n) { add(n, true); });
        roll.classList.add("rolling");
        roll.style.setProperty("--roll-time", Math.max(20, names.length * 3) + "s");
      }
    }).catch(function () {});
  }

  /* ---- copy buttons of the commands ---- */
  $$(".code .copy").forEach(function (b) {
    b.addEventListener("click", function () {
      var code = $("code", b.parentNode), text = code.textContent;
      function done(ok) {
        b.textContent = ok ? "Copied" : "Select";
        setTimeout(function () { b.textContent = "Copy"; }, 1600);
      }
      if (navigator.clipboard && window.isSecureContext) {
        navigator.clipboard.writeText(text).then(function () { done(true); }, function () { done(false); });
      } else {
        var r = document.createRange();
        r.selectNodeContents(code);
        var sel = window.getSelection();
        sel.removeAllRanges();
        sel.addRange(r);
        done(false);
      }
    });
  });
})();
