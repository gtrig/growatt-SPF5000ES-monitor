#include "web_ui.h"
#include "config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_partition.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <stdarg.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client_app.h"
#include "ota_finalize.h"
#include "syslog_client.h"
#include "jk_bms_ble.h"
#include "settings.h"
#include "boot_diag.h"
#include "wifi_scan.h"
#include "error_log.h"

extern const uint8_t app_css_start[] asm("_binary_app_css_start");
extern const uint8_t app_css_end[] asm("_binary_app_css_end");
extern const uint8_t app_js_start[] asm("_binary_app_js_start");
extern const uint8_t app_js_end[] asm("_binary_app_js_end");
extern const uint8_t i18n_js_start[] asm("_binary_i18n_js_start");
extern const uint8_t i18n_js_end[] asm("_binary_i18n_js_end");

static const char *TAG = "web";

static bool httpd_get_query_str(httpd_req_t *req, const char *key, char *out, size_t out_size);
static void url_decode_inplace(char *s);

static const char PAGE_DASHBOARD_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en" class="i18n-pending">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<script>(function(){try{var m=document.cookie.match(/(?:^|; )espgrowatt_lang=([^;]*)/);var l=m?decodeURIComponent(m[1]):"en";if(l!=="el")l="en";document.documentElement.lang=l;}catch(e){}setTimeout(function(){document.documentElement.classList.remove('i18n-pending')},2000);})();</script>
<title data-i18n="title.dashboard">ESPGrowatt Dashboard</title>
<link rel="stylesheet" href="/app.css">
</head>
<body class="page-dash">
<header class="header"><a class="logo" href="/">ESPGrowatt</a>
<span class="device-id" id="device-id"></span>
<span class="badge" id="live-badge" data-i18n="badge.connecting">Connecting</span>
<button type="button" class="nav-toggle" id="nav-toggle" aria-label="Menu" data-i18n-aria="nav.menu" aria-expanded="false" aria-controls="main-nav"><span class="nav-bars" aria-hidden="true"></span></button>
<nav id="main-nav">
<a href="/" data-i18n="nav.dashboard">Dashboard</a>
<a href="/settings" data-i18n="nav.settings">Settings</a>
<a href="/diagnostics" id="nav-diagnostics" hidden data-i18n="nav.diagnostics">Diagnostics</a>
</nav><label class="lang-select"><select id="ui-language" aria-label="Language" data-i18n-aria="lang.label"><option value="en">English</option><option value="el">Ελληνικά</option></select></label><span class="header-version"><span data-i18n="header.version">Version</span> <span class="fw-version">)HTML" ESPGROWATT_VERSION R"HTML(</span></span></header>
<section class="container dash">
<div class="card flow-card" id="flow-card">
<div class="flow-head"><div><div class="flow-kicker" data-i18n="flow.kicker">Inverter power flow</div><h2 id="flow-title" data-i18n="banner.waiting">Waiting for inverter data</h2></div>
<span class="status-badge" id="flow-badge" data-i18n="badge.connecting">Connecting</span></div>
<div class="flow-stage"><div class="flow-map" id="flow-map">
<svg class="flow-svg" id="flow-svg" aria-hidden="true"></svg>
<div class="flow-nodes">
<div class="flow-node n-solar" id="node-solar"><div class="orb" id="orb-solar"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><circle cx="12" cy="12" r="4"></circle><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"></path></svg></div><div class="node-copy"><div class="name" data-i18n="flow.solar">Solar</div><div class="watts" id="n-pv-w">—</div><div class="sub" id="n-pv-hint" data-i18n="flow.idle">Idle</div></div></div>
<div class="flow-node n-grid" id="node-grid"><div class="orb" id="orb-grid"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M12 3v18M8 21h8M7 8l5-3 5 3M6 13l6-3 6 3M5 18l7-3 7 3"></path></svg></div><div class="name" data-i18n="flow.grid">Grid</div><div class="watts" id="n-grid-w">—</div><div class="sub" id="n-grid-hint" data-i18n="flow.idle">Idle</div></div>
<div class="flow-node hub n-inv" id="node-inv"><div class="orb" id="orb-inv"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><rect x="4" y="5" width="16" height="14" rx="2"></rect><path d="M8 12h3l1.5-3 2 6L16 12h0"></path></svg><span class="bypass-pill" id="bypass-pill" data-i18n="flow.bypass">BYPASS</span></div></div>
<div class="flow-node inv-info"><div class="name" data-i18n="flow.inverter">Inverter</div><div class="watts" id="n-inv">—</div><div class="sub" id="n-inv-hint">—</div></div>
<div class="flow-node n-load" id="node-load"><div class="orb" id="orb-load"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M4 11.5 12 4l8 7.5V20H4z"></path><path d="M10 20v-6h4v6"></path></svg></div><div class="name" data-i18n="flow.load">Load</div><div class="watts" id="n-load-w">—</div><div class="sub" id="n-load-hint" data-i18n="flow.idle">Idle</div></div>
<div class="flow-node n-batt" id="node-batt"><div class="orb" id="orb-batt"><svg class="soc" viewBox="0 0 84 84" aria-hidden="true"><circle class="track" cx="42" cy="42" r="38"></circle><circle class="fill" id="soc-ring" cx="42" cy="42" r="38" stroke-dasharray="238.8" stroke-dashoffset="238.8"></circle></svg><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><rect x="3" y="8" width="16" height="10" rx="2"></rect><path d="M19 11h2v4h-2M7 13h6"></path></svg></div><div class="name" data-i18n="flow.battery">Battery</div><div class="watts" id="n-batt-w">—</div><div class="sub" id="n-batt-hint">BMS</div><div class="sub eta" id="n-batt-eta">—</div></div>
</div></div></div>
<div class="flow-legend"><span class="on"><i></i><span data-i18n="flow.legend_dots">Moving dots = power flowing on that path</span></span><span><i></i><span data-i18n="flow.legend_dim">Dim line = idle path</span></span><span data-i18n="flow.legend_bypass">Blue load path = grid bypass</span></div>
<p class="flow-story" id="flow-story" data-i18n="flow.story_wait">Power flow appears after the first successful inverter read.</p>
<div class="flow-answers">
<div class="flow-answer"><span class="k" data-i18n="flow.doing">What the inverter is doing</span><span class="v" id="ans-doing">—</span></div>
<div class="flow-answer"><span class="k" data-i18n="flow.feeding">What is feeding the load</span><span class="v" id="ans-load">—</span></div>
<div class="flow-answer"><span class="k" data-i18n="flow.battery">Battery</span><span class="v" id="ans-batt">—</span></div>
</div>
<p class="muted small flow-stale" id="flow-note"></p>
</div>
<div class="banner offline" id="banner">
<span class="dot" id="banner-dot"></span>
<strong id="banner-title" data-i18n="banner.waiting">Waiting for inverter data</strong>
<span class="pill"><span data-i18n="banner.last_good">Last good read</span> <b id="stat-last-poll" data-i18n="banner.never">never</b></span>
<span class="pill"><span data-i18n="banner.successful">Successful reads</span> <b id="stat-polls">0</b></span>
<span class="pill"><span data-i18n="banner.failed">Failed reads</span> <b id="stat-failures">0</b></span>
<span class="pill"><span data-i18n="banner.wifi">Wi-Fi</span> <b id="wifi-mode">—</b></span>
<span class="error" id="banner-error"></span>
</div>
<h1 data-i18n="flow.inverter">Inverter</h1>
<p class="muted" id="metrics-note"></p>
<div class="grid metrics" id="inv-metrics">
<div class="card metric"><div class="label" data-i18n="metric.status">Inverter status</div><div class="value"><span class="status-badge" id="m-status">—</span></div><div class="sub"><span id="m-status-code">—</span></div><dl class="rows"><div><dt><span data-i18n="metric.ac_output">AC output</span></dt><dd><span id="m-ac-output">—</span></dd></div></dl></div>
<div class="card metric metric-pv"><div class="label" data-i18n="metric.solar">Solar</div><div class="value"><span id="m-pv-w">—</span> <span class="unit">W</span></div><div class="sub"><span id="m-pv-v">—</span> V · <span id="m-pv-a">—</span> A</div><dl class="rows"><div><dt><span data-i18n="metric.today">Today</span></dt><dd><span id="m-pv-today">—</span> kWh</dd></div></dl></div>
<div class="card metric metric-out"><div class="label" data-i18n="metric.consumption">Consumption</div><div class="value"><span id="m-cons-w">—</span> <span class="unit">W</span></div><div class="sub"><span data-i18n="metric.load">Load</span> <b id="m-cons-pct">—</b>% · <span id="m-cons-a">—</span> A</div><dl class="rows"><div><dt><span data-i18n="metric.today">Today</span></dt><dd><span id="m-load-today">—</span> kWh</dd></div></dl></div>
<div class="card metric metric-grid"><div class="label" data-i18n="metric.grid">Grid</div><div class="value"><span id="m-grid-w">—</span> <span class="unit">W</span></div><div class="sub"><span id="m-grid-v">—</span> V · <span id="m-grid-f">—</span> Hz</div><dl class="rows"><div><dt><span data-i18n="metric.today">Today</span></dt><dd><span id="m-grid-today">—</span> kWh</dd></div><div><dt><span data-i18n="metric.ac_charge">AC charge</span></dt><dd><span id="m-ac-w">—</span> W</dd></div></dl></div>
<div class="card metric metric-pv"><div class="label" data-i18n="metric.self">Self-sufficiency</div><div class="value"><span id="m-self">—</span> <span class="unit">%</span></div><div class="sub"><span data-i18n="metric.self_hint">Solar today / consumption today</span></div></div>
<div class="card metric metric-out"><div class="label" data-i18n="metric.output">Output</div><div class="value"><span id="m-out-v">—</span> <span class="unit">V</span></div><div class="sub"><span id="m-out-f">—</span> Hz</div></div>
<div class="card metric metric-temp"><div class="label" data-i18n="metric.temps">Temperatures</div><div class="value"><span id="m-temp">—</span> <span class="unit">°C</span></div><div class="sub"><span data-i18n="flow.inverter">Inverter</span></div><dl class="rows"><div><dt><span data-i18n="metric.dcdc">DC-DC</span></dt><dd><span id="m-temp-dcdc">—</span> °C</dd></div><div><dt><span data-i18n="metric.buck">Buck</span></dt><dd><span id="m-temp-buck">—</span> °C</dd></div></dl></div>
<div class="card metric"><div class="label" data-i18n="metric.priority">Output priority</div><div class="value text"><span id="m-output-config">—</span></div><dl class="rows"><div><dt><span data-i18n="metric.charge">Charge</span></dt><dd><span id="m-charge-config">—</span></dd></div></dl></div>
</div></section>
<section class="container" id="dash-bms">
<h2><span data-i18n="bms.heading">BMS</span> <a class="small" href="/settings#bms" data-i18n="bms.open">Open BMS</a></h2>
<p class="muted" id="dash-bms-note" data-i18n="bms.waiting">Waiting for BMS data.</p>
<div class="grid metrics" id="bms-metrics">
<div class="card metric metric-batt"><div class="label" data-i18n="bms.charge">State of charge</div><div class="value"><span id="dash-bms-soc">—</span> <span class="unit">%</span></div><div class="soc-bar" aria-hidden="true"><i id="dash-bms-soc-bar"></i></div><dl class="rows"><div><dt><span data-i18n="bms.remaining">Remaining</span></dt><dd><span id="dash-bms-remain">—</span> Ah</dd></div></dl></div>
<div class="card metric metric-batt"><div class="label" data-i18n="bms.power">Battery power</div><div class="value"><span id="dash-bms-w">—</span> <span class="unit">W</span></div><div class="sub"><span class="status-badge" id="dash-bms-flow">—</span></div></div>
<div class="card metric metric-batt"><div class="label" data-i18n="bms.eta">BMS ETA</div><div class="value eta-text"><span id="dash-bms-eta-dir"></span> <span id="dash-bms-eta">—</span></div></div>
<div class="card metric metric-batt"><div class="label" data-i18n="bms.pack">Pack</div><div class="value"><span id="dash-bms-v">—</span> <span class="unit">V</span></div><div class="sub"><span id="dash-bms-a">—</span> A</div></div>
<div class="card metric metric-batt"><div class="label" data-i18n="bms.cells">Cells</div><div class="value"><span id="dash-bms-avg">—</span> <span class="unit">V</span></div><div class="sub"><span data-i18n="bms.avg">average</span> · <span id="dash-bms-cells">—</span> <span data-i18n="bms.cells_n">cells</span></div><dl class="rows"><div><dt><span data-i18n="bms.diff">Difference</span></dt><dd><span id="dash-bms-delta">—</span> mV</dd></div><div><dt><span data-i18n="bms.min">min</span></dt><dd><span id="dash-bms-min">—</span></dd></div><div><dt><span data-i18n="bms.max">max</span></dt><dd><span id="dash-bms-max">—</span></dd></div></dl></div>
<div class="card metric metric-temp"><div class="label" data-i18n="bms.mosfet">MOSFET</div><div class="value"><span id="dash-bms-mos">—</span> <span class="unit">°C</span></div><dl class="rows"><div><dt><span data-i18n="metric.charge">Charge</span></dt><dd><span id="dash-bms-charge">—</span></dd></div><div><dt><span data-i18n="bms.discharge">Discharge</span></dt><dd><span id="dash-bms-discharge">—</span></dd></div></dl></div>
<div class="card metric"><div class="label" data-i18n="bms.errors">BMS errors</div><div class="value error-text"><span id="dash-bms-errors">—</span></div><div class="sub"><span id="dash-bms-errors-hex">—</span></div></div>
<div class="card metric"><div class="label" data-i18n="bms.status">BMS status</div><div class="value"><span class="status-badge" id="dash-bms-status">—</span></div><div class="sub"><span id="dash-bms-mac">—</span></div><dl class="rows"><div><dt><span data-i18n="bms.updated">Updated</span></dt><dd><span id="dash-bms-age">—</span></dd></div></dl></div>
<div class="card metric metric-batt balance-line">
<span class="label" data-i18n="jk.balancer">Balancer</span>
<span id="balance-status" class="status-badge">—</span>
<strong id="balance-amps"></strong><span id="balance-cells"></span>
</div>
</div>
<div class="card" style="margin-top:16px">
<h2 data-i18n="error.log">Error log</h2>
<p class="muted small"><span data-i18n="error.kept">Last 5 inverter and BMS errors kept on the device. Device time</span> <span id="device-time">—</span>.</p>
<ul class="error-log" id="error-log"><li class="muted" data-i18n="error.none">No errors recorded.</li></ul>
</div>
<div class="card" style="margin-top:16px">
<div class="label muted" data-i18n="cells.voltages">Cell voltages</div>
<div class="bms-cells" id="dash-bms-cell-grid"><span class="muted" data-i18n="bms.no_cells">No cell voltages yet.</span></div>
</div>
</section>
<footer class="container"><p class="footer-row"><span data-i18n="footer.monitor">ESPGrowatt inverter monitor. Recovery network: ESPGrowatt-Test at 192.168.4.1</span></p></footer>
<script src="/i18n.js"></script>
<script src="/app.js"></script>
</body>
</html>
)HTML";

static const char PAGE_SETTINGS_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en" class="i18n-pending">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<script>(function(){try{var m=document.cookie.match(/(?:^|; )espgrowatt_lang=([^;]*)/);var l=m?decodeURIComponent(m[1]):"en";if(l!=="el")l="en";document.documentElement.lang=l;}catch(e){}setTimeout(function(){document.documentElement.classList.remove('i18n-pending')},2000);})();</script>
<title data-i18n="title.settings">ESPGrowatt Settings</title>
<link rel="stylesheet" href="/app.css">
</head>
<body>
<header class="header"><a class="logo" href="/">ESPGrowatt</a>
<span class="device-id" id="device-id"></span>
<span class="badge" id="live-badge" data-i18n="badge.connecting">Connecting</span>
<button type="button" class="nav-toggle" id="nav-toggle" aria-label="Menu" data-i18n-aria="nav.menu" aria-expanded="false" aria-controls="main-nav"><span class="nav-bars" aria-hidden="true"></span></button>
<nav id="main-nav">
<a href="/" data-i18n="nav.dashboard">Dashboard</a>
<a href="/settings" data-i18n="nav.settings">Settings</a>
<a href="/diagnostics" id="nav-diagnostics" hidden data-i18n="nav.diagnostics">Diagnostics</a>
</nav><label class="lang-select"><select id="ui-language" aria-label="Language" data-i18n-aria="lang.label"><option value="en">English</option><option value="el">Ελληνικά</option></select></label><span class="header-version"><span data-i18n="header.version">Version</span> <span class="fw-version">)HTML" ESPGROWATT_VERSION R"HTML(</span></span></header>
<div class="container"><div class="banner offline" id="banner">
<span class="dot" id="banner-dot"></span>
<strong id="banner-title" data-i18n="banner.waiting">Waiting for inverter data</strong>
<span class="pill"><span data-i18n="banner.last_good">Last good read</span> <b id="stat-last-poll" data-i18n="banner.never">never</b></span>
<span class="pill"><span data-i18n="banner.successful">Successful reads</span> <b id="stat-polls">0</b></span>
<span class="pill"><span data-i18n="banner.failed">Failed reads</span> <b id="stat-failures">0</b></span>
<span class="pill"><span data-i18n="banner.wifi">Wi-Fi</span> <b id="wifi-mode">—</b></span>
<span class="error" id="banner-error"></span>
</div></div>
<section class="container">
<h1 data-i18n="set.title">Settings</h1>
<div class="page-tabs" id="settings-tabs" role="tablist" aria-label="Settings" data-i18n-aria="set.title">
<button type="button" class="page-tab" role="tab" id="tab-favorites" data-panel="favorites" aria-controls="panel-favorites" aria-selected="true" tabindex="0" data-i18n="tab.favorites">Favorites</button>
<button type="button" class="page-tab" role="tab" id="tab-inverter" data-panel="inverter" aria-controls="panel-inverter" aria-selected="false" tabindex="-1" data-i18n="tab.inverter">Inverter</button>
<button type="button" class="page-tab" role="tab" id="tab-bms" data-panel="bms" aria-controls="panel-bms" aria-selected="false" tabindex="-1" data-i18n="tab.bms">BMS</button>
<button type="button" class="page-tab" role="tab" id="tab-general" data-panel="general" aria-controls="panel-general" aria-selected="false" tabindex="-1" data-i18n="tab.general">General Settings</button>
</div>
<div class="tab-panel stack" role="tabpanel" id="panel-favorites" aria-labelledby="tab-favorites">
<div class="card" id="fav-empty">
<p data-i18n="fav.loading" id="fav-loading">Loading favorites…</p>
<div id="fav-help" hidden>
<h2 data-i18n="fav.empty">No favorites yet</h2>
<p class="muted" data-i18n="fav.empty_hint">Select the star next to a control on the Inverter or BMS tab to keep it here. The control also stays on its own tab.</p>
</div>
</div>
<div class="card" id="fav-inverter-card" hidden>
<h2 data-i18n="tab.inverter">Inverter</h2>
<div class="settings-group fav-poll" id="fav-poll"></div>
<form class="settings-form" id="fav-inverter"><div class="settings-group"></div></form>
</div>
<div class="card" id="fav-bms-card" hidden>
<h2 data-i18n="tab.bms">BMS</h2>
<p class="muted" data-i18n="fav.bms_hint">Saving writes these settings to the connected JK-BMS.</p>
<p class="small muted" id="fav-unsupported" hidden></p>
<form class="settings-form" id="fav-bms"><div class="settings-group"></div></form>
</div>
</div>
<div class="tab-panel stack" role="tabpanel" id="panel-inverter" aria-labelledby="tab-inverter" hidden>
<div class="card">
<h2 data-i18n="ctrl.polling">Inverter polling</h2>
<p class="muted" data-i18n="ctrl.poll_hint">Stopping polling freezes dashboard values. Start polling to resume live reads.</p>
<div class="settings-group">
<label><span data-i18n="ctrl.interval">Read interval</span><select id="poll-interval"><option value="2000">2 s</option><option value="5000" selected>5 s</option><option value="10000">10 s</option></select></label>
</div>
<div class="btn-row actions">
<button type="button" class="btn primary" id="btn-poll-now" data-i18n="ctrl.read_now">Read now</button>
<button type="button" class="btn success" id="btn-start" data-i18n="ctrl.start">Start polling</button>
<button type="button" class="btn" id="btn-stop" data-i18n="ctrl.stop">Stop polling</button>
</div>
<p class="small muted"><strong id="ctrl-poll-state" data-i18n="ctrl.checking">Checking…</strong> · <span id="ctrl-modbus-state">—</span></p>
</div>
<div class="card">
<h2 data-i18n="ctrl.settings">Inverter settings</h2>
<p class="muted" id="settings-note" data-i18n="ctrl.settings_wait">Values load after the inverter answers a holding-register read.</p>
<form class="settings-form" id="settings-form">
<div class="settings-group">
<h3 data-i18n="ctrl.group.output">Output</h3>
<label><span data-i18n="ctrl.ac_output">AC output</span><select id="set-output-enable"><option value="0" data-i18n="ctrl.enabled">Enabled</option><option value="256" data-i18n="ctrl.disabled">Disabled</option></select></label>
<label><span data-i18n="ctrl.out_priority">Output source priority</span><select id="set-output-config"><option value="0" data-i18n="ctrl.sbu">Solar battery utility (SBU)</option><option value="1" data-i18n="ctrl.solar_first">Solar first</option><option value="2" data-i18n="ctrl.utility_first">Utility first</option><option value="3" data-i18n="ctrl.sub">Solar utility battery (SUB)</option></select></label>
<label><span data-i18n="ctrl.out_start">AC output start hour</span><select id="set-out-start"></select></label>
<label><span data-i18n="ctrl.out_end">AC output end hour</span><select id="set-out-end"></select></label>
<label><span data-i18n="ctrl.out_volt">Output voltage</span><select id="set-output-volt"><option value="0">208 V</option><option value="3">220 V</option><option value="1">230 V</option><option value="2">240 V</option></select></label>
<label><span data-i18n="ctrl.out_freq">Output frequency</span><select id="set-output-freq"><option value="0">50 Hz</option><option value="1">60 Hz</option></select></label>
<label><span data-i18n="ctrl.power_save">Power saving mode</span><select id="set-power-save"><option value="0" data-i18n="ctrl.save_off">Saving mode disable</option><option value="1" data-i18n="ctrl.save_on">Saving mode enable</option></select></label>
<label><span data-i18n="ctrl.overload_bypass">Overload bypass</span><select id="set-bypass"><option value="0" data-i18n="ctrl.bypass_off">Bypass disable</option><option value="1" data-i18n="ctrl.bypass_on">Bypass enable</option></select></label>
</div>
<div class="settings-group">
<h3 data-i18n="ctrl.group.charging">Charging</h3>
<label><span data-i18n="ctrl.chg_priority">Charger source priority</span><select id="set-charge-config"><option value="0" data-i18n="ctrl.solar_first">Solar first</option><option value="1" data-i18n="ctrl.solar_utility">Solar and utility</option><option value="2" data-i18n="ctrl.only_solar">Only solar</option></select></label>
<label><span data-i18n="ctrl.max_charge">Maximum charging current (A)</span><input id="set-max-charge" type="number" min="0" max="180" step="1"></label>
<label><span data-i18n="ctrl.max_ac_charge">Maximum utility charging current (A)</span><input id="set-ac-charge" type="number" min="0" max="100" step="1"></label>
<label><span data-i18n="ctrl.chg_start">Utility charging start hour</span><select id="set-chg-start"></select></label>
<label><span data-i18n="ctrl.chg_end">Utility charging end hour</span><select id="set-chg-end"></select></label>
<label><span data-i18n="ctrl.cv">C.V. charging voltage (V)</span><input id="set-bulk" type="number" min="50" max="64" step="0.1"></label>
<label><span data-i18n="ctrl.float">Floating charging voltage (V)</span><input id="set-float" type="number" min="50" max="56" step="0.1"></label>
</div>
<div class="settings-group">
<h3 data-i18n="ctrl.group.battery">Battery</h3>
<label><span data-i18n="ctrl.batt_type">Battery type</span><select id="set-battery-type"><option value="0">AGM</option><option value="1" data-i18n="ctrl.flooded">Flooded</option><option value="2" data-i18n="ctrl.user">User-Defined</option><option value="3" data-i18n="ctrl.lithium">Lithium</option><option value="4" data-i18n="ctrl.user2">User-Defined 2</option></select></label>
<label><span data-i18n="ctrl.series">Number of series batteries</span><input id="set-batt-count" type="number" min="1" max="16" step="1"></label>
<label><span class="field-name"><span data-i18n="ctrl.back_utility">Back to utility source</span> <span id="set-bat-low-unit">(V)</span></span><input id="set-bat-low" type="number" step="0.1"></label>
<label><span class="field-name"><span data-i18n="ctrl.back_battery">Back to battery mode</span> <span id="set-bat-back-unit">(V)</span></span><input id="set-bat-back" type="number" step="0.1"></label>
<label><span class="field-name"><span data-i18n="ctrl.cutoff">Low DC cut-off</span> <span id="set-cutoff-unit">(V)</span></span><input id="set-cutoff" type="number" step="0.1"></label>
<label><span data-i18n="ctrl.protocol">Communication protocol</span><select id="set-li-protocol"></select></label>
<label><span data-i18n="ctrl.eq">Battery equalization</span><select id="set-eq-enable"><option value="0" data-i18n="ctrl.eq_off">Battery equalization disable</option><option value="1" data-i18n="ctrl.eq_on">Battery equalization enable</option></select></label>
<label><span data-i18n="ctrl.eq_volt">Battery equalization voltage (V)</span><input id="set-eq-volt" type="number" min="48" max="58.4" step="0.1"></label>
<label><span data-i18n="ctrl.eq_time">Battery equalized time (min)</span><input id="set-eq-time" type="number" min="5" max="900" step="1"></label>
<label><span data-i18n="ctrl.eq_timeout">Battery equalized timeout (min)</span><input id="set-eq-timeout" type="number" min="5" max="900" step="1"></label>
<label><span data-i18n="ctrl.eq_interval">Equalization interval (days)</span><input id="set-eq-interval" type="number" min="1" max="90" step="1"></label>
</div>
<div class="settings-group">
<h3 data-i18n="ctrl.group.inverter">Inverter</h3>
<label><span data-i18n="ctrl.ac_input">AC input voltage range</span><select id="set-ac-input"><option value="0" data-i18n="ctrl.appliance">Appliance</option><option value="1">UPS</option><option value="2" data-i18n="ctrl.generator">Generator</option></select></label>
<label><span data-i18n="ctrl.pv_mode">PV input mode</span><select id="set-pv-mode"><option value="0" data-i18n="ctrl.independent">Independent</option><option value="1" data-i18n="ctrl.parallel">Parallel</option></select></label>
<label><span data-i18n="ctrl.overload_restart">Auto restart when overload occurs</span><select id="set-overload-restart"><option value="0" data-i18n="ctrl.restart_on">Restart enable</option><option value="1" data-i18n="ctrl.restart_off">Restart disable</option><option value="2" data-i18n="ctrl.switch_utility">Switch to utility</option></select></label>
<label><span data-i18n="ctrl.overtemp_restart">Auto restart when over temperature occurs</span><select id="set-overtemp-restart"><option value="0" data-i18n="ctrl.restart_on">Restart enable</option><option value="1" data-i18n="ctrl.restart_off">Restart disable</option></select></label>
<label><span data-i18n="ctrl.alarm">Alarm control</span><select id="set-buzzer"><option value="1" data-i18n="ctrl.alarm_on">Alarm on</option><option value="0" data-i18n="ctrl.alarm_off">Alarm off</option></select></label>
<label><span data-i18n="ctrl.backlight">Backlight control</span><select id="set-backlight"><option value="1" data-i18n="ctrl.backlight_on">Backlight on</option><option value="0" data-i18n="ctrl.backlight_off">Backlight off</option></select></label>
<label><span data-i18n="ctrl.source_beep">Beeps while primary source is interrupted</span><select id="set-source-beep"><option value="1" data-i18n="ctrl.alarm_on">Alarm on</option><option value="0" data-i18n="ctrl.alarm_off">Alarm off</option></select></label>
<label><span data-i18n="ctrl.lcd_lang">LCD language</span><select id="set-language"><option value="0" data-i18n="ctrl.lang0">Language 0</option><option value="1" data-i18n="ctrl.english">English</option></select></label>
<label><span data-i18n="ctrl.address">Address setting</span><input id="set-address" type="number" min="1" max="247" step="1"></label>
<label><span data-i18n="ctrl.year">Year</span><input id="set-year" type="number" min="2000" max="2099" step="1"></label>
<label><span data-i18n="ctrl.month">Month</span><input id="set-month" type="number" min="1" max="12" step="1"></label>
<label><span data-i18n="ctrl.date">Date</span><input id="set-day" type="number" min="1" max="31" step="1"></label>
<label><span data-i18n="ctrl.hour">Hour</span><input id="set-hour" type="number" min="0" max="23" step="1"></label>
<label><span data-i18n="ctrl.minute">Minute</span><input id="set-minute" type="number" min="0" max="59" step="1"></label>
<label><span data-i18n="ctrl.second">Second</span><input id="set-second" type="number" min="0" max="59" step="1"></label>
<label><span data-i18n="ctrl.weekday">Weekday</span><input id="set-weekday" type="number" min="0" max="6" step="1"></label>
</div>
<div class="btn-row actions" id="settings-save-row"><button type="submit" class="btn primary" id="btn-settings-save" data-i18n="ctrl.save">Save changed settings</button></div>
</form>
<p class="small muted" id="settings-status"></p>
</div>
</div>
<div class="tab-panel stack" role="tabpanel" id="panel-bms" aria-labelledby="tab-bms" hidden>
<div class="card">
<h2 data-i18n="jk.title">JK-BMS</h2>
<p class="muted" data-i18n="jk.hint">Scan nearby Bluetooth batteries, then connect the JK-BMS you want to monitor.</p>
<div class="btn-row">
<button type="button" class="btn" id="btn-jk-scan" data-i18n="jk.scan">Scan</button>
<button type="button" class="btn" id="btn-jk-scan-stop" data-i18n="jk.stop">Stop scan</button>
<span class="pill" id="jk-scan-status" data-i18n="set.scan_idle">Scan: idle</span>
</div>
<div class="table-wrap">
<table><thead><tr><th data-i18n="jk.mac">MAC</th><th data-i18n="jk.name">Name</th><th data-i18n="set.signal">Signal</th><th data-i18n="jk.service">JK service</th><th></th></tr></thead>
<tbody id="jk-scan-devices"><tr><td colspan="5" data-i18n="jk.no_ble">No BLE devices found yet. Start a scan to look for a JK-BMS.</td></tr></tbody></table>
</div>
<form class="settings-form" id="jk-form">
<div class="settings-group">
<label><span data-i18n="jk.mac_addr">MAC address</span> <input id="jk-mac" placeholder="AA:BB:CC:DD:EE:FF"></label>
</div>
<div class="btn-row actions">
<button type="submit" class="btn primary" data-i18n="jk.connect_mac">Connect by MAC</button>
<button type="button" class="btn danger" id="btn-jk-disconnect" data-i18n="jk.disconnect">Disconnect</button>
<button type="button" class="btn" id="btn-jk-settings" data-i18n="jk.req_settings">Request settings</button>
<button type="button" class="btn" id="btn-jk-info" data-i18n="jk.req_info">Request device info</button>
<button type="button" class="btn" id="btn-jk-refresh" data-i18n="jk.refresh">Refresh</button>
</div>
</form>
<p class="small muted" id="jk-action" data-i18n="jk.disconnect_hint">Disconnect stops JK-BMS monitoring and keeps it off after a reboot. Connect again to turn it back on.</p>
</div>
<div class="card">
<h2 data-i18n="jk.summary">Battery status</h2>
<p class="muted" data-i18n="jk.summary_hint">Live values from the connected JK-BMS.</p>
<dl class="kv">
<dt data-i18n="jk.status">Status</dt><dd id="jk-summary-status">—</dd>
<dt data-i18n="jk.mac">MAC</dt><dd id="jk-summary-mac">—</dd>
<dt data-i18n="jk.cells">Cells</dt><dd id="jk-summary-cells">—</dd>
<dt data-i18n="bms.soc">SOC</dt><dd id="jk-summary-soc">—</dd>
<dt data-i18n="jk.battery">Battery</dt><dd id="jk-summary-power">—</dd>
<dt data-i18n="jk.avg">Average / delta</dt><dd id="jk-summary-avg">—</dd>
<dt data-i18n="jk.balancer">Balancer</dt><dd class="balance-line">
<span id="balance-status" class="status-badge">—</span>
<strong id="balance-amps"></strong><span id="balance-cells"></span>
</dd>
<dt data-i18n="jk.eta">Time to full / empty</dt><dd id="jk-eta">—</dd>
<dt data-i18n="jk.slope">SOC trend</dt><dd id="jk-eta-slope">—</dd>
<dt data-i18n="jk.samples">Trend samples</dt><dd id="jk-eta-samples">—</dd>
<dt data-i18n="jk.mos">MOS temperature</dt><dd id="jk-summary-mos">—</dd>
<dt data-i18n="jk.errors">Errors</dt><dd id="jk-summary-errors">—</dd>
</dl>
</div>
<div class="card">
<h2 data-i18n="error.log">Error log</h2>
<p class="muted"><span data-i18n="error.kept">Last 5 inverter and BMS errors kept on the device. Device time</span> <span id="device-time">—</span>.</p>
<ul class="error-log" id="error-log"><li class="muted" data-i18n="error.none">No errors recorded.</li></ul>
</div>
<div class="card">
<h2 data-i18n="jk.config">Configuration</h2>
<p class="muted" data-i18n="jk.config_hint">Settings are grouped by function and written to the connected JK-BMS. Controls that this BMS does not support stay hidden.</p>
<form class="settings-form" id="jk-config-form">
<section class="jk-config-group" data-jk-group="controls">
<h3 data-i18n="nav.controls">Controls</h3>
<div class="settings-group">
<label class="check"><input type="checkbox" id="jk-cfg-charge"> <span data-i18n="jk.charging">Charging</span></label>
<label class="check"><input type="checkbox" id="jk-cfg-discharge"> <span data-i18n="jk.discharging">Discharging</span></label>
<label class="check"><input type="checkbox" id="jk-cfg-balancer"> <span data-i18n="jk.balancer">Balancer</span></label>
<label class="check" data-jk-cmd="0x27"><input type="checkbox" id="jk-cfg-heating"> <span data-i18n="jk.heating">Heating</span></label>
<label class="check" data-jk-cmd="0x28"><input type="checkbox" id="jk-cfg-temp-sensors"> <span data-i18n="jk.temp_off">Disable temperature sensors</span></label>
<label class="check" data-jk-cmd="0x2B"><input type="checkbox" id="jk-cfg-display"> <span data-i18n="jk.display">Display always on</span></label>
<label class="check" data-jk-cmd="0x2D"><input type="checkbox" id="jk-cfg-sleep"> <span data-i18n="jk.sleep">Smart sleep</span></label>
<label class="check" data-jk-cmd="0x2E"><input type="checkbox" id="jk-cfg-pcl"> <span data-i18n="jk.pcl">Disable precharge module</span></label>
<label class="check" data-jk-cmd="0x2F"><input type="checkbox" id="jk-cfg-stored"> <span data-i18n="jk.stored">Timed stored data</span></label>
<label class="check" data-jk-cmd="0x30"><input type="checkbox" id="jk-cfg-float-mode"> <span data-i18n="jk.float_mode">Charging float mode</span></label>
<label class="check" data-jk-cmd="0x31"><input type="checkbox" id="jk-cfg-emerg-btn"> <span data-i18n="jk.emerg_btn">Emergency button trigger</span></label>
<label class="check" data-jk-cmd="0x32"><input type="checkbox" id="jk-cfg-dry"> <span data-i18n="jk.dry">Dry contact alarm intermittent</span></label>
<label class="check" data-jk-cmd="0x33"><input type="checkbox" id="jk-cfg-ocp2"> <span data-i18n="jk.ocp2">Discharge overcurrent protection II</span></label>
<label class="check" data-jk-cmd="0x34"><input type="checkbox" id="jk-cfg-ocp3"> <span data-i18n="jk.ocp3">Discharge overcurrent protection III</span></label>
<label class="check" data-jk-cmd="0x35"><input type="checkbox" id="jk-cfg-gps-chg"> <span data-i18n="jk.gps_chg">GPS lock charging</span></label>
<label class="check" data-jk-cmd="0x36"><input type="checkbox" id="jk-cfg-gps-dis"> <span data-i18n="jk.gps_dis">GPS lock discharging</span></label>
<label class="check" data-jk-cmd="0x6B"><input type="checkbox" id="jk-cfg-emergency"> <span data-i18n="jk.emergency">Emergency mode</span></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="ctrl.group.battery">Battery</h3>
<div class="settings-group">
<label><span data-i18n="jk.cell_count">Cell count</span> <input type="number" id="jk-cfg-cells" min="2" max="32" step="1"></label>
<label><span data-i18n="jk.capacity">Capacity (Ah)</span> <input type="number" id="jk-cfg-capacity" min="1" max="2000" step="0.1"></label>
<label><span data-i18n="jk.poff">Power-off voltage (V)</span> <input type="number" id="jk-cfg-poff" min="1.2" max="4.5" step="0.001"></label>
<label data-jk-cmd="0x25"><span data-i18n="jk.precharge">Discharge precharge time (s)</span> <input type="number" id="jk-cfg-precharge" min="0" max="255" step="1"></label>
<label data-jk-cmd="0xB7"><span data-i18n="jk.rebulk">Re-bulk SOC (%)</span> <input type="number" id="jk-cfg-rebulk" min="0" max="100" step="1"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.uv">Cell voltage protection</h3>
<div class="settings-group">
<label><span data-i18n="jk.uvp">Undervoltage protection (V)</span> <input type="number" id="jk-cfg-uvp" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.uvpr">Undervoltage recovery (V)</span> <input type="number" id="jk-cfg-uvpr" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.ovp">Overvoltage protection (V)</span> <input type="number" id="jk-cfg-ovp" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.ovpr">Overvoltage recovery (V)</span> <input type="number" id="jk-cfg-ovpr" min="1.2" max="4.5" step="0.001"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.requests">Charge requests</h3>
<div class="settings-group">
<label><span data-i18n="jk.soc100">SOC 100% voltage (V)</span> <input type="number" id="jk-cfg-soc100" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.soc0">SOC 0% voltage (V)</span> <input type="number" id="jk-cfg-soc0" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.rcv">Request charge voltage (V)</span> <input type="number" id="jk-cfg-rcv" min="1.2" max="4.5" step="0.001"></label>
<label><span data-i18n="jk.rfv">Request float voltage (V)</span> <input type="number" id="jk-cfg-rfv" min="1.2" max="4.5" step="0.001"></label>
<label data-jk-cmd="0xB3"><span data-i18n="jk.rcv_time">Request charge time (h)</span> <input type="number" id="jk-cfg-rcv-time" min="0" max="25.5" step="0.1"></label>
<label data-jk-cmd="0xB4"><span data-i18n="jk.rfv_time">Request float time (h)</span> <input type="number" id="jk-cfg-rfv-time" min="0" max="25.5" step="0.1"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.limits">Current limits</h3>
<div class="settings-group">
<label><span data-i18n="jk.max_chg">Max charge current (A)</span> <input type="number" id="jk-cfg-chg-a" min="1" max="600" step="0.1"></label>
<label><span data-i18n="jk.max_dis">Max discharge current (A)</span> <input type="number" id="jk-cfg-dis-a" min="1" max="1200" step="0.1"></label>
<label><span data-i18n="jk.max_bal">Max balance current (A)</span> <input type="number" id="jk-cfg-bal-a" min="0.1" max="15" step="0.1"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.balancing">Balancing</h3>
<div class="settings-group">
<label><span data-i18n="jk.bal_trig">Balance trigger (V)</span> <input type="number" id="jk-cfg-bal-trig" min="0.001" max="1" step="0.001"></label>
<label><span data-i18n="jk.bal_start">Balance start voltage (V)</span> <input type="number" id="jk-cfg-bal-start" min="1.2" max="4.5" step="0.001"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.temp_prot">Temperature protection</h3>
<div class="settings-group">
<label><span data-i18n="jk.cotp">Charge overtemperature (°C)</span> <input type="number" id="jk-cfg-cotp" min="30" max="80" step="0.1"></label>
<label><span data-i18n="jk.cotpr">Charge overtemperature recovery (°C)</span> <input type="number" id="jk-cfg-cotpr" min="30" max="80" step="0.1"></label>
<label><span data-i18n="jk.dotp">Discharge overtemperature (°C)</span> <input type="number" id="jk-cfg-dotp" min="30" max="80" step="0.1"></label>
<label><span data-i18n="jk.dotpr">Discharge overtemperature recovery (°C)</span> <input type="number" id="jk-cfg-dotpr" min="30" max="80" step="0.1"></label>
<label><span data-i18n="jk.cutp">Charge undertemperature (°C)</span> <input type="number" id="jk-cfg-cutp" min="-45" max="20" step="0.1"></label>
<label><span data-i18n="jk.cutpr">Charge undertemperature recovery (°C)</span> <input type="number" id="jk-cfg-cutpr" min="-45" max="20" step="0.1"></label>
<label data-jk-cmd="0x3A"><span data-i18n="jk.dutp">Discharge undertemperature (°C)</span> <input type="number" id="jk-cfg-dutp" min="-45" max="20" step="1"></label>
<label data-jk-cmd="0x3B"><span data-i18n="jk.dutpr">Discharge undertemperature recovery (°C)</span> <input type="number" id="jk-cfg-dutpr" min="-45" max="20" step="1"></label>
<label><span data-i18n="jk.motp">MOSFET overtemperature (°C)</span> <input type="number" id="jk-cfg-motp" min="50" max="110" step="0.1"></label>
<label><span data-i18n="jk.motpr">MOSFET overtemperature recovery (°C)</span> <input type="number" id="jk-cfg-motpr" min="50" max="110" step="0.1"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.current_prot">Current protection</h3>
<div class="settings-group">
<label><span data-i18n="jk.cocp_d">Charge overcurrent delay (s)</span> <input type="number" id="jk-cfg-cocp-delay" min="2" max="600" step="1"></label>
<label><span data-i18n="jk.cocp_r">Charge overcurrent recovery (s)</span> <input type="number" id="jk-cfg-cocp-rec" min="2" max="600" step="1"></label>
<label><span data-i18n="jk.docp_d">Discharge overcurrent delay (s)</span> <input type="number" id="jk-cfg-docp-delay" min="2" max="600" step="1"></label>
<label><span data-i18n="jk.docp_r">Discharge overcurrent recovery (s)</span> <input type="number" id="jk-cfg-docp-rec" min="2" max="600" step="1"></label>
<label><span data-i18n="jk.scp_d">Short-circuit delay (µs)</span> <input type="number" id="jk-cfg-scp-delay" min="0" max="1000000" step="1"></label>
<label><span data-i18n="jk.scp_r">Short-circuit recovery (s)</span> <input type="number" id="jk-cfg-scp-rec" min="2" max="600" step="1"></label>
</div>
</section>
<section class="jk-config-group">
<h3 data-i18n="jk.heat_sleep">Heating and sleep</h3>
<div class="settings-group">
<label data-jk-cmd="0x37"><span data-i18n="jk.heat_start">Heating start (°C)</span> <input type="number" id="jk-cfg-heat-start" min="-40" max="100" step="1"></label>
<label data-jk-cmd="0x38"><span data-i18n="jk.heat_stop">Heating stop (°C)</span> <input type="number" id="jk-cfg-heat-stop" min="-40" max="100" step="1"></label>
<label><span data-i18n="jk.sleep_v">Smart sleep voltage (V)</span> <input type="number" id="jk-cfg-sleep-v" min="0.003" max="4.5" step="0.001"></label>
<label data-jk-cmd="0x39"><span data-i18n="jk.sleep_h">Smart sleep delay (h)</span> <input type="number" id="jk-cfg-sleep-h" min="1" max="100" step="1"></label>
</div>
</section>
<section class="jk-config-group" data-jk-cmd="0x6B">
<h3 data-i18n="jk.emerg">Emergency</h3>
<div class="settings-group">
<label data-jk-cmd="0xB5"><span data-i18n="jk.emerg_min">Emergency duration (min)</span> <input type="number" id="jk-cfg-emerg-min" min="1" max="255" step="1"></label>
</div>
</section>
<div class="btn-row actions" id="jk-config-save-row">
<button type="submit" class="btn primary" id="btn-jk-config-save" data-i18n="jk.save_cfg">Save configuration</button>
</div>
</form>
<p class="small muted" id="jk-config-status" data-i18n="jk.cfg_wait">Configuration appears after the BMS settings and device info are read.</p>
</div>
<div class="card">
<h2 data-i18n="jk.cells_h">Cells</h2>
<p class="muted" data-i18n="jk.cells_hint">Voltage and resistance of each cell.</p>
<div class="table-wrap"><table><thead><tr><th>#</th><th data-i18n="jk.voltage">Voltage</th><th data-i18n="jk.resistance">Resistance</th><th data-i18n="jk.maxmin">Max/Min</th><th data-i18n="jk.chg_dis">Charge / discharge</th><th>UVP / OVP</th></tr></thead>
<tbody id="jk-cells"><tr><td colspan="6" data-i18n="jk.no_data">No BMS data yet. Scan and connect a JK-BMS to see cell voltages.</td></tr></tbody></table></div>
<p class="small muted"><span data-i18n="jk.settings_label">Settings</span>: <span id="jk-settings">—</span></p>
</div>
</div>
<div class="tab-panel stack" role="tabpanel" id="panel-general" aria-labelledby="tab-general" hidden>
<div class="card">
<h2 data-i18n="set.device_id">Device identifier</h2>
<p class="muted" data-i18n="set.device_id_hint">Shown in the header so this unit can be told apart from the others. Saving the identifier does not reboot.</p>
<form class="settings-form" id="device-id-form">
<div class="settings-group">
<label><span data-i18n="set.device_id">Device identifier</span> <input id="device-id-input" maxlength="31" autocomplete="off" placeholder="House" data-i18n-placeholder="set.device_id_ph"></label>
</div>
<div class="btn-row actions">
<button type="submit" class="btn primary" data-i18n="set.save_id">Save identifier</button>
</div>
</form>
<p class="small muted" id="device-id-status"></p>
</div>
<div class="card">
<h2 data-i18n="set.pin">Device PIN</h2>
<p class="muted" data-i18n="set.pin_hint">Writes, OTA, reboot, MQTT commands, and TCP debug require this PIN. Saving the PIN does not reboot.</p>
<p><span data-i18n="set.status">Status</span>: <strong id="pin-status">—</strong></p>
<form class="settings-form" id="pin-form">
<div class="settings-group">
<label id="pin-current-wrap" hidden><span data-i18n="set.current_pin">Current PIN</span> <input id="pin-current" type="password" maxlength="31" autocomplete="current-password"></label>
<label><span data-i18n="set.new_pin">New PIN</span> <input id="pin-new" type="password" minlength="4" maxlength="31" autocomplete="new-password"></label>
<label><span data-i18n="set.confirm_pin">Confirm PIN</span> <input id="pin-confirm" type="password" minlength="4" maxlength="31" autocomplete="new-password"></label>
</div>
<div class="btn-row actions">
<button type="submit" class="btn primary" id="pin-save" data-i18n="set.set_pin">Set PIN</button>
</div>
</form>
<p class="small muted" id="pin-save-status"></p>
</div>
<div class="card">
<h2 data-i18n="set.diag">Diagnostics</h2>
<p class="muted" data-i18n="set.diag_hint">Shows the Diagnostics page, with registers, raw capture, and logs, in the menu of every browser that uses this device.</p>
<div class="settings-group">
<label class="check"><input type="checkbox" id="ui-diagnostics"> <span data-i18n="set.diag_enable">Enable diagnostics</span></label>
</div>
</div>
<div class="card">
<h2 data-i18n="set.mqtt">MQTT</h2>
<p class="muted" data-i18n="set.mqtt_hint">Publishes inverter and JK-BMS data to an MQTT broker. Saving does not reboot the device.</p>
<p id="mqtt-card-status">MQTT: <b>—</b></p>
<form class="settings-form" id="mqtt-form">
<div class="settings-group">
<label><span data-i18n="set.broker">Broker address</span> <input id="mqtt-host" autocomplete="off"></label>
<label><span data-i18n="set.port">Port</span> <input id="mqtt-port" type="number" value="1883"></label>
<label><span data-i18n="set.user">Username</span> <input id="mqtt-user" autocomplete="username"></label>
<label><span data-i18n="set.password">Password</span> <input id="mqtt-pass" type="password" autocomplete="new-password" placeholder="Leave blank to keep the saved password" data-i18n-placeholder="set.keep_pass"></label>
<label><span data-i18n="set.growatt_topic">Growatt topic prefix</span> <input id="mqtt-topic" value="growatt"></label>
<label><span data-i18n="set.jk_topic">JK-BMS topic prefix</span> <input id="mqtt-jk-topic" value="jk-bms"></label>
<label class="check span-all"><input type="checkbox" id="mqtt-tls"> <span data-i18n="set.tls">Use TLS</span></label>
</div>
<div class="btn-row actions">
<button type="button" class="btn primary" id="btn-mqtt-save" data-i18n="set.save_settings">Save settings</button>
<button type="button" class="btn" id="btn-mqtt-connect" data-i18n="set.connect">Connect</button>
<button type="button" class="btn" id="btn-mqtt-disconnect" disabled data-i18n="set.disconnect">Disconnect</button>
</div>
</form>
<p class="small muted" id="mqtt-log"><span data-i18n="set.status">Status</span>: <span id="mqtt-status">—</span></p>
</div>
<div class="card">
<h2 data-i18n="set.syslog">Syslog</h2>
<p class="muted" data-i18n="set.syslog_hint">UDP syslog to a local collector. Saving does not reboot the device, unlike Wi-Fi.</p>
<form class="settings-form" id="syslog-form">
<div class="settings-group">
<label><span data-i18n="set.host">Host</span> <input id="syslog-host" autocomplete="off"></label>
<label><span data-i18n="set.port">Port</span> <input id="syslog-port" type="number" value="5514"></label>
<label><span data-i18n="set.tag">Tag</span> <input id="syslog-tag" autocomplete="off"></label>
<label class="check span-all"><input type="checkbox" id="syslog-enabled"> <span data-i18n="set.enabled">Enabled</span></label>
<div class="syslog-channels span-all">
<label class="check"><input type="checkbox" id="syslog-debug-enabled"> <span data-i18n="set.syslog_debug_enabled">Debug logging (software)</span></label>
<label><span data-i18n="set.syslog_debug_level">Debug level</span> <select id="syslog-level"><option value="0" data-i18n="set.level0">0 Debug</option><option value="1" selected data-i18n="set.level1">1 Info</option><option value="2" data-i18n="set.level2">2 Warn</option><option value="3" data-i18n="set.level3">3 Error</option></select></label>
<label class="check"><input type="checkbox" id="syslog-device-enabled"> <span data-i18n="set.syslog_device_enabled">Inverter &amp; BMS logs</span></label>
<label><span data-i18n="set.syslog_device_level">Inverter &amp; BMS level</span> <select id="syslog-device-level"><option value="1" selected data-i18n="set.level1">1 Info</option><option value="2" data-i18n="set.level2">2 Warn</option><option value="3" data-i18n="set.level3">3 Error</option></select></label>
</div>
</div>
<div class="btn-row actions">
<button type="button" class="btn primary" id="btn-syslog-save" data-i18n="set.save_settings">Save settings</button>
</div>
</form>
<p class="small muted" id="syslog-status"></p>
</div>
<div class="card">
<h2 data-i18n="set.wifi">Wi-Fi</h2>
<p class="muted" data-i18n="set.wifi_note">Saving reboots the device. If the home network join fails, reconnect to ESPGrowatt-Test and open http://192.168.4.1.</p>
<p><span data-i18n="set.current">Current</span>: <strong id="wifi-current">—</strong></p>
<div class="btn-row">
<button type="button" class="btn" id="btn-wifi-scan" data-i18n="set.scan">Scan networks</button>
<span class="pill" id="wifi-scan-status" data-i18n="set.scan_idle">Scan: idle</span>
</div>
<p class="small muted" data-i18n="set.scan_hint">Scanning can briefly interrupt this page. Choose a network to fill the form, then enter its password.</p>
<div class="table-wrap">
<table><thead><tr><th data-i18n="set.network">Network</th><th data-i18n="set.signal">Signal</th><th data-i18n="set.channel">Channel</th><th data-i18n="set.security">Security</th><th></th></tr></thead>
<tbody id="wifi-scan-results"><tr><td colspan="5" data-i18n="set.no_scan">No scan results yet. Start a scan to list nearby networks.</td></tr></tbody></table>
</div>
<form class="settings-form" id="wifi-form">
<div class="settings-group">
<label><span data-i18n="set.ssid">Home Wi-Fi name</span> <input id="wifi-ssid" autocomplete="off"></label>
<label><span data-i18n="set.wifi_pass">Home Wi-Fi password</span> <input id="wifi-password" type="password" autocomplete="new-password" placeholder="Leave blank to keep the saved password" data-i18n-placeholder="set.keep_pass"></label>
<label><span data-i18n="set.ap_channel">Access-point channel</span> <input id="wifi-channel" type="number" value="1" min="1" max="13"></label>
<label><span data-i18n="set.ap_limit">Access-point client limit</span> <input id="wifi-max-sta" type="number" value="4" min="1" max="16"></label>
<label class="check span-all"><input type="checkbox" id="wifi-enabled"> <span data-i18n="set.join">Join home Wi-Fi</span></label>
</div>
<div class="btn-row actions">
<button type="submit" class="btn primary" data-i18n="set.save_reboot">Save and reboot</button>
</div>
</form>
<p class="small muted"><span data-i18n="set.home_wifi">Home Wi-Fi</span>: <span id="wifi-sta">—</span> <strong id="wifi-save-status"></strong></p>
</div>
<div class="card danger-zone">
<h2 data-i18n="ctrl.ota">Firmware update</h2>
<p class="muted" data-i18n="ctrl.ota_hint">Choose a .bin file, then confirm the upload. The device restarts when the upload finishes.</p>
<form class="settings-form" id="ota-form">
<div class="settings-group">
<label class="span-all"><span data-i18n="ctrl.ota_file">Firmware file</span> <input type="file" id="ota-file" accept=".bin"></label>
</div>
<div class="btn-row actions">
<button type="submit" class="btn primary" data-i18n="ctrl.upload">Upload firmware</button>
</div>
</form>
<p class="small muted" id="ota-status"></p>
</div>
<div class="card danger-zone">
<h2 data-i18n="ctrl.maint">Device maintenance</h2>
<p class="muted" data-i18n="ctrl.restart_hint">Restarts the ESP. Saved settings are kept.</p>
<div class="btn-row actions">
<button type="button" class="btn danger" id="btn-reset" data-i18n="ctrl.restart">Restart ESP</button>
</div>
</div>
</div>
</section>
<footer class="container"><p class="footer-row"><span data-i18n="footer.monitor">ESPGrowatt inverter monitor. Recovery network: ESPGrowatt-Test at 192.168.4.1</span></p></footer>
<div class="toast" id="prefs-status" role="status"></div>
<script src="/i18n.js"></script>
<script src="/app.js"></script>
</body>
</html>
)HTML";

static const char PAGE_DIAG_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="en" class="i18n-pending">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<script>(function(){try{var m=document.cookie.match(/(?:^|; )espgrowatt_lang=([^;]*)/);var l=m?decodeURIComponent(m[1]):"en";if(l!=="el")l="en";document.documentElement.lang=l;}catch(e){}setTimeout(function(){document.documentElement.classList.remove('i18n-pending')},2000);})();</script>
<title data-i18n="title.diagnostics">ESPGrowatt Diagnostics</title>
<link rel="stylesheet" href="/app.css">
</head>
<body>
<header class="header"><a class="logo" href="/">ESPGrowatt</a>
<span class="device-id" id="device-id"></span>
<span class="badge" id="live-badge" data-i18n="badge.connecting">Connecting</span>
<button type="button" class="nav-toggle" id="nav-toggle" aria-label="Menu" data-i18n-aria="nav.menu" aria-expanded="false" aria-controls="main-nav"><span class="nav-bars" aria-hidden="true"></span></button>
<nav id="main-nav">
<a href="/" data-i18n="nav.dashboard">Dashboard</a>
<a href="/settings" data-i18n="nav.settings">Settings</a>
<a href="/diagnostics" id="nav-diagnostics" hidden data-i18n="nav.diagnostics">Diagnostics</a>
</nav><label class="lang-select"><select id="ui-language" aria-label="Language" data-i18n-aria="lang.label"><option value="en">English</option><option value="el">Ελληνικά</option></select></label><span class="header-version"><span data-i18n="header.version">Version</span> <span class="fw-version">)HTML" ESPGROWATT_VERSION R"HTML(</span></span></header>
<div class="container"><div class="banner offline" id="banner">
<span class="dot" id="banner-dot"></span>
<strong id="banner-title" data-i18n="banner.waiting">Waiting for inverter data</strong>
<span class="pill"><span data-i18n="banner.last_good">Last good read</span> <b id="stat-last-poll" data-i18n="banner.never">never</b></span>
<span class="pill"><span data-i18n="banner.successful">Successful reads</span> <b id="stat-polls">0</b></span>
<span class="pill"><span data-i18n="banner.failed">Failed reads</span> <b id="stat-failures">0</b></span>
<span class="pill"><span data-i18n="banner.wifi">Wi-Fi</span> <b id="wifi-mode">—</b></span>
<span class="error" id="banner-error"></span>
</div></div>
<section class="container stack">
<h1 data-i18n="diag.title">Diagnostics</h1>
<div class="card">
<h2 data-i18n="diag.link">Link</h2>
<dl class="kv">
<dt data-i18n="diag.firmware">Firmware</dt><dd id="diag-version">—</dd>
<dt data-i18n="diag.last_error">Last error</dt><dd id="diag-error">—</dd>
<dt data-i18n="diag.last_req">Last request</dt><dd id="diag-req">—</dd>
<dt data-i18n="diag.last_resp">Last response</dt><dd id="diag-resp">—</dd>
<dt data-i18n="diag.serial">Serial</dt><dd data-i18n="diag.serial_val">UART1, TX GPIO 17, RX GPIO 18, 9600 8N1, slave 1</dd>
<dt data-i18n="diag.tcp">TCP debug</dt><dd id="diag-tcp">—</dd>
</dl>
</div>
<div class="card">
<h2 data-i18n="diag.raw">Raw capture</h2>
<p class="small muted" data-i18n="diag.raw_hint">Use these only when the dashboard shows no inverter data. Longer scans pause polling.</p>
<div class="btn-row">
<button class="btn" id="btn-raw" data-i18n="diag.capture">Capture raw bytes</button>
<button class="btn" id="btn-raw-all" data-i18n="diag.raw_scan">Raw scan</button>
<button class="btn" id="btn-raw-baud" data-i18n="diag.baud">Baud sweep</button>
</div>
<p id="diag-action" class="muted"></p>
</div>
<div class="card danger-zone">
<h2 data-i18n="diag.device">Device</h2>
<p class="small muted" data-i18n="diag.device_hint">Reboot restarts the ESP. If a home Wi-Fi is configured and the join failed, the recovery access point also reboots every 30 minutes to try that network again.</p>
<div class="btn-row"><button class="btn danger" id="btn-reboot" data-i18n="diag.reboot">Reboot</button></div>
<p id="reboot-status" class="muted"></p>
</div>
<div class="card">
<h2 data-i18n="error.log">Error log</h2>
<p class="muted small"><span data-i18n="error.kept">Last 5 inverter and BMS errors kept on the device. Device time</span> <span id="device-time">—</span>.</p>
<ul class="error-log" id="error-log"><li class="muted" data-i18n="error.none">No errors recorded.</li></ul>
</div>
<div class="card">
<h2 data-i18n="diag.recent">Recent log</h2>
<div class="log-stream" id="log-stream" data-i18n="diag.no_log">No log lines yet.</div>
</div>
<div class="card" id="registers">
<h2 data-i18n="reg.title">Registers</h2>
<div class="tabbar">
<button class="tab active" data-tab="input" data-i18n="reg.input">Input</button>
<button class="tab" data-tab="holding" data-i18n="reg.holding">Holding</button>
<label style="flex:1"><span data-i18n="reg.search">Search</span> <input type="search" id="register-search" placeholder="Name, index, or value" data-i18n-placeholder="reg.search_ph"></label>
<button class="btn" id="btn-decoded" aria-pressed="true" data-i18n="reg.decoded_on">Show decoded: on</button>
<button class="btn" id="btn-export-input" data-i18n="reg.export_input">Export input CSV</button>
<button class="btn" id="btn-export-holding" data-i18n="reg.export_holding">Export holding CSV</button>
</div>
<div class="table-wrap">
<table>
<thead><tr><th data-i18n="reg.index">Index</th><th data-i18n="reg.block">Block</th><th data-i18n="reg.raw">Raw</th><th data-i18n="reg.decoded">Decoded</th><th data-i18n="reg.unit">Unit</th><th data-i18n="reg.name">Name</th></tr></thead>
<tbody id="register-tbody"></tbody>
</table>
</div>
<p class="small muted" id="register-count">0 rows</p>
</div>
</section>
<footer class="container"><p class="footer-row"><span data-i18n="footer.monitor">ESPGrowatt inverter monitor. Recovery network: ESPGrowatt-Test at 192.168.4.1</span></p></footer>
<script src="/i18n.js"></script>
<script src="/app.js"></script>
</body>
</html>
)HTML";

static esp_err_t send_html(httpd_req_t *req, const char *html)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t send_embedded(httpd_req_t *req, const char *type, const uint8_t *start, const uint8_t *end)
{
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=60");
    return httpd_resp_send(req, (const char *)start, end - start - 1);
}

static esp_err_t app_css_handler(httpd_req_t *req)
{
    return send_embedded(req, "text/css", app_css_start, app_css_end);
}

static esp_err_t app_js_handler(httpd_req_t *req)
{
    return send_embedded(req, "application/javascript", app_js_start, app_js_end);
}

static esp_err_t i18n_js_handler(httpd_req_t *req)
{
    return send_embedded(req, "application/javascript", i18n_js_start, i18n_js_end);
}

static esp_err_t root_handler(httpd_req_t *req)
{
    return send_html(req, PAGE_DASHBOARD_HTML);
}

static esp_err_t metrics_page_handler(httpd_req_t *req)
{
    return send_html(req, PAGE_DASHBOARD_HTML);
}

static esp_err_t settings_page_handler(httpd_req_t *req)
{
    return send_html(req, PAGE_SETTINGS_HTML);
}

/* 302 to the page (and tab fragment) passed as user_ctx. */
static esp_err_t redirect_handler(httpd_req_t *req)
{
    char host[64] = {0};
    char location[112];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK || !host[0]) {
        char sta_ip[16] = {0};
        if (g_state) {
            app_state_take_lock();
            strncpy(sta_ip, g_state->wifi_sta_ip, sizeof(sta_ip) - 1);
            app_state_give_lock();
        }
        snprintf(host, sizeof(host), "%s", sta_ip[0] ? sta_ip : "192.168.4.1");
    }
    snprintf(location, sizeof(location), "http://%s%s", host, (const char *)req->user_ctx);
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t diagnostics_page_handler(httpd_req_t *req)
{
    return send_html(req, PAGE_DIAG_HTML);
}

static esp_err_t ping_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "pong", 4);
}

static void json_escape(char *dst, size_t dst_len, const char *src);

static size_t json_append(char *buf, size_t size, size_t off, const char *fmt, ...)
{
    if (!buf || off >= size) {
        return size;
    }
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf + off, size - off, fmt, args);
    va_end(args);
    if (written < 0 || (size_t)written >= size - off) {
        return size;
    }
    return off + (size_t)written;
}

/* Diagnostic strings are bounded byte arrays, including RTC data. Escape
 * directly into the response so no intermediate string can truncate; even
 * broken/non-ASCII bytes from a crash must not produce invalid JSON. */
static size_t diag_string(char *buf, size_t size, size_t off, const char *key, const char *text)
{
    static const char hex[] = "0123456789abcdef";
    off = json_append(buf, size, off, ",\"%s\":\"", key);
    for (; *text && off < size; ++text) {
        unsigned char c = (unsigned char)*text;
        if (c < 0x20 || c >= 0x7f || c == '"' || c == '\\') {
            if (size - off <= 6) return size;
            memcpy(buf + off, "\\u00", 4);
            off += 4;
            buf[off++] = hex[c >> 4];
            buf[off++] = hex[c & 15];
        } else {
            buf[off++] = (char)c;
        }
    }
    return json_append(buf, size, off, "\"");
}

/* Common cache-only fields for /status.json and /version. The full
 * hardware snapshot is taken only on demand via /version. */
static size_t append_boot_diag(char *buf, size_t size, size_t off, bool full)
{
    boot_diag_info_t diag;
    panic_record_t panic;
    boot_diag_get_info(&diag);
    boot_diag_get_last_panic(&panic);
    off = json_append(buf, size, off,
        ",\"boot_count\":%u,\"rollback_count\":%u,\"ota_state\":%d,\"mark_valid_done\":%s,"
        "\"health_ok\":%s,\"last_panic_count\":%u,\"last_panic_pc\":%u,"
        "\"last_panic_uptime_ms\":%llu,\"last_panic_free_heap\":%u,\"last_panic_largest_free\":%u,"
        "\"reset_reason_code\":%d,\"panic_storage_err\":%d,\"panic_saved_this_boot\":%s",
        (unsigned)diag.boot_count, (unsigned)diag.rollback_count, diag.ota_state,
        diag.mark_valid_done ? "true" : "false", diag.health_ok ? "true" : "false",
        (unsigned)panic.panic_count, (unsigned)panic.pc, (unsigned long long)panic.uptime_ms,
        (unsigned)panic.free_heap, (unsigned)panic.largest_free, diag.reset_reason,
        (int)diag.panic_storage_err, diag.panic_saved_this_boot ? "true" : "false");
    off = diag_string(buf, size, off, "reset_reason", boot_diag_reset_reason_str(diag.reset_reason));
    off = diag_string(buf, size, off, "health_reason", diag.health_reason[0] ? diag.health_reason : "(none)");
    off = diag_string(buf, size, off, "last_panic_reason", panic.reason[0] ? panic.reason : "(none)");
    off = diag_string(buf, size, off, "last_panic_task", panic.task[0] ? panic.task : "(none)");
    if (!full) return off;

    off = json_append(buf, size, off,
        ",\"last_panic_generation\":%u,\"last_panic_sp\":%u,\"last_panic_core\":%d,\"last_panic_exception\":%d",
        (unsigned)panic.generation, (unsigned)panic.sp, panic.core, panic.exception);
    off = diag_string(buf, size, off, "last_panic_description", panic.description);
    boot_breadcrumb_t prev;
    if (boot_diag_breadcrumb_get_prev(&prev)) {
        off = json_append(buf, size, off,
            ",\"prev_breadcrumb\":{\"seq\":%u,\"uptime_ms\":%llu,\"free_heap\":%u,\"largest_free\":%u",
            (unsigned)prev.seq, (unsigned long long)prev.uptime_ms,
            (unsigned)prev.free_heap, (unsigned)prev.largest_free);
        off = diag_string(buf, size, off, "action", prev.action);
        off = json_append(buf, size, off, "}");
    } else {
        off = json_append(buf, size, off, ",\"prev_breadcrumb\":null");
    }
    multi_heap_info_t heap;
    heap_caps_get_info(&heap, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return json_append(buf, size, off,
        ",\"heap_internal_8bit\":{\"free\":%u,\"minimum_free\":%u,\"largest_free\":%u},"
        "\"stack_hwm_bytes\":{\"httpd\":%u,\"polling\":%d,\"jk_bms\":%d,\"syslog\":%d}",
        (unsigned)heap.total_free_bytes, (unsigned)heap.minimum_free_bytes, (unsigned)heap.largest_free_block,
        (unsigned)uxTaskGetStackHighWaterMark(NULL), boot_diag_stack_hwm_bytes(BOOT_STACK_POLLING),
        boot_diag_stack_hwm_bytes(BOOT_STACK_JK_BMS), boot_diag_stack_hwm_bytes(BOOT_STACK_SYSLOG));
}

static esp_err_t status_json_handler(httpd_req_t *req)
{
    const size_t json_size = 16384;
    char *json = heap_caps_malloc(json_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!json) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Status JSON allocation failed");
    }
    char last_error[256];
    char last_request[128];
    char last_response[768];
    char last_raw[512];
    char wifi_mode[16];
    char wifi_ip[32];
    char device_id[64];
    app_state_take_lock();
    json_escape(last_error, sizeof(last_error), g_state->growatt.last_error);
    json_escape(last_request, sizeof(last_request), g_state->modbus.last_request_hex);
    json_escape(last_response, sizeof(last_response), g_state->modbus.last_response_hex);
    json_escape(last_raw, sizeof(last_raw), g_state->modbus.last_raw_hex);
    json_escape(wifi_mode, sizeof(wifi_mode), g_state->wifi_mode);
    json_escape(wifi_ip, sizeof(wifi_ip), g_state->wifi_sta_ip);
    json_escape(device_id, sizeof(device_id), g_state->device_id);
    uint64_t poll_age = 0;
    if (g_state->growatt.last_poll_ms > 0 && app_now_ms() >= g_state->growatt.last_poll_ms) {
        poll_age = app_now_ms() - g_state->growatt.last_poll_ms;
    }
    size_t off = json_append(json, json_size, 0,
        "{\"polling_enabled\":%s,\"modbus_online\":%s,\"poll_count\":%lu,\"failure_count\":%lu,\"last_poll_ms\":%llu,"
        "\"poll_successes\":%lu,\"poll_failures\":%lu,\"last_poll_duration_ms\":%llu,"
        "\"last_error\":\"%s\",\"last_request_hex\":\"%s\",\"last_response_hex\":\"%s\","
        "\"last_raw_hex\":\"%s\",\"last_raw_count\":%d,"
        "\"status_text\":\"%s\",\"output_config_text\":\"%s\",\"charge_config_text\":\"%s\","
        "\"battery_type_text\":\"%s\",\"wifi_mode\":\"%s\",\"wifi_sta_connected\":%s,\"wifi_sta_ip\":\"%s\","
        "\"poll_interval_ms\":%lu,\"holding_valid\":%s,\"holding_ext_valid\":%s,\"device_id\":\"%s\",\"input\":[",
        polling_is_enabled() ? "true" : "false",
        g_state->growatt.modbus_online ? "true" : "false",
        g_state->growatt.poll_count,
        g_state->growatt.failure_count,
        (unsigned long long)poll_age,
        g_state->growatt.poll_successes,
        g_state->growatt.poll_failures,
        g_state->growatt.last_poll_duration_ms,
        last_error,
        last_request,
        last_response,
        last_raw,
        g_state->modbus.last_raw_count,
        growatt_system_status_text(g_state->growatt.input[0]),
        growatt_output_config_text(g_state->growatt.holding[1]),
        growatt_charge_config_text(g_state->growatt.holding[2]),
        growatt_battery_type_text(g_state->growatt.holding[39]),
        wifi_mode,
        g_state->wifi_sta_connected ? "true" : "false",
        wifi_ip,
        g_state->poll_interval_ms,
        g_state->growatt.holding_valid ? "true" : "false",
        g_state->growatt.holding_ext_valid ? "true" : "false",
        device_id);
    /* Snapshot the arrays on the server stack. Keep the
     * register and log formatting outside the app lock, without a second
     * heap allocation or a copy of the entire app_state_t. */
    uint16_t input[98];
    uint16_t holding[GROWATT_HOLDING_COUNT];
    char log_lines[MAX_LOG_LINES][sizeof(g_state->log_lines[0])];
    memcpy(input, g_state->growatt.input, sizeof(input));
    memcpy(holding, g_state->growatt.holding, sizeof(holding));
    memcpy(log_lines, g_state->log_lines, sizeof(log_lines));
    uint32_t log_head = g_state->log_head;
    int log_count = g_state->log_count;
    app_state_give_lock();
    for (size_t i = 0; i < sizeof(input) / sizeof(input[0]); i++) {
        off = json_append(json, json_size, off, "%s%u", i ? "," : "", input[i]);
    }
    off = json_append(json, json_size, off, "],\"holding\":[");
    for (int i = 0; i < GROWATT_HOLDING_COUNT; i++) {
        off = json_append(json, json_size, off, "%s%u", i ? "," : "", holding[i]);
    }
    off = json_append(json, json_size, off, "],\"log\":[");
    for (int i = 0; i < log_count; i++) {
        uint32_t idx = (log_head + MAX_LOG_LINES - 1 - (uint32_t)i) % MAX_LOG_LINES;
        char log_json[256];
        json_escape(log_json, sizeof(log_json), log_lines[idx]);
        off = json_append(json, json_size, off, "%s\"%s\"", i ? "," : "", log_json);
    }
    off = json_append(json, json_size, off, "]");
    error_log_entry_t errors[ERROR_LOG_SIZE];
    int error_count = error_log_copy(errors, ERROR_LOG_SIZE);
    char device_time[32];
    error_clock_now(device_time, sizeof(device_time));
    off = json_append(json, json_size, off, ",\"device_time\":\"%s\",\"time_synced\":%s,\"error_log\":[",
                      device_time, error_clock_synced() ? "true" : "false");
    for (int i = 0; i < error_count; i++) {
        char source[32];
        char text[ERROR_LOG_TEXT * 2];
        char when[48];
        json_escape(source, sizeof(source), errors[i].source);
        json_escape(text, sizeof(text), errors[i].text);
        json_escape(when, sizeof(when), errors[i].when);
        off = json_append(json, json_size, off,
                          "%s{\"when\":\"%s\",\"epoch\":%lu,\"source\":\"%s\",\"text\":\"%s\"}",
                          i ? "," : "", when, (unsigned long)errors[i].epoch, source, text);
    }
    off = json_append(json, json_size, off, "]");
    off = append_boot_diag(json, json_size, off, false);
    off = json_append(json, json_size, off, "}");
    if (off >= json_size) {
        heap_caps_free(json);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Status JSON truncated");
    }

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, off);
    heap_caps_free(json);
    return err;
}

static bool request_pin_matches(httpd_req_t *req)
{
    size_t len = httpd_req_get_hdr_value_len(req, "X-ESPGrowatt-Pin");
    if (len == 0 || len >= sizeof(g_state->device_pin)) {
        return false;
    }
    char pin[32];
    if (httpd_req_get_hdr_value_str(req, "X-ESPGrowatt-Pin", pin, sizeof(pin)) != ESP_OK) {
        return false;
    }
    return device_pin_matches(pin);
}

static bool require_pin(httpd_req_t *req)
{
    if (device_pin_is_set() && request_pin_matches(req)) {
        return true;
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, device_pin_is_set() ? "PIN required" : "Set a device PIN first", HTTPD_RESP_USE_STRLEN);
    return false;
}

static esp_err_t pin_status_handler(httpd_req_t *req)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "{\"set\":%s}", device_pin_is_set() ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t pin_handler(httpd_req_t *req)
{
    char pin[32] = {0};
    if (!httpd_get_query_str(req, "pin", pin, sizeof(pin))) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Missing pin", 11);
    }
    url_decode_inplace(pin);
    if (device_pin_is_set() && !request_pin_matches(req)) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "PIN required", 12);
    }
    if (!device_pin_store(pin)) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "PIN must be 4-31 characters", 27);
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "PIN saved", 9);
}

static esp_err_t poll_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    /* Set a flag; the polling task performs the poll. This keeps the
     * HTTP handler from blocking the Wi-Fi task. */
    polling_request_once();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", 2);
}

static esp_err_t raw_baud_all_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    polling_pause();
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
    polling_resume();
    app_state_log("RAW_BAUD_ALL done");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_all_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    polling_pause();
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
    polling_resume();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    /* Diagnostic: one small read, capture all RX bytes for 1500 ms.
     * Use this to distinguish "no bytes at all" from echo/noise/bad header. */
    polling_pause();
    int count = modbus_raw_capture(&g_state->modbus, 1500);
    polling_resume();
    app_state_log("RAW capture: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    httpd_resp_set_type(req, "text/plain");
    char buf[512];
    snprintf(buf, sizeof(buf), "RAW: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t poll_start_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    polling_start();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling started", 15);
}

static esp_err_t poll_stop_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    polling_stop();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling stopped", 15);
}

static bool holding_range(int value, int min, int max, const char *message, char *err, size_t err_len)
{
    if (value >= min && value <= max) return true;
    snprintf(err, err_len, "%s", message);
    return false;
}

static bool holding_switch_point(int value, uint16_t battery_type, int li_min, int li_max,
                                 const char *li_message, const char *volt_message,
                                 char *err, size_t err_len)
{
    if (battery_type == 3) return holding_range(value, li_min, li_max, li_message, err, err_len);
    return holding_range(value, 200, 640, volt_message, err, err_len);
}

static bool holding_write_allowed(int addr, int value, char *err, size_t err_len)
{
    uint16_t battery_type;
    bool holding_ext_valid;
    bool input_valid;
    uint16_t input0;
    app_state_take_lock();
    battery_type = g_state->growatt.holding[39];
    holding_ext_valid = g_state->growatt.holding_ext_valid;
    input_valid = g_state->growatt.input_valid;
    input0 = g_state->growatt.input[0];
    app_state_give_lock();
    if (addr >= 45 && !holding_ext_valid) {
        snprintf(err, err_len, "Wait until the inverter returns the extended settings");
        return false;
    }
    if ((addr == 18 || addr == 19 || addr == 39) &&
        (!input_valid || input0 != 0)) {
        snprintf(err, err_len, "Battery type, output voltage, and output frequency can be changed only in standby");
        return false;
    }
    switch (addr) {
    case 0:
        if (value == 0 || value == 0x0100) return true;
        snprintf(err, err_len, "AC output must be enabled or disabled");
        return false;
    case 1:
        return holding_range(value, 0, 3, "Output source priority must be SBU, solar first, utility first, or SUB", err, err_len);
    case 2:
        return holding_range(value, 0, 2, "Charger source priority must be solar first, solar and utility, or only solar", err, err_len);
    case 3:
    case 4:
    case 5:
    case 6:
        return holding_range(value, 0, 23, "Hour must be 0-23", err, err_len);
    case 7:
        return holding_range(value, 0, 1, "PV input mode must be independent or parallel", err, err_len);
    case 8:
        return holding_range(value, 0, 2, "AC input voltage range must be appliance, UPS, or generator", err, err_len);
    case 15:
        return holding_range(value, 0, 1, "LCD language must be 0 or English", err, err_len);
    case 18:
        if (value == 0 || value == 1 || value == 2 || value == 3) return true;
        snprintf(err, err_len, "Output voltage must be 208 V, 220 V, 230 V, or 240 V");
        return false;
    case 19:
        return holding_range(value, 0, 1, "Output frequency must be 50 Hz or 60 Hz", err, err_len);
    case 20:
        return holding_range(value, 0, 2, "Overload restart must be enable, disable, or switch to utility", err, err_len);
    case 21:
        return holding_range(value, 0, 1, "Over-temperature restart must be enable or disable", err, err_len);
    case 22:
    case 96:
    case 97:
    case 104:
    case 107:
    case 108:
        return holding_range(value, 0, 1, "That switch must be on or off", err, err_len);
    case 30:
        return holding_range(value, 1, 247, "Address must be 1-247", err, err_len);
    case 34:
        if (battery_type == 3) {
            snprintf(err, err_len, "Maximum charging current cannot be changed while the battery type is Lithium");
            return false;
        }
        return holding_range(value, 0, 180, "Maximum charging current must be 0-180 A", err, err_len);
    case 35:
        return holding_range(value, 500, 640, "C.V. charging voltage must be 50.0-64.0 V", err, err_len);
    case 36:
        return holding_range(value, 500, 560, "Floating charging voltage must be 50.0-56.0 V", err, err_len);
    case 37:
        return holding_switch_point(value, battery_type, 5, 100,
                                    "Back to utility source must be 5-100% for lithium",
                                    "Back to utility source must be 20.0-64.0 V", err, err_len);
    case 38:
        return holding_range(value, 0, 100, "Maximum utility charging current must be 0-100 A", err, err_len);
    case 39:
        return holding_range(value, 0, 4, "Battery type must be AGM, flooded, user-defined, lithium, or user-defined 2", err, err_len);
    case 45:
        if ((value >= 0 && value <= 99) || (value >= 2000 && value <= 2099)) return true;
        snprintf(err, err_len, "Year must be 2000-2099");
        return false;
    case 46:
        return holding_range(value, 1, 12, "Month must be 1-12", err, err_len);
    case 47:
        return holding_range(value, 1, 31, "Date must be 1-31", err, err_len);
    case 48:
        return holding_range(value, 0, 23, "Hour must be 0-23", err, err_len);
    case 49:
    case 50:
        return holding_range(value, 0, 59, "Minute and second must be 0-59", err, err_len);
    case 72:
        return holding_range(value, 0, 6, "Weekday must be 0-6", err, err_len);
    case 81:
        return holding_range(value, 1, 16, "Number of series batteries must be 1-16", err, err_len);
    case 82:
        return holding_switch_point(value, battery_type, 5, 100,
                                    "Low DC cut-off must be 5-100% for lithium",
                                    "Low DC cut-off must be 20.0-64.0 V", err, err_len);
    case 95:
        return holding_switch_point(value, battery_type, 5, 100,
                                    "Back to battery mode must be 5-100% for lithium",
                                    "Back to battery mode must be 20.0-64.0 V", err, err_len);
    case 106:
        return holding_range(value, 0, 99, "Communication protocol must be 0 or L01-L99", err, err_len);
    case 109:
        return holding_range(value, 480, 584, "Battery equalization voltage must be 48.0-58.4 V", err, err_len);
    case 110:
    case 111:
        return holding_range(value, 5, 900, "Equalization time must be 5-900 min", err, err_len);
    case 112:
        return holding_range(value, 1, 90, "Equalization interval must be 1-90 days", err, err_len);
    default:
        snprintf(err, err_len, "That setting cannot be changed from the dashboard");
        return false;
    }
}

static esp_err_t send_write_json(httpd_req_t *req, int status, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    if (status == 400) httpd_resp_set_status(req, "400 Bad Request");
    else if (status == 409) httpd_resp_set_status(req, "409 Conflict");
    else if (status == 500) httpd_resp_set_status(req, "500 Internal Server Error");
    else if (status == 503) httpd_resp_set_status(req, "503 Service Unavailable");
    else if (status == 504) httpd_resp_set_status(req, "504 Gateway Timeout");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t write_holding_setting(httpd_req_t *req, int addr, int value)
{
    char err[96];
    char json[192];
    if (!ENABLE_WRITE_TEST) {
        return send_write_json(req, 503, "{\"ok\":false,\"error\":\"Writes disabled: ENABLE_WRITE_TEST=0\"}");
    }
    if (!polling_is_enabled()) {
        return send_write_json(req, 409, "{\"ok\":false,\"error\":\"Start polling before changing inverter settings\"}");
    }
    if (addr < 0 || addr >= GROWATT_HOLDING_COUNT) {
        return send_write_json(req, 400, "{\"ok\":false,\"error\":\"That setting cannot be changed from the dashboard\"}");
    }
    if (!holding_write_allowed(addr, value, err, sizeof(err))) {
        snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", err);
        return send_write_json(req, 400, json);
    }
    modbus_result_t result = MB_ERR_TIMEOUT;
    if (!inverter_write_holding((uint16_t)addr, (uint16_t)value, 20000, &result)) {
        return send_write_json(req, 504, "{\"ok\":false,\"error\":\"The inverter write timed out\"}");
    }
    char last_error[128] = {0};
    app_state_take_lock();
    strncpy(last_error, g_state->modbus.last_error, sizeof(last_error) - 1);
    last_error[sizeof(last_error) - 1] = '\0';
    uint16_t readback = 0;
    if (addr >= 0 && addr < GROWATT_HOLDING_COUNT) readback = g_state->growatt.holding[addr];
    app_state_give_lock();
    if (result != MB_OK) {
        snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}",
                 last_error[0] ? last_error : "Write failed");
        return send_write_json(req, 503, json);
    }
    polling_request_once();
    snprintf(json, sizeof(json), "{\"ok\":true,\"addr\":%d,\"value\":%d,\"readback\":%u}",
             addr, value, readback);
    return send_write_json(req, 200, json);
}

static esp_err_t toggle_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    uint16_t current = 0;
    app_state_take_lock();
    current = g_state->growatt.holding[0];
    app_state_give_lock();
    uint16_t value = (current == 0x0000) ? 0x0100 : 0x0000;
    return write_holding_setting(req, 0, value);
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

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode_inplace(char *s)
{
    char *r = s;
    char *w = s;
    if (!s) return;
    while (*r) {
        /* Only read r[1]/r[2] when both exist; a trailing '%' (or one
         * followed by a single char) must be left untouched, not decoded
         * from out-of-bounds bytes. */
        int hi = -1;
        int lo = -1;
        if (*r != '\0' && *(r + 1) != '\0' && *(r + 2) != '\0') {
            hi = hex_digit(r[1]);
            lo = hex_digit(r[2]);
        }
        if (*r == '+') {
            *w++ = ' ';
            r++;
        } else if (*r == '%' && hi >= 0 && lo >= 0) {
            *w++ = (char)((hi << 4) | lo);
            r += 3;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

static void device_id_sanitize(char *dst, size_t dst_size, const char *src)
{
    size_t o = 0;
    if (!dst || dst_size == 0) return;
    dst[0] = '\0';
    if (!src) return;
    while (*src == ' ' || *src == '\t') src++;
    for (; *src && o + 1 < dst_size; src++) {
        unsigned char c = (unsigned char)*src;
        if (c < 0x20 || c == 0x7f) continue;
        dst[o++] = (char)c;
    }
    while (o > 0 && (dst[o - 1] == ' ' || dst[o - 1] == '\t')) o--;
    if (o > 0) {
        size_t start = o;
        while (start > 0 && ((unsigned char)dst[start - 1] & 0xC0) == 0x80) start--;
        if (start == 0) {
            o = 0;
        } else {
            unsigned char lead = (unsigned char)dst[start - 1];
            size_t need = 1;
            if ((lead & 0xE0) == 0xC0) need = 2;
            else if ((lead & 0xF0) == 0xE0) need = 3;
            else if ((lead & 0xF8) == 0xF0) need = 4;
            else if (lead & 0x80) need = 0;
            if (need == 0 || (o - (start - 1)) < need) o = start - 1;
        }
    }
    dst[o] = '\0';
}

static esp_err_t write_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    int addr = -1, value = -1;
    if (!httpd_get_query_int(req, "addr", &addr) || !httpd_get_query_int(req, "value", &value)) {
        return send_write_json(req, 400, "{\"ok\":false,\"error\":\"Missing addr or value\"}");
    }
    return write_holding_setting(req, addr, value);
}

static esp_err_t jk_bms_connect_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    char mac[18] = {0};
    if (httpd_get_query_str(req, "mac", mac, sizeof(mac))) {
        jk_bms_ble_connect_by_mac(mac);
        app_state_take_lock();
        g_state->jk_bms.enabled = true;
        app_state_give_lock();
        settings_save_jk_bms();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "JK-BMS connect requested", 22);
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Missing mac", 10);
}

static esp_err_t jk_bms_disconnect_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    jk_bms_ble_disconnect();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK-BMS disconnected", 19);
}

static size_t jk_json_append(char *buf, size_t size, size_t off, const char *fmt, ...)
{
    if (off >= size) return size;
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf + off, size - off, fmt, args);
    va_end(args);
    if (written < 0) return off;
    if ((size_t)written >= size - off) return size;
    return off + (size_t)written;
}

static float jk_eta_hours_or_none(float hours)
{
    /* -1 = no estimate. Reject non-finite / absurd hours (> 1000 h). */
    if (hours < 0.0f) return hours;
    if (!isfinite(hours) || hours > 1000.0f) return -1.0f;
    return hours;
}

/* JK02_32S reports no balancing cell IDs. Only suggest a pair if the
 * configured pack has a unique high and low in the same mV sample. */
static bool jk_balance_candidates(const jk_bms_state_t *bms, unsigned *high, unsigned *low)
{
    if (!bms->settings_valid || bms->cell_count_clamped ||
        bms->cell_count < 2 || bms->cell_count > JK_BMS_MAX_CELLS) return false;
    const float *v = bms->cell_voltages;
    unsigned hi = 0, lo = 0;
    bool high_tied = false, low_tied = false;
    for (unsigned i = 0; i < bms->cell_count; ++i) {
        if (!isfinite(v[i]) || v[i] < 1.0f || v[i] > 5.0f) return false;
        if (!i) continue;
        if (v[i] > v[hi]) { hi = i; high_tied = false; }
        else if (v[i] == v[hi]) high_tied = true;
        if (v[i] < v[lo]) { lo = i; low_tied = false; }
        else if (v[i] == v[lo]) low_tied = true;
    }
    if (high_tied || low_tied) return false;
    *high = hi + 1;
    *low = lo + 1;
    return true;
}

static size_t jk_append_balance(char *buf, size_t size, size_t off, const jk_bms_ble_t *ble,
                                uint64_t now_ms, bool jk_fresh)
{
    const jk_bms_state_t *bms = &ble->bms;
    bool fresh = jk_fresh && ble->enabled && ble->connected && bms->last_cell_ms &&
                 now_ms >= bms->last_cell_ms && now_ms - bms->last_cell_ms < 15000;
    bool active = fresh && (bms->balancing_action == 1 || bms->balancing_action == 2);
    if (fresh && bms->balancing_action <= 2) {
        off = jk_json_append(buf, size, off,
            "\"cell_age_ms\":%u,\"balancing_action\":%u,\"balancing_active\":%s,\"balance_current_a\":%.3f,",
            (unsigned)(now_ms - bms->last_cell_ms), bms->balancing_action,
            active ? "true" : "false", bms->balance_current_mA / 1000.0);
    } else {
        off = jk_json_append(buf, size, off,
            "\"cell_age_ms\":null,\"balancing_action\":null,\"balancing_active\":null,\"balance_current_a\":null,");
    }
    unsigned high, low;
    if (active && jk_balance_candidates(bms, &high, &low)) {
        return jk_json_append(buf, size, off,
            "\"estimated_high_cell\":%u,\"estimated_low_cell\":%u,", high, low);
    }
    return jk_json_append(buf, size, off, "\"estimated_high_cell\":null,\"estimated_low_cell\":null,");
}

static esp_err_t jk_bms_handler(httpd_req_t *req)
{
    char buf[8192];
    char commands[65];
    app_state_take_lock();
    const jk_bms_state_t *bms = &g_state->jk_bms.bms;
    char mac_json[40];
    char name_json[80];
    char hw_json[40];
    char sw_json[40];
    json_escape(mac_json, sizeof(mac_json), g_state->jk_bms.mac);
    json_escape(name_json, sizeof(name_json), bms->name);
    json_escape(hw_json, sizeof(hw_json), bms->hw_version);
    json_escape(sw_json, sizeof(sw_json), bms->sw_version);
    for (int i = 0; i < 32; i++) snprintf(commands + i * 2, 3, "%02x", bms->supported_commands[i]);
    uint64_t now_ms = app_now_ms();
    bool jk_fresh = bms->online && bms->last_update_ms && now_ms >= bms->last_update_ms &&
                   (now_ms - bms->last_update_ms) < 15000;
    size_t off = jk_json_append(buf, sizeof(buf), 0, "{");
    off = jk_append_balance(buf, sizeof(buf), off, &g_state->jk_bms, now_ms, jk_fresh);
    off = jk_json_append(buf, sizeof(buf), off,
        "\"enabled\":%s,\"connected\":%s,\"online\":%s,\"mac\":\"%s\",\"name\":\"%s\",\"hw\":\"%s\",\"sw\":\"%s\","
        "\"cell_count\":%u,\"soc\":%u,\"battery_voltage\":%.2f,\"battery_current\":%.2f,\"battery_power\":%.1f,"
        "\"remaining_capacity_ah\":%.3f,\"min_cell_num\":%u,\"max_cell_num\":%u,"
        "\"avg_cell_voltage\":%.3f,\"delta_cell_voltage\":%.3f,\"mos_temp\":%.1f,\"errors\":%lu,"
        "\"charge_mosfet\":%s,\"discharge_mosfet\":%s,\"settings_valid\":%s,\"device_info_valid\":%s,\"commands\":\"%s\","
        "\"charge_enabled\":%s,\"discharge_enabled\":%s,\"balancer_enabled\":%s,\"heating_enabled\":%s,"
        "\"disable_temp_sensors\":%s,\"display_always_on\":%s,\"smart_sleep_enabled\":%s,\"disable_pcl_module\":%s,"
        "\"timed_stored_data\":%s,\"charging_float_mode\":%s,\"emergency_button_trigger\":%s,\"dry_contact_intermittent\":%s,"
        "\"discharge_ocp2_enabled\":%s,\"discharge_ocp3_enabled\":%s,\"gps_locked_charging\":%s,\"gps_locked_discharging\":%s,"
        "\"emergency_enabled\":%s,\"emergency_countdown_s\":%u,"
        "\"max_charge_current\":%.2f,\"max_discharge_current\":%.2f,\"max_balance_current\":%.2f,"
        "\"cell_uvp\":%.3f,\"cell_uvpr\":%.3f,\"cell_ovp\":%.3f,\"cell_ovpr\":%.3f,"
        "\"balance_trigger\":%.3f,\"balance_start\":%.3f,\"soc100_voltage\":%.3f,\"soc0_voltage\":%.3f,"
        "\"request_charge_voltage\":%.3f,\"request_float_voltage\":%.3f,\"power_off_voltage\":%.3f,"
        "\"smart_sleep_voltage\":%.3f,\"nominal_capacity_ah\":%.1f,"
        "\"charge_ocp_delay_s\":%.0f,\"charge_ocp_recovery_s\":%.0f,\"discharge_ocp_delay_s\":%.0f,\"discharge_ocp_recovery_s\":%.0f,"
        "\"scp_delay_us\":%.0f,\"scp_recovery_s\":%.0f,\"precharge_time_s\":%.0f,"
        "\"charge_otp\":%.1f,\"charge_otpr\":%.1f,\"discharge_otp\":%.1f,\"discharge_otpr\":%.1f,"
        "\"charge_utp\":%.1f,\"charge_utpr\":%.1f,\"discharge_utp\":%.0f,\"discharge_utpr\":%.0f,"
        "\"mosfet_otp\":%.1f,\"mosfet_otpr\":%.1f,\"heating_start_temp\":%.0f,\"heating_stop_temp\":%.0f,"
        "\"smart_sleep_hours\":%.0f,\"request_charge_time_h\":%.1f,\"request_float_time_h\":%.1f,"
        "\"emergency_duration_min\":%.0f,\"rebulk_soc\":%.0f,\"last_update_ms\":%llu,"
        "\"time_to_full_h\":%.2f,\"time_to_empty_h\":%.2f,\"estimate_valid\":%s,"
        "\"trend_slope_pct_per_h\":%.3f,\"trend_sample_count\":%u,\"cell_voltages\":[",
        g_state->jk_bms.enabled ? "true" : "false",
        g_state->jk_bms.connected ? "true" : "false",
        jk_fresh ? "true" : "false",
        mac_json,
        name_json,
        hw_json,
        sw_json,
        bms->cell_count,
        bms->soc,
        bms->battery_voltage,
        bms->battery_current,
        bms->battery_power,
        bms->remaining_capacity_mAh / 1000.0f,
        bms->min_cell_num,
        bms->max_cell_num,
        bms->avg_cell_voltage,
        bms->delta_cell_voltage,
        bms->mos_temp,
        (uint32_t)bms->errors_bitmask,
        bms->charge_mosfet ? "true" : "false",
        bms->discharge_mosfet ? "true" : "false",
        bms->settings_valid ? "true" : "false",
        bms->device_info_valid ? "true" : "false",
        commands,
        bms->charge_enabled ? "true" : "false",
        bms->discharge_enabled ? "true" : "false",
        bms->balancer_enabled ? "true" : "false",
        bms->heating_enabled ? "true" : "false",
        bms->disable_temp_sensors ? "true" : "false",
        bms->display_always_on ? "true" : "false",
        bms->smart_sleep_enabled ? "true" : "false",
        bms->disable_pcl_module ? "true" : "false",
        bms->timed_stored_data ? "true" : "false",
        bms->charging_float_mode ? "true" : "false",
        bms->emergency_button_trigger ? "true" : "false",
        bms->dry_contact_intermittent ? "true" : "false",
        bms->discharge_ocp2_enabled ? "true" : "false",
        bms->discharge_ocp3_enabled ? "true" : "false",
        bms->gps_locked_charging ? "true" : "false",
        bms->gps_locked_discharging ? "true" : "false",
        bms->emergency_enabled ? "true" : "false",
        bms->emergency_countdown_s,
        bms->max_charge_current,
        bms->max_discharge_current,
        bms->max_balance_current,
        bms->cell_uvp,
        bms->cell_uvpr,
        bms->cell_ovp,
        bms->cell_ovpr,
        bms->balance_trigger,
        bms->balance_start,
        bms->soc100_voltage,
        bms->soc0_voltage,
        bms->request_charge_voltage,
        bms->request_float_voltage,
        bms->power_off_voltage,
        bms->smart_sleep_voltage,
        bms->nominal_capacity_ah,
        bms->charge_ocp_delay_s,
        bms->charge_ocp_recovery_s,
        bms->discharge_ocp_delay_s,
        bms->discharge_ocp_recovery_s,
        bms->scp_delay_us,
        bms->scp_recovery_s,
        bms->precharge_time_s,
        bms->charge_otp,
        bms->charge_otpr,
        bms->discharge_otp,
        bms->discharge_otpr,
        bms->charge_utp,
        bms->charge_utpr,
        bms->discharge_utp,
        bms->discharge_utpr,
        bms->mosfet_otp,
        bms->mosfet_otpr,
        bms->heating_start_temp,
        bms->heating_stop_temp,
        bms->smart_sleep_hours,
        bms->request_charge_time_h,
        bms->request_float_time_h,
        bms->emergency_duration_min,
        bms->rebulk_soc,
        (unsigned long long)((bms->last_update_ms && now_ms >= bms->last_update_ms) ? (now_ms - bms->last_update_ms) : 0),
        /* ETA fields are exposed only while fresh. estimate_valid is
         * true when either hour field holds an estimate. */
        jk_fresh ? jk_eta_hours_or_none(bms->time_to_full_h) : -1.0f,
        jk_fresh ? jk_eta_hours_or_none(bms->time_to_empty_h) : -1.0f,
        (jk_fresh && bms->trend_valid) ? "true" : "false",
        jk_fresh ? bms->soc_slope_pct_per_h : 0.0f,
        jk_fresh ? bms->trend_sample_count : 0);
    /* Only emit the cells reported in cell_count (settings frame). Unused
     * trailing cells are 0.000 V and would otherwise make MIN always a
     * non-existent cell. Fall back to the full array only if cell_count is
     * not yet known. */
    int jk_cell_count = bms->cell_count;
    if (jk_cell_count <= 0 || jk_cell_count > JK_BMS_MAX_CELLS) {
        jk_cell_count = JK_BMS_MAX_CELLS;
    }
    for (int i = 0; i < jk_cell_count; i++) {
        off = jk_json_append(buf, sizeof(buf), off, "%s%.3f", i ? "," : "", bms->cell_voltages[i]);
    }
    off = jk_json_append(buf, sizeof(buf), off, "],\"cell_resistances\":[");
    for (int i = 0; i < jk_cell_count; i++) {
        off = jk_json_append(buf, sizeof(buf), off, "%s%.3f", i ? "," : "", bms->cell_resistances[i]);
    }
    off = jk_json_append(buf, sizeof(buf), off, "]}");
    app_state_give_lock();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, off < sizeof(buf) ? off : strlen(buf));
}

static esp_err_t jk_bms_scan_handler(httpd_req_t *req)
{
    jk_bms_scan_entry_t entries[JK_BMS_MAX_SCAN_DEVICES] = {0};
    uint8_t count = 0;
    jk_bms_ble_get_scan_devices(entries, JK_BMS_MAX_SCAN_DEVICES, &count);
    char buf[4096];
    char connected_mac[40];
    app_state_take_lock();
    json_escape(connected_mac, sizeof(connected_mac), g_state->jk_bms.mac);
    app_state_give_lock();
    size_t off = 0;
    off = jk_json_append(buf, sizeof(buf), off,
        "{\"scanning\":%s,\"count\":%u,\"connected_mac\":\"%s\",\"devices\":[",
        jk_bms_ble_is_scanning() ? "true" : "false", count, connected_mac);
    for (uint8_t i = 0; i < count; i++) {
        char mac_json[40];
        char name_json[80];
        json_escape(mac_json, sizeof(mac_json), entries[i].mac);
        json_escape(name_json, sizeof(name_json), entries[i].name);
        off = jk_json_append(buf, sizeof(buf), off, "%s{\"index\":%u,\"mac\":\"%s\",\"name\":\"%s\",\"rssi\":%d,\"has_ffe0\":%s,\"last_seen_ms\":%llu}",
            i ? "," : "", i, mac_json, name_json, entries[i].rssi,
            entries[i].has_ffe0 ? "true" : "false", (unsigned long long)entries[i].last_seen_ms);
    }
    off = jk_json_append(buf, sizeof(buf), off, "]}");
    if (off >= sizeof(buf)) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_send(req, "{\"error\":\"scan json truncated\"}", HTTPD_RESP_USE_STRLEN);
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t jk_bms_scan_start_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    jk_bms_ble_clear_scan();
    jk_bms_ble_start_scan();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK-BMS scan started", 17);
}

static esp_err_t jk_bms_scan_stop_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    jk_bms_ble_stop_scan();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK-BMS scan stopped", 17);
}

static esp_err_t jk_bms_scan_connect_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    int index = -1;
    if (httpd_get_query_int(req, "index", &index) && index >= 0) {
        if (jk_bms_ble_connect_scan_index(index) == ESP_OK) {
            app_state_take_lock();
            g_state->jk_bms.enabled = true;
            app_state_give_lock();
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
    if (!require_pin(req)) return ESP_OK;
    jk_bms_ble_request_settings();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK settings requested", 19);
}

static esp_err_t jk_info_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    jk_bms_ble_request_device_info();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "JK device info requested", 22);
}

typedef struct {
    const char *key;
    uint8_t address;
    uint8_t length;
    float scale;
    float min_value;
    float max_value;
    bool is_switch;
    bool is_integer;
    bool device_info;
} jk_config_field_t;

static const jk_config_field_t JK_CONFIG_FIELDS[] = {
    {"charging", 0x1D, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"discharging", 0x1E, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"balancer", 0x1F, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"heating", 0x27, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"disable_temp_sensors", 0x28, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"display_always_on", 0x2B, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"smart_sleep", 0x2D, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"disable_pcl", 0x2E, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"timed_stored_data", 0x2F, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"charging_float_mode", 0x30, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"emergency_button", 0x31, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"dry_contact", 0x32, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"discharge_ocp2", 0x33, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"discharge_ocp3", 0x34, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"gps_lock_charging", 0x35, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"gps_lock_discharging", 0x36, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"emergency", 0x6B, 4, 1.0f, 0.0f, 1.0f, true, true, false},
    {"cell_count", 0x1C, 4, 1.0f, 2.0f, 32.0f, false, true, false},
    {"capacity_ah", 0x20, 4, 1000.0f, 1.0f, 2000.0f, false, false, false},
    {"max_charge_a", 0x0C, 4, 1000.0f, 1.0f, 600.0f, false, false, false},
    {"max_discharge_a", 0x0F, 4, 1000.0f, 1.0f, 1200.0f, false, false, false},
    {"max_balance_a", 0x13, 4, 1000.0f, 0.1f, 15.0f, false, false, false},
    {"cell_uvp", 0x02, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"cell_uvpr", 0x03, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"cell_ovp", 0x04, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"cell_ovpr", 0x05, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"balance_trigger", 0x06, 4, 1000.0f, 0.001f, 1.0f, false, false, false},
    {"soc100", 0x07, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"soc0", 0x08, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"rcv", 0x09, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"rfv", 0x0A, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"power_off", 0x0B, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"balance_start", 0x22, 4, 1000.0f, 1.2f, 4.5f, false, false, false},
    {"smart_sleep_v", 0x01, 4, 1000.0f, 0.003f, 4.5f, false, false, false},
    {"charge_ocp_delay", 0x0D, 4, 1.0f, 2.0f, 600.0f, false, true, false},
    {"charge_ocp_recovery", 0x0E, 4, 1.0f, 2.0f, 600.0f, false, true, false},
    {"discharge_ocp_delay", 0x10, 4, 1.0f, 2.0f, 600.0f, false, true, false},
    {"discharge_ocp_recovery", 0x11, 4, 1.0f, 2.0f, 600.0f, false, true, false},
    {"scp_recovery", 0x12, 4, 1.0f, 2.0f, 600.0f, false, true, false},
    {"scp_delay", 0x21, 4, 1.0f, 0.0f, 1000000.0f, false, true, false},
    {"precharge_s", 0x25, 4, 1.0f, 0.0f, 255.0f, false, true, false},
    {"charge_otp", 0x14, 4, 10.0f, 30.0f, 80.0f, false, false, false},
    {"charge_otpr", 0x15, 4, 10.0f, 30.0f, 80.0f, false, false, false},
    {"discharge_otp", 0x16, 4, 10.0f, 30.0f, 80.0f, false, false, false},
    {"discharge_otpr", 0x17, 4, 10.0f, 30.0f, 80.0f, false, false, false},
    {"charge_utp", 0x18, 4, 10.0f, -45.0f, 20.0f, false, false, false},
    {"charge_utpr", 0x19, 4, 10.0f, -45.0f, 20.0f, false, false, false},
    {"mosfet_otp", 0x1A, 4, 10.0f, 50.0f, 110.0f, false, false, false},
    {"mosfet_otpr", 0x1B, 4, 10.0f, 50.0f, 110.0f, false, false, false},
    {"discharge_utp", 0x3A, 1, 1.0f, -45.0f, 20.0f, false, true, false},
    {"discharge_utpr", 0x3B, 1, 1.0f, -45.0f, 20.0f, false, true, false},
    {"heating_start", 0x37, 1, 1.0f, -40.0f, 100.0f, false, true, false},
    {"heating_stop", 0x38, 1, 1.0f, -40.0f, 100.0f, false, true, false},
    {"smart_sleep_h", 0x39, 1, 1.0f, 1.0f, 100.0f, false, true, false},
    {"rcv_time", 0xB3, 1, 10.0f, 0.0f, 25.5f, false, false, true},
    {"rfv_time", 0xB4, 1, 10.0f, 0.0f, 25.5f, false, false, true},
    {"emergency_min", 0xB5, 1, 1.0f, 1.0f, 255.0f, false, true, true},
    {"rebulk_soc", 0xB7, 1, 1.0f, 0.0f, 100.0f, false, true, true},
};

static esp_err_t jk_config_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    char key[32] = {0};
    char value_text[32] = {0};
    httpd_resp_set_type(req, "application/json");
    if (!httpd_get_query_str(req, "key", key, sizeof(key)) ||
        !httpd_get_query_str(req, "value", value_text, sizeof(value_text))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"Missing key or value\"}", HTTPD_RESP_USE_STRLEN);
    }
    bool connected;
    bool settings_valid;
    char sw_version[40] = {0};
    app_state_take_lock();
    connected = g_state->jk_bms.connected;
    settings_valid = g_state->jk_bms.bms.settings_valid;
    strncpy(sw_version, g_state->jk_bms.bms.sw_version, sizeof(sw_version) - 1);
    app_state_give_lock();
    if (!connected || !settings_valid) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"JK-BMS settings are not ready\"}", HTTPD_RESP_USE_STRLEN);
    }
    if (atoi(sw_version) < 11) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"JK-BMS software 11 or newer is required\"}", HTTPD_RESP_USE_STRLEN);
    }

    const jk_config_field_t *field = NULL;
    for (size_t i = 0; i < sizeof(JK_CONFIG_FIELDS) / sizeof(JK_CONFIG_FIELDS[0]); i++) {
        if (strcmp(JK_CONFIG_FIELDS[i].key, key) == 0) {
            field = &JK_CONFIG_FIELDS[i];
            break;
        }
    }
    if (!field) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"Unknown setting\"}", HTTPD_RESP_USE_STRLEN);
    }

    char *end = NULL;
    float value = strtof(value_text, &end);
    if (end == value_text || *end != '\0' || value < field->min_value || value > field->max_value) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"Value out of range\"}", HTTPD_RESP_USE_STRLEN);
    }
    if (field->is_integer && value != (float)(int)value) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"Value must be a whole number\"}", HTTPD_RESP_USE_STRLEN);
    }
    if (field->is_switch) value = value >= 0.5f ? 1.0f : 0.0f;
    bool device_info_valid;
    app_state_take_lock();
    device_info_valid = g_state->jk_bms.bms.device_info_valid;
    app_state_give_lock();
    if (field->device_info && !device_info_valid) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"JK-BMS device info is not ready\"}", HTTPD_RESP_USE_STRLEN);
    }

    int32_t scaled = (int32_t)lrintf(value * field->scale);
    if (field->length == 1 && (scaled < -128 || scaled > 255)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"Value out of range\"}", HTTPD_RESP_USE_STRLEN);
    }
    uint32_t raw = (uint32_t)scaled;
    if (jk_bms_ble_write_register(field->address, raw, field->length) != ESP_OK) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"JK-BMS write failed\"}", HTTPD_RESP_USE_STRLEN);
    }
    vTaskDelay(pdMS_TO_TICKS(250));
    if (field->device_info) jk_bms_ble_request_device_info();
    else jk_bms_ble_request_settings();
    return httpd_resp_send(req, "{\"ok\":true}", HTTPD_RESP_USE_STRLEN);
}

static void json_escape(char *dst, size_t dst_len, const char *src)
{
    size_t o = 0;
    if (!dst || dst_len == 0) {
        return;
    }
    if (!src) {
        src = "";
    }
    for (; *src && o + 1 < dst_len; src++) {
        unsigned char c = (unsigned char)*src;
        if (c == '"' || c == '\\') {
            if (o + 2 >= dst_len) {
                break;
            }
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c < 0x20) {
            if (o + 6 >= dst_len) {
                break;
            }
            o += (size_t)snprintf(dst + o, dst_len - o, "\\u%04x", c);
        } else {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

static esp_err_t wifi_scan_start_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    esp_err_t err = wifi_scan_start();
    char buf[96];
    if (err != ESP_OK) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", wifi_scan_last_error());
    } else {
        snprintf(buf, sizeof(buf), "{\"ok\":true,\"scanning\":true}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t wifi_scan_handler(httpd_req_t *req)
{
    wifi_scan_entry_t entries[WIFI_SCAN_MAX_APS];
    uint16_t count = wifi_scan_get_results(entries, WIFI_SCAN_MAX_APS);
    const size_t cap = 6144;
    char *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
        return ESP_FAIL;
    }

    char error[96];
    json_escape(error, sizeof(error), wifi_scan_last_error());
    int n = snprintf(buf, cap, "{\"scanning\":%s,\"count\":%u,\"error\":\"%s\",\"networks\":[",
                     wifi_scan_is_running() ? "true" : "false",
                     (unsigned)count, error);
    if (n < 0) {
        n = 0;
    }

    for (uint16_t i = 0; i < count && n > 0 && (size_t)n < cap - 8; i++) {
        char ssid[200];
        json_escape(ssid, sizeof(ssid), entries[i].ssid);
        int wrote = snprintf(buf + n, cap - (size_t)n,
            "%s{\"ssid\":\"%s\",\"rssi\":%d,\"channel\":%u,\"auth\":\"%s\",\"bssid\":\"%s\",\"open\":%s}",
            i ? "," : "",
            ssid,
            (int)entries[i].rssi,
            (unsigned)entries[i].channel,
            wifi_scan_auth_name(entries[i].authmode),
            entries[i].bssid,
            entries[i].authmode == WIFI_AUTH_OPEN ? "true" : "false");
        if (wrote < 0 || (size_t)wrote >= cap - (size_t)n) {
            break;
        }
        n += wrote;
    }
    if ((size_t)n < cap - 3) {
        n += snprintf(buf + n, cap - (size_t)n, "]}");
    }

    httpd_resp_set_type(req, "application/json");
    esp_err_t send_err = httpd_resp_send(req, buf, strlen(buf));
    heap_caps_free(buf);
    return send_err;
}

static esp_err_t wifi_status_handler(httpd_req_t *req)
{
    char buf[768];
    char mode_json[16];
    char ip_json[32];
    char ssid_json[140];
    app_state_take_lock();
    json_escape(mode_json, sizeof(mode_json), g_state->wifi_mode);
    json_escape(ip_json, sizeof(ip_json), g_state->wifi_sta_ip);
    json_escape(ssid_json, sizeof(ssid_json), g_state->wifi_ssid);
    bool sta_connected = g_state->wifi_sta_connected;
    bool sta_enabled = g_state->wifi_enabled;
    int ap_channel = g_state->wifi_channel;
    int ap_max_sta = g_state->wifi_max_sta;
    app_state_give_lock();
    snprintf(buf, sizeof(buf),
        "{\"mode\":\"%s\",\"sta_connected\":%s,\"sta_ip\":\"%s\",\"sta_ssid\":\"%s\","
        "\"sta_enabled\":%s,\"ap_ssid\":\"%s\",\"ap_channel\":%d,\"ap_max_sta\":%d}",
        mode_json,
        sta_connected ? "true" : "false",
        ip_json,
        ssid_json,
        sta_enabled ? "true" : "false",
        AP_SSID, ap_channel, ap_max_sta);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t poll_interval_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    int value = -1;
    if (httpd_get_query_int(req, "interval", &value)) {
        if (value < 2000) value = 2000;
        if (value > 60000) value = 60000;
        app_state_take_lock();
        g_state->poll_interval_ms = (uint32_t)value;
        app_state_give_lock();
        settings_save_polling();
        app_state_log("Poll interval set to %u ms", value);
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", 2);
}

static esp_err_t mqtt_config_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    // POST /mqtt_config?host=...&port=1883&user=...&password=...
    //   &topic=growatt&growatt_topic=growatt&jk_topic=jk-bms
    // "topic" is the legacy alias for the Growatt topic prefix.
    char port_str[16] = {0};
    char mqtt_host[192] = {0};
    char mqtt_user[96] = {0};
    char mqtt_topic[192] = {0};
    char jk_topic[192] = {0};
    char mqtt_password[192] = {0};
    bool have_host = httpd_get_query_str(req, "host", mqtt_host, sizeof(mqtt_host));
    if (have_host) url_decode_inplace(mqtt_host);
    bool have_user = httpd_get_query_str(req, "user", mqtt_user, sizeof(mqtt_user));
    if (have_user) url_decode_inplace(mqtt_user);
    bool have_password = httpd_get_query_str(req, "password", mqtt_password, sizeof(mqtt_password)) && mqtt_password[0];
    if (have_password) url_decode_inplace(mqtt_password);
    bool have_topic = httpd_get_query_str(req, "growatt_topic", mqtt_topic, sizeof(mqtt_topic)) ||
                      httpd_get_query_str(req, "topic", mqtt_topic, sizeof(mqtt_topic));
    if (have_topic) url_decode_inplace(mqtt_topic);
    bool have_jk = httpd_get_query_str(req, "jk_topic", jk_topic, sizeof(jk_topic)) ||
                   httpd_get_query_str(req, "jk_bms_topic", jk_topic, sizeof(jk_topic));
    if (have_jk) url_decode_inplace(jk_topic);
    int port = -1;
    if (httpd_get_query_str(req, "port", port_str, sizeof(port_str))) {
        port = (int)strtol(port_str, NULL, 10);
    }
    int use_tls = -1;
    if (httpd_get_query_str(req, "use_tls", port_str, sizeof(port_str))) {
        use_tls = (int)strtol(port_str, NULL, 10);
    }
    /* Validate effective topic prefixes before any mutation: reject empty
     * values and Growatt/JK collisions (e.g. setting both to the same
     * string). Bare defaults ("growatt"/"jk-bms") are warned, not rejected,
     * so existing .231/.232 deployments that rely on them are not broken
     * silently; see GET /mqtt_status warnings/suggested_* fields. */
    if ((have_topic && !mqtt_topic[0]) || (have_jk && !jk_topic[0])) {
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "Topic prefixes must not be empty", 33);
    }
    char eff_growatt[64] = {0}, eff_jk[64] = {0};
    app_state_take_lock();
    strncpy(eff_growatt, g_state->mqtt_topic, sizeof(eff_growatt) - 1);
    strncpy(eff_jk, g_state->jk_bms_topic, sizeof(eff_jk) - 1);
    if (have_topic) strncpy(eff_growatt, mqtt_topic, sizeof(eff_growatt) - 1);
    if (have_jk) strncpy(eff_jk, jk_topic, sizeof(eff_jk) - 1);
    app_state_give_lock();
    char topic_err[128] = {0};
    if (!mqtt_validate_topic_prefixes(eff_growatt, eff_jk, topic_err, sizeof(topic_err))) {
        ESP_LOGW(TAG, "Rejected MQTT topic prefixes: growatt=%s jk=%s (%s)",
                 eff_growatt, eff_jk, topic_err);
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, topic_err, strlen(topic_err));
    }
    mqtt_log_topic_prefix_warning(eff_growatt, eff_jk);
    if (have_password && mqtt_password_is_default(mqtt_password))
        ESP_LOGW(TAG, "MQTT password set to the insecure default (test1234); change it on first setup");
    /* Apply all config values under the lock, then release before init/start
     * (mqtt_client_start() calls settings_save_mqtt(), which takes the lock). */
    app_state_take_lock();
    if (have_host) {
        strncpy(g_state->mqtt_host, mqtt_host, sizeof(g_state->mqtt_host) - 1);
        g_state->mqtt_host[sizeof(g_state->mqtt_host) - 1] = '\0';
    }
    if (have_user) {
        strncpy(g_state->mqtt_user, mqtt_user, sizeof(g_state->mqtt_user) - 1);
        g_state->mqtt_user[sizeof(g_state->mqtt_user) - 1] = '\0';
    }
    if (have_password) {
        strncpy(g_state->mqtt_password, mqtt_password, sizeof(g_state->mqtt_password) - 1);
        g_state->mqtt_password[sizeof(g_state->mqtt_password) - 1] = '\0';
    }
    if (have_topic) {
        strncpy(g_state->mqtt_topic, mqtt_topic, sizeof(g_state->mqtt_topic) - 1);
        g_state->mqtt_topic[sizeof(g_state->mqtt_topic) - 1] = '\0';
    }
    if (have_jk) {
        strncpy(g_state->jk_bms_topic, jk_topic, sizeof(g_state->jk_bms_topic) - 1);
        g_state->jk_bms_topic[sizeof(g_state->jk_bms_topic) - 1] = '\0';
    }
    if (port >= 0) g_state->mqtt_client.port = (int)port;
    if (use_tls >= 0) g_state->mqtt_client.use_tls = (use_tls != 0);
    app_state_give_lock();
    mqtt_client_init(&g_state->mqtt_client);
    /* Preserve port/tls set above after init (init resets use_tls) */
    app_state_take_lock();
    if (port >= 0) g_state->mqtt_client.port = (int)port;
    else if (g_state->mqtt_client.port == 0) g_state->mqtt_client.port = 1883;
    if (use_tls >= 0) g_state->mqtt_client.use_tls = (use_tls != 0);
    app_state_give_lock();
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    if (mqtt_prefix_is_bare_default(eff_growatt) && mqtt_prefix_is_bare_default(eff_jk))
        return httpd_resp_send(req,
            "MQTT configured (warning: both topic prefixes use bare defaults; "
            "other devices may collide — see GET /mqtt_status)", HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send(req, "MQTT configured", 13);
}

static esp_err_t device_id_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    char raw[96] = {0};
    if (!httpd_get_query_str(req, "id", raw, sizeof(raw))) {
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "Missing id", 10);
    }
    url_decode_inplace(raw);
    char sanitized[32] = {0};
    device_id_sanitize(sanitized, sizeof(sanitized), raw);
    app_state_take_lock();
    strncpy(g_state->device_id, sanitized, sizeof(g_state->device_id) - 1);
    g_state->device_id[sizeof(g_state->device_id) - 1] = '\0';
    app_state_give_lock();
    settings_save_device_id();
    app_state_log("Device identifier %s", sanitized[0] ? sanitized : "cleared");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Device identifier saved", 23);
}

/* GET /ui_prefs: {"favorites":["i37","bovp"],"diagnostics":false}. Stored
 * lists contain only UI_FAVS key characters, so no escaping is needed. */
static esp_err_t ui_prefs_handler(httpd_req_t *req)
{
    const size_t cap = UI_FAVS_MAX_LEN + 3 * UI_FAVS_MAX_COUNT + 64;
    char *buf = heap_caps_malloc(UI_FAVS_MAX_LEN + 1 + cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return send_write_json(req, 500, "{\"ok\":false,\"error\":\"No memory\"}");
    char *favorites = buf;
    char *json = buf + UI_FAVS_MAX_LEN + 1;
    bool diagnostics = false;
    esp_err_t err = settings_load_ui_prefs(favorites, UI_FAVS_MAX_LEN + 1, &diagnostics);
    if (err != ESP_OK) {
        heap_caps_free(buf);
        return send_write_json(req, 500, "{\"ok\":false,\"error\":\"Could not read UI preferences\"}");
    }
    size_t off = json_append(json, cap, 0, "{\"favorites\":[");
    if (favorites[0]) {
        off = json_append(json, cap, off, "\"");
        for (const char *p = favorites; *p; p++) {
            off = *p == ',' ? json_append(json, cap, off, "\",\"") : json_append(json, cap, off, "%c", *p);
        }
        off = json_append(json, cap, off, "\"");
    }
    off = json_append(json, cap, off, "],\"diagnostics\":%s}", diagnostics ? "true" : "false");
    if (off >= cap) err = send_write_json(req, 500, "{\"ok\":false,\"error\":\"UI preferences truncated\"}");
    else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        err = httpd_resp_send(req, json, off);
    }
    heap_caps_free(buf);
    return err;
}

/* POST /ui_prefs, body "favorites=i37,bovp&diagnostics=1"; either field may
 * be omitted. The list goes in the body because it can exceed the 512-byte
 * URI limit. */
static esp_err_t ui_prefs_save_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    const size_t cap = UI_FAVS_MAX_LEN + 64;
    const size_t len = req->content_len;
    if (len == 0 || len >= cap) {
        return send_write_json(req, 400, "{\"ok\":false,\"error\":\"Missing or oversized preferences\"}");
    }
    char *body = heap_caps_malloc(cap + UI_FAVS_MAX_LEN + 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!body) return send_write_json(req, 500, "{\"ok\":false,\"error\":\"No memory\"}");
    char *favorites = body + cap;
    for (size_t got = 0; got < len; ) {
        int n = httpd_req_recv(req, body + got, len - got);
        if (n <= 0) {
            heap_caps_free(body);
            return ESP_FAIL; /* Close; the client reports the failed save. */
        }
        got += (size_t)n;
    }
    body[len] = '\0';
    char diag[4] = {0};
    /* The extra byte lets an over-long list fail validation, not truncate. */
    esp_err_t have_favs = httpd_query_key_value(body, "favorites", favorites, UI_FAVS_MAX_LEN + 2);
    esp_err_t have_diag = httpd_query_key_value(body, "diagnostics", diag, sizeof(diag));
    bool valid = strlen(body) == len &&
        (have_favs == ESP_OK || have_favs == ESP_ERR_NOT_FOUND) &&
        (have_diag == ESP_OK || have_diag == ESP_ERR_NOT_FOUND) &&
        (have_favs == ESP_OK || have_diag == ESP_OK) &&
        (have_favs != ESP_OK || ui_favorites_valid(favorites)) &&
        (have_diag != ESP_OK || strcmp(diag, "0") == 0 || strcmp(diag, "1") == 0);
    if (!valid) {
        heap_caps_free(body);
        return send_write_json(req, 400, "{\"ok\":false,\"error\":\"Invalid preferences\"}");
    }
    bool diagnostics = diag[0] == '1';
    esp_err_t err = settings_save_ui_prefs(have_favs == ESP_OK ? favorites : NULL,
                                           have_diag == ESP_OK ? &diagnostics : NULL);
    heap_caps_free(body);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UI preferences save failed: %s", esp_err_to_name(err));
        return send_write_json(req, 500, "{\"ok\":false,\"error\":\"Could not save UI preferences\"}");
    }
    return send_write_json(req, 200, "{\"ok\":true}");
}

static esp_err_t wifi_config_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    // POST /wifi_config?ssid=...&password=...&enabled=1
    // Sets STA client credentials (ssid/password) and enables STA mode.
    // If enabled=0 or ssid/password empty, the device falls back to AP
    // (AP_SSID/AP_PASSWORD). Channel/max_sta apply to the AP fallback.
    // Persist and restart: Wi-Fi must restart to apply new credentials.
    char ssid[128] = {0}, password[192] = {0};
    int channel = -1, max_sta = -1, enabled = -1;
    if (httpd_get_query_str(req, "ssid", ssid, sizeof(ssid))) {
        url_decode_inplace(ssid);
    }
    int open_net = 0;
    if (httpd_get_query_int(req, "open", &open_net) && open_net) {
        password[0] = '\0';
    } else if (httpd_get_query_str(req, "password", password, sizeof(password)) && password[0]) {
        url_decode_inplace(password);
    }
    if (httpd_get_query_int(req, "channel", &channel)) {
        app_state_take_lock();
        g_state->wifi_channel = channel;
        app_state_give_lock();
    }
    if (httpd_get_query_int(req, "max_sta", &max_sta)) {
        app_state_take_lock();
        g_state->wifi_max_sta = max_sta;
        app_state_give_lock();
    }
    if (httpd_get_query_int(req, "enabled", &enabled)) {
        app_state_take_lock();
        g_state->wifi_enabled = (enabled != 0);
        app_state_give_lock();
    }
    /* Apply SSID/password/enabled together under the lock, then save. */
    app_state_take_lock();
    if (ssid[0]) {
        strncpy(g_state->wifi_ssid, ssid, sizeof(g_state->wifi_ssid) - 1);
        g_state->wifi_ssid[sizeof(g_state->wifi_ssid) - 1] = '\0';
    }
    if (password[0]) {
        strncpy(g_state->wifi_password, password, sizeof(g_state->wifi_password) - 1);
        g_state->wifi_password[sizeof(g_state->wifi_password) - 1] = '\0';
    } else if (open_net) {
        g_state->wifi_password[0] = '\0';
    }
    if (!g_state->wifi_ssid[0]) g_state->wifi_enabled = false;
    app_state_give_lock();
    settings_save_wifi();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Wi-Fi configured, rebooting", 22);
    esp_restart();
    return ESP_OK;
}

/* POST /syslog_config?host=&port=&tag=&enabled=&level=&debug_enabled=
 * &device_enabled=&device_level= (PIN-protected,
 * like POST /wifi_config / POST /mqtt_config). Updates g_state, persists
 * via settings_save_syslog(), and refreshes the syslog worker. No reboot. */
static esp_err_t syslog_config_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    char host[128] = {0}, tag[64] = {0}, port_str[16] = {0}, level_str[16] = {0};
    bool have_host = httpd_get_query_str(req, "host", host, sizeof(host));
    if (have_host) url_decode_inplace(host);
    bool have_port = httpd_get_query_str(req, "port", port_str, sizeof(port_str));
    bool have_tag = httpd_get_query_str(req, "tag", tag, sizeof(tag));
    if (have_tag) url_decode_inplace(tag);
    int enabled = -1;
    if (httpd_get_query_int(req, "enabled", &enabled)) { }
    int level = -1;
    if (httpd_get_query_str(req, "level", level_str, sizeof(level_str))) level = (int)strtol(level_str, NULL, 10);
    int debug_enabled = -1, device_enabled = -1, device_level = -1;
    httpd_get_query_int(req, "debug_enabled", &debug_enabled);
    httpd_get_query_int(req, "device_enabled", &device_enabled);
    httpd_get_query_int(req, "device_level", &device_level);
    int port = -1;
    if (have_port) port = (int)strtol(port_str, NULL, 10);
    if (have_port && (port < 1 || port > 65535)) {
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "Invalid syslog port", 19);
    }
    app_state_take_lock();
    if (have_host && host[0]) {
        strncpy(g_state->syslog_host, host, sizeof(g_state->syslog_host) - 1);
        g_state->syslog_host[sizeof(g_state->syslog_host) - 1] = '\0';
    }
    if (have_port && port >= 0) g_state->syslog_port = port;
    if (have_tag && tag[0]) {
        strncpy(g_state->syslog_tag, tag, sizeof(g_state->syslog_tag) - 1);
        g_state->syslog_tag[sizeof(g_state->syslog_tag) - 1] = '\0';
    }
    if (enabled >= 0) g_state->syslog_enabled = (enabled != 0);
    if (level >= 0 && level <= 3) g_state->syslog_level = level;
    if (debug_enabled >= 0) g_state->syslog_debug_enabled = (debug_enabled != 0);
    if (device_enabled >= 0) g_state->syslog_device_enabled = (device_enabled != 0);
    if (device_level >= 1 && device_level <= 3) g_state->syslog_device_level = device_level;
    app_state_give_lock();
    settings_save_syslog();
    syslog_client_update_config();
    app_state_log("Syslog config updated");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Syslog configured", 15);
}

static esp_err_t syslog_status_handler(httpd_req_t *req)
{
    syslog_config_t cfg;
    syslog_client_get_config(&cfg);
    syslog_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    syslog_client_get_stats_ex(&stats);
    char host_json[128], tag_json[64], hostname_json[64];
    json_escape(host_json, sizeof(host_json), cfg.host);
    json_escape(tag_json, sizeof(tag_json), cfg.tag);
    json_escape(hostname_json, sizeof(hostname_json), stats.hostname);
    char buf[896];
    snprintf(buf, sizeof(buf),
        "{\"enabled\":%s,\"compile_enabled\":%s,\"host\":\"%s\",\"port\":%d,\"tag\":\"%s\",\"level\":%d,"
        "\"debug_enabled\":%s,\"device_enabled\":%s,\"device_level\":%d,"
        "\"hostname\":\"%s\","
        "\"sent\":%lu,\"dropped\":%lu,\"queued\":%lu,"
        "\"resolve_failed\":%lu,\"send_failed\":%lu,\"queue_drops\":%lu,"
        "\"dropped_not_started\":%lu,\"dropped_disabled\":%lu,\"dropped_queue_full\":%lu,"
        "\"dropped_no_work_buffers\":%lu,\"gated\":%lu,"
        "\"poll_failures\":%lu,\"wifi_disconnects\":%lu,\"mqtt_disconnects\":%lu}",
        cfg.enabled ? "true" : "false",
        SYSLOG_ENABLED ? "true" : "false",
        host_json, cfg.port, tag_json, cfg.level,
        cfg.debug_enabled ? "true" : "false",
        cfg.device_enabled ? "true" : "false", cfg.device_level,
        hostname_json,
        (uint32_t)stats.sent, (uint32_t)stats.dropped, (uint32_t)stats.queued,
        (uint32_t)stats.resolve_failed, (uint32_t)stats.send_failed, (uint32_t)stats.queue_drops,
        (uint32_t)stats.dropped_not_started, (uint32_t)stats.dropped_disabled, (uint32_t)stats.dropped_queue_full,
        (uint32_t)stats.dropped_no_work_buffers, (uint32_t)stats.gated,
        (uint32_t)stats.poll_failures, (uint32_t)stats.wifi_disconnects, (uint32_t)stats.mqtt_disconnects);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t mqtt_status_handler(httpd_req_t *req)
{
    char buf[2048];
    char host_json[140];
    char user_json[80];
    char growatt_json[140];
    char jk_topic_json[140];
    char jk_mac_json[40];
    char growatt_raw[64] = {0}, jk_raw[64] = {0}, device_id[32] = {0};
    bool default_growatt = false, default_jk = false, default_password = false;
    app_state_take_lock();
    json_escape(host_json, sizeof(host_json), g_state->mqtt_host);
    json_escape(user_json, sizeof(user_json), g_state->mqtt_user);
    json_escape(growatt_json, sizeof(growatt_json), g_state->mqtt_topic);
    json_escape(jk_topic_json, sizeof(jk_topic_json), g_state->jk_bms_topic);
    json_escape(jk_mac_json, sizeof(jk_mac_json), g_state->jk_bms.mac);
    strncpy(growatt_raw, g_state->mqtt_topic, sizeof(growatt_raw) - 1);
    strncpy(jk_raw, g_state->jk_bms_topic, sizeof(jk_raw) - 1);
    strncpy(device_id, g_state->device_id, sizeof(device_id) - 1);
    default_growatt = mqtt_prefix_is_bare_default(growatt_raw);
    default_jk = mqtt_prefix_is_bare_default(jk_raw);
    default_password = mqtt_password_is_default(g_state->mqtt_password);
    bool mqtt_enabled = g_state->mqtt_enabled;
    int mqtt_port = g_state->mqtt_client.port;
    bool jk_enabled = g_state->jk_bms.enabled;
    bool use_tls = g_state->mqtt_client.use_tls;
    app_state_give_lock();
    char suggested_growatt[64] = {0}, suggested_jk[64] = {0};
    mqtt_suggest_unique_prefix("growatt", device_id, suggested_growatt, sizeof(suggested_growatt));
    mqtt_suggest_unique_prefix("jk-bms", device_id, suggested_jk, sizeof(suggested_jk));
    char suggested_growatt_json[80] = {0}, suggested_jk_json[80] = {0};
    json_escape(suggested_growatt_json, sizeof(suggested_growatt_json), suggested_growatt);
    json_escape(suggested_jk_json, sizeof(suggested_jk_json), suggested_jk);
    /* Warnings are advisory only (bare defaults / default password); they do
     * not change the published topics, so .231/.232 keep working. */
    char warnings_json[128] = {0};
    if (default_growatt && default_jk) snprintf(warnings_json, sizeof(warnings_json), "\"bare_default_both\"");
    else if (default_growatt) snprintf(warnings_json, sizeof(warnings_json), "\"bare_default_growatt\"");
    else if (default_jk) snprintf(warnings_json, sizeof(warnings_json), "\"bare_default_jk\"");
    if (default_password) {
        if (warnings_json[0]) strncat(warnings_json, ",\"default_password\"", sizeof(warnings_json) - 1);
        else snprintf(warnings_json, sizeof(warnings_json), "\"default_password\"");
    }
    mqtt_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    mqtt_client_get_stats(&stats);
    snprintf(buf, sizeof(buf),
        "{\"enabled\":%s,\"connected\":%s,\"host\":\"%s\",\"port\":%d,\"user\":\"%s\","
        "\"growatt_topic\":\"%s\",\"jk_bms_topic\":\"%s\",\"jk_mac\":\"%s\",\"jk_enabled\":%s,"
        "\"use_tls\":%s,"
        "\"default_growatt_topic\":%s,\"default_jk_topic\":%s,"
        "\"both_default_topics\":%s,\"default_mqtt_password\":%s,"
        "\"suggested_growatt_topic\":\"%s\",\"suggested_jk_topic\":\"%s\","
        "\"warnings\":[%s],"
        "\"publish_attempts\":%lu,\"publish_success\":%lu,\"publish_failed\":%lu,"
        "\"publish_dropped_disconnected\":%lu,\"reconnect_attempts\":%lu,"
        "\"disconnects\":%lu,\"errors\":%lu,"
        "\"last_connect_ms\":%llu,\"last_disconnect_ms\":%llu,\"last_publish_ms\":%llu,\"next_retry_ms\":%llu,"
        "\"started\":%s,\"pending\":%s,"
        "\"ota_paused\":%s,\"last_ota_pause_ms\":%llu,\"last_ota_resume_ms\":%llu,"
        "\"publish_attempts_during_ota\":%lu}",
        mqtt_enabled ? "true" : "false",
        stats.connected ? "true" : "false",
        host_json, mqtt_port, user_json,
        growatt_json, jk_topic_json,
        jk_mac_json, jk_enabled ? "true" : "false",
        use_tls ? "true" : "false",
        default_growatt ? "true" : "false",
        default_jk ? "true" : "false",
        (default_growatt && default_jk) ? "true" : "false",
        default_password ? "true" : "false",
        suggested_growatt_json, suggested_jk_json,
        warnings_json,
        (unsigned long)stats.publish_attempts, (unsigned long)stats.publish_success,
        (unsigned long)stats.publish_failed, (unsigned long)stats.publish_dropped_disconnected,
        (unsigned long)stats.reconnect_attempts, (unsigned long)stats.disconnects,
        (unsigned long)stats.errors,
        (unsigned long long)stats.last_connect_ms, (unsigned long long)stats.last_disconnect_ms,
        (unsigned long long)stats.last_publish_ms, (unsigned long long)stats.next_retry_ms,
        stats.started ? "true" : "false", stats.pending ? "true" : "false",
        stats.ota_paused ? "true" : "false",
        (unsigned long long)stats.last_ota_pause_ms,
        (unsigned long long)stats.last_ota_resume_ms,
        (unsigned long)stats.publish_attempts_during_ota);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t mqtt_connect_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    mqtt_client_init(&g_state->mqtt_client);
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT started", 11);
}

static esp_err_t mqtt_disconnect_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    mqtt_client_stop(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT stopped", 11);
}

static esp_err_t controls_handler(httpd_req_t *req)
{
    char buf[2048];
    app_state_take_lock();
    size_t off = json_append(buf, sizeof(buf), 0, "{\"holding\":[");
    for (int i = 0; i < GROWATT_HOLDING_COUNT; i++) {
        off = json_append(buf, sizeof(buf), off, "%s%u", i ? "," : "", g_state->growatt.holding[i]);
    }
    off = json_append(buf, sizeof(buf), off,
        "],\"output_config\":%u,\"charge_config\":%u,\"max_charge_current\":%u,\"bulk_charge_volt\":%u,\"float_charge_volt\":%u,\"bat_low_to_uti\":%u,\"ac_charge_current\":%u,\"battery_type\":%u,\"com_address\":%u}",
        g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[34], g_state->growatt.holding[35], g_state->growatt.holding[36],
        g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39], g_state->growatt.holding[30]);
    app_state_give_lock();
    if (off >= sizeof(buf)) buf[sizeof(buf) - 1] = '\0';
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t reset_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Resetting...", 11);
    esp_restart();
    return ESP_OK;
}

static esp_err_t version_handler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    char version[sizeof(desc->version) + 1] = {0};
    if (desc) memcpy(version, desc->version, sizeof(desc->version));
    /* Keep this endpoint usable under heap pressure. Size the stack
     * buffer for all fields even at 6x JSON escaping expansion. */
    char buf[4096];
    size_t off = json_append(buf, sizeof(buf), 0, "{\"offset\":%u,\"size\":%u",
                             running ? (unsigned)running->address : 0u,
                             running ? (unsigned)running->size : 0u);
    off = diag_string(buf, sizeof(buf), off, "version", desc ? version : "unknown");
    off = diag_string(buf, sizeof(buf), off, "ui", ESPGROWATT_VERSION);
    off = diag_string(buf, sizeof(buf), off, "partition", running ? running->label : "unknown");
    off = append_boot_diag(buf, sizeof(buf), off, true);
    off = json_append(buf, sizeof(buf), off, "}");
    if (off >= sizeof(buf)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Version JSON truncated");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    if (!require_pin(req)) return ESP_OK;
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        ESP_LOGE(TAG, "No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", 15);
    }
    ESP_LOGI(TAG, "OTA upload to partition %s at 0x%x size %u",
             update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    syslog_client_info("OTA upload to partition %s at 0x%x size %u",
                       update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    /* Stop Modbus polling / UART activity while flash is being written.
     * poll_once() refuses to run when s_polling_enabled is false. */
    polling_pause();
    /* 1.3.0-rc9: pause MQTT + JK-BMS BLE while flash is written. MQTT was
     * previously left running (polling_task called mqtt_client_service()
     * every 100 ms even when polling was paused), competing for heap / log
     * mutex / app_state_lock and starving the watchdog before
     * esp_ota_mark_app_valid_cancel_rollback(). */
    mqtt_client_pause_polling();
    jk_bms_ble_pause_ota();
    syslog_client_pause(true);
    /* Run esp_ota_begin() from the internal-DRAM ota_finalize task, not
     * from this httpd task: with rollback enabled, esp_ota_begin() ->
     * esp_mmu_map() -> esp_cache_freeze_caches_disable_interrupts()
     * asserts a DRAM stack pointer (see ota_finalize.h). Keep
     * polling_pause() / syslog_client_pause(true) before the begin call.
     * esp_ota_write() still runs on the httpd task below. */
    esp_err_t begin_err = ota_finalize_begin_ota(update_partition, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "ota_finalize_begin_ota failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        polling_resume();
        mqtt_client_resume_polling();
        jk_bms_ble_resume_ota();
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA begin failed", 15);
    }
    ESP_LOGI(TAG, "ota_finalize_begin_ota OK, handle=%d", (int)handle);
    syslog_client_info("ota_finalize_begin_ota OK, handle=%d", (int)handle);
    static char buf[4096];
    size_t received = 0;
    size_t expected = req->content_len;
    if (expected == 0) {
        esp_ota_abort(handle);
        polling_resume();
        mqtt_client_resume_polling();
        jk_bms_ble_resume_ota();
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "OTA needs Content-Length", 24);
    }
    /* Allow a slow AP upload to pause for 120 s between chunks without
     * extending socket timeouts for other requests or counting flash time. */
    const uint64_t ota_idle_ms = 120000;
    uint64_t wait_started_ms = app_now_ms();
    while (received < expected) {
        int ret = httpd_req_recv(req, buf, sizeof(buf));
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
            if (app_now_ms() - wait_started_ms < ota_idle_ms) continue;
            ESP_LOGE(TAG, "OTA receive timed out after %u/%u bytes", (uint32_t)received, (uint32_t)expected);
            esp_ota_abort(handle);
            polling_resume();
            mqtt_client_resume_polling();
            jk_bms_ble_resume_ota();
            syslog_client_pause(false);
            httpd_resp_send_err(req, HTTPD_408_REQ_TIMEOUT, "OTA receive timed out");
            return ESP_FAIL; /* Close instead of draining the stalled body. */
        }
        if (ret <= 0) {
            ESP_LOGE(TAG, "OTA receive ended early at %u/%u bytes", (uint32_t)received, (uint32_t)expected);
            esp_ota_abort(handle);
            polling_resume();
            mqtt_client_resume_polling();
            jk_bms_ble_resume_ota();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA incomplete", 14);
        }
        if (received + (size_t)ret > expected) {
            ESP_LOGE(TAG, "OTA body longer than Content-Length");
            esp_ota_abort(handle);
            polling_resume();
            mqtt_client_resume_polling();
            jk_bms_ble_resume_ota();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA length mismatch", 19);
        }
        received += (size_t)ret;
        ESP_LOGI(TAG, "OTA received %u/%u bytes", (uint32_t)received, (uint32_t)expected);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            polling_resume();
            mqtt_client_resume_polling();
            jk_bms_ble_resume_ota();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", 15);
        }
        wait_started_ms = app_now_ms();
    }
    /* The receive loop exits only when received == expected (or returns
     * early on timeout / early EOF / length mismatch / write failure),
     * so a separate received != expected check here would be dead code. */
    /* Run esp_ota_end() / esp_ota_set_boot_partition() from the
     * internal-DRAM finalizer task (ota_finalize.c), not from this httpd
     * task: esp_image_verify() -> esp_mmu_map() ->
     * esp_cache_freeze_caches_disable_interrupts() asserts a DRAM stack
     * pointer and crashes the httpd task (see ota_finalize.h). The handle
     * is freed by esp_ota_end() on success or failure, or aborted by the
     * finalizer on a 30 s wait timeout, so do not esp_ota_abort() here.
     * polling_pause() / syslog_client_pause(true) stay in force for the
     * whole finalize. */
    esp_err_t finalize_err = ota_finalize_begin(handle, update_partition);
    if (finalize_err != ESP_OK) {
        ESP_LOGE(TAG, "OTA finalize failed: %d (%s), received %u", (int)finalize_err, esp_err_to_name(finalize_err), (uint32_t)received);
        polling_resume();
        mqtt_client_resume_polling();
        jk_bms_ble_resume_ota();
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
    }
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, restarting", (uint32_t)received);
    syslog_client_info("OTA end OK, total %u bytes, restarting", (uint32_t)received);
    /* Success path: do NOT resume MQTT/JK-BMS before esp_restart() — the
     * device reboots and mqtt_client_service() / jk_bms_ble_task() restart
     * from boot state. Log the pause ending (1.3.0-rc9). */
    ESP_LOGI(TAG, "OTA success: MQTT/JK-BMS pause ending on reboot (paused=%d)", (int)mqtt_client_is_ota_paused());
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "OTA OK, rebooting", 13);
    esp_restart();
    return ESP_OK;
}

static httpd_handle_t s_server = NULL;

void web_ui_register_handlers(void)
{
    httpd_uri_t app_css = { .uri = "/app.css", .method = HTTP_GET, .handler = app_css_handler };
    httpd_register_uri_handler(s_server, &app_css);
    httpd_uri_t app_js = { .uri = "/app.js", .method = HTTP_GET, .handler = app_js_handler };
    httpd_register_uri_handler(s_server, &app_js);
    httpd_uri_t i18n_js = { .uri = "/i18n.js", .method = HTTP_GET, .handler = i18n_js_handler };
    httpd_register_uri_handler(s_server, &i18n_js);
    httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = root_handler };
    httpd_uri_t metrics_page = { .uri = "/metrics", .method = HTTP_GET, .handler = metrics_page_handler };
    httpd_register_uri_handler(s_server, &metrics_page);

    httpd_uri_t registers_redirect = { .uri = "/registers", .method = HTTP_GET, .handler = redirect_handler, .user_ctx = "/diagnostics#registers" };
    httpd_register_uri_handler(s_server, &registers_redirect);

    httpd_uri_t controls_redirect = { .uri = "/controls", .method = HTTP_GET, .handler = redirect_handler, .user_ctx = "/settings#inverter" };
    httpd_register_uri_handler(s_server, &controls_redirect);

    httpd_uri_t mqtt_redirect = { .uri = "/mqtt", .method = HTTP_GET, .handler = redirect_handler, .user_ctx = "/settings#general" };
    httpd_register_uri_handler(s_server, &mqtt_redirect);

    httpd_uri_t settings_page = { .uri = "/settings", .method = HTTP_GET, .handler = settings_page_handler };
    httpd_register_uri_handler(s_server, &settings_page);
    httpd_uri_t wifi_redirect = { .uri = "/wifi", .method = HTTP_GET, .handler = redirect_handler, .user_ctx = "/settings#general" };
    httpd_register_uri_handler(s_server, &wifi_redirect);

    httpd_uri_t jk_bms_redirect = { .uri = "/jk-bms", .method = HTTP_GET, .handler = redirect_handler, .user_ctx = "/settings#bms" };
    httpd_register_uri_handler(s_server, &jk_bms_redirect);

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

    httpd_uri_t device_id = { .uri = "/device_id", .method = HTTP_POST, .handler = device_id_handler };
    httpd_register_uri_handler(s_server, &device_id);

    httpd_uri_t ui_prefs = { .uri = "/ui_prefs", .method = HTTP_GET, .handler = ui_prefs_handler };
    httpd_register_uri_handler(s_server, &ui_prefs);

    httpd_uri_t ui_prefs_save = { .uri = "/ui_prefs", .method = HTTP_POST, .handler = ui_prefs_save_handler };
    httpd_register_uri_handler(s_server, &ui_prefs_save);

    httpd_uri_t syslog_config = { .uri = "/syslog_config", .method = HTTP_POST, .handler = syslog_config_handler };
    httpd_register_uri_handler(s_server, &syslog_config);
    httpd_uri_t syslog_status = { .uri = "/syslog_status", .method = HTTP_GET, .handler = syslog_status_handler };
    httpd_register_uri_handler(s_server, &syslog_status);
    httpd_uri_t mqtt_status = { .uri = "/mqtt_status", .method = HTTP_GET, .handler = mqtt_status_handler };
    httpd_register_uri_handler(s_server, &mqtt_status);

    httpd_uri_t wifi_status = { .uri = "/wifi_status", .method = HTTP_GET, .handler = wifi_status_handler };
    httpd_register_uri_handler(s_server, &wifi_status);

    httpd_uri_t wifi_scan_start = { .uri = "/wifi_scan_start", .method = HTTP_POST, .handler = wifi_scan_start_handler };
    httpd_register_uri_handler(s_server, &wifi_scan_start);

    httpd_uri_t wifi_scan = { .uri = "/wifi_scan", .method = HTTP_GET, .handler = wifi_scan_handler };
    httpd_register_uri_handler(s_server, &wifi_scan);

    httpd_uri_t poll_interval = { .uri = "/poll_interval", .method = HTTP_POST, .handler = poll_interval_handler };
    httpd_register_uri_handler(s_server, &poll_interval);

    httpd_uri_t jk_settings = { .uri = "/jk_settings", .method = HTTP_POST, .handler = jk_settings_handler };
    httpd_register_uri_handler(s_server, &jk_settings);

    httpd_uri_t jk_info = { .uri = "/jk_info", .method = HTTP_POST, .handler = jk_info_handler };
    httpd_register_uri_handler(s_server, &jk_info);

    httpd_uri_t jk_config = { .uri = "/jk_bms_config", .method = HTTP_POST, .handler = jk_config_handler };
    httpd_register_uri_handler(s_server, &jk_config);

    httpd_uri_t jk_connect = { .uri = "/jk_bms_connect", .method = HTTP_POST, .handler = jk_bms_connect_handler };
    httpd_uri_t jk_disconnect = { .uri = "/jk_bms_disconnect", .method = HTTP_POST, .handler = jk_bms_disconnect_handler };
    httpd_register_uri_handler(s_server, &jk_disconnect);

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
    httpd_uri_t pin_status = { .uri = "/pin_status", .method = HTTP_GET, .handler = pin_status_handler };
    httpd_register_uri_handler(s_server, &pin_status);
    httpd_uri_t pin = { .uri = "/pin", .method = HTTP_POST, .handler = pin_handler };
    httpd_register_uri_handler(s_server, &pin);
    esp_err_t stop_err = httpd_register_uri_handler(s_server, &poll_stop);
    if (stop_err != ESP_OK) ESP_LOGE(TAG, "/poll_stop register failed: %d (%s)", (int)stop_err, esp_err_to_name(stop_err));

    httpd_uri_t wildcard = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = redirect_handler,
        .user_ctx = "/",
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
    /* Keep HTTPD_DEFAULT_CONFIG's internal stack for NVS and OTA writes.
     * OTA begin/end still run on the dedicated finalizer stack. */
    config.stack_size = 24 * 1024;
    config.max_uri_handlers = 59; /* 53 registered: pages, redirects, JSON, assets, writes, UI prefs, wildcard */
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    /* 10 client sessions + 3 httpd internal sockets = 13, within
     * CONFIG_LWIP_MAX_SOCKETS=20, leaving 7 sockets for MQTT, syslog UDP,
     * TCP debug listen+client, and SNTP/DNS. Two dashboards (keep-alive
     * fetch) plus curl/OTA fit without saturating the default 7.
     * lru_purge_enable keeps the listen fd in select when sessions are
     * full so a new client can proceed by closing the LRU idle session
     * instead of sitting in the backlog until RST. */
    config.max_open_sockets = 10;
    config.lru_purge_enable = true;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }
    web_ui_register_handlers();
    ESP_LOGI(TAG, "HTTP server started on port %d", WEB_PORT);
    syslog_client_info("HTTP server started on port %d", WEB_PORT);
}
