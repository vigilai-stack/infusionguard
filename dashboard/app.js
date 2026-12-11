// Sangeeta Sinha | VigilAI Solutions LLC

// Live dashboard for the infusion pump monitor.
// Polls run/status.json every 300 ms and updates the page in place.

(function () {
  "use strict";

  var POLL_MS = 300;
  var HISTORY_MAX = 200; // about 60 seconds at 300 ms per poll
  var history = [];

  var ALARM_WORDS = {
    NONE: "None",
    RATE_HIGH: "Rate too high",
    DOSE_HIGH: "Dose too high",
    VOLUME_HIGH: "Volume too high",
    SENSOR_DROPOUT: "Sensor dropout",
    SENSOR_STUCK: "Sensor stuck",
    DEADLINE_MISSED: "Deadline missed",
    OCCLUSION_DOWNSTREAM: "Downstream occlusion",
    OCCLUSION_UPSTREAM: "Upstream occlusion",
    FREE_FLOW: "Free flow"
  };

  function el(id) {
    return document.getElementById(id);
  }

  function num(value, places) {
    if (value === null || value === undefined || isNaN(value)) return "—";
    return Number(value).toFixed(places);
  }

  function pct(value, max) {
    if (!max || max <= 0) return 0;
    var p = (value / max) * 100;
    if (p < 0) return 0;
    if (p > 100) return 100;
    return p;
  }

  function setText(id, text) {
    var node = el(id);
    if (node) node.textContent = text;
  }

  function setLight(id, onClass) {
    var node = el(id);
    if (!node) return;
    node.classList.remove("on-green", "on-red", "on-amber");
    if (onClass) node.classList.add(onClass);
  }

  // Guardian fairy shown beside the drip visual.
  // Teal watches while the pump runs normally, sky blue while it is
  // halted without an alarm, ruby red while an alarm is active.
  function setGuardian(state) {
    var img = el("guardian-img");
    var caption = el("guardian-caption");
    if (!img || !caption) return;
    var src = "fairies/fairy-teal.webp";
    var alt = "Teal fairy watching over the pump";
    var text = "Teal watches over the pump.";
    if (state === "alarm") {
      src = "fairies/fairy-ruby.webp";
      alt = "Ruby fairy on watch during an alarm";
      text = "Ruby is on watch. The pump has halted.";
    } else if (state === "halted") {
      src = "fairies/fairy-blue.webp";
      alt = "Sky blue fairy watching the halted pump";
      text = "Sky blue watches the halted pump.";
    }
    if (img.getAttribute("src") !== src) img.setAttribute("src", src);
    img.setAttribute("alt", alt);
    caption.textContent = text;
  }

  function setDrip(rate) {
    var droplet = el("droplet");
    if (!droplet) return;
    if (!rate || rate <= 0) {
      droplet.classList.add("paused");
      return;
    }
    droplet.classList.remove("paused");
    // Faster rate, shorter fall time. 12 mL per hour gives about 1 second.
    var ms = 12000 / rate;
    if (ms < 350) ms = 350;
    if (ms > 4000) ms = 4000;
    droplet.style.setProperty("--drip-ms", Math.round(ms) + "ms");
  }

  function setChamberFill(volume, maxVolume) {
    var fill = el("chamber-fill");
    if (!fill) return;
    var p = pct(volume, maxVolume);
    // Chamber inner area runs from y=88 to y=178 in the SVG viewBox.
    var height = (90 * p) / 100;
    fill.setAttribute("y", String(178 - height));
    fill.setAttribute("height", String(height));
  }

  function drawGraph() {
    var canvas = el("rate-graph");
    if (!canvas) return;
    var ctx = canvas.getContext("2d");
    if (!ctx) return;
    var width = canvas.width;
    var height = canvas.height;
    ctx.clearRect(0, 0, width, height);

    var maxValue = 0;
    var i;
    for (i = 0; i < history.length; i++) {
      if (history[i].rate > maxValue) maxValue = history[i].rate;
      if (history[i].max > maxValue) maxValue = history[i].max;
      if (history[i].set > maxValue) maxValue = history[i].set;
    }
    if (maxValue <= 0) maxValue = 1;
    maxValue = maxValue * 1.15;

    function yFor(value) {
      return height - 14 - (value / maxValue) * (height - 28);
    }
    function xFor(index) {
      if (history.length <= 1) return 8;
      return 8 + (index / (HISTORY_MAX - 1)) * (width - 16);
    }

    // Grid lines and labels.
    ctx.strokeStyle = "#d5e8ec";
    ctx.fillStyle = "#4a6b72";
    ctx.font = "11px system-ui, sans-serif";
    ctx.lineWidth = 1;
    for (i = 0; i <= 4; i++) {
      var gy = 14 + (i * (height - 28)) / 4;
      ctx.beginPath();
      ctx.moveTo(8, gy);
      ctx.lineTo(width - 8, gy);
      ctx.stroke();
      var label = num(maxValue * (1 - i / 4) / 1.15, 0);
      ctx.fillText(label, 10, gy - 3);
    }

    // Set rate as a dashed line.
    if (history.length > 0) {
      ctx.strokeStyle = "#7a9aa1";
      ctx.setLineDash([5, 4]);
      ctx.beginPath();
      var setY = yFor(history[history.length - 1].set);
      ctx.moveTo(8, setY);
      ctx.lineTo(width - 8, setY);
      ctx.stroke();
      ctx.setLineDash([]);
    }

    // Max rate as a faint red line.
    if (history.length > 0) {
      ctx.strokeStyle = "#e0a49e";
      ctx.setLineDash([3, 4]);
      ctx.beginPath();
      var maxY = yFor(history[history.length - 1].max);
      ctx.moveTo(8, maxY);
      ctx.lineTo(width - 8, maxY);
      ctx.stroke();
      ctx.setLineDash([]);
    }

    // Live rate line.
    if (history.length > 1) {
      ctx.strokeStyle = "#0f6f7d";
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(xFor(0), yFor(history[0].rate));
      for (i = 1; i < history.length; i++) {
        ctx.lineTo(xFor(i), yFor(history[i].rate));
      }
      ctx.stroke();
      ctx.lineWidth = 1;
    }
  }

  function renderAudit(audit) {
    var list = el("audit-list");
    if (!list) return;
    list.textContent = "";
    if (!audit || audit.length === 0) {
      var empty = document.createElement("li");
      empty.className = "audit-empty";
      empty.textContent = "No log entries yet.";
      list.appendChild(empty);
      return;
    }
    // Entries arrive newest last, so show the newest first.
    for (var i = audit.length - 1; i >= 0; i--) {
      var entry = audit[i];
      var item = document.createElement("li");
      var event = document.createElement("span");
      event.className = "audit-event";
      event.textContent = entry.event || "";
      var detail = document.createElement("span");
      detail.textContent = " " + (entry.detail || "");
      var time = document.createElement("span");
      time.className = "audit-time";
      time.textContent = "  (#" + (entry.seq || 0) + ", " + (entry.when_us || 0) + " us)";
      item.appendChild(event);
      item.appendChild(detail);
      item.appendChild(time);
      list.appendChild(item);
    }
  }

  function update(data) {
    var alarm = data.alarm || "NONE";
    var hasAlarm = alarm !== "NONE";
    var running = !!data.running;

    setText("rate", num(data.rate_ml_per_h, 1));
    setText("set-rate", num(data.set_rate_ml_per_h, 1));
    setText("max-rate", num(data.max_rate_ml_per_h, 1));
    setText("volume", num(data.delivered_volume_ml, 2));
    setText("max-volume", num(data.max_volume_ml, 1));
    setText("dose", num(data.delivered_dose_mg, 1));
    setText("max-dose", num(data.max_dose_mg, 1));
    setText("pump-state", running ? "Running" : "Halted");
    setText("sensor-state", data.sensor_ok ? "OK" : "Not OK");
    setText("alarm-state", ALARM_WORDS[alarm] || alarm);
    setText("latency", num(data.last_latency_us, 1));
    setText("checks", String(data.checks_run || 0));
    setText("missed", String(data.missed_deadlines || 0));
    setText("tick", String(data.tick || 0));

    // Wall monitor in the room scene shows the same live rate and state.
    var wallRate = el("wall-rate");
    if (wallRate) wallRate.textContent = num(data.rate_ml_per_h, 1) + " mL/h";
    var wallState = el("wall-state");
    if (wallState) {
      wallState.textContent = hasAlarm ? (ALARM_WORDS[alarm] || alarm) : (running ? "Running" : "Halted");
    }

    // Guardians in the room scene: Teal and Lavender always watch over
    // the patient. Ruby joins them by the pump while an alarm is active,
    // and sky blue joins while the pump is halted without an alarm.
    var sceneRuby = el("scene-ruby");
    if (sceneRuby) sceneRuby.hidden = !hasAlarm;
    var sceneBlue = el("scene-blue");
    if (sceneBlue) sceneBlue.hidden = hasAlarm || running;

    var volumeBar = el("volume-bar");
    if (volumeBar) {
      volumeBar.style.width = pct(data.delivered_volume_ml, data.max_volume_ml) + "%";
      volumeBar.classList.toggle("over", data.delivered_volume_ml > data.max_volume_ml);
    }
    var doseBar = el("dose-bar");
    if (doseBar) {
      doseBar.style.width = pct(data.delivered_dose_mg, data.max_dose_mg) + "%";
      doseBar.classList.toggle("over", data.delivered_dose_mg > data.max_dose_mg);
    }

    // Status lights: green while running, red while halted,
    // amber while an alarm is active.
    setLight("light-running", running ? "on-green" : null);
    setLight("light-halted", running ? null : "on-red");
    setLight("light-alarm", hasAlarm ? "on-amber" : null);

    // Alarm banner: shows the alarm and the halt at once, with latency.
    var banner = el("alarm-banner");
    if (banner) {
      banner.hidden = !hasAlarm;
      if (hasAlarm) {
        setText("alarm-name", ALARM_WORDS[alarm] || alarm);
        setText("alarm-latency", num(data.last_latency_us, 1));
        var faultRow = el("alarm-fault");
        if (faultRow) {
          var fault = data.fault || "NONE";
          faultRow.hidden = fault === "NONE";
          setText("fault-name", fault);
        }
      }
    }

    if (hasAlarm) setGuardian("alarm");
    else if (!running) setGuardian("halted");
    else setGuardian("normal");

    setDrip(running ? data.rate_ml_per_h : 0);
    setChamberFill(data.delivered_volume_ml, data.max_volume_ml);

    history.push({
      rate: Number(data.rate_ml_per_h) || 0,
      set: Number(data.set_rate_ml_per_h) || 0,
      max: Number(data.max_rate_ml_per_h) || 0
    });
    while (history.length > HISTORY_MAX) history.shift();
    drawGraph();

    renderAudit(data.audit);

    var note = el("connection-note");
    if (note) note.hidden = true;
  }

  function poll() {
    fetch("/run/status.json", { cache: "no-store" })
      .then(function (response) {
        if (!response.ok) throw new Error("status " + response.status);
        return response.json();
      })
      .then(function (data) {
        update(data);
      })
      .catch(function () {
        var note = el("connection-note");
        if (note) note.hidden = false;
      });
  }

  drawGraph();
  poll();
  setInterval(poll, POLL_MS);
})();
