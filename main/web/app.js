function tt(key, vars){ return (typeof t === 'function') ? t(key, vars) : key; }
let state = {polling_enabled:true,modbus_online:false,poll_count:0,failure_count:0,last_poll_ms:0,last_error:'',input:[],holding:[],log:[],wifi_mode:'AP',jk:{},mqtt:null,syslog:null};
let currentTab = 'input';
let pollBusy = false;
let fetchFailed = false;
let wifiOpenNetwork = false;
let wifiScanKey = '';
let mqttLogHold = false;

const NAMES = {0:'System Status',1:'PV1 voltage',2:'PV2 voltage',3:'PV1 power high',4:'PV1 power low',5:'PV2 power high',6:'PV2 power low',7:'PV1 current',8:'PV2 current',9:'Load power high',10:'Load power low',11:'Output VA high',12:'Output VA low',13:'AC charge power high',14:'AC charge power low',17:'Battery voltage',18:'Battery SOC',20:'Grid voltage',21:'Grid frequency',22:'Output voltage',23:'Output frequency',24:'Output DC voltage',25:'Inverter temperature',26:'DC-DC temperature',27:'Load percent',30:'Runtime high',31:'Runtime low',32:'Buck1 temperature',34:'AC output current',35:'Inverter current',36:'AC input power high',37:'AC input power low',40:'Fault code',41:'Warning bit',42:'Warning bit high',43:'Warning value',44:'DTC',48:'PV today high',49:'PV today low',50:'PV total high',51:'PV total low',68:'AC charge current',77:'Battery power high',78:'Battery power low',81:'MPPT fan',82:'Inverter fan'};
const UNITS = {1:'V',2:'V',7:'A',8:'A',17:'V',18:'%',20:'V',21:'Hz',22:'V',23:'Hz',24:'V',25:'°C',26:'°C',27:'%',32:'°C',34:'A',35:'A',68:'A'};
const HOLD_NAMES = {0:'AC output',1:'Output source priority',2:'Charger source priority',3:'AC output start hour',4:'AC output end hour',5:'Utility charging start hour',6:'Utility charging end hour',7:'PV input mode',8:'AC input voltage range',15:'LCD language',18:'Output voltage',19:'Output frequency',20:'Auto restart when overload occurs',21:'Auto restart when over temperature occurs',22:'Alarm control',30:'Address setting',34:'Maximum charging current',35:'C.V. charging voltage',36:'Floating charging voltage',37:'Back to utility source',38:'Maximum utility charging current',39:'Battery type',43:'DTC',45:'Year',46:'Month',47:'Date',48:'Hour',49:'Minute',50:'Second',72:'Weekday',81:'Number of series batteries',82:'Low DC cut-off',95:'Back to battery mode',96:'Overload bypass',97:'Power saving mode',104:'Backlight control',106:'Communication protocol',107:'Beeps while primary source is interrupted',108:'Battery equalization',109:'Battery equalization voltage',110:'Battery equalized time',111:'Battery equalized timeout',112:'Equalization interval'};
const STATUS_TEXT = ['Standby','PV & Grid Supporting Loads','Battery Discharging','Fault','Flash','PV Charging','Grid Charging','PV & Grid Charging','PV & Grid Charging + Bypass','PV Charging + Bypass','Grid Charging + Bypass','Bypass','PV Charging + Discharge'];
const OUTPUT_CFG = ['Solar battery utility (SBU)','Solar first','Utility first','Solar utility battery (SUB)'];
const CHARGE_CFG = ['Solar first','Solar and utility','Only solar'];
const BATT_TYPE = ['AGM','Flooded','User-Defined','Lithium','User-Defined 2'];
const OUTPUT_VOLT = {0:'208 V',1:'230 V',2:'240 V',3:'220 V'};
const AC_INPUT = ['Appliance','UPS','Generator'];
/* Holding address to control id. Favorites use the key i<address>. */
const SETTING_IDS = {0:'set-output-enable',1:'set-output-config',2:'set-charge-config',3:'set-out-start',4:'set-out-end',5:'set-chg-start',6:'set-chg-end',7:'set-pv-mode',8:'set-ac-input',15:'set-language',18:'set-output-volt',19:'set-output-freq',20:'set-overload-restart',21:'set-overtemp-restart',22:'set-buzzer',30:'set-address',34:'set-max-charge',35:'set-bulk',36:'set-float',37:'set-bat-low',38:'set-ac-charge',39:'set-battery-type',45:'set-year',46:'set-month',47:'set-day',48:'set-hour',49:'set-minute',50:'set-second',72:'set-weekday',81:'set-batt-count',82:'set-cutoff',95:'set-bat-back',96:'set-bypass',97:'set-power-save',104:'set-backlight',106:'set-li-protocol',107:'set-source-beep',108:'set-eq-enable',109:'set-eq-volt',110:'set-eq-time',111:'set-eq-timeout',112:'set-eq-interval'};
const EMPTY_IDS = ['m-status-code','m-ac-output','m-pv-w','m-pv-v','m-pv-a','m-pv-today','m-cons-w','m-cons-pct','m-cons-a','m-load-today','m-grid-w','m-grid-v','m-grid-f','m-grid-today','m-ac-w','m-self','m-out-v','m-out-f','m-temp','m-temp-dcdc','m-temp-buck','m-output-config','m-charge-config'];
const JK_ERROR_NAMES = ['Wire resistance','MOSFET overtemperature','Cell count is not equal to settings','Current sensor anomaly','Battery is fully charged','Battery pack overvoltage','Charge overcurrent','Charge short circuit','Charge overtemperature','Charge undertemperature','Coprocessor communication error','Cell undervoltage','Battery pack undervoltage','Discharge overcurrent','Discharge short circuit','Discharge overtemperature','Charging MOSFET abnormal','Discharging MOSFET abnormal','GPS disconnected','Modify password in time','Discharge on failed','Battery overtemperature','Temperature sensor anomaly','PL module anomaly','SCP release failed','Discharge OCP II','Discharge OCP III','Discharge undertemperature alarm','GPS remote lock'];
const GROWATT_FAULTS = {1:'Fan is locked',2:'Over temperature',3:'Battery voltage is too high',4:'Battery voltage is too low',5:'Output short circuited',6:'Output voltage is too high',7:'Overload time out',8:'Bus voltage is too high',9:'Bus soft start failed',51:'Over current or surge',52:'Bus voltage is too low',53:'Inverter soft start failed',55:'Over DC voltage in AC output',56:'Battery connection is open',57:'Current sensor failed',58:'Output voltage is too low',60:'Negative power fault',61:'PV voltage is too high',62:'Internal communication error',80:'CAN fault',81:'Host loss'};
const GROWATT_WARN_LOW = ['Fan is locked','Battery is over-charged','Low battery','Overload','Output power derating','Solar charger stops due to low battery','Solar charger stops due to high PV voltage','Solar charger stops due to overload','Parallel input utility grid different','Parallel input phase error','Parallel output phase loss','Over temperature','Buck over current','Battery disconnect','BMS communication error','PV power insufficient'];
const GROWATT_WARN_HIGH = ['Parallel forbidden without battery','Parallel version different','','Parallel inverters capacity different','Host loss','BMS cell over voltage','BMS total over voltage','BMS discharge over-current','BMS charge over-current','BMS over-temperature','Battery voltage consistent'];
const FLOW_W = 15;
const FLOW_COLOR = {pv:'#ffb74d', grid:'#2196f3', batt:'#00d2aa', load:'#4caf50', bypass:'#2196f3'};
const SOC_CIRC = 2 * Math.PI * 38;

function statusText(c){ return STATUS_TEXT[c] ?? tt('err.unknown'); }
function hex32(v){ return '0x' + (Number(v || 0) >>> 0).toString(16).toUpperCase().padStart(8, '0'); }
function bitNames(mask, names){
  const value = Number(mask || 0) >>> 0;
  if (!value) return tt('err.none');
  const parts = [];
  for (let bit = 0; bit < 32; bit++) {
    if ((value & (1 << bit)) === 0) continue;
    parts.push(names[bit] || tt('err.bit', {n: bit}));
  }
  return parts.join(', ');
}
function jkErrorText(mask){ return bitNames(mask, JK_ERROR_NAMES); }
function growattFaultText(code){
  const n = Number(code || 0);
  if (!n) return tt('err.none');
  return (GROWATT_FAULTS[n] || tt('err.unknown_fault')) + ' (' + String(n).padStart(2, '0') + ')';
}
function growattWarningText(low, high){
  const names = [];
  const lo = Number(low || 0) & 0xFFFF;
  const hi = Number(high || 0) & 0xFFFF;
  for (let bit = 0; bit < 16; bit++) {
    if (lo & (1 << bit)) names.push(GROWATT_WARN_LOW[bit] || tt('err.warn_bit', {n: bit}));
    if (hi & (1 << bit)) names.push(GROWATT_WARN_HIGH[bit] || tt('err.warn_high', {n: bit}));
  }
  return names.length ? names.join(', ') : tt('err.none');
}
function $(id){ return document.getElementById(id); }
function setText(id, val){ const e = $(id); if (e) e.textContent = val; }
function setHtml(id, val){ const e = $(id); if (e) e.innerHTML = val; }
function esc(value){
  return String(value ?? '').replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
}
function u32(hi){ const a = state.input || []; return ((a[hi] || 0) << 16) | (a[hi + 1] || 0); }
function watts(hi){ return (u32(hi) * 0.1); }
function energyKwh(hi){
  const regs = state.input || [];
  return ((((regs[hi] || 0) << 8) | (regs[hi + 1] || 0)) * 0.1);
}
function fmt(v, d){ return Number(v).toFixed(d); }
/* A starred control moves to the Favorites form while that tab is open, so
 * each settings form is the home form plus its Favorites form. */
const FAV_FORM = {'settings-form':'fav-inverter', 'jk-config-form':'fav-bms'};
function editing(formId){
  const active = document.activeElement;
  if (!active || active.tagName === 'BUTTON' || active.classList.contains('star-box')) return false;
  return [formId, FAV_FORM[formId]].some(id => $(id)?.contains(active));
}
function formControls(formId){
  return [formId, FAV_FORM[formId]].flatMap(id => [...($(id)?.querySelectorAll('input:not(.star-box),select,button') || [])]);
}
function ageText(ms){
  if (!Number.isFinite(ms) || ms < 0) return '—';
  if (ms < 1000) return tt('age.now');
  const s = Math.round(ms / 1000);
  if (s < 60) return tt('age.s', {n: s});
  const m = Math.round(s / 60);
  if (m < 60) return tt('age.min', {n: m});
  return tt('age.h', {n: Math.round(m / 60)});
}
function hasGoodRead(){ return (state.poll_count || 0) > 0; }
function isOnline(){ return !!(state.modbus_online ?? state.online); }
function isPolling(){ return !!(state.polling_enabled ?? state.polling); }
function dataMode(){
  if (fetchFailed && !hasGoodRead()) return 'offline';
  if (fetchFailed) return 'stale';
  if (!isPolling() && hasGoodRead()) return 'stale';
  if (isOnline() && hasGoodRead()) return 'live';
  if (hasGoodRead()) return 'stale';
  return 'empty';
}
function chunkOf(i){ return i < 45 ? '0–44' : i < 90 ? '45–89' : '90–97'; }
function lithiumType(type){ return Number(type) === 3; }
function switchPointText(raw, lithium){ return lithium ? String(raw) + '%' : fmt(raw / 10, 1) + ' V'; }
function plainError(err){
  const text = err || '';
  if (/raw=0 bytes/.test(text) || text === 'Response timeout') return tt('err.timeout');
  if (/Response timeout/.test(text)) return tt('err.incomplete');
  if (/CRC mismatch/.test(text)) return tt('err.crc');
  if (/Bad slave/.test(text)) return tt('err.slave');
  if (/UART write failed/.test(text)) return tt('err.uart');
  return text;
}

function decodeValue(i, v, holding){
  if (holding) {
    const lithium = lithiumType((state.holding || [])[39]);
    if (i === 0) return v === 0 ? tt('ctrl.enabled') : tt('ctrl.disabled');
    if (i === 1) return OUTPUT_CFG[v] || tt('err.unknown');
    if (i === 2) return CHARGE_CFG[v] || tt('err.unknown');
    if (i === 7) return v === 1 ? tt('ctrl.parallel') : tt('ctrl.independent');
    if (i === 8) return AC_INPUT[v] || tt('err.unknown');
    if (i === 15) return v === 1 ? tt('ctrl.english') : tt('ctrl.lang0').replace('0', String(v));
    if (i === 18) return OUTPUT_VOLT[v] || String(v);
    if (i === 19) return v === 1 ? '60 Hz' : '50 Hz';
    if (i === 20) return v === 2 ? tt('ctrl.switch_utility') : (v === 1 ? tt('ctrl.restart_off') : tt('ctrl.restart_on'));
    if (i === 21) return v === 1 ? tt('ctrl.restart_off') : tt('ctrl.restart_on');
    if (i === 22 || i === 107) return v ? tt('ctrl.alarm_on') : tt('ctrl.alarm_off');
    if (i === 35 || i === 36 || i === 109) return fmt(v / 10, 1) + ' V';
    if (i === 37 || i === 82 || i === 95) return switchPointText(v, lithium);
    if (i === 39) return BATT_TYPE[v] || tt('err.unknown');
    if (i === 45) return String(v >= 100 ? v : 2000 + v);
    if (i === 81 && v === 65535) return tt('err.not_reported');
    if (i === 109 && (v < 480 || v > 584)) return String(v);
    if (i === 96) return v ? tt('ctrl.bypass_on') : tt('ctrl.bypass_off');
    if (i === 97) return v ? tt('ctrl.save_on') : tt('ctrl.save_off');
    if (i === 104) return v ? tt('ctrl.backlight_on') : tt('ctrl.backlight_off');
    if (i === 106) return 'L' + String(v).padStart(2, '0');
    if (i === 108) return v ? tt('ctrl.eq_on') : tt('ctrl.eq_off');
    return String(v);
  }
  if (i === 0) return statusText(v);
  if (i === 40) return v ? growattFaultText(v) : tt('err.none');
  if (i === 41) return growattWarningText(v, 0);
  if (i === 42) return growattWarningText(0, v);
  if (i === 44) return String(v);
  if (i === 1 || i === 2 || i === 20 || i === 22 || i === 24) return fmt(v * 0.1, 1) + ' V';
  if (i === 17) return fmt(v * 0.01, 2) + ' V';
  if (i === 7 || i === 8 || i === 34 || i === 35 || i === 68) return fmt(v * 0.1, 1) + ' A';
  if (i === 18) return v + '%';
  if (i === 21 || i === 23) return fmt(v * 0.01, 2) + ' Hz';
  if (i === 25 || i === 26 || i === 32) return fmt(v * 0.1, 1) + ' °C';
  if (i === 27) return fmt(v * 0.1, 1) + '%';
  if ([48,50,56,58,60,62,64,66].includes(i)) return fmt(energyKwh(i), 1) + ' kWh';
  if ([3,5,9,11,13,36,69,77].includes(i)) return fmt(watts(i), 1) + ' W';
  return String(v);
}

const JSON_TIMEOUT_MS = 8000;
async function fetchJson(url, deadline){
  const remaining = deadline === undefined ? JSON_TIMEOUT_MS : deadline - performance.now();
  if (remaining <= 0) return null;
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), Math.ceil(remaining));
  try {
    const r = await fetch(url, {signal:controller.signal});
    if (!r.ok) {
      controller.abort(); // Discard any unread error body.
      return null;
    }
    // Await the body here so the timeout still covers a stalled download.
    return await r.json();
  } catch (e) {
    return null;
  } finally {
    clearTimeout(timer);
  }
}

function pinValue(){ return sessionStorage.getItem('espgrowatt-pin') || ''; }
function pinHeaders(extra){
  const headers = Object.assign({}, extra || {});
  const pin = pinValue();
  if (pin) headers['X-ESPGrowatt-Pin'] = pin;
  return headers;
}
async function ensurePin(){
  try {
    const status = await fetchJson('/pin_status');
    if (!status) return false;
    if (!status.set) {
      if (settingsTab === 'general') {
        setText('pin-save-status', tt('set.pin_first'));
        $('pin-new') && $('pin-new').focus();
      } else {
        alert(tt('set.pin_page'));
      }
      return false;
    }
    if (!pinValue()) {
      const entered = prompt(tt('set.pin_prompt'));
      if (entered) sessionStorage.setItem('espgrowatt-pin', entered);
    }
    return !!pinValue();
  } catch (e) {
    return false;
  }
}
async function renderPin(deadline){
  if (!$('pin-form')) return;
  const status = await fetchJson('/pin_status', deadline);
  if (!status) return;
  state.pinSet = !!status.set;
  setText('pin-status', status.set ? tt('set.pin_set') : tt('set.pin_unset'));
  const wrap = $('pin-current-wrap');
  if (wrap) wrap.hidden = !status.set;
  const current = $('pin-current');
  if (current) current.required = !!status.set;
  const btn = $('pin-save');
  if (btn) btn.textContent = status.set ? tt('set.change_pin') : tt('set.set_pin');
}
async function post(url){
  try {
    await ensurePin();
    const r = await fetch(url, {method:'POST', headers: pinHeaders()});
    if (r.status === 401) {
      sessionStorage.removeItem('espgrowatt-pin');
      await ensurePin();
    }
    return r.ok;
  } catch (e) {
    return false;
  }
}
async function postFetch(url, options){
  await ensurePin();
  const opts = Object.assign({method:'POST'}, options || {});
  opts.headers = pinHeaders(opts.headers);
  const r = await fetch(url, opts);
  if (r.status === 401) {
    sessionStorage.removeItem('espgrowatt-pin');
    await ensurePin();
  }
  return r;
}

function markNav(){
  const path = location.pathname === '/metrics' ? '/' : location.pathname;
  document.querySelectorAll('nav a').forEach(a => {
    const href = a.getAttribute('href');
    if (href === path) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  });
}

function initNavMenu(){
  const btn = $('nav-toggle');
  const nav = $('main-nav');
  if (!btn || !nav) return;
  const root = document.documentElement;
  const isOpen = () => root.classList.contains('nav-open');
  const setOpen = open => {
    root.classList.toggle('nav-open', open);
    btn.setAttribute('aria-expanded', String(open));
  };
  btn.addEventListener('click', () => setOpen(!isOpen()));
  /* A backdrop tap targets the header itself, so it never reaches page controls. */
  document.addEventListener('click', e => {
    if (isOpen() && !btn.contains(e.target) && (e.target.closest('#main-nav a') || !nav.contains(e.target))) setOpen(false);
  });
  document.addEventListener('keydown', e => {
    if (e.key === 'Escape' && isOpen()) { setOpen(false); btn.focus(); }
  });
  window.matchMedia('(max-width:719px)').addEventListener('change', () => setOpen(false));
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
    badge.textContent = mode === 'live' ? tt('badge.online') : mode === 'stale' ? tt('badge.stale') : tt('badge.offline');
  }
  const b = $('banner');
  if (!b) return;
  b.className = 'banner ' + (mode === 'live' ? 'online' : mode === 'stale' ? 'stale' : 'offline');
  const dot = $('banner-dot');
  if (dot) dot.className = 'dot' + (mode === 'live' ? ' online' : mode === 'stale' ? ' stale' : '');
  let title = tt('banner.no_data');
  if (fetchFailed) title = tt('banner.unreachable');
  else if (mode === 'live') title = statusText((state.input || [])[0]) + ' · ' + tt('banner.online');
  else if (mode === 'stale') title = tt('banner.stale');
  else if (!polling) title = tt('banner.poll_stopped');
  else title = tt('banner.waiting');
  setText('banner-title', title);
  setText('stat-polls', state.poll_count ?? 0);
  setText('stat-failures', state.failure_count ?? 0);
  setText('stat-last-poll', hasGoodRead() ? ageText(state.last_poll_ms) : tt('banner.never'));
  setText('wifi-mode', state.wifi?.mode || state.wifi_mode || '—');
  const err = $('banner-error');
  if (err) {
    if (fetchFailed) err.textContent = tt('banner.lost', {host: location.host});
    else if (!online) err.textContent = plainError(state.last_error) || (polling ? tt('banner.not_answering') : tt('banner.polling_stopped'));
    else err.textContent = '';
  }
}

function bmsOnline(){ return !!(state.jk && state.jk.online && !state.jkFetchFailed); }
function bmsPower(){
  const j = state.jk || {};
  if (j.battery_power && Math.abs(j.battery_power) > 0.05) return Number(j.battery_power);
  return Number(j.battery_voltage || 0) * Number(j.battery_current || 0);
}
function bmsFlowText(){
  if (!state.jk) return tt('bms.wait_flow');
  if (state.jk.enabled === false) return tt('bms.off_flow');
  if (!state.jk.online) return tt('bms.offline_flow');
  const amps = Number(state.jk.battery_current || 0);
  if (amps > 0.2) return tt('bms.charging');
  if (amps < -0.2) return tt('bms.discharging');
  return tt('bms.idle');
}
function renderMetrics(){
  if (!$('m-status') && !$('m-pv-v')) return;
  const mode = dataMode();
  document.querySelectorAll('#inv-metrics .metric').forEach(c => {
    c.classList.toggle('is-empty', mode === 'empty' || mode === 'offline');
  });
  if (mode === 'empty' || mode === 'offline') {
    setText('m-status', tt('metric.no_data'));
    if ($('m-status')) $('m-status').className = 'status-badge warn';
    setMetricEmpty();
    setText('metrics-note', fetchFailed ? tt('metric.lost') : tt('metric.wait_first'));
    return;
  }
  const in_ = state.input || [];
  const hd = state.holding || [];
  const faultCode = Number(in_[40] || 0);
  const fault = in_[0] === 3 || faultCode !== 0;
  const warnings = growattWarningText(in_[41], in_[42]);
  setText('m-status', statusText(in_[0]));
  if ($('m-status')) $('m-status').className = 'status-badge ' + (fault ? 'bad' : (warnings !== tt('err.none') ? 'warn' : 'ok'));
  if (fault) setText('m-status-code', growattFaultText(faultCode) + (warnings !== tt('err.none') ? ' · ' + warnings : ''));
  else if (warnings !== tt('err.none')) setText('m-status-code', warnings);
  else setText('m-status-code', in_[41] ? tt('metric.warning_present') : tt('metric.running'));
  setText('m-ac-output', state.holding_valid ? tt(hd[0] === 0 ? 'bms.on' : 'bms.off') : '—');
  setText('m-pv-w', fmt(watts(3), 0));
  setText('m-pv-v', fmt((in_[1] || 0) * 0.1, 1));
  setText('m-pv-a', fmt((in_[7] || 0) * 0.1, 1));
  setText('m-cons-w', fmt(watts(9), 0));
  const loadPct = (in_[27] || 0) * 0.1;
  setText('m-cons-pct', fmt(loadPct, 1));
  if ($('m-cons-pct')) $('m-cons-pct').className = loadPct > 80 ? 'bad' : '';
  setText('m-cons-a', fmt((in_[34] || 0) * 0.1, 1));
  setText('m-grid-w', fmt(watts(36), 0));
  setText('m-grid-v', fmt((in_[20] || 0) * 0.1, 1));
  setText('m-grid-f', fmt((in_[21] || 0) * 0.01, 2));
  setText('m-ac-w', fmt(watts(13), 0));
  /* Same daily counters and self-sufficiency rule as the LCD display. */
  const pvToday = energyKwh(48), loadToday = energyKwh(85);
  setText('m-pv-today', fmt(pvToday, 1));
  setText('m-load-today', fmt(loadToday, 1));
  setText('m-grid-today', fmt(energyKwh(56) + energyKwh(64), 1));
  setText('m-self', loadToday > 0 ? fmt(Math.min(100, pvToday / loadToday * 100), 0) : '—');
  setText('m-out-v', fmt((in_[22] || 0) * 0.1, 1));
  setText('m-out-f', fmt((in_[23] || 0) * 0.01, 2));
  setText('m-temp', fmt((in_[25] || 0) * 0.1, 1));
  setText('m-temp-dcdc', fmt((in_[26] || 0) * 0.1, 1));
  setText('m-temp-buck', fmt((in_[32] || 0) * 0.1, 1));
  setText('m-output-config', OUTPUT_CFG[hd[1]] ?? tt('err.unknown'));
  setText('m-charge-config', CHARGE_CFG[hd[2]] ?? tt('err.unknown'));
  setText('metrics-note', mode === 'stale' ? tt('metric.stale') : '');
}

function liveFlowScene(){
  const in_ = state.input || [];
  const mode = dataMode();
  return {
    mode: mode === 'live' ? 'live' : (mode === 'stale' ? 'stale' : 'offline'),
    status: in_[0],
    pvV: (in_[1] || 0) * 0.1,
    pvW: watts(3),
    gridV: (in_[20] || 0) * 0.1,
    acChg: watts(13),
    acIn: watts(36),
    outV: (in_[22] || 0) * 0.1,
    loadW: watts(9),
    loadPct: (in_[27] || 0) * 0.1,
    fault: in_[40] || 0,
    warnLow: in_[41] || 0,
    warnHigh: in_[42] || 0
  };
}

function flowsFor(s){
  const empty = {pv:false, grid:false, battToInv:false, invToBatt:false, load:false, bypass:false, loadFrom:tt('flow.none'), batt:tt('bms.idle'), doing: statusText(s.status), story:tt('flow.story_unknown')};
  if (s.mode === 'offline' || s.status == null) {
    empty.doing = tt('banner.no_data');
    empty.loadFrom = tt('flow.unknown');
    empty.batt = bmsFlowText();
    return empty;
  }
  if (s.status === 3) {
    return {pv:false, grid:false, battToInv:false, invToBatt:false, load:false, bypass:false, loadFrom:tt('flow.stopped'), batt:bmsFlowText(), doing:tt('flow.story_fault'), story:tt('flow.story_fault_long')};
  }
  if (s.status === 4) {
    return {pv:false, grid:false, battToInv:false, invToBatt:false, load:false, bypass:false, loadFrom:tt('flow.stopped'), batt:bmsFlowText(), doing:tt('flow.story_flash'), story:tt('flow.story_flash_long')};
  }
  const st = s.status;
  const pvOn = s.pvW >= FLOW_W && [1,5,7,8,9,12].includes(st);
  const gridCharge = s.acChg >= FLOW_W || [6,7,8,10].includes(st);
  const bypass = [8,9,10,11].includes(st);
  const gridSupport = st === 1 && (s.acIn >= FLOW_W || s.gridV > 50);
  const gridOn = (gridCharge || bypass || gridSupport) && s.gridV > 50;
  const loadOn = s.loadW >= FLOW_W || (bypass && s.outV > 50);
  let loadFrom = tt('flow.no_load');
  if (st === 0 && !loadOn) loadFrom = tt('flow.no_load_standby');
  else if (bypass) loadFrom = pvOn && st !== 11 ? tt('flow.grid_bypass_solar') : tt('flow.grid_bypass');
  else if (st === 1) loadFrom = pvOn && gridOn ? tt('flow.solar_and_grid') : (pvOn ? tt('flow.solar') : tt('flow.grid'));
  else if (st === 2) loadFrom = tt('flow.battery');
  else if (st === 12) loadFrom = pvOn ? tt('flow.solar_and_battery') : tt('flow.battery');
  else if (loadOn) loadFrom = tt('flow.inverter');
  let story = statusText(st) + '.';
  if (st === 0) story = tt('flow.story_standby');
  else if (st === 2) story = tt('flow.story_batt_load', {w: fmt(s.loadW,0)});
  else if (st === 8) story = tt('flow.story_pv_grid_bypass');
  else if (st === 9) story = tt('flow.story_pv_bypass');
  else if (st === 10) story = tt('flow.story_grid_bypass');
  else if (st === 11) story = tt('flow.story_bypass_idle');
  else if (st === 1) story = tt('flow.story_pv_grid');
  else if ([5,6,7].includes(st) && !loadOn) story = tt('flow.story_charging');
  else if (st === 12) story = tt('flow.story_pv_help');
  else if (loadOn) story = tt('flow.story_feeding', {source: loadFrom});
  if (s.mode === 'stale') story = tt('flow.story_last', {story: story});
  const battFlow = bmsFlowText();
  return {
    pv: pvOn, grid: gridOn,
    battToInv: battFlow === tt('bms.discharging'),
    invToBatt: battFlow === tt('bms.charging'),
    load: loadOn, bypass, loadFrom, batt: battFlow, doing: statusText(st), story
  };
}

function nodeState(el, active, kind){
  if (!el) return;
  el.classList.toggle('idle', !active);
  el.classList.toggle('active', !!active);
  ['pv','gridn','battn','loadn'].forEach(k => el.classList.remove(k));
  if (active && kind) el.classList.add(kind);
}

function setSocRing(soc, empty){
  const ring = $('soc-ring');
  if (!ring) return;
  ring.style.strokeDasharray = String(SOC_CIRC);
  ring.style.strokeDashoffset = empty ? String(SOC_CIRC) : String(SOC_CIRC * (1 - (soc || 0) / 100));
}

function renderFlow(){
  if (!$('flow-card')) return;
  const s = liveFlowScene();
  const f = flowsFor(s);
  const empty = s.mode === 'offline';
  const hub = $('node-inv');
  hub.classList.remove('fault','stale','offline');
  if (s.status === 3 && !empty) hub.classList.add('fault');
  if (s.mode === 'stale') hub.classList.add('stale');
  if (empty) hub.classList.add('offline');

  setText('flow-title', empty ? tt('banner.no_data') : statusText(s.status));
  setText('flow-story', f.story);
  const badge = $('flow-badge');
  if (empty) { badge.className = 'status-badge warn'; badge.textContent = tt('flow.offline'); }
  else if (s.mode === 'stale') { badge.className = 'status-badge warn'; badge.textContent = tt('flow.stale'); }
  else if (s.status === 3 || s.fault) {
    const warnings = growattWarningText(s.warnLow, s.warnHigh);
    badge.className = 'status-badge bad';
    badge.textContent = (s.fault ? growattFaultText(s.fault) : tt('flow.fault')) + (warnings !== tt('err.none') ? ' · ' + warnings : '');
  }
  else if (s.status === 4) { badge.className = 'status-badge info'; badge.textContent = tt('flow.flash'); }
  else if (growattWarningText(s.warnLow, s.warnHigh) !== tt('err.none')) { badge.className = 'status-badge warn'; badge.textContent = growattWarningText(s.warnLow, s.warnHigh); }
  else { badge.className = 'status-badge ok'; badge.textContent = tt('flow.running'); }

  setText('ans-doing', f.doing);
  setText('ans-load', f.loadFrom);
  setText('ans-batt', bmsOnline() ? (f.batt + ' · SOC ' + (state.jk.soc ?? '—') + '%') : f.batt);
  if ($('bypass-pill')) $('bypass-pill').classList.toggle('on', !!f.bypass && !empty);

  if (empty) {
    setText('n-pv-w', '—'); setText('n-pv-hint', tt('flow.no_data'));
    setText('n-grid-w', '—'); setText('n-grid-hint', tt('flow.no_data'));
    setText('n-inv', tt('flow.waiting')); setText('n-inv-hint', tt('flow.no_data'));
    setText('n-load-w', '—'); setText('n-load-hint', tt('flow.no_data'));
  } else {
    setText('n-pv-w', fmt(s.pvW,0) + ' W');
    setText('n-pv-hint', fmt(s.pvV,1) + ' V · ' + (f.pv ? tt('flow.feeding_now') : (s.pvV > 20 ? tt('flow.not_producing') : tt('flow.idle'))));
    setText('n-grid-w', fmt(s.acIn,0) + ' W');
    setText('n-grid-hint', fmt(s.gridV,1) + ' V · ' + tt('flow.charge') + ' ' + fmt(s.acChg,0) + ' W');
    setText('n-inv', statusText(s.status));
    setText('n-inv-hint', tt('flow.out') + ' ' + fmt(s.outV,1) + ' V');
    setText('n-load-w', fmt(s.loadW,0) + ' W');
    setText('n-load-hint', fmt(s.loadPct,1) + '% · ' + (f.load ? f.loadFrom : tt('flow.idle')));
  }

  if (!bmsOnline()) {
    setText('n-batt-w', '—');
    setText('n-batt-hint', bmsFlowText());
    setText('n-batt-eta', '—');
    setSocRing(0, true);
  } else {
    const soc = Number(state.jk.soc || 0);
    const battW = Math.abs(bmsPower());
    setText('n-batt-w', soc + '%');
    setText('n-batt-hint', (battW >= FLOW_W ? fmt(battW,0) + ' W' : tt('flow.idle')) + ' · ' + fmt(state.jk.battery_voltage || 0, 2) + ' V · ' + f.batt);
    setText('n-batt-eta', flowEtaText(state.jk));
    setSocRing(soc, false);
  }

  nodeState($('node-solar'), f.pv, 'pv');
  nodeState($('node-grid'), f.grid, 'gridn');
  nodeState($('node-batt'), f.battToInv || f.invToBatt, 'battn');
  nodeState($('node-load'), f.load, 'loadn');
  setText('flow-note', s.mode === 'stale'
    ? tt('flow.note_stale')
    : (empty ? tt('flow.note_empty') : tt('flow.note_bms')));
  requestAnimationFrame(() => requestAnimationFrame(() => drawFlowPaths(f, s)));
}

function orbBox(id, map){
  const a = $(id).getBoundingClientRect();
  const b = map.getBoundingClientRect();
  const r = Math.min(a.width, a.height) / 2;
  return { x: a.left - b.left + a.width/2, y: a.top - b.top + a.height/2, r };
}

function edgeCircle(from, to){
  const dx = to.x - from.x, dy = to.y - from.y;
  const len = Math.hypot(dx, dy) || 1;
  return { x: from.x + dx / len * (from.r + 2), y: from.y + dy / len * (from.r + 2) };
}

function drawFlowPaths(f, s){
  const map = $('flow-map');
  const svg = $('flow-svg');
  if (!map || !svg) return;
  const w = map.clientWidth, h = map.clientHeight;
  if (!w || !h) return;
  svg.setAttribute('viewBox', '0 0 ' + w + ' ' + h);
  svg.setAttribute('width', w);
  svg.setAttribute('height', h);
  const solar = orbBox('orb-solar', map);
  const grid = orbBox('orb-grid', map);
  const inv = orbBox('orb-inv', map);
  const batt = orbBox('orb-batt', map);
  const load = orbBox('orb-load', map);
  const reduce = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  function path(from, to, active, color, reverse, shift){
    const a = reverse ? to : from;
    const b = reverse ? from : to;
    let p1 = edgeCircle(a, b);
    let p2 = edgeCircle(b, a);
    if (shift) {
      const dx = p2.x - p1.x, dy = p2.y - p1.y;
      const len = Math.hypot(dx, dy) || 1;
      p1 = {x: p1.x + (-dy / len) * shift, y: p1.y + (dx / len) * shift};
      p2 = {x: p2.x + (-dy / len) * shift, y: p2.y + (dx / len) * shift};
    }
    const d = 'M' + p1.x.toFixed(1) + ' ' + p1.y.toFixed(1) + ' L ' + p2.x.toFixed(1) + ' ' + p2.y.toFixed(1);
    const flowing = active && s.mode === 'live';
    let html = '<path class="track" d="' + d + '"></path>';
    if (active) {
      html += '<path class="glow" d="' + d + '" stroke="' + color + '"></path>';
      html += '<path class="live' + (flowing && !reduce ? ' flowing' : '') + '" d="' + d + '" stroke="' + color + '"></path>';
      if (flowing && !reduce && Math.hypot(p2.x - p1.x, p2.y - p1.y) > 12) {
        html += '<circle class="dotflow" r="4.2" fill="' + color + '" color="' + color + '" opacity="0"><animateMotion dur="1.35s" repeatCount="indefinite" path="' + d + '"></animateMotion><set attributeName="opacity" to="1" begin="0.05s"></set></circle>';
        html += '<circle class="dotflow" r="3.2" fill="' + color + '" color="' + color + '" opacity="0"><animateMotion dur="1.35s" begin="0.45s" repeatCount="indefinite" path="' + d + '"></animateMotion><set attributeName="opacity" to=".7" begin="0.45s"></set></circle>';
      }
    }
    return html;
  }

  let html = '';
  html += path(solar, inv, f.pv, FLOW_COLOR.pv, false);
  html += path(grid, inv, f.grid, FLOW_COLOR.grid, false);
  if (f.invToBatt && f.battToInv) {
    html += path(inv, batt, true, FLOW_COLOR.batt, false, -5);
    html += path(batt, inv, true, FLOW_COLOR.batt, false, -5);
  } else if (f.invToBatt) html += path(inv, batt, true, FLOW_COLOR.batt, false);
  else if (f.battToInv) html += path(batt, inv, true, FLOW_COLOR.batt, false);
  else html += path(inv, batt, false, FLOW_COLOR.batt, false);
  html += path(inv, load, f.load, f.bypass ? FLOW_COLOR.bypass : FLOW_COLOR.load, false);
  svg.innerHTML = html;
}

function renderControls(){
  if (!$('btn-start') && !$('ctrl-poll-state')) return;
  const polling = isPolling();
  setText('ctrl-poll-state', polling ? tt('ctrl.poll_on') : tt('ctrl.poll_off'));
  setText('ctrl-modbus-state', isOnline() ? tt('ctrl.answering') : tt('ctrl.not_answering'));
  if ($('btn-start')) $('btn-start').disabled = polling;
  if ($('btn-stop')) $('btn-stop').disabled = !polling;
  if ($('btn-poll-now')) $('btn-poll-now').disabled = !polling;
  const pi = $('poll-interval');
  if (pi && document.activeElement !== pi) pi.value = String(state.poll_interval_ms || 5000);
  renderSettings();
}

let settingsDirty = false;
let settingsBusy = false;
let settingsClock = null;

function lithiumBattery(){ return ((state.holding || [])[39] || 0) === 3; }

function fillHourSelect(id){
  const el = $(id);
  if (!el || el.options.length) return;
  for (let hour = 0; hour <= 23; hour++) {
    const opt = document.createElement('option');
    opt.value = String(hour);
    opt.textContent = String(hour).padStart(2, '0') + ':00';
    el.appendChild(opt);
  }
}

function fillProtocolSelect(){
  const el = $('set-li-protocol');
  if (!el || el.options.length) return;
  const none = document.createElement('option');
  none.value = '0';
  none.textContent = tt('ctrl.not_set');
  el.appendChild(none);
  for (let n = 1; n <= 99; n++) {
    const opt = document.createElement('option');
    opt.value = String(n);
    opt.textContent = 'L' + String(n).padStart(2, '0') + (n <= 50 ? ' RS485' : ' CAN');
    el.appendChild(opt);
  }
}

function setSelectValue(id, value){
  const el = $(id);
  if (!el) return;
  const text = String(value);
  if (![...el.options].some(opt => opt.value === text)) {
    const opt = document.createElement('option');
    opt.value = text;
    opt.textContent = id === 'set-li-protocol' && text === '0' ? tt('ctrl.not_set') : tt('ctrl.value', {v: text});
    el.appendChild(opt);
  }
  el.value = text;
}

function setNumberValue(id, value){
  const el = $(id);
  if (!el) return;
  const n = Number(value);
  if (Number.isFinite(n)) {
    if (el.min !== '' && n < Number(el.min)) el.min = String(n);
    if (el.max !== '' && n > Number(el.max)) el.max = String(n);
  }
  el.value = String(value);
}

function equalizationReady(hd){
  return (hd[109] >= 480 && hd[109] <= 584) && (hd[110] >= 5 && hd[110] <= 900) && (hd[111] >= 5 && hd[111] <= 900) && (hd[112] >= 1 && hd[112] <= 90);
}

function switchPointValue(id, lithium){
  const n = Number($(id).value);
  return lithium ? Math.round(n) : Math.round(n * 10);
}

function settingsPayload(){
  const lithium = Number($('set-battery-type').value) === 3;
  const items = [
    {addr:0, value:Number($('set-output-enable').value), label:tt('ctrl.ac_output')},
    {addr:1, value:Number($('set-output-config').value), label:tt('ctrl.out_priority')},
    {addr:2, value:Number($('set-charge-config').value), label:tt('ctrl.chg_priority')},
    {addr:3, value:Number($('set-out-start').value), label:tt('ctrl.out_start')},
    {addr:4, value:Number($('set-out-end').value), label:tt('ctrl.out_end')},
    {addr:5, value:Number($('set-chg-start').value), label:tt('ctrl.chg_start')},
    {addr:6, value:Number($('set-chg-end').value), label:tt('ctrl.chg_end')},
    {addr:7, value:Number($('set-pv-mode').value), label:tt('ctrl.pv_mode')},
    {addr:8, value:Number($('set-ac-input').value), label:tt('ctrl.ac_input')},
    {addr:15, value:Number($('set-language').value), label:tt('ctrl.lcd_lang')},
    {addr:18, value:Number($('set-output-volt').value), label:tt('ctrl.out_volt')},
    {addr:19, value:Number($('set-output-freq').value), label:tt('ctrl.out_freq')},
    {addr:20, value:Number($('set-overload-restart').value), label:tt('ctrl.overload_restart')},
    {addr:21, value:Number($('set-overtemp-restart').value), label:tt('ctrl.overtemp_restart')},
    {addr:22, value:Number($('set-buzzer').value), label:tt('ctrl.alarm')},
    {addr:30, value:Number($('set-address').value), label:tt('ctrl.address')},
    {addr:38, value:Number($('set-ac-charge').value), label:tt('ctrl.max_ac_charge')},
    {addr:39, value:Number($('set-battery-type').value), label:tt('ctrl.batt_type')},
    {addr:35, value:Math.round(Number($('set-bulk').value) * 10), label:tt('ctrl.cv')},
    {addr:36, value:Math.round(Number($('set-float').value) * 10), label:tt('ctrl.float')},
    {addr:37, value:switchPointValue('set-bat-low', lithium), label:tt('ctrl.back_utility')}
  ];
  if (!lithium) items.splice(17, 0, {addr:34, value:Number($('set-max-charge').value), label:tt('ctrl.max_charge')});
  if (state.holding_ext_valid) {
    items.push(
      {addr:45, value:Number($('set-year').value), label:tt('ctrl.year')},
      {addr:46, value:Number($('set-month').value), label:tt('ctrl.month')},
      {addr:47, value:Number($('set-day').value), label:tt('ctrl.date')},
      {addr:48, value:Number($('set-hour').value), label:tt('ctrl.hour')},
      {addr:49, value:Number($('set-minute').value), label:tt('ctrl.minute')},
      {addr:50, value:Number($('set-second').value), label:tt('ctrl.second')},
      {addr:72, value:Number($('set-weekday').value), label:tt('ctrl.weekday')},
      {addr:82, value:switchPointValue('set-cutoff', lithium), label:tt('ctrl.cutoff')},
      {addr:95, value:switchPointValue('set-bat-back', lithium), label:tt('ctrl.back_battery')},
      {addr:96, value:Number($('set-bypass').value), label:tt('ctrl.overload_bypass')},
      {addr:97, value:Number($('set-power-save').value), label:tt('ctrl.power_save')},
      {addr:104, value:Number($('set-backlight').value), label:tt('ctrl.backlight')},
      {addr:106, value:Number($('set-li-protocol').value), label:tt('ctrl.protocol')},
      {addr:107, value:Number($('set-source-beep').value), label:tt('ctrl.source_beep')}
    );
    const hd = state.holding || [];
    if ((hd[81] ?? 65535) !== 65535) {
      items.push({addr:81, value:Number($('set-batt-count').value), label:tt('ctrl.series')});
    }
    if (equalizationReady(hd)) {
      items.push(
        {addr:108, value:Number($('set-eq-enable').value), label:tt('ctrl.eq')},
        {addr:109, value:Math.round(Number($('set-eq-volt').value) * 10), label:tt('ctrl.eq_volt')},
        {addr:110, value:Number($('set-eq-time').value), label:tt('ctrl.eq_time')},
        {addr:111, value:Number($('set-eq-timeout').value), label:tt('ctrl.eq_timeout')},
        {addr:112, value:Number($('set-eq-interval').value), label:tt('ctrl.eq_interval')}
      );
    }
  }
  return items;
}

function renderSettings(){
  if (!$('settings-form')) return;
  const ready = !!(state.holding_valid && hasGoodRead());
  const polling = isPolling();
  formControls('settings-form').forEach(el => { el.disabled = !ready || !polling || settingsBusy; });
  if (!ready) {
    setText('settings-note', tt('ctrl.settings_locked'));
    return;
  }
  if (!polling) {
    setText('settings-note', tt('ctrl.settings_poll'));
    return;
  }
  const hd = state.holding || [];
  const lithium = hd[39] === 3;
  const ext = !!state.holding_ext_valid;
  fillHourSelect('set-out-start');
  fillHourSelect('set-out-end');
  fillHourSelect('set-chg-start');
  fillHourSelect('set-chg-end');
  fillProtocolSelect();
  ['set-batt-count','set-bat-back','set-cutoff','set-li-protocol','set-eq-enable','set-eq-volt','set-eq-time','set-eq-timeout','set-eq-interval','set-power-save','set-bypass','set-backlight','set-source-beep','set-year','set-month','set-day','set-hour','set-minute','set-second','set-weekday'].forEach(id => {
    if ($(id)) $(id).disabled = !ready || !polling || settingsBusy || !ext;
  });
  if ($('set-max-charge')) $('set-max-charge').disabled = !ready || !polling || settingsBusy || lithium;
  const battCountReady = ext && (hd[81] ?? 65535) !== 65535;
  const eqReady = ext && equalizationReady(hd);
  if ($('set-batt-count')) $('set-batt-count').disabled = !ready || !polling || settingsBusy || !battCountReady;
  ['set-eq-enable','set-eq-volt','set-eq-time','set-eq-timeout','set-eq-interval'].forEach(id => {
    if ($(id)) $(id).disabled = !ready || !polling || settingsBusy || !eqReady;
  });
  const unit = lithium ? '(%)' : '(V)';
  setText('set-bat-low-unit', unit);
  setText('set-bat-back-unit', unit);
  setText('set-cutoff-unit', unit);
  ['set-bat-low','set-bat-back','set-cutoff'].forEach(id => {
    if (!$(id)) return;
    $(id).step = lithium ? '1' : '0.1';
    $(id).min = lithium ? (id === 'set-bat-low' ? '6' : id === 'set-bat-back' ? '10' : '5') : (id === 'set-cutoff' ? '40' : id === 'set-bat-back' ? '48' : '44');
    $(id).max = lithium ? (id === 'set-cutoff' ? '50' : id === 'set-bat-low' ? '95' : '100') : (id === 'set-cutoff' ? '48' : id === 'set-bat-back' ? '58' : '51.2');
  });
  if (settingsDirty || editing('settings-form') || settingsBusy) {
    setText('settings-note', tt('ctrl.unsaved'));
    return;
  }
  setSelectValue('set-output-enable', hd[0] === 0x0100 ? 256 : 0);
  setSelectValue('set-output-config', hd[1] ?? 0);
  setSelectValue('set-charge-config', hd[2] ?? 0);
  setSelectValue('set-out-start', hd[3] ?? 0);
  setSelectValue('set-out-end', hd[4] ?? 0);
  setSelectValue('set-chg-start', hd[5] ?? 0);
  setSelectValue('set-chg-end', hd[6] ?? 0);
  setSelectValue('set-pv-mode', hd[7] ?? 0);
  setSelectValue('set-ac-input', hd[8] ?? 0);
  setSelectValue('set-language', hd[15] ?? 0);
  setSelectValue('set-output-volt', hd[18] ?? 0);
  setSelectValue('set-output-freq', hd[19] ?? 0);
  setSelectValue('set-overload-restart', hd[20] ?? 0);
  setSelectValue('set-overtemp-restart', hd[21] ?? 0);
  setSelectValue('set-buzzer', hd[22] ?? 0);
  setSelectValue('set-battery-type', hd[39] ?? 0);
  setNumberValue('set-max-charge', hd[34] ?? 0);
  setNumberValue('set-ac-charge', hd[38] ?? 0);
  setNumberValue('set-bulk', ((hd[35] || 0) / 10).toFixed(1));
  setNumberValue('set-float', ((hd[36] || 0) / 10).toFixed(1));
  setNumberValue('set-bat-low', lithium ? String(hd[37] ?? 0) : ((hd[37] || 0) / 10).toFixed(1));
  setNumberValue('set-address', hd[30] ?? 1);
  if (ext) {
    setSelectValue('set-power-save', hd[97] ?? 0);
    setSelectValue('set-bypass', hd[96] ?? 0);
    setSelectValue('set-backlight', hd[104] ?? 0);
    setSelectValue('set-source-beep', hd[107] ?? 0);
    setSelectValue('set-eq-enable', hd[108] ?? 0);
    setSelectValue('set-li-protocol', hd[106] ?? 0);
    setNumberValue('set-batt-count', battCountReady ? hd[81] : '');
    setNumberValue('set-bat-back', lithium ? String(hd[95] ?? 0) : ((hd[95] || 0) / 10).toFixed(1));
    setNumberValue('set-cutoff', lithium ? String(hd[82] ?? 0) : ((hd[82] || 0) / 10).toFixed(1));
    setNumberValue('set-eq-volt', eqReady ? ((hd[109] || 0) / 10).toFixed(1) : '');
    setNumberValue('set-eq-time', eqReady ? hd[110] : '');
    setNumberValue('set-eq-timeout', eqReady ? hd[111] : '');
    setNumberValue('set-eq-interval', eqReady ? hd[112] : '');
    setNumberValue('set-year', (hd[45] || 0) >= 100 ? hd[45] : 2000 + (hd[45] || 0));
    setNumberValue('set-month', hd[46] ?? 0);
    setNumberValue('set-day', hd[47] ?? 0);
    setNumberValue('set-hour', hd[48] ?? 0);
    setNumberValue('set-minute', hd[49] ?? 0);
    setNumberValue('set-second', hd[50] ?? 0);
    setNumberValue('set-weekday', hd[72] ?? 0);
    settingsClock = {45: (hd[45] || 0) >= 100 ? hd[45] : 2000 + (hd[45] || 0), 46: hd[46] ?? 0, 47: hd[47] ?? 0, 48: hd[48] ?? 0, 49: hd[49] ?? 0, 50: hd[50] ?? 0, 72: hd[72] ?? 0};
  }
  const userDefined = hd[39] === 2 || hd[39] === 4;
  setText('settings-note', (userDefined
    ? tt('ctrl.note_user')
    : tt('ctrl.note_not_user'))
    + tt('ctrl.note_standby')
    + tt('ctrl.note_all_day')
    + tt('ctrl.note_addr')
    + (lithium ? tt('ctrl.note_lithium') : '')
    + (ext ? '' : tt('ctrl.note_ext'))
    + (ext && !battCountReady ? tt('ctrl.note_batt_count') : '')
    + (ext && !eqReady ? tt('ctrl.note_eq') : ''));
}

async function saveSettings(){
  if (!$('settings-form') || settingsBusy) return;
  const hd = state.holding || [];
  const changes = settingsPayload().filter(item => {
    if (!Number.isFinite(item.value)) return false;
    if (settingsClock && Object.prototype.hasOwnProperty.call(settingsClock, item.addr)) {
      return item.value !== settingsClock[item.addr];
    }
    return item.value !== (hd[item.addr] ?? 0);
  });
  const backUtility = changes.find(item => item.addr === 37);
  const backBattery = changes.find(item => item.addr === 95);
  if (backUtility && backBattery && backUtility.value > backBattery.value) {
    changes.sort((a, b) => (a.addr === 95 ? -1 : b.addr === 95 ? 1 : 0));
  }
  if (!changes.length) {
    settingsDirty = false;
    setText('settings-status', tt('ctrl.no_change'));
    return;
  }
  const invalid = changes.find(item => !$(SETTING_IDS[item.addr]).checkValidity());
  if (invalid) {
    setText('settings-status', tt('fav.invalid', {label: invalid.label}));
    return;
  }
  const {shown, others} = splitByFavorites(changes, item => SETTING_IDS[item.addr]);
  const summary = shown.map(item => item.label).join(', ');
  const also = others.length ? '\n' + tt('fav.also', {tab: tt('tab.inverter'), list: others.map(item => item.label).join(', ')}) : '';
  if (!confirm(tt('ctrl.confirm', {summary: summary}) + also)) return;
  settingsBusy = true;
  renderSettings();
  const failed = [];
  for (const item of changes) {
    setText('settings-status', tt('ctrl.writing', {label: item.label}));
    try {
      const r = await postFetch('/write?addr=' + item.addr + '&value=' + item.value);
      const body = await r.json().catch(() => null);
      if (!r.ok || !body || !body.ok) {
        failed.push(item.label + ': ' + ((body && body.error) || tt('ctrl.write_failed')));
        break;
      }
    } catch (e) {
      failed.push(item.label + ': ' + tt('ctrl.lost'));
      break;
    }
  }
  settingsBusy = false;
  if (failed.length) {
    setText('settings-status', failed[0]);
  } else {
    settingsDirty = false;
    setText('settings-status', tt('ctrl.written'));
  }
  await pollAll();
}

function renderTables(){
  if (!$('register-tbody')) return;
  const search = ($('register-search')?.value || '').toLowerCase();
  const showDecoded = $('btn-decoded')?.getAttribute('aria-pressed') !== 'false';
  const tbody = $('register-tbody');
  const arr = currentTab === 'input' ? (state.input || []) : (state.holding || []);
  const max = currentTab === 'input' ? 98 : 113;
  let html = '', count = 0;
  for (let i = 0; i < max; i++) {
    const raw = arr[i] ?? 0;
    const name = currentTab === 'input' ? (NAMES[i] || tt('reg.input_n', {n: i})) : (HOLD_NAMES[i] || tt('reg.holding_n', {n: i}));
    const decoded = decodeValue(i, raw, currentTab === 'holding');
    const unit = currentTab === 'input' ? (UNITS[i] || '') : '';
    const row = [String(i), chunkOf(i), String(raw), name, decoded].join(' ').toLowerCase();
    if (search && !row.includes(search)) continue;
    count++;
    html += `<tr><td><b>${i}</b></td><td>${chunkOf(i)}</td><td>${raw}</td>${showDecoded ? `<td>${decoded}</td>` : '<td>—</td>'}<td>${unit}</td><td>${name}</td></tr>`;
  }
  tbody.innerHTML = html || '<tr><td colspan="6">' + tt('reg.no_match') + '</td></tr>';
  const mode = dataMode();
  setText('register-count', tt('reg.rows', {n: count}) + (mode === 'empty' || mode === 'offline' ? tt('reg.no_read') : mode === 'stale' ? tt('reg.last_good') : ''));
}

function bmsEtaText(j){
  /* Direction from pack current only. Charging shows full ETA,
   * discharging shows empty ETA. No fallback to the other
   * direction. */
  if (!j || !j.online) return '—';
  const current = Number(j.battery_current || 0);
  const fullH = Number(j.time_to_full_h);
  const emptyH = Number(j.time_to_empty_h);
  if (current > 0.2 && Number.isFinite(fullH) && fullH >= 0 && fullH <= 1000) {
    return tt('jk.eta_full', {t: formatEtaHours(fullH)});
  }
  if (current < -0.2 && Number.isFinite(emptyH) && emptyH >= 0 && emptyH <= 1000) {
    return tt('jk.eta_empty', {t: formatEtaHours(emptyH)});
  }
  return '—';
}

function formatEtaHours(hours){
  const h = Number(hours);
  if (!Number.isFinite(h) || h < 0 || h > 1000) return '—';
  const totalMinutes = Math.max(0, Math.round(h * 60));
  return Math.floor(totalMinutes / 60) + 'h ' + String(totalMinutes % 60).padStart(2, '0') + 'm';
}

function flowEtaText(j){
  /* Battery line in the power flow: same direction rule as the BMS ETA
   * card. A missing estimate shows — alone, without a direction. */
  const current = Number(j.battery_current || 0);
  if (Math.abs(current) <= 0.2) return '—';
  const time = formatEtaHours(current > 0 ? j.time_to_full_h : j.time_to_empty_h);
  if (time === '—') return time;
  return tt(current > 0 ? 'flow.full_in' : 'flow.empty_in', {t: time});
}

function renderDashBmsEta(j){
  /* Show only Full while charging, only Empty while discharging.
   * Idle/offline hide the direction label and show —. */
  let label = '';
  let eta = '—';
  if (j && j.online) {
    const current = Number(j.battery_current || 0);
    if (current > 0.2) {
      label = tt('bms.full');
      eta = formatEtaHours(j.time_to_full_h);
    } else if (current < -0.2) {
      label = tt('bms.empty');
      eta = formatEtaHours(j.time_to_empty_h);
    }
  }
  const dir = $('dash-bms-eta-dir');
  if (dir) {
    dir.textContent = label;
    dir.hidden = !label;
  }
  setText('dash-bms-eta', eta);
}

let balanceTimer;
function renderBalance(j){
  // Settings and device-info notifications can keep j.online true without
  // cell data. Also expire the last reading if the next poll hangs.
  clearTimeout(balanceTimer);
  const age = j.cell_age_ms;
  const remaining = 15000 - age - (Date.now() - state.jkRequestedAt);
  const live = j.enabled && j.connected && j.online && !state.jkFetchFailed &&
    Number.isFinite(age) && age >= 0 && remaining > 0 &&
    typeof j.balancing_active === 'boolean' && Number.isFinite(j.balance_current_a);
  const active = live && j.balancing_active;
  const amps = j.balance_current_a;
  const high = j.estimated_high_cell, low = j.estimated_low_cell;
  const inPack = n => Number.isInteger(n) && n >= 1 && n <= j.cell_count;
  const estimated = active && high !== low && inPack(high) && inPack(low);
  const badge = $('balance-status');
  if (badge) badge.className = 'status-badge' + (active ? ' ok' : '');
  setText('balance-status', live ? tt(active ? 'bms.balance_active' : 'bms.balance_idle') : '—');
  setText('balance-amps', live ? (amps > 0 ? '+' : '') + amps.toFixed(3) + ' A' : '');
  setText('balance-cells', estimated ? tt('bms.balance_cells', {high, low}) : '');
  if (live) balanceTimer = setTimeout(() => {
    renderBalance({});
    document.querySelectorAll('.balance-mark').forEach(el => el.remove());
  }, remaining);
  return n => estimated && (n === high || n === low)
    ? `<abbr class="balance-mark" title="${tt('bms.balance_hint')}">${tt('bms.balance_mark')}</abbr>` : '';
}

function renderDashBms(){
  if (!$('dash-bms-status')) return;
  const j = state.jk || {};
  const balanceMark = renderBalance(j);
  const online = bmsOnline();
  const lost = !!(j.online && !online);
  const status = j.enabled === false ? tt('bms.disabled') : (online ? tt('bms.connected') : (lost ? tt('flow.stale') : (j.connected ? tt('badge.connecting') : tt('bms.not_connected'))));
  setText('dash-bms-status', status);
  $('dash-bms-status').className = 'status-badge ' + (online ? 'ok' : (lost || j.enabled === false ? 'warn' : 'bad'));
  document.querySelectorAll('#bms-metrics .metric').forEach(c => c.classList.toggle('is-empty', !online));
  const bar = $('dash-bms-soc-bar');
  setText('dash-bms-mac', j.mac ? ((j.name ? j.name + ' · ' : '') + j.mac) : tt('bms.no_selected'));
  const grid = $('dash-bms-cell-grid');
  if (!online) {
    if (bar) bar.style.width = '0';
    ['dash-bms-soc','dash-bms-remain','dash-bms-cells','dash-bms-eta','dash-bms-v','dash-bms-a','dash-bms-w','dash-bms-flow','dash-bms-avg','dash-bms-delta','dash-bms-min','dash-bms-max','dash-bms-mos','dash-bms-charge','dash-bms-discharge','dash-bms-errors','dash-bms-errors-hex','dash-bms-age'].forEach(id => setText(id, '—'));
    if ($('dash-bms-eta-dir')) { $('dash-bms-eta-dir').textContent = ''; $('dash-bms-eta-dir').hidden = true; }
    if ($('dash-bms-flow')) $('dash-bms-flow').className = 'status-badge';
    setText('dash-bms-note', j.enabled === false ? tt('bms.off_note') : tt('bms.offline_note'));
    if (grid) grid.innerHTML = '<span class="muted">' + tt('bms.no_cells') + '</span>';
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
  if (bar) {
    /* Colour steps match the LCD display: 10% and 20%. */
    const soc = Math.max(0, Math.min(100, Number(j.soc) || 0));
    bar.style.width = soc + '%';
    bar.className = soc <= 10 ? 'bad' : (soc <= 20 ? 'warn' : '');
  }
  const capacity = j.settings_valid ? Number(j.nominal_capacity_ah) : 0;
  setText('dash-bms-remain', Number(j.remaining_capacity_ah || 0).toFixed(1) + (capacity > 0 ? ' / ' + capacity.toFixed(0) : ''));
  setText('dash-bms-cells', j.cell_count ?? '—');
  setText('dash-bms-v', Number(j.battery_voltage || 0).toFixed(2));
  setText('dash-bms-a', Number(j.battery_current || 0).toFixed(2));
  /* Magnitude only: the badge under it gives the direction. */
  setText('dash-bms-w', Math.abs(bmsPower()).toFixed(0));
  const amps = Number(j.battery_current || 0);
  const flow = $('dash-bms-flow');
  if (amps > 0.2) {
    setText('dash-bms-flow', tt('bms.charging'));
    if (flow) flow.className = 'status-badge ok';
  } else if (amps < -0.2) {
    setText('dash-bms-flow', tt('bms.discharging'));
    if (flow) flow.className = 'status-badge warn';
  } else {
    setText('dash-bms-flow', tt('bms.idle'));
    if (flow) flow.className = 'status-badge';
  }
  renderDashBmsEta(j);
  setText('dash-bms-avg', Number(j.avg_cell_voltage || 0).toFixed(3));
  setText('dash-bms-delta', (Number(j.delta_cell_voltage || 0) * 1000).toFixed(0));
  setText('dash-bms-min', cells.length ? ('#' + (minI + 1) + ' · ' + cells[minI].toFixed(3) + ' V') : '—');
  setText('dash-bms-max', cells.length ? ('#' + (maxI + 1) + ' · ' + cells[maxI].toFixed(3) + ' V') : '—');
  setText('dash-bms-mos', Number(j.mos_temp || 0).toFixed(1));
  setText('dash-bms-charge', j.charge_mosfet ? tt('bms.on') : tt('bms.off'));
  setText('dash-bms-discharge', j.discharge_mosfet ? tt('bms.on') : tt('bms.off'));
  setText('dash-bms-errors', jkErrorText(j.errors));
  setText('dash-bms-errors-hex', hex32(j.errors));
  setText('dash-bms-age', ageText(j.last_update_ms));
  setText('dash-bms-note', '');
  if (grid) {
    grid.innerHTML = cells.length
      ? cells.map((v, i) => `<div class="bms-cell${i === minI ? ' min' : ''}${i === maxI ? ' max' : ''}"><span class="n">${tt('bms.cell')} ${i + 1}${i === minI ? ' ' + tt('bms.min') : ''}${i === maxI ? ' ' + tt('bms.max') : ''}</span><span class="v">${Number(v).toFixed(3)} V</span>${balanceMark(i + 1)}</div>`).join('')
      : '<span class="muted">' + tt('bms.no_cells') + '</span>';
  }
}

function renderJk(){
  const j = state.jk || {};
  if (!$('jk-summary-status')) return;
  if (!state.jkRequestedAt && !state.jkFetchFailed) { renderJkConfig(j); return; }
  const balanceMark = renderBalance(j);
  const jkStatus = j.enabled === false ? tt('bms.disabled') : (j.online ? tt('bms.connected') : (j.connected ? tt('badge.connecting') : tt('bms.not_connected')));
  setText('jk-summary-status', jkStatus);
  setText('jk-summary-mac', j.mac || '—');
  const disconnectBtn = $('btn-jk-disconnect');
  if (disconnectBtn) disconnectBtn.disabled = j.enabled === false && !j.connected;
  if ($('jk-mac') && j.mac && !editing('jk-form') && !$('jk-mac').value) $('jk-mac').value = j.mac;
  setText('jk-summary-cells', j.cell_count ?? '—');
  setText('jk-summary-soc', j.online ? ((j.soc ?? '—') + '%') : '—');
  setText('jk-summary-power', j.online ? `${(j.battery_voltage || 0).toFixed(2)} V · ${(j.battery_current || 0).toFixed(2)} A` : '—');
  setText('jk-summary-avg', j.online ? `${(j.avg_cell_voltage || 0).toFixed(3)} V / Δ ${(j.delta_cell_voltage || 0).toFixed(3)} V` : '—');
  /* JK-BMS ETA card (distinct from the dashboard BMS ETA block): reuse the
   * existing GET /jk_bms poll via state.jk — no new fetch. bmsEtaText()
   * shows 'ETA full Xh Ym' only while charging and 'ETA empty Xh Ym' only
   * while discharging. Slope and sample count are shown whenever the BMS is
   * online (fresh GET /jk_bms data), otherwise cleared. */
  setText('jk-eta', bmsEtaText(j));
  if (j.online) {
    setText('jk-eta-slope', (Number(j.trend_slope_pct_per_h || 0).toFixed(2) + ' %/h'));
    setText('jk-eta-samples', String(j.trend_sample_count ?? '—'));
  } else {
    setText('jk-eta-slope', '—');
    setText('jk-eta-samples', '—');
  }
  setText('jk-summary-mos', j.online ? ((j.mos_temp || 0).toFixed(1) + ' °C') : '—');
  setText('jk-summary-errors', j.online ? (jkErrorText(j.errors) + ' · ' + hex32(j.errors)) : '—');
  /* Only show the cells reported in cell_count. Unused trailing entries in
   * the 32-slot array read 0.000 V and would otherwise always win MIN. */
  const count = Math.min(Number(j.cell_count) || 0, (j.cell_voltages || []).length);
  const cells = (count ? (j.cell_voltages || []).slice(0, count) : (j.cell_voltages || []))
    .map((v, i) => ({voltage:v, resistance:(j.cell_resistances || [])[i] || 0}));
  const tbody = $('jk-cells');
  if (tbody) {
    if (!j.online || !cells.length) {
      tbody.innerHTML = j.enabled === false
        ? '<tr><td colspan="6">' + tt('jk.disabled_cells') + '</td></tr>'
        : '<tr><td colspan="6">' + tt('jk.no_data') + '</td></tr>';
    } else {
      let minC = cells[0], maxC = cells[0];
      cells.forEach(c => { if (c.voltage < minC.voltage) minC = c; if (c.voltage > maxC.voltage) maxC = c; });
      const minIdx = cells.indexOf(minC) + 1, maxIdx = cells.indexOf(maxC) + 1;
      tbody.innerHTML = cells.map((c, idx) => `<tr><td>${idx + 1}</td><td>${c.voltage.toFixed(3)} V</td><td>${c.resistance.toFixed(3)} Ω</td><td>${idx + 1 === maxIdx ? 'MAX' : idx + 1 === minIdx ? 'MIN' : ''}${balanceMark(idx + 1)}</td><td>${j.charge_mosfet ? 'ON' : 'OFF'} / ${j.discharge_mosfet ? 'ON' : 'OFF'}</td><td>${j.cell_uvp} / ${j.cell_ovp} V</td></tr>`).join('');
    }
  }
  if (j.online) setText('jk-settings', tt('jk.settings_line', {n: j.cell_count, chg: j.max_charge_current, dis: j.max_discharge_current}));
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
    if (el.parentElement.classList.contains('field')) el.parentElement.hidden = el.hidden;
  });
  document.querySelectorAll('.jk-config-group').forEach(group => {
    const fields = [...group.querySelectorAll('label')];
    group.hidden = fields.length > 0 && fields.every(label => label.hidden);
  });
  const unsupported = document.querySelectorAll('#fav-bms .field[hidden]').length;
  if ($('fav-unsupported')) $('fav-unsupported').hidden = !unsupported;
  setText('fav-unsupported', unsupported ? tt('fav.unsupported', {n: unsupported}) : '');
}

function jkSoftwareMajor(j){
  return parseInt(String(j.sw || ''), 10) || 0;
}

function renderJkConfig(j){
  const form = $('jk-config-form');
  if (!form) return;
  const ready = !!(j.online && j.settings_valid && j.device_info_valid && jkSoftwareMajor(j) >= 11);
  applyJkCommandVisibility(j);
  formControls('jk-config-form').forEach(el => { el.disabled = !ready || jkConfigBusy; });
  if (!ready) {
    jkConfigDirty = false;
    if (j.enabled === false) setText('jk-config-status', tt('jk.cfg_connect'));
    else if (j.online && j.settings_valid && j.sw && jkSoftwareMajor(j) < 11) setText('jk-config-status', tt('jk.cfg_sw'));
    else setText('jk-config-status', tt('jk.cfg_wait'));
    return;
  }
  if (jkConfigDirty || editing('jk-config-form') || jkConfigBusy) {
    if (!jkConfigBusy) setText('jk-config-status', tt('ctrl.unsaved'));
    return;
  }
  JK_CONFIG_FIELDS.forEach(([key, id, prop, kind]) => {
    const el = $(id);
    if (!el || el.closest('label')?.hidden) return;
    if (kind === 'switch') el.checked = !!j[prop];
    else if (j[prop] != null) el.value = j[prop];
  });
  setText('jk-config-status', tt('jk.cfg_loaded'));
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
      setText('jk-config-status', controlName(el) + ': ' + tt('jk.cfg_number'));
      return;
    }
    if (kind === 'int' && !Number.isInteger(next)) {
      setText('jk-config-status', controlName(el) + ': ' + tt('jk.cfg_int'));
      return;
    }
    const tolerance = kind === 'int' || isSwitch ? 0 : 0.0005;
    if (Math.abs(next - prev) > tolerance) changes.push([key, next, prev]);
  }
  if (!changes.length) {
    jkConfigDirty = false;
    setText('jk-config-status', tt('jk.cfg_none'));
    return;
  }
  const risky = changes.some(([key, next]) => ((key === 'charging' || key === 'discharging') && next === 0) || key === 'cell_count' || key === 'capacity_ah' || key === 'emergency' || key === 'disable_temp_sensors' || key === 'disable_pcl' || key === 'gps_lock_charging' || key === 'gps_lock_discharging');
  const elementFor = ([key]) => $(JK_CONFIG_FIELDS.find(field => field[0] === key)[1]);
  const invalid = changes.map(elementFor).find(el => !el.checkValidity());
  if (invalid) {
    setText('jk-config-status', tt('fav.invalid', {label: controlName(invalid)}));
    return;
  }
  const {others} = splitByFavorites(changes, change => elementFor(change).id);
  const questions = [];
  if (others.length) questions.push(tt('fav.also', {tab: tt('tab.bms'), list: others.map(change => controlName(elementFor(change))).join(', ')}));
  if (risky) questions.push(tt('jk.cfg_risky'));
  else if (others.length) questions.push(tt('fav.continue'));
  if (questions.length && !confirm(questions.join('\n'))) return;
  jkConfigBusy = true;
  renderJkConfig(j);
  let error = '';
  try {
    for (const [key, next] of changes) {
      const response = await postFetch('/jk_bms_config?key=' + encodeURIComponent(key) + '&value=' + encodeURIComponent(next));
      const body = await response.json().catch(() => null);
      if (!response.ok || !body || !body.ok) {
        error = (body && body.error) || tt('jk.cfg_reject');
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
    setText('jk-config-status', error || tt('jk.cfg_written'));
  }
}

function renderMqtt(){
  const m = state.mqtt;
  if (!m || !$('mqtt-host')) return;
  const mqttLabel = m.connected ? tt('set.mqtt_connected') : (m.enabled ? tt('set.mqtt_connecting') : tt('set.mqtt_none'));
  setText('mqtt-status', mqttLabel);
  setHtml('mqtt-card-status', 'MQTT: <b>' + mqttLabel + '</b>');
  if ($('mqtt-log') && !mqttLogHold) {
    setText('mqtt-log', m.connected ? tt('set.mqtt_broker_ok') : (m.enabled ? tt('set.mqtt_broker_wait') : tt('set.mqtt_off')));
  }
  if (!editing('mqtt-form')) {
    if (m.host) $('mqtt-host').value = m.host;
    if (m.port) $('mqtt-port').value = m.port;
    if (m.user) $('mqtt-user').value = m.user;
    if (m.growatt_topic) $('mqtt-topic').value = m.growatt_topic;
    if (m.jk_bms_topic) $('mqtt-jk-topic').value = m.jk_bms_topic;
    if ($('mqtt-tls') && m.use_tls != null) $('mqtt-tls').checked = !!m.use_tls;
  }
  const d = $('btn-mqtt-disconnect'); if (d) d.disabled = !m.connected;
}

function renderSyslog(){
  const s = state.syslog;
  if (!s || !$('syslog-host')) return;
  const levelNames = [tt('set.debug'), tt('set.info'), tt('set.warn'), tt('set.error')];
  const channel = (key, on, lvl) => tt(key) + ': ' + (!on ? tt('set.syslog_channel_off') : lvl == null ? '—' : (levelNames[lvl] ?? tt('set.level_n', {n: lvl})));
  const channels = channel('set.syslog_channel_debug', s.debug_enabled, s.level) + ' · ' + channel('set.syslog_channel_device', s.device_enabled, s.device_level);
  const syslogLine = (s.host || '—') + (s.port ? ':' + s.port : '') + ' · ' + (s.tag || '—') + ' · ' + channels + ' · ' + tt('set.syslog_sent') + ' ' + (s.sent ?? 0) + ' / ' + tt('set.syslog_dropped') + ' ' + (s.dropped ?? 0) + (s.queued != null ? ' · ' + tt('set.syslog_queued') + ' ' + s.queued : '');
  setText('syslog-status', (s.enabled ? tt('set.syslog_on') : tt('set.syslog_off')) + ': ' + syslogLine + (s.compile_enabled === false ? tt('set.syslog_not_compiled') : ''));
  if (!editing('syslog-form')) {
    if (s.host) $('syslog-host').value = s.host;
    if (s.port) $('syslog-port').value = s.port;
    if (s.tag) $('syslog-tag').value = s.tag;
    if (s.level != null && $('syslog-level')) $('syslog-level').value = String(s.level);
    if ($('syslog-enabled')) $('syslog-enabled').checked = !!s.enabled;
    if ($('syslog-debug-enabled')) $('syslog-debug-enabled').checked = !!s.debug_enabled;
    if ($('syslog-device-enabled')) $('syslog-device-enabled').checked = !!s.device_enabled;
    if (s.device_level != null && $('syslog-device-level')) $('syslog-device-level').value = String(s.device_level);
  }
}

function renderDeviceId(){
  const id = String(state.device_id || '').trim();
  setText('device-id', id ? '· ' + id : '');
  if ($('device-id-input') && !editing('device-id-form')) $('device-id-input').value = state.device_id || '';
}

function renderWifi(){
  const w = state.wifi;
  if (!w || !$('wifi-current')) return;
  setText('wifi-mode', w.mode || '—');
  setText('wifi-sta', w.sta_connected ? tt('set.wifi_connected', {ip: w.sta_ip}) : tt('set.wifi_off'));
  setText('wifi-current', w.sta_ssid ? (w.sta_connected && w.sta_ip ? tt('set.home_ip', {ssid: w.sta_ssid, ip: w.sta_ip}) : tt('set.home_ssid', {ssid: w.sta_ssid})) : tt('set.ap', {ssid: w.ap_ssid || 'ESPGrowatt-Test'}));
  if (!editing('wifi-form')) {
    if (w.sta_ssid && $('wifi-ssid')) $('wifi-ssid').value = w.sta_ssid;
    const e = $('wifi-enabled'); if (e) e.checked = !!w.sta_enabled;
    if (w.ap_channel && $('wifi-channel')) $('wifi-channel').value = w.ap_channel;
    if (w.ap_max_sta && $('wifi-max-sta')) $('wifi-max-sta').value = w.ap_max_sta;
  }
}

function renderErrorLog(){
  const list = $('error-log');
  if (!list) return;
  setText('device-time', state.device_time || '—');
  const rows = state.error_log || [];
  if (!rows.length) {
    list.innerHTML = '<li class="muted">' + tt('error.none') + '</li>';
    return;
  }
  list.innerHTML = rows.map(row => `<li><span class="when">${esc(row.when || tt('error.clock'))} · ${esc(row.source || '')}</span>${esc(row.text || '')}</li>`).join('');
}

function renderDiag(){
  if (!$('diag-req')) return;
  setText('diag-error', plainError(state.last_error) || tt('err.none'));
  setText('diag-tcp', location.hostname + ':1234');
  setText('diag-req', state.last_request_hex || '—');
  setText('diag-resp', state.last_response_hex || '—');
  setText('log-stream', (state.log || []).slice(0, 12).join('\n') || tt('diag.no_log'));
}

function renderAll(){
  renderDeviceId();
  renderBanner();
  renderMetrics();
  renderFlow();
  renderDashBms();
  renderErrorLog();
  renderControls();
  renderTables();
  renderJk();
  renderMqtt();
  renderSyslog();
  renderWifi();
  renderDiag();
}

let versionLoaded = false;
let rawScanUntil = 0;
let settingsTab = null; // open tab on /settings, null on other pages

/* On /settings only the open tab's data is requested. Read at each step, so
 * a tab switch during a poll also stops the rest of the old tab's requests. */
function wants(what){
  if (!settingsTab) return what === 'jk' && !!$('dash-bms-status');
  if (settingsTab === 'favorites') return what === 'jk' && STARS.some(star => star.group === 'bms' && isStarred(star.key));
  if (settingsTab === 'bms') return what === 'jk' || what === 'jkScan';
  return settingsTab === 'general' && what === 'general';
}

async function pollAll(){
  if (document.hidden || pollBusy || settingsBusy || performance.now() < rawScanUntil) return;
  pollBusy = true;
  const tab = settingsTab;
  try {
    // Share one budget across sequential GETs, even on the settings page.
    const deadline = performance.now() + JSON_TIMEOUT_MS;
    if (!prefsLoaded) await loadPrefs(deadline);
    // Every page needs status for the header, the banner, and the device id.
    const s = await fetchJson('/status.json', deadline);
    if (s) { state = Object.assign(state, s); fetchFailed = false; }
    else fetchFailed = true;
    if (wants('jk')) {
      const requestedAt = Date.now();
      const jk = await fetchJson('/jk_bms', deadline);
      if (jk) { state.jk = jk; state.jkRequestedAt = requestedAt; state.jkFetchFailed = false; }
      else state.jkFetchFailed = true;
    }
    if (wants('general')) {
      const mqtt = await fetchJson('/mqtt_status', deadline);
      if (mqtt) state.mqtt = mqtt;
    }
    if (wants('general')) {
      const syslog = await fetchJson('/syslog_status', deadline);
      if (syslog) state.syslog = syslog;
    }
    if (wants('general')) {
      const wifi = await fetchJson('/wifi_status', deadline);
      if (wifi) state.wifi = wifi;
    }
    if (wants('general')) await renderPin(deadline);
    if (wants('general')) await renderWifiScan(deadline);
    if (!versionLoaded) {
      const ver = await fetchJson('/version', deadline);
      if (ver && ver.ui) document.querySelectorAll('.fw-version').forEach(el => { el.textContent = ver.ui; });
      if ($('diag-version') && ver) setText('diag-version', (ver.ui || ver.version) + ' · ' + ver.partition);
      if (ver) versionLoaded = true;
    }
    if (wants('jkScan')) await renderScan(deadline);
    renderAll();
  } finally {
    pollBusy = false;
  }
  if (tab !== settingsTab) pollAll();
}

/* ---- Settings tabs ---- */
const SETTINGS_TABS = ['favorites','inverter','bms','general'];

function showSettingsTab(){
  if (!$('settings-tabs')) return;
  const hash = location.hash.slice(1);
  const next = SETTINGS_TABS.includes(hash) ? hash : 'favorites';
  if (next === settingsTab) return;
  settingsTab = next;
  document.querySelectorAll('.page-tab').forEach(btn => {
    const on = btn.dataset.panel === next;
    btn.setAttribute('aria-selected', String(on));
    btn.tabIndex = on ? 0 : -1;
    $('panel-' + btn.dataset.panel).hidden = !on;
  });
  renderFavorites();
}

function initSettingsTabs(){
  const bar = $('settings-tabs');
  if (!bar) return;
  const tabs = [...bar.querySelectorAll('.page-tab')];
  bar.addEventListener('click', e => {
    const btn = e.target.closest('.page-tab');
    if (btn && btn.dataset.panel !== settingsTab) location.hash = btn.dataset.panel;
  });
  bar.addEventListener('keydown', e => {
    const at = tabs.indexOf(document.activeElement);
    const to = {ArrowRight:at + 1, ArrowLeft:at - 1, Home:0, End:tabs.length - 1}[e.key];
    if (at < 0 || to === undefined) return;
    e.preventDefault();
    tabs[(to + tabs.length) % tabs.length].focus();
  });
  window.addEventListener('hashchange', () => { showSettingsTab(); renderAll(); pollAll(); });
  showSettingsTab();
}

/* ---- Favorites and the diagnostics flag (GET/POST /ui_prefs) ----
 * There is one element per control. While Favorites is open the starred
 * controls, their Save button and status line sit in the Favorites forms; on
 * any other tab they are back home. Values, limits, disabled state and the
 * save code therefore cannot differ between the two places. */
const STARS = [];           // {key, group, input, field, home, dest}
let savedFavorites = [];    // device list, including keys this UI does not know
const pendingStars = new Map();
let savedDiagnostics = localStorage.getItem('espgrowatt-diag') === '1';
let pendingDiagnostics = null;
let prefsLoaded = false;
let prefsBusy = false;
let prefsTimer;
let toastTimer;

function controlName(el){
  const label = el.closest('label');
  return (label?.querySelector('[data-i18n]') || label)?.textContent.trim() || '';
}
function isStarred(key){ return pendingStars.has(key) ? pendingStars.get(key) : savedFavorites.includes(key); }
function splitByFavorites(changes, idOf){
  const visible = change => settingsTab !== 'favorites' || !!$(idOf(change)).closest('#panel-favorites');
  return {shown: changes.filter(visible), others: changes.filter(change => !visible(change))};
}

function initStars(){
  if (!$('settings-form')) return;
  const add = (key, group, id, dest) => {
    const input = $(id);
    const label = input && input.closest('label');
    if (!label) return;
    const field = document.createElement('div');
    field.className = 'field';
    label.before(field);
    const star = document.createElement('span');
    star.className = 'star';
    star.innerHTML = '<input type="checkbox" class="star-box"><i aria-hidden="true"></i>';
    field.append(label, star);
    const box = star.firstChild;
    // Keep star events away from the form handlers that mark edits.
    ['input','change'].forEach(type => star.addEventListener(type, e => e.stopPropagation()));
    box.addEventListener('change', () => toggleStar(key, box));
    STARS.push({key, group, input, field, box, dest, home: document.createComment(key)});
  };
  add('poll', 'inverter', 'poll-interval', $('fav-poll'));
  const inverterGrid = $('fav-inverter').firstElementChild;
  const bmsGrid = $('fav-bms').firstElementChild;
  Object.keys(SETTING_IDS).forEach(addr => add('i' + addr, 'inverter', SETTING_IDS[addr], inverterGrid));
  JK_CONFIG_FIELDS.forEach(([, id]) => add('b' + id.slice('jk-cfg-'.length), 'bms', id, bmsGrid));
  // Favorites follow the order of the home tabs.
  STARS.sort((a, b) => a.field.compareDocumentPosition(b.field) & Node.DOCUMENT_POSITION_FOLLOWING ? -1 : 1);
  // The Save button and messages travel with the controls.
  [['settings-note','fav-inverter','fav-poll'],['settings-save-row','fav-inverter'],['settings-status','fav-inverter'],
   ['jk-config-save-row','fav-bms'],['jk-config-status','fav-bms']].forEach(([id, form, before]) => {
    SAVE_PARTS.push({el: $(id), form: $(form), before: before && $(before), home: document.createComment(id)});
  });
}
const SAVE_PARTS = [];

function place(node, home, dest, before){
  if (dest) {
    if (dest.contains(node)) return;
    node.before(home);
    dest.insertBefore(node, before || null);
  } else if (home.parentNode) home.replaceWith(node);
}

function renderFavorites(){
  if (!STARS.length) return;
  const open = settingsTab === 'favorites';
  const next = new Map(); // next placed sibling per grid, walking backwards
  for (let i = STARS.length - 1; i >= 0; i--) {
    const star = STARS[i];
    const on = isStarred(star.key);
    const name = tt('fav.star', {name: controlName(star.input)});
    star.box.checked = on;
    star.box.setAttribute('aria-label', name);
    star.box.title = name;
    place(star.field, star.home, open && on ? star.dest : null, next.get(star.dest));
    if (open && on) next.set(star.dest, star.field);
  }
  const has = id => $(id).querySelector('.field') !== null;
  // The hint goes under the card heading, the other parts at the end of the form.
  SAVE_PARTS.forEach(part => place(part.el, part.home, open && has(part.form.id) ? (part.before?.parentNode || part.form) : null, part.before));
  if (!open) return;
  $('fav-inverter').hidden = !has('fav-inverter');
  $('fav-inverter-card').hidden = !has('fav-inverter-card');
  $('fav-bms-card').hidden = !has('fav-bms');
  $('fav-empty').hidden = has('panel-favorites');
  $('fav-loading').hidden = prefsLoaded;
  $('fav-help').hidden = !prefsLoaded;
}

function toggleStar(key, box){
  // Removing a favorite moves its star out of the tab; keep keyboard focus here.
  const boxes = [...document.querySelectorAll('#panel-favorites .star-box')].filter(el => el.offsetParent);
  const at = boxes.indexOf(box);
  pendingStars.set(key, box.checked);
  renderFavorites();
  if (at >= 0) (boxes[at + 1] || boxes[at - 1] || $('tab-favorites')).focus();
  schedulePrefs();
}

function renderDiagnosticsLink(){
  const on = pendingDiagnostics ?? savedDiagnostics;
  if ($('nav-diagnostics')) $('nav-diagnostics').hidden = !on;
  if ($('ui-diagnostics')) $('ui-diagnostics').checked = on;
}

function applyPrefs(prefs){
  savedFavorites = Array.isArray(prefs.favorites) ? prefs.favorites : [];
  savedDiagnostics = !!prefs.diagnostics;
  prefsLoaded = true;
  try { localStorage.setItem('espgrowatt-diag', savedDiagnostics ? '1' : '0'); } catch (e) { /* cache only */ }
  renderFavorites();
  renderDiagnosticsLink();
}
async function loadPrefs(deadline){
  const prefs = await fetchJson('/ui_prefs', deadline);
  if (prefs && !prefsLoaded) applyPrefs(prefs);
}

function toast(text){
  setText('prefs-status', text);
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => setText('prefs-status', ''), 8000);
}
function schedulePrefs(){
  clearTimeout(prefsTimer);
  prefsTimer = setTimeout(savePrefs, 250);
}

/* Returns an error message key, or '' when saved. */
async function writePrefs(stars, diagnostics){
  if (!await ensurePin()) return 'fav.need_pin';
  // Merge into the device's current list so another browser's stars survive.
  const current = await fetchJson('/ui_prefs');
  if (!current) return 'fav.save_fail';
  const favorites = (current.favorites || []).filter(key => !stars.has(key));
  stars.forEach((on, key) => { if (on) favorites.push(key); });
  const body = 'favorites=' + favorites.join(',') + (diagnostics === null ? '' : '&diagnostics=' + (diagnostics ? 1 : 0));
  const send = () => fetch('/ui_prefs', {method:'POST', body, headers: pinHeaders({'Content-Type':'application/x-www-form-urlencoded'})});
  try {
    let response = await send();
    if (response.status === 401) {
      sessionStorage.removeItem('espgrowatt-pin');
      if (!await ensurePin()) return 'fav.need_pin';
      response = await send();
      if (response.status === 401) sessionStorage.removeItem('espgrowatt-pin');
    }
    if (!response.ok) return response.status === 401 ? 'fav.need_pin' : 'fav.save_fail';
  } catch (e) {
    return 'fav.save_fail';
  }
  applyPrefs({favorites, diagnostics: diagnostics ?? current.diagnostics});
  return '';
}

async function savePrefs(){
  if (prefsBusy || (!pendingStars.size && pendingDiagnostics === null)) return;
  prefsBusy = true;
  const stars = new Map(pendingStars);
  const diagnostics = pendingDiagnostics;
  const error = await writePrefs(stars, diagnostics);
  if (error) {
    // Roll everything back, including clicks made while the request ran.
    pendingStars.clear();
    pendingDiagnostics = null;
    toast(tt(error));
  } else {
    stars.forEach((on, key) => { if (pendingStars.get(key) === on) pendingStars.delete(key); });
    if (pendingDiagnostics === diagnostics) pendingDiagnostics = null;
    setText('prefs-status', '');
  }
  prefsBusy = false;
  renderFavorites();
  renderDiagnosticsLink();
  if (pendingStars.size || pendingDiagnostics !== null) schedulePrefs();
}

async function renderWifiScan(deadline){
  const j = await fetchJson('/wifi_scan', deadline);
  if (!j) return;
  const scanning = !!j.scanning;
  const count = j.count || 0;
  const detail = scanning ? tt('set.scan_run') : (count ? tt('set.scan_found', {n: count}) : (j.error || tt('set.scan_idle_word')));
  setHtml('wifi-scan-status', tt('jk.scan') + ': <b>' + esc(detail) + '</b>');
  const btn = $('btn-wifi-scan');
  if (btn) btn.disabled = scanning;
  const tb = $('wifi-scan-results');
  if (!tb) return;
  const networks = j.networks || [];
  const key = (scanning ? '1' : '0') + '|' + networks.map(n => [n.bssid, n.ssid, n.rssi, n.channel, n.auth].join(':')).join('|');
  if (key === wifiScanKey) return;
  wifiScanKey = key;
  tb.innerHTML = networks.map((n, i) => {
    const name = n.ssid ? n.ssid : tt('set.hidden');
    const use = n.ssid ? `<button class="btn" data-wifi-use="${i}">${tt('set.use')}</button>` : '';
    return `<tr><td>${esc(name)}</td><td>${n.rssi} dBm</td><td>${n.channel}</td><td>${esc(n.auth || '—')}</td><td>${use}</td></tr>`;
  }).join('') || '<tr><td colspan="5">' + tt('set.no_scan') + '</td></tr>';
  tb.querySelectorAll('[data-wifi-use]').forEach(b => b.addEventListener('click', () => {
    const match = networks[+b.dataset.wifiUse];
    if (!match || !match.ssid || !$('wifi-ssid')) return;
    $('wifi-ssid').value = match.ssid;
    wifiOpenNetwork = !!match.open;
    if ($('wifi-enabled')) $('wifi-enabled').checked = true;
    const pass = $('wifi-password');
    if (pass) {
      pass.value = '';
      pass.placeholder = wifiOpenNetwork ? tt('set.open_net') : tt('set.enter_pass');
      if (!wifiOpenNetwork) pass.focus();
    }
  }));
}

async function renderScan(deadline){
  const j = await fetchJson('/jk_bms_scan', deadline);
  if (!j) return;
  setHtml('jk-scan-status', tt('jk.scan') + ': <b>' + (j.scanning ? tt('set.scan_run') : tt('set.scan_idle_word')) + '</b> · ' + tt('set.scan_found', {n: j.count}));
  const tb = $('jk-scan-devices');
  if (!tb) return;
  tb.innerHTML = (j.devices || []).sort((a, b) => b.rssi - a.rssi).map(d => `<tr><td>${esc(d.mac)}</td><td>${esc(d.name || '—')}</td><td>${d.rssi} dBm</td><td>${d.has_ffe0 ? tt('jk.yes') : tt('jk.no')}</td><td><button class="btn" data-connect="${d.index}">${tt('jk.connect')}</button></td></tr>`).join('') || '<tr><td colspan="5">' + tt('jk.no_ble') + '</td></tr>';
  tb.querySelectorAll('[data-connect]').forEach(b => b.addEventListener('click', async () => {
    await postFetch('/jk_bms_scan_connect?index=' + b.dataset.connect);
    const match = (j.devices || []).find(d => d.index === +b.dataset.connect);
    if (match && $('jk-mac')) $('jk-mac').value = match.mac;
    await renderScan();
    pollAll();
  }));
}

document.querySelectorAll('#registers .tab').forEach(btn => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('#registers .tab').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    currentTab = btn.dataset.tab;
    renderTables();
  });
});
if ($('register-search')) $('register-search').addEventListener('input', renderTables);
if ($('btn-decoded')) $('btn-decoded').addEventListener('click', e => {
  const on = e.target.getAttribute('aria-pressed') === 'true';
  e.target.setAttribute('aria-pressed', String(!on));
  e.target.textContent = !on ? tt('reg.decoded_on') : tt('reg.decoded_off');
  renderTables();
});
if ($('btn-export-input')) $('btn-export-input').addEventListener('click', () => {
  const csv = ['index,raw,decoded,unit,name'].concat((state.input || []).map((v, i) => `${i},${v},${decodeValue(i, v)},${UNITS[i] || ''},${NAMES[i] || tt('reg.input_n', {n: i})}`)).join('\n');
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([csv], {type:'text/csv'})); a.download = 'growatt-input.csv'; a.click();
});
if ($('btn-export-holding')) $('btn-export-holding').addEventListener('click', () => {
  const csv = ['index,raw,decoded,name'].concat((state.holding || []).map((v, i) => `${i},${v},${decodeValue(i, v, true)},${HOLD_NAMES[i] || tt('reg.holding_n', {n: i})}`)).join('\n');
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([csv], {type:'text/csv'})); a.download = 'growatt-holding.csv'; a.click();
});

if ($('settings-form')) {
  [$('settings-form'), $('fav-inverter')].forEach(form => {
    form.addEventListener('input', () => { settingsDirty = true; });
    form.addEventListener('change', () => { settingsDirty = true; });
    form.addEventListener('submit', e => { e.preventDefault(); saveSettings(); });
  });
}
if ($('btn-poll-now')) $('btn-poll-now').addEventListener('click', async () => { await post('/poll'); pollAll(); });
if ($('btn-start')) $('btn-start').addEventListener('click', async () => { await post('/poll_start'); pollAll(); });
if ($('btn-stop')) $('btn-stop').addEventListener('click', async () => { await post('/poll_stop'); pollAll(); });
if ($('poll-interval')) $('poll-interval').addEventListener('change', async e => { await post('/poll_interval?interval=' + e.target.value); pollAll(); });
async function rebootDevice(statusId){
  if (!confirm(tt('ctrl.reboot_confirm'))) return;
  if (statusId) setText(statusId, tt('ctrl.rebooting'));
  await post('/reset');
}
if ($('btn-reset')) $('btn-reset').addEventListener('click', async () => { await rebootDevice(); });
if ($('btn-reboot')) $('btn-reboot').addEventListener('click', async () => { await rebootDevice('reboot-status'); });
if ($('ota-form')) $('ota-form').addEventListener('submit', async e => {
  e.preventDefault();
  const f = $('ota-file').files[0];
  if (!f) { setText('ota-status', tt('ctrl.ota_choose')); return; }
  if (!confirm(tt('ctrl.ota_confirm'))) return;
  setText('ota-status', tt('ctrl.ota_uploading'));
  const buf = await f.arrayBuffer();
  try {
    const r = await postFetch('/ota', {body:buf});
    setText('ota-status', r.ok ? tt('ctrl.ota_ok') : tt('ctrl.ota_fail'));
  } catch (err) {
    setText('ota-status', tt('ctrl.ota_fail_reconnect'));
  }
});
async function runRawScan(url, running, done){
  // The synchronous baud sweep can occupy httpd for ~40 s. Don't queue
  // polls behind it, but recover even if the POST response never arrives.
  if (performance.now() < rawScanUntil) return;
  const until = performance.now() + 60000;
  rawScanUntil = until;
  setText('diag-action', tt(running));
  await post(url);
  if (rawScanUntil !== until) return;
  rawScanUntil = 0;
  await pollAll();
  setText('diag-action', tt(done));
}
if ($('btn-raw')) $('btn-raw').addEventListener('click', () => runRawScan('/raw', 'diag.capturing', 'diag.captured'));
if ($('btn-raw-all')) $('btn-raw-all').addEventListener('click', async () => {
  if (!confirm(tt('diag.raw_confirm'))) return;
  await runRawScan('/raw_all', 'diag.raw_running', 'diag.raw_done');
});
if ($('btn-raw-baud')) $('btn-raw-baud').addEventListener('click', async () => {
  if (!confirm(tt('diag.baud_confirm'))) return;
  await runRawScan('/raw_baud_all', 'diag.baud_running', 'diag.baud_done');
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
  await postFetch('/mqtt_config?' + new URLSearchParams(params));
  mqttLogHold = true;
  setText('mqtt-log', tt('set.mqtt_saved'));
  pollAll();
  setTimeout(() => { mqttLogHold = false; }, 4000);
}
if ($('mqtt-form')) $('mqtt-form').addEventListener('submit', e => { e.preventDefault(); saveMqtt(); });
if ($('btn-mqtt-save')) $('btn-mqtt-save').addEventListener('click', saveMqtt);

async function saveSyslog(){
  if (!$('syslog-host')) return;
  const params = {
    host: $('syslog-host').value,
    port: $('syslog-port').value,
    tag: $('syslog-tag').value,
    enabled: $('syslog-enabled').checked ? '1' : '0',
    level: $('syslog-level').value,
    debug_enabled: $('syslog-debug-enabled').checked ? '1' : '0',
    device_enabled: $('syslog-device-enabled').checked ? '1' : '0',
    device_level: $('syslog-device-level').value
  };
  const response = await postFetch('/syslog_config?' + new URLSearchParams(params));
  if (response && response.ok) {
    setText('syslog-status', tt('set.syslog_saved'));
  } else if (response) {
    setText('syslog-status', tt('set.syslog_fail'));
  }
  pollAll();
}
if ($('syslog-form')) $('syslog-form').addEventListener('submit', e => { e.preventDefault(); saveSyslog(); });
if ($('btn-syslog-save')) $('btn-syslog-save').addEventListener('click', saveSyslog);
if ($('btn-mqtt-connect')) $('btn-mqtt-connect').addEventListener('click', async () => {
  mqttLogHold = false;
  setText('mqtt-log', tt('set.mqtt_broker_wait'));
  const ok = await post('/mqtt_connect');
  if (!ok) setText('mqtt-log', tt('set.mqtt_start_fail'));
  pollAll();
});
if ($('btn-mqtt-disconnect')) $('btn-mqtt-disconnect').addEventListener('click', async () => {
  await post('/mqtt_disconnect');
  mqttLogHold = true;
  setText('mqtt-log', tt('set.mqtt_disconnected'));
  pollAll();
  setTimeout(() => { mqttLogHold = false; }, 4000);
});

if ($('pin-form')) $('pin-form').addEventListener('submit', async e => {
  e.preventDefault();
  const next = ($('pin-new').value || '').trim();
  const confirmPin = ($('pin-confirm').value || '').trim();
  const current = ($('pin-current') && $('pin-current').value) || '';
  if (next.length < 4 || next.length > 31) {
    setText('pin-save-status', tt('set.pin_len'));
    return;
  }
  if (next !== confirmPin) {
    setText('pin-save-status', tt('set.pin_mismatch'));
    return;
  }
  const status = await fetchJson('/pin_status');
  if (!status) {
    setText('pin-save-status', tt('set.pin_status_fail'));
    return;
  }
  if (status.set && !current) {
    setText('pin-save-status', tt('set.pin_need_current'));
    return;
  }
  setText('pin-save-status', tt('set.saving'));
  const headers = {};
  if (status.set) headers['X-ESPGrowatt-Pin'] = current;
  const r = await fetch('/pin?pin=' + encodeURIComponent(next), {method:'POST', headers});
  if (!r.ok) {
    setText('pin-save-status', status.set ? tt('set.pin_change_fail') : tt('set.pin_save_fail'));
    return;
  }
  sessionStorage.setItem('espgrowatt-pin', next);
  $('pin-new').value = '';
  $('pin-confirm').value = '';
  if ($('pin-current')) $('pin-current').value = '';
  await renderPin();
  setText('pin-save-status', status.set ? tt('set.pin_changed') : tt('set.pin_saved'));
});

if ($('device-id-form')) $('device-id-form').addEventListener('submit', async e => {
  e.preventDefault();
  const id = ($('device-id-input').value || '').trim();
  setText('device-id-status', tt('set.saving'));
  const ok = await post('/device_id?id=' + encodeURIComponent(id));
  if (!ok) {
    setText('device-id-status', tt('set.id_fail'));
    return;
  }
  state.device_id = id;
  $('device-id-input').value = id;
  renderDeviceId();
  setText('device-id-status', id ? tt('set.id_saved') : tt('set.id_cleared'));
});

if ($('wifi-form')) $('wifi-form').addEventListener('submit', async e => {
  e.preventDefault();
  const sta = $('wifi-enabled').checked;
  const msg = sta
    ? tt('set.wifi_confirm_sta')
    : tt('set.wifi_confirm_ap');
  if (!confirm(msg)) return;
  const params = {
    ssid: $('wifi-ssid').value,
    channel: $('wifi-channel').value,
    max_sta: $('wifi-max-sta').value,
    enabled: sta ? '1' : '0'
  };
  if (wifiOpenNetwork) params.open = '1';
  else if ($('wifi-password').value) params.password = $('wifi-password').value;
  setText('wifi-save-status', tt('set.wifi_saving'));
  await postFetch('/wifi_config?' + new URLSearchParams(params));
});

if ($('btn-wifi-scan')) $('btn-wifi-scan').addEventListener('click', async () => {
  setHtml('wifi-scan-status', tt('jk.scan') + ': <b>' + tt('set.scan_run') + '</b>');
  const btn = $('btn-wifi-scan');
  if (btn) btn.disabled = true;
  try {
    await postFetch('/wifi_scan_start');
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
  await postFetch('/jk_bms_connect?mac=' + encodeURIComponent($('jk-mac').value));
  pollAll();
});
if ($('btn-jk-disconnect')) $('btn-jk-disconnect').addEventListener('click', async () => {
  await post('/jk_bms_disconnect');
  setText('jk-action', tt('jk.disconnected'));
  pollAll();
});
if ($('btn-jk-settings')) $('btn-jk-settings').addEventListener('click', async () => { await post('/jk_settings'); pollAll(); });
if ($('btn-jk-info')) $('btn-jk-info').addEventListener('click', async () => { await post('/jk_info'); pollAll(); });
if ($('btn-jk-refresh')) $('btn-jk-refresh').addEventListener('click', pollAll);
if ($('jk-config-form')) {
  [$('jk-config-form'), $('fav-bms')].forEach(form => {
    form.addEventListener('input', () => { jkConfigDirty = true; });
    form.addEventListener('change', () => { jkConfigDirty = true; });
    form.addEventListener('submit', saveJkConfig);
  });
}

if ($('ui-diagnostics')) $('ui-diagnostics').addEventListener('change', e => {
  pendingDiagnostics = e.target.checked;
  renderDiagnosticsLink();
  schedulePrefs();
});

function refreshLanguageUi(){
  if (typeof applyI18n === 'function') applyI18n();
  const decoded = $('btn-decoded');
  if (decoded) decoded.textContent = decoded.getAttribute('aria-pressed') === 'false' ? tt('reg.decoded_off') : tt('reg.decoded_on');
  const proto = $('set-li-protocol');
  if (proto) {
    const none = proto.querySelector('option[value="0"]');
    if (none) none.textContent = tt('ctrl.not_set');
  }
  wifiScanKey = '';
  renderFavorites();
  renderAll();
  if (settingsTab === 'general') { renderWifiScan(); renderPin(); }
  if (settingsTab === 'bms') renderScan();
}

document.addEventListener('espgrowatt-lang', refreshLanguageUi);
window.STATUS_TEXT = STATUS_TEXT;
window.OUTPUT_CFG = OUTPUT_CFG;
window.CHARGE_CFG = CHARGE_CFG;
window.BATT_TYPE = BATT_TYPE;
window.AC_INPUT = AC_INPUT;
window.JK_ERROR_NAMES = JK_ERROR_NAMES;
window.GROWATT_WARN_LOW = GROWATT_WARN_LOW;
window.GROWATT_WARN_HIGH = GROWATT_WARN_HIGH;
window.GROWATT_FAULTS = GROWATT_FAULTS;
window.NAMES = NAMES;
window.HOLD_NAMES = HOLD_NAMES;
renderDiagnosticsLink(); // cached value, before the page is shown
initStars();
initSettingsTabs();
if (typeof applyI18n === 'function') applyI18n();
renderFavorites(); // star names in the current language
document.documentElement.classList.remove('i18n-pending');
markNav();
initNavMenu();
pollAll().then(() => {
  // The register table is empty until the first read, so the page was too short to scroll.
  if (location.hash === '#registers') $('registers')?.scrollIntoView();
});
setInterval(pollAll, 5000);
document.addEventListener('visibilitychange', () => { if (!document.hidden) pollAll(); });
window.addEventListener('resize', () => { if ($('flow-card')) renderFlow(); });
