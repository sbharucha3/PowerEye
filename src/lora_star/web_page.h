#pragma once

// Self-contained, mobile-first dashboard served directly by the ESP32 hub.
// All readings and history come from the hub APIs; this page has no demo data.
const char INDEX_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#111514">
<title>PowerEye · Hub</title>
<style>
:root{color-scheme:dark;--bg:#111514;--sidebar:#151918;--surface:#1a1f1e;--surface2:#202624;--surface3:#272d2b;--line:#303735;--line2:#414946;--muted:#8e9793;--text:#edf0ef;--green:#55b985;--greenbg:#173326;--amber:#e7ad48;--amberbg:#3b2c16;--red:#ed6b64;--redbg:#3c211f;--gray:#8b9490}
*{box-sizing:border-box}body{margin:0;min-width:320px;min-height:100vh;background:var(--bg);color:var(--text);font:14px/1.45 Inter,ui-sans-serif,system-ui,-apple-system,"Segoe UI",sans-serif}button,input,select{font:inherit}button{color:inherit;cursor:pointer;-webkit-tap-highlight-color:transparent}.app{min-height:100vh}.sidebar{position:fixed;inset:0 auto 0 0;width:196px;padding:23px 14px 16px;background:var(--sidebar);border-right:1px solid var(--line);display:flex;flex-direction:column;z-index:10}.brand{display:flex;align-items:center;gap:10px;padding:0 8px 28px;font-size:18px;font-weight:760;letter-spacing:-.4px}.brandmark,.mobilemark{width:31px;height:31px;display:grid;place-items:center;background:var(--surface3);border:1px solid var(--line2);border-radius:9px;font-size:19px}.sidenav{display:grid;gap:5px}.sidenav button,.bottomnav button{height:44px;padding:0 12px;border:0;border-radius:8px;color:var(--muted);background:transparent;text-align:left;font-size:13px;font-weight:650}.sidenav button.active,.sidenav button:hover{background:var(--surface3);color:var(--text)}.siteinfo{margin-top:auto;padding:16px 9px;border-top:1px solid var(--line);color:var(--muted);display:grid;gap:10px;font-size:11px}.eyebrow{color:#78817e;font-size:9px;line-height:1;font-weight:800;letter-spacing:1.25px}.dot{display:inline-block;width:7px;height:7px;border-radius:50%;background:var(--gray);margin-right:7px}.dot.good{background:var(--green)}.dot.warn{background:var(--amber)}.dot.bad{background:var(--red)}
.workspace{width:calc(100% - 196px);margin-left:196px;min-width:0}.topbar{height:68px;position:sticky;top:0;z-index:8;padding:0 26px;background:rgba(17,21,20,.96);border-bottom:1px solid var(--line);display:flex;align-items:center;justify-content:space-between;gap:12px}.hubtitle{display:flex;align-items:center;gap:10px}.hubtitle small,.hubtitle strong{display:block}.hubtitle small{color:var(--muted);font-size:8px;letter-spacing:1.1px;font-weight:800}.hubtitle strong{font-size:13px}.topactions{display:flex;align-items:center;gap:9px}.connection{padding:7px 11px;border:1px solid var(--line);border-radius:18px;color:#b9c0bd;font-size:10px;white-space:nowrap}.button{min-height:38px;padding:0 13px;border:1px solid var(--line2);border-radius:7px;background:var(--surface2);font-size:11px;font-weight:750}.button:hover{background:var(--surface3)}.button.primary{background:#e5e9e7;color:#171b1a;border-color:#e5e9e7}.button.danger{color:#ffaaa4;border-color:#59302d}.mobilemark{display:none}
.page{max-width:1500px;margin:0 auto;padding:22px 26px 26px}.heading{min-height:54px;margin-bottom:17px;display:flex;align-items:flex-start;justify-content:space-between;gap:12px}.heading .eyebrow{margin-bottom:7px}.title{font-size:23px;font-weight:720;letter-spacing:-.65px;line-height:1.05}.subtitle{margin:5px 0 0;color:var(--muted);font-size:11px}.updated{align-self:center;color:var(--muted);font-size:10px;white-space:nowrap}
.summary{min-height:77px;margin-bottom:14px;padding:13px 18px;border:1px solid var(--line);background:var(--surface);border-radius:10px;display:flex;align-items:center}.stats{flex:1;display:grid;grid-template-columns:repeat(3,1fr)}.stats>div{min-height:42px;padding-left:22px;border-left:1px solid var(--line);display:grid;align-content:center;gap:3px}.stats>div:first-child{border:0;padding-left:0}.stats span{color:var(--muted);font-size:8px;font-weight:800;letter-spacing:.8px}.stats b{font-size:18px}.stats small{color:var(--muted);font-size:10px}
.panel{background:var(--surface);border:1px solid var(--line);border-radius:10px;overflow:hidden}.panelbar{min-height:53px;padding:0 15px;border-bottom:1px solid var(--line);display:flex;align-items:center;justify-content:space-between;gap:10px}.panelbar strong{font-size:11px}.panelbar small{display:block;color:var(--muted);font-size:9px}.panelbody{padding:15px}.mapgrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,290px),1fr));gap:12px}.node{padding:15px;background:var(--surface2);border:1px solid var(--line);border-radius:9px;min-width:0}.nodehead{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-bottom:18px}.nodetitle{display:flex;align-items:center;gap:9px;min-width:0}.nodeglyph{width:34px;height:34px;display:grid;place-items:center;border-radius:9px;background:var(--surface3);font-size:17px}.nodetitle strong{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:13px}.nodetitle small{display:block;color:var(--muted);font-size:10px}.badge{display:inline-flex;align-items:center;gap:5px;padding:4px 8px;border-radius:20px;font-size:9px;font-weight:750;white-space:nowrap}.badge.good{color:var(--green);background:var(--greenbg)}.badge.warn{color:var(--amber);background:var(--amberbg)}.badge.bad{color:var(--red);background:var(--redbg)}.badge.muted{color:#adb5b1;background:var(--surface3)}.readouts{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}.readout span{display:block;color:var(--muted);font-size:10px}.readout b{font-size:22px;letter-spacing:-.5px;font-weight:650}.readout small{color:var(--muted);font-size:10px}.nodefoot{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px;margin-top:16px;padding-top:12px;border-top:1px solid var(--line)}.metric span{display:block;color:var(--muted);font-size:9px}.metric b{font-size:11px;font-weight:650}.nodeactions{display:flex;justify-content:flex-end;align-items:center;margin-top:12px}.empty{min-height:195px;display:grid;place-items:center;text-align:center;padding:24px;color:var(--muted)}.empty strong{display:block;color:var(--text);font-size:14px;margin-bottom:6px}.empty .button{margin-top:14px}
.alertpanel{margin-top:14px}.alertlist{display:grid}.alertrow{display:flex;align-items:center;gap:9px;padding:10px 15px;border-bottom:1px solid var(--line);font-size:11px}.alertrow:last-child{border:0}.alertrow time{margin-left:auto;color:var(--muted);font-size:9px;white-space:nowrap}.alertrow .alerttext{min-width:0}
.formgrid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:14px}.subpanel{padding:16px;background:var(--surface);border:1px solid var(--line);border-radius:10px}.subpanel h2{margin:0 0 5px;font-size:14px}.subpanel>p{margin:0 0 15px;color:var(--muted);font-size:11px}.detected,.registered{display:grid;gap:9px}.device-row{display:flex;align-items:center;gap:10px;padding:11px;border:1px solid var(--line);border-radius:8px;background:var(--surface2)}.device-row .rowtitle{flex:1;min-width:0}.device-row strong,.device-row small{display:block}.device-row strong{font-size:12px}.device-row small{color:var(--muted);font-size:10px}.device-row input{width:100%;margin-top:7px;padding:8px 9px;background:var(--bg);border:1px solid var(--line2);border-radius:6px;color:var(--text)}.smallbutton{padding:7px 10px;min-height:32px;font-size:10px}.hint{padding:10px 11px;border-radius:7px;background:var(--surface2);color:var(--muted);font-size:10px;line-height:1.55}.sectiontitle{margin:0 0 10px;font-size:11px;font-weight:750}
.historygrid{display:grid;grid-template-columns:minmax(0,1fr);gap:14px}.filters{display:flex;gap:7px;flex-wrap:wrap}.filters select{min-height:33px;padding:0 9px;background:var(--surface2);border:1px solid var(--line2);border-radius:6px;color:var(--text);font-size:10px}.chartwrap{padding:14px 14px 8px}.chart{display:block;width:100%;height:310px;touch-action:pan-y}.legend{display:flex;flex-wrap:wrap;gap:8px 14px;padding:0 15px 14px}.legend span{display:inline-flex;align-items:center;gap:6px;color:var(--muted);font-size:10px}.legend i{width:9px;height:9px;border-radius:50%}.charttip{min-height:28px;padding:0 15px 12px;color:var(--muted);font-size:10px}.bottomnav{display:none}.hidden{display:none!important}.toast{position:fixed;right:18px;bottom:18px;z-index:30;max-width:min(360px,calc(100vw - 36px));padding:12px 15px;background:var(--surface3);border:1px solid var(--line2);border-radius:9px;box-shadow:0 8px 30px #0008;font-size:12px}
.tree{display:grid;gap:12px}.tree-node{min-width:0}.tree-children{display:grid;gap:10px;margin:10px 0 0 22px;padding-left:14px;border-left:1px solid var(--line2)}.node.issue{border-color:var(--red);background:var(--redbg)}.formfields{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:7px;margin-top:8px}.formfields label{display:grid;gap:4px;color:var(--muted);font-size:9px}.formfields input,.formfields select{width:100%;min-height:32px;padding:5px 7px;background:var(--bg);border:1px solid var(--line2);border-radius:6px;color:var(--text);font-size:10px}.device-row{flex-wrap:wrap;align-items:flex-start}.device-row .rowtitle{flex:1 1 100%;min-width:0}.alertdetail{padding:15px;background:var(--surface2);border:1px solid var(--line);border-radius:8px}.alertdetail h3{margin:0 0 8px;font-size:14px}.alertdetail p{margin:5px 0;color:var(--muted);font-size:11px}.notice{cursor:pointer}.archive-tools{display:flex;align-items:center;gap:8px;flex-wrap:wrap}.archive-tools select{min-height:33px;padding:0 9px;background:var(--surface2);border:1px solid var(--line2);border-radius:6px;color:var(--text);font-size:10px}
.editable-title{padding:5px 0;border:0;background:transparent;text-align:left;font-size:16px;font-weight:750;letter-spacing:-.3px}.editable-title:focus-visible{outline:2px solid var(--green);outline-offset:4px;border-radius:3px}.map-controls{display:flex;align-items:center;justify-content:flex-end;gap:12px;flex-wrap:wrap}.map-legend{display:flex;align-items:center;gap:12px;color:var(--muted);font-size:10px}.map-legend span{display:inline-flex;align-items:center;gap:5px;white-space:nowrap}.legend-shape{width:10px;height:10px;border:1px solid var(--muted);display:inline-block}.legend-shape.source{transform:rotate(45deg);border-radius:2px}.legend-shape.load{border-radius:50%}.map-toggle{display:flex;padding:3px;border:1px solid var(--line);border-radius:8px}.map-toggle button{min-height:30px;padding:0 11px;border:0;border-radius:5px;background:transparent;color:var(--muted);font-size:10px;font-weight:700}.map-toggle button.active{background:var(--surface3);color:var(--text)}.network-scroll{overflow:auto;overscroll-behavior-x:contain}.topology-forest{display:flex;justify-content:center;align-items:flex-start;gap:38px;min-width:max-content;padding:12px 8px 18px}.network-branch{position:relative;display:flex;flex:0 0 auto;flex-direction:column;align-items:center}.network-button{width:150px;min-height:112px;padding:0 5px;border:0;background:transparent;display:flex;flex-direction:column;align-items:center;gap:5px}.network-shape{position:relative;width:56px;height:56px;border:2px solid var(--gray);border-radius:50%;background:#151a18;display:grid;place-items:center;transition:border-color .15s,box-shadow .15s}.network-shape.source{border-radius:15px;transform:rotate(45deg)}.network-symbol{font-size:22px;line-height:1}.network-shape.source .network-symbol{transform:rotate(-45deg)}.network-status{position:absolute;right:-5px;bottom:-4px;width:20px;height:20px;border:2px solid var(--surface);border-radius:50%;background:var(--gray);color:#111514;display:grid;place-items:center;font-size:11px;font-weight:900}.network-button.good .network-shape{border-color:var(--green)}.network-button.good .network-status{background:var(--green)}.network-button.warn .network-shape{border-color:var(--amber)}.network-button.warn .network-status{background:var(--amber)}.network-button.bad .network-shape{border-color:var(--red)}.network-button.bad .network-status{background:var(--red)}.network-button.offline .network-shape,.network-button.no-signal .network-shape{border-style:dashed}.network-button.selected .network-shape{box-shadow:0 0 0 3px #55b98530}.network-button strong{max-width:145px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:11px}.network-button small{color:var(--muted);font-size:9px}.topology-children{position:relative;display:flex;justify-content:center;gap:24px;padding-top:24px}.topology-children:before{content:"";position:absolute;top:0;left:75px;right:75px;border-top:1px solid var(--line2)}.topology-children>.network-branch:before{content:"";position:absolute;top:0;left:50%;height:24px;border-left:1px solid var(--line2)}.network-link{width:1px;height:24px;background:var(--line2)}.topology-forest.simple .network-button small{display:none}.selected-panel{margin-top:14px}.selected-heading{display:flex;justify-content:space-between;align-items:flex-start;gap:12px}.selected-heading h2{margin:4px 0 0;font-size:20px;letter-spacing:-.4px}.selected-state{display:flex;align-items:center;justify-content:space-between;gap:10px;margin:14px 0;padding:11px 0;border-top:1px solid var(--line);border-bottom:1px solid var(--line);color:var(--muted);font-size:10px}.measurement-grid{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));border:1px solid var(--line);border-radius:8px;overflow:hidden}.measurement{min-width:0;padding:13px;border-right:1px solid var(--line);border-bottom:1px solid var(--line)}.measurement:nth-child(4n){border-right:0}.measurement:nth-last-child(-n+4){border-bottom:0}.measurement span,.detail-item span{display:block;color:var(--muted);font-size:10px}.measurement b{display:block;margin-top:4px;font-size:18px;overflow-wrap:anywhere}.selected-actions{display:flex;justify-content:flex-end;gap:8px;margin-top:12px}.detail-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:0 14px;margin-top:14px;border-top:1px solid var(--line)}.detail-item{padding:10px 2px;border-bottom:1px solid var(--line)}.detail-item b{display:block;margin-top:3px;font-size:11px}.node-editor{margin-top:13px;padding:13px;border:1px solid var(--line);border-radius:8px;background:var(--surface2)}.node-editor h3{margin:0 0 9px;font-size:13px}.node-editor-actions{display:flex;justify-content:flex-end;gap:8px;margin-top:12px}
@media(max-width:900px){.sidebar{display:none}.workspace{width:100%;margin-left:0}.topbar{height:60px;padding:0 15px}.mobilemark{display:grid;width:29px;height:29px}.page{padding:18px 15px 90px}.bottomnav{position:fixed;inset:auto 0 0;z-index:12;display:grid;grid-template-columns:repeat(4,1fr);padding:7px 8px calc(7px + env(safe-area-inset-bottom));background:rgba(21,25,24,.97);border-top:1px solid var(--line)}.bottomnav button{text-align:center;height:45px;padding:4px;font-size:10px}.bottomnav button.active{color:var(--text);background:var(--surface3)}.topactions{gap:6px}.connection{padding:6px 8px;font-size:9px}.topactions .button{min-height:34px;padding:0 9px;font-size:10px}.formgrid{grid-template-columns:1fr}}
@media(max-width:520px){.topbar{padding:0 11px}.editable-title{font-size:14px}.page{padding:15px 11px 82px}.title{font-size:21px}.summary{padding:11px}.stats>div{padding-left:10px}.stats b{font-size:15px}.stats span{font-size:7px}.updated{font-size:9px}.map-controls{justify-content:flex-start}.map-legend{gap:8px;font-size:9px}.topology-forest{justify-content:flex-start;gap:20px}.measurement-grid{grid-template-columns:repeat(2,minmax(0,1fr))}.measurement:nth-child(2n){border-right:0}.measurement:nth-child(4n){border-right:0}.measurement:nth-last-child(-n+4){border-bottom:1px solid var(--line)}.measurement:nth-last-child(-n+2){border-bottom:0}.selected-heading h2{font-size:18px}.chart{height:260px}}
</style><style>
.alert-violations{margin-top:14px;padding:11px 12px;border:1px solid #6a3431;border-radius:8px;background:var(--redbg);color:#ffd2cf;font-size:11px}.alert-violations strong{display:block;margin-bottom:5px}.alert-violations p{margin:4px 0}.alert-overlay{position:fixed;inset:0;z-index:40;display:grid;place-items:center;padding:20px;background:#000a}.alert-dialog{width:min(440px,100%);padding:21px;background:var(--surface);border:1px solid var(--red);border-radius:12px;box-shadow:0 16px 48px #0009}.alert-dialog h2{margin:7px 0 10px;font-size:18px}.alert-dialog p{margin:0;color:var(--text);font-size:13px;line-height:1.55}.alert-dialog-actions{display:flex;justify-content:flex-end;margin-top:18px}.alert-dialog-close{float:right;min-width:34px;min-height:34px;border:1px solid var(--line2);border-radius:7px;background:var(--surface2);font-size:18px}
</style></head>
<body><div class="app">
<aside class="sidebar"><div class="brand"><span class="brandmark">ϟ</span>PowerEye</div><nav class="sidenav"><button id="nav-home" class="active" onclick="showPage('home')">⌂ &nbsp;Home</button><button id="nav-add" onclick="showPage('add')">＋ &nbsp;Add Device</button><button id="nav-alerts" onclick="showPage('alerts')">! &nbsp;Alerts</button><button id="nav-history" onclick="showPage('history')">◷ &nbsp;History</button></nav><div class="siteinfo"><div class="eyebrow">LIVE HUB</div><div><i class="dot" id="side-dot"></i><span id="side-state">Connecting</span></div><div>ESP32 · LoRa</div></div></aside>
<main class="workspace"><header class="topbar"><div class="hubtitle"><strong id="system-title" class="editable-title" role="button" tabindex="0" title="Double-click to edit the system title">PowerEye</strong></div><div class="topactions"><button class="button primary" onclick="showPage('add')">＋ Add Device</button></div></header>
<section id="page-home" class="page">
<div class="heading"><div class="title">Power Map</div><div class="updated" id="last-update">Waiting for hub…</div></div>
<div class="summary"><div class="stats"><div><span>NODES ONLINE</span><b id="online-count">0 <small>/ 0</small></b></div><div><span>ACTIVE ISSUES</span><b id="alert-count">0</b></div><div><span>TOTAL MEASURED POWER</span><b id="total-power">— <small>W</small></b></div></div></div>
<section class="panel"><div class="panelbar"><div><strong>Live network</strong></div><div class="map-controls"><div class="map-legend"><span><i class="legend-shape source"></i>Source</span><span><i class="legend-shape load"></i>Load</span><span><i class="dot"></i>No data</span></div><div class="map-toggle"><button id="map-full" class="active" onclick="setMapMode('full')">Full</button><button id="map-simple" onclick="setMapMode('simple')">Simple</button></div></div></div><div class="panelbody network-scroll"><div id="map" class="topology-forest"></div></div></section>
<section id="selected-node-panel" class="panel selected-panel hidden"></section>
</section>
<section id="page-add" class="page hidden">
<div class="heading"><div><div class="eyebrow">DEVICE SETUP</div><div class="title">Add Device</div><p class="subtitle">Register a node the hub has actually discovered. Registration and names are saved on the hub and shared with connected phones.</p></div><button class="button" onclick="showPage('home')">Close</button></div>
<div class="formgrid"><section class="subpanel"><h2>Discovered nodes</h2><p>Power on and configure a node with a unique ID. The hub probes unregistered IDs automatically.</p><div id="discovered" class="detected"></div><div class="hint" style="margin-top:12px">Only nodes that have replied to the hub can be registered. A node not listed yet may need a minute to be discovered; check that its ID, network settings, and radio configuration match the hub.</div></section>
<section class="subpanel"><h2>On the Power Map</h2><p>Registered nodes remain on the map when temporarily offline. Remove them here to hide them.</p><div id="registered" class="registered"></div></section></div>
</section>
<section id="page-alerts" class="page hidden">
<div class="heading"><div><div class="eyebrow">BOUNDARIES & EVENTS</div><div class="title">Alerts</div><p class="subtitle">Local to this browser. Alerts are recorded while this page is open.</p></div><button id="notify-button-alerts" class="button" onclick="enableNotifications()">Enable browser notices</button></div>
<div class="formgrid"><section class="subpanel"><h2>Alert history</h2><p>Open an alert for its readings and configured limits. Delete alerts from this device.</p><div id="alert-history" class="registered"></div></section><section class="subpanel"><h2>Alert details</h2><div id="alert-detail" class="hint">Select an alert to see its measurements, target, tolerance, and time.</div></section></div>
</section>
<section id="page-history" class="page hidden">
<div class="heading"><div><div class="eyebrow">MEASUREMENTS</div><div class="title">History</div><p class="subtitle">Samples archived in this phone's browser while the page is open.</p></div></div>
<div class="historygrid"><section class="panel"><div class="panelbar"><div><strong>Node readings</strong><small id="history-caption">Opening phone archive…</small></div><div class="filters"><select id="metric" aria-label="Metric"><option value="w">Power (W)</option><option value="v">Voltage (V)</option><option value="a">Current (A)</option><option value="t">Board temperature (°C)</option></select><select id="range" aria-label="Time range"><option value="1440" selected>Last 24 hours</option><option value="all">All time</option></select></div></div><div class="chartwrap"><canvas id="chart" class="chart"></canvas></div><div id="chart-legend" class="legend"></div><div id="chart-tip" class="charttip">Select a point or drag across the chart to inspect values.</div></section>
<section class="panel"><div class="panelbar"><div><strong>Export history</strong><small>Download the selected phone-side archive range.</small></div></div><div class="panelbody"><div class="archive-tools"><select id="export-range" aria-label="Export range"><option value="1440">Last 24 hours</option><option value="all">All time</option></select><button id="export-button" class="button" onclick="exportArchive()">Download CSV</button></div><div id="archive-status" class="hint" style="margin-top:13px">Opening local archive…</div><p class="hint" style="margin-top:10px">This archive belongs to this browser. Keep the page open periodically to collect data; hub catch-up is limited to its in-memory history and data is lost from the hub on reboot.</p></div></section></div>
</section></main>
<nav class="bottomnav"><button id="mnav-home" class="active" onclick="showPage('home')">⌂<br>Home</button><button id="mnav-add" onclick="showPage('add')">＋<br>Add</button><button id="mnav-alerts" onclick="showPage('alerts')">!<br>Alerts</button><button id="mnav-history" onclick="showPage('history')">◷<br>History</button></nav>
<div id="toast" class="toast hidden" role="status"></div>
<div id="alert-popup" class="alert-overlay hidden" role="presentation" onclick="dismissAlertPopup()"><section class="alert-dialog" role="alertdialog" aria-modal="true" aria-labelledby="alert-popup-title" aria-describedby="alert-popup-message" onclick="event.stopPropagation()"><button id="alert-popup-close" class="alert-dialog-close" aria-label="Close alert" onclick="dismissAlertPopup()">×</button><div class="eyebrow">MEASUREMENT ALERT</div><h2 id="alert-popup-title"></h2><p id="alert-popup-message"></p><div class="alert-dialog-actions"><button class="button primary" onclick="dismissAlertPopup()">Dismiss</button></div></section></div>
</div>
<script>
const $=id=>document.getElementById(id);
const COLORS=['#55b985','#e7ad48','#71a7ed','#ce88d2','#ed6b64','#54c4c0','#d3c76e','#a6aeb0'];
const SLOT_STORE='slots',ALERT_STORE='alerts';
let nodesData=null,devicesData={devices:[],discovered:[]},historyData=null,selectedPage='home',setupSignature='',historyRequest=0,refreshing=false;
let db=null,syncing=false,lastSync=0,syncError='',sampleStep=1000,selectedAlertId=null,alertRecords=[];
let activeAlerts=readJson('powereye-active-alerts',{});
let alertPopupQueue=[];
const shownAlertPopups=new Set();
let selectedNodeId=null,mapMode='full',selectedExpanded=false,selectedEditing=false;
const SYSTEM_TITLE_KEY='powereye-system-title';
const escapeHtml=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const powerText=w=>Math.abs(w)>=1000?(w/1000).toFixed(2)+' kW':w.toFixed(1)+' W';
function readJson(key,fallback){try{return JSON.parse(localStorage.getItem(key))||fallback}catch(e){return fallback}}
function showPage(name){selectedPage=name;['home','add','alerts','history'].forEach(p=>{$('page-'+p).classList.toggle('hidden',p!==name);$('nav-'+p).classList.toggle('active',p===name);$('mnav-'+p).classList.toggle('active',p===name)});if(name==='history')loadHistory();if(name==='alerts')renderAlertHistory()}
function stateOf(n,timeout){if(!n)return'offline';if(n.age>timeout)return'offline';if(n.st&4)return'trip';if(n.st&2)return'fault';if(n.st&1)return'good';return'no signal'}
function stateLabel(s){return({good:'Good signal',fault:'Sensor fault',bad:'Sensor fault',trip:'Trip / fault',offline:'Offline','no signal':'No signal',unknown:'Waiting for first reading'})[s]||s}
function badgeClass(s,issue){return issue?'bad':s==='good'?'good':s==='fault'?'warn':'muted'}
function nodeMap(){return new Map((nodesData?.nodes||[]).map(n=>[n.id,n]))}
function flashToast(text){const t=$('toast');t.textContent=text;t.classList.remove('hidden');clearTimeout(flashToast.timer);flashToast.timer=setTimeout(()=>t.classList.add('hidden'),4200)}
function queueAlertPopup(alert){if(!alert||alert.metric==='offline'||shownAlertPopups.has(alert.id))return;shownAlertPopups.add(alert.id);alertPopupQueue.push(alert);showNextAlertPopup()}
function showNextAlertPopup(){if(!alertPopupQueue.length)return;const alert=alertPopupQueue[0];$('alert-popup-title').textContent=alert.nodeName+' · '+metricLabel(alert.metric)+' out of range';$('alert-popup-message').textContent=alert.message;$('alert-popup').classList.remove('hidden');$('alert-popup-close').focus()}
function dismissAlertPopup(){if(!alertPopupQueue.length)return;$('alert-popup').classList.add('hidden');alertPopupQueue.shift();if(alertPopupQueue.length)setTimeout(showNextAlertPopup,0)}
function configureSystemTitle(){let title='PowerEye';try{title=(localStorage.getItem(SYSTEM_TITLE_KEY)||title).trim()||title}catch(e){}$('system-title').textContent=title;document.title=title+' · Hub'}
function editSystemTitle(){const current=$('system-title').textContent;const value=prompt('System title',current);if(value===null)return;const title=value.trim();if(!title){flashToast('System title cannot be empty.');return}if(title.length>32){flashToast('System title must be 32 characters or fewer.');return}try{localStorage.setItem(SYSTEM_TITLE_KEY,title);configureSystemTitle()}catch(e){flashToast('Could not save the system title in this browser.')}}
function setMapMode(mode){mapMode=mode;$('map-full').classList.toggle('active',mode==='full');$('map-simple').classList.toggle('active',mode==='simple');renderMap()}
function notifyPhone(alert){if(document.visibilityState!=='visible'||!window.isSecureContext||!('Notification'in window)||Notification.permission!=='granted')return;try{const notice=new Notification($('system-title').textContent+' · '+alert.nodeName,{body:alert.message,tag:alert.id});notice.onclick=()=>{window.focus();showPage('alerts');showAlertDetail(alert.id);notice.close()}}catch(e){flashToast('Browser notice failed: '+e.message)}}
function nodeHasActiveAlert(id){return Object.keys(activeAlerts).some(k=>k.indexOf(id+':')===0)}
function issueLabel(state,violations,id){if(violations.length)return'Issue · '+(violations.length===1?metricLabel(violations[0].metric)+' out of range':violations.length+' limits out of range');if(state==='offline'||state==='trip'||state==='fault')return'Issue · '+stateLabel(state);if(nodeHasActiveAlert(id))return'Issue · Alert';return stateLabel(state)}
function networkNode(d,byId,children,timeout){
 const n=byId.get(d.id),state=stateOf(n,timeout),violations=nodeLimitViolations(d,n),issue=violations.length>0||nodeHasActiveAlert(d.id)||state==='offline'||state==='trip'||state==='fault';
 const appearance=issue?'bad':state==='good'?'good':state==='fault'?'warn':state==='offline'?'offline':'no-signal';
 const marker=state==='good'?'✓':state==='offline'?'−':state==='no signal'?'·':'!';
 const symbol=d.type==='source'?'⚡':'⏚',kids=children.get(d.id)||[];
 const selected=d.id===selectedNodeId?' selected':'';
 const status=issueLabel(state,violations,d.id);
 const button='<button class="network-button '+appearance+selected+'" aria-pressed="'+(d.id===selectedNodeId)+'" onclick="selectNode('+d.id+')" title="Select '+escapeHtml(d.name)+'"><span class="network-shape '+(d.type==='source'?'source':'load')+'"><span class="network-symbol">'+symbol+'</span><i class="network-status">'+marker+'</i></span><strong>'+escapeHtml(d.name)+'</strong><small>'+(d.type==='source'?'Source':'Load')+' · ID '+d.id+'</small></button>';
 return '<div class="network-branch">'+button+(kids.length?'<span class="network-link"></span><div class="topology-children">'+kids.map(x=>networkNode(x,byId,children,timeout)).join('')+'</div>':'')+'</div>';
}
function metricText(value,digits){return value!==null&&value!==undefined&&Number.isFinite(Number(value))?Number(value).toFixed(digits):'—'}
function selectNode(id){if(selectedNodeId===id)return;selectedNodeId=id;selectedExpanded=false;selectedEditing=false;renderMap()}
function toggleNodeDetails(){selectedExpanded=!selectedExpanded;renderSelectedNode()}
function toggleNodeEditor(){selectedEditing=!selectedEditing;renderSelectedNode()}
function setSelectedEditorVisible(visible){selectedEditing=visible;renderSelectedNode()}
function renderSelectedNode(){
 const panel=$('selected-node-panel'),device=(devicesData.devices||[]).find(d=>d.id===selectedNodeId);
 if(!device){panel.classList.add('hidden');panel.innerHTML='';return}
 const previousValues={};
 if(selectedEditing)panel.querySelectorAll('input,select').forEach(el=>{previousValues[el.id]=el.value});
 const n=nodeMap().get(device.id),timeout=nodesData?.timeout||15,state=stateOf(n,timeout),violations=nodeLimitViolations(device,n);
 const issue=violations.length>0||nodeHasActiveAlert(device.id)||state==='offline'||state==='trip'||state==='fault';
 const parent=(devicesData.devices||[]).find(d=>d.id===device.parent);
 const status=issueLabel(state,violations,device.id);
 const freshness=n?Number(n.age).toFixed(1)+' s ago':'Not yet heard';
 const link=n&&n.polls?(100*n.replies/n.polls).toFixed(1)+'%':'—';
 const detailItems=[
  ['Role',device.type==='source'?'Source':'Load'],
  ['Parent',escapeHtml(parent?parent.name:'None')],
  ['Link quality',link],
  ['Signal',n?Number(n.rssi).toFixed(0)+' dBm / '+Number(n.snr).toFixed(1)+' dB':'—'],
  ['Node board temperature',n?Number(n.t).toFixed(1)+' °C':'—'],
  ['Last heard from',escapeHtml(freshness)],
  ['Voltage THD',n?metricText(n.vthd,2)+'%':'—'],
  ['Current THD',n?metricText(n.ithd,2)+'%':'—'],
  ['Samples received / lost',n?n.rx+' / '+n.lost:'—'],
  ['Buffered / backlog',n?n.buffered+' / '+n.backlog:'—'],
  ['Radio resets',n?n.resets:'—']
 ].map(([label,value])=>'<div class="detail-item"><span>'+label+'</span><b>'+value+'</b></div>').join('');
 const violationHtml=violations.length?'<div class="alert-violations"><strong>Out-of-range measurements</strong>'+violations.map(v=>'<p>'+escapeHtml(v.message)+'</p>').join('')+'</div>':'';
 const details=selectedExpanded?violationHtml+'<div class="detail-grid">'+detailItems+'</div>':'';
 const editor=selectedEditing?'<div id="selected-editor" class="node-editor"><h3>Edit node settings</h3>'+nodeFields(device,'detail-')+'<div class="node-editor-actions"><button class="button smallbutton" onclick="setSelectedEditorVisible(false)">Cancel</button><button class="button primary smallbutton" onclick="saveSelectedNode('+device.id+')">Save changes</button></div></div>':'';
 const content='<div class="panelbody"><div class="selected-heading"><div><div class="eyebrow">SELECTED NODE</div><h2>'+escapeHtml(device.name)+'</h2></div><button class="button smallbutton" onclick="identifyNode('+device.id+')">Identify</button></div><div class="selected-state"><span class="badge '+badgeClass(state,issue)+'"><i class="dot '+(issue?'bad':state==='good'?'good':state==='fault'?'warn':'')+'"></i>'+escapeHtml(status)+'</span><span>Updated '+escapeHtml(freshness)+'</span></div><div class="measurement-grid"><div class="measurement"><span>Voltage</span><b>'+(n?metricText(n.v,1)+' V':'—')+'</b></div><div class="measurement"><span>Current</span><b>'+(n?metricText(n.a,2)+' A':'—')+'</b></div><div class="measurement"><span>Power</span><b>'+(n?escapeHtml(powerText(n.w)):'—')+'</b></div><div class="measurement"><span>Frequency</span><b>'+(n?metricText(n.freq,2)+' Hz':'—')+'</b></div></div><div class="selected-actions"><button class="button smallbutton" onclick="toggleNodeDetails()">'+(selectedExpanded?'Collapse details':'Expand details')+'</button><button class="button smallbutton" onclick="toggleNodeEditor()">'+(selectedEditing?'Close editor':'Edit node')+'</button></div>'+details+editor+'</div>';
 panel.innerHTML=content;panel.classList.remove('hidden');
 if(selectedEditing){for(const [id,value] of Object.entries(previousValues)){const field=$(id);if(field)field.value=value}toggleParent(device.id,'detail-')}
}
function renderMap(){
 const byId=nodeMap(),registered=devicesData.devices||[],container=$('map');
 const online=registered.filter(d=>{const n=byId.get(d.id);return n&&n.age<=(nodesData?.timeout||15)}).length;
 const power=registered.reduce((sum,d)=>{const n=byId.get(d.id);return sum+(n&&n.age<=(nodesData?.timeout||15)?n.w:0)},0);
 const activeCount=registered.reduce((count,d)=>{const n=byId.get(d.id),state=stateOf(n,nodesData?.timeout||15);return count+(nodeLimitViolations(d,n).length||nodeHasActiveAlert(d.id)||state==='offline'||state==='trip'||state==='fault'?1:0)},0);
 $('online-count').innerHTML=online+' <small>/ '+registered.length+'</small>';$('alert-count').textContent=activeCount;$('total-power').innerHTML=registered.length?escapeHtml(powerText(power)):'— <small>W</small>';
 $('map').className='topology-forest'+(mapMode==='simple'?' simple':'');
 if(!registered.length){selectedNodeId=null;container.innerHTML='<div class="empty"><div><strong>Your map is empty</strong>No devices are registered yet. Add one after it appears under Discovered nodes.<br><button class="button primary" onclick="showPage(\'add\')">＋ Add Device</button></div></div>';renderSelectedNode();return}
 if(!registered.some(d=>d.id===selectedNodeId)){selectedNodeId=registered[0].id;selectedExpanded=false;selectedEditing=false}
 const children=new Map();for(const d of registered)if(d.parent){if(!children.has(d.parent))children.set(d.parent,[]);children.get(d.parent).push(d)}
 for(const list of children.values())list.sort((a,b)=>a.id-b.id);
 const ids=new Set(registered.map(d=>d.id)),roots=registered.filter(d=>!d.parent||!ids.has(d.parent)).sort((a,b)=>a.id-b.id);
 container.innerHTML=roots.map(d=>networkNode(d,byId,children,nodesData?.timeout||15)).join('');
 renderSelectedNode();
}
function settingsFor(id){const all=readJson('powereye-limits',{});return Object.assign({vTarget:'',vTol:'5',aTarget:'',aTol:'5',freqTarget:'',freqTol:'0.5',vThdMax:'',iThdMax:''},all[id]||{})}
function nodeFields(d,prefix){
 const id=d.id,s=settingsFor(id),regs=devicesData.devices||[],name=d.name||'';
 const vTarget=s.vTarget===null?'':s.vTarget,aTarget=s.aTarget===null?'':s.aTarget;
 const opts=regs.filter(x=>x.id!==id).map(x=>'<option value="'+x.id+'" '+(Number(d.parent)===x.id?'selected':'')+'>'+escapeHtml(x.name)+' (ID '+x.id+')</option>').join('');
 const pre=prefix;
 return '<div class="formfields"><label>Name<input id="'+pre+'name-'+id+'" maxlength="24" value="'+escapeHtml(name)+'" placeholder="Display name"></label><label>Node type<select id="'+pre+'type-'+id+'" onchange="toggleParent('+id+',\''+pre+'\')"><option value="source" '+(d.type!=='load'?'selected':'')+'>Source</option><option value="load" '+(d.type==='load'?'selected':'')+'>Load</option></select></label><label id="'+pre+'parent-wrap-'+id+'" style="'+(d.type==='load'?'':'display:none')+'">Parent<select id="'+pre+'parent-'+id+'"><option value="">Choose parent</option>'+opts+'</select></label><label>Voltage target (V)<input id="'+pre+'vtarget-'+id+'" type="number" min="0" step="0.01" value="'+escapeHtml(vTarget)+'" placeholder="Not set"></label><label>Voltage tolerance (%)<input id="'+pre+'vtol-'+id+'" type="number" min="0" max="100" step="0.1" value="'+escapeHtml(s.vTol)+'"></label><label>Current target (A)<input id="'+pre+'atarget-'+id+'" type="number" min="0" step="0.01" value="'+escapeHtml(aTarget)+'" placeholder="Not set"></label><label>Current tolerance (%)<input id="'+pre+'atol-'+id+'" type="number" min="0" max="100" step="0.1" value="'+escapeHtml(s.aTol)+'"></label><label>Frequency target (Hz)<input id="'+pre+'freqtarget-'+id+'" type="number" min="1" max="300" step="0.01" value="'+escapeHtml(s.freqTarget??'')+'" placeholder="Not set"></label><label>Frequency tolerance (Hz)<input id="'+pre+'freqtol-'+id+'" type="number" min="0" max="10" step="0.01" value="'+escapeHtml(s.freqTol)+'"></label><label>Voltage THD maximum (%)<input id="'+pre+'vthdmax-'+id+'" type="number" min="0" max="655.34" step="0.01" value="'+escapeHtml(s.vThdMax??'')+'" placeholder="Not set"></label><label>Current THD maximum (%)<input id="'+pre+'ithdmax-'+id+'" type="number" min="0" max="655.34" step="0.01" value="'+escapeHtml(s.iThdMax??'')+'" placeholder="Not set"></label></div>';
}
function toggleParent(id,prefix){const type=$(prefix+'type-'+id).value;$((prefix+'parent-wrap-'+id)).style.display=type==='load'?'grid':'none'}
function renderDeviceSetup(){
 const registered=devicesData.devices||[],discovered=devicesData.discovered||[];
 const signature=JSON.stringify([registered,discovered]);
 if(signature===setupSignature)return;
 const previousValues=new Map(Array.from(document.querySelectorAll('#page-add input,#page-add select')).map(input=>[input.id,input.value]));
 setupSignature=signature;
 $('discovered').innerHTML=discovered.length?discovered.map(d=>'<div class="device-row"><div class="rowtitle"><strong>Discovered node '+d.id+'</strong><small>Choose its map role, parent, and optional alert targets.</small>'+nodeFields(d,'')+'</div><button class="button primary smallbutton" onclick="registerNode('+d.id+')">Add to map</button></div>').join():'<div class="empty" style="min-height:130px"><div><strong>No new nodes detected</strong>Turn on a node and wait for the hub to poll its ID.</div></div>';
 $('registered').innerHTML=registered.length?registered.map(d=>'<div class="device-row"><div class="rowtitle"><strong>'+escapeHtml(d.name)+'</strong><small>LoRa node · ID '+d.id+'</small>'+nodeFields(d,'edit-')+'</div><button class="button smallbutton" onclick="renameNode('+d.id+')">Save</button><button class="button danger smallbutton" onclick="removeNode('+d.id+')">Remove</button></div>').join():'<div class="hint">No nodes registered. Newly discovered nodes will appear in the panel to the left.</div>';
 for(const node of [...discovered,...registered]){const prefix=registered.some(d=>d.id===node.id)?'edit-':'';for(const field of ['name','type','parent','vtarget','vtol','atarget','atol','freqtarget','freqtol','vthdmax','ithdmax']){const el=$(prefix+field+'-'+node.id),old=previousValues.get(prefix+field+'-'+node.id);if(el&&old!==undefined)el.value=old}toggleParent(node.id,prefix)}
}
async function requestJson(url,options){const r=await fetch(url,options);if(!r.ok)throw new Error((await r.text())||('HTTP '+r.status));return r.json()}
async function refreshAll(){
 if(refreshing)return;refreshing=true;
 try{const [n,d]=await Promise.all([requestJson('/api/nodes'),requestJson('/api/devices')]);nodesData=n;devicesData=d;await evaluateAlerts();renderMap();renderDeviceSetup();$('side-state').textContent='Hub online';$('side-dot').className='dot good';$('last-update').textContent='Updated '+new Date().toLocaleTimeString([],{hour:'2-digit',minute:'2-digit',second:'2-digit'})}
 catch(e){$('side-state').textContent='Hub unreachable';$('side-dot').className='dot bad';$('last-update').textContent='Could not read hub data';if(!nodesData)$('map').innerHTML='<div class="empty"><div><strong>Hub unavailable</strong>Connect to the LoRa-Hub Wi-Fi network and reload this page.</div></div>'}
 finally{refreshing=false}
}
function getNodeForm(id,prefix){const value=k=>$(prefix+k+'-'+id)?.value??'';return{name:value('name').trim(),type:value('type'),parent:value('parent'),vTarget:value('vtarget'),vTol:value('vtol'),aTarget:value('atarget'),aTol:value('atol'),freqTarget:value('freqtarget'),freqTol:value('freqtol'),vThdMax:value('vthdmax'),iThdMax:value('ithdmax')}}
async function registerNode(id){const f=getNodeForm(id,'');try{saveLimits(id,f);const q=new URLSearchParams({id:String(id),registered:'1',name:f.name,type:f.type,parent:f.parent});await requestJson('/api/device?'+q);flashToast('Node '+id+' added to the Power Map.');setupSignature='';await refreshAll()}catch(e){flashToast('Could not add node: '+e.message)}}
async function removeNode(id){if(!confirm('Remove node '+id+' from the Power Map? Its hub history is not deleted.'))return;try{await requestJson('/api/device?id='+id+'&registered=0');flashToast('Node '+id+' removed from the map.');await refreshAll()}catch(e){flashToast('Could not remove node: '+e.message)}}
async function renameNode(id){const f=getNodeForm(id,'edit-');try{saveLimits(id,f);const q=new URLSearchParams({id:String(id),registered:'1',name:f.name,type:f.type,parent:f.parent});await requestJson('/api/device?'+q);flashToast('Node settings saved on this hub/browser.');setupSignature='';await refreshAll()}catch(e){flashToast('Could not save node settings: '+e.message)}}
async function saveSelectedNode(id){const f=getNodeForm(id,'detail-');try{saveLimits(id,f);const q=new URLSearchParams({id:String(id),registered:'1',name:f.name,type:f.type,parent:f.parent});await requestJson('/api/device?'+q);selectedEditing=false;setupSignature='';flashToast('Node name and parent saved on the hub; alert targets saved on this phone.');await refreshAll()}catch(e){flashToast('Could not save node settings: '+e.message)}}
async function identifyNode(id){try{await requestJson('/api/cmd?id='+id+'&c=identify');flashToast('Identify command sent to node '+id+'.')}catch(e){flashToast('Identify command failed: '+e.message)}}
function setNotificationButtons(text){$('notify-button-alerts').textContent=text}
async function enableNotifications(){if(!window.isSecureContext||!('Notification'in window)){flashToast('OS notices are unavailable on this local HTTP page; in-page alerts remain available.');return}try{const p=await Notification.requestPermission();setNotificationButtons(p==='granted'?'Browser notices enabled':p==='denied'?'Notices blocked':'Enable browser notices');flashToast(p==='granted'?'Browser notices enabled while this page is open.':'Permission was not granted; alerts remain in the Alerts page.')}catch(e){flashToast('Could not request browser notices: '+e.message)}}
function openDB(){return new Promise((resolve,reject)=>{const r=indexedDB.open('lorahub',2);r.onupgradeneeded=()=>{const d=r.result;if(!d.objectStoreNames.contains(SLOT_STORE))d.createObjectStore(SLOT_STORE,{keyPath:'t'});if(!d.objectStoreNames.contains(ALERT_STORE))d.createObjectStore(ALERT_STORE,{keyPath:'id'})};r.onsuccess=()=>{db=r.result;resolve(db)};r.onerror=()=>reject(r.error)})}
function idbValue(request){return new Promise((resolve,reject)=>{request.onsuccess=()=>resolve(request.result);request.onerror=()=>reject(request.error)})}
function slotStore(mode){if(!db)throw new Error('Phone archive is unavailable');return db.transaction(SLOT_STORE,mode||'readonly').objectStore(SLOT_STORE)}
function alertStore(mode){if(!db)throw new Error('Alert storage is unavailable');return db.transaction(ALERT_STORE,mode||'readonly').objectStore(ALERT_STORE)}
function saveCursor(cursor){localStorage.setItem('cur',JSON.stringify(cursor))}
function activeKey(id,metric){return id+':'+metric}
function persistActiveAlerts(){try{localStorage.setItem('powereye-active-alerts',JSON.stringify(activeAlerts))}catch(e){flashToast('Could not persist active alert state in this browser.')}}
function settingNumber(value){if(value===undefined||value===null||String(value).trim()==='')return null;const n=Number(value);return Number.isFinite(n)&&n>=0?n:null}
function saveLimits(id,form){
 const vTarget=settingNumber(form.vTarget),aTarget=settingNumber(form.aTarget),freqTarget=settingNumber(form.freqTarget),vThdMax=settingNumber(form.vThdMax),iThdMax=settingNumber(form.iThdMax);
 const vTol=Number(form.vTol||5),aTol=Number(form.aTol||5),freqTol=Number(form.freqTol||0.5);
 const invalidTarget=(value,text,min,max)=>text.trim()!==''&&(value===null||value<min||value>max);
 if(invalidTarget(vTarget,form.vTarget,0,650)||invalidTarget(aTarget,form.aTarget,0,300)||invalidTarget(freqTarget,form.freqTarget,1,300)||invalidTarget(vThdMax,form.vThdMax,0,655.34)||invalidTarget(iThdMax,form.iThdMax,0,655.34)||!Number.isFinite(vTol)||!Number.isFinite(aTol)||!Number.isFinite(freqTol)||vTol<0||vTol>100||aTol<0||aTol>100||freqTol<0||freqTol>10)throw new Error('targets must be within the supported ranges; voltage/current tolerances must be 0–100% and frequency tolerance 0–10 Hz');
 const all=readJson('powereye-limits',{});all[id]={vTarget,vTol,aTarget,aTol,freqTarget,freqTol,vThdMax,iThdMax};
 try{localStorage.setItem('powereye-limits',JSON.stringify(all))}catch(e){throw new Error('could not save alert targets in this browser')}
}
function limitFor(id){return settingsFor(id)}
function setToast(text){flashToast(text)}
function metricLabel(metric){return({voltage:'Voltage',current:'Current',frequency:'Frequency',voltageThd:'Voltage THD',currentThd:'Current THD',offline:'Offline'})[metric]||metric}
function limitCheck(node,metric,targetValue,toleranceValue){
 const metricKey=({voltage:'v',current:'a',frequency:'freq',voltageThd:'vthd',currentThd:'ithd'})[metric],target=settingNumber(targetValue);
 if(target===null)return null;
 const rawValue=node[metricKey];if(rawValue===null||rawValue===undefined||!Number.isFinite(Number(rawValue)))return null;
 const value=Number(rawValue),maxOnly=metric==='voltageThd'||metric==='currentThd',unit=metric==='voltage'?'V':metric==='current'?'A':metric==='frequency'?'Hz':'%';
 const tolerance=Number(toleranceValue),safeTolerance=Number.isFinite(tolerance)&&tolerance>=0?tolerance:0;
 const low=maxOnly?0:metric==='frequency'?Math.max(0,target-safeTolerance):target*(1-safeTolerance/100);
 const high=maxOnly?target:metric==='frequency'?target+safeTolerance:target*(1+safeTolerance/100);
 const outOfRange=maxOnly?value>high:(value<low||value>high),allowed=low.toFixed(2)+'–'+high.toFixed(2)+' '+unit;
 const message=maxOnly
  ?metricLabel(metric)+' '+value.toFixed(2)+' '+unit+' exceeds its maximum; allowed range is '+allowed+'.'
  :metricLabel(metric)+' '+value.toFixed(2)+' '+unit+' is outside the allowed range '+allowed+'.';
 return{metric,value,target,tolerance:safeTolerance,low,high,unit,outOfRange,message};
}
function nodeLimitViolations(device,node){
 if(!device||!node||node.age>(nodesData?.timeout||15))return[];
 const settings=limitFor(device.id);
 return[
  limitCheck(node,'voltage',settings.vTarget,settings.vTol),
  limitCheck(node,'current',settings.aTarget,settings.aTol),
  limitCheck(node,'frequency',settings.freqTarget,settings.freqTol),
  limitCheck(node,'voltageThd',settings.vThdMax,0),
  limitCheck(node,'currentThd',settings.iThdMax,0)
 ].filter(v=>v&&v.outOfRange);
}
async function createAlert(device,metric,value,target,tolerance,low,high){
 const id=String(Date.now())+'-'+Math.random().toString(36).slice(2,8),nodeName=device.name||('Node '+device.id);
 const unit=metric==='voltage'?' V':metric==='current'?' A':metric==='frequency'?' Hz':'%';
 const maxOnly=metric==='voltageThd'||metric==='currentThd';
 const message=metric==='offline'?'No telemetry received within '+(nodesData?.timeout||15)+' seconds.':maxOnly?metricLabel(metric)+' '+Number(value).toFixed(2)+'% exceeds its maximum; allowed range is 0.00–'+Number(high).toFixed(2)+'%.':metricLabel(metric)+' '+Number(value).toFixed(2)+unit+' is outside the allowed range '+Number(low).toFixed(2)+'–'+Number(high).toFixed(2)+unit+'.';
 const record={id,nodeId:device.id,nodeName,metric,value,target,tolerance,low,high,message,timestamp:Date.now(),active:true};
 try{await idbValue(alertStore('readwrite').add(record))}catch(e){setToast('Alert detected but could not be saved to this browser: '+e.message)}
 activeAlerts[activeKey(device.id,metric)]=id;persistActiveAlerts();
 if(metric!=='offline')queueAlertPopup(record);
 notifyPhone(record);
 if(selectedPage==='alerts')renderAlertHistory();
}
async function setAlertClear(key){
 const id=activeAlerts[key];if(!id)return;
 try{if(db&&id.indexOf('unpersisted-')!==0){const record=await idbValue(alertStore().get(id));if(record){record.active=false;record.clearedAt=Date.now();await idbValue(alertStore('readwrite').put(record))}}}
 catch(e){setToast('Could not update alert history: '+e.message)}
 delete activeAlerts[key];persistActiveAlerts();
 if(selectedPage==='alerts')renderAlertHistory();
}
async function evaluateMetric(device,node,metric,targetValue,toleranceValue){
 const key=activeKey(device.id,metric),check=limitCheck(node,metric,targetValue,toleranceValue);
 if(!check){await setAlertClear(key);return}
 if(check.outOfRange){
  const alertId=activeAlerts[key];
  if(!alertId)await createAlert(device,metric,check.value,check.target,check.tolerance,check.low,check.high);
  else queueAlertPopup({id:alertId,nodeId:device.id,nodeName:device.name||('Node '+device.id),metric,message:check.message});
 }else await setAlertClear(key);
}
async function evaluateAlerts(){
 const byId=nodeMap(),timeout=nodesData?.timeout||15;
 for(const d of devicesData.devices||[]){
  const n=byId.get(d.id),online=!!n&&n.age<=timeout,offlineKey=activeKey(d.id,'offline');
  if(!online){if(!activeAlerts[offlineKey])await createAlert(d,'offline',null,null,null,null,null);continue}
  await setAlertClear(offlineKey);
  const s=limitFor(d.id);
  await evaluateMetric(d,n,'voltage',s.vTarget,s.vTol);
  await evaluateMetric(d,n,'current',s.aTarget,s.aTol);
  await evaluateMetric(d,n,'frequency',s.freqTarget,s.freqTol);
  await evaluateMetric(d,n,'voltageThd',s.vThdMax,0);
  await evaluateMetric(d,n,'currentThd',s.iThdMax,0);
 }
}
async function renderAlertHistory(){
 const list=$('alert-history'),detail=$('alert-detail');
 if(!db){list.innerHTML='<div class="hint">Alert storage is unavailable in this browser.</div>';return}
 try{
  alertRecords=(await idbValue(alertStore().getAll())).sort((a,b)=>b.timestamp-a.timestamp);
  if(!alertRecords.length){list.innerHTML='<div class="hint">No alerts recorded on this device.</div>';detail.textContent='Select an alert to see its measurements, target, tolerance, and time.';return}
  list.innerHTML=alertRecords.map(a=>'<div class="device-row"><button class="button notice" onclick="showAlertDetail(\''+escapeHtml(a.id)+'\')"><strong>'+escapeHtml(a.nodeName)+' · '+escapeHtml(metricLabel(a.metric))+'</strong><small>'+(a.active?'Active':'Cleared')+' · '+new Date(a.timestamp).toLocaleString()+'</small></button><button class="button danger smallbutton" onclick="deleteAlert(\''+escapeHtml(a.id)+'\')">Delete</button></div>').join('');
  const selected=alertRecords.find(a=>a.id===selectedAlertId)||alertRecords[0];showAlertDetail(selected.id);
 }catch(e){list.innerHTML='<div class="hint">Could not load alert history: '+escapeHtml(e.message)+'</div>'}
}
function showAlertDetail(id){
 selectedAlertId=id;const a=alertRecords.find(x=>x.id===id);if(!a)return;
 const maxOnly=a.metric==='voltageThd'||a.metric==='currentThd',value=a.value===null?'—':Number(a.value).toFixed(2),limit=a.metric==='offline'?'No telemetry within '+(nodesData?.timeout||15)+' seconds.':maxOnly?'Maximum '+Number(a.target).toFixed(2)+'%.':'Target '+Number(a.target).toFixed(2)+(a.metric==='frequency'?' Hz':'')+' ±'+a.tolerance+(a.metric==='frequency'?' Hz':'%')+' ('+Number(a.low).toFixed(2)+'–'+Number(a.high).toFixed(2)+').';
 $('alert-detail').innerHTML='<div class="alertdetail"><h3>'+escapeHtml(a.nodeName)+' · '+escapeHtml(metricLabel(a.metric))+'</h3><p><b>Status:</b> '+(a.active?'Active':'Cleared')+'</p><p><b>Detected:</b> '+new Date(a.timestamp).toLocaleString()+'</p><p><b>Reading:</b> '+value+'</p><p><b>Boundary:</b> '+escapeHtml(limit)+'</p><p>'+escapeHtml(a.message)+'</p>'+(a.clearedAt?'<p><b>Cleared:</b> '+new Date(a.clearedAt).toLocaleString()+'</p>':'')+'</div>';
}
async function deleteAlert(id){
 if(!confirm('Delete this alert from this browser?'))return;
 try{await idbValue(alertStore('readwrite').delete(id));if(selectedAlertId===id)selectedAlertId=null;await renderAlertHistory()}
 catch(e){flashToast('Could not delete alert: '+e.message)}
}
async function saveRows(r){
 if(!r.rows.length)return;
 await new Promise((resolve,reject)=>{
  const tx=db.transaction(SLOT_STORE,'readwrite'),os=tx.objectStore(SLOT_STORE);
  for(const [slot,flat] of r.rows){
   const t=Math.round(slot*r.step+r.off),g=os.get(t);
   g.onsuccess=()=>{const m=g.result?g.result.m:{};for(let i=0;i<flat.length;i+=6)m[flat[i]]=flat.slice(i+1,i+6);os.put({t,m})};
  }
  tx.oncomplete=resolve;tx.onerror=()=>reject(tx.error);tx.onabort=()=>reject(tx.error);
 });
}
async function syncHistory(){
 if(syncing||!db)return;syncing=true;
 try{
  let c=readJson('cur',{}),first=true;
  for(let page=0;page<100;page++){
   const from=c.boot===undefined?0:(first?Math.max(0,c.next-(c.rewind||70)):c.next);
   const r=await requestJson('/api/sync?from='+from);sampleStep=r.step;
   if(!r.real){syncError='waiting for the hub clock';break}
   syncError='';
   if(c.boot!==r.boot){c={boot:r.boot,next:r.oldest,rewind:r.rewind};first=false;continue}
   await saveRows(r);c.next=r.next;c.rewind=r.rewind;
   try{saveCursor(c)}catch(e){throw new Error('could not save the archive cursor: '+e.message)}
   first=false;if(r.next>r.newest||r.next===from)break;
  }
  lastSync=Date.now();
 }catch(e){syncError='history sync failed: '+e.message}
 finally{syncing=false;showArchiveStatus();if(selectedPage==='history')loadHistory()}
}
async function showArchiveStatus(){
 const target=$('archive-status');if(!target||!db)return;
 try{
  const first=await idbValue(slotStore().openCursor()),last=await idbValue(slotStore().openCursor(null,'prev')),count=await idbValue(slotStore().count());
  if(!count){target.textContent='No samples saved on this device yet.'+(syncError?' '+syncError:'');return}
  const ago=lastSync?Math.round((Date.now()-lastSync)/1000):null;
  target.textContent=count.toLocaleString()+' time points saved, '+new Date(first.key).toLocaleString()+' to '+new Date(last.key).toLocaleString()+(ago!==null?'. Last sync '+ago+' s ago.':'')+(syncError?' '+syncError:'');
 }catch(e){target.textContent='Could not read the phone archive: '+e.message}
}
async function exportArchive(){
 if(!db){flashToast('Phone archive is unavailable.');return}
 const mode=$('export-range').value,lower=mode==='all'?0:Date.now()-Number(mode)*60000,parts=['time_utc,epoch_ms,node,voltage_V,current_A,power_W,temp_C,status\n'];
 let chunk='',rows=0;
 await new Promise((resolve,reject)=>{
  const q=slotStore().openCursor(IDBKeyRange.lowerBound(lower));
  q.onsuccess=()=>{const c=q.result;if(!c){resolve();return}const r=c.value,iso=new Date(r.t).toISOString();
   for(const id of Object.keys(r.m).sort((a,b)=>Number(a)-Number(b))){const d=r.m[id];rows++;chunk+=iso+','+r.t+','+id+','+(d[0]/100).toFixed(2)+','+(d[1]/100).toFixed(2)+','+(d[2]/10).toFixed(1)+','+(d[3]/100).toFixed(2)+','+d[4]+'\n'}
   if(chunk.length>1000000){parts.push(chunk);chunk=''}c.continue()};
  q.onerror=()=>reject(q.error);
 });
 if(!rows){flashToast('No samples in the selected archive range.');return}
 parts.push(chunk);const link=document.createElement('a');link.href=URL.createObjectURL(new Blob(parts,{type:'text/csv'}));link.download='powereye_'+new Date().toISOString().slice(0,16).replace(/[:T]/g,'-')+'.csv';document.body.appendChild(link);link.click();setTimeout(()=>{URL.revokeObjectURL(link.href);link.remove()},10000);
}
const metricNames={w:'Power (W)',v:'Voltage (V)',a:'Current (A)',t:'Temperature (°C)'};
async function loadHistory(){
 const request=++historyRequest,range=$('range').value,metric=$('metric').value;
 try{
  if(!db)throw new Error('phone archive unavailable');
  const first=await idbValue(slotStore().openCursor()),last=await idbValue(slotStore().openCursor(null,'prev'));
  if(!first||!last){historyData=null;drawHistory('No samples saved on this device yet.');return}
  const end=Number(last.key),start=range==='all'?Number(first.key):Math.max(Number(first.key),end-Number(range)*60000);
  const bucket=Math.max(sampleStep,Math.ceil(Math.max(sampleStep,end-start)/(600*sampleStep))*sampleStep),points=Math.max(1,Math.ceil((end-start)/bucket)+1);
  const sums={},counts={},registered=new Set((devicesData.devices||[]).map(d=>String(d.id)));
  await new Promise((resolve,reject)=>{
   const q=slotStore().openCursor(IDBKeyRange.lowerBound(start));
   q.onsuccess=()=>{const c=q.result;if(!c||Number(c.key)>end){resolve();return}
    const r=c.value,index=Math.min(points-1,Math.floor((Number(r.t)-start)/bucket));
    for(const id of Object.keys(r.m)){if(!registered.has(id))continue;const data=r.m[id],key=String(id),column={v:0,a:1,w:2,t:3}[$('metric').value],scale={v:100,a:100,w:10,t:100}[$('metric').value],value=data[column]/scale;
     if(!sums[key]){sums[key]=new Float64Array(points);counts[key]=new Uint32Array(points)}sums[key][index]+=value;counts[key][index]++}
    c.continue()};
   q.onerror=()=>reject(q.error);
  });
  if(request!==historyRequest)return;
  historyData={t0:start,step:bucket,n:points,now:end,series:Object.keys(sums).map(Number).sort((a,b)=>a-b).map(id=>({id,v:Array.from(sums[id],(sum,i)=>counts[id][i]?sum/counts[id][i]:null)}))};
  $('history-caption').textContent=(range==='all'?'All saved time':'Last 24 hours')+' · phone archive'+(syncError?' · '+syncError:'');drawHistory();
 }catch(e){if(request!==historyRequest)return;historyData=null;drawHistory('History unavailable: '+e.message)}
}
function drawHistory(error){
 const canvas=$('chart'),ctx=canvas.getContext('2d'),dpr=window.devicePixelRatio||1,w=canvas.clientWidth,h=canvas.clientHeight;if(!w||!h)return;canvas.width=Math.round(w*dpr);canvas.height=Math.round(h*dpr);ctx.setTransform(dpr,0,0,dpr,0,0);ctx.clearRect(0,0,w,h);ctx.font='11px system-ui,sans-serif';ctx.fillStyle='#8e9793';
 const devices=devicesData.devices||[],registered=new Map(devices.map(d=>[d.id,d])),series=(historyData?.series||[]).filter(s=>registered.has(s.id));
 if(error||!historyData||!historyData.n||!series.length){ctx.fillText(error||'No samples saved in this phone archive yet.',18,30);$('chart-legend').innerHTML='';$('chart-tip').textContent=error||'Chart fills as the page archives samples from registered nodes.';return}
 const L=49,R=12,T=14,B=29,plotW=w-L-R,plotH=h-T-B,wallAt=i=>historyData.t0+i*historyData.step,all=series.flatMap(s=>s.v.filter(v=>v!==null));
 if(!all.length){ctx.fillText('No samples saved in this phone archive yet.',18,30);$('chart-legend').innerHTML='';return}
 let lo=Math.min(...all),hi=Math.max(...all);if(hi-lo<.001){hi+=1;lo-=1}const pad=(hi-lo)*.08;lo-=pad;hi+=pad;const X=i=>L+plotW*i/Math.max(historyData.n-1,1),Y=v=>T+plotH*(1-(v-lo)/(hi-lo));
 ctx.strokeStyle='#303735';ctx.fillStyle='#8e9793';ctx.lineWidth=1;for(let j=0;j<=4;j++){const y=T+plotH*j/4,val=hi-(hi-lo)*j/4;ctx.beginPath();ctx.moveTo(L,y);ctx.lineTo(w-R,y);ctx.stroke();ctx.fillText(val.toFixed(1),4,y+4)}
 for(let j=0;j<=4;j++){const i=Math.round((historyData.n-1)*j/4),date=new Date(wallAt(i)),label=$('range').value==='all'?date.toLocaleString([],{month:'short',day:'numeric',hour:'2-digit',minute:'2-digit'}):date.toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});ctx.fillText(label,Math.max(L,Math.min(w-R-ctx.measureText(label).width,X(i)-ctx.measureText(label).width/2)),h-7)}
 series.forEach(s=>{const color=COLORS[(s.id-1)%COLORS.length];ctx.strokeStyle=color;ctx.lineWidth=1.8;ctx.beginPath();let drawing=false;s.v.forEach((v,i)=>{if(v===null){drawing=false;return}if(drawing)ctx.lineTo(X(i),Y(v));else{ctx.moveTo(X(i),Y(v));drawing=true}});ctx.stroke()});
 $('chart-legend').innerHTML=series.map(s=>'<span><i style="background:'+COLORS[(s.id-1)%COLORS.length]+'"></i>'+escapeHtml(registered.get(s.id).name)+'</span>').join('');$('chart-tip').textContent=metricNames[$('metric').value]+' · drag across chart to inspect synchronized node values.';
 canvas.onpointermove=e=>{const rect=canvas.getBoundingClientRect(),i=Math.max(0,Math.min(historyData.n-1,Math.round((e.clientX-rect.left-L)/plotW*(historyData.n-1)))),time=new Date(wallAt(i)).toLocaleString();const values=series.map(s=>s.v[i]===null?null:registered.get(s.id).name+': '+s.v[i].toFixed(2)).filter(Boolean);$('chart-tip').textContent=time+' · '+(values.length?values.join(' · '):'No sample at this time')};
 canvas.onpointerleave=()=>{$('chart-tip').textContent=metricNames[$('metric').value]+' · drag across chart to inspect synchronized node values.'};
}
$('metric').addEventListener('change',loadHistory);$('range').addEventListener('change',loadHistory);window.addEventListener('resize',()=>drawHistory());
document.addEventListener('visibilitychange',()=>{if(!document.hidden){refreshAll();syncHistory()}});
const titleControl=$('system-title');titleControl.addEventListener('dblclick',editSystemTitle);titleControl.addEventListener('keydown',e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();editSystemTitle()}});configureSystemTitle();
if(window.isSecureContext&&'Notification'in window&&Notification.permission==='granted')setNotificationButtons('Browser notices enabled');
async function start(){
 try{await requestJson('/api/time?ms='+Date.now())}catch(e){flashToast('Could not set the hub clock: '+e.message)}
 try{await openDB();await renderAlertHistory();await showArchiveStatus()}catch(e){syncError='browser storage unavailable: '+e.message;$('archive-status').textContent=syncError;$('alert-history').innerHTML='<div class="hint">'+escapeHtml(syncError)+'</div>'}
 await refreshAll();await syncHistory();
 setInterval(refreshAll,1000);setInterval(syncHistory,5000);
}
start();
</script></body></html>)HTML";
