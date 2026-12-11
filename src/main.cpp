#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <string.h>
#include <WebServer.h>
#include <SPI.h>
#include <FS.h>
#include <SD.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <vector>
#include <algorithm>

namespace {
constexpr int SD_SCK = 5;
constexpr int SD_MISO = 4;
constexpr int SD_MOSI = 6;
constexpr int SD_CS = 7;
constexpr uint32_t SD_SPI_HZ = 10000000;
constexpr uint16_t MAX_TRANSFER_ITEMS = 500;
constexpr uint16_t MAX_ZIP_SELECTIONS = 512;
constexpr uint16_t MAX_ZIP_ENTRIES = 10000;
constexpr uint8_t MAX_TREE_DEPTH = 24;

const char *const AP_SSID = "StickS3-FileManager";
WebServer server(80);
WiFiServer folderServer(8080);  // Read-only WebDAV for native folder transfers.
DNSServer dnsServer;
SPIClass sdSPI(FSPI);
Preferences preferences;

String wifiPassword;
bool sdMounted = false;
bool flashMounted = false;

// Busy state shown on the M5StickS3 display during long storage operations.
volatile bool isDeviceBusy = false;
void drawDeviceScreen();

class DeviceBusyScope {
 public:
  DeviceBusyScope() {
    isDeviceBusy = true;
    drawDeviceScreen();
  }
  ~DeviceBusyScope() {
    isDeviceBusy = false;
    drawDeviceScreen();
  }
  DeviceBusyScope(const DeviceBusyScope &) = delete;
  DeviceBusyScope &operator=(const DeviceBusyScope &) = delete;
};

File uploadFile;
FS *uploadFS = nullptr;
String uploadTarget;
bool uploadFailed = false;
bool uploadCreated = false;
uint64_t uploadBytesReceived = 0;
String uploadError;

uint8_t transferBuffer[4096];
uint8_t zipOutputBuffer[2048];
size_t zipOutputLength = 0;

const char INDEX_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0b1220">
<title>StickS3 · File Hub</title>
<style>
:root{
  color-scheme:dark;
  --bg:#0b1220;--panel:#111c2d;--panel2:#15243a;--line:#263851;
  --text:#edf4ff;--muted:#91a5bf;--accent:#5de0c2;--blue:#8eb8ff;
  --danger:#ff7885;--ok:#65dba5;--shadow:0 18px 48px #02071166;
  --surface:#0f1a2a;--surface-hi:#1a2b42;--glow:#5de0c233;
}
*{box-sizing:border-box}
html{min-width:320px;background:var(--bg)}
body{margin:0;min-width:320px;min-height:100vh;color:var(--text);
  background:radial-gradient(900px 420px at 85% -10%,#1d3d5a77,transparent 65%),
             radial-gradient(700px 340px at -15% 15%,#173b4770,transparent 60%),var(--bg);
  font:15px/1.45 Inter,ui-sans-serif,system-ui,-apple-system,"Segoe UI",sans-serif}
button,input{font:inherit}
button{color:inherit;cursor:pointer}
button:focus-visible,input:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
.top{position:sticky;z-index:5;top:0;border-bottom:1px solid #263851aa;
  background:#0b1220eF;backdrop-filter:blur(16px)}
.top-inner{width:min(1040px,100%);margin:auto;padding:13px 18px;display:flex;
  align-items:center;justify-content:space-between;gap:12px}
.brand{display:flex;align-items:center;gap:11px;min-width:0}
.logo{width:38px;height:38px;flex:0 0 38px;border-radius:12px;display:grid;place-items:center;
  color:#06231e;background:linear-gradient(145deg,#76f0d2,#42bcae);font-weight:900;font-size:19px;
  box-shadow:0 5px 20px #48d8bd33}
.brand-title{font-size:15px;font-weight:800;letter-spacing:.08em;white-space:nowrap}
.brand-sub{font-size:11px;color:var(--muted);letter-spacing:.04em}
.ip-pill{flex:0 0 auto;padding:7px 10px;border:1px solid var(--line);border-radius:999px;
  color:#bcd3ee;font-size:12px;background:#111c2d}
main{width:min(1040px,100%);margin:0 auto;padding:22px 18px 42px}
.intro{display:flex;align-items:flex-end;justify-content:space-between;gap:16px;margin:6px 0 18px}
h1{font-size:clamp(23px,4vw,31px);line-height:1.12;letter-spacing:-.035em;margin:0}
.lead{margin:7px 0 0;color:var(--muted);font-size:13px}
.refresh{border:1px solid var(--line);background:var(--panel);border-radius:12px;padding:10px 13px;
  white-space:nowrap}
.storage-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px;margin:18px 0}
.storage{min-width:0;text-align:left;border:1px solid var(--line);border-radius:17px;padding:14px 15px;
  background:linear-gradient(145deg,#15243a,#101a2a);box-shadow:var(--shadow);transition:.18s ease}
.storage.active{border-color:#5de0c288;box-shadow:0 0 0 1px #5de0c222,var(--shadow)}
.storage-head{display:flex;align-items:center;justify-content:space-between;gap:8px}
.storage-name{font-weight:750}
.badge{font-size:10px;text-transform:uppercase;letter-spacing:.07em;padding:4px 7px;border-radius:99px;
  color:var(--ok);background:#65dba51a;border:1px solid #65dba533}
.badge.off{color:#ffb5bd;background:#ff78851a;border-color:#ff788533}
.storage-space{margin-top:8px;color:var(--muted);font-size:12px;overflow-wrap:anywhere}
.storage-space b{color:var(--text);font-weight:650}
.storage-meter{height:6px;margin-top:12px;overflow:hidden;border-radius:20px;background:#27384e}
.storage-meter span{display:block;width:0;height:100%;border-radius:20px;background:linear-gradient(90deg,#4bcbb0,#91e8d6);transition:width .35s ease}
.metrics{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:9px;margin:12px 0 16px}
.metric{min-width:0;padding:11px 13px;border:1px solid var(--line);border-radius:14px;background:#101a2acc}
.metric span{display:block;color:var(--muted);font-size:10px;text-transform:uppercase;letter-spacing:.08em}
.metric b{display:block;margin-top:3px;color:var(--text);font-size:19px;font-weight:800;font-variant-numeric:tabular-nums}
.toolbar{border:1px solid var(--line);background:#101a2aeb;border-radius:18px;padding:13px;
  box-shadow:var(--shadow)}
.vol-tabs{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;margin-bottom:12px}
.tab{border:1px solid var(--line);background:#111c2d;border-radius:11px;padding:10px 12px;
  font-weight:700;color:var(--muted);min-width:0}
.tab.active{background:#1b3d45;border-color:#4bcbb0;color:#a6f8e5}
.tool-row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
.search-wrap{flex:1 1 190px;min-width:130px}
.search-wrap{display:flex;align-items:center;gap:6px}
.search{width:100%;min-width:0;border:1px solid var(--line);background:#0b1422;color:var(--text);
  border-radius:11px;padding:10px 12px}
.search-clear{flex:0 0 38px;width:38px;height:42px;border:1px solid var(--line);border-radius:11px;background:#17263b;color:#b8c9dd;font-size:18px}
.search-clear:disabled{opacity:.35;cursor:default}
.search-clear:not(:disabled):hover{border-color:var(--accent);color:var(--accent)}
.secondary-row{margin-top:9px;padding-top:10px;border-top:1px solid #26385199}
.control-label{display:flex;align-items:center;gap:7px;color:var(--muted);font-size:11px}
.control-label select{max-width:145px;border:1px solid var(--line);border-radius:10px;padding:8px 9px;background:#0b1422;color:var(--text);font:inherit}
.view-toggle{margin-left:auto}
.btn{border:1px solid var(--line);background:#1a2a40;border-radius:11px;padding:10px 12px;
  font-weight:650;font-size:13px;transition:transform .12s,border-color .12s,background .12s}
.btn:active{transform:scale(.97)}
.btn.primary{background:var(--accent);border-color:var(--accent);color:#08241f}
.btn.subtle{background:#122137}
.btn.danger{color:#ffb1ba;border-color:#663642;background:#281a27}
.btn:disabled{opacity:.42;cursor:not-allowed}
.pathbar{display:flex;align-items:center;gap:9px;min-width:0;margin:16px 2px 10px}
.up{width:37px;height:37px;flex:0 0 37px;border:1px solid var(--line);background:var(--panel);
  border-radius:11px;font-size:18px}
.breadcrumbs{display:flex;align-items:center;gap:5px;min-width:0;overflow-x:auto;scrollbar-width:none;color:#b5c9e2;font-size:12px}
.breadcrumbs::-webkit-scrollbar{display:none}
.crumb{flex:0 0 auto;max-width:180px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;border:1px solid transparent;border-radius:8px;padding:6px 8px;background:transparent;color:#a9bfd8}
.crumb.current{color:var(--text);background:#182940;border-color:#2a405a;font-weight:700}
.crumb-sep{flex:0 0 auto;color:#526984}
.selection-line{display:flex;align-items:center;justify-content:space-between;gap:10px;margin:9px 2px;
  min-height:23px;color:var(--muted);font-size:12px}
.selection-actions{display:flex;gap:6px;flex-wrap:wrap}
.selection-actions .btn{padding:7px 9px;font-size:11px}
.file-panel{border:1px solid var(--line);background:#101a2a;border-radius:17px;overflow:visible;
  box-shadow:var(--shadow)}
.file-panel.grid-mode .file-head{display:none}
.file-list{min-width:0}
.file-list.grid-view{display:grid;grid-template-columns:repeat(auto-fill,minmax(205px,1fr));gap:10px;padding:10px}
.grid-view .file-row{grid-template-columns:26px minmax(0,1fr) 34px;grid-template-areas:"check main menu" "icon main menu";gap:5px 9px;min-height:84px;border:1px solid #2a3e57;border-radius:13px;background:linear-gradient(145deg,#15243a,#111d2d);padding:11px}
.grid-view .file-row:last-child{border-bottom:1px solid #2a3e57}
.grid-view .check{grid-area:check;align-self:center}
.grid-view .file-icon{grid-area:icon;width:26px;height:26px;border-radius:8px;font-size:9px}
.grid-view .file-main{grid-area:main;align-self:center}
.grid-view .actions{grid-area:menu;align-self:center}
.file-icon.kind-folder{background:#3a3425;color:#f1ce83}
.file-icon.kind-image{background:#243a55;color:#a9d8ff}
.file-icon.kind-video{background:#3b2d50;color:#d9b8ff}
.file-icon.kind-audio{background:#3b2f3c;color:#ffc3df}
.file-icon.kind-code{background:#21403e;color:#a4f0dc}
.file-icon.kind-archive{background:#453927;color:#f3d19c}
.file-icon.kind-document{background:#263b57;color:#a9cbff}
.file-icon.kind-other{background:#20334c;color:#b5d1f6}
.file-meta{display:flex;align-items:center;gap:7px;flex-wrap:wrap}
.file-tag{display:inline-flex;align-items:center;padding:2px 6px;border:1px solid #344a64;border-radius:6px;color:#90a9c5;font-size:9px;letter-spacing:.05em}
.file-head{display:grid;grid-template-columns:26px 26px minmax(0,1fr) 38px;gap:10px;
  align-items:center;padding:11px 14px;color:#8096b1;font-size:10px;text-transform:uppercase;
  letter-spacing:.12em;border-bottom:1px solid var(--line)}
.file-row{position:relative;display:grid;grid-template-columns:26px 26px minmax(0,1fr) 38px;
  gap:10px;align-items:center;min-height:66px;padding:10px 14px;border-bottom:1px solid #223149}
.file-row:last-child{border-bottom:0}
.file-row:hover{background:#15243a88}
.check{width:17px;height:17px;margin:0;accent-color:var(--accent);cursor:pointer}
.file-icon{width:26px;height:30px;display:grid;place-items:center;border-radius:8px;
  background:#20334c;color:#b5d1f6;font-size:16px}
.file-icon.dir{background:#3a3425;color:#f1ce83}
.file-main{min-width:0}
.file-name{display:block;width:100%;min-width:0;padding:0;border:0;background:transparent;
  text-align:left;color:var(--text);font-weight:650;overflow:hidden;text-overflow:ellipsis;
  white-space:nowrap}
.file-name:hover{color:var(--accent)}
.file-meta{margin-top:3px;color:var(--muted);font-size:11px}.file-location{display:block;margin-top:2px;color:#7891ad;font-size:10px;overflow-wrap:anywhere}
.actions{position:relative;justify-self:end}
.actions summary{list-style:none;width:34px;height:34px;display:grid;place-items:center;border:1px solid var(--line);
  border-radius:10px;background:#142239;color:#bdcce0;font-size:20px;cursor:pointer}
.actions summary::-webkit-details-marker{display:none}
.menu{position:absolute;right:0;top:39px;z-index:4;width:158px;padding:5px;border:1px solid var(--line);
  border-radius:12px;background:#17263b;box-shadow:0 14px 32px #0009}
.menu button{display:block;width:100%;padding:9px 10px;border:0;border-radius:8px;background:transparent;
  text-align:left;font-size:12px}
.menu button:hover{background:#263b56}
.empty{padding:36px 16px;text-align:center;color:var(--muted)}
.drop{margin-top:14px;border:1px dashed #45617d;border-radius:15px;padding:15px;text-align:center;
  color:#a9bfd8;background:#111d2e88;font-size:12px}
.drop.drag{border-color:var(--accent);background:#163b3a}
.progress{height:5px;margin:10px auto 0;max-width:420px;overflow:hidden;border-radius:99px;background:#26364b}
.progress span{display:block;width:0;height:100%;background:var(--accent);transition:width .12s}
.note{margin:14px 3px 0;color:#7187a2;font-size:11px;line-height:1.55}
.preview{position:fixed;inset:0;z-index:30;display:none;align-items:center;justify-content:center;padding:12px;background:#030914dd;backdrop-filter:blur(8px)}
.preview.open{display:flex}.preview-card{width:min(980px,100%);height:min(88vh,900px);display:flex;flex-direction:column;overflow:hidden;border:1px solid #38516d;border-radius:18px;background:#101b2c;box-shadow:0 24px 80px #000b}
.preview-head{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:11px 14px;border-bottom:1px solid var(--line)}
.preview-title{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:13px;font-weight:700}
.preview-actions{display:flex;gap:7px;flex:0 0 auto}.preview-frame{width:100%;height:100%;min-height:0;border:0;background:#fff}
.preview-hint{padding:9px 13px;color:var(--muted);font-size:11px;border-top:1px solid var(--line)}
.file-row{transition:background .15s ease}.btn.zip{background:linear-gradient(135deg,#b6a4ff,#8c9cff);border-color:#a99cff;color:#15172c}
@media(max-width:600px){.preview{padding:0}.preview-card{width:100%;height:100%;border-radius:0;border:0}.preview-head{padding:10px}.preview-actions .btn{padding:8px 9px}}
.toast{position:fixed;z-index:20;left:50%;bottom:calc(18px + env(safe-area-inset-bottom));max-width:calc(100vw - 28px);
  transform:translate(-50%,18px);opacity:0;pointer-events:none;padding:11px 15px;border:1px solid #47617e;
  border-radius:12px;background:#1a2b42;color:var(--text);box-shadow:var(--shadow);
  transition:.2s ease;font-size:13px;text-align:center;overflow-wrap:anywhere}
.toast.show{opacity:1;transform:translate(-50%,0)}
@media(max-width:600px){
  .metrics{grid-template-columns:repeat(4,minmax(0,1fr));gap:6px}
  .metric{padding:9px}.metric span{font-size:9px}.metric b{font-size:16px}
  .secondary-row{align-items:stretch}
  .control-label{flex:1 1 30%;flex-direction:column;align-items:flex-start}
  .control-label select{width:100%;max-width:none}
  .view-toggle{flex:1 1 100%;margin-left:0}
  .file-list.grid-view{grid-template-columns:repeat(2,minmax(0,1fr));gap:7px;padding:8px}
  .grid-view .file-row{grid-template-columns:22px minmax(0,1fr) 28px;padding:9px;gap:5px}
  .grid-view .actions summary{width:28px;height:30px}
  .crumb{max-width:130px;padding:6px 7px}
}
@media(max-width:600px){
  main{padding:17px 12px 32px}
  .top-inner{padding:11px 13px}
  .intro{align-items:center}
  .lead{font-size:12px;max-width:230px}
  .storage-grid{gap:8px;margin:14px 0}
  .storage{padding:11px;border-radius:14px}
  .storage-name{font-size:13px}
  .storage-space{font-size:11px}
  .toolbar{padding:10px;border-radius:15px}
  .tool-row .btn{flex:1 1 auto}
  .file-head{padding:9px 10px;grid-template-columns:22px 22px minmax(0,1fr) 34px}
  .file-row{padding:10px;gap:8px;grid-template-columns:22px 22px minmax(0,1fr) 34px}
  .file-name{font-size:13px}
  .selection-line{align-items:flex-start;flex-direction:column}
  .selection-actions{width:100%}
  .selection-actions .btn{flex:1}
}
@media(max-width:360px){
  .brand-sub{display:none}
  .brand-title{font-size:12px;letter-spacing:.03em}
  .ip-pill{font-size:10px;padding:6px 7px}
  .storage-space{font-size:10px}
  .btn{font-size:12px;padding:9px}
}

/* Mobile-first polish and interaction states */
button,.tab,.storage,.file-row,.crumb{ -webkit-tap-highlight-color:transparent }
.btn,.tab,.storage,.up,.actions summary{transition:background .16s ease,border-color .16s ease,transform .12s ease,box-shadow .16s ease}
.btn:hover:not(:disabled),.tab:hover,.storage:hover,.up:hover,.actions summary:hover{border-color:#5de0c288;box-shadow:0 4px 16px #02071144}
.search{min-height:42px}
.file-row:focus-within{background:#173047}
.file-row.selected{background:#173b3a}
.toast{position:fixed;left:50%;bottom:max(18px,env(safe-area-inset-bottom));z-index:60;max-width:min(92vw,560px);padding:11px 16px;border:1px solid #42627c;border-radius:13px;background:#17283d;color:var(--text);box-shadow:0 12px 36px #0009;opacity:0;pointer-events:none;transform:translate(-50%,12px);transition:opacity .2s,transform .2s;font-size:13px;text-align:center}
.toast.show{opacity:1;transform:translate(-50%,0)}
@media(max-width:620px){
 main{padding:16px 12px 30px}
 .top-inner{padding:10px 12px}
 .intro{align-items:flex-start}
 .storage-grid{gap:8px}
 .storage{padding:12px}
 .metrics{grid-template-columns:repeat(2,minmax(0,1fr));gap:7px}
 .metric{padding:9px 11px}
 .metric b{font-size:17px}
 .toolbar{padding:10px;border-radius:15px}
 .tool-row{gap:7px}
 .tool-row>.btn{flex:1 1 auto}
 .search-wrap{flex-basis:100%}
 .secondary-row{align-items:stretch}
 .control-label{flex:1 1 44%;justify-content:space-between}
 .control-label select{max-width:60%}
 .view-toggle{margin-left:0;flex:1 1 100%}
 .selection-line{align-items:flex-start;flex-direction:column}
 .selection-actions{width:100%}
 .selection-actions .btn{flex:1 1 auto}
 .file-row{grid-template-columns:22px 24px minmax(0,1fr) 34px;gap:7px;padding:10px}
 .file-list.grid-view{grid-template-columns:repeat(auto-fill,minmax(145px,1fr));gap:7px;padding:7px}
 .grid-view .file-row{padding:9px;min-height:88px}
 .ip-pill{font-size:10px;padding:6px 8px}
}
@media(prefers-reduced-motion:reduce){*,*::before,*::after{scroll-behavior:auto!important;transition:none!important;animation:none!important}}
/* Refined visual hierarchy and touch targets */
:root{--accent:#65d9c1;--accent-soft:#65d9c11c;--line:#2b405b;--panel:#121f32}
.top{box-shadow:0 8px 28px #02071155}
.logo{border-radius:13px;letter-spacing:-.08em}
.storage{position:relative;overflow:hidden}
.storage::after{content:"";position:absolute;inset:auto -24px -46px auto;width:110px;height:110px;border-radius:50%;background:var(--glow);pointer-events:none}
.storage.active{background:linear-gradient(145deg,#193c43,#122438);border-color:#65d9c188}
.metric{transition:border-color .16s ease,background .16s ease}
.metric:focus-within,.metric:hover{border-color:#45617e;background:#14243a}
.btn:focus-visible,.tab:focus-visible,.storage:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
.file-row.selected{background:linear-gradient(90deg,#17413eaa,#17304788);box-shadow:inset 3px 0 #65d9c1}
.file-row.selected .file-name{color:#b8ffed}
.file-row .check{width:19px;height:19px}
.empty{min-height:110px;display:grid;place-items:center}
.drop{transition:border-color .18s,background .18s}
.drop.drag{border-style:solid;box-shadow:inset 0 0 0 1px var(--accent),0 0 22px #65d9c122}
@media(max-width:600px){
 .file-row{min-height:70px}
 .btn,.tab,.up{min-height:42px}
 .actions summary{width:38px;height:38px}
}
.file-row:focus-within{outline:1px solid #65d9c155;outline-offset:-1px}
.actions[open] .menu{animation:menuIn .12s ease-out}
@keyframes menuIn{from{opacity:0;transform:translateY(-4px)}to{opacity:1;transform:translateY(0)}}
@media(max-width:600px){.search-clear{flex-basis:42px;width:42px}}
</style>
</head>
<body>
<header class="top">
  <div class="top-inner">
    <div class="brand">
      <div class="logo">S3</div>
      <div><div class="brand-title">STICK S3 · FILE HUB</div><div class="brand-sub">Локальный файловый менеджер</div></div>
    </div>
    <div class="ip-pill" id="ipPill">● 192.168.4.1</div>
  </div>
</header>
<main>
  <section class="intro">
    <div><h1>Файлы устройства</h1><p class="lead">Управление microSD и внутренней памятью в одной панели.</p></div>
    <button class="refresh" id="refreshBtn" type="button">↻ Обновить</button>
  </section>

  <section class="storage-grid" aria-label="Хранилища">
    <button class="storage active" id="sdCard" data-volume="sd" type="button">
      <div class="storage-head"><span class="storage-name">▤ microSD</span><span class="badge off" id="sdBadge">Проверка</span></div>
      <div class="storage-space" id="sdSpace">Получение данных…</div>
      <div class="storage-meter"><span id="sdMeter"></span></div>
    </button>
    <button class="storage" id="flashCard" data-volume="flash" type="button">
      <div class="storage-head"><span class="storage-name">▣ Внутренняя память</span><span class="badge off" id="flashBadge">Проверка</span></div>
      <div class="storage-space" id="flashSpace">Получение данных…</div>
      <div class="storage-meter"><span id="flashMeter"></span></div>
    </button>
  </section>
  <section class="metrics" aria-label="Статистика файлов">
    <div class="metric"><span>Показано</span><b id="metricItems">0</b></div>
    <div class="metric"><span>Файлы</span><b id="metricFiles">0</b></div>
    <div class="metric"><span>Папки</span><b id="metricFolders">0</b></div>
    <div class="metric"><span>Выбрано</span><b id="metricSelected">0</b></div>
  </section>

  <section class="toolbar">
    <div class="vol-tabs">
      <button class="tab active" id="sdTab" data-volume="sd" type="button">microSD</button>
      <button class="tab" id="flashTab" data-volume="flash" type="button">Внутренняя память</button>
    </div>
    <div class="tool-row">
      <label class="search-wrap"><input class="search" id="search" type="search" placeholder="Поиск по всему хранилищу…" autocomplete="off"><button class="search-clear" id="clearSearchBtn" type="button" aria-label="Очистить поиск" title="Очистить поиск" disabled>×</button></label>
      <button class="btn primary" id="uploadBtn" type="button">＋ Загрузить</button>
      <button class="btn subtle" id="folderBtn" type="button">＋ Папка</button>
      <button class="btn subtle" id="selectBtn" type="button">Выбрать всё</button>
    </div>
    <div class="tool-row secondary-row">
      <label class="control-label"><span>Показывать</span><select id="filterSelect"><option value="all">Всё</option><option value="files">Только файлы</option><option value="folders">Только папки</option></select></label>
      <label class="control-label"><span>Сортировка</span><select id="sortSelect"><option value="name">По имени</option><option value="size">По размеру</option><option value="type">По типу</option></select></label>
      <button class="btn subtle" id="sortDirectionBtn" type="button" aria-label="Изменить направление сортировки">↑ А–Я</button>
      <button class="btn subtle view-toggle" id="viewBtn" type="button" aria-pressed="false">▦ Карточки</button>
    </div>
  </section>

  <div class="pathbar">
    <button class="up" id="upBtn" type="button" aria-label="На уровень выше">↑</button>
    <div class="breadcrumbs" id="breadcrumbs" aria-label="Путь к папке"></div>
  </div>
  <div class="selection-line">
    <span id="itemCount">Загрузка списка…</span>
    <div class="selection-actions">
      <button class="btn zip" id="zipBtn" type="button" disabled>⇩ ZIP выбранного</button>
      <button class="btn subtle" id="zipAllBtn" type="button">⇩ ZIP всей памяти</button>
      <button class="btn subtle" id="clearSelectionBtn" type="button" disabled>× Снять выбор</button>
      <button class="btn subtle" id="invertSelectionBtn" type="button">⇄ Инвертировать</button>
      <button class="btn subtle" id="copyBtn" type="button" disabled>⇄ Копировать</button>
      <button class="btn subtle" id="moveBtn" type="button" disabled>↗ Переместить</button>
      <button class="btn danger" id="deleteBtn" type="button" disabled>Удалить</button>
    </div>
  </div>

  <section class="file-panel">
    <div class="file-head"><span></span><span></span><span>Имя / размер</span><span></span></div>
    <div id="fileList" class="file-list"><div class="empty">Подключение к устройству…</div></div>
  </section>
  <input id="fileInput" type="file" multiple hidden>
  <div class="drop" id="dropZone">Перетащите файлы сюда или используйте кнопку «Загрузить».<div id="uploadStatus"></div><div class="progress"><span id="progressBar"></span></div></div>
  <p class="note">Передача идёт напрямую по локальной Wi‑Fi сети. Не извлекайте microSD и не выключайте устройство во время записи. При перемещении между хранилищами сначала создаётся копия; исходник удаляется только после успешного копирования.</p>
  <p class="note">📁 Чтобы скопировать папки на телефон без ZIP, подключите в файловом менеджере телефона WebDAV: <b>http://192.168.4.1:8080/</b>. Это доступ только для чтения; внутри будут папки microSD и «Внутренняя память».</p>
</main>
<iframe id="zipDownloadFrame" name="zipDownloadFrame" title="Загрузка ZIP" hidden></iframe>
<div class="toast" id="toast" role="status" aria-live="polite"></div>
<div class="preview" id="preview" role="dialog" aria-modal="true" aria-label="Просмотр файла"><section class="preview-card">
<header class="preview-head"><div class="preview-title" id="previewTitle">Просмотр файла</div><div class="preview-actions">
<button class="btn subtle" id="previewDownload" type="button">Скачать</button><button class="btn danger" id="previewClose" type="button">Закрыть</button></div></header>
<iframe class="preview-frame" id="previewFrame" title="Содержимое файла"></iframe><div class="preview-hint">Файл отображается в браузере телефона. Если формат не поддерживается браузером, используйте «Скачать».</div>
</section></div>

<script>
(function(){
'use strict';
const $ = id => document.getElementById(id);
function loadUiPrefs(){
  try{return JSON.parse(localStorage.getItem('stickS3FileHubPrefs')||'{}')||{};}catch(_){return {};}
}
const savedPrefs=loadUiPrefs();
const state = {volume:['sd','flash'].includes(savedPrefs.volume)?savedPrefs.volume:'sd',
  paths:{sd:typeof savedPrefs.sdPath==='string'?savedPrefs.sdPath:'/',
         flash:typeof savedPrefs.flashPath==='string'?savedPrefs.flashPath:'/'},
  items:[],selected:new Set(),info:null,
  uploading:false,view:savedPrefs.view==='grid'?'grid':'list',
  filter:['all','files','folders'].includes(savedPrefs.filter)?savedPrefs.filter:'all',
  sort:['name','size','type'].includes(savedPrefs.sort)?savedPrefs.sort:'name',
  sortDesc:!!savedPrefs.sortDesc};
let toastTimer = 0;
let refreshSerial = 0;
let searchTimer = 0;
let lastSelectedIndex = -1;
function notify(message){
  $('toast').textContent = message;
  $('toast').classList.add('show');
  $('toast').style.pointerEvents = 'none';
  clearTimeout(toastTimer);
  toastTimer = setTimeout(()=>$('toast').classList.remove('show'),2600);
}
function showLoading(msg){
  clearTimeout(toastTimer);
  $('toast').textContent = msg;
  $('toast').classList.add('show');
  $('toast').style.pointerEvents = 'auto';
  document.body.style.pointerEvents = 'none';
}
function hideLoading(){
  $('toast').classList.remove('show');
  $('toast').style.pointerEvents = 'none';
  document.body.style.pointerEvents = '';
}
function formatBytes(value){
  let n = Number(value)||0;
  if(n < 1024) return n+' Б';
  const units=['КБ','МБ','ГБ'];
  let i=-1;
  do{n/=1024;i++;}while(n>=1024 && i<units.length-1);
  return n.toFixed(1)+' '+units[i];
}
function currentPath(){return state.paths[state.volume]||'/';}
function saveUiPrefs(){
  try{localStorage.setItem('stickS3FileHubPrefs',JSON.stringify({
    volume:state.volume,sdPath:state.paths.sd,flashPath:state.paths.flash,
    view:state.view,filter:state.filter,sort:state.sort,sortDesc:state.sortDesc
  }));}catch(_){}
}
function basename(path){return path.substring(path.lastIndexOf('/')+1);}
function joinPath(a,b){return (a==='/'?'':a)+'/'+b;}
function itemPath(item){return item.path||joinPath(currentPath(),item.name);}
async function request(url, options){
  const response = await fetch(url, options||{});
  const type = response.headers.get('content-type')||'';
  if(!type.includes('application/json')){
    const message = (await response.text()).slice(0,180);
    const error=new Error(message||('Ошибка HTTP '+response.status));error.status=response.status;throw error;
  }
  const data = await response.json();
  if(!response.ok || data.ok===false){const error=new Error(data.error||('Ошибка HTTP '+response.status));error.status=response.status;throw error;}
  return data;
}
function post(url, values){
  const body = new URLSearchParams(values||{});
  if(!body.has('vol')) body.set('vol',state.volume);
  return request(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
}
function showStats(volume, data){
  const prefix=volume==='sd'?'sd':'flash';
  const badge=$(prefix+'Badge');
  const space=$(prefix+'Space');
  const meter=$(prefix+'Meter');
  const card=$(volume==='sd'?'sdCard':'flashCard');
  const ready=!!(data&&data.ready);
  const used=ready&&Number(data.total)>0?Math.min(100,Math.max(0,Number(data.used)/Number(data.total)*100)):0;
  badge.textContent=ready?'Доступно':'Нет доступа';
  badge.classList.toggle('off',!ready);
  space.textContent=ready?('Занято '+formatBytes(data.used)+' / '+formatBytes(data.total)+' · Свободно '+formatBytes(data.free)):'Нет файловой системы';
  meter.style.width=used.toFixed(1)+'%';
  card.classList.toggle('active',state.volume===volume);
}
function updateMetrics(visible){
  const items=visible||state.items;
  $('metricItems').textContent=String(items.length);
  $('metricFiles').textContent=String(items.filter(item=>!item.dir).length);
  $('metricFolders').textContent=String(items.filter(item=>item.dir).length);
  $('metricSelected').textContent=String(state.selected.size);
}
function renderBreadcrumbs(){
  const root=$('breadcrumbs');root.replaceChildren();
  const parts=currentPath().split('/').filter(Boolean);
  const add=(label,path,index)=>{
    if(index) {const sep=document.createElement('span');sep.className='crumb-sep';sep.textContent='›';root.appendChild(sep);}
    const button=document.createElement('button');button.type='button';
    button.className='crumb'+(index===parts.length?' current':'');
    button.textContent=label;button.title=path;
    button.addEventListener('click',()=>{$('search').value='';$('clearSearchBtn').disabled=true;state.paths[state.volume]=path;state.selected.clear();saveUiPrefs();refresh();});
    root.appendChild(button);
  };
  add('Хранилище','/',0);
  let path='';
  parts.forEach((part,i)=>{path+='/'+part;add(part,path,i+1);});
}
function renderStats(data){
  state.info=data;
  $('ipPill').textContent='● '+(data.ip||'192.168.4.1');
  showStats('sd',data.sd);
  showStats('flash',data.flash);
}
function setVolume(volume){
  if(volume!=='sd'&&volume!=='flash') return;
  if(state.uploading){notify('Дождитесь завершения загрузки файлов');return;}
  state.volume=volume;
  state.selected.clear();
  saveUiPrefs();
  $('sdTab').classList.toggle('active',volume==='sd');
  $('flashTab').classList.toggle('active',volume==='flash');
  $('sdCard').classList.toggle('active',volume==='sd');
  $('flashCard').classList.toggle('active',volume==='flash');
  refresh();
}
function openFlashStorage(){
  if(!state.info||state.info.flash.ready){setVolume('flash');return;}
  if(!confirm('Внутренняя файловая система ещё не создана. Инициализировать её сейчас? Это очистит только раздел внутренней памяти.'))return;
  const body=new URLSearchParams({confirm:'format'});
  request('/api/flash/init',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body})
    .then(()=>{notify('Внутренняя память подготовлена');setVolume('flash');})
    .catch(error=>notify(error.message));
}
function updateSelection(){
  const count=state.selected.size;
  $('itemCount').textContent=count?('Выбрано: '+count):('Элементов: '+state.items.length);
  $('metricSelected').textContent=String(count);
  $('zipBtn').disabled=count===0;
  $('zipAllBtn').disabled=!(state.info&&state.info[state.volume]&&state.info[state.volume].ready);
  $('clearSelectionBtn').disabled=count===0;
  $('copyBtn').disabled=count===0;
  $('moveBtn').disabled=count===0;
  $('deleteBtn').disabled=count===0;
  $('selectBtn').textContent='Выбрать всё';
}
function menuButton(menu,label,handler,danger){
  const button=document.createElement('button');
  button.type='button';button.textContent=label;
  if(danger) button.style.color='#ff9da7';
  button.addEventListener('click',()=>{menu.parentElement.open=false;handler();});
  menu.appendChild(button);
}
function fileKind(name,isDir){
  if(isDir)return {label:'DIR',kind:'folder'};
  const ext=(name.split('.').pop()||'').toLowerCase();
  if(['jpg','jpeg','png','gif','webp','bmp','svg','heic','ico'].includes(ext))return {label:'IMG',kind:'image'};
  if(['mp4','mkv','mov','avi','webm','wmv','3gp'].includes(ext))return {label:'VID',kind:'video'};
  if(['mp3','wav','ogg','m4a','flac','aac','aiff'].includes(ext))return {label:'AUD',kind:'audio'};
  if(['zip','7z','rar','tar','gz'].includes(ext))return {label:'ZIP',kind:'archive'};
  if(['pdf','doc','docx','xls','xlsx','ppt','pptx','txt','md','csv','rtf'].includes(ext))return {label:'DOC',kind:'document'};
  if(['js','ts','cpp','c','h','py','html','css','json','xml','yaml','yml','ino'].includes(ext))return {label:'CODE',kind:'code'};
  return {label:ext?ext.slice(0,4).toUpperCase():'FILE',kind:'other'};
}
function visibleItems(){
  const query=$('search').value.trim().toLocaleLowerCase();
  const filter=$('filterSelect').value;
  const items=state.items.filter(item=>
    (!query||String(item.path||item.name).toLocaleLowerCase().includes(query))&&
    (filter==='all'||(filter==='files'&&!item.dir)||(filter==='folders'&&item.dir)));
  const sort=state.sort;
  items.sort((a,b)=>{
    if(a.dir!==b.dir)return a.dir?-1:1;
    let value=0;
    if(sort==='size')value=(Number(a.size)||0)-(Number(b.size)||0);
    else if(sort==='type')value=fileKind(a.name,false).label.localeCompare(fileKind(b.name,false).label,'ru')||a.name.localeCompare(b.name,'ru');
    else value=a.name.localeCompare(b.name,'ru');
    return state.sortDesc?-value:value;
  });
  return items;
}
function topLevelSelection(){
  const paths=Array.from(state.selected).sort((a,b)=>a.length-b.length);
  const roots=[];
  for(const path of paths){
    if(!roots.some(parent=>path===parent||path.startsWith(parent+'/')))roots.push(path);
  }
  return roots;
}
function renderList(){
  const root=$('fileList');
  root.replaceChildren();
  root.classList.toggle('grid-view',state.view==='grid');
  root.parentElement.classList.toggle('grid-mode',state.view==='grid');
  const items=visibleItems();
  updateMetrics(items);
  if(!items.length){
    const empty=document.createElement('div');empty.className='empty';
    const query=$('search').value.trim();
    empty.textContent=query?'Ничего не найдено':'Эта папка пока пуста';
    root.appendChild(empty);
    updateSelection();return;
  }
  for(const item of items){
    const path=itemPath(item);
    const row=document.createElement('article');row.className='file-row'+(state.selected.has(path)?' selected':'');
    const checkbox=document.createElement('input');checkbox.type='checkbox';checkbox.className='check';
    checkbox.checked=state.selected.has(path);checkbox.setAttribute('aria-label','Выбрать '+item.name);
    checkbox.addEventListener('change',event=>{
      const visible=visibleItems();const index=visible.findIndex(entry=>entry.name===item.name);
      if(event.shiftKey&&lastSelectedIndex>=0&&index>=0){
        const start=Math.min(lastSelectedIndex,index),end=Math.max(lastSelectedIndex,index);
        for(let i=start;i<=end;i++){const rangePath=itemPath(visible[i]);if(checkbox.checked)state.selected.add(rangePath);else state.selected.delete(rangePath);}
      }else if(checkbox.checked)state.selected.add(path);else state.selected.delete(path);
      lastSelectedIndex=index;renderList();
    });
    const kind=fileKind(item.name,item.dir);
    const icon=document.createElement('div');icon.className='file-icon kind-'+kind.kind;icon.textContent=kind.label;
    const main=document.createElement('div');main.className='file-main';
    const name=document.createElement('button');name.type='button';name.className='file-name';name.textContent=item.name;name.title=item.name;
    name.addEventListener('click',()=>item.dir?openFolder(path):preview(path));
    const meta=document.createElement('div');meta.className='file-meta';
    const size=document.createElement('span');size.textContent=item.dir?'Папка':formatBytes(item.size);
    const tag=document.createElement('span');tag.className='file-tag';tag.textContent=kind.label;
    meta.append(size,tag);
    if($('search').value.trim()){
      const location=document.createElement('span');location.className='file-location';
      const parent=path.substring(0,path.lastIndexOf('/'))||'/';location.textContent=parent;
      meta.appendChild(location);
    }
    main.append(name,meta);
    const details=document.createElement('details');details.className='actions';
    const summary=document.createElement('summary');summary.textContent='⋯';summary.setAttribute('aria-label','Действия для '+item.name);
    const menu=document.createElement('div');menu.className='menu';
    if(item.dir) menuButton(menu,'Открыть папку',()=>openFolder(path));
    else {
      menuButton(menu,'Открыть на телефоне',()=>preview(path));
      menuButton(menu,'Скачать файл',()=>download(path));
    }
    menuButton(menu,'Копировать путь',()=>copyPath(path));
    menuButton(menu,'Информация',()=>showFileInfo(item,path));
    menuButton(menu,'Переименовать',()=>renameItem(path));
    menuButton(menu,'Удалить',()=>deleteItem(path),true);
    details.append(summary,menu);
    row.append(checkbox,icon,main,details);root.appendChild(row);
  }
  updateSelection();
}
async function refresh(){
  const ticket=++refreshSerial;
  const volume=state.volume,path=currentPath();
  state.items=[];
  renderBreadcrumbs();
  $('fileList').innerHTML='<div class="empty">Загрузка списка…</div>';
  try{
    const info=await request('/api/info');
    if(ticket!==refreshSerial)return;
    renderStats(info);
    const query=$('search').value.trim();
    const data=await request('/api/list?vol='+encodeURIComponent(volume)+'&p='+encodeURIComponent(path)+'&q='+encodeURIComponent(query));
    if(ticket!==refreshSerial||volume!==state.volume||path!==currentPath())return;
    state.items=data.items||[];
    renderList();renderBreadcrumbs();
    if(data.incomplete)notify('Поиск завершён не полностью: устройство не смогло открыть одну из папок.');
    if(state.info&&!state.info[state.volume].ready)notify('Выбранное хранилище недоступно');
  }catch(error){
    if(ticket!==refreshSerial)return;
    if(error.status===404&&path!=='/'){
      state.paths[volume]='/';saveUiPrefs();notify('Сохранённая папка не найдена. Открыта корневая папка.');
      return refresh();
    }
    $('fileList').innerHTML='<div class="empty">Не удалось загрузить список: '+escapeText(error.message)+'</div>';
    $('itemCount').textContent='Нет данных';
    notify(error.message);
  }
}

function escapeText(value){
  return String(value).replace(/[&<>"]/g,ch=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[ch]));
}
function openFolder(path){$('search').value='';$('clearSearchBtn').disabled=true;state.paths[state.volume]=path;state.selected.clear();saveUiPrefs();refresh();}
function goUp(){
  $('search').value='';$('clearSearchBtn').disabled=true;
  const path=currentPath();
  if(path==='/') return;
  const parent=path.substring(0,path.lastIndexOf('/'))||'/';
  state.paths[state.volume]=parent;state.selected.clear();saveUiPrefs();refresh();
}
function download(path){window.location.href='/download?vol='+encodeURIComponent(state.volume)+'&p='+encodeURIComponent(path);}
async function copyPath(path){
  const value=state.volume+':'+path;
  try{if(navigator.clipboard&&window.isSecureContext)await navigator.clipboard.writeText(value);else{
    const field=document.createElement('textarea');field.value=value;field.style.position='fixed';field.style.opacity='0';document.body.appendChild(field);field.select();
    const copied=document.execCommand('copy');field.remove();if(!copied)throw new Error('Буфер обмена недоступен');
  }notify('Путь скопирован: '+value);}catch(_){notify('Не удалось скопировать путь');}
}
function showFileInfo(item,path){
  const kind=fileKind(item.name,item.dir);
  notify((item.dir?'Папка':'Файл')+' · '+kind.label+' · '+(item.dir?'—':formatBytes(item.size))+' · '+state.volume+':'+path);
}
function preview(path){
  $('previewTitle').textContent=basename(path);
  $('previewDownload').onclick=()=>download(path);
  $('previewFrame').src='/view?vol='+encodeURIComponent(state.volume)+'&p='+encodeURIComponent(path)+'&t='+Date.now();
  $('preview').classList.add('open');document.body.style.overflow='hidden';
}
function closePreview(){
  $('preview').classList.remove('open');$('previewFrame').src='about:blank';document.body.style.overflow='';
}
function submitZipDownload(allStorage){
  const paths=allStorage?[]:topLevelSelection();
  if(!allStorage&&!paths.length)return;
  if(paths.length>512){notify('За один ZIP выберите не более 512 элементов');return;}

  const button=$(allStorage?'zipAllBtn':'zipBtn');
  const original=button.textContent;
  button.disabled=true;button.setAttribute('aria-busy','true');
  button.textContent='Подготовка ZIP…';
  showLoading('⏳ Создание ZIP... Не закрывайте страницу.');

  const form=document.createElement('form');
  form.method='POST';form.action='/api/zip';form.target='zipDownloadFrame';
  form.style.display='none';
  const addField=(name,value)=>{
    const input=document.createElement('input');
    input.type='hidden';input.name=name;input.value=value;form.appendChild(input);
  };
  addField('vol',state.volume);
  if(allStorage)addField('all','1');
  else addField('paths',paths.join('\n'));

  document.body.appendChild(form);
  try {
    form.submit();
  } catch(error) {
    form.remove();
    hideLoading();
    button.disabled=false;
    button.removeAttribute('aria-busy');
    button.textContent=original;
    notify('Не удалось запустить ZIP: '+error.message);
    return;
  }
  form.remove();

  setTimeout(()=>{
    hideLoading();
    button.disabled=false;
    button.removeAttribute('aria-busy');
    button.textContent=original;
  },5000);
}
function downloadZipSelected(){submitZipDownload(false);}
function downloadZipAll(){submitZipDownload(true);}

async function folder(){
  const name=prompt('Название новой папки');
  if(name===null||!name.trim()) return;
  try{await post('/api/mkdir',{path:joinPath(currentPath(),name.trim())});notify('Папка создана');refresh();}
  catch(error){notify(error.message);}
}
async function renameItem(path){
  const old=basename(path);const next=prompt('Новое имя',old);
  if(next===null||!next.trim()||next.trim()===old)return;
  try{
    await post('/api/rename',{from:path,name:next.trim()});
    state.selected.delete(path);notify('Имя изменено');refresh();
  }catch(error){notify(error.message);}
}
async function deleteItem(path){
  if(!confirm('Удалить «'+basename(path)+'»? Если это папка, её содержимое тоже будет удалено.'))return;
  try{await post('/api/delete',{path});state.selected.delete(path);notify('Удалено');refresh();}
  catch(error){notify(error.message);}
}
async function deleteSelected(){
  const paths=topLevelSelection();
  if(!paths.length)return;
  if(!confirm('Удалить выбранные элементы ('+paths.length+')? Все выбранные папки будут удалены вместе с содержимым.'))return;
  let removed=0;const failures=[];
  for(const path of paths){
    try{await post('/api/delete',{path});removed++;state.selected.delete(path);}
    catch(error){failures.push(basename(path)+': '+error.message);}
  }
  refresh();
  if(failures.length)notify('Удалено: '+removed+' из '+paths.length+'. Ошибки: '+failures.slice(0,2).join(' | '));
  else notify('Удалено элементов: '+removed);
}
async function transferSelected(mode){
  const paths=topLevelSelection();
  if(!paths.length)return;
  const targetVolume=state.volume==='sd'?'flash':'sd';
  const storage=state.info&&state.info[targetVolume];
  if(!storage||!storage.ready){notify('Целевое хранилище недоступно');return;}
  const defaultDir=state.paths[targetVolume]||'/';
  const targetDirRaw=prompt('Папка назначения в '+(targetVolume==='sd'?'microSD':'внутренней памяти')+':',''+defaultDir);
  if(targetDirRaw===null)return;
  let targetDir=targetDirRaw.trim()||'/';
  if(!targetDir.startsWith('/'))targetDir='/'+targetDir;
  let succeeded=0;const failures=[];
  for(let i=0;i<paths.length;i++){
    const source=paths[i];
    try{
      await post('/api/transfer',{
        fromVol:state.volume,toVol:targetVolume,from:source,
        to:joinPath(targetDir,basename(source)),mode:mode
      });
      succeeded++;state.selected.delete(source);
    }catch(error){failures.push(basename(source)+': '+error.message);}
  }
  refresh();
  if(failures.length)notify((mode==='move'?'Перемещено: ':'Скопировано: ')+succeeded+' из '+paths.length+'. Ошибки: '+failures.slice(0,2).join(' | '));
  else notify((mode==='move'?'Перемещено элементов: ':'Скопировано элементов: ')+succeeded);
}
function invertSelection(){
  const visible=visibleItems();if(!visible.length)return;
  for(const item of visible){const path=itemPath(item);if(state.selected.has(path))state.selected.delete(path);else state.selected.add(path);}
  renderList();notify('Выбор видимых элементов инвертирован');
}
function selectAll(){
  const visible=visibleItems();
  if(!visible.length)return;
  for(const item of visible)state.selected.add(itemPath(item));
  renderList();
  notify('Выбраны все отображаемые элементы: '+visible.length);
}

function uploadFiles(files){
  const list=Array.from(files||[]);
  if(!list.length||state.uploading)return;
  const volume=state.volume,directory=currentPath();
  state.uploading=true;$('uploadBtn').disabled=true;
  (async()=>{
    let succeeded=0;const failures=[];
    for(let i=0;i<list.length;i++){
      const file=list[i];
      $('uploadStatus').textContent='Файл '+(i+1)+' из '+list.length+' · '+file.name;
      $('progressBar').style.width=Math.round(i/list.length*100)+'%';
      try{
        await new Promise((resolve,reject)=>{
          const form=new FormData();form.append('file',file,file.name);
          const xhr=new XMLHttpRequest();
          xhr.open('POST','/upload?vol='+encodeURIComponent(volume)+'&dir='+encodeURIComponent(directory));
          xhr.timeout=120000;
          xhr.upload.onprogress=event=>{
            if(event.lengthComputable){
              const totalProgress=(i+event.loaded/event.total)/list.length*100;
              $('progressBar').style.width=Math.round(totalProgress)+'%';
              $('uploadStatus').textContent='Файл '+(i+1)+' из '+list.length+' · '+Math.round(event.loaded/event.total*100)+'%';
            }
          };
          xhr.onload=()=>{
            let data={};try{data=JSON.parse(xhr.responseText);}catch(_){}
            if(xhr.status>=200&&xhr.status<300&&data.ok!==false)resolve();
            else reject(new Error(data.error||('HTTP '+xhr.status)));
          };
          xhr.onerror=()=>reject(new Error('Нет связи с устройством'));
          xhr.ontimeout=()=>reject(new Error('Истекло время ожидания загрузки'));
          xhr.send(form);
        });
        succeeded++;
      }catch(error){failures.push(file.name+': '+error.message);}
    }
    state.uploading=false;$('uploadBtn').disabled=false;
    $('fileInput').value='';$('progressBar').style.width='0';
    $('uploadStatus').textContent=failures.length?('Успешно: '+succeeded+' · Ошибок: '+failures.length):'Загрузка завершена';
    refresh();
    if(failures.length)notify('Загружено '+succeeded+' из '+list.length+'. Ошибки: '+failures.slice(0,2).join(' | '));
    else notify('Успешно загружено файлов: '+succeeded);
    setTimeout(()=>$('uploadStatus').textContent='',4500);
  })();
}
$('refreshBtn').addEventListener('click',refresh);
$('sdCard').addEventListener('click',()=>setVolume('sd'));
$('flashCard').addEventListener('click',openFlashStorage);
$('sdTab').addEventListener('click',()=>setVolume('sd'));
$('flashTab').addEventListener('click',()=>setVolume('flash'));
$('upBtn').addEventListener('click',goUp);
$('folderBtn').addEventListener('click',folder);
$('uploadBtn').addEventListener('click',()=>$('fileInput').click());
$('fileInput').addEventListener('change',event=>uploadFiles(event.target.files));
$('search').addEventListener('input',()=>{
  $('clearSearchBtn').disabled=!$('search').value;
  clearTimeout(searchTimer);
  searchTimer=setTimeout(refresh,260);
});
$('clearSearchBtn').addEventListener('click',()=>{
  $('search').value='';$('clearSearchBtn').disabled=true;clearTimeout(searchTimer);refresh();$('search').focus();
});
$('sdTab').classList.toggle('active',state.volume==='sd');
$('flashTab').classList.toggle('active',state.volume==='flash');
$('sdCard').classList.toggle('active',state.volume==='sd');
$('flashCard').classList.toggle('active',state.volume==='flash');
$('filterSelect').value=state.filter;
$('sortSelect').value=state.sort;
$('viewBtn').textContent=state.view==='grid'?'☰ Список':'▦ Карточки';
$('sortDirectionBtn').textContent=state.sortDesc?'↓ Я–А':'↑ А–Я';
$('viewBtn').setAttribute('aria-pressed',String(state.view==='grid'));
$('filterSelect').addEventListener('change',()=>{state.filter=$('filterSelect').value;saveUiPrefs();renderList();});
$('sortSelect').addEventListener('change',()=>{state.sort=$('sortSelect').value;saveUiPrefs();renderList();});
$('sortDirectionBtn').addEventListener('click',()=>{state.sortDesc=!state.sortDesc;$('sortDirectionBtn').textContent=state.sortDesc?'↓ Я–А':'↑ А–Я';saveUiPrefs();renderList();});
$('viewBtn').addEventListener('click',()=>{
  state.view=state.view==='list'?'grid':'list';
  $('viewBtn').textContent=state.view==='grid'?'☰ Список':'▦ Карточки';
  $('viewBtn').setAttribute('aria-pressed',String(state.view==='grid'));
  saveUiPrefs();renderList();
});
$('selectBtn').addEventListener('click',selectAll);
$('deleteBtn').addEventListener('click',deleteSelected);
$('clearSelectionBtn').addEventListener('click',()=>{
  state.selected.clear();renderList();notify('Выбор очищен');
});
$('invertSelectionBtn').addEventListener('click',invertSelection);
$('zipBtn').addEventListener('click',downloadZipSelected);
$('zipAllBtn').addEventListener('click',downloadZipAll);
$('zipDownloadFrame').addEventListener('load',()=>{
  try{
    const frame=$('zipDownloadFrame');
    const text=(frame.contentDocument&&frame.contentDocument.body)
      ?frame.contentDocument.body.innerText.trim():'';
    if(text.startsWith('{')){
      const data=JSON.parse(text);
      if(data.error||data.ok===false){
        hideLoading();
        notify('ZIP не создан: '+(data.error||'ошибка устройства'));
      }
    }
  }catch(_){}
});
$('copyBtn').addEventListener('click',()=>transferSelected('copy'));
$('moveBtn').addEventListener('click',()=>transferSelected('move'));
$('previewClose').addEventListener('click',closePreview);
$('preview').addEventListener('click',event=>{if(event.target===$('preview'))closePreview();});
document.addEventListener('keydown',event=>{
  const tag=(document.activeElement&&document.activeElement.tagName)||'';
  const editing=['INPUT','TEXTAREA','SELECT'].includes(tag)||document.activeElement?.isContentEditable;
  if(event.key==='Escape'){
    closePreview();document.querySelectorAll('details.actions[open]').forEach(node=>node.open=false);return;
  }
  if(event.key==='F5'){event.preventDefault();refresh();notify('Список обновлён');return;}
  if(event.key==='/'&&!event.ctrlKey&&!event.metaKey&&!editing){
    event.preventDefault();$('search').focus();return;
  }
  if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==='a'&&!editing){
    event.preventDefault();selectAll();return;
  }
  if((event.key==='Delete'||event.key==='Backspace')&&!editing&&state.selected.size){
    event.preventDefault();deleteSelected();return;
  }
});
const drop=$('dropZone');
drop.addEventListener('dragover',event=>{event.preventDefault();drop.classList.add('drag');});
drop.addEventListener('dragleave',()=>drop.classList.remove('drag'));
drop.addEventListener('drop',event=>{event.preventDefault();drop.classList.remove('drag');uploadFiles(event.dataTransfer.files);});
document.addEventListener('click',event=>{
  document.querySelectorAll('details.actions[open]').forEach(node=>{if(!node.contains(event.target))node.open=false;});
});
refresh();
})();
</script>
</body>
</html>
)HTML";

String jsonEscape(const String &value) {
  String out;
  out.reserve(value.length() + 8);
  for (size_t i = 0; i < value.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(value[i]);
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) out += ' ';
        else out += static_cast<char>(c);
        break;
    }
  }
  return out;
}

String number64(uint64_t value) {
  char buffer[24];
  snprintf(buffer, sizeof(buffer), "%llu", static_cast<unsigned long long>(value));
  return String(buffer);
}

String baseName(const String &path) {
  const int slash = path.lastIndexOf('/');
  return slash >= 0 ? path.substring(slash + 1) : path;
}

String parentPath(const String &path) {
  const int slash = path.lastIndexOf('/');
  if (slash <= 0) return "/";
  return path.substring(0, slash);
}

String normalizePath(String raw) {
  raw.replace('\\', '/');
  raw.trim();
  if (!raw.length()) return "/";
  if (!raw.startsWith("/")) raw = "/" + raw;

  String result = "/";
  int start = 1;
  while (start <= raw.length()) {
    int end = raw.indexOf('/', start);
    if (end < 0) end = raw.length();
    String part = raw.substring(start, end);
    if (part == "." || part == "..") return "";
    for (size_t i = 0; i < part.length(); ++i) {
      if (static_cast<unsigned char>(part[i]) < 0x20) return "";
    }
    if (part.length() > 255) return "";
    if (part.length()) {
      if (result.length() > 1) result += "/";
      result += part;
    }
    start = end + 1;
  }
  return result;
}

String normalizeName(String name) {
  name.replace('\\', '/');
  name.trim();
  if (!name.length() || name == "." || name == ".." || name.indexOf('/') >= 0) return "";
  if (name.length() > 180) return "";
  for (size_t i = 0; i < name.length(); ++i) {
    if (static_cast<unsigned char>(name[i]) < 0x20) return "";
  }
  return name;
}

bool sdAvailable() {
  return sdMounted && SD.cardType() != CARD_NONE;
}

FS *volumeFS(const String &volume) {
  if (volume == "flash") return flashMounted ? static_cast<FS *>(&LittleFS) : nullptr;
  if (volume == "sd") return sdAvailable() ? static_cast<FS *>(&SD) : nullptr;
  return nullptr;
}

bool isDirectory(FS *fs, const String &path) {
  if (!fs) return false;
  File file = fs->open(path);
  const bool result = file && file.isDirectory();
  if (file) file.close();
  return result;
}

bool parentExists(FS *fs, const String &path) {
  return isDirectory(fs, parentPath(path));
}

void sendError(int status, const String &message) {
  server.send(status, "application/json; charset=utf-8",
              "{\"ok\":false,\"error\":\"" + jsonEscape(message) + "\"}");
}

String storageStats(FS *fs, uint64_t total, uint64_t used) {
  if (!fs) return "{\"ready\":false,\"total\":0,\"used\":0,\"free\":0}";
  const uint64_t freeBytes = total > used ? total - used : 0;
  return "{\"ready\":true,\"total\":" + number64(total) +
         ",\"used\":" + number64(used) +
         ",\"free\":" + number64(freeBytes) + "}";
}

void handleInfo() {
  const bool sdOK = sdAvailable();
  const uint64_t sdTotal = sdOK ? SD.totalBytes() : 0;
  const uint64_t sdUsed = sdOK ? SD.usedBytes() : 0;
  const uint64_t flashTotal = flashMounted ? LittleFS.totalBytes() : 0;
  const uint64_t flashUsed = flashMounted ? LittleFS.usedBytes() : 0;

  String response = "{\"ok\":true,\"sd\":" +
    storageStats(sdOK ? static_cast<FS *>(&SD) : nullptr, sdTotal, sdUsed) +
    ",\"flash\":" +
    storageStats(flashMounted ? static_cast<FS *>(&LittleFS) : nullptr, flashTotal, flashUsed) +
    ",\"ssid\":\"" + String(AP_SSID) + "\",\"ip\":\"" + WiFi.softAPIP().toString() + "\"}";
  server.send(200, "application/json; charset=utf-8", response);
}

void handleFlashInit() {
  if (flashMounted) return sendError(409, "Внутренняя память уже доступна.");
  if (server.arg("confirm") != "format") return sendError(400, "Требуется подтверждение инициализации.");
  if (!LittleFS.format()) return sendError(500, "Не удалось подготовить внутреннюю файловую систему.");
  flashMounted = LittleFS.begin(false);
  if (!flashMounted) return sendError(500, "Форматирование выполнено, но подключить файловую систему не удалось.");
  server.send(200, "application/json", "{\"ok\":true}");
}

void appendListJsonEntry(const String &name, const String &fullPath, bool isDir,
                          uint64_t size, String &chunk, bool &first, uint32_t &count) {
  if (!first) chunk += ",";
  first = false;
  chunk += "{\"name\":\"";
  chunk += jsonEscape(name);
  chunk += "\",\"path\":\"";
  chunk += jsonEscape(fullPath);
  chunk += "\",\"dir\":";
  chunk += isDir ? "true" : "false";
  chunk += ",\"size\":";
  chunk += number64(size);
  chunk += "}";
  ++count;
  if (chunk.length() >= 1024) {
    server.sendContent(chunk);
    chunk = "";
    yield();
  }
}

String foldSearchText(const String &value) {
  String folded;
  folded.reserve(value.length());
  for (size_t i = 0; i < value.length();) {
    const uint8_t first = static_cast<uint8_t>(value[i]);
    if (first == 0xD0 && i + 1 < value.length()) {
      const uint8_t second = static_cast<uint8_t>(value[i + 1]);
      if (second >= 0x90 && second <= 0x9F) {
        folded += static_cast<char>(0xD0);
        folded += static_cast<char>(second + 0x20);
        i += 2;
        continue;
      }
      if (second >= 0xA0 && second <= 0xAF) {
        folded += static_cast<char>(0xD1);
        folded += static_cast<char>(second - 0x20);
        i += 2;
        continue;
      }
      if (second == 0x81) {
        folded += static_cast<char>(0xD1);
        folded += static_cast<char>(0x91);
        i += 2;
        continue;
      }
    }
    if (first >= 'A' && first <= 'Z') folded += static_cast<char>(first + ('a' - 'A'));
    else folded += static_cast<char>(first);
    ++i;
  }
  return folded;
}

void searchListRecursive(FS *fs, const String &rootPath, const String &query,
                         String &chunk, bool &first, uint32_t &count,
                         bool &traversalIncomplete) {
  if (!fs) return;

  // Iterative traversal keeps only one directory handle open at a time.
  std::vector<String> pending;
  pending.push_back(rootPath);

  while (!pending.empty()) {
    const String folderPath = pending.back();
    pending.pop_back();

    File directory = fs->open(folderPath);
    if (!directory || !directory.isDirectory()) {
      if (directory) directory.close();
      traversalIncomplete = true;
      continue;
    }

    File entry = directory.openNextFile();
    while (entry) {
      const String name = baseName(String(entry.name()));
      const bool isDir = entry.isDirectory();
      const uint64_t size = entry.size();
      const String fullPath = folderPath == "/" ? "/" + name : folderPath + "/" + name;
      entry.close();

      if (name.length()) {
        const String searchable = foldSearchText(fullPath);
        if (searchable.indexOf(query) >= 0) {
          appendListJsonEntry(name, fullPath, isDir, size, chunk, first, count);
        }
        if (isDir) pending.push_back(fullPath);
      }

      entry = directory.openNextFile();
      yield();
    }
    directory.close();
  }
}

void handleList() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно. Проверьте подключение и карту.");

  const String path = normalizePath(server.arg("p"));
  if (!path.length()) return sendError(400, "Некорректный путь.");

  String searchQuery = server.arg("q");
  searchQuery.trim();
  searchQuery = foldSearchText(searchQuery);
  const bool recursiveSearch = searchQuery.length() > 0;
  const String listRoot = recursiveSearch ? "/" : path;

  File directory = fs->open(listRoot);
  if (!directory || !directory.isDirectory()) {
    if (directory) directory.close();
    return sendError(404, "Папка не найдена.");
  }

  // No synthetic records, page caps or "load more": enumerate real filesystem entries.
  // A non-empty search walks every directory in the selected storage.
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json; charset=utf-8", "");

  String chunk;
  chunk.reserve(1200);
  chunk = "{\"ok\":true,\"items\":[";
  bool first = true;
  bool traversalIncomplete = false;
  uint32_t count = 0;

  if (recursiveSearch) {
    directory.close();
    searchListRecursive(fs, "/", searchQuery, chunk, first, count, traversalIncomplete);
  } else {
    File entry = directory.openNextFile();
    while (entry) {
      const String name = baseName(String(entry.name()));
      const bool isDir = entry.isDirectory();
      const uint64_t size = entry.size();
      const String fullPath = listRoot == "/" ? "/" + name : listRoot + "/" + name;
      entry.close();
      if (name.length()) appendListJsonEntry(name, fullPath, isDir, size, chunk, first, count);
      entry = directory.openNextFile();
      yield();
    }
    directory.close();
  }

  chunk += "],\"count\":";
  chunk += String(count);
  chunk += ",\"recursive\":";
  chunk += recursiveSearch ? "true" : "false";
  chunk += ",\"incomplete\":";
  chunk += traversalIncomplete ? "true" : "false";
  chunk += "}";
  if (chunk.length()) server.sendContent(chunk);
  server.sendContent("");
}

void handleMakeDirectory() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно.");
  const String path = normalizePath(server.arg("path"));
  if (!path.length() || path == "/") return sendError(400, "Некорректное имя папки.");
  if (!parentExists(fs, path)) return sendError(404, "Родительская папка не найдена.");
  if (fs->exists(path)) return sendError(409, "Элемент с таким именем уже существует.");
  if (!fs->mkdir(path)) return sendError(500, "Не удалось создать папку.");
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleRename() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно.");
  const String from = normalizePath(server.arg("from"));
  const String name = normalizeName(server.arg("name"));
  if (!from.length() || from == "/" || !name.length()) {
    return sendError(400, "Некорректный путь или имя.");
  }
  const String to = parentPath(from) == "/" ? "/" + name : parentPath(from) + "/" + name;
  if (!fs->exists(from)) return sendError(404, "Исходный элемент не найден.");
  if (fs->exists(to)) return sendError(409, "Элемент с таким именем уже существует.");
  if (!fs->rename(from, to)) return sendError(500, "Не удалось переименовать элемент.");
  server.send(200, "application/json", "{\"ok\":true}");
}

bool removeRecursive(FS *fs, const String &path, uint8_t depth);
void handleDelete() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно.");
  const String path = normalizePath(server.arg("path"));
  if (!path.length() || path == "/") return sendError(400, "Корень хранилища удалять нельзя.");

  File entry = fs->open(path);
  if (!entry) return sendError(404, "Элемент не найден.");
  const bool directory = entry.isDirectory();
  entry.close();

  if (!removeRecursive(fs, path, 0)) {
    return sendError(500, directory ? "Не удалось удалить папку или одно из её содержимых." : "Не удалось удалить файл.");
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

String contentTypeForPath(const String &path) {
  String lower=path;lower.toLowerCase();
  if(lower.endsWith(".txt")||lower.endsWith(".log")||lower.endsWith(".md")||lower.endsWith(".csv"))return "text/plain; charset=utf-8";
  if(lower.endsWith(".html")||lower.endsWith(".htm"))return "text/html; charset=utf-8";
  if(lower.endsWith(".json"))return "application/json; charset=utf-8";
  if(lower.endsWith(".xml"))return "application/xml; charset=utf-8";
  if(lower.endsWith(".js")||lower.endsWith(".css")||lower.endsWith(".c")||lower.endsWith(".h")||lower.endsWith(".cpp")||lower.endsWith(".py")||lower.endsWith(".ini")||lower.endsWith(".yaml")||lower.endsWith(".yml"))return "text/plain; charset=utf-8";
  if(lower.endsWith(".jpg")||lower.endsWith(".jpeg"))return "image/jpeg";
  if(lower.endsWith(".png"))return "image/png";if(lower.endsWith(".gif"))return "image/gif";
  if(lower.endsWith(".webp"))return "image/webp";if(lower.endsWith(".svg"))return "image/svg+xml";
  if(lower.endsWith(".bmp"))return "image/bmp";if(lower.endsWith(".ico"))return "image/x-icon";
  if(lower.endsWith(".pdf"))return "application/pdf";
  if(lower.endsWith(".mp4"))return "video/mp4";if(lower.endsWith(".webm"))return "video/webm";
  if(lower.endsWith(".mov"))return "video/quicktime";if(lower.endsWith(".avi"))return "video/x-msvideo";
  if(lower.endsWith(".mkv"))return "video/x-matroska";
  if(lower.endsWith(".mp3"))return "audio/mpeg";if(lower.endsWith(".wav"))return "audio/wav";
  if(lower.endsWith(".ogg"))return "audio/ogg";if(lower.endsWith(".m4a"))return "audio/mp4";
  if(lower.endsWith(".flac"))return "audio/flac";if(lower.endsWith(".aac"))return "audio/aac";
  return "application/octet-stream";
}
void handleView() {
  FS *fs=volumeFS(server.arg("vol"));
  if(!fs)return server.send(503,"text/plain; charset=utf-8","Хранилище недоступно.");
  const String path=normalizePath(server.arg("p"));
  if(!path.length()||path=="/")return server.send(400,"text/plain; charset=utf-8","Некорректный путь.");
  File file=fs->open(path,FILE_READ);
  if(!file||file.isDirectory()){if(file)file.close();return server.send(404,"text/plain; charset=utf-8","Файл не найден.");}
    String filename=baseName(path);filename.replace("\"", "_");filename.replace("\r", "_");filename.replace("\n", "_");filename.replace("\\", "_");
  String lower=path;lower.toLowerCase();
  String mime=contentTypeForPath(path);
  if(lower.endsWith(".html")||lower.endsWith(".htm"))mime="text/plain; charset=utf-8";
  server.sendHeader("Content-Disposition","inline; filename=\""+filename+"\"");
  server.sendHeader("Cache-Control","no-store");
  server.sendHeader("X-Content-Type-Options","nosniff");
  if(lower.endsWith(".svg"))server.sendHeader("Content-Security-Policy","sandbox; default-src 'none'; style-src 'unsafe-inline'; img-src data:; font-src data:");
  server.streamFile(file,mime);file.close();
}
void handleDownload() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return server.send(503, "text/plain; charset=utf-8", "Хранилище недоступно.");
  const String path = normalizePath(server.arg("p"));
  if (!path.length() || path == "/") {
    return server.send(400, "text/plain; charset=utf-8", "Некорректный путь.");
  }

  File file = fs->open(path, FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    return server.send(404, "text/plain; charset=utf-8", "Файл не найден.");
  }

  String filename = baseName(path);
  filename.replace("\"", "_");
  filename.replace("\r", "_");
  filename.replace("\n", "_");
  filename.replace("\\", "_");
  server.sendHeader("Content-Disposition", "attachment; filename=\"" + filename + "\"");
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(file, "application/octet-stream");
  file.close();
}

bool removeRecursive(FS *fs, const String &path, uint8_t depth) {
  if (!fs || depth > MAX_TREE_DEPTH || path == "/") return false;
  File entry = fs->open(path);
  if (!entry) return false;

  if (!entry.isDirectory()) {
    entry.close();
    return fs->remove(path);
  }

  File child = entry.openNextFile();
  while (child) {
    const String childPath = path == "/" ? "/" + baseName(String(child.name()))
                                         : path + "/" + baseName(String(child.name()));
    child.close();
    if (!removeRecursive(fs, childPath, depth + 1)) {
      entry.close();
      return false;
    }
    child = entry.openNextFile();
    yield();
  }
  entry.close();
  return fs->rmdir(path);
}

struct ZipEntry { String path; String name; uint32_t size=0; uint32_t crc=0; uint32_t offset=0; bool directory=false; };
uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t length) {
  static uint32_t table[256];
  static bool tableReady = false;
  if (!tableReady) {
    for (uint16_t i = 0; i < 256; ++i) {
      uint32_t value = i;
      for (uint8_t bit = 0; bit < 8; ++bit) {
        value = (value & 1) ? (0xEDB88320UL ^ (value >> 1)) : (value >> 1);
      }
      table[i] = value;
    }
    tableReady = true;
  }
  for (size_t i = 0; i < length; ++i) {
    crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}
bool collectZipEntries(FS *fs,const String &path,const String &zipName,
                       uint8_t startDepth,std::vector<ZipEntry> &entries) {
  if (!fs) return false;

  struct PendingZipNode {
    String path;
    String name;
    uint16_t depth;
  };
  std::vector<PendingZipNode> pending;
  pending.push_back({path, zipName, startDepth});

  // Iterative traversal avoids keeping a chain of directory handles open.
  while (!pending.empty()) {
    PendingZipNode current = pending.back();
    pending.pop_back();
    if (entries.size() >= MAX_ZIP_ENTRIES || current.name.length() > 65535) return false;

    File node = fs->open(current.path, FILE_READ);
    if (!node) return false;
    const bool isDir = node.isDirectory();
    const uint64_t fileSize = isDir ? 0 : static_cast<uint64_t>(node.size());
    node.close();

    if (!isDir) {
      if (fileSize > 0xFFFFFFFFULL) return false;
      ZipEntry item;
      item.path = current.path;
      item.name = current.name;
      item.size = static_cast<uint32_t>(fileSize);
      entries.push_back(item);
      continue;
    }

    ZipEntry directoryEntry;
    directoryEntry.path = current.path;
    directoryEntry.name = current.name + "/";
    directoryEntry.directory = true;
    if (directoryEntry.name.length() > 65535) return false;
    entries.push_back(directoryEntry);

    File folder = fs->open(current.path);
    if (!folder || !folder.isDirectory()) {
      if (folder) folder.close();
      return false;
    }

    File child = folder.openNextFile();
    while (child) {
      const String childName = baseName(String(child.name()));
      child.close();
      if (!childName.length()) {
        folder.close();
        return false;
      }
      const String childPath = current.path == "/" ? "/" + childName : current.path + "/" + childName;
      const String childZipName = current.name + "/" + childName;
      if (childZipName.length() > 65535) {
        folder.close();
        return false;
      }
      pending.push_back({childPath, childZipName, static_cast<uint16_t>(current.depth + 1)});
      child = folder.openNextFile();
      yield();
    }
    folder.close();
  }
  return true;
}
void zipPut16(uint8_t *&out, uint16_t value) {
  *out++ = static_cast<uint8_t>(value);
  *out++ = static_cast<uint8_t>(value >> 8);
}
void zipPut32(uint8_t *&out, uint32_t value) {
  *out++ = static_cast<uint8_t>(value);
  *out++ = static_cast<uint8_t>(value >> 8);
  *out++ = static_cast<uint8_t>(value >> 16);
  *out++ = static_cast<uint8_t>(value >> 24);
}

uint64_t zipOutputSent = 0;

bool writeClientFully(WiFiClient &client, const uint8_t *data, size_t length,
                      uint32_t timeoutMs = 20000UL) {
  size_t position = 0;
  uint32_t lastProgress = millis();
  while (position < length) {
    if (!client.connected()) return false;
    const size_t written = client.write(data + position, length - position);
    if (written) {
      position += written;
      lastProgress = millis();
      yield();
    } else {
      if (!client.connected() || millis() - lastProgress > timeoutMs) return false;
      delay(1);
    }
  }
  return true;
}

void zipAbortDownload() {
  zipOutputLength = 0;
  // A failed chunked response must be cut off; a zero chunk would falsely
  // advertise a complete download whose central directory may be missing.
  server.stop();
  server.begin();
}

bool zipFlush() {
  if (!zipOutputLength) return true;
  WiFiClient client = server.client();  // Core 2.0.17 returns a shared WiFiClient handle by value.
  char chunkHeader[16];
  const int headerLength = snprintf(chunkHeader, sizeof(chunkHeader), "%X\\r\\n",
                                    static_cast<unsigned>(zipOutputLength));
  static const uint8_t crlf[2] = {'\\r', '\\n'};
  if (headerLength <= 0 ||
      !writeClientFully(client, reinterpret_cast<const uint8_t *>(chunkHeader),
                        static_cast<size_t>(headerLength)) ||
      !writeClientFully(client, zipOutputBuffer, zipOutputLength) ||
      !writeClientFully(client, crlf, sizeof(crlf))) {
    return false;
  }
  zipOutputSent += zipOutputLength;
  zipOutputLength = 0;
  yield();
  return true;
}

bool zipWrite(const uint8_t *data, size_t length) {
  while (length) {
    const size_t available = sizeof(zipOutputBuffer) - zipOutputLength;
    const size_t part = length < available ? length : available;
    memcpy(zipOutputBuffer + zipOutputLength, data, part);
    zipOutputLength += part;
    data += part;
    length -= part;
    if (zipOutputLength == sizeof(zipOutputBuffer) && !zipFlush()) return false;
  }
  return true;
}

bool zipWriteLocalHeader(const ZipEntry &entry) {
  uint8_t header[30];
  uint8_t *out = header;
  zipPut32(out, 0x04034b50UL);
  zipPut16(out, 20);
  zipPut16(out, entry.directory ? 0x0800 : 0x0808);  // UTF-8 + data descriptor for files.
  zipPut16(out, 0);       // Stored, no compression.
  zipPut16(out, 0);       // DOS time.
  zipPut16(out, 0x0021);  // DOS date: 1980-01-01.
  zipPut32(out, 0);       // CRC is written after streamed file data.
  zipPut32(out, 0);       // Size is written in the data descriptor.
  zipPut32(out, 0);
  zipPut16(out, static_cast<uint16_t>(entry.name.length()));
  zipPut16(out, 0);
  return zipWrite(header, sizeof(header)) &&
         zipWrite(reinterpret_cast<const uint8_t *>(entry.name.c_str()), entry.name.length());
}

bool zipWriteDataDescriptor(uint32_t crc, uint32_t size) {
  uint8_t descriptor[16];
  uint8_t *out = descriptor;
  zipPut32(out, 0x08074B50UL);
  zipPut32(out, crc);
  zipPut32(out, size);
  zipPut32(out, size);
  return zipWrite(descriptor, sizeof(descriptor));
}

bool zipWriteCentralHeader(const ZipEntry &entry) {
  uint8_t header[46];
  uint8_t *out = header;
  zipPut32(out, 0x02014b50UL);
  zipPut16(out, 20);  // Version made by.
  zipPut16(out, 20);  // Version needed.
  zipPut16(out, entry.directory ? 0x0800 : 0x0808);
  zipPut16(out, 0);
  zipPut16(out, 0);
  zipPut16(out, 0x0021);
  zipPut32(out, entry.crc);
  zipPut32(out, entry.size);
  zipPut32(out, entry.size);
  zipPut16(out, static_cast<uint16_t>(entry.name.length()));
  zipPut16(out, 0);   // Extra length.
  zipPut16(out, 0);   // Comment length.
  zipPut16(out, 0);   // Disk number.
  zipPut16(out, 0);   // Internal attributes.
  zipPut32(out, entry.directory ? 0x10UL : 0UL);
  zipPut32(out, entry.offset);
  return zipWrite(header, sizeof(header)) &&
         zipWrite(reinterpret_cast<const uint8_t *>(entry.name.c_str()), entry.name.length());
}

void handleZip() {
  DeviceBusyScope busy;
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно.");

  std::vector<ZipEntry> entries;
  entries.reserve(64);

  auto addPath = [&](const String &raw) -> bool {
    const String path = normalizePath(raw);
    if (!path.length() || path == "/") return false;
    return collectZipEntries(fs, path, baseName(path), 0, entries);
  };

  if (server.arg("all") == "1") {
    File root = fs->open("/");
    if (!root || !root.isDirectory()) {
      if (root) root.close();
      return sendError(503, "Не удалось прочитать корень хранилища.");
    }
    File child = root.openNextFile();
    while (child) {
      const String childName = baseName(String(child.name()));
      child.close();
      if (!childName.length() || !addPath("/" + childName)) {
        root.close();
        return sendError(entries.size() >= MAX_ZIP_ENTRIES ? 413 : 400,
                         entries.size() >= MAX_ZIP_ENTRIES
                           ? "Слишком много элементов для ZIP32. Уменьшите архив."
                           : "Не удалось прочитать один из элементов хранилища.");
      }
      child = root.openNextFile();
      yield();
    }
    root.close();
  } else if (server.hasArg("paths")) {
    const String paths = server.arg("paths");
    int start = 0;
    uint16_t selected = 0;
    while (start <= paths.length()) {
      int finish = paths.indexOf('\n', start);
      if (finish < 0) finish = paths.length();
      const String raw = paths.substring(start, finish);
      if (raw.length()) {
        if (++selected > MAX_ZIP_SELECTIONS) {
          return sendError(413, "За один ZIP выберите не более 512 элементов.");
        }
        if (!addPath(raw)) {
          return sendError(entries.size() >= MAX_ZIP_ENTRIES ? 413 : 400,
                           entries.size() >= MAX_ZIP_ENTRIES
                             ? "Слишком много элементов для ZIP32. Уменьшите выбор."
                             : "Не удалось прочитать один из выбранных файлов или папок.");
        }
      }
      if (finish == paths.length()) break;
      start = finish + 1;
    }
  } else {
    uint16_t selected = 0;
    for (int i = 0; i < server.args(); ++i) {
      if (server.argName(i) == "p") {
        if (++selected > MAX_ZIP_SELECTIONS) {
          return sendError(413, "За один ZIP выберите не более 512 элементов.");
        }
        if (!addPath(server.arg(i))) {
          return sendError(entries.size() >= MAX_ZIP_ENTRIES ? 413 : 400,
                           entries.size() >= MAX_ZIP_ENTRIES
                             ? "Слишком много элементов для ZIP32. Уменьшите выбор."
                             : "Не удалось прочитать один из выбранных файлов или папок.");
        }
      }
    }
  }

  if (entries.empty()) return sendError(400, "В хранилище нет файлов для архивации.");

  uint64_t archiveSize = 22;
  for (const auto &entry : entries) {
    archiveSize += static_cast<uint64_t>(entry.size) + 30ULL + entry.name.length();
    if (!entry.directory) archiveSize += 16ULL;
    archiveSize += 46ULL + entry.name.length();
    if (archiveSize > 0xFFFFFFFFULL) {
      return sendError(413, "Архив превышает лимит ZIP32 (4 ГБ). Уменьшите выбор.");
    }
  }

  // Chunked HTTP/1.1 keeps the response open while ZIP bytes are generated.
  // This avoids sending an empty response body followed by raw socket writes.
  zipOutputLength = 0;
  zipOutputSent = 0;
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.sendHeader("Content-Disposition", R"(attachment; filename="StickS3-files.zip")");
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.send(200, "application/zip", "");

  uint32_t offset = 0;
  uint8_t buffer[4096];

  for (auto &entry : entries) {
    entry.offset = offset;
    if (!zipWriteLocalHeader(entry)) {
      zipAbortDownload();
      return;
    }
    offset += 30 + entry.name.length();
    if (entry.directory) continue;

    File file = fs->open(entry.path, FILE_READ);
    if (!file || file.isDirectory() || file.size() != entry.size) {
      if (file) file.close();
      zipAbortDownload();
      return;
    }

    uint32_t sent = 0;
    uint32_t crc = 0xFFFFFFFFUL;
    while (sent < entry.size) {
      const uint32_t remaining = entry.size - sent;
      const size_t wanted = remaining > sizeof(buffer) ? sizeof(buffer) : static_cast<size_t>(remaining);
      const size_t count = file.read(buffer, wanted);
      if (!count) {
        file.close();
        zipAbortDownload();
        return;
      }
      crc = crc32Update(crc, buffer, count);
      if (!zipWrite(buffer, count)) {
        file.close();
        zipAbortDownload();
        return;
      }
      sent += count;
      offset += count;
      yield();
    }
    file.close();

    if (sent != entry.size) {
      zipAbortDownload();
      return;
    }

    entry.crc = crc ^ 0xFFFFFFFFUL;
    if (!zipWriteDataDescriptor(entry.crc, entry.size)) {
      zipAbortDownload();
      return;
    }
    offset += 16;
  }

  const uint32_t centralOffset = offset;
  for (const auto &entry : entries) {
    if (!zipWriteCentralHeader(entry)) {
      zipAbortDownload();
      return;
    }
    offset += 46 + entry.name.length();
  }

  const uint32_t centralSize = offset - centralOffset;
  uint8_t endRecord[22];
  uint8_t *out = endRecord;
  zipPut32(out, 0x06054b50UL);
  zipPut16(out, 0);
  zipPut16(out, 0);
  zipPut16(out, static_cast<uint16_t>(entries.size()));
  zipPut16(out, static_cast<uint16_t>(entries.size()));
  zipPut32(out, centralSize);
  zipPut32(out, centralOffset);
  zipPut16(out, 0);
  if (!zipWrite(endRecord, sizeof(endRecord))) {
    zipAbortDownload();
    return;
  }
  offset += sizeof(endRecord);

  if (offset != archiveSize || !zipFlush() || zipOutputSent != archiveSize) {
    zipAbortDownload();
    return;
  }
  // Completes the HTTP chunked body only after the whole ZIP32 archive is sent.
  server.sendContent("");
}

// --- Read-only WebDAV: exposes /sd/ and /flash/ as actual folders. ---
struct DavTarget {
  String volume;
  String path;
  bool virtualRoot = false;
};

String davUrlDecode(const String &raw) {
  String out;
  out.reserve(raw.length());
  for (size_t i = 0; i < raw.length(); ++i) {
    if (raw[i] == '%' && i + 2 < raw.length()) {
      auto hexValue = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      const int hi = hexValue(raw[i + 1]);
      const int lo = hexValue(raw[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out += static_cast<char>((hi << 4) | lo);
        i += 2;
        continue;
      }
    }
    out += raw[i];
  }
  return out;
}

String davUrlEncode(const String &raw) {
  static const char hex[] = "0123456789ABCDEF";
  String out;
  out.reserve(raw.length() * 3);
  for (size_t i = 0; i < raw.length(); ++i) {
    const uint8_t c = static_cast<uint8_t>(raw[i]);
    const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                      c == '.' || c == '~' || c == '/';
    if (safe) out += static_cast<char>(c);
    else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0x0F];
    }
  }
  return out;
}

String davXmlEscape(const String &raw) {
  String out;
  out.reserve(raw.length() + 16);
  for (size_t i = 0; i < raw.length(); ++i) {
    switch (raw[i]) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\\'': out += "&apos;"; break;
      default: out += raw[i]; break;
    }
  }
  return out;
}

bool resolveDavTarget(String requestPath, DavTarget &target) {
  const int query = requestPath.indexOf('?');
  if (query >= 0) requestPath = requestPath.substring(0, query);
  requestPath = davUrlDecode(requestPath);
  requestPath.replace('\\\\', '/');
  if (!requestPath.length() || requestPath == "/") {
    target.virtualRoot = true;
    target.path = "/";
    return true;
  }
  if (requestPath == "/sd" || requestPath.startsWith("/sd/")) {
    target.volume = "sd";
    String inner = requestPath.substring(3);
    if (!inner.length()) inner = "/";
    target.path = normalizePath(inner);
    return target.path.length() > 0;
  }
  if (requestPath == "/flash" || requestPath.startsWith("/flash/")) {
    target.volume = "flash";
    String inner = requestPath.substring(6);
    if (!inner.length()) inner = "/";
    target.path = normalizePath(inner);
    return target.path.length() > 0;
  }
  return false;
}

String davHref(const String &volume, const String &path, bool directory) {
  String href = "/" + volume;
  if (path == "/") href += "/";
  else href += davUrlEncode(path);
  if (directory && !href.endsWith("/")) href += "/";
  return href;
}

String davPropResponse(const String &href, const String &displayName,
                       bool directory, uint64_t size) {
  String xml;
  xml.reserve(href.length() + displayName.length() + 280);
  xml += "<D:response><D:href>";
  xml += davXmlEscape(href);
  xml += "</D:href><D:propstat><D:prop><D:displayname>";
  xml += davXmlEscape(displayName);
  xml += "</D:displayname><D:resourcetype>";
  if (directory) xml += "<D:collection/>";
  xml += "</D:resourcetype><D:getcontentlength>";
  xml += number64(size);
  xml += "</D:getcontentlength><D:getcontenttype>application/octet-stream</D:getcontenttype>";
  xml += "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>";
  return xml;
}

bool davSendChunk(WiFiClient &client, const String &payload) {
  if (!payload.length()) return true;
  char header[16];
  const int headerLength = snprintf(header, sizeof(header), "%X\\r\\n",
                                    static_cast<unsigned>(payload.length()));
  static const uint8_t crlf[2] = {'\\r', '\\n'};
  return headerLength > 0 &&
         writeClientFully(client, reinterpret_cast<const uint8_t *>(header),
                          static_cast<size_t>(headerLength)) &&
         writeClientFully(client, reinterpret_cast<const uint8_t *>(payload.c_str()),
                          payload.length()) &&
         writeClientFully(client, crlf, sizeof(crlf));
}

bool davSendTextResponse(WiFiClient &client, int status, const char *reason,
                         const String &message) {
  const String header = String("HTTP/1.1 ") + status + " " + reason +
      "\\r\\nContent-Type: text/plain; charset=utf-8\\r\\nContent-Length: " +
      number64(message.length()) + "\\r\\nConnection: close\\r\\n\\r\\n";
  return writeClientFully(client, reinterpret_cast<const uint8_t *>(header.c_str()), header.length()) &&
         writeClientFully(client, reinterpret_cast<const uint8_t *>(message.c_str()), message.length());
}

bool davSendPropfind(WiFiClient &client, const DavTarget &target, const String &depth) {
  FS *fs = target.virtualRoot ? nullptr : volumeFS(target.volume);
  File current;
  bool currentDirectory = true;
  uint64_t currentSize = 0;
  if (!target.virtualRoot) {
    if (!fs) return davSendTextResponse(client, 503, "Service Unavailable", "Хранилище недоступно.");
    current = fs->open(target.path, FILE_READ);
    if (!current) return davSendTextResponse(client, 404, "Not Found", "Путь не найден.");
    currentDirectory = current.isDirectory();
    currentSize = currentDirectory ? 0 : current.size();
  }

  const char header[] =
      "HTTP/1.1 207 Multi-Status\\r\\n"
      "Content-Type: application/xml; charset=utf-8\\r\\n"
      "Transfer-Encoding: chunked\\r\\n"
      "DAV: 1\\r\\n"
      "MS-Author-Via: DAV\\r\\n"
      "Connection: close\\r\\n\\r\\n";
  if (!writeClientFully(client, reinterpret_cast<const uint8_t *>(header), sizeof(header) - 1)) {
    if (current) current.close();
    return false;
  }

  bool ok = davSendChunk(client, "<?xml version=\"1.0\" encoding=\"utf-8\"?><D:multistatus xmlns:D=\"DAV:\">");
  if (ok) {
    if (target.virtualRoot) {
      ok = davSendChunk(client, davPropResponse("/", "StickS3", true, 0));
      if (ok && volumeFS("sd")) ok = davSendChunk(client, davPropResponse("/sd/", "microSD", true, 0));
      if (ok && volumeFS("flash")) ok = davSendChunk(client, davPropResponse("/flash/", "Внутренняя память", true, 0));
    } else {
      const String name = target.path == "/" ? (target.volume == "sd" ? "microSD" : "Внутренняя память")
                                               : baseName(target.path);
      ok = davSendChunk(client, davPropResponse(davHref(target.volume, target.path, currentDirectory),
                                                name, currentDirectory, currentSize));
      if (ok && currentDirectory && depth != "0") {
        current.close();
        File folder = fs->open(target.path);
        if (!folder || !folder.isDirectory()) {
          if (folder) folder.close();
          return false;
        }
        File child = folder.openNextFile();
        while (child && ok) {
          const String childName = baseName(String(child.name()));
          const bool childDirectory = child.isDirectory();
          const uint64_t childSize = childDirectory ? 0 : child.size();
          child.close();
          if (!childName.length()) {
            ok = false;
            break;
          }
          const String childPath = target.path == "/" ? "/" + childName : target.path + "/" + childName;
          ok = davSendChunk(client, davPropResponse(davHref(target.volume, childPath, childDirectory),
                                                     childName, childDirectory, childSize));
          child = folder.openNextFile();
          yield();
        }
        folder.close();
      }
    }
  }
  if (current) current.close();
  if (!ok) return false;
  if (!davSendChunk(client, "</D:multistatus>")) return false;
  static const char endChunk[] = "0\\r\\n\\r\\n";
  return writeClientFully(client, reinterpret_cast<const uint8_t *>(endChunk), sizeof(endChunk) - 1);
}

void handleFolderWebDav() {
  WiFiClient client = folderServer.available();
  if (!client) return;
  client.setTimeout(1500);

  String requestLine = client.readStringUntil('\\n');
  requestLine.trim();
  if (!requestLine.length()) {
    client.stop();
    return;
  }
  const int firstSpace = requestLine.indexOf(' ');
  const int secondSpace = firstSpace < 0 ? -1 : requestLine.indexOf(' ', firstSpace + 1);
  if (firstSpace < 0 || secondSpace < 0) {
    davSendTextResponse(client, 400, "Bad Request", "Некорректный HTTP-запрос.");
    client.stop();
    return;
  }
  const String method = requestLine.substring(0, firstSpace);
  const String requestPath = requestLine.substring(firstSpace + 1, secondSpace);

  String depth = "1";
  while (client.connected()) {
    String line = client.readStringUntil('\\n');
    line.trim();
    if (!line.length()) break;
    const int colon = line.indexOf(':');
    if (colon <= 0) continue;
    String key = line.substring(0, colon);
    key.toLowerCase();
    if (key == "depth") depth = line.substring(colon + 1);
    depth.trim();
  }

  if (method == "OPTIONS") {
    static const char response[] =
        "HTTP/1.1 200 OK\\r\\nDAV: 1\\r\\n"
        "Allow: OPTIONS, PROPFIND, GET, HEAD\\r\\n"
        "MS-Author-Via: DAV\\r\\nContent-Length: 0\\r\\n"
        "Connection: close\\r\\n\\r\\n";
    writeClientFully(client, reinterpret_cast<const uint8_t *>(response), sizeof(response) - 1);
  } else {
    DavTarget target;
    if (!resolveDavTarget(requestPath, target)) {
      davSendTextResponse(client, 404, "Not Found", "Хранилище или путь не найден.");
    } else if (method == "PROPFIND") {
      davSendPropfind(client, target, depth);
    } else if (method == "GET" || method == "HEAD") {
      if (target.virtualRoot) {
        davSendTextResponse(client, 400, "Bad Request", "Выберите /sd/ или /flash/.");
      } else {
        FS *fs = volumeFS(target.volume);
        File file = fs ? fs->open(target.path, FILE_READ) : File();
        if (!file || file.isDirectory()) {
          if (file) file.close();
          davSendTextResponse(client, fs ? 404 : 503,
                              fs ? "Not Found" : "Service Unavailable",
                              fs ? "Файл не найден." : "Хранилище недоступно.");
        } else {
          const uint64_t fileSize = file.size();
          const String responseHeader = String("HTTP/1.1 200 OK\\r\\nContent-Type: ") +
              contentTypeForPath(target.path) + "\\r\\nContent-Length: " +
              number64(fileSize) + "\\r\\nConnection: close\\r\\n\\r\\n";
          bool sent = writeClientFully(client, reinterpret_cast<const uint8_t *>(responseHeader.c_str()),
                                       responseHeader.length());
          if (sent && method == "GET") {
            uint8_t buffer[4096];
            uint64_t remaining = fileSize;
            while (remaining && sent) {
              const size_t wanted = remaining > sizeof(buffer) ? sizeof(buffer) : static_cast<size_t>(remaining);
              const size_t readBytes = file.read(buffer, wanted);
              if (!readBytes) {
                sent = false;
                break;
              }
              sent = writeClientFully(client, buffer, readBytes);
              remaining -= readBytes;
              yield();
            }
          }
          file.close();
        }
      }
    } else {
      davSendTextResponse(client, 405, "Method Not Allowed", "WebDAV доступен только для чтения.");
    }
  }
  client.flush();
  client.stop();
}

bool copyRecursive(FS *sourceFS, FS *targetFS, const String &sourcePath,
                   const String &targetPath, uint8_t depth, uint16_t &itemsCopied) {
  if (!sourceFS || !targetFS || depth > MAX_TREE_DEPTH ||
      ++itemsCopied > MAX_TRANSFER_ITEMS) return false;

  File source = sourceFS->open(sourcePath, FILE_READ);
  if (!source) return false;
  const bool directory = source.isDirectory();

  if (directory) {
    source.close();
    if (!targetFS->mkdir(targetPath)) return false;
    File folder = sourceFS->open(sourcePath);
    if (!folder || !folder.isDirectory()) {
      if (folder) folder.close();
      return false;
    }

    File child = folder.openNextFile();
    while (child) {
      const String name = baseName(String(child.name()));
      child.close();
      if (!name.length() ||
          !copyRecursive(sourceFS, targetFS,
                         sourcePath == "/" ? "/" + name : sourcePath + "/" + name,
                         targetPath == "/" ? "/" + name : targetPath + "/" + name,
                         depth + 1, itemsCopied)) {
        folder.close();
        return false;
      }
      child = folder.openNextFile();
      yield();
    }
    folder.close();
    return true;
  }

  File target = targetFS->open(targetPath, FILE_WRITE);
  if (!target) {
    source.close();
    return false;
  }

  const uint64_t expectedSize=source.size();
  bool ok = true;
  while (true) {
    const size_t readBytes = source.read(transferBuffer, sizeof(transferBuffer));
    if (!readBytes) break;
    const size_t written = target.write(transferBuffer, readBytes);
    if (written != readBytes) {
      ok = false;
      break;
    }
    yield();
  }
  target.flush();
  const uint64_t writtenSize=target.size();
  target.close();
  source.close();
  return ok && writtenSize==expectedSize;
}

void handleTransfer() {
  DeviceBusyScope busy;
  const String sourceVolume = server.arg("fromVol");
  const String targetVolume = server.arg("toVol");
  if (sourceVolume == targetVolume) return sendError(400, "Выберите другое хранилище.");
  FS *sourceFS = volumeFS(sourceVolume);
  FS *targetFS = volumeFS(targetVolume);
  if (!sourceFS || !targetFS) return sendError(503, "Одно из хранилищ недоступно.");

  const String sourcePath = normalizePath(server.arg("from"));
  const String targetPath = normalizePath(server.arg("to"));
  const String mode = server.arg("mode");
  if (mode != "copy" && mode != "move") return sendError(400, "Неизвестный режим передачи.");
  if (!sourcePath.length() || sourcePath == "/" ||
      !targetPath.length() || targetPath == "/") {
    return sendError(400, "Некорректный путь передачи.");
  }
  if (!sourceFS->exists(sourcePath)) return sendError(404, "Исходный элемент не найден.");
  if (!parentExists(targetFS, targetPath)) return sendError(404, "Папка назначения не найдена.");
  if (targetFS->exists(targetPath)) return sendError(409, "В папке назначения уже есть такой элемент.");

  uint16_t itemsCopied = 0;
  const bool copied = copyRecursive(sourceFS, targetFS, sourcePath, targetPath, 0, itemsCopied);
  if (!copied) {
    removeRecursive(targetFS, targetPath, 0);
    return sendError(500, "Копирование не завершено. Проверьте свободное место и файловую систему.");
  }

  if (mode == "move" && !removeRecursive(sourceFS, sourcePath, 0)) {
    return sendError(500, "Копия создана, но исходный элемент не удалось удалить.");
  }

  server.send(200, "application/json",
              String("{\"ok\":true,\"items\":") + String(itemsCopied) + "}");
}

void handleUploadStream() {
  HTTPUpload &upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    isDeviceBusy = true;
    drawDeviceScreen();
    if (uploadFile) uploadFile.close();
    uploadFS = nullptr;
    uploadTarget = "";
    uploadFailed = false;
    uploadCreated = false;
    uploadBytesReceived = 0;
    uploadError = "";

    uploadFS = volumeFS(server.arg("vol"));
    const String directory = normalizePath(server.arg("dir"));
    String rawFilename=String(upload.filename);rawFilename.replace('\\', '/');
    const int lastSlash=rawFilename.lastIndexOf('/');if(lastSlash>=0)rawFilename=rawFilename.substring(lastSlash+1);
    const String filename = normalizeName(rawFilename);

    if (!uploadFS) {
      uploadFailed = true;
      uploadError = "Хранилище недоступно.";
      return;
    }
    if (!directory.length() || !isDirectory(uploadFS, directory) || !filename.length()) {
      uploadFailed = true;
      uploadError = "Папка назначения или имя файла некорректны.";
      return;
    }

    uploadTarget = directory == "/" ? "/" + filename : directory + "/" + filename;
    if (uploadFS->exists(uploadTarget)) {
      uploadFailed = true;
      uploadError = "Файл с таким именем уже существует. Переименуйте файл перед загрузкой.";
      return;
    }
    uploadFile = uploadFS->open(uploadTarget, FILE_WRITE);
    if (!uploadFile) {
      uploadFailed = true;
      uploadError = "Не удалось создать файл. Проверьте свободное место.";
    } else {
      uploadCreated = true;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!uploadFailed && uploadFile) {
      const size_t written = uploadFile.write(upload.buf, upload.currentSize);
      if (written != upload.currentSize) {
        uploadFailed = true;
        uploadError = "Записано не всё содержимое файла. Проверьте свободное место и файловую систему.";
      } else {
        uploadBytesReceived += written;
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (uploadFile) {
      uploadFile.flush();
      if (uploadFile.size() != uploadBytesReceived) {
        uploadFailed = true;
        uploadError = "Размер записанного файла не совпал с полученными данными.";
      }
      uploadFile.close();
    }
    if (uploadFailed && uploadCreated && uploadFS && uploadTarget.length()) uploadFS->remove(uploadTarget);
    isDeviceBusy = false;
    drawDeviceScreen();
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (uploadFile) uploadFile.close();
    if (uploadCreated && uploadFS && uploadTarget.length()) uploadFS->remove(uploadTarget);
    uploadFailed = true;
    if (!uploadError.length()) uploadError = "Загрузка отменена.";
    isDeviceBusy = false;
    drawDeviceScreen();
  }
}

void handleUploadDone() {
  if (uploadFile) uploadFile.close();
  if (uploadFailed) {
    if (uploadCreated && uploadFS && uploadTarget.length()) uploadFS->remove(uploadTarget);
    sendError(500, uploadError.length() ? uploadError : "Загрузка не удалась.");
  } else {
    server.send(200, "application/json", "{\"ok\":true}");
  }
  uploadFS = nullptr;
  uploadTarget = "";
  uploadFailed = false;
  uploadCreated = false;
  uploadError = "";
}

void drawDeviceScreen() {
  M5.Display.setRotation(1);
  M5.Display.setBrightness(180);
  M5.Display.setTextWrap(false);

  const int width = M5.Display.width();
  const int height = M5.Display.height();

  const uint16_t background = 0x0861;
  const uint16_t panel = 0x10A3;
  const uint16_t panel2 = 0x1946;
  const uint16_t accent = 0x5F5B;
  const uint16_t foreground = 0xFFFF;
  const uint16_t muted = 0xBDF7;
  const uint16_t good = 0x5F6D;
  const uint16_t bad = 0xF986;
  const uint16_t track = 0x294A;

  const bool sdReady = sdAvailable();
  const bool flashReady = flashMounted;
  const uint64_t sdTotal = sdReady ? SD.totalBytes() : 0;
  const uint64_t sdUsed = sdReady ? SD.usedBytes() : 0;
  const uint64_t flashTotal = flashReady ? LittleFS.totalBytes() : 0;
  const uint64_t flashUsed = flashReady ? LittleFS.usedBytes() : 0;
  int sdPercent = sdTotal ? static_cast<int>(sdUsed * 100ULL / sdTotal) : 0;
  int flashPercent = flashTotal ? static_cast<int>(flashUsed * 100ULL / flashTotal) : 0;
  if (sdPercent > 100) sdPercent = 100;
  if (flashPercent > 100) flashPercent = 100;

  M5.Display.fillScreen(background);
  M5.Display.fillRoundRect(4, 4, width - 8, height - 8, 10, panel);

  // Clear large title and compact device identifier.
  M5.Display.setTextSize(2);
  M5.Display.setTextColor(accent, panel);
  M5.Display.setCursor(12, 8);
  M5.Display.print("FILE HUB");
  M5.Display.setTextSize(1);
  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(width - 61, 15);
  M5.Display.print("STICK S3");
  M5.Display.drawFastHLine(12, 29, width - 24, 0x3A58);

  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(12, 36);
  M5.Display.print("WI-FI");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(55, 36);
  M5.Display.print(AP_SSID);

  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(12, 51);
  M5.Display.print("PASS");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(55, 51);
  M5.Display.print(wifiPassword);

  M5.Display.setTextSize(2);
  M5.Display.setTextColor(accent, panel);
  M5.Display.setCursor(12, 65);
  M5.Display.print("OPEN");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(66, 65);
  M5.Display.print("192.168.4.1");
  M5.Display.setTextSize(1);

  const int cardY = 89;
  const int cardH = 25;
  const int sdX = 12;
  const int sdW = 102;
  const int flashX = 119;
  const int flashW = width - flashX - 12;
  M5.Display.fillRoundRect(sdX, cardY, sdW, cardH, 5, panel2);
  M5.Display.fillRoundRect(flashX, cardY, flashW, cardH, 5, panel2);

  M5.Display.setTextColor(sdReady ? good : bad, panel2);
  M5.Display.setCursor(sdX + 6, cardY + 4);
  M5.Display.print(sdReady ? "SD  READY" : "SD  OFF");
  M5.Display.setTextColor(flashReady ? good : bad, panel2);
  M5.Display.setCursor(flashX + 6, cardY + 4);
  M5.Display.print(flashReady ? "FLASH  READY" : "FLASH  OFF");

  const int sdBarX = sdX + 6;
  const int sdBarY = cardY + 16;
  const int sdBarW = sdW - 12;
  const int flashBarX = flashX + 6;
  const int flashBarY = cardY + 16;
  const int flashBarW = flashW - 12;
  M5.Display.fillRoundRect(sdBarX, sdBarY, sdBarW, 4, 2, track);
  M5.Display.fillRoundRect(flashBarX, flashBarY, flashBarW, 4, 2, track);
  if (sdReady && sdPercent > 0) {
    M5.Display.fillRoundRect(sdBarX, sdBarY, std::max(1, sdBarW * sdPercent / 100), 4, 2, accent);
  }
  if (flashReady && flashPercent > 0) {
    M5.Display.fillRoundRect(flashBarX, flashBarY, std::max(1, flashBarW * flashPercent / 100), 4, 2, accent);
  }

  if (isDeviceBusy) {
    M5.Display.setTextColor(accent, panel);
    M5.Display.setCursor(width / 2 - 29, height - 13);
    M5.Display.print("WORKING...");
  } else {
    M5.Display.setTextColor(muted, panel);
    M5.Display.setCursor(12, height - 13);
    M5.Display.print("A: retry SD");
    M5.Display.setCursor(width - 82, height - 13);
    M5.Display.print("B: restart");
  }
}
void redirectToPortal() {
  const String portalUrl = String("http://") + WiFi.softAPIP().toString() + "/";
  server.sendHeader("Location", portalUrl, true);
  server.sendHeader("Cache-Control", "no-store");
  server.send(302, "text/plain; charset=utf-8", "Откройте файловый менеджер StickS3.");
}

void setupServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
  });
  server.on("/api/info", HTTP_GET, handleInfo);
  server.on("/api/flash/init", HTTP_POST, handleFlashInit);
  server.on("/api/list", HTTP_GET, handleList);
  server.on("/api/mkdir", HTTP_POST, handleMakeDirectory);
  server.on("/api/rename", HTTP_POST, handleRename);
  server.on("/api/delete", HTTP_POST, handleDelete);
  server.on("/api/transfer", HTTP_POST, handleTransfer);
  server.on("/api/zip", HTTP_POST, handleZip);
  server.on("/view", HTTP_GET, handleView);
  server.on("/download", HTTP_GET, handleDownload);
  server.on("/upload", HTTP_POST, handleUploadDone, handleUploadStream);
  server.onNotFound([]() {
    // Unknown HTTP paths include common operating-system captive-portal probes.
    redirectToPortal();
  });
  server.begin();
}
}  // namespace

void setup() {
  auto config = M5.config();
  M5.begin(config);
  M5.Display.setRotation(1);

  // Keep the original NVS namespace/key so upgrades preserve the saved AP password.
  preferences.begin("fmgr", false);
  wifiPassword = preferences.getString("pass", "");
  if (wifiPassword.length() < 8) {
    char passwordBuffer[16];
    snprintf(passwordBuffer, sizeof(passwordBuffer), "S3-%08lX",
             static_cast<unsigned long>(esp_random()));
    wifiPassword = passwordBuffer;
    preferences.putString("pass", wifiPassword);
  }

  sdSPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdMounted = SD.begin(SD_CS, sdSPI, SD_SPI_HZ);

  // Do not auto-format on mount failure: preserve any existing user files.
  flashMounted = LittleFS.begin(false);

  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  WiFi.softAP(AP_SSID, wifiPassword.c_str(), 6, false, 2);
  dnsServer.start(53, "*", WiFi.softAPIP());

  setupServer();
  folderServer.begin();
  drawDeviceScreen();
}

void loop() {
  M5.update();

  if (M5.BtnA.wasPressed()) {
    sdMounted = SD.begin(SD_CS, sdSPI, SD_SPI_HZ);
    drawDeviceScreen();
  }
  if (M5.BtnB.wasPressed()) {
    ESP.restart();
  }

  dnsServer.processNextRequest();
  server.handleClient();
  handleFolderWebDav();
  delay(2);
}
