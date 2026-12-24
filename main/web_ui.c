#include "web_ui.h"
#include "config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_partition.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "mqtt_client_app.h"
#include "jk_bms_ble.h"
#include "settings.h"

static const char *TAG = "web";

static const char PAGE_HOME_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Home</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="status" class="container"><h2>1. Status banner</h2>
<div class="banner offline" id="banner"><span class="dot" id="banner-dot"></span><strong id="banner-title">Modbus: OFFLINE · Polling: STOPPED</strong>
<span class="pill">Polls <b id="stat-polls">0</b></span><span class="pill">Failures <b id="stat-failures">0</b></span>
<span class="pill">Last poll <b id="stat-last-poll">—</b></span><span class="pill">Wi-Fi: <b id="wifi-mode">—</b></span>
<span class="pill">MQTT: <b id="mqtt-status">—</b></span><span class="pill">JK-BMS: <b id="jk-status">OFFLINE</b></span></div></section><div class="container"><div class="grid two"><div class="card"><h2>Home</h2><p>Overview. Click a page below to open it.</p><p><a href="/metrics">Metrics</a> · <a href="/registers">Registers</a> · <a href="/controls">Controls</a> · <a href="/mqtt">MQTT</a> · <a href="/wifi">Wi-Fi</a> · <a href="/jk-bms">JK-BMS</a> · <a href="/diagnostics">Diagnostics</a></p></div></div></div>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_METRICS_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Metrics</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="metrics" class="container"><h2>2. Live Metrics</h2>
<div class="grid metrics">
<div class="card metric metric-status"><div class="label">System Status · input 0</div><div class="value"><span class="status-badge info" id="m-status">—</span></div><div class="sub">Code <span id="m-status-code">—</span> · Holding 0: <span id="m-holding0">—</span></div><div class="sub">MQTT <code>growatt/status</code>: <span id="m-mqtt-status">—</span></div></div>
<div class="card metric metric-pv"><div class="label">PV1 · input 1 / 3</div><div class="value"><span id="m-pv-v">—</span> <span class="unit">V</span></div><div class="sub">PV power H <span id="m-pv-w-h">—</span> · L <span id="m-pv-w-l">—</span> W <span class="warn">(verify)</span></div></div>
<div class="card metric metric-out"><div class="label">Output · 22 / 23 / 9</div><div class="value"><span id="m-out-v">—</span> <span class="unit">V</span> · <span id="m-out-f">—</span> <span class="unit">Hz</span></div><div class="sub">Output power H <span id="m-out-w-h">—</span> · L <span id="m-out-w-l">—</span> W <span class="warn">(verify)</span></div></div>
<div class="card metric metric-batt"><div class="label">Battery · 17 / 18</div><div class="value"><span id="m-batt-v">—</span> <span class="unit">V</span></div><div class="sub">SOC <span id="m-soc">—</span>% · <span id="m-batt-type">—</span> (holding 39) · Bat_Watt H/L <span id="m-bat-w">—</span> <span class="warn">(verify)</span></div>
<svg class="batt-gauge" viewBox="0 0 110 110"><circle class="track" cx="55" cy="55" r="42"></circle><circle class="fill" id="batt-gauge" cx="55" cy="55" r="42" stroke-dasharray="263.9" stroke-dashoffset="263.9"></circle><text class="txt" x="55" y="55" text-anchor="middle" id="batt-gauge-text">—</text></svg></div>
<div class="card metric metric-grid"><div class="label">Grid · 20 / 21 / 13</div><div class="value"><span id="m-grid-v">—</span> <span class="unit">V</span></div><div class="sub">AC charge H <span id="m-ac-w-h">—</span> · L <span id="m-ac-w-l">—</span> W <span class="warn">(verify)</span></div></div>
<div class="card metric metric-temp"><div class="label">Temperature · 25 / 26</div><div class="value"><span id="m-temp">—</span> <span class="unit">°C</span></div><div class="sub">Inverter <span id="m-temp2">—</span> · DcDc <span id="m-temp3">—</span> °C</div></div>
<div class="card metric"><div class="label">Output / Charge Config</div><div class="value"><span id="m-output-config">—</span></div><div class="sub">Holding 2: <span id="m-charge-config">—</span> · 30: <span id="m-com-addr">—</span> · 34: <span id="m-max-charge">—</span> · 35/36: <span id="m-bulk-float">—</span></div></div>
<div class="card metric"><div class="label">U32 pairs (verify)</div><div class="value"><span id="m-u32-sample">—</span></div><table><tr><th>Pair</th><th>Raw H/L</th><th>U32</th></tr><tr><td>PV1 (3/4)</td><td id="u32-3">—</td><td id="u32-3v">—</td></tr><tr><td>Output (9/10)</td><td id="u32-9">—</td><td id="u32-9v">—</td></tr><tr><td>Epv1 today (48/49)</td><td id="u32-48">—</td><td id="u32-48v">—</td></tr></table></div>
</div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_REGISTERS_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Registers</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="registers" class="container"><h2>3. Register Tables</h2>
<div class="card"><div class="tabbar"><button class="tab active" data-tab="input">Input 0–97</button><button class="tab" data-tab="holding">Holding 0–44</button>
<label style="flex:1">Search <input type="search" id="register-search"></label>
<button class="btn" id="btn-decoded" aria-pressed="true">Show decoded: on</button>
<button class="btn" id="btn-export-input">Export input CSV</button><button class="btn" id="btn-export-holding">Export holding CSV</button></div>
<table class="register-table"><thead><tr><th>Index</th><th>Chunk</th><th>Raw</th><th>Decoded</th><th>Unit</th><th>Name</th><th>Flag</th></tr></thead><tbody id="register-tbody"></tbody></table><p class="small muted" id="register-count">0 rows</p></div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_CONTROLS_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Controls</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="controls" class="container"><h2>4. Controls</h2><div class="card">
<div class="btn-row"><button class="btn primary" id="btn-poll-now">Poll Now</button><button class="btn success" id="btn-start">Start Polling</button><button class="btn" id="btn-stop">Stop Polling</button>
<label>Poll interval (persisted) <select id="poll-interval"><option value="2000">2 s</option><option value="5000" selected>5 s</option><option value="10000">10 s</option></select></label></div>
<div class="btn-row" style="margin-top:12px"><button class="btn danger" id="btn-toggle" disabled>Toggle Output (holding 0) — disabled</button><button class="btn" id="btn-preview-toggle">Preview confirm</button><button class="btn" id="btn-reset">Reset ESP</button></div>
<p class="note small">Toggle disabled: <code>ENABLE_WRITE_TEST=0</code>. Preview opens the guard modal without writing.</p>
<h3>OTA firmware upload</h3><form id="ota-form" style="display:flex;gap:10px;flex-wrap:wrap"><input type="file" id="ota-file" accept=".bin" style="flex:1;min-width:240px"><button type="submit" class="btn">Upload Firmware</button><span id="ota-status" class="muted">Ready.</span></form>
<p class="small muted"><button class="btn" id="btn-version" style="padding:4px 10px">Fetch version</button> <span id="version-status" class="muted">—</span></p>
</div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_MQTT_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt MQTT</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="mqtt" class="container"><h2>5. MQTT</h2><div class="card"><h3>Broker / topic config</h3>
<div class="btn-row"><button class="btn primary" id="btn-mqtt-save">Save config</button><button class="btn" id="btn-mqtt-connect">Connect</button><button class="btn" id="btn-mqtt-disconnect" disabled>Disconnect</button><button class="btn" id="btn-mqtt-refresh">Refresh status</button><span class="pill" id="mqtt-card-status">MQTT: <b>—</b></span></div>
<form class="mqtt-form" id="mqtt-form" style="margin-top:16px">
<label>Broker host <input id="mqtt-host" value="192.168.8.200"></label><label>Port <input id="mqtt-port" type="number" value="1883"></label>
<label>Username <input id="mqtt-user" value="growatt"></label><label>Password <input id="mqtt-pass" type="password" value="test1234"></label>
<label>Growatt topic (<code>growatt_topic</code>) <input id="mqtt-topic" value="growatt"></label>
<label>JK-BMS topic (<code>jk_topic</code>) <input id="mqtt-jk-topic" value="jk-bms"></label>
<label class="full">Use TLS <input type="checkbox" id="mqtt-tls"></label></form>
<p class="small muted">Save → <code>POST /mqtt_config</code> (host/port/user/password/growatt_topic/jk_topic/use_tls). Topic preview updates live.</p>
<h3>Topics (preview)</h3><ul class="topic-list"><li><code id="tp-status">growatt/status</code> — <code id="tp-status-text">—</code></li><li><code id="tp-metrics">growatt/metrics</code></li><li><code id="tp-holding">growatt/holding</code> · <code id="tp-controls">growatt/controls</code></li><li><code id="tp-cmd">growatt/command/#</code> — subscribed</li><li><code id="tp-jk-status">jk-bms/status</code> — retained</li><li><code id="tp-jk-cmd">jk-bms/command/#</code> and <code>jk-bms/#</code> — subscribed</li></ul>
<h3>Publish preview — <code>growatt/metrics</code> JSON</h3><pre id="mqtt-publish" class="mini">No connection. Connect to preview.</pre>
<h3>Status (<code>GET /mqtt_status</code>)</h3><pre id="mqtt-status-json" class="mini">{}</pre>
<h3>Subscribe commands</h3><table><tr><th>Topic</th><th>Payload</th><th>Effect</th></tr><tr><td class="mono" id="cmd-polling">growatt/command/polling</td><td>start / stop</td><td>polling_start/stop</td></tr><tr><td class="mono" id="cmd-poll">growatt/command/poll</td><td>now</td><td>polling_request_once</td></tr><tr><td class="mono" id="cmd-toggle">growatt/command/toggle</td><td>on / off</td><td>holding 0 0x0000/0x0100</td></tr><tr><td class="mono" id="cmd-reset">growatt/command/reset</td><td>(any)</td><td>esp_restart</td></tr></table>
<p class="small muted">MQTT log:</p><pre id="mqtt-log" class="mini">—</pre></div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_WIFI_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Wi-Fi</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="wifi" class="container"><h2>Wi-Fi</h2><div class="grid two">
<div class="card"><h3>Wi-Fi (dual mode)</h3><p class="muted small">Current: <strong id="wifi-current">—</strong> (mode <span id="wifi-mode2">—</span>, STA <span id="wifi-sta">—</span>). Save STA SSID/password → reboot to join as client. Empty/disabled → AP fallback <code>ESPGrowatt-Test / test1234</code> at 192.168.4.1.</p>
<form class="wifi-form" id="wifi-form" style="margin-top:12px"><label>STA SSID <input id="wifi-ssid" placeholder="home-wifi"></label><label>STA Password <input id="wifi-password" type="password"></label><label>AP channel <input id="wifi-channel" type="number" value="1" min="1" max="13"></label><label>AP Max STA <input id="wifi-max-sta" type="number" value="4" min="1" max="16"></label><label class="full">STA enabled <input type="checkbox" id="wifi-enabled"></label><button type="submit" class="btn primary">Save Wi-Fi config (reboot)</button></form>
<p class="small muted">POST /wifi_config → persisted in NVS <code>settings</code>. <code>GET /wifi_status</code> shows current mode.</p></div>
</div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_JKBMS_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt JK-BMS</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="jk-bms" class="container"><h2>JK-BMS</h2><div class="grid two"><div class="card"><h3>JK-BMS BLE — service 0xFFE0 / char 0xFFE1</h3><p class="muted small">300-byte frames, header AA 55 90 EB / 55 AA EB 90, CRC sum8. 0x96 settings, 0x97 device info, 0x02 cell info. BLE only.</p>
<div class="btn-row" style="margin-top:12px"><button class="btn primary" id="btn-jk-scan">Scan for JK-BMS</button><button class="btn" id="btn-jk-scan-stop">Stop scan</button><button class="btn" id="btn-jk-scan-clear">Clear list</button><span class="pill" id="jk-scan-status">Scan: <b>idle</b></span></div>
<table id="jk-scan-table"><thead><tr><th>#</th><th>MAC</th><th>Name</th><th>RSSI</th><th>0xFFE0</th><th>Last seen</th><th>Action</th></tr></thead><tbody id="jk-scan-devices"></tbody></table>
<form class="jk-form" id="jk-form" style="margin-top:12px"><label>MAC <input id="jk-mac" placeholder="AA:BB:CC:DD:EE:FF"></label><label class="full">Enabled <input type="checkbox" id="jk-enabled" checked></label><button type="submit" class="btn primary">Connect by MAC</button><button class="btn" id="btn-jk-settings">Request settings (0x96)</button><button class="btn" id="btn-jk-info">Request device info (0x97)</button><button class="btn" id="btn-jk-refresh">Refresh <code>GET /jk_bms</code></button></form>
<dl class="kv"><dt>Status</dt><dd id="jk-summary-status">—</dd><dt>MAC</dt><dd id="jk-summary-mac">—</dd><dt>Cell count</dt><dd id="jk-summary-cells">—</dd><dt>SOC</dt><dd id="jk-summary-soc">—</dd><dt>Battery V/A/W</dt><dd id="jk-summary-power">—</dd><dt>Avg / Δ</dt><dd id="jk-summary-avg">—</dd><dt>MOS temp</dt><dd id="jk-summary-mos">—</dd><dt>Errors</dt><dd id="jk-summary-errors">—</dd></dl>
<h3>Cell table</h3><table id="jk-table"><thead><tr><th>#</th><th>Voltage</th><th>Resistance</th><th>Max/Min</th><th>Chg/Dis</th><th>UVP/OVP</th></tr></thead><tbody id="jk-cells"></tbody></table>
<p class="small muted">Settings: <span id="jk-settings">—</span></p><pre id="jk-bms-json" class="mini">{}</pre>
</div></div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";

static const char PAGE_DIAG_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESPGrowatt Diagnostics</title>
<style>
:root{--bg:#0b0f14;--bg2:#121a22;--card:#161e28;--card2:#1c2634;--border:#33404e;--text:#e6eef2;--muted:#93a5b1;--accent:#ffcc00;--ok:#4caf50;--bad:#f44336;--warn:#ff9800;--pv:#ffb74d;--out:#4caf50;--batt:#00d2aa;--grid:#2196f3;--temp:#ff7043;--radius:12px;--gap:16px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:16px;line-height:1.5;padding-bottom:24px}
a{color:var(--accent);text-decoration:none}
h1,h2,h3{margin:0.6em 0 0.4em} h1{font-size:1.9rem} h2{font-size:1.35rem} h3{font-size:1.05rem}
.header{position:sticky;top:0;z-index:10;background:var(--bg2);border-bottom:1px solid var(--border);padding:10px 16px;display:flex;flex-wrap:wrap;gap:12px;align-items:center}
.header .logo{font-weight:700;color:var(--accent)}
.header nav{display:flex;gap:8px;flex-wrap:wrap} .header nav a{padding:6px 10px;border-radius:6px} .header nav a:hover{background:var(--card)}
.badge{border:1px solid var(--ok);color:var(--ok);border-radius:999px;padding:2px 10px;font-size:.75rem;font-weight:700}
.container{max-width:1200px;margin:0 auto;padding:0 16px}
.section{margin:24px 0}
.grid{display:grid;gap:var(--gap);grid-template-columns:1fr}
@media(min-width:640px){.grid.metrics{grid-template-columns:repeat(2,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1024px){.grid.metrics{grid-template-columns:repeat(3,1fr)} .grid.two{grid-template-columns:repeat(2,1fr)}}
@media(min-width:1280px){.grid.metrics{grid-template-columns:repeat(4,1fr)}}
.card{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:16px}
.banner{display:flex;flex-wrap:wrap;gap:10px;align-items:center;background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:12px 16px;margin:16px 0}
.banner.online{border-color:var(--ok)} .banner.offline{border-color:var(--bad)}
.banner .dot{width:12px;height:12px;border-radius:50%;background:var(--bad)} .banner .dot.online{background:var(--ok)}
.banner .pill{display:flex;gap:8px;align-items:center;border:1px solid var(--border);border-radius:8px;padding:6px 10px;background:var(--bg)}
.metric .label{font-size:.85rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
.metric .value{font-size:2rem;font-weight:700} .metric .unit{font-size:1rem;color:var(--muted)} .metric .sub{font-size:.85rem;color:var(--muted)}
.metric.metric-pv{border-top:3px solid var(--pv)} .metric.metric-out{border-top:3px solid var(--out)} .metric.metric-batt{border-top:3px solid var(--batt)} .metric.metric-grid{border-top:3px solid var(--grid)} .metric.metric-temp{border-top:3px solid var(--temp)}
.batt-gauge{width:110px;height:110px;margin:auto;transform:rotate(-90deg)} .batt-gauge circle{fill:none;stroke-width:8;stroke-linecap:round} .batt-gauge .track{stroke:var(--card2)} .batt-gauge .fill{stroke:var(--batt)} .batt-gauge .txt{transform:rotate(90deg);font-size:1.4rem;font-weight:700;fill:var(--text)}
.status-badge{display:inline-block;padding:4px 12px;border-radius:999px;background:var(--card2);font-weight:700} .status-badge.ok{background:rgba(76,175,80,.15);color:var(--ok)} .status-badge.bad{background:rgba(244,67,54,.15);color:var(--bad)} .status-badge.info{background:rgba(33,150,243,.15);color:var(--info)}
.btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 16px;border:1px solid var(--border);background:var(--card2);color:var(--text);border-radius:8px;cursor:pointer;font-size:1rem;font-weight:600;min-height:44px}
.btn:hover{background:#222d3a} .btn.primary{background:var(--accent);color:#111;border-color:var(--accent)} .btn.danger{background:rgba(244,67,54,.15);color:var(--bad);border-color:var(--bad)} .btn.success{background:rgba(76,175,80,.15);color:var(--ok);border-color:var(--ok)} .btn.disabled{opacity:.5;cursor:not-allowed}
.btn-row{display:flex;flex-wrap:wrap;gap:10px} .btn-row .btn{flex:1 1 auto;min-width:120px} @media(min-width:640px){.btn-row .btn{flex:0 1 auto;min-width:0}}
input,select{padding:8px 10px;border:1px solid var(--border);background:var(--bg);color:var(--text);border-radius:8px;min-height:44px}
label{display:flex;flex-direction:column;gap:6px;font-size:.9rem;color:var(--muted)} label input{width:100%}
.mqtt-form,.wifi-form,.jk-form{display:grid;gap:14px;grid-template-columns:1fr} @media(min-width:640px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(2,1fr)}} @media(min-width:1024px){.mqtt-form,.wifi-form,.jk-form{grid-template-columns:repeat(3,1fr)}}
table{border-collapse:separate;border-spacing:0;width:100%} th,td{border-bottom:1px solid var(--border);padding:8px 12px;text-align:left} th{background:var(--card2);color:var(--muted);font-size:.85rem;text-transform:uppercase}
pre{font-family:monospace;font-size:.85em;background:var(--card);border:1px solid var(--border);border-radius:8px;padding:10px;overflow:auto}
pre.mini{font-size:.75em} .muted{color:var(--muted)} .small{font-size:.85em} .ok{color:var(--ok)} .bad{color:var(--bad)} .warn{color:var(--warn)} .verify{color:var(--warn);font-weight:700;font-size:.85em}
.tabbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px} .tabbar button{padding:8px 14px;border-radius:8px;background:transparent;color:var(--muted);border:1px solid transparent;font-weight:600;cursor:pointer} .tabbar button.active{background:var(--card2);color:var(--text);border-color:var(--border)}
.log-stream{height:180px;overflow:auto;background:#0a0d12;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:monospace;font-size:.8rem;white-space:pre}
.modal-backdrop{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:center;justify-content:center;z-index:50;padding:16px} .modal{background:var(--card);border:1px solid var(--border);border-radius:var(--radius);padding:20px;max-width:420px;width:100%}
.kv{display:grid;grid-template-columns:auto 1fr;gap:8px} .kv dt{color:var(--muted);font-weight:600} .kv dd{margin:0}
footer{color:var(--muted);font-size:.85rem;border-top:1px solid var(--border);padding:16px}
</style>
</head>
<body>
<header class="header"><span class="logo">⚡ ESPGrowatt</span>
<strong>Growatt SPF5000ES · ESP32-S3 · ESP-IDF · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words</strong>
<span class="badge">LIVE</span>
<nav><a href="/">Home</a> <a href="/metrics">Metrics</a> <a href="/registers">Registers</a> <a href="/controls">Controls</a> <a href="/mqtt">MQTT</a> <a href="/wifi">Wi-Fi</a> <a href="/jk-bms">JK-BMS</a> <a href="/diagnostics">Diagnostics</a></nav>
</header>
<section id="diagnostics" class="container"><h2>7. Diagnostics</h2><div class="grid two">
<div class="card"><h3>Last request / response</h3><p><strong>REQ</strong> <span id="diag-req" class="mono">—</span></p><p><strong>RESP</strong> <span id="diag-resp" class="mono">—</span></p><p><strong>Last error</strong> <span id="diag-error" class="bad">—</span></p>
<div class="btn-row"><button class="btn" id="btn-raw">Raw capture</button><button class="btn" id="btn-raw-all">Raw all</button><button class="btn" id="btn-raw-baud">Raw baud all</button></div></div>
<div class="card"><h3>Device / Log</h3><dl class="kv"><dt>Version</dt><dd id="diag-version">—</dd><dt>TCP debug</dt><dd>192.168.4.1:1234 (PING/STATUS/REGISTERS/LOG/HELP)</dd></dl>
<div class="log-stream" id="log-stream">—</div><div class="btn-row"><button class="btn" id="btn-clear-log">Clear log</button></div></div>
</div></section>
<div class="modal-backdrop" id="modal-backdrop"><div class="modal"><h3>Confirm: Toggle Output (holding 0)</h3><p>Current <strong id="modal-current">—</strong>. Toggling writes <strong id="modal-next">—</strong>.</p><p class="muted small">Disabled: ENABLE_WRITE_TEST=0. Preview only, no write.</p><div class="btn-row"><button class="btn danger" id="modal-confirm" disabled>Confirm toggle (disabled)</button><button class="btn" id="modal-cancel">Cancel</button></div></div></div>

<footer class="container"><p>Live firmware. AP: <code>ESPGrowatt-Test</code> / <code>test1234</code> · UART1 TX 17 / RX 18 · 9600 8N1 · slave 1 · CRC-16 · ≥900 ms gap · max 45 words.</p></footer>


<script>
let state = {polling:true,online:false,pollCount:0,failures:0,lastPollMs:0,input:[],holding:[],log:[],wifi:{mode:'AP',sta_connected:false,sta_ip:''},jk:{},mqtt:{}};
let currentTab='input';
const NAMES={0:'System Status',1:'Vpv1',2:'PV2 voltage',3:'Ppv1 H/L (verify)',4:'Ppv1 L',5:'PV2 power H',6:'PV2 power L',7:'Buck1Curr',8:'PV2 current',9:'OP_Watt H/L (verify)',10:'OP_Watt L',11:'OP_VA H/L (verify)',12:'OP_VA L',13:'ACChr_Watt H/L (verify)',14:'ACChr_VA L',15:'—',16:'—',17:'Bat_Volt',18:'BatterySOC',20:'Bus/Grid Volt',21:'Line_Freq',22:'OutputVolt',23:'OutputFreq',24:'Ouput_DCV',25:'InvTemp',26:'DcDc_Temp',27:'LoadPercent',30:'Time_Total H',31:'Time_Total L',32:'Buck1_NTC',34:'OP_Curr',35:'Inv_Curr',36:'AC_InWatt H/L (verify)',37:'AC_InWatt L',40:'FaultBit',41:'WarningBit',42:'FaultValue',43:'WarningValue',44:'ConstantPowerOKFlag',48:'Epv1_today H/L (verify)',49:'Epv1_today L',50:'Epv1_total H/L (verify)',51:'Epv1_total L',56:'Eac_chrToday H/L (verify)',57:'Eac_chrToday L',58:'Eac_chrTotal H/L (verify)',59:'Eac_chrTotal L',60:'Ebat_dischrToday H/L (verify)',61:'Ebat_dischrToday L',62:'Ebat_dischrTotal H/L (verify)',63:'Ebat_dischrTotal L',64:'Eac_dischrToday H/L (verify)',65:'Eac_dischrToday L',66:'Eac_dischrTotal H/L (verify)',67:'Eac_dischrTotal L',68:'ACChrCurr (verify)',69:'AC_DisChrWatt H/L (verify)',70:'AC_DisChrVA L',77:'Bat_DisChrWatt H/L (verify)',78:'Bat_DisChrVA L',80:'BatOverCharge',81:'MpptFanSpeed',82:'InvFanSpeed'};
const UNITS={1:'V',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',25:'°C',26:'°C',27:'%',34:'A',35:'A',36:'W'};
const HOLD_NAMES={0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT=['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
function statusText(c){return STATUS_TEXT[c]??'Unknown'}
function format(v,s){return (v*s).toFixed(s===0.01?2:1)}
function u32(hi){return ((state.input[hi]<<16)|state.input[hi+1])}
function chunkOf(i){return i<45?'0–44':i<90?'45–89':'90–97'}
function decodeValue(i,v,holding){if(holding){if(i===0)return v===0?'0x0000 (enable)':'0x0100 (disable)';if(i===1)return ['Battery First','PV First','Utility First','PV & Utility First'][v]||'Unknown';if(i===2)return ['PV First','PV & Utility','PV Only'][v]||'Unknown';if(i===39)return ['AGM','Flooded','User-defined','Lithium','User-defined 2'][v]||'Unknown';return '—'}if(i===0)return statusText(v);if(i===1||i===17||i===20||i===22)return format(v,.1)+' V';if(i===18)return v+'%';if(i===23)return format(v,.01)+' Hz';if(i===25)return format(v,.1)+' °C';if(i===48||i===50||i===56||i===58||i===60||i===62||i===64||i===66||i===68||i===77)return `U32: 0x${u32(i).toString(16).padStart(8,'0')} (verify)`;return '—'}
function $(id){return document.getElementById(id)}
function setText(id,val){const e=$(id); if(e) e.textContent=val}
function setHtml(id,val){const e=$(id); if(e) e.innerHTML=val}
async function fetchJson(url){try{const r=await fetch(url);return await r.json()}catch(e){return null}}
async function pollAll(){
  if($('banner')||$('m-status')){const s=await fetchJson('/status.json'); if(s){state=s;renderStatus();renderTables();}}
  if($('jk-summary-status')){const jk=await fetchJson('/jk_bms'); if(jk){state.jk=jk;renderJk();}}
  if($('mqtt-host')){const mqtt=await fetchJson('/mqtt_status'); if(mqtt){state.mqtt=mqtt;renderMqtt();}}
  if($('wifi-current')){const wifi=await fetchJson('/wifi_status'); if(wifi){state.wifi=wifi;renderWifi();}}
  if($('diag-version')){const ver=await fetchJson('/version'); if(ver) setText('diag-version',ver.version+' ('+ver.partition+')');}
  if($('jk-scan-devices')&&typeof renderScan==='function') renderScan();
}
function renderStatus(){
  const b=$('banner'); if(!b) return;
  b.className='banner '+(state.online?'online':'offline');
  const dot=$('banner-dot'); if(dot) dot.className='dot'+(state.online?' online':'');
  setText('banner-title',`Modbus: ${state.online?'ONLINE':'OFFLINE'} · Polling: ${state.polling_enabled?'ENABLED':'STOPPED'}`);
  setText('stat-polls',state.pollCount); setText('stat-failures',state.failure_count);
  setText('stat-last-poll',`${state.last_poll_ms} ms ago`);
  const in_=state.input||[]; const hd=state.holding||[];
  setText('m-status',statusText(in_[0]));
  if($('m-status')) $('m-status').className='status-badge '+(in_[0]===3?'bad':'info');
  setText('m-status-code',in_[0]); setText('m-holding0','0x'+(hd[0]??0).toString(16).padStart(4,'0'));
  setText('m-batt-type',['AGM','Flooded','User-defined','Lithium','User-defined 2'][hd[39]]??'Unknown');
  setText('m-output-config',['Battery First','PV First','Utility First','PV & Utility First'][hd[1]]??'Unknown');
  setText('m-charge-config',['PV First','PV & Utility','PV Only'][hd[2]]??'Unknown');
  setText('m-com-addr',hd[30]); setText('m-max-charge',hd[34]); setText('m-bulk-float',(hd[35]??0)+'/'+(hd[36]??0));
  setText('m-grid-v',format(in_[20]||0,.1)); setText('m-pv-v',format(in_[1]||0,.1));
  setText('m-out-v',format(in_[22]||0,.1)); setText('m-out-f',format(in_[23]||0,.01));
  setText('m-batt-v',format(in_[17]||0,.01)); setText('m-soc',in_[18]);
  setText('m-temp',format(in_[25]||0,.1)); setText('m-temp2',format(in_[26]||0,.1)); setText('m-temp3',format(in_[32]||0,.1));
  setText('m-pv-w-h',(in_[3]||0)*0.1); setText('m-pv-w-l',(in_[3]||0)*25.6);
  setText('m-out-w-h',(in_[9]||0)*0.1); setText('m-out-w-l',(in_[9]||0)*25.6);
  setText('m-bat-w',`H ${(in_[77]||0)*0.1} / L ${(in_[78]||0)*0.1}`);
  setText('m-ac-w-h',(in_[13]||0)*0.1); setText('m-ac-w-l',(in_[13]||0)*25.6);
  const soc=in_[18]||0; const gauge=$('batt-gauge'); if(gauge) gauge.style.strokeDashoffset=263.9*(1-soc/100);
  setText('batt-gauge-text',soc+'%');
  setText('m-u32-sample',`0x${u32(48).toString(16).padStart(8,'0')} (verify)`);
  setText('u32-3',`${in_[3]} / ${in_[4]}`); setText('u32-3v',`0x${u32(3).toString(16).padStart(8,'0')}`);
  setText('u32-9',`${in_[9]} / ${in_[10]}`); setText('u32-9v',`0x${u32(9).toString(16).padStart(8,'0')}`);
  setText('u32-48',`${in_[48]} / ${in_[49]}`); setText('u32-48v',`0x${u32(48).toString(16).padStart(8,'0')}`);
  setText('m-mqtt-status',state.online?'Success reading modbus':'Trying to read MODBUS');
  setText('diag-error',state.last_error||'—'); setText('diag-req',state.last_request_hex||'—'); setText('diag-resp',state.last_response_hex||'—');
  setText('log-stream',(state.log||[]).slice(-12).join('\n'));
  const pi=$('poll-interval'); if(pi) pi.value=state.poll_interval_ms||5000;
  const wm=$('wifi-mode'); if(wm) wm.textContent=(state.wifi?.mode||'—');
  const jk=$('jk-status'); if(jk) jk.textContent=(state.jk?.online?'ONLINE':'OFFLINE');
  const ms=$('mqtt-status'); if(ms) ms.textContent=(state.mqtt?.connected?'CONNECTED':(state.mqtt?.enabled?'ENABLED':'NOT CONFIGURED'));
}
function renderTables(){
  if(!$('register-tbody')) return;
  const search=(document.getElementById('register-search')?.value||'').toLowerCase();
  const showDecoded=$('btn-decoded')?.getAttribute('aria-pressed')!=='false';
  const tbody=$('register-tbody'); let html='',count=0;
  const arr=currentTab==='input'?state.input:state.holding; const max=currentTab==='input'?98:45;
  for(let i=0;i<max;i++){const raw=arr[i]??0; const name=currentTab==='input'?(NAMES[i]||`Input ${i}`):(HOLD_NAMES[i]||`Holding ${i}`);
  const decoded=currentTab==='input'?(NAMES[i]?decodeValue(i,raw):'—'):(HOLD_NAMES[i]?decodeValue(i,raw,true):'—');
  const unit=currentTab==='input'?(UNITS[i]||''):''; const flag=(currentTab==='input'&&(NAMES[i]||'').includes('verify'))||(i>=45&&currentTab==='input'&&!NAMES[i])?'verify':'';
  const row=[String(i),chunkOf(i),String(raw),name,decoded,flag].join(' ').toLowerCase();
  if(search&&!row.includes(search))continue; count++;
  html+=`<tr><td><b>${i}</b></td><td>${currentTab==='input'?chunkOf(i):'—'}</td><td class="mono">${raw}</td>${showDecoded?`<td>${decoded}</td>`:'<td>—</td>'}<td>${unit}</td><td>${name}</td><td>${flag?'<span class="verify">verify</span>':''}</td></tr>`}
  tbody.innerHTML=html||'<tr><td colspan="7">No registers match.</td></tr>';
  setText('register-count',`${count} rows (${currentTab}: ${max} total)`);
}
function renderJk(){
  const j=state.jk||{}; if(!j.mac && !$('jk-summary-status')) return;
  setText('jk-summary-status',j.online?'ONLINE':'OFFLINE');
  setText('jk-summary-mac',j.mac||'—');
  setText('jk-summary-cells',j.cell_count??'—');
  setText('jk-summary-soc',(j.soc??'—')+'%');
  setText('jk-summary-power',`${(j.battery_voltage||0).toFixed(2)} V · ${(j.battery_current||0).toFixed(2)} A · ${(j.battery_power||0).toFixed(1)} W`);
  setText('jk-summary-avg',`${(j.avg_cell_voltage||0).toFixed(3)} V / Δ ${(j.delta_cell_voltage||0).toFixed(3)} V`);
  setText('jk-summary-mos',(j.mos_temp||0).toFixed(1)+' °C');
  setText('jk-summary-errors','0x'+(j.errors||0).toString(16).padStart(8,'0'));
  setText('jk-status',j.online?'ONLINE':'OFFLINE');
  const cells=(j.cell_voltages||[]).map((v,i)=>({voltage:v,resistance:(j.cell_resistances||[])[i]||0}));
  if(cells.length){
    const maxC=cells.reduce((a,c,i)=>c.voltage>a.v?{i:i+1,v:c.voltage}:{i:1,v:0},{i:1,v:0});
    const minC=cells.reduce((a,c,i)=>c.voltage<a.v?{i:i+1,v:c.voltage}:{i:1,v:999},{i:1,v:999});
    const tbody=$('jk-cells'); if(tbody) tbody.innerHTML=cells.map((c,idx)=>`<tr><td>${idx+1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx+1===maxC.i?'MAX':idx+1===minC.i?'MIN':''}</td><td>${j.charge_mosfet?'ON':'OFF'} / ${j.discharge_mosfet?'ON':'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    setText('jk-settings',`cell_count=${j.cell_count}, max_charge=${j.max_charge_current} A, max_discharge=${j.max_discharge_current} A, UVP=${j.cell_uvp} V, OVP=${j.cell_ovp} V, nominal=${j.nominal_capacity_ah} Ah`);
  }
  setText('jk-bms-json',JSON.stringify(j,null,2));
}
function renderMqtt(){
  const m=state.mqtt||{}; if(!$('mqtt-host')) return;
  setText('mqtt-status',m.connected?'CONNECTED':(m.enabled?'ENABLED':'NOT CONFIGURED'));
  setHtml('mqtt-card-status','MQTT: <b>'+(m.connected?'CONNECTED':'NOT CONFIGURED')+'</b>');
  setText('mqtt-status-json',JSON.stringify(m,null,2));
  if(m.host) $('mqtt-host').value=m.host;
  if(m.port) $('mqtt-port').value=m.port;
  if(m.user) $('mqtt-user').value=m.user;
  if(m.growatt_topic) $('mqtt-topic').value=m.growatt_topic;
  if(m.jk_bms_topic) $('mqtt-jk-topic').value=m.jk_bms_topic;
  const d=$('btn-mqtt-disconnect'); if(d) d.disabled=!m.connected;
  updateTopicPreview();
}
function renderWifi(){
  const w=state.wifi||{}; if(!$('wifi-current')) return;
  setText('wifi-mode',w.mode||'—'); setText('wifi-mode2',w.mode||'—');
  setText('wifi-sta',w.sta_connected?('ON '+w.sta_ip):'OFF');
  setText('wifi-current',w.sta_ssid?`STA: ${w.sta_ssid}`:`AP: ${w.ap_ssid||'ESPGrowatt-Test'} · 192.168.4.1`);
  if(w.sta_ssid) $('wifi-ssid').value=w.sta_ssid;
  const e=$('wifi-enabled'); if(e) e.checked=!!w.sta_enabled;
}
function updateTopicPreview(){
  if(!$('mqtt-topic')) return;
  const g=$('mqtt-topic').value||'growatt'; const k=$('mqtt-jk-topic')?.value||'jk-bms';
  const set=(id,val)=>{const el=$(id); if(el) el.textContent=val};
  set('tp-status',`${g}/status`); set('tp-metrics',`${g}/metrics`); set('tp-holding',`${g}/holding`); set('tp-controls',`${g}/controls`);
  set('tp-cmd',`${g}/command/#`); set('tp-jk-status',`${k}/status`); set('tp-jk-cmd',`${k}/command/#`);
  set('cmd-polling',`${g}/command/polling`); set('cmd-poll',`${g}/command/poll`); set('cmd-toggle',`${g}/command/toggle`); set('cmd-reset',`${g}/command/reset`);
}
function buildMetricsPreview(){
  const in_=state.input||[]; const H=v=>v*0.1, L=v=>v*25.6;
  return {System_Status:H(in_[0]),Vpv1:H(in_[1]),Ppv1_H:H(in_[3]),Ppv1_L:L(in_[3]),Buck1Curr:H(in_[7]),OP_Watt_H:H(in_[9]),OP_Watt_L:L(in_[9]),OP_VA_H:H(in_[11]),OP_VA_L:L(in_[11]),ACChr_Watt_H:H(in_[13]),ACChr_Watt_L:L(in_[13]),ACChr_VA_H:H(in_[13]),ACChr_VA_L:H(in_[14]),Bat_Volt:in_[17]*0.01,BatterySOC:in_[18],Bus_Volt:H(in_[20]),Grid_Volt:H(in_[20]),Line_Freq:in_[21]*0.01,OutputVolt:H(in_[22]),OutputFreq:in_[23]*0.01,Ouput_DCV:H(in_[24]),InvTemp:H(in_[25]),DcDc_Temp:H(in_[26]),LoadPercent:in_[30],Time_Total_H:in_[30],Time_Total_L:in_[31],Buck1_NTC:H(in_[32]),OP_Curr:H(in_[34]),Inv_Curr:H(in_[35]),AC_InWatt_H:H(in_[36]),AC_InWatt_L:L(in_[36]),AC_InVA_H:H(in_[36]),AC_InVA_L:L(in_[36]),FaultBit:in_[40],WarningBit:in_[41],FaultValue:in_[42],WarningValue:in_[43],ConstantPowerOKFlag:in_[44],Epv1_today_H:H(in_[48]),Epv1_today_L:L(in_[48]),Epv1_Total_H:H(in_[50]),Epv1_Total_L:L(in_[50]),Eac_chrToday_H:H(in_[56]),Eac_chrToday_L:L(in_[56]),Eac_chrTotal_H:H(in_[58]),Eac_chrTotal_L:L(in_[58]),Ebat_dischrToday_H:H(in_[60]),Ebat_dischrToday_L:L(in_[60]),Ebat_dischrTotal_H:H(in_[62]),Ebat_dischrTotal_L:L(in_[62]),Eac_dischrToday_H:H(in_[64]),Eac_dischrToday_L:L(in_[64]),Eac_dischrTotal_H:H(in_[66]),Eac_dischrTotal_L:L(in_[66]),ACChrCurr:H(in_[68]),AC_DisChrWatt_H:H(in_[69]),AC_DisChrWatt_L:L(in_[69]),AC_DisChrVA_H:H(in_[69]),AC_DisChrVA_L:H(in_[70]),Bat_DisChrWatt_H:H(in_[77]),Bat_DisChrWatt_L:L(in_[77]),Bat_DisChrVA_H:H(in_[77]),Bat_DisChrVA_L:H(in_[78]),Bat_Watt_H:H(in_[77]),Bat_Watt_L:H(in_[78]),BatOverCharge:in_[80],MpptFanSpeed:in_[81],InvFanSpeed:in_[82]};
}
document.querySelectorAll('.tab').forEach(btn=>{btn.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));btn.classList.add('active');currentTab=btn.dataset.tab;renderTables()})});
if($('register-search')) $('register-search').addEventListener('input',renderTables);
if($('btn-decoded')) $('btn-decoded').addEventListener('click',e=>{const on=e.target.getAttribute('aria-pressed')==='true';e.target.setAttribute('aria-pressed',String(!on));e.target.textContent=`Show decoded: ${!on?'on':'off'}`;renderTables()});
if($('btn-export-input')) $('btn-export-input').addEventListener('click',()=>{const csv=['index,chunk,raw,decoded,unit,name'].concat(state.input.map((v,i)=>`${i},${chunkOf(i)},${v},${decodeValue(i,v)},${UNITS[i]||''},${NAMES[i]||'Input '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-input.csv';a.click()});
if($('btn-export-holding')) $('btn-export-holding').addEventListener('click',()=>{const csv=['index,raw,decoded,name'].concat(state.holding.map((v,i)=>`${i},${v},${decodeValue(i,v,true)},${HOLD_NAMES[i]||'Holding '+i}`)).join('\n');const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='growatt-holding.csv';a.click()});
async function post(url){try{await fetch(url,{method:'POST'})}catch(e){console.error(e)}}
if($('btn-poll-now')) $('btn-poll-now').addEventListener('click',async()=>{await post('/poll');pollAll()});
if($('btn-start')) $('btn-start').addEventListener('click',async()=>{await post('/poll_start');pollAll()});
if($('btn-stop')) $('btn-stop').addEventListener('click',async()=>{await post('/poll_stop');pollAll()});
if($('poll-interval')) $('poll-interval').addEventListener('change',async e=>{await post(`/poll_interval?interval=${e.target.value}`);pollAll()});
if($('btn-preview-toggle')) $('btn-preview-toggle').addEventListener('click',()=>{const cur=state.holding[0]||0;setText('modal-current','0x'+cur.toString(16).padStart(4,'0'));setText('modal-next',cur===0?'0x0100 (output disabled)':'0x0000 (output enabled)');const mb=$('modal-backdrop'); if(mb) mb.style.display='flex'});
if($('modal-cancel')) $('modal-cancel').addEventListener('click',()=>{const mb=$('modal-backdrop'); if(mb) mb.style.display='none'});
if($('btn-reset')) $('btn-reset').addEventListener('click',async()=>{if(confirm('Reset ESP?'))await post('/reset')});
if($('ota-form')) $('ota-form').addEventListener('submit',async e=>{e.preventDefault();const f=$('ota-file').files[0];if(!f){alert('Select a .bin file');return}const buf=await f.arrayBuffer();try{await fetch('/ota',{method:'POST',body:buf});setText('ota-status','OTA upload sent. Device will reboot.')}catch(err){setText('ota-status','OTA failed: '+err)}});
if($('btn-version')) $('btn-version').addEventListener('click',async()=>{const j=await fetchJson('/version');setText('version-status',JSON.stringify(j))});
if($('btn-raw')) $('btn-raw').addEventListener('click',async()=>{await post('/raw');pollAll()});
if($('btn-raw-all')) $('btn-raw-all').addEventListener('click',async()=>{await post('/raw_all');pollAll()});
if($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click',async()=>{await post('/raw_baud_all');pollAll()});
if($('btn-clear-log')) $('btn-clear-log').addEventListener('click',()=>{setText('log-stream','—')});
['mqtt-host','mqtt-port','mqtt-user','mqtt-topic','mqtt-jk-topic','mqtt-tls'].forEach(id=>{const el=$(id); if(el) el.addEventListener('change',updateTopicPreview)});
async function saveMqtt(){if(!$('mqtt-host')) return;const q=new URLSearchParams({host:$('mqtt-host').value,port:$('mqtt-port').value,user:$('mqtt-user').value,password:$('mqtt-pass').value,growatt_topic:$('mqtt-topic').value,jk_topic:$('mqtt-jk-topic').value,use_tls:$('mqtt-tls').checked?'1':'0'});await fetch(`/mqtt_config?${q}`,{method:'POST'});setText('mqtt-log','POST /mqtt_config → saved');renderMqtt()}
if($('mqtt-form')) $('mqtt-form').addEventListener('submit',e=>{e.preventDefault();saveMqtt()});
if($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click',saveMqtt);
if($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click',async()=>{await post('/mqtt_connect');setText('mqtt-log','POST /mqtt_connect');renderMqtt()});
if($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click',async()=>{await post('/mqtt_disconnect');setText('mqtt-log','POST /mqtt_disconnect');renderMqtt()});
if($('btn-mqtt-refresh')) $('btn-mqtt-refresh').addEventListener('click',async()=>{const j=await fetchJson('/mqtt_status');setText('mqtt-status-json',JSON.stringify(j,null,2));if(j&&$('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:`${j.growatt_topic||'growatt'}/metrics`,payload:buildMetricsPreview()},null,2);renderMqtt()});
if($('wifi-form')) $('wifi-form').addEventListener('submit',async e=>{e.preventDefault();const q=new URLSearchParams({ssid:$('wifi-ssid').value,password:$('wifi-password').value,channel:$('wifi-channel').value,max_sta:$('wifi-max-sta').value,enabled:$('wifi-enabled').checked?'1':'0'});await fetch(`/wifi_config?${q}`,{method:'POST'});setText('wifi-current','Rebooting… STA mode set (if enabled)')});
async function renderScan(){
  const j=await fetchJson('/jk_bms_scan'); if(!j) return;
  setHtml('jk-scan-status','Scan: <b>'+(j.scanning?'running':'idle')+'</b> ('+j.count+' devices)');
  const tb=$('jk-scan-devices'); if(!tb) return;
  tb.innerHTML=(j.devices||[]).sort((a,b)=>b.rssi-a.rssi).map(d=>`<tr><td>${d.index}</td><td class="mono">${d.mac}</td><td>${d.name||'—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0?'yes':'no'}</td><td>${d.last_seen_ms} ms</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('')||'<tr><td colspan="7">No BLE devices found yet.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b=>b.addEventListener('click',async()=>{await fetch(`/jk_bms_scan_connect?index=${b.dataset.connect}`,{method:'POST'});const mc=$(('jk-mac')); if(mc) mc.value=(j.devices||[]).find(d=>d.index===+b.dataset.connect)?.mac||'';renderScan();pollAll()}));
}
if($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click',async()=>{await post('/jk_bms_scan_start');renderScan()});
if($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click',async()=>{await post('/jk_bms_scan_stop');renderScan()});
if($('btn-jk-scan-clear')) $('btn-jk-scan-clear').addEventListener('click',async()=>{await fetch('/jk_bms_scan_stop',{method:'POST'});renderScan()});
if($('jk-form')) $('jk-form').addEventListener('submit',async e=>{e.preventDefault();const mac=$('jk-mac').value;await fetch(`/jk_bms_connect?mac=${encodeURIComponent(mac)}`,{method:'POST'});pollAll()});
if($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click',async()=>{await fetch('/jk_settings',{method:'POST'});pollAll()});
if($('btn-jk-info')) $('btn-jk-info').addEventListener('click',async()=>{await fetch('/jk_info',{method:'POST'});pollAll()});
if($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click',async()=>{const j=await fetchJson('/jk_bms');setText('jk-bms-json',JSON.stringify(j,null,2));renderJk()});
pollAll(); setInterval(pollAll,2000); updateTopicPreview(); if($('mqtt-publish')) $('mqtt-publish').textContent=JSON.stringify({topic:'growatt/metrics',payload:buildMetricsPreview()},null,2);

</script>
</body>
</html>
)HTML";



static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_HOME_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t metrics_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_METRICS_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t registers_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_REGISTERS_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t controls_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_CONTROLS_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t mqtt_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_MQTT_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t wifi_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_WIFI_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t jk_bms_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_JKBMS_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t diagnostics_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE_DIAG_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ping_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "pong", 4);
}

static esp_err_t status_json_handler(httpd_req_t *req)
{
    char *json = malloc(8192);
    if (!json) {
        return httpd_resp_send(req, NULL, 0);
    }
    app_state_take_lock();
    size_t off = snprintf(json, 8192,
        "{\"polling_enabled\":%s,\"modbus_online\":%s,\"poll_count\":%lu,\"failure_count\":%lu,\"last_poll_ms\":%lu,"
        "\"last_error\":\"%s\",\"last_request_hex\":\"%s\",\"last_response_hex\":\"%s\","
        "\"last_raw_hex\":\"%s\",\"last_raw_count\":%d,"
        "\"status_text\":\"%s\",\"output_config_text\":\"%s\",\"charge_config_text\":\"%s\","
        "\"battery_type_text\":\"%s\",\"wifi_mode\":\"%s\",\"wifi_sta_connected\":%s,\"wifi_sta_ip\":\"%s\","
        "\"poll_interval_ms\":%lu,\"input\":[",
        polling_is_enabled() ? "true" : "false",
        g_state->growatt.modbus_online ? "true" : "false",
        g_state->growatt.poll_count,
        g_state->growatt.failure_count,
        (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS - g_state->growatt.last_poll_ms),
        g_state->growatt.last_error,
        g_state->modbus.last_request_hex,
        g_state->modbus.last_response_hex,
        g_state->modbus.last_raw_hex,
        g_state->modbus.last_raw_count,
        growatt_system_status_text(g_state->growatt.input[0]),
        growatt_output_config_text(g_state->growatt.holding[1]),
        growatt_charge_config_text(g_state->growatt.holding[2]),
        growatt_battery_type_text(g_state->growatt.holding[39]),
        g_state->wifi_mode,
        g_state->wifi_sta_connected ? "true" : "false",
        g_state->wifi_sta_ip,
        g_state->poll_interval_ms);
    for (int i = 0; i < 98 && off < 8192 - 16; i++) {
        off += snprintf(json + off, 8192 - off, "%s%u", i ? "," : "", g_state->growatt.input[i]);
    }
    off += snprintf(json + off, 8192 - off, "],\"holding\":[");
    for (int i = 0; i < 45 && off < 8192 - 16; i++) {
        off += snprintf(json + off, 8192 - off, "%s%u", i ? "," : "", g_state->growatt.holding[i]);
    }
    off += snprintf(json + off, 8192 - off, "],\"log\":[");
    app_state_give_lock();

    /* Append log lines as a JSON array before closing the object */
    char log_json[512];
    app_state_take_lock();
    size_t offset = strlen(json);
    for (int i = 0; i < g_state->log_count; i++) {
        int idx = (g_state->log_head - 1 - i + MAX_LOG_LINES) % MAX_LOG_LINES;
        if (idx < 0) idx += MAX_LOG_LINES;
        snprintf(log_json, sizeof(log_json), "\"%s\"", g_state->log_lines[idx]);
        if (offset < 8192 - 512) {
            offset += snprintf(json + offset, 8192 - offset, "%s%s", i ? "," : "", log_json);
        }
    }
    if (offset < 8192 - 2) {
        offset += snprintf(json + offset, 8192 - offset, "]}");
    }
    app_state_give_lock();

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, strlen(json));
    free(json);
    return err;
}

static esp_err_t poll_handler(httpd_req_t *req)
{
    /* Set a flag; the polling task performs the poll. This keeps the
     * HTTP handler from blocking the Wi-Fi task. */
    polling_request_once();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", 2);
}

static esp_err_t raw_baud_all_handler(httpd_req_t *req)
{
    polling_stop();
    char buf[4096];
    size_t off = 0;
    const uint32_t bauds[2] = {115200, 9600};
    const uint8_t funcs[2] = {0x04, 0x03};
    const uint16_t counts[2] = {1, 2};
    for (int b = 0; b < 2; b++) {
        for (int slave = 1; slave <= 5; slave++) {
            for (int f = 0; f < 2; f++) {
                for (int c = 0; c < 2; c++) {
                    if (off >= sizeof(buf) - 64) break;
                    int n = modbus_raw_capture_baud_ex(&g_state->modbus, bauds[b], slave, funcs[f], 0, counts[c], 400);
                    int written = snprintf(buf + off, sizeof(buf) - off,
                                    "baud=%lu slave=%u func=0x%02x addr=0 count=%u raw=%d: %s\n",
                                    (unsigned long)bauds[b], slave, funcs[f], counts[c], n, g_state->modbus.last_raw_hex);
                    if (written < 0) break;
                    off += (size_t)written;
                    vTaskDelay(200 / portTICK_PERIOD_MS);
                }
            }
        }
    }
    modbus_set_baud(&g_state->modbus, MODBUS_BAUD_RATE);
    polling_start();
    app_state_log("RAW_BAUD_ALL done");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_all_handler(httpd_req_t *req)
{
    polling_stop();
    bool was_enabled = false; /* raw_all is diagnostic only; polling is stopped above */
    (void)was_enabled;
    if (!polling_is_enabled()) {
        /* keep diagnostic working even when polling was stopped */
    }
    char buf[2048];
    size_t off = 0;
    const uint8_t funcs[2] = {0x04, 0x03};
    const uint16_t counts[2] = {1, 2};
    for (int slave = 1; slave <= 5; slave++) {
        for (int f = 0; f < 2; f++) {
            for (int c = 0; c < 2; c++) {
                if (off >= sizeof(buf) - 64) break;
                int n = modbus_raw_capture_ex(&g_state->modbus, slave, funcs[f], 0, counts[c], 400);
                int written = snprintf(buf + off, sizeof(buf) - off,
                                "slave=%u func=0x%02x addr=0 count=%u raw=%d: %s\n",
                                slave, funcs[f], counts[c], n, g_state->modbus.last_raw_hex);
                if (written < 0) break;
                off += (size_t)written;
                vTaskDelay(200 / portTICK_PERIOD_MS);
            }
        }
    }
    app_state_log("RAW_ALL done");
    polling_start();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_handler(httpd_req_t *req)
{
    /* Diagnostic: one small read, capture all RX bytes for 1500 ms.
     * Use this to distinguish "no bytes at all" from echo/noise/bad header. */
    polling_stop();
    int count = modbus_raw_capture(&g_state->modbus, 1500);
    polling_start();
    app_state_log("RAW capture: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    httpd_resp_set_type(req, "text/plain");
    char buf[512];
    snprintf(buf, sizeof(buf), "RAW: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t poll_start_handler(httpd_req_t *req)
{
    polling_start();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling started", 15);
}

static esp_err_t poll_stop_handler(httpd_req_t *req)
{
    polling_stop();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling stopped", 15);
}

static esp_err_t toggle_handler(httpd_req_t *req)
{
#if ENABLE_WRITE_TEST
    if (!polling_is_enabled()) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Polling stopped", 15);
    }
    uint16_t value = (g_state->growatt.holding[0] == 0x0000) ? 0x0100 : 0x0000;
    modbus_result_t result = modbus_write_single_register(&g_state->modbus, 0, value);
    if (result == MB_OK) {
        app_state_log("Write holding 0: 0x%04x OK", value);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OK", 2);
    }
    app_state_log("Write holding 0 failed: %d", result);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "FAIL", 4);
#else
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Write disabled", 13);
#endif
}

static bool httpd_get_query_int(httpd_req_t *req, const char *key, int *out)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    char val[32] = {0};
    if (httpd_query_key_value(qstr, key, val, sizeof(val)) != ESP_OK) return false;
    *out = strtol(val, NULL, 10);
    return true;
}

static bool httpd_get_query_str(httpd_req_t *req, const char *key, char *out, size_t out_size)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    return httpd_query_key_value(qstr, key, out, out_size) == ESP_OK;
}

static esp_err_t write_handler(httpd_req_t *req)
{
    // POST /write?addr=34&value=70  (holding register write)
    // POST /write?addr=1&value=1    (output config)
    // POST /write?addr=2&value=0    (charge config)
    // POST /write?addr=35&value=560 (bulk charge volt, decivolts)
    // POST /write?addr=36&value=560 (float charge volt)
    // POST /write?addr=38&value=70  (AC charge current)
    // POST /write?addr=39&value=3   (battery type)
    // POST /write?addr=30&value=1   (com address)
    // POST /write?addr=0&value=0x0000/0x0100 (on/off)
    if (!polling_is_enabled()) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Polling stopped", 15);
    }
    int addr = -1, value = -1;
    httpd_get_query_int(req, "addr", &addr);
    httpd_get_query_int(req, "value", &value);
    if (addr < 0 || value < 0) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Missing addr/value", 17);
    }
    modbus_result_t result = modbus_write_holding_register(&g_state->modbus, (uint16_t)addr, (uint16_t)value);
    if (result == MB_OK) {
        app_state_log("Write holding %d = 0x%04x OK", addr, value);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OK", 2);
    }
    app_state_log("Write holding %d failed: %d", addr, result);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "FAIL", 4);
}

static esp_err_t jk_bms_connect_handler(httpd_req_t *req)
{
    char mac[18] = {0};
    if (httpd_get_query_str(req, "mac", mac, sizeof(mac))) {
        jk_bms_ble_connect_by_mac(mac);
        g_state->jk_bms.enabled = true;
        settings_save_jk_bms();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "JK-BMS connect requested", 22);
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Missing mac", 10);
}

static esp_err_t jk_bms_handler(httpd_req_t *req)
{
    char buf[2048];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"connected\":%s,\"online\":%s,\"mac\":\"%s\",\"name\":\"%s\",\"hw\":\"%s\",\"sw\":\"%s\","
        "\"cell_count\":%u,\"soc\":%u,\"battery_voltage\":%.2f,\"battery_current\":%.2f,"
        "\"avg_cell_voltage\":%.3f,\"delta_cell_voltage\":%.3f,\"mos_temp\":%.1f,\"errors\":0x%08lx,"
        "\"charge_mosfet\":%s,\"discharge_mosfet\":%s,\"max_charge_current\":%.2f,\"max_discharge_current\":%.2f,"
        "\"cell_uvp\":%.3f,\"cell_ovp\":%.3f,\"nominal_capacity_ah\":%.1f,\"last_update_ms\":%lu,"
        "\"cell_voltages\":[",
        g_state->jk_bms.connected ? "true" : "false",
        g_state->jk_bms.bms.online ? "true" : "false",
        g_state->jk_bms.mac,
        g_state->jk_bms.bms.name,
        g_state->jk_bms.bms.hw_version,
        g_state->jk_bms.bms.sw_version,
        g_state->jk_bms.bms.cell_count,
        g_state->jk_bms.bms.soc,
        g_state->jk_bms.bms.battery_voltage,
        g_state->jk_bms.bms.battery_current,
        g_state->jk_bms.bms.avg_cell_voltage,
        g_state->jk_bms.bms.delta_cell_voltage,
        g_state->jk_bms.bms.mos_temp,
        (uint32_t)g_state->jk_bms.bms.errors_bitmask,
        g_state->jk_bms.bms.charge_mosfet ? "true" : "false",
        g_state->jk_bms.bms.discharge_mosfet ? "true" : "false",
        g_state->jk_bms.bms.max_charge_current,
        g_state->jk_bms.bms.max_discharge_current,
        g_state->jk_bms.bms.cell_uvp,
        g_state->jk_bms.bms.cell_ovp,
        g_state->jk_bms.bms.nominal_capacity_ah,
        (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS - g_state->jk_bms.bms.last_update_ms));
    size_t off = strlen(buf);
    for (int i = 0; i < JK_BMS_MAX_CELLS && off < 2048 - 32; i++) {
        off += snprintf(buf + off, 2048 - off, "%s%.3f", i ? "," : "", g_state->jk_bms.bms.cell_voltages[i]);
    }
    off += snprintf(buf + off, 2048 - off, "],\"cell_resistances\":[");
    for (int i = 0; i < JK_BMS_MAX_CELLS && off < 2048 - 32; i++) {
        off += snprintf(buf + off, 2048 - off, "%s%.3f", i ? "," : "", g_state->jk_bms.bms.cell_resistances[i]);
    }
    off += snprintf(buf + off, 2048 - off, "]}");
    app_state_give_lock();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t jk_bms_scan_handler(httpd_req_t *req)
{
    jk_bms_scan_entry_t entries[JK_BMS_MAX_SCAN_DEVICES] = {0};
    uint8_t count = 0;
    jk_bms_ble_get_scan_devices(entries, JK_BMS_MAX_SCAN_DEVICES, &count);
    char buf[4096];
    size_t off = 0;
    off += snprintf(buf + off, sizeof(buf) - off,
        "{\"scanning\":%s,\"count\":%u,\"connected_mac\":\"%s\",\"devices\":[",
        jk_bms_ble_is_scanning() ? "true" : "false", count, g_state->jk_bms.mac);
    for (uint8_t i = 0; i < count; i++) {
        off += snprintf(buf + off, sizeof(buf) - off, "%s{\"index\":%u,\"mac\":\"%s\",\"name\":\"%s\",\"rssi\":%d,\"has_ffe0\":%s,\"last_seen_ms\":%lu}",
            i ? "," : "", i, entries[i].mac, entries[i].name, entries[i].rssi,
            entries[i].has_ffe0 ? "true" : "false", entries[i].last_seen_ms);
    }
    off += snprintf(buf + off, sizeof(buf) - off, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t jk_bms_scan_start_handler(httpd_req_t *req)
{
    jk_bms_ble_clear_scan();
    jk_bms_ble_start_scan();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK-BMS scan started", 17);
}

static esp_err_t jk_bms_scan_stop_handler(httpd_req_t *req)
{
    jk_bms_ble_stop_scan();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK-BMS scan stopped", 17);
}

static esp_err_t jk_bms_scan_connect_handler(httpd_req_t *req)
{
    int index = -1;
    if (httpd_get_query_int(req, "index", &index) && index >= 0) {
        if (jk_bms_ble_connect_scan_index(index) == ESP_OK) {
            g_state->jk_bms.enabled = true;
            settings_save_jk_bms();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "JK-BMS connect from scan requested", 38);
        }
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Invalid index", 13);
}

static esp_err_t jk_settings_handler(httpd_req_t *req)
{
    jk_bms_ble_request_settings();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK settings requested", 19);
}

static esp_err_t jk_info_handler(httpd_req_t *req)
{
    jk_bms_ble_request_device_info();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK device info requested", 22);
}

static esp_err_t wifi_status_handler(httpd_req_t *req)
{
    char buf[512];
    snprintf(buf, sizeof(buf),
        "{\"mode\":\"%s\",\"sta_connected\":%s,\"sta_ip\":\"%s\",\"sta_ssid\":\"%s\","
        "\"sta_enabled\":%s,\"ap_ssid\":\"%s\",\"ap_channel\":%d,\"ap_max_sta\":%d}",
        g_state->wifi_mode,
        g_state->wifi_sta_connected ? "true" : "false",
        g_state->wifi_sta_ip,
        g_state->wifi_ssid,
        g_state->wifi_enabled ? "true" : "false",
        AP_SSID, g_state->wifi_channel, g_state->wifi_max_sta);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t poll_interval_handler(httpd_req_t *req)
{
    int value = -1;
    if (httpd_get_query_int(req, "interval", &value)) {
        if (value > 0) {
            g_state->poll_interval_ms = (uint32_t)value;
            settings_save_polling();
            app_state_log("Poll interval set to %u ms", value);
        }
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", 2);
}

static esp_err_t mqtt_config_handler(httpd_req_t *req)
{
    // POST /mqtt_config?host=...&port=1883&user=...&password=...
    //   &topic=growatt&growatt_topic=growatt&jk_topic=jk-bms
    // "topic" is the legacy alias for the Growatt topic prefix.
    char port_str[16] = {0};
    httpd_get_query_str(req, "host", g_state->mqtt_host, sizeof(g_state->mqtt_host) - 1);
    httpd_get_query_str(req, "user", g_state->mqtt_user, sizeof(g_state->mqtt_user) - 1);
    httpd_get_query_str(req, "password", g_state->mqtt_password, sizeof(g_state->mqtt_password) - 1);
    if (httpd_get_query_str(req, "growatt_topic", g_state->mqtt_topic, sizeof(g_state->mqtt_topic) - 1)) {
    } else if (httpd_get_query_str(req, "topic", g_state->mqtt_topic, sizeof(g_state->mqtt_topic) - 1)) {
    }
    httpd_get_query_str(req, "jk_topic", g_state->jk_bms_topic, sizeof(g_state->jk_bms_topic) - 1);
    httpd_get_query_str(req, "jk_bms_topic", g_state->jk_bms_topic, sizeof(g_state->jk_bms_topic) - 1);
    if (httpd_get_query_str(req, "port", port_str, sizeof(port_str))) {
        g_state->mqtt_client.port = strtol(port_str, NULL, 10);
    }
    if (httpd_get_query_str(req, "use_tls", port_str, sizeof(port_str))) {
        g_state->mqtt_client.use_tls = (strtol(port_str, NULL, 10) != 0);
    }
    mqtt_client_init(&g_state->mqtt_client);
    /* Preserve port/tls set above after init (init resets use_tls) */
    if (g_state->mqtt_client.port == 0) g_state->mqtt_client.port = 1883;
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT configured", 13);
}

static esp_err_t wifi_config_handler(httpd_req_t *req)
{
    // POST /wifi_config?ssid=...&password=...&enabled=1
    // Sets STA client credentials (ssid/password) and enables STA mode.
    // If enabled=0 or ssid/password empty, the device falls back to AP
    // (AP_SSID/AP_PASSWORD). Channel/max_sta apply to the AP fallback.
    // Persist and restart: Wi-Fi must restart to apply new credentials.
    char ssid[64] = {0}, password[32] = {0};
    int channel = -1, max_sta = -1, enabled = -1;
    if (httpd_get_query_str(req, "ssid", ssid, sizeof(ssid))) strncpy(g_state->wifi_ssid, ssid, sizeof(g_state->wifi_ssid) - 1);
    if (httpd_get_query_str(req, "password", password, sizeof(password))) strncpy(g_state->wifi_password, password, sizeof(g_state->wifi_password) - 1);
    if (httpd_get_query_int(req, "channel", &channel)) g_state->wifi_channel = channel;
    if (httpd_get_query_int(req, "max_sta", &max_sta)) g_state->wifi_max_sta = max_sta;
    if (httpd_get_query_int(req, "enabled", &enabled)) g_state->wifi_enabled = (enabled != 0);
    if (!g_state->wifi_ssid[0] || !g_state->wifi_password[0]) g_state->wifi_enabled = false;
    settings_save_wifi();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Wi-Fi configured, rebooting", 22);
    esp_restart();
    return ESP_OK;
}

static esp_err_t mqtt_status_handler(httpd_req_t *req)
{
    char buf[1024];
    snprintf(buf, sizeof(buf),
        "{\"enabled\":%s,\"connected\":%s,\"host\":\"%s\",\"port\":%d,\"user\":\"%s\","
        "\"growatt_topic\":\"%s\",\"jk_bms_topic\":\"%s\",\"jk_mac\":\"%s\",\"jk_enabled\":%s}",
        g_state->mqtt_enabled ? "true" : "false",
        g_state->mqtt_client.connected ? "true" : "false",
        g_state->mqtt_host, g_state->mqtt_client.port, g_state->mqtt_user,
        g_state->mqtt_topic, g_state->jk_bms_topic,
        g_state->jk_bms.mac, g_state->jk_bms.enabled ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t mqtt_connect_handler(httpd_req_t *req)
{
    mqtt_client_init(&g_state->mqtt_client);
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT started", 11);
}

static esp_err_t mqtt_disconnect_handler(httpd_req_t *req)
{
    mqtt_client_stop(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT stopped", 11);
}

static esp_err_t controls_handler(httpd_req_t *req)
{
    // GET /controls -> JSON of all holding 0-44 controls
    char buf[4096];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"holding\":[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u],"
        "\"output_config\":%u,\"charge_config\":%u,\"max_charge_current\":%u,\"bulk_charge_volt\":%u,\"float_charge_volt\":%u,\"bat_low_to_uti\":%u,\"ac_charge_current\":%u,\"battery_type\":%u,\"com_address\":%u}",
        g_state->growatt.holding[0], g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[3], g_state->growatt.holding[4],
        g_state->growatt.holding[5], g_state->growatt.holding[6], g_state->growatt.holding[7], g_state->growatt.holding[8], g_state->growatt.holding[9],
        g_state->growatt.holding[10], g_state->growatt.holding[11], g_state->growatt.holding[12], g_state->growatt.holding[13], g_state->growatt.holding[14],
        g_state->growatt.holding[15], g_state->growatt.holding[16], g_state->growatt.holding[17], g_state->growatt.holding[18], g_state->growatt.holding[19],
        g_state->growatt.holding[20], g_state->growatt.holding[21], g_state->growatt.holding[22], g_state->growatt.holding[23], g_state->growatt.holding[24],
        g_state->growatt.holding[25], g_state->growatt.holding[26], g_state->growatt.holding[27], g_state->growatt.holding[28], g_state->growatt.holding[29],
        g_state->growatt.holding[30], g_state->growatt.holding[31], g_state->growatt.holding[32], g_state->growatt.holding[33], g_state->growatt.holding[34],
        g_state->growatt.holding[35], g_state->growatt.holding[36], g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39],
        g_state->growatt.holding[40], g_state->growatt.holding[41], g_state->growatt.holding[42], g_state->growatt.holding[43], g_state->growatt.holding[44],
        g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[34], g_state->growatt.holding[35], g_state->growatt.holding[36],
        g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39], g_state->growatt.holding[30]);
    app_state_give_lock();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t reset_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Resetting...", 11);
    esp_restart();
    return ESP_OK;
}

static esp_err_t version_handler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    char buf[256];
    if (running && desc) {
        snprintf(buf, sizeof(buf),
                 "{\"version\":\"%s\",\"partition\":\"%s\",\"offset\":0x%08lx,\"size\":%lu}",
                 desc->version, running->label, (uint32_t)running->address, (uint32_t)running->size);
    } else {
        snprintf(buf, sizeof(buf), "{\"version\":\"unknown\",\"partition\":\"unknown\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        ESP_LOGE(TAG, "No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", 15);
    }
    ESP_LOGI(TAG, "OTA upload to partition %s at 0x%x size %u",
             update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    /* Stop Modbus polling / UART activity while flash is being written.
     * poll_once() refuses to run when s_polling_enabled is false. */
    polling_stop();
    esp_err_t begin_err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA begin failed", 15);
    }
    ESP_LOGI(TAG, "esp_ota_begin OK, handle=%d", (int)handle);
    static char buf[4096];
    size_t received = 0;
    while (1) {
        int ret = httpd_req_recv(req, buf, sizeof(buf));
        if (ret <= 0) {
            break;
        }
        received += (size_t)ret;
        ESP_LOGI(TAG, "OTA received %u/%u bytes", (uint32_t)received, (uint32_t)update_partition->size);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            polling_start();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", 15);
        }
    }
    esp_err_t end_err = esp_ota_end(handle); /* handle freed on success or failure */
    if (end_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %d (%s), received %u", (int)end_err, esp_err_to_name(end_err), (uint32_t)received);
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
    }
    /* esp_ota_end only validates the image; explicitly switch boot partition. */
    esp_err_t boot_err = esp_ota_set_boot_partition(update_partition);
    if (boot_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %d (%s)", (int)boot_err, esp_err_to_name(boot_err));
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA set boot failed", 16);
    }
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, restarting", (uint32_t)received);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "OTA OK, rebooting", 13);
    esp_restart();
    return ESP_OK;
}

static esp_err_t wildcard_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static httpd_handle_t s_server = NULL;

void web_ui_register_handlers(void)
{
    httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = root_handler };
    httpd_uri_t metrics_page = { .uri = "/metrics", .method = HTTP_GET, .handler = metrics_page_handler };
    httpd_register_uri_handler(s_server, &metrics_page);

    httpd_uri_t registers_page = { .uri = "/registers", .method = HTTP_GET, .handler = registers_page_handler };
    httpd_register_uri_handler(s_server, &registers_page);

    httpd_uri_t controls_page = { .uri = "/controls", .method = HTTP_GET, .handler = controls_page_handler };
    httpd_register_uri_handler(s_server, &controls_page);

    httpd_uri_t mqtt_page = { .uri = "/mqtt", .method = HTTP_GET, .handler = mqtt_page_handler };
    httpd_register_uri_handler(s_server, &mqtt_page);

    httpd_uri_t wifi_page = { .uri = "/wifi", .method = HTTP_GET, .handler = wifi_page_handler };
    httpd_register_uri_handler(s_server, &wifi_page);

    httpd_uri_t jk_bms_page = { .uri = "/jk-bms", .method = HTTP_GET, .handler = jk_bms_page_handler };
    httpd_register_uri_handler(s_server, &jk_bms_page);

    httpd_uri_t diagnostics_page = { .uri = "/diagnostics", .method = HTTP_GET, .handler = diagnostics_page_handler };
    httpd_register_uri_handler(s_server, &diagnostics_page);
    httpd_register_uri_handler(s_server, &root);

    httpd_uri_t status = { .uri = "/status.json", .method = HTTP_GET, .handler = status_json_handler };
    httpd_register_uri_handler(s_server, &status);

    httpd_uri_t ping = { .uri = "/ping", .method = HTTP_GET, .handler = ping_handler };
    httpd_register_uri_handler(s_server, &ping);

    httpd_uri_t poll = { .uri = "/poll", .method = HTTP_POST, .handler = poll_handler };
    httpd_register_uri_handler(s_server, &poll);

    httpd_uri_t toggle = { .uri = "/toggle", .method = HTTP_POST, .handler = toggle_handler };
    httpd_register_uri_handler(s_server, &toggle);

    httpd_uri_t reset = { .uri = "/reset", .method = HTTP_POST, .handler = reset_handler };
    httpd_register_uri_handler(s_server, &reset);

    httpd_uri_t version = { .uri = "/version", .method = HTTP_GET, .handler = version_handler };
    httpd_register_uri_handler(s_server, &version);

    httpd_uri_t ota = { .uri = "/ota", .method = HTTP_POST, .handler = ota_handler };
    httpd_register_uri_handler(s_server, &ota);

    httpd_uri_t raw = { .uri = "/raw", .method = HTTP_POST, .handler = raw_handler };
    httpd_register_uri_handler(s_server, &raw);

    httpd_uri_t raw_all = { .uri = "/raw_all", .method = HTTP_POST, .handler = raw_all_handler };
    httpd_register_uri_handler(s_server, &raw_all);

    httpd_uri_t raw_baud_all = { .uri = "/raw_baud_all", .method = HTTP_POST, .handler = raw_baud_all_handler };
    httpd_register_uri_handler(s_server, &raw_baud_all);

    httpd_uri_t write = { .uri = "/write", .method = HTTP_POST, .handler = write_handler };
    httpd_register_uri_handler(s_server, &write);

    httpd_uri_t jk_bms = { .uri = "/jk_bms", .method = HTTP_GET, .handler = jk_bms_handler };
    httpd_register_uri_handler(s_server, &jk_bms);

    httpd_uri_t controls = { .uri = "/controls.json", .method = HTTP_GET, .handler = controls_handler };
    httpd_register_uri_handler(s_server, &controls);

    httpd_uri_t mqtt_config = { .uri = "/mqtt_config", .method = HTTP_POST, .handler = mqtt_config_handler };
    httpd_register_uri_handler(s_server, &mqtt_config);

    httpd_uri_t mqtt_connect = { .uri = "/mqtt_connect", .method = HTTP_POST, .handler = mqtt_connect_handler };
    httpd_register_uri_handler(s_server, &mqtt_connect);

    httpd_uri_t mqtt_disconnect = { .uri = "/mqtt_disconnect", .method = HTTP_POST, .handler = mqtt_disconnect_handler };
    httpd_register_uri_handler(s_server, &mqtt_disconnect);

    httpd_uri_t wifi_config = { .uri = "/wifi_config", .method = HTTP_POST, .handler = wifi_config_handler };
    httpd_register_uri_handler(s_server, &wifi_config);

    httpd_uri_t mqtt_status = { .uri = "/mqtt_status", .method = HTTP_GET, .handler = mqtt_status_handler };
    httpd_register_uri_handler(s_server, &mqtt_status);

    httpd_uri_t wifi_status = { .uri = "/wifi_status", .method = HTTP_GET, .handler = wifi_status_handler };
    httpd_register_uri_handler(s_server, &wifi_status);

    httpd_uri_t poll_interval = { .uri = "/poll_interval", .method = HTTP_POST, .handler = poll_interval_handler };
    httpd_register_uri_handler(s_server, &poll_interval);

    httpd_uri_t jk_settings = { .uri = "/jk_settings", .method = HTTP_POST, .handler = jk_settings_handler };
    httpd_register_uri_handler(s_server, &jk_settings);

    httpd_uri_t jk_info = { .uri = "/jk_info", .method = HTTP_POST, .handler = jk_info_handler };
    httpd_register_uri_handler(s_server, &jk_info);

    httpd_uri_t jk_connect = { .uri = "/jk_bms_connect", .method = HTTP_POST, .handler = jk_bms_connect_handler };

    httpd_uri_t jk_bms_scan = { .uri = "/jk_bms_scan", .method = HTTP_GET, .handler = jk_bms_scan_handler };
    httpd_register_uri_handler(s_server, &jk_bms_scan);

    httpd_uri_t jk_scan_start = { .uri = "/jk_bms_scan_start", .method = HTTP_POST, .handler = jk_bms_scan_start_handler };
    httpd_register_uri_handler(s_server, &jk_scan_start);

    httpd_uri_t jk_scan_stop = { .uri = "/jk_bms_scan_stop", .method = HTTP_POST, .handler = jk_bms_scan_stop_handler };
    httpd_register_uri_handler(s_server, &jk_scan_stop);

    httpd_uri_t jk_scan_connect = { .uri = "/jk_bms_scan_connect", .method = HTTP_POST, .handler = jk_bms_scan_connect_handler };
    httpd_register_uri_handler(s_server, &jk_scan_connect);
    httpd_register_uri_handler(s_server, &jk_connect);

    httpd_uri_t poll_start = { .uri = "/poll_start", .method = HTTP_POST, .handler = poll_start_handler };
    esp_err_t start_err = httpd_register_uri_handler(s_server, &poll_start);
    if (start_err != ESP_OK) ESP_LOGE(TAG, "/poll_start register failed: %d (%s)", (int)start_err, esp_err_to_name(start_err));

    httpd_uri_t poll_stop = { .uri = "/poll_stop", .method = HTTP_POST, .handler = poll_stop_handler };
    esp_err_t stop_err = httpd_register_uri_handler(s_server, &poll_stop);
    if (stop_err != ESP_OK) ESP_LOGE(TAG, "/poll_stop register failed: %d (%s)", (int)stop_err, esp_err_to_name(stop_err));

    httpd_uri_t wildcard = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = wildcard_handler,
    };
    esp_err_t wild_err = httpd_register_uri_handler(s_server, &wildcard);
    if (wild_err != ESP_OK) {
        ESP_LOGE(TAG, "wildcard register failed: %d (%s)", (int)wild_err, esp_err_to_name(wild_err));
    }
}

void web_ui_init(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = WEB_PORT;
    config.stack_size = 32768;
    config.max_uri_handlers = 44; /* default is 8; we register 26 handlers */
    config.recv_wait_timeout = 120; /* OTA uploads are slow on the AP */
    config.send_wait_timeout = 120;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }
    web_ui_register_handlers();
    ESP_LOGI(TAG, "HTTP server started on port %d", WEB_PORT);
}
