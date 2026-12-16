#ifndef __WEB_UI_HTML_H__
#define __WEB_UI_HTML_H__

#include <pgmspace.h>

const char kWebUiHtml[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Wiener Linien Monitor</title>
<style>
:root{--bg:#0d1016;--card:#171c26;--border:#262e3d;--fg:#e8edf5;--muted:#93a0b4;--accent:#f5b800;--ok:#34c759;--err:#ff5c5c;--btn:#232b3a}
*{box-sizing:border-box}
body{margin:0;padding:16px;background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,-apple-system,sans-serif}
.wrap{max-width:860px;margin:0 auto;display:grid;gap:14px}
header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px}
h1{margin:0;font-size:1.25rem;color:var(--accent)}
h2{margin:0 0 10px;font-size:1rem;color:var(--fg);display:flex;justify-content:space-between;align-items:center}
.card{background:var(--card);border:1px solid var(--border);border-radius:10px;padding:14px}
.meta{display:flex;flex-wrap:wrap;gap:10px;color:var(--muted);font-size:.82rem}
.badge{padding:2px 8px;border-radius:999px;background:var(--btn);color:var(--fg);font-size:.78rem}
.badge.ok{color:var(--ok)}.badge.warn{color:var(--accent)}
.row{display:flex;flex-wrap:wrap;gap:10px;align-items:center}
.grid2{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:10px}
label{display:block;font-size:.8rem;color:var(--muted);margin-bottom:4px}
input[type=text],input[type=number],input[type=password],input[type=time],select{
  width:100%;padding:7px 9px;border-radius:6px;border:1px solid var(--border);
  background:#0f131b;color:var(--fg);font:inherit
}
button{
  padding:7px 12px;border:1px solid var(--border);border-radius:6px;
  background:var(--btn);color:var(--fg);font:inherit;cursor:pointer
}
button.primary{background:var(--accent);color:#111;border-color:var(--accent);font-weight:600}
button.danger{border-color:#7a2e2e;color:#ffb4b4}
button:disabled{opacity:.5;cursor:not-allowed}
.dep-item{border-top:1px solid var(--border);padding:8px 0;display:flex;justify-content:space-between;gap:12px;align-items:baseline}
.dep-item:first-child{border-top:none;padding-top:0}
.line-tag{display:inline-block;min-width:40px;text-align:center;padding:2px 6px;border-radius:4px;background:var(--accent);color:#111;font-weight:700;margin-right:8px}
.cd{font-weight:700;color:var(--accent);white-space:nowrap}
.msg{font-size:.82rem;margin-top:6px;min-height:1.1em}
.msg.ok{color:var(--ok)}.msg.err{color:var(--err)}.msg.muted{color:var(--muted)}
.night-grid{display:grid;gap:6px;margin-top:8px}
.night-row{display:grid;grid-template-columns:46px 1fr 18px 1fr auto;gap:6px;align-items:center}
.inline-group{display:flex;gap:6px;align-items:center}
.inline-group input,.inline-group select{flex:1}
progress{width:100%;height:10px;accent-color:var(--accent)}
a{color:var(--accent)}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <h1>Wiener Linien &amp; ÖBB Monitor</h1>
      <div class="meta" id="sys_meta">Loading status...</div>
    </div>
    <div class="row">
      <span class="badge" id="eco_badge">ECO: -</span>
      <button type="button" onclick="loadStatus(true)">Refresh</button>
    </div>
  </header>

  <section class="card">
    <h2>Live Departures <span class="badge" id="time_badge">Time: -</span></h2>
    <div id="departures" class="msg muted">Loading...</div>
  </section>

  <section class="card">
    <h2>Display &amp; Power Controls</h2>
    <div class="grid2">
      <div>
        <label>Brightness: <strong id="br_val">100</strong>%</label>
        <div class="inline-group">
          <input type="range" id="br_slider" min="5" max="100" step="5" oninput="br_val.textContent=this.value" onchange="ctrl({brightness:Number(this.value)})">
        </div>
        <div class="row" style="margin-top:6px">
          <button type="button" onclick="setBr(25)">25%</button>
          <button type="button" onclick="setBr(50)">50%</button>
          <button type="button" onclick="setBr(75)">75%</button>
          <button type="button" onclick="setBr(100)">100%</button>
        </div>
      </div>
      <div>
        <label>Rows on Screen</label>
        <div class="row">
          <button type="button" onclick="ctrl({lines_count:1})">1 Row</button>
          <button type="button" onclick="ctrl({lines_count:2})">2 Rows</button>
          <button type="button" onclick="ctrl({lines_count:3})">3 Rows</button>
          <button type="button" onclick="ctrl({refresh:true})">Fetch WL Now</button>
        </div>
        <label style="margin-top:10px">ECO Override (applies immediately)</label>
        <div class="row">
          <button type="button" class="primary" onclick="ctrl({eco:'off'})">Wake (120s)</button>
          <button type="button" onclick="ctrl({eco:'light'})">Light</button>
          <button type="button" onclick="ctrl({eco:'medium'})">Medium</button>
          <button type="button" onclick="ctrl({eco:'heavy'})">Heavy</button>
        </div>
        <div class="msg muted">Changes the current ECO mode now. Does not change the Sleep or Present ECO Levels. Light/Medium/Heavy are manual overrides remembered across reboots and pause automation until Wake. Wake keeps the monitor awake for 120 seconds, then automatic night/presence control resumes.</div>
      </div>
    </div>
    <div id="ctrl_msg" class="msg"></div>
  </section>

  <form class="card" onsubmit="saveConfig(event)">
    <h2>Stops &amp; Filters</h2>
    <div class="grid2">
      <div>
        <label>Wiener Linien RBLs (<a href="https://till.mabe.at/rbl/" target="_blank">RBL search</a>)</label>
        <input type="text" id="rbl" placeholder="e.g. 701,701,411">
      </div>
      <div>
        <label>RBL Line Filter (optional)</label>
        <input type="text" id="filter_rbl" placeholder="e.g. D,2,U2Z,43">
      </div>
      <div>
        <label>ÖBB EVA (<a href="https://www.michaeldittrich.de/ibnr/online.php" target="_blank">EVA search</a>)</label>
        <input type="text" id="eva" placeholder="e.g. 810027">
      </div>
      <div>
        <label>EVA Line Filter (optional)</label>
        <input type="text" id="filter_eva" placeholder="e.g. S45,S3">
      </div>
      <div>
        <label>Default Rows</label>
        <select id="lines_count">
          <option value="1">1 Row</option>
          <option value="2">2 Rows</option>
          <option value="3">3 Rows</option>
        </select>
      </div>
      <div>
        <label>Sleep ECO Level (night or absent)</label>
        <select id="power_mode">
          <option value="0">0 - Disabled (always active)</option>
          <option value="1">1 - Light (display off, 80 MHz; ÖBB stays connected)</option>
          <option value="2">2 - Medium (Light + ÖBB WebSocket off)</option>
          <option value="3">3 - Heavy (Medium + Wi-Fi off; web UI asleep)</option>
        </select>
        <div class="msg muted">Sleep level used inside night hours or when presence is off/absent. Also used by the physical ECO button. Does not affect an active manual override.</div>
      </div>
      <div>
        <label>Present ECO Level (outside night, presence on)</label>
        <select id="present_mode">
          <option value="0">0 - Awake (display on)</option>
          <option value="1">1 - Light (display off, 80 MHz; ÖBB stays connected)</option>
          <option value="2">2 - Medium (Light + ÖBB WebSocket off)</option>
          <option value="3">3 - Heavy (Medium + Wi-Fi off; web UI asleep)</option>
        </select>
        <div class="msg muted">Used only when presence polling reports on outside night hours. 0 leaves the monitor awake. Night hours always use the Sleep ECO Level.</div>
      </div>
    </div>

    <h2 style="margin-top:16px">Night Hours &amp; Presence Polling</h2>
    <div class="msg muted" style="margin-bottom:10px">Automatic ECO uses the Sleep ECO Level above, and the Present ECO Level when presence is on outside night hours. Configure night hours, presence polling, or both. Night windows use the timezone below.</div>
    <div class="grid2">
      <div>
        <label>Timezone Preset</label>
        <select id="tz_preset" onchange="if(this.value) tz.value=this.value">
          <option value="">Custom...</option>
          <option value="CET-1CEST,M3.5.0,M10.5.0/3">Europe/Vienna (CET/CEST)</option>
          <option value="UTC0">UTC (UTC0)</option>
        </select>
      </div>
      <div>
        <label>POSIX Timezone</label>
        <div class="inline-group">
          <input type="text" id="tz" placeholder="CET-1CEST,M3.5.0,M10.5.0/3">
          <button type="button" id="tz_btn" onclick="checkTz()">Check</button>
        </div>
        <div id="tz_msg" class="msg"></div>
      </div>
    </div>

    <div style="margin-top:8px">
      <div class="row" style="justify-content:space-between">
        <label style="margin:0">ECO Night Hours (supports midnight spill-over)</label>
        <button type="button" onclick="copyMonWeekdays()">Copy Mon to Tue-Fri</button>
      </div>
      <div class="night-grid" id="night_grid"></div>
      <div class="msg muted">Night hours only: enters ECO at each window start and wakes when the window ends. Windows may cross midnight (e.g. 23:00-06:00).</div>
    </div>

    <div class="grid2" style="margin-top:12px">
      <div>
        <label>Presence Polling URL</label>
        <div class="inline-group">
          <input type="text" id="poll_url" placeholder="http://homeassistant.local:8123/api/states/...">
          <button type="button" id="poll_btn" onclick="checkPoll()">Check</button>
        </div>
        <div id="poll_msg" class="msg"></div>
        <div class="msg muted">Response must be plain on/off or Home Assistant JSON with a state field. Poll errors and unknown states leave the current mode unchanged.</div>
      </div>
      <div>
        <label>Poll Interval (seconds; 0 = off)</label>
        <input type="number" id="poll_interval" min="0" max="86400">
        <div class="msg muted">Presence polling: state off -> Sleep ECO Level, state on -> Present ECO Level, checked at this interval (minimum 10s).</div>
      </div>
      <div>
        <label>Bearer Token (<span id="tok_state">not set</span>)</label>
        <input type="password" id="poll_token" autocomplete="off" placeholder="Leave blank to keep existing">
      </div>
      <div class="row" style="align-items:flex-end;padding-bottom:6px">
        <label style="display:flex;gap:6px;align-items:center;margin:0;cursor:pointer">
          <input type="checkbox" id="clear_poll_token"> Clear saved token
        </label>
      </div>
    </div>

    <div class="msg muted" style="margin-top:10px">
      <b>How the modes combine:</b><br>
      • Night hours only: Sleep level during the window, awake outside (Present level is not used).<br>
      • Presence only: presence on -> Present level; presence off -> Sleep level.<br>
      • Both: inside the night window -> Sleep level (presence is not polled); outside -> presence on Present level / off Sleep level.<br>
      • Neither: automatic ECO is disabled; use the override buttons.
    </div>

    <div class="row" style="margin-top:14px;justify-content:space-between">
      <div id="cfg_msg" class="msg" style="margin:0"></div>
      <button type="submit" class="primary" id="save_btn">Save &amp; Apply</button>
    </div>
  </form>

  <section class="card">
    <h2>Firmware OTA &amp; System</h2>
    <div class="row">
      <input type="file" id="ota_file" accept=".bin" style="flex:1">
      <button type="button" class="primary" id="ota_btn" onclick="uploadOta()">Upload &amp; Flash</button>
      <button type="button" class="danger" onclick="if(confirm('Reboot device?')) ctrl({reboot:true})">Reboot</button>
    </div>
    <progress id="ota_prog" value="0" max="100" style="display:none;margin-top:8px"></progress>
    <div id="ota_msg" class="msg"></div>
  </section>
</div>

<script>
const DAYS=[[1,'Mon'],[2,'Tue'],[3,'Wed'],[4,'Thu'],[5,'Fri'],[6,'Sat'],[0,'Sun']];
const $=id=>document.getElementById(id);
const ECO_STATES=['Active','ECO (Manual)','ECO (Auto)'];
const ECO_MODES=['Off','Light','Medium','Heavy'];

function buildNightGrid(){
  const g=$('night_grid');
  g.innerHTML=DAYS.map(([w,lbl])=>
    `<div class="night-row">
      <span>${lbl}</span>
      <input type="time" id="ns_${w}">
      <span style="text-align:center">-</span>
      <input type="time" id="ne_${w}">
      <button type="button" onclick="clrDay(${w})">Clear</button>
    </div>`
  ).join('');
}
function clrDay(w){$('ns_'+w).value='';$('ne_'+w).value='';}
function copyMonWeekdays(){
  const s=$('ns_1').value,e=$('ne_1').value;
  [2,3,4,5].forEach(w=>{$('ns_'+w).value=s;$('ne_'+w).value=e;});
}
function setBr(v){$('br_slider').value=v;$('br_val').textContent=v;ctrl({brightness:v});}
function setMsg(id,txt,cls){const el=$(id);el.className='msg '+(cls||'');el.textContent=txt||'';}

async function api(url,opt){
  const r=await fetch(url,opt);
  const data=await r.json().catch(()=>({ok:false,detail:'Invalid JSON'}));
  return {status:r.status,ok:r.ok,data};
}

async function loadStatus(showErr){
  try{
    const {ok,data}=await api('/api/status');
    if(!ok) throw new Error(data.detail||'Status failed');
    $('sys_meta').textContent=`IP ${data.ip} | wlmonitor.local | RSSI ${data.wifi_rssi} dBm | Heap ${Math.round(data.free_heap/1024)} KB | CPU ${data.cpu_mhz} MHz | Up ${data.uptime_sec}s`;
    const b=$('eco_badge');
    b.textContent=`${ECO_STATES[data.eco_state]||'Unknown'}${data.eco_state?` (${ECO_MODES[data.active_eco_mode]||''})`:''} | ${data.lines_count} rows`;
    b.className='badge '+(data.eco_state?'warn':'ok');
    $('time_badge').textContent=data.time_synced?(data.local_time+(data.in_night_hours?' (Night)':'')):'Time: syncing';
    if(document.activeElement!==$('br_slider')){
      $('br_slider').value=Math.round(data.brightness);
      $('br_val').textContent=Math.round(data.brightness);
    }
    const dep=$('departures');
    if(!data.monitors||!data.monitors.length){
      dep.className='msg muted';dep.textContent='No active departure data.';
      return;
    }
    dep.className='';
    dep.innerHTML=data.monitors.map(m=>{
      const cds=(m.vehicles||[]).slice(0,4).map(v=>v.countdown<=0?'Now':v.countdown+'m').join(', ')||'--';
      const dir=(m.vehicles&&m.vehicles.length?m.vehicles[0].towards:m.towards)||'';
      const alert=m.traffic_info?`<div class="msg warn" style="margin:2px 0 0;color:var(--accent)">${esc(m.traffic_info)}</div>`:'';
      return `<div class="dep-item"><div><span class="line-tag">${esc(m.line)}</span><strong>${esc(m.stop)}</strong> &rarr; ${esc(dir)}${alert}</div><div class="cd">${esc(cds)}</div></div>`;
    }).join('');
  }catch(e){
    if(showErr) setMsg('ctrl_msg','Status error: '+e.message,'err');
  }
}

function esc(s){return String(s||'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}

async function loadConfig(){
  const {ok,data}=await api('/api/config');
  if(!ok) return;
  $('rbl').value=data.rbl||'';
  $('filter_rbl').value=data.filter_rbl||'';
  $('eva').value=data.eva||'';
  $('filter_eva').value=data.filter_eva||'';
  $('lines_count').value=String(data.lines_count||2);
  $('power_mode').value=String(data.power_mode??1);
  $('present_mode').value=String(data.present_mode??0);
  $('tz').value=data.tz||'';
  $('poll_url').value=data.poll_url||'';
  $('poll_interval').value=String(data.poll_interval??60);
  $('tok_state').textContent=data.poll_token_set?'saved':'not set';
  DAYS.forEach(([w])=>{
    const win=(data.night&&data.night[String(w)])||'';
    const m=win.match(/^(\d{2}:\d{2})-(\d{2}:\d{2})$/);
    $('ns_'+w).value=m?m[1]:'';
    $('ne_'+w).value=m?m[2]:'';
  });
}

async function ctrl(payload){
  setMsg('ctrl_msg','Applying...','muted');
  try{
    const {ok,data}=await api('/api/control',{
      method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)
    });
    if(!ok) throw new Error(data.detail||'Failed');
    setMsg('ctrl_msg',data.detail||'Updated.','ok');
    setTimeout(()=>loadStatus(false),400);
  }catch(e){setMsg('ctrl_msg',e.message,'err');}
}

async function saveConfig(ev){
  ev.preventDefault();
  const night={};
  for(const [w] of DAYS){
    const s=$('ns_'+w).value,e=$('ne_'+w).value;
    if((s&&!e)||(!s&&e)){setMsg('cfg_msg','Both start and end time are required for weekday '+w,'err');return;}
    night[String(w)]=(s&&e)?(s+'-'+e):'';
  }
  const body={
    rbl:$('rbl').value.trim(),
    filter_rbl:$('filter_rbl').value.trim(),
    eva:$('eva').value.trim(),
    filter_eva:$('filter_eva').value.trim(),
    lines_count:Number($('lines_count').value),
    power_mode:Number($('power_mode').value),
    present_mode:Number($('present_mode').value),
    tz:$('tz').value.trim(),
    night,
    poll_url:$('poll_url').value.trim(),
    poll_interval:Number($('poll_interval').value||0),
    poll_token:$('poll_token').value.trim(),
    clear_poll_token:$('clear_poll_token').checked
  };
  $('save_btn').disabled=true;
  setMsg('cfg_msg','Saving...','muted');
  try{
    const {ok,data}=await api('/api/config',{
      method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)
    });
    if(!ok) throw new Error(data.detail||'Save failed');
    $('poll_token').value='';
    $('clear_poll_token').checked=false;
    await loadConfig();
    setMsg('cfg_msg',data.detail||'Saved and reloaded.','ok');
    setTimeout(()=>loadStatus(false),600);
  }catch(e){setMsg('cfg_msg',e.message,'err');}
  finally{$('save_btn').disabled=false;}
}

async function checkTz(){
  $('tz_btn').disabled=true;setMsg('tz_msg','Checking...','muted');
  try{
    const {ok,data}=await api('/api/tz-check',{
      method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:'tz='+encodeURIComponent($('tz').value.trim())
    });
    setMsg('tz_msg',data.detail,data.ok&&ok?'ok':'err');
  }catch(e){setMsg('tz_msg','Error: '+e.message,'err');}
  finally{$('tz_btn').disabled=false;}
}

async function checkPoll(){
  const u=$('poll_url').value.trim();
  if(!u){setMsg('poll_msg','Enter a Polling URL first.','err');return;}
  $('poll_btn').disabled=true;setMsg('poll_msg','Checking...','muted');
  try{
    const body='url='+encodeURIComponent(u)+'&token='+encodeURIComponent($('poll_token').value.trim());
    const {data}=await api('/api/poll-check',{
      method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body
    });
    setMsg('poll_msg',data.detail,data.ok?'ok':'err');
  }catch(e){setMsg('poll_msg','Error: '+e.message,'err');}
  finally{$('poll_btn').disabled=false;}
}

function uploadOta(){
  const f=$('ota_file').files[0];
  if(!f){setMsg('ota_msg','Select a firmware .bin file first.','err');return;}
  const fd=new FormData();fd.append('firmware',f,f.name);
  const xhr=new XMLHttpRequest();
  const prog=$('ota_prog');prog.style.display='block';prog.value=0;
  $('ota_btn').disabled=true;setMsg('ota_msg','Uploading...','muted');
  xhr.upload.onprogress=e=>{if(e.lengthComputable) prog.value=Math.round((e.loaded/e.total)*100);};
  xhr.onload=()=>{
    $('ota_btn').disabled=false;
    try{
      const r=JSON.parse(xhr.responseText);
      setMsg('ota_msg',r.detail||(r.ok?'Updated!':'Failed'),r.ok?'ok':'err');
    }catch(_){setMsg('ota_msg','HTTP '+xhr.status,xhr.status===200?'ok':'err');}
  };
  xhr.onerror=()=>{$('ota_btn').disabled=false;setMsg('ota_msg','Upload failed.','err');};
  xhr.open('POST','/api/ota');
  xhr.send(fd);
}

buildNightGrid();
loadConfig();
loadStatus(true);
setInterval(()=>{if(!document.hidden) loadStatus(false);},10000);
</script>
</body>
</html>
)rawliteral";

#endif // __WEB_UI_HTML_H__
