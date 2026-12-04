#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <FS.h>
#include <SD.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <vector>

namespace {
constexpr int SD_SCK = 5;
constexpr int SD_MISO = 4;
constexpr int SD_MOSI = 6;
constexpr int SD_CS = 7;
constexpr uint32_t SD_SPI_HZ = 10000000;
constexpr uint16_t MAX_LIST_ITEMS = 100;
constexpr uint16_t MAX_TRANSFER_ITEMS = 500;
constexpr uint16_t MAX_ZIP_SELECTIONS = 100;
constexpr uint16_t MAX_ZIP_ENTRIES = 500;
constexpr uint8_t MAX_TREE_DEPTH = 10;

const char *const AP_SSID = "StickS3-FileManager";
WebServer server(80);
SPIClass sdSPI(FSPI);
Preferences preferences;

String wifiPassword;
bool sdMounted = false;
bool flashMounted = false;

File uploadFile;
FS *uploadFS = nullptr;
String uploadTarget;
bool uploadFailed = false;
bool uploadCreated = false;
uint64_t uploadBytesReceived = 0;
String uploadError;

uint8_t transferBuffer[2048];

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
.toolbar{border:1px solid var(--line);background:#101a2aeb;border-radius:18px;padding:13px;
  box-shadow:var(--shadow)}
.vol-tabs{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;margin-bottom:12px}
.tab{border:1px solid var(--line);background:#111c2d;border-radius:11px;padding:10px 12px;
  font-weight:700;color:var(--muted);min-width:0}
.tab.active{background:#1b3d45;border-color:#4bcbb0;color:#a6f8e5}
.tool-row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
.search-wrap{flex:1 1 190px;min-width:130px}
.search{width:100%;min-width:0;border:1px solid var(--line);background:#0b1422;color:var(--text);
  border-radius:11px;padding:10px 12px}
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
.path-text{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#b5c9e2;
  font-size:13px}
.selection-line{display:flex;align-items:center;justify-content:space-between;gap:10px;margin:9px 2px;
  min-height:23px;color:var(--muted);font-size:12px}
.selection-actions{display:flex;gap:6px;flex-wrap:wrap}
.selection-actions .btn{padding:7px 9px;font-size:11px}
.file-panel{border:1px solid var(--line);background:#101a2a;border-radius:17px;overflow:visible;
  box-shadow:var(--shadow)}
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
.file-meta{margin-top:3px;color:var(--muted);font-size:11px}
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
</style>
</head>
<body>
<header class="top">
  <div class="top-inner">
    <div class="brand">
      <div class="logo">S3</div>
      <div><div class="brand-title">STICK S3 · FILE HUB</div><div class="brand-sub">Локальный файловый менеджер</div></div>
    </div>
    <div class="ip-pill">● 192.168.4.1</div>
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
    </button>
    <button class="storage" id="flashCard" data-volume="flash" type="button">
      <div class="storage-head"><span class="storage-name">▣ Внутренняя память</span><span class="badge off" id="flashBadge">Проверка</span></div>
      <div class="storage-space" id="flashSpace">Получение данных…</div>
    </button>
  </section>

  <section class="toolbar">
    <div class="vol-tabs">
      <button class="tab active" id="sdTab" data-volume="sd" type="button">microSD</button>
      <button class="tab" id="flashTab" data-volume="flash" type="button">Внутренняя память</button>
    </div>
    <div class="tool-row">
      <label class="search-wrap"><input class="search" id="search" type="search" placeholder="Поиск файлов и папок…" autocomplete="off"></label>
      <button class="btn primary" id="uploadBtn" type="button">＋ Загрузить</button>
      <button class="btn subtle" id="folderBtn" type="button">＋ Папка</button>
      <button class="btn subtle" id="selectBtn" type="button">Выбрать всё</button>
    </div>
  </section>

  <div class="pathbar">
    <button class="up" id="upBtn" type="button" aria-label="На уровень выше">↑</button>
    <div class="path-text" id="pathText">/</div>
  </div>
  <div class="selection-line">
    <span id="itemCount">Загрузка списка…</span>
    <div class="selection-actions">
      <button class="btn zip" id="zipBtn" type="button" disabled>⇩ Скачать ZIP</button>
      <button class="btn subtle" id="copyBtn" type="button" disabled>⇄ Копировать</button>
      <button class="btn subtle" id="moveBtn" type="button" disabled>↗ Переместить</button>
      <button class="btn danger" id="deleteBtn" type="button" disabled>Удалить</button>
    </div>
  </div>

  <section class="file-panel">
    <div class="file-head"><span></span><span></span><span>Имя / размер</span><span></span></div>
    <div id="fileList"><div class="empty">Подключение к устройству…</div></div>
  </section>

  <input id="fileInput" type="file" multiple hidden>
  <div class="drop" id="dropZone">Перетащите файлы сюда или используйте кнопку «Загрузить».<div id="uploadStatus"></div><div class="progress"><span id="progressBar"></span></div></div>
  <p class="note">Передача идёт напрямую по локальной Wi‑Fi сети. Не извлекайте microSD и не выключайте устройство во время записи. При перемещении между хранилищами сначала создаётся копия; исходник удаляется только после успешного копирования.</p>
</main>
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
const state = {volume:'sd',paths:{sd:'/',flash:'/'},items:[],selected:new Set(),info:null};
let toastTimer = 0;
function notify(message){
  $('toast').textContent = message;
  $('toast').classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(()=>$('toast').classList.remove('show'),2600);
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
function basename(path){return path.substring(path.lastIndexOf('/')+1);}
function joinPath(a,b){return (a==='/'?'':a)+'/'+b;}
async function request(url, options){
  const response = await fetch(url, options||{});
  const type = response.headers.get('content-type')||'';
  if(!type.includes('application/json')){
    const message = (await response.text()).slice(0,180);
    throw new Error(message||('Ошибка HTTP '+response.status));
  }
  const data = await response.json();
  if(!response.ok || data.ok===false) throw new Error(data.error||('Ошибка HTTP '+response.status));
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
  const card=$(volume==='sd'?'sdCard':'flashCard');
  const ready=!!(data&&data.ready);
  badge.textContent=ready?'Доступно':'Нет доступа';
  badge.classList.toggle('off',!ready);
  space.textContent=ready?('Свободно '+formatBytes(data.free)+' · Всего '+formatBytes(data.total)):'Нет ФС · нажмите, чтобы создать';
  card.classList.toggle('active',state.volume===volume);
}
function renderStats(data){
  state.info=data;
  showStats('sd',data.sd);
  showStats('flash',data.flash);
}
function setVolume(volume){
  if(volume!=='sd'&&volume!=='flash') return;
  state.volume=volume;
  state.selected.clear();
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
  $('zipBtn').disabled=count===0;
  $('copyBtn').disabled=count===0;
  $('moveBtn').disabled=count===0;
  $('deleteBtn').disabled=count===0;
  $('selectBtn').textContent=state.items.length&&state.items.every(item=>state.selected.has(joinPath(currentPath(),item.name)))?'Снять выбор':'Выбрать всё';
}
function menuButton(menu,label,handler,danger){
  const button=document.createElement('button');
  button.type='button';button.textContent=label;
  if(danger) button.style.color='#ff9da7';
  button.addEventListener('click',()=>{menu.parentElement.open=false;handler();});
  menu.appendChild(button);
}
function renderList(){
  const root=$('fileList');
  root.replaceChildren();
  const query=$('search').value.trim().toLocaleLowerCase();
  const items=state.items.filter(item=>item.name.toLocaleLowerCase().includes(query));
  items.sort((a,b)=>(Number(b.dir)-Number(a.dir))||a.name.localeCompare(b.name,'ru'));
  if(!items.length){
    const empty=document.createElement('div');empty.className='empty';
    empty.textContent=query?'Ничего не найдено':'Эта папка пока пуста';
    root.appendChild(empty);updateSelection();return;
  }
  for(const item of items){
    const path=joinPath(currentPath(),item.name);
    const row=document.createElement('article');row.className='file-row';
    const checkbox=document.createElement('input');checkbox.type='checkbox';checkbox.className='check';
    checkbox.checked=state.selected.has(path);checkbox.setAttribute('aria-label','Выбрать '+item.name);
    checkbox.addEventListener('change',()=>{if(checkbox.checked)state.selected.add(path);else state.selected.delete(path);updateSelection();});
    const icon=document.createElement('div');icon.className='file-icon'+(item.dir?' dir':'');icon.textContent=item.dir?'▰':'▤';
    const main=document.createElement('div');main.className='file-main';
    const name=document.createElement('button');name.type='button';name.className='file-name';name.textContent=item.name;name.title=item.name;
    name.addEventListener('click',()=>item.dir?openFolder(path):preview(path));
    const meta=document.createElement('div');meta.className='file-meta';meta.textContent=item.dir?'Папка':formatBytes(item.size);
    main.append(name,meta);
    const details=document.createElement('details');details.className='actions';
    const summary=document.createElement('summary');summary.textContent='⋯';summary.setAttribute('aria-label','Действия для '+item.name);
    const menu=document.createElement('div');menu.className='menu';
    if(item.dir) menuButton(menu,'Открыть папку',()=>openFolder(path));
    else {
      menuButton(menu,'Открыть на телефоне',()=>preview(path));
      menuButton(menu,'Скачать файл',()=>download(path));
    }
    menuButton(menu,'Переименовать',()=>renameItem(path));
    menuButton(menu,'Удалить',()=>deleteItem(path),true);
    details.append(summary,menu);
    row.append(checkbox,icon,main,details);root.appendChild(row);
  }
  updateSelection();
}
async function refresh(){
  $('pathText').textContent=currentPath();
  $('fileList').innerHTML='<div class="empty">Загрузка списка…</div>';
  try{
    const info=await request('/api/info');
    renderStats(info);
    const data=await request('/api/list?vol='+encodeURIComponent(state.volume)+'&p='+encodeURIComponent(currentPath()));
    state.items=data.items||[];
    state.selected=new Set(Array.from(state.selected).filter(path=>path.startsWith(currentPath()==='/'?'/':currentPath()+'/')));
    renderList();
    $('pathText').textContent=currentPath();
    if(data.truncated) $('itemCount').textContent='Показаны первые '+state.items.length+' элементов';
    if(state.info && !state.info[state.volume].ready) notify('Выбранное хранилище недоступно');
  }catch(error){
    $('fileList').innerHTML='<div class="empty">Не удалось загрузить список: '+escapeText(error.message)+'</div>';
    $('itemCount').textContent='Нет данных';
    notify(error.message);
  }
}
function escapeText(value){
  return String(value).replace(/[&<>"]/g,ch=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[ch]));
}
function openFolder(path){state.paths[state.volume]=path;state.selected.clear();refresh();}
function goUp(){
  const path=currentPath();
  if(path==='/') return;
  const parent=path.substring(0,path.lastIndexOf('/'))||'/';
  state.paths[state.volume]=parent;state.selected.clear();refresh();
}
function download(path){window.location.href='/download?vol='+encodeURIComponent(state.volume)+'&p='+encodeURIComponent(path);}
function preview(path){
  $('previewTitle').textContent=basename(path);
  $('previewDownload').onclick=()=>download(path);
  $('previewFrame').src='/view?vol='+encodeURIComponent(state.volume)+'&p='+encodeURIComponent(path)+'&t='+Date.now();
  $('preview').classList.add('open');document.body.style.overflow='hidden';
}
function closePreview(){
  $('preview').classList.remove('open');$('previewFrame').src='about:blank';document.body.style.overflow='';
}
function downloadZipSelected(){
  const paths=Array.from(state.selected);if(!paths.length)return;
  if(paths.length>100){notify('Для одного ZIP выберите не более 100 элементов');return;}
  const form=document.createElement('form');form.method='POST';form.action='/api/zip';form.style.display='none';
  const add=(name,value)=>{const input=document.createElement('input');input.type='hidden';input.name=name;input.value=value;form.appendChild(input);};
  add('vol',state.volume);add('paths',paths.join('\n'));document.body.appendChild(form);form.submit();setTimeout(()=>form.remove(),1500);
}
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
  const paths=Array.from(state.selected);
  if(!paths.length)return;
  if(!confirm('Удалить выбранные элементы ('+paths.length+')? Все выбранные папки будут удалены вместе с содержимым.'))return;
  try{
    for(const path of paths) await post('/api/delete',{path});
    state.selected.clear();notify('Выбранные элементы удалены');refresh();
  }catch(error){notify(error.message);refresh();}
}
async function transferSelected(mode){
  const paths=Array.from(state.selected);
  if(!paths.length)return;
  const targetVolume=state.volume==='sd'?'flash':'sd';
  const storage=state.info&&state.info[targetVolume];
  if(!storage||!storage.ready){notify('Целевое хранилище недоступно');return;}
  const defaultDir=state.paths[targetVolume]||'/';
  const targetDirRaw=prompt('Папка назначения в '+(targetVolume==='sd'?'microSD':'внутренней памяти')+':',''+defaultDir);
  if(targetDirRaw===null)return;
  let targetDir=targetDirRaw.trim()||'/';
  if(!targetDir.startsWith('/'))targetDir='/'+targetDir;
  try{
    for(const source of paths){
      await post('/api/transfer',{
        fromVol:state.volume,toVol:targetVolume,from:source,
        to:joinPath(targetDir,basename(source)),mode:mode
      });
    }
    state.selected.clear();
    notify(mode==='move'?'Перемещение завершено':'Копирование завершено');
    refresh();
  }catch(error){notify(error.message);refresh();}
}
function selectAll(){
  const visible=state.items.filter(item=>item.name.toLocaleLowerCase().includes($('search').value.trim().toLocaleLowerCase()));
  const allSelected=visible.length&&visible.every(item=>state.selected.has(joinPath(currentPath(),item.name)));
  for(const item of visible){const path=joinPath(currentPath(),item.name);if(allSelected)state.selected.delete(path);else state.selected.add(path);}
  renderList();
}
function uploadFiles(files){
  const list=Array.from(files||[]);
  if(!list.length)return;
  (async()=>{
    for(let i=0;i<list.length;i++){
      const file=list[i];$('uploadStatus').textContent='Загрузка '+(i+1)+'/'+list.length+': '+file.name;
      try{
        await new Promise((resolve,reject)=>{
          const form=new FormData();form.append('file',file,file.name);
          const xhr=new XMLHttpRequest();
          xhr.open('POST','/upload?vol='+encodeURIComponent(state.volume)+'&dir='+encodeURIComponent(currentPath()));
          xhr.upload.onprogress=event=>{
            if(event.lengthComputable)$('progressBar').style.width=Math.round(event.loaded/event.total*100)+'%';
          };
          xhr.onload=()=>{
            let data={};
            try{data=JSON.parse(xhr.responseText);}catch(_){}
            if(xhr.status>=200&&xhr.status<300&&data.ok!==false)resolve();
            else reject(new Error(data.error||('Ошибка загрузки: HTTP '+xhr.status)));
          };
          xhr.onerror=()=>reject(new Error('Связь с устройством прервана'));
          xhr.send(form);
        });
      }catch(error){notify(error.message);break;}
    }
    $('fileInput').value='';$('progressBar').style.width='0';$('uploadStatus').textContent='';
    refresh();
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
$('search').addEventListener('input',renderList);
$('selectBtn').addEventListener('click',selectAll);
$('deleteBtn').addEventListener('click',deleteSelected);
$('zipBtn').addEventListener('click',downloadZipSelected);
$('copyBtn').addEventListener('click',()=>transferSelected('copy'));
$('moveBtn').addEventListener('click',()=>transferSelected('move'));
$('previewClose').addEventListener('click',closePreview);
$('preview').addEventListener('click',event=>{if(event.target===$('preview'))closePreview();});
document.addEventListener('keydown',event=>{if(event.key==='Escape')closePreview();});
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

void handleList() {
  FS *fs = volumeFS(server.arg("vol"));
  if (!fs) return sendError(503, "Хранилище недоступно. Проверьте подключение и карту.");

  const String path = normalizePath(server.arg("p"));
  if (!path.length()) return sendError(400, "Некорректный путь.");

  File directory = fs->open(path);
  if (!directory || !directory.isDirectory()) {
    if (directory) directory.close();
    return sendError(404, "Папка не найдена.");
  }

  String response;
  response.reserve(9000);
  response = "{\"ok\":true,\"items\":[";
  bool first = true;
  uint16_t count = 0;
  bool truncated = false;

  File entry = directory.openNextFile();
  while (entry) {
    if (count >= MAX_LIST_ITEMS) {
      truncated = true;
      entry.close();
      break;
    }
    const String name = baseName(String(entry.name()));
    if (name.length()) {
      if (!first) response += ",";
      first = false;
      response += "{\"name\":\"" + jsonEscape(name) + "\",\"dir\":";
      response += entry.isDirectory() ? "true" : "false";
      response += ",\"size\":" + number64(entry.size()) + "}";
      ++count;
    }
    entry.close();
    entry = directory.openNextFile();
    yield();
  }
  directory.close();

  response += "],\"truncated\":";
  response += truncated ? "true}" : "false}";
  server.send(200, "application/json; charset=utf-8", response);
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
  if(lower.endsWith(".pdf"))return "application/pdf";if(lower.endsWith(".mp4"))return "video/mp4";
  if(lower.endsWith(".mp3"))return "audio/mpeg";return "application/octet-stream";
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
uint32_t crc32Update(uint32_t crc,const uint8_t *data,size_t length){
  for(size_t i=0;i<length;++i){crc^=data[i];for(uint8_t bit=0;bit<8;++bit)crc=(crc>>1)^(0xEDB88320UL&(0-(crc&1)));}return crc;
}
bool scanZipFile(FS *fs,const String &path,uint32_t &size,uint32_t &crc){
  File file=fs->open(path,FILE_READ);if(!file||file.isDirectory()){if(file)file.close();return false;}
  size=static_cast<uint32_t>(file.size());uint8_t buffer[2048];uint32_t value=0xFFFFFFFFUL;
  while(file.available()){size_t count=file.read(buffer,sizeof(buffer));if(!count)break;value=crc32Update(value,buffer,count);yield();}
  bool complete=!file.available();file.close();crc=value^0xFFFFFFFFUL;return complete;
}
bool collectZipEntries(FS *fs,const String &path,const String &zipName,uint8_t depth,std::vector<ZipEntry> &entries){
  if(!fs||depth>MAX_TREE_DEPTH||entries.size()>=MAX_ZIP_ENTRIES)return false;
  File node=fs->open(path,FILE_READ);if(!node)return false;bool dir=node.isDirectory();node.close();
  if(!dir){ZipEntry item;item.path=path;item.name=zipName;if(item.name.length()>240||!scanZipFile(fs,path,item.size,item.crc))return false;entries.push_back(item);return true;}
  ZipEntry directoryEntry;directoryEntry.path=path;directoryEntry.name=zipName+"/";directoryEntry.directory=true;
  if(directoryEntry.name.length()>240)return false;entries.push_back(directoryEntry);
  File folder=fs->open(path);if(!folder||!folder.isDirectory()){if(folder)folder.close();return false;}
  bool ok=true;File child=folder.openNextFile();
  while(child){String childName=baseName(String(child.name()));child.close();
    String childPath=path=="/"?"/"+childName:path+"/"+childName;
    if(!childName.length()||!collectZipEntries(fs,childPath,zipName+"/"+childName,depth+1,entries)){ok=false;break;}
    child=folder.openNextFile();yield();
  }folder.close();return ok;
}
void zipWrite(const uint8_t *data,size_t length){if(length)server.sendContent(reinterpret_cast<const char*>(data),length);}
void zipU16(uint16_t v){uint8_t b[2]={uint8_t(v),uint8_t(v>>8)};zipWrite(b,2);}
void zipU32(uint32_t v){uint8_t b[4]={uint8_t(v),uint8_t(v>>8),uint8_t(v>>16),uint8_t(v>>24)};zipWrite(b,4);}
void handleZip(){
  FS *fs=volumeFS(server.arg("vol"));if(!fs)return sendError(503,"Хранилище недоступно.");
  std::vector<ZipEntry> entries;
  auto addPath=[&](const String &raw)->bool{
    String path=normalizePath(raw);if(!path.length()||path=="/")return false;
    return collectZipEntries(fs,path,baseName(path),0,entries);
  };
  if(server.hasArg("paths")){
    String paths=server.arg("paths");int start=0;uint16_t selected=0;
    while(start<=paths.length()){
      int end=paths.indexOf('\n',start);if(end<0)end=paths.length();
      String raw=paths.substring(start,end);
      if(raw.length()){if(++selected>MAX_ZIP_SELECTIONS)return sendError(413,"Выберите не более 100 элементов.");
        if(!addPath(raw))return sendError(400,"Не удалось прочитать один из выбранных файлов или папок.");}
      if(end==paths.length())break;start=end+1;
    }
  }else{
    uint16_t selected=0;
    for(int i=0;i<server.args();++i)if(server.argName(i)=="p"){
      if(++selected>MAX_ZIP_SELECTIONS)return sendError(413,"Выберите не более 100 элементов.");
      if(!addPath(server.arg(i)))return sendError(400,"Не удалось прочитать один из выбранных файлов или папок.");
    }
  }
  if(entries.empty())return sendError(400,"Не выбраны файлы.");
  if(entries.size()>MAX_ZIP_ENTRIES)return sendError(413,"Слишком много файлов для ZIP.");
  uint64_t total=0;for(const auto &e:entries)total+=e.size;
  if(total>0xFFFFFFFFULL)return sendError(413,"Размер превышает лимит ZIP32.");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);server.sendHeader("Content-Disposition","attachment; filename=\"StickS3-files.zip\"");
  server.sendHeader("Cache-Control","no-store");server.send(200,"application/zip","");
  uint32_t offset=0;uint8_t buffer[2048];
  for(auto &e:entries){
    e.offset=offset;zipU32(0x04034b50);zipU16(20);zipU16(0x0800);zipU16(0);zipU16(0);zipU16(0);
    zipU32(e.crc);zipU32(e.size);zipU32(e.size);zipU16(uint16_t(e.name.length()));zipU16(0);
    zipWrite(reinterpret_cast<const uint8_t*>(e.name.c_str()),e.name.length());offset+=30+e.name.length();
    if(e.directory)continue;
    File file=fs->open(e.path,FILE_READ);if(!file||file.isDirectory()){if(file)file.close();return;}
    uint32_t sent=0;while(file.available()&&sent<e.size){size_t n=file.read(buffer,sizeof(buffer));if(!n)break;zipWrite(buffer,n);sent+=n;offset+=n;yield();}
    file.close();if(sent!=e.size)return;
  }
  uint32_t centralOffset=offset;
  for(const auto &e:entries){
    zipU32(0x02014b50);zipU16(20);zipU16(20);zipU16(0x0800);zipU16(0);zipU16(0);zipU16(0);
    zipU32(e.crc);zipU32(e.size);zipU32(e.size);zipU16(uint16_t(e.name.length()));zipU16(0);zipU16(0);
    zipU16(0);zipU16(0);zipU32(0);zipU32(e.offset);zipWrite(reinterpret_cast<const uint8_t*>(e.name.c_str()),e.name.length());
    offset+=46+e.name.length();
  }
  uint32_t centralSize=offset-centralOffset;zipU32(0x06054b50);zipU16(0);zipU16(0);
  zipU16(uint16_t(entries.size()));zipU16(uint16_t(entries.size()));zipU32(centralSize);zipU32(centralOffset);zipU16(0);
  server.sendContent("");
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
  target.close();
  source.close();
  return ok;
}

void handleTransfer() {
  const String sourceVolume = server.arg("fromVol");
  const String targetVolume = server.arg("toVol");
  if (sourceVolume == targetVolume) return sendError(400, "Выберите другое хранилище.");
  FS *sourceFS = volumeFS(sourceVolume);
  FS *targetFS = volumeFS(targetVolume);
  if (!sourceFS || !targetFS) return sendError(503, "Одно из хранилищ недоступно.");

  const String sourcePath = normalizePath(server.arg("from"));
  const String targetPath = normalizePath(server.arg("to"));
  const String mode = server.arg("mode");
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
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (uploadFile) uploadFile.close();
    if (uploadCreated && uploadFS && uploadTarget.length()) uploadFS->remove(uploadTarget);
    uploadFailed = true;
    if (!uploadError.length()) uploadError = "Загрузка отменена.";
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
  M5.Display.setBrightness(170);
  M5.Display.setTextSize(1);
  M5.Display.setTextWrap(false);
  const int width = M5.Display.width();
  const int height = M5.Display.height();

  const uint16_t background = 0x0861;
  const uint16_t panel = 0x10A3;
  const uint16_t accent = 0x5F5B;
  const uint16_t foreground = 0xFFFF;
  const uint16_t muted = 0xBDF7;
  const uint16_t good = 0x5F6D;
  const uint16_t bad = 0xF986;

  M5.Display.fillScreen(background);
  M5.Display.fillRoundRect(5, 5, width - 10, height - 10, 8, panel);
  M5.Display.setTextColor(accent, panel);
  M5.Display.setCursor(12, 10);
  M5.Display.print("STICK S3");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(86, 10);
  M5.Display.print("FILE MANAGER");
  M5.Display.drawFastHLine(12, 26, width - 24, 0x3A58);

  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(12, 34);
  M5.Display.print("WI-FI");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(57, 34);
  M5.Display.print(AP_SSID);

  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(12, 51);
  M5.Display.print("PASS");
  M5.Display.setTextColor(foreground, panel);
  M5.Display.setCursor(57, 51);
  M5.Display.print(wifiPassword);

  M5.Display.setTextColor(accent, panel);
  M5.Display.setCursor(12, 68);
  M5.Display.print("OPEN  192.168.4.1");

  M5.Display.fillRoundRect(12, 87, 94, 19, 5, sdAvailable() ? 0x1D66 : 0x6228);
  M5.Display.fillRoundRect(112, 87, 116, 19, 5, flashMounted ? 0x1D66 : 0x6228);
  M5.Display.setTextColor(sdAvailable() ? good : bad, sdAvailable() ? 0x1D66 : 0x6228);
  M5.Display.setCursor(18, 93);
  M5.Display.print(sdAvailable() ? "SD  READY" : "SD  OFF");
  M5.Display.setTextColor(flashMounted ? good : bad, flashMounted ? 0x1D66 : 0x6228);
  M5.Display.setCursor(119, 93);
  M5.Display.print(flashMounted ? "FLASH  READY" : "FLASH  OFF");

  M5.Display.setTextColor(muted, panel);
  M5.Display.setCursor(12, height - 18);
  M5.Display.print("A: retry SD       B: restart");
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
    server.send(404, "text/plain; charset=utf-8", "Not found");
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

  setupServer();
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

  server.handleClient();
  delay(2);
}
