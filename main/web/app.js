let state = {polling_enabled:true,modbus_online:false,poll_count:0,failure_count:0,last_poll_ms:0,last_error:'',input:[],holding:[],log:[],wifi_mode:'AP',jk:{},mqtt:{}};
let currentTab = 'input';
let pollBusy = false;
let fetchFailed = false;
let wifiOpenNetwork = false;
let wifiScanKey = '';
let mqttLogHold = false;

const NAMES = {0:'System Status',1:'PV1 voltage',2:'PV2 voltage',3:'PV1 power high',4:'PV1 power low',5:'PV2 power high',6:'PV2 power low',7:'PV1 current',8:'PV2 current',9:'Load power high',10:'Load power low',11:'Output VA high',12:'Output VA low',13:'AC charge power high',14:'AC charge power low',17:'Battery voltage',18:'Battery SOC',20:'Grid voltage',21:'Grid frequency',22:'Output voltage',23:'Output frequency',24:'Output DC voltage',25:'Inverter temperature',26:'DC-DC temperature',27:'Load percent',30:'Runtime high',31:'Runtime low',32:'Buck1 temperature',34:'AC output current',35:'Inverter current',36:'AC input power high',37:'AC input power low',40:'Fault bit',41:'Warning bit',42:'Fault value',43:'Warning value',44:'Constant power OK',48:'PV today high',49:'PV today low',50:'PV total high',51:'PV total low',68:'AC charge current',77:'Battery power high',78:'Battery power low',81:'MPPT fan',82:'Inverter fan'};
const UNITS = {1:'V',2:'V',7:'A',8:'A',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',24:'V',25:'°C',26:'°C',27:'%',32:'°C',34:'A',35:'A',68:'A'};
const HOLD_NAMES = {0:'On/Off',1:'Output Config',2:'Charge Config',30:'Com Address',34:'Max Charge Current',35:'Bulk Charge Volt',36:'Float Charge Volt',37:'Bat Low to Utility',38:'AC Charge Current',39:'Battery Type',43:'DTC'};
const STATUS_TEXT = ['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
const OUTPUT_CFG = ['Battery First','PV First','Utility First','PV & Utility First'];
const CHARGE_CFG = ['PV First','PV & Utility','PV Only'];
const BATT_TYPE = ['AGM','Flooded','User-defined','Lithium','User-defined 2'];
const EMPTY_IDS = ['m-status-code','m-pv-v','m-pv-w','m-pv-a','m-out-v','m-out-f','m-out-w','m-load-pct','m-batt-v','m-soc','m-batt-type','m-grid-v','m-grid-f','m-ac-w','m-temp','m-temp-dcdc','m-temp-buck','m-output-config','m-charge-config'];

function statusText(c){ return STATUS_TEXT[c] ?? 'Unknown'; }
function $(id){ return document.getElementById(id); }
function setText(id, val){ const e = $(id); if (e) e.textContent = val; }
function setHtml(id, val){ const e = $(id); if (e) e.innerHTML = val; }
function esc(value){
  return String(value ?? '').replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
}
function u32(hi){ const a = state.input || []; return ((a[hi] || 0) << 16) | (a[hi + 1] || 0); }
function watts(hi){ return (u32(hi) * 0.1); }
function fmt(v, d){ return Number(v).toFixed(d); }
function editing(formId){
  const form = $(formId);
  const active = document.activeElement;
  return !!(form && active && form.contains(active) && active.tagName !== 'BUTTON');
}
function ageText(ms){
  if (!Number.isFinite(ms) || ms < 0) return '—';
  if (ms < 1000) return 'just now';
  const s = Math.round(ms / 1000);
  if (s < 60) return s + ' s ago';
  const m = Math.round(s / 60);
  if (m < 60) return m + ' min ago';
  return Math.round(m / 60) + ' h ago';
}
function hasGoodRead(){ return (state.poll_count || 0) > 0; }
function isOnline(){ return !!(state.modbus_online ?? state.online); }
function isPolling(){ return !!(state.polling_enabled ?? state.polling); }
function dataMode(){
  if (fetchFailed && !hasGoodRead()) return 'offline';
  if (fetchFailed) return 'stale';
  if (isOnline() && hasGoodRead()) return 'live';
  if (hasGoodRead()) return 'stale';
  return 'empty';
}
function chunkOf(i){ return i < 45 ? '0–44' : i < 90 ? '45–89' : '90–97'; }
function plainError(err){
  const text = err || '';
  if (/raw=0 bytes/.test(text) || text === 'Response timeout') return 'The inverter did not reply. Check the RS-232 cable and that the inverter is switched on.';
  if (/Response timeout/.test(text)) return 'The inverter reply was incomplete. Check the cable and UART wiring.';
  if (/CRC mismatch/.test(text)) return 'The inverter reply failed its checksum. Check the cable and baud rate.';
  if (/Bad slave/.test(text)) return 'A reply arrived from the wrong Modbus address.';
  if (/UART write failed/.test(text)) return 'The ESP could not send a Modbus request.';
  return text;
}

function decodeValue(i, v, holding){
  if (holding) {
    if (i === 0) return v === 0 ? 'Output enabled' : 'Output disabled';
    if (i === 1) return OUTPUT_CFG[v] || 'Unknown';
    if (i === 2) return CHARGE_CFG[v] || 'Unknown';
    if (i === 35 || i === 36 || i === 37) return fmt(v / 10, 1) + ' V';
    if (i === 39) return BATT_TYPE[v] || 'Unknown';
    return String(v);
  }
  if (i === 0) return statusText(v);
  if (i === 1 || i === 2 || i === 20 || i === 22 || i === 24) return fmt(v * 0.1, 1) + ' V';
  if (i === 17) return fmt(v * 0.01, 2) + ' V';
  if (i === 7 || i === 8 || i === 34 || i === 35 || i === 68) return fmt(v * 0.1, 1) + ' A';
  if (i === 18) return v + '%';
  if (i === 21 || i === 23) return fmt(v * 0.01, 2) + ' Hz';
  if (i === 25 || i === 26 || i === 32) return fmt(v * 0.1, 1) + ' °C';
  if (i === 27) return fmt(v * 0.1, 1) + '%';
  if ([3,5,9,11,13,36,48,50,56,58,60,62,64,66,69,77].includes(i)) return fmt(watts(i), 1) + ' W';
  return String(v);
}

async function fetchJson(url){
  try {
    const r = await fetch(url);
    if (!r.ok) return null;
    return await r.json();
  } catch (e) {
    return null;
  }
}

async function post(url){
  try {
    const r = await fetch(url, {method:'POST'});
    return r.ok;
  } catch (e) {
    return false;
  }
}

function markNav(){
  const path = location.pathname === '/metrics' ? '/' : location.pathname;
  document.querySelectorAll('nav a').forEach(a => {
    const href = a.getAttribute('href');
    if (href === path) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  });
}

function setMetricEmpty(){
  EMPTY_IDS.forEach(id => setText(id, '—'));
}

function renderBanner(){
  const mode = dataMode();
  const online = isOnline();
  const polling = isPolling();
  const badge = $('live-badge');
  if (badge) {
    badge.className = 'badge ' + (mode === 'live' ? 'ok' : mode === 'stale' ? 'warn' : 'bad');
    badge.textContent = mode === 'live' ? 'ONLINE' : mode === 'stale' ? 'STALE' : 'OFFLINE';
  }
  const b = $('banner');
  if (!b) return;
  b.className = 'banner ' + (mode === 'live' ? 'online' : mode === 'stale' ? 'stale' : 'offline');
  const dot = $('banner-dot');
  if (dot) dot.className = 'dot' + (mode === 'live' ? ' online' : mode === 'stale' ? ' stale' : '');
  let title = 'No inverter data';
  if (fetchFailed) title = 'Dashboard cannot reach the device';
  else if (mode === 'live') title = statusText((state.input || [])[0]) + ' · Inverter online';
  else if (mode === 'stale') title = 'Inverter offline · showing last good reading';
  else if (!polling) title = 'Polling stopped · no inverter data';
  else title = 'Waiting for inverter data';
  setText('banner-title', title);
  setText('stat-polls', state.poll_count ?? 0);
  setText('stat-failures', state.failure_count ?? 0);
  setText('stat-last-poll', hasGoodRead() ? ageText(state.last_poll_ms) : 'never');
  setText('wifi-mode', state.wifi?.mode || state.wifi_mode || '—');
  const err = $('banner-error');
  if (err) {
    if (fetchFailed) err.textContent = 'Reconnect to ESPGrowatt-Test and open http://192.168.4.1';
    else if (!online) err.textContent = plainError(state.last_error) || (polling ? 'The inverter is not answering Modbus polls.' : 'Polling is stopped.');
    else err.textContent = '';
  }
}

function renderMetrics(){
  if (!$('m-status') && !$('m-pv-v')) return;
  const mode = dataMode();
  document.querySelectorAll('.metric').forEach(c => c.classList.toggle('is-empty', mode === 'empty' || mode === 'offline'));
  if (mode === 'empty' || mode === 'offline') {
    setText('m-status', 'No inverter data');
    if ($('m-status')) $('m-status').className = 'status-badge warn';
    setMetricEmpty();
    setText('batt-gauge-text', '—');
    const gauge = $('batt-gauge'); if (gauge) gauge.style.strokeDashoffset = 263.9;
    setText('metrics-note', fetchFailed ? 'The dashboard lost contact with the device.' : 'Values appear after the first successful inverter read.');
    return;
  }
  const in_ = state.input || [];
  const hd = state.holding || [];
  const fault = in_[0] === 3;
  setText('m-status', statusText(in_[0]));
  if ($('m-status')) $('m-status').className = 'status-badge ' + (fault ? 'bad' : 'ok');
  setText('m-status-code', fault ? ('Fault code ' + (in_[42] ?? '—')) : (in_[41] ? 'Warning present' : 'Running'));
  setText('m-pv-v', fmt((in_[1] || 0) * 0.1, 1));
  setText('m-pv-w', fmt(watts(3), 0));
  setText('m-pv-a', fmt((in_[7] || 0) * 0.1, 1));
  setText('m-out-v', fmt((in_[22] || 0) * 0.1, 1));
  setText('m-out-f', fmt((in_[23] || 0) * 0.01, 2));
  setText('m-out-w', fmt(watts(9), 0));
  setText('m-load-pct', fmt((in_[27] || 0) * 0.1, 1));
  setText('m-batt-v', fmt((in_[17] || 0) * 0.01, 2));
  setText('m-soc', in_[18] ?? '—');
  setText('m-batt-type', BATT_TYPE[hd[39]] ?? 'Unknown');
  setText('m-grid-v', fmt((in_[20] || 0) * 0.1, 1));
  setText('m-grid-f', fmt((in_[21] || 0) * 0.01, 2));
  setText('m-ac-w', fmt(watts(13), 0));
  setText('m-temp', fmt((in_[25] || 0) * 0.1, 1));
  setText('m-temp-dcdc', fmt((in_[26] || 0) * 0.1, 1));
  setText('m-temp-buck', fmt((in_[32] || 0) * 0.1, 1));
  setText('m-output-config', OUTPUT_CFG[hd[1]] ?? 'Unknown');
  setText('m-charge-config', CHARGE_CFG[hd[2]] ?? 'Unknown');
  const soc = in_[18] || 0;
  const gauge = $('batt-gauge'); if (gauge) gauge.style.strokeDashoffset = 263.9 * (1 - soc / 100);
  setText('batt-gauge-text', soc + '%');
  setText('metrics-note', mode === 'stale' ? 'These values are from the last successful read and may be out of date.' : '');
}

function renderControls(){
  if (!$('btn-start') && !$('ctrl-poll-state')) return;
  const polling = isPolling();
  setText('ctrl-poll-state', polling ? 'Polling is on' : 'Polling is stopped');
  setText('ctrl-modbus-state', isOnline() ? 'Inverter is answering' : 'Inverter is not answering');
  if ($('btn-start')) $('btn-start').disabled = polling;
  if ($('btn-stop')) $('btn-stop').disabled = !polling;
  if ($('btn-poll-now')) $('btn-poll-now').disabled = !polling;
  const pi = $('poll-interval');
  if (pi && document.activeElement !== pi) pi.value = String(state.poll_interval_ms || 5000);
  renderSettings();
}

let settingsDirty = false;
let settingsBusy = false;

function lithiumBattery(){ return ((state.holding || [])[39] || 0) === 3; }

function settingsPayload(){
  const lithium = Number($('set-battery-type').value) === 3;
  return [
    {addr:0, value:Number($('set-output-enable').value), label:'AC output'},
    {addr:1, value:Number($('set-output-config').value), label:'Output priority'},
    {addr:2, value:Number($('set-charge-config').value), label:'Charge priority'},
    {addr:39, value:Number($('set-battery-type').value), label:'Battery type'},
    {addr:34, value:Number($('set-max-charge').value), label:'Max charge current'},
    {addr:38, value:Number($('set-ac-charge').value), label:'AC charge current'},
    {addr:35, value:Math.round(Number($('set-bulk').value) * 10), label:'Bulk charge voltage'},
    {addr:36, value:Math.round(Number($('set-float').value) * 10), label:'Float charge voltage'},
    {addr:37, value: lithium ? Math.round(Number($('set-bat-low').value)) : Math.round(Number($('set-bat-low').value) * 10), label:'Battery to utility'}
  ];
}

function renderSettings(){
  if (!$('settings-form')) return;
  const ready = !!(state.holding_valid && hasGoodRead());
  const polling = isPolling();
  const form = $('settings-form');
  form.querySelectorAll('input,select,button').forEach(el => { el.disabled = !ready || !polling || settingsBusy; });
  if (!ready) {
    setText('settings-note', 'Settings stay locked until the inverter returns its current holding registers.');
    return;
  }
  if (!polling) {
    setText('settings-note', 'Start polling before changing inverter settings.');
    return;
  }
  const hd = state.holding || [];
  const lithium = hd[39] === 3;
  setText('set-bat-low-unit', lithium ? 'switch (%)' : 'switch (V)');
  $('set-bat-low').step = lithium ? '1' : '0.1';
  $('set-bat-low').min = lithium ? '5' : '20';
  $('set-bat-low').max = lithium ? '100' : '64';
  if (settingsDirty || editing('settings-form') || settingsBusy) {
    setText('settings-note', 'Unsaved changes are not overwritten by live reads.');
    return;
  }
  $('set-output-enable').value = String(hd[0] === 0x0100 ? 256 : 0);
  $('set-output-config').value = String(hd[1] ?? 0);
  $('set-charge-config').value = String(hd[2] ?? 0);
  $('set-battery-type').value = String(hd[39] ?? 0);
  $('set-max-charge').value = String(hd[34] ?? 0);
  $('set-ac-charge').value = String(hd[38] ?? 0);
  $('set-bulk').value = ((hd[35] || 0) / 10).toFixed(1);
  $('set-float').value = ((hd[36] || 0) / 10).toFixed(1);
  $('set-bat-low').value = lithium ? String(hd[37] ?? 0) : ((hd[37] || 0) / 10).toFixed(1);
  const userDefined = hd[39] === 2 || hd[39] === 4;
  setText('settings-note', userDefined
    ? 'Bulk and float voltages apply to user-defined battery types. Battery type can be changed only in standby.'
    : 'Bulk and float voltages are used when the battery type is user-defined. Battery type can be changed only in standby.');
}

async function saveSettings(){
  if (!$('settings-form') || settingsBusy) return;
  const hd = state.holding || [];
  const changes = settingsPayload().filter(item => {
    if (!Number.isFinite(item.value)) return false;
    return item.value !== (hd[item.addr] ?? 0);
  });
  if (!changes.length) {
    setText('settings-status', 'No settings changed.');
    return;
  }
  const summary = changes.map(item => item.label).join(', ');
  if (!confirm('Write these inverter settings now?\n' + summary)) return;
  settingsBusy = true;
  renderSettings();
  const failed = [];
  for (const item of changes) {
    setText('settings-status', 'Writing ' + item.label + '…');
    try {
      const r = await fetch('/write?addr=' + item.addr + '&value=' + item.value, {method:'POST'});
      const body = await r.json().catch(() => null);
      if (!r.ok || !body || !body.ok) {
        failed.push(item.label + ': ' + ((body && body.error) || 'write failed'));
        break;
      }
    } catch (e) {
      failed.push(item.label + ': dashboard lost contact with the device');
      break;
    }
  }
  settingsBusy = false;
  if (failed.length) {
    setText('settings-status', failed[0]);
  } else {
    settingsDirty = false;
    setText('settings-status', 'Settings written. Waiting for the inverter to confirm them.');
  }
  await pollAll();
}

function renderTables(){
  if (!$('register-tbody')) return;
  const search = ($('register-search')?.value || '').toLowerCase();
  const showDecoded = $('btn-decoded')?.getAttribute('aria-pressed') !== 'false';
  const tbody = $('register-tbody');
  const arr = currentTab === 'input' ? (state.input || []) : (state.holding || []);
  const max = currentTab === 'input' ? 98 : 45;
  let html = '', count = 0;
  for (let i = 0; i < max; i++) {
    const raw = arr[i] ?? 0;
    const name = currentTab === 'input' ? (NAMES[i] || ('Input ' + i)) : (HOLD_NAMES[i] || ('Holding ' + i));
    const decoded = decodeValue(i, raw, currentTab === 'holding');
    const unit = currentTab === 'input' ? (UNITS[i] || '') : '';
    const row = [String(i), chunkOf(i), String(raw), name, decoded].join(' ').toLowerCase();
    if (search && !row.includes(search)) continue;
    count++;
    html += `<tr><td><b>${i}</b></td><td>${currentTab === 'input' ? chunkOf(i) : '—'}</td><td>${raw}</td>${showDecoded ? `<td>${decoded}</td>` : '<td>—</td>'}<td>${unit}</td><td>${name}</td></tr>`;
  }
  tbody.innerHTML = html || '<tr><td colspan="6">No registers match.</td></tr>';
  const mode = dataMode();
  setText('register-count', `${count} rows` + (mode === 'empty' || mode === 'offline' ? ' · no successful inverter read yet' : mode === 'stale' ? ' · last good reading' : ''));
}

function renderDashBms(){
  if (!$('dash-bms-status')) return;
  const j = state.jk || {};
  const status = j.enabled === false ? 'Disabled' : (j.online ? 'Connected' : (j.connected ? 'Connecting' : 'Not connected'));
  setText('dash-bms-status', status);
  if ($('dash-bms-status')) {
    $('dash-bms-status').className = 'status-badge ' + (j.online ? 'ok' : (j.enabled === false ? 'warn' : 'bad'));
  }
  setText('dash-bms-mac', j.mac ? ((j.name ? j.name + ' · ' : '') + j.mac) : 'No BMS selected');
  const grid = $('dash-bms-cell-grid');
  if (!j.online) {
    ['dash-bms-soc','dash-bms-remain','dash-bms-cells','dash-bms-v','dash-bms-a','dash-bms-w','dash-bms-amps','dash-bms-flow','dash-bms-flow-w','dash-bms-avg','dash-bms-delta','dash-bms-min','dash-bms-max','dash-bms-mos','dash-bms-charge','dash-bms-discharge','dash-bms-errors','dash-bms-age'].forEach(id => setText(id, '—'));
    if ($('dash-bms-flow')) $('dash-bms-flow').className = 'status-badge';
    setText('dash-bms-note', j.enabled === false ? 'JK-BMS monitoring is off. Connect a battery on the JK-BMS page.' : 'The JK-BMS is not sending live data.');
    if (grid) grid.innerHTML = '<span class="muted">No cell voltages yet.</span>';
    return;
  }
  const count = Math.min(Number(j.cell_count) || 0, (j.cell_voltages || []).length);
  const cells = (j.cell_voltages || []).slice(0, count || (j.cell_voltages || []).length);
  let minI = 0, maxI = 0;
  cells.forEach((v, i) => {
    if (v < cells[minI]) minI = i;
    if (v > cells[maxI]) maxI = i;
  });
  setText('dash-bms-soc', j.soc ?? '—');
  setText('dash-bms-remain', Number(j.remaining_capacity_ah || 0).toFixed(1));
  setText('dash-bms-cells', j.cell_count ?? '—');
  setText('dash-bms-v', Number(j.battery_voltage || 0).toFixed(2));
  setText('dash-bms-a', Number(j.battery_current || 0).toFixed(2));
  const packW = (j.battery_power && Math.abs(j.battery_power) > 0.05)
    ? j.battery_power
    : ((j.battery_voltage || 0) * (j.battery_current || 0));
  setText('dash-bms-w', Number(packW).toFixed(0));
  const amps = Number(j.battery_current || 0);
  setText('dash-bms-amps', amps.toFixed(2));
  setText('dash-bms-flow-w', Number(packW).toFixed(0));
  const flow = $('dash-bms-flow');
  if (amps > 0.2) {
    setText('dash-bms-flow', 'Charging');
    if (flow) flow.className = 'status-badge ok';
  } else if (amps < -0.2) {
    setText('dash-bms-flow', 'Discharging');
    if (flow) flow.className = 'status-badge warn';
  } else {
    setText('dash-bms-flow', 'Idle');
    if (flow) flow.className = 'status-badge';
  }
  setText('dash-bms-avg', Number(j.avg_cell_voltage || 0).toFixed(3));
  setText('dash-bms-delta', Number(j.delta_cell_voltage || 0).toFixed(3));
  setText('dash-bms-min', cells.length ? ((minI + 1) + ' · ' + cells[minI].toFixed(3) + ' V') : '—');
  setText('dash-bms-max', cells.length ? ((maxI + 1) + ' · ' + cells[maxI].toFixed(3) + ' V') : '—');
  setText('dash-bms-mos', Number(j.mos_temp || 0).toFixed(1));
  setText('dash-bms-charge', j.charge_mosfet ? 'on' : 'off');
  setText('dash-bms-discharge', j.discharge_mosfet ? 'on' : 'off');
  setText('dash-bms-errors', '0x' + Number(j.errors || 0).toString(16).padStart(8, '0'));
  setText('dash-bms-age', ageText(j.last_update_ms));
  setText('dash-bms-note', '');
  if (grid) {
    grid.innerHTML = cells.length
      ? cells.map((v, i) => `<div class="bms-cell${i === minI ? ' min' : ''}${i === maxI ? ' max' : ''}"><span class="n">Cell ${i + 1}${i === minI ? ' min' : ''}${i === maxI ? ' max' : ''}</span><span class="v">${Number(v).toFixed(3)} V</span></div>`).join('')
      : '<span class="muted">No cell voltages yet.</span>';
  }
}

function renderJk(){
  const j = state.jk || {};
  if (!$('jk-summary-status')) return;
  const jkStatus = j.enabled === false ? 'Disabled' : (j.online ? 'Connected' : (j.connected ? 'Connecting' : 'Not connected'));
  setText('jk-summary-status', jkStatus);
  setText('jk-summary-mac', j.mac || '—');
  const disconnectBtn = $('btn-jk-disconnect');
  if (disconnectBtn) disconnectBtn.disabled = j.enabled === false && !j.connected;
  if ($('jk-mac') && j.mac && !editing('jk-form') && !$('jk-mac').value) $('jk-mac').value = j.mac;
  setText('jk-summary-cells', j.cell_count ?? '—');
  setText('jk-summary-soc', j.online ? ((j.soc ?? '—') + '%') : '—');
  setText('jk-summary-power', j.online ? `${(j.battery_voltage || 0).toFixed(2)} V · ${(j.battery_current || 0).toFixed(2)} A` : '—');
  setText('jk-summary-avg', j.online ? `${(j.avg_cell_voltage || 0).toFixed(3)} V / Δ ${(j.delta_cell_voltage || 0).toFixed(3)} V` : '—');
  setText('jk-summary-mos', j.online ? ((j.mos_temp || 0).toFixed(1) + ' °C') : '—');
  setText('jk-summary-errors', j.online ? ('0x' + Number(j.errors || 0).toString(16).padStart(8, '0')) : '—');
  const cells = (j.cell_voltages || []).map((v, i) => ({voltage:v, resistance:(j.cell_resistances || [])[i] || 0}));
  const tbody = $('jk-cells');
  if (tbody) {
    if (!j.online || !cells.length) {
      tbody.innerHTML = j.enabled === false
        ? '<tr><td colspan="6">JK-BMS monitoring is disabled. Connect a BMS to turn it back on.</td></tr>'
        : '<tr><td colspan="6">No BMS data yet. Scan and connect a JK-BMS to see cell voltages.</td></tr>';
    } else {
      const maxC = cells.reduce((a, c, i) => c.voltage > a.v ? {i:i+1, v:c.voltage} : a, {i:1, v:0});
      const minC = cells.reduce((a, c, i) => c.voltage < a.v ? {i:i+1, v:c.voltage} : a, {i:1, v:999});
      tbody.innerHTML = cells.map((c, idx) => `<tr><td>${idx + 1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx + 1 === maxC.i ? 'MAX' : idx + 1 === minC.i ? 'MIN' : ''}</td><td>${j.charge_mosfet ? 'ON' : 'OFF'} / ${j.discharge_mosfet ? 'ON' : 'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    }
  }
  if (j.online) setText('jk-settings', `Cells ${j.cell_count}, max charge ${j.max_charge_current} A, max discharge ${j.max_discharge_current} A`);
  renderJkConfig(j);
}

const JK_CONFIG_FIELDS = [
  ['charging', 'jk-cfg-charge', 'charge_enabled', 'switch'],
  ['discharging', 'jk-cfg-discharge', 'discharge_enabled', 'switch'],
  ['balancer', 'jk-cfg-balancer', 'balancer_enabled', 'switch'],
  ['heating', 'jk-cfg-heating', 'heating_enabled', 'switch'],
  ['disable_temp_sensors', 'jk-cfg-temp-sensors', 'disable_temp_sensors', 'switch'],
  ['display_always_on', 'jk-cfg-display', 'display_always_on', 'switch'],
  ['smart_sleep', 'jk-cfg-sleep', 'smart_sleep_enabled', 'switch'],
  ['disable_pcl', 'jk-cfg-pcl', 'disable_pcl_module', 'switch'],
  ['timed_stored_data', 'jk-cfg-stored', 'timed_stored_data', 'switch'],
  ['charging_float_mode', 'jk-cfg-float-mode', 'charging_float_mode', 'switch'],
  ['emergency_button', 'jk-cfg-emerg-btn', 'emergency_button_trigger', 'switch'],
  ['dry_contact', 'jk-cfg-dry', 'dry_contact_intermittent', 'switch'],
  ['discharge_ocp2', 'jk-cfg-ocp2', 'discharge_ocp2_enabled', 'switch'],
  ['discharge_ocp3', 'jk-cfg-ocp3', 'discharge_ocp3_enabled', 'switch'],
  ['gps_lock_charging', 'jk-cfg-gps-chg', 'gps_locked_charging', 'switch'],
  ['gps_lock_discharging', 'jk-cfg-gps-dis', 'gps_locked_discharging', 'switch'],
  ['emergency', 'jk-cfg-emergency', 'emergency_enabled', 'switch'],
  ['cell_count', 'jk-cfg-cells', 'cell_count', 'int'],
  ['capacity_ah', 'jk-cfg-capacity', 'nominal_capacity_ah', 'number'],
  ['power_off', 'jk-cfg-poff', 'power_off_voltage', 'number'],
  ['precharge_s', 'jk-cfg-precharge', 'precharge_time_s', 'int'],
  ['rebulk_soc', 'jk-cfg-rebulk', 'rebulk_soc', 'int'],
  ['cell_uvp', 'jk-cfg-uvp', 'cell_uvp', 'number'],
  ['cell_uvpr', 'jk-cfg-uvpr', 'cell_uvpr', 'number'],
  ['cell_ovp', 'jk-cfg-ovp', 'cell_ovp', 'number'],
  ['cell_ovpr', 'jk-cfg-ovpr', 'cell_ovpr', 'number'],
  ['soc100', 'jk-cfg-soc100', 'soc100_voltage', 'number'],
  ['soc0', 'jk-cfg-soc0', 'soc0_voltage', 'number'],
  ['rcv', 'jk-cfg-rcv', 'request_charge_voltage', 'number'],
  ['rfv', 'jk-cfg-rfv', 'request_float_voltage', 'number'],
  ['rcv_time', 'jk-cfg-rcv-time', 'request_charge_time_h', 'number'],
  ['rfv_time', 'jk-cfg-rfv-time', 'request_float_time_h', 'number'],
  ['max_charge_a', 'jk-cfg-chg-a', 'max_charge_current', 'number'],
  ['max_discharge_a', 'jk-cfg-dis-a', 'max_discharge_current', 'number'],
  ['max_balance_a', 'jk-cfg-bal-a', 'max_balance_current', 'number'],
  ['balance_trigger', 'jk-cfg-bal-trig', 'balance_trigger', 'number'],
  ['balance_start', 'jk-cfg-bal-start', 'balance_start', 'number'],
  ['charge_otp', 'jk-cfg-cotp', 'charge_otp', 'number'],
  ['charge_otpr', 'jk-cfg-cotpr', 'charge_otpr', 'number'],
  ['discharge_otp', 'jk-cfg-dotp', 'discharge_otp', 'number'],
  ['discharge_otpr', 'jk-cfg-dotpr', 'discharge_otpr', 'number'],
  ['charge_utp', 'jk-cfg-cutp', 'charge_utp', 'number'],
  ['charge_utpr', 'jk-cfg-cutpr', 'charge_utpr', 'number'],
  ['discharge_utp', 'jk-cfg-dutp', 'discharge_utp', 'int'],
  ['discharge_utpr', 'jk-cfg-dutpr', 'discharge_utpr', 'int'],
  ['mosfet_otp', 'jk-cfg-motp', 'mosfet_otp', 'number'],
  ['mosfet_otpr', 'jk-cfg-motpr', 'mosfet_otpr', 'number'],
  ['charge_ocp_delay', 'jk-cfg-cocp-delay', 'charge_ocp_delay_s', 'int'],
  ['charge_ocp_recovery', 'jk-cfg-cocp-rec', 'charge_ocp_recovery_s', 'int'],
  ['discharge_ocp_delay', 'jk-cfg-docp-delay', 'discharge_ocp_delay_s', 'int'],
  ['discharge_ocp_recovery', 'jk-cfg-docp-rec', 'discharge_ocp_recovery_s', 'int'],
  ['scp_delay', 'jk-cfg-scp-delay', 'scp_delay_us', 'int'],
  ['scp_recovery', 'jk-cfg-scp-rec', 'scp_recovery_s', 'int'],
  ['heating_start', 'jk-cfg-heat-start', 'heating_start_temp', 'int'],
  ['heating_stop', 'jk-cfg-heat-stop', 'heating_stop_temp', 'int'],
  ['smart_sleep_v', 'jk-cfg-sleep-v', 'smart_sleep_voltage', 'number'],
  ['smart_sleep_h', 'jk-cfg-sleep-h', 'smart_sleep_hours', 'int'],
  ['emergency_min', 'jk-cfg-emerg-min', 'emergency_duration_min', 'int']
];

function jkCommandSupported(j, cmd){
  if (!j.device_info_valid || !j.commands || j.commands.length < 64) return true;
  const index = cmd >> 3;
  const bit = cmd & 7;
  const byte = parseInt(j.commands.substr(index * 2, 2), 16);
  return Number.isFinite(byte) && (byte & (1 << bit)) !== 0;
}

function applyJkCommandVisibility(j){
  document.querySelectorAll('[data-jk-cmd]').forEach(el => {
    const cmd = parseInt(el.getAttribute('data-jk-cmd'), 16);
    el.hidden = !jkCommandSupported(j, cmd);
  });
  document.querySelectorAll('.jk-config-group').forEach(group => {
    const fields = [...group.querySelectorAll('label')];
    group.hidden = fields.length > 0 && fields.every(label => label.hidden);
  });
}

function jkSoftwareMajor(j){
  return parseInt(String(j.sw || ''), 10) || 0;
}

function renderJkConfig(j){
  const form = $('jk-config-form');
  if (!form) return;
  const ready = !!(j.online && j.settings_valid && j.device_info_valid && jkSoftwareMajor(j) >= 11);
  applyJkCommandVisibility(j);
  form.querySelectorAll('input,button').forEach(el => { el.disabled = !ready || jkConfigBusy; });
  if (!ready) {
    jkConfigDirty = false;
    if (j.enabled === false) setText('jk-config-status', 'Connect the JK-BMS to change its configuration.');
    else if (j.online && j.settings_valid && j.sw && jkSoftwareMajor(j) < 11) setText('jk-config-status', 'Configuration writes need JK-BMS software 11 or newer.');
    else setText('jk-config-status', 'Configuration appears after the BMS settings and device info are read.');
    return;
  }
  if (jkConfigDirty || editing('jk-config-form') || jkConfigBusy) {
    if (!jkConfigBusy) setText('jk-config-status', 'Unsaved changes are not overwritten by live reads.');
    return;
  }
  JK_CONFIG_FIELDS.forEach(([key, id, prop, kind]) => {
    const el = $(id);
    if (!el || el.closest('label')?.hidden) return;
    if (kind === 'switch') el.checked = !!j[prop];
    else if (j[prop] != null) el.value = j[prop];
  });
  setText('jk-config-status', 'Loaded from the BMS. Save writes only the values you change.');
}

let jkConfigBusy = false;
let jkConfigDirty = false;

async function saveJkConfig(event){
  event.preventDefault();
  const j = state.jk || {};
  if (!j.settings_valid) return;
  const changes = [];
  for (const [key, id, prop, kind] of JK_CONFIG_FIELDS) {
    const el = $(id);
    if (!el || el.closest('label')?.hidden || el.closest('.jk-config-group')?.hidden) continue;
    const isSwitch = kind === 'switch';
    const next = isSwitch ? (el.checked ? 1 : 0) : Number(el.value);
    const prev = isSwitch ? (j[prop] ? 1 : 0) : Number(j[prop]);
    if (!Number.isFinite(next)) {
      setText('jk-config-status', 'Enter a valid number for every setting.');
      return;
    }
    if (kind === 'int' && !Number.isInteger(next)) {
      setText('jk-config-status', 'Whole-number settings cannot include a fraction.');
      return;
    }
    const tolerance = kind === 'int' || isSwitch ? 0 : 0.0005;
    if (Math.abs(next - prev) > tolerance) changes.push([key, next, prev]);
  }
  if (!changes.length) {
    jkConfigDirty = false;
    setText('jk-config-status', 'No configuration changes to save.');
    return;
  }
  const risky = changes.some(([key, next]) => ((key === 'charging' || key === 'discharging') && next === 0) || key === 'cell_count' || key === 'capacity_ah' || key === 'emergency' || key === 'disable_temp_sensors' || key === 'disable_pcl' || key === 'gps_lock_charging' || key === 'gps_lock_discharging');
  if (risky && !confirm('This changes JK-BMS protection, power switches, or emergency mode. Continue?')) return;
  jkConfigBusy = true;
  renderJkConfig(j);
  let error = '';
  try {
    for (const [key, next] of changes) {
      const response = await fetch('/jk_bms_config?key=' + encodeURIComponent(key) + '&value=' + encodeURIComponent(next), {method:'POST'});
      const body = await response.json().catch(() => null);
      if (!response.ok || !body || !body.ok) {
        error = (body && body.error) || 'The BMS did not accept that setting.';
        return;
      }
      await new Promise(resolve => setTimeout(resolve, 250));
    }
    jkConfigDirty = false;
  } finally {
    jkConfigBusy = false;
    await new Promise(resolve => setTimeout(resolve, 800));
    for (let i = 0; i < 8 && pollBusy; i++) await new Promise(resolve => setTimeout(resolve, 150));
    await pollAll();
    setText('jk-config-status', error || 'Configuration written. Waiting for the BMS to report the new values.');
  }
}

function renderMqtt(){
  const m = state.mqtt || {};
  if (!$('mqtt-host')) return;
  const mqttLabel = m.connected ? 'Connected' : (m.enabled ? 'Connecting' : 'Not configured');
  setText('mqtt-status', mqttLabel);
  setHtml('mqtt-card-status', 'MQTT: <b>' + mqttLabel + '</b>');
  if ($('mqtt-log') && !mqttLogHold) {
    setText('mqtt-log', m.connected ? 'Connected to the broker.' : (m.enabled ? 'Connecting to the broker…' : 'MQTT is disconnected.'));
  }
  if (!editing('mqtt-form')) {
    if (m.host) $('mqtt-host').value = m.host;
    if (m.port) $('mqtt-port').value = m.port;
    if (m.user) $('mqtt-user').value = m.user;
    if (m.growatt_topic) $('mqtt-topic').value = m.growatt_topic;
    if (m.jk_bms_topic) $('mqtt-jk-topic').value = m.jk_bms_topic;
  }
  const d = $('btn-mqtt-disconnect'); if (d) d.disabled = !m.connected;
}

function renderWifi(){
  const w = state.wifi || {};
  if (!$('wifi-current')) return;
  setText('wifi-mode', w.mode || '—');
  setText('wifi-sta', w.sta_connected ? ('Connected ' + w.sta_ip) : 'Not connected');
  setText('wifi-current', w.sta_ssid ? `Home Wi-Fi: ${w.sta_ssid}` : `Access point: ${w.ap_ssid || 'ESPGrowatt-Test'} · 192.168.4.1`);
  if (!editing('wifi-form')) {
    if (w.sta_ssid && $('wifi-ssid')) $('wifi-ssid').value = w.sta_ssid;
    const e = $('wifi-enabled'); if (e) e.checked = !!w.sta_enabled;
    if (w.ap_channel && $('wifi-channel')) $('wifi-channel').value = w.ap_channel;
    if (w.ap_max_sta && $('wifi-max-sta')) $('wifi-max-sta').value = w.ap_max_sta;
  }
}

function renderDiag(){
  if (!$('diag-req')) return;
  setText('diag-error', plainError(state.last_error) || 'None');
  setText('diag-req', state.last_request_hex || '—');
  setText('diag-resp', state.last_response_hex || '—');
  setText('log-stream', (state.log || []).slice(0, 12).join('\n') || 'No log lines yet.');
}

function renderAll(){
  renderBanner();
  renderMetrics();
  renderDashBms();
  renderControls();
  renderTables();
  renderJk();
  renderMqtt();
  renderWifi();
  renderDiag();
}

async function pollAll(){
  if (pollBusy || settingsBusy) return;
  pollBusy = true;
  try {
    const s = await fetchJson('/status.json');
    if (s) { state = Object.assign(state, s); fetchFailed = false; }
    else fetchFailed = true;
    if ($('jk-summary-status') || $('dash-bms-status')) {
      const jk = await fetchJson('/jk_bms');
      if (jk) state.jk = jk;
    }
    if ($('mqtt-host')) {
      const mqtt = await fetchJson('/mqtt_status');
      if (mqtt) state.mqtt = mqtt;
    }
    if ($('wifi-current')) {
      const wifi = await fetchJson('/wifi_status');
      if (wifi) state.wifi = wifi;
    }
    if ($('wifi-scan-results')) await renderWifiScan();
    const ver = await fetchJson('/version');
    if (ver && ver.ui) document.querySelectorAll('.fw-version').forEach(el => { el.textContent = ver.ui; });
    if ($('diag-version') && ver) setText('diag-version', (ver.ui || ver.version) + ' · ' + ver.partition);
    if ($('jk-scan-devices')) await renderScan();
    renderAll();
  } finally {
    pollBusy = false;
  }
}

async function renderWifiScan(){
  const j = await fetchJson('/wifi_scan');
  if (!j) return;
  const scanning = !!j.scanning;
  const count = j.count || 0;
  const detail = scanning ? 'running' : (count ? (count + ' found') : (j.error || 'idle'));
  setHtml('wifi-scan-status', 'Scan: <b>' + esc(detail) + '</b>');
  const btn = $('btn-wifi-scan');
  if (btn) btn.disabled = scanning;
  const tb = $('wifi-scan-results');
  if (!tb) return;
  const networks = j.networks || [];
  const key = (scanning ? '1' : '0') + '|' + networks.map(n => [n.bssid, n.ssid, n.rssi, n.channel, n.auth].join(':')).join('|');
  if (key === wifiScanKey) return;
  wifiScanKey = key;
  tb.innerHTML = networks.map((n, i) => {
    const name = n.ssid ? n.ssid : '(hidden)';
    const use = n.ssid ? `<button class="btn" data-wifi-use="${i}">Use</button>` : '';
    return `<tr><td>${esc(name)}</td><td>${n.rssi} dBm</td><td>${n.channel}</td><td>${esc(n.auth || '—')}</td><td>${use}</td></tr>`;
  }).join('') || '<tr><td colspan="5">No scan results yet. Start a scan to list nearby networks.</td></tr>';
  tb.querySelectorAll('[data-wifi-use]').forEach(b => b.addEventListener('click', () => {
    const match = networks[+b.dataset.wifiUse];
    if (!match || !match.ssid || !$('wifi-ssid')) return;
    $('wifi-ssid').value = match.ssid;
    wifiOpenNetwork = !!match.open;
    if ($('wifi-enabled')) $('wifi-enabled').checked = true;
    const pass = $('wifi-password');
    if (pass) {
      pass.value = '';
      pass.placeholder = wifiOpenNetwork ? 'Open network, no password needed' : 'Enter the network password';
      if (!wifiOpenNetwork) pass.focus();
    }
  }));
}

async function renderScan(){
  const j = await fetchJson('/jk_bms_scan');
  if (!j) return;
  setHtml('jk-scan-status', 'Scan: <b>' + (j.scanning ? 'running' : 'idle') + '</b> · ' + j.count + ' found');
  const tb = $('jk-scan-devices');
  if (!tb) return;
  tb.innerHTML = (j.devices || []).sort((a, b) => b.rssi - a.rssi).map(d => `<tr><td>${d.mac}</td><td>${d.name || '—'}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0 ? 'yes' : 'no'}</td><td><button class="btn" data-connect="${d.index}">Connect</button></td></tr>`).join('') || '<tr><td colspan="5">No BLE devices found yet. Start a scan to look for a JK-BMS.</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b => b.addEventListener('click', async () => {
    await fetch('/jk_bms_scan_connect?index=' + b.dataset.connect, {method:'POST'});
    const match = (j.devices || []).find(d => d.index === +b.dataset.connect);
    if (match && $('jk-mac')) $('jk-mac').value = match.mac;
    await renderScan();
    pollAll();
  }));
}

document.querySelectorAll('.tab').forEach(btn => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.tab').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    currentTab = btn.dataset.tab;
    renderTables();
  });
});
if ($('register-search')) $('register-search').addEventListener('input', renderTables);
if ($('btn-decoded')) $('btn-decoded').addEventListener('click', e => {
  const on = e.target.getAttribute('aria-pressed') === 'true';
  e.target.setAttribute('aria-pressed', String(!on));
  e.target.textContent = `Show decoded: ${!on ? 'on' : 'off'}`;
  renderTables();
});
if ($('btn-export-input')) $('btn-export-input').addEventListener('click', () => {
  const csv = ['index,raw,decoded,unit,name'].concat((state.input || []).map((v, i) => `${i},${v},${decodeValue(i, v)},${UNITS[i] || ''},${NAMES[i] || 'Input ' + i}`)).join('\n');
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([csv], {type:'text/csv'})); a.download = 'growatt-input.csv'; a.click();
});
if ($('btn-export-holding')) $('btn-export-holding').addEventListener('click', () => {
  const csv = ['index,raw,decoded,name'].concat((state.holding || []).map((v, i) => `${i},${v},${decodeValue(i, v, true)},${HOLD_NAMES[i] || 'Holding ' + i}`)).join('\n');
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([csv], {type:'text/csv'})); a.download = 'growatt-holding.csv'; a.click();
});

if ($('settings-form')) {
  $('settings-form').addEventListener('input', () => { settingsDirty = true; });
  $('settings-form').addEventListener('change', () => { settingsDirty = true; });
  $('settings-form').addEventListener('submit', e => { e.preventDefault(); saveSettings(); });
}
if ($('btn-poll-now')) $('btn-poll-now').addEventListener('click', async () => { await post('/poll'); pollAll(); });
if ($('btn-start')) $('btn-start').addEventListener('click', async () => { await post('/poll_start'); pollAll(); });
if ($('btn-stop')) $('btn-stop').addEventListener('click', async () => { await post('/poll_stop'); pollAll(); });
if ($('poll-interval')) $('poll-interval').addEventListener('change', async e => { await post('/poll_interval?interval=' + e.target.value); pollAll(); });
async function rebootDevice(statusId){
  if (!confirm('Reboot the ESP? The dashboard will drop for a few seconds.')) return;
  if (statusId) setText(statusId, 'Rebooting…');
  await post('/reset');
}
if ($('btn-reset')) $('btn-reset').addEventListener('click', async () => { await rebootDevice(); });
if ($('btn-reboot')) $('btn-reboot').addEventListener('click', async () => { await rebootDevice('reboot-status'); });
if ($('ota-form')) $('ota-form').addEventListener('submit', async e => {
  e.preventDefault();
  const f = $('ota-file').files[0];
  if (!f) { setText('ota-status', 'Choose a .bin firmware file first.'); return; }
  if (!confirm('Upload firmware and reboot the device?')) return;
  setText('ota-status', 'Uploading… keep this page open.');
  const buf = await f.arrayBuffer();
  try {
    const r = await fetch('/ota', {method:'POST', body:buf});
    setText('ota-status', r.ok ? 'Upload finished. The device is rebooting.' : 'Upload failed.');
  } catch (err) {
    setText('ota-status', 'Upload failed. Reconnect to the device and check Diagnostics.');
  }
});
if ($('btn-raw')) $('btn-raw').addEventListener('click', async () => { setText('diag-action', 'Capturing raw bytes…'); await post('/raw'); await pollAll(); setText('diag-action', 'Raw capture finished.'); });
if ($('btn-raw-all')) $('btn-raw-all').addEventListener('click', async () => {
  if (!confirm('Run a longer raw scan? Polling pauses until it finishes.')) return;
  setText('diag-action', 'Running raw scan…');
  await post('/raw_all');
  await pollAll();
  setText('diag-action', 'Raw scan finished.');
});
if ($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click', async () => {
  if (!confirm('Run the baud sweep? This takes a while and pauses inverter polling.')) return;
  setText('diag-action', 'Running baud sweep…');
  await post('/raw_baud_all');
  await pollAll();
  setText('diag-action', 'Baud sweep finished.');
});

async function saveMqtt(){
  if (!$('mqtt-host')) return;
  const params = {
    host: $('mqtt-host').value,
    port: $('mqtt-port').value,
    user: $('mqtt-user').value,
    growatt_topic: $('mqtt-topic').value,
    jk_topic: $('mqtt-jk-topic').value,
    use_tls: $('mqtt-tls').checked ? '1' : '0'
  };
  if ($('mqtt-pass').value) params.password = $('mqtt-pass').value;
  await fetch('/mqtt_config?' + new URLSearchParams(params), {method:'POST'});
  mqttLogHold = true;
  setText('mqtt-log', 'MQTT settings saved.');
  pollAll();
  setTimeout(() => { mqttLogHold = false; }, 4000);
}
if ($('mqtt-form')) $('mqtt-form').addEventListener('submit', e => { e.preventDefault(); saveMqtt(); });
if ($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click', saveMqtt);
if ($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click', async () => {
  mqttLogHold = false;
  setText('mqtt-log', 'Connecting to the broker…');
  const ok = await post('/mqtt_connect');
  if (!ok) setText('mqtt-log', 'Could not start the MQTT connection.');
  pollAll();
});
if ($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click', async () => {
  await post('/mqtt_disconnect');
  mqttLogHold = true;
  setText('mqtt-log', 'MQTT disconnected.');
  pollAll();
  setTimeout(() => { mqttLogHold = false; }, 4000);
});

if ($('wifi-form')) $('wifi-form').addEventListener('submit', async e => {
  e.preventDefault();
  const sta = $('wifi-enabled').checked;
  const msg = sta
    ? 'Save Wi-Fi and reboot? If the home network join fails, reconnect to ESPGrowatt-Test and open http://192.168.4.1'
    : 'Save access-point settings and reboot? Reconnect to ESPGrowatt-Test and open http://192.168.4.1';
  if (!confirm(msg)) return;
  const params = {
    ssid: $('wifi-ssid').value,
    channel: $('wifi-channel').value,
    max_sta: $('wifi-max-sta').value,
    enabled: sta ? '1' : '0'
  };
  if (wifiOpenNetwork) params.open = '1';
  else if ($('wifi-password').value) params.password = $('wifi-password').value;
  setText('wifi-save-status', 'Saving and rebooting…');
  await fetch('/wifi_config?' + new URLSearchParams(params), {method:'POST'});
});

if ($('btn-wifi-scan')) $('btn-wifi-scan').addEventListener('click', async () => {
  setHtml('wifi-scan-status', 'Scan: <b>running</b>');
  const btn = $('btn-wifi-scan');
  if (btn) btn.disabled = true;
  try {
    await fetch('/wifi_scan_start', {method:'POST'});
  } catch (err) {
    /* The SoftAP can drop briefly while the radio scans. */
  }
  await renderWifiScan();
});
if ($('wifi-ssid')) $('wifi-ssid').addEventListener('input', () => { wifiOpenNetwork = false; });

if ($('btn-jk-scan')) $('btn-jk-scan').addEventListener('click', async () => { await post('/jk_bms_scan_start'); renderScan(); });
if ($('btn-jk-scan-stop')) $('btn-jk-scan-stop').addEventListener('click', async () => { await post('/jk_bms_scan_stop'); renderScan(); });
if ($('jk-form')) $('jk-form').addEventListener('submit', async e => {
  e.preventDefault();
  await fetch('/jk_bms_connect?mac=' + encodeURIComponent($('jk-mac').value), {method:'POST'});
  pollAll();
});
if ($('btn-jk-disconnect')) $('btn-jk-disconnect').addEventListener('click', async () => {
  await post('/jk_bms_disconnect');
  setText('jk-action', 'JK-BMS disconnected and disabled. Connect again to turn monitoring back on.');
  pollAll();
});
if ($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click', async () => { await post('/jk_settings'); pollAll(); });
if ($('btn-jk-info')) $('btn-jk-info').addEventListener('click', async () => { await post('/jk_info'); pollAll(); });
if ($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click', pollAll);
if ($('jk-config-form')) {
  $('jk-config-form').addEventListener('input', () => { jkConfigDirty = true; });
  $('jk-config-form').addEventListener('change', () => { jkConfigDirty = true; });
  $('jk-config-form').addEventListener('submit', saveJkConfig);
}

markNav();
pollAll();
setInterval(pollAll, 2000);
