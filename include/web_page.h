#pragma once

#include <Arduino.h>

const char CONTROL_PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Xmas Lights</title>
  <style>
    :root{color-scheme:dark;--red:#d62828;--green:#1b8a5a;--gold:#fcbf49;--ink:#fff8e7}
    *{box-sizing:border-box}body{margin:0;min-height:100vh;font:16px system-ui,sans-serif;color:var(--ink);background:radial-gradient(circle at top,#234b38,#081811 65%);padding:24px}
    main{max-width:620px;margin:auto}.hero{text-align:center;margin:16px 0 28px}.hero h1{font-size:clamp(2rem,8vw,4rem);margin:0}.hero p{opacity:.8}
    .card{background:#102b21e8;border:1px solid #ffffff22;border-radius:18px;padding:20px;margin:16px 0;box-shadow:0 16px 40px #0005}
    h2{font-size:1.05rem;margin:0 0 16px;color:var(--gold)}label{display:block;margin:14px 0 6px}select,input,button{width:100%;font:inherit;border-radius:10px;border:1px solid #ffffff33;padding:11px;color:var(--ink);background:#071b14}
    input[type=range]{padding:5px;accent-color:var(--red)}button{margin-top:18px;background:linear-gradient(135deg,var(--red),#9b1515);border:0;font-weight:700;cursor:pointer}.secondary{background:var(--green)}
    .row{display:grid;grid-template-columns:1fr 80px;gap:12px;align-items:center}.status{display:flex;gap:8px;align-items:center}.dot{width:10px;height:10px;border-radius:50%;background:#888}.online{background:#5ee38f;box-shadow:0 0 10px #5ee38f}
    small{opacity:.72}.toast{position:fixed;left:50%;bottom:24px;transform:translateX(-50%);background:#fff;color:#111;padding:10px 18px;border-radius:99px;opacity:0;transition:.2s;pointer-events:none}.toast.show{opacity:1}
  </style>
</head>
<body><main>
  <section class="hero"><div style="font-size:2.5rem">🎅 🎄</div><h1>Xmas Lights</h1><p>Three-panel animation controller</p></section>
  <section class="card">
    <h2>Display</h2>
    <form id="displayForm">
      <label for="animation">Animation</label>
      <select id="animation" name="animation">
        <option value="auto">Automatic show</option><option value="tree">Illuminated tree</option><option value="santa">Walking Santa</option><option value="sleigh">Santa's sleigh</option><option value="greeting">Merry Christmas sign</option><option value="flight">Santa reindeer flight</option>
      </select>
      <label for="brightness">LED intensity</label><div class="row"><input id="brightness" name="brightness" type="range" min="1" max="255"><output id="brightnessValue"></output></div>
      <label for="speed">Speed</label><div class="row"><input id="speed" name="speed" type="range" min="1" max="100"><output id="speedValue"></output></div>
      <button type="submit">Apply animation</button>
    </form>
  </section>
  <section class="card">
    <h2>Daily schedule</h2>
    <form id="scheduleForm">
      <label><input id="scheduleEnabled" name="enabled" value="1" type="checkbox" style="width:auto"> Enable automatic on/off</label>
      <label for="onTime">Turn LEDs on</label><input id="onTime" name="on_time" type="time" required>
      <label for="offTime">Turn LEDs off</label><input id="offTime" name="off_time" type="time" required>
      <button class="secondary" type="submit">Save schedule</button>
    </form>
    <p><small id="deviceTime">Device time: synchronizing…</small></p>
  </section>
  <section class="card">
    <h2>Network</h2><div class="status"><span id="dot" class="dot"></span><span id="networkStatus">Loading…</span></div><p><small id="addresses"></small></p>
    <form id="wifiForm"><label for="ssid">Wi-Fi name</label><input id="ssid" name="ssid" maxlength="32" autocomplete="username" required><label for="password">Wi-Fi password</label><input id="password" name="password" type="password" maxlength="63" autocomplete="current-password"><button class="secondary" type="submit">Save Wi-Fi and restart</button></form>
    <p><small>Station mode: this controller joins your existing Wi-Fi network and does not create an access point.</small></p>
  </section>
</main><div id="toast" class="toast"></div>
<script>
const $=id=>document.getElementById(id), toast=message=>{const el=$('toast');el.textContent=message;el.classList.add('show');setTimeout(()=>el.classList.remove('show'),2200)};
function bindRange(id){const el=$(id),out=$(id+'Value');const update=()=>out.value=el.value;el.addEventListener('input',update);update()}
async function load(){try{const s=await fetch('/api/status').then(r=>r.json());$('animation').value=s.animation;$('brightness').max=s.max_intensity;$('brightness').value=s.brightness;$('speed').value=s.speed;$('scheduleEnabled').checked=s.schedule.enabled;$('onTime').value=s.schedule.on_time;$('offTime').value=s.schedule.off_time;$('deviceTime').textContent='Device time: '+s.local_time;$('ssid').value=s.ssid||'';$('networkStatus').textContent=s.connected?'Connected to '+s.ssid:'Wi-Fi station disconnected';$('dot').classList.toggle('online',s.connected);$('addresses').textContent=s.connected?'Device: '+s.ip+' · http://'+s.hostname+'.local':'Check credentials and the serial monitor';bindRange('brightness');bindRange('speed')}catch(e){toast('Could not read device status')}}
$('displayForm').addEventListener('submit',async e=>{e.preventDefault();const r=await fetch('/api/settings',{method:'POST',body:new URLSearchParams(new FormData(e.target))});toast(r.ok?'Animation updated':'Update failed')});
$('scheduleForm').addEventListener('submit',async e=>{e.preventDefault();const r=await fetch('/api/schedule',{method:'POST',body:new URLSearchParams(new FormData(e.target))});toast(r.ok?'Schedule saved':'Could not save schedule')});
$('wifiForm').addEventListener('submit',async e=>{e.preventDefault();if(!confirm('The controller will restart and connect to this network. Continue?'))return;const r=await fetch('/api/wifi',{method:'POST',body:new URLSearchParams(new FormData(e.target))});toast(r.ok?'Saved — restarting…':'Could not save Wi-Fi')});
load();
</script></body></html>
)HTML";

