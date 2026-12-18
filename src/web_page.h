#pragma once
// The two web pages. Everything is inline (no CDN), so they also work on the setup hotspot,
// which has no internet.
//
//  WIFI_HTML   served on the setup hotspot (192.168.4.1): only chooses the home Wi-Fi.
//  INDEX_HTML  served on the home network (http://mailbox.local): all other settings.

static const char STYLE_CSS[] = R"rawcss(
:root{--bg:#f3f4f6;--card:#fff;--fg:#1f2430;--mut:#6b7280;--acc:#c8372d;--ok:#15803d;--err:#b91c1c;--bd:#e5e7eb;--in:#f9fafb}
*{box-sizing:border-box}
body{margin:0;font:15px/1.45 -apple-system,system-ui,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--fg)}
header{background:var(--acc);color:#fff;padding:12px 16px;display:flex;align-items:center;gap:10px}
header h1{font-size:18px;margin:0;flex:1}
.pillh{font-size:13px;background:rgba(255,255,255,.22);padding:3px 10px;border-radius:99px}
nav{display:flex;background:#fff;border-bottom:1px solid var(--bd);overflow-x:auto}
nav button{flex:1;border:0;background:none;padding:12px 10px;font:inherit;color:var(--mut);border-bottom:3px solid transparent;cursor:pointer;white-space:nowrap}
nav button.on{color:var(--fg);border-bottom-color:var(--acc);font-weight:600}
main{max-width:620px;margin:0 auto;padding:12px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px 16px;margin-bottom:12px}
.card h2{font-size:16px;margin:0 0 10px}
.card.next{border-color:var(--acc);border-width:2px}
label{display:block;font-size:13px;color:var(--mut);margin:12px 0 4px}
input[type=text],input[type=password],input[type=number],select,textarea{width:100%;padding:10px;border:1px solid var(--bd);border-radius:8px;font:inherit;background:var(--in);color:var(--fg)}
textarea{min-height:54px;resize:vertical}
label.chk{display:flex;gap:8px;align-items:flex-start;color:var(--fg);font-size:14px}
label.chk input{margin-top:3px}
button.b{border:0;border-radius:8px;padding:10px 14px;font:inherit;font-weight:600;cursor:pointer;background:var(--acc);color:#fff}
button.s{background:#e5e7eb;color:var(--fg)}
button.d{background:#fff;color:var(--err);border:1px solid #f1c4c4}
button:disabled{opacity:.5;cursor:default}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:12px}
.muted{color:var(--mut);font-size:13px}
.ok{color:var(--ok)}.err{color:var(--err)}
.list{list-style:none;margin:0;padding:0}
.list li{display:flex;align-items:center;gap:8px;padding:9px 0;border-bottom:1px solid var(--bd)}
.list li:last-child{border-bottom:0}
.grow{flex:1;min-width:0}
.ell{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.pill{font-size:12px;padding:2px 8px;border-radius:99px;background:#eef2ff;color:#3730a3}
.code{font:700 30px/1.2 ui-monospace,Menlo,Consolas,monospace;letter-spacing:3px;margin:8px 0}
.addr{font:700 22px/1.3 ui-monospace,Menlo,Consolas,monospace;margin:6px 0;word-break:break-all}
.steps{padding-left:20px;margin:0}.steps li{margin:10px 0}
.net{cursor:pointer}
.hide{display:none!important}
a{color:var(--acc)}
)rawcss";

// ---------------------------------------------------------------------------------------
// Setup hotspot: Wi-Fi only.

static const char WIFI_HTML[] = R"rawhtml(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mail Flag Wi-Fi setup</title>
<link rel="stylesheet" href="/style.css">
</head><body>
<header><h1>Mail Flag: Wi-Fi setup</h1></header>
<main>
<section id="already" class="card hide"></section>

<section id="form" class="card">
 <h2>Choose your home Wi-Fi</h2>
 <div class="row" style="margin-top:0"><button class="b s" id="scanBtn">Scan again</button><span id="scanMsg" class="muted"></span></div>
 <ul id="scanList" class="list"></ul>
 <label for="w-ssid">Network name</label><input id="w-ssid" type="text" autocapitalize="off" autocomplete="off" spellcheck="false">
 <label for="w-pass">Password</label><input id="w-pass" type="password" autocomplete="off">
 <label class="chk"><input id="w-show" type="checkbox"> Show password</label>
 <p class="muted">Don't see your network? Mail Flag only works with 2.4 GHz Wi-Fi.</p>
 <div class="row"><button class="b" id="wifiGo">Connect</button></div>
 <p id="wifiMsg"></p>
</section>

<section id="done" class="card hide">
 <h2 class="ok">Connected!</h2>
 <p>Mail Flag is now on <b class="dSsid"></b>. All other settings, like your mail account, are on a page on that network:</p>
 <ol class="steps">
  <li>Switch your phone back to <b class="dSsid"></b>. This hotspot turns itself off in a minute.</li>
  <li>Open this address in your browser:
   <div class="addr" id="dAddr"></div>
   <button class="b s" id="copyAddr">Copy address</button></li>
  <li>Create a password for the settings page, then add your mail account.</li>
 </ol>
 <p class="muted">If that doesn't open (some Android phones don't know .local names), try <b id="dShort"></b> or <b id="dIp"></b>.</p>
</section>

<section id="forgot" class="card hide">
 <h2>Forgot the settings password?</h2>
 <p class="muted">Clear it here. Next time you open the settings page on your home Wi-Fi, it asks you to create a new one. Your mail accounts and Wi-Fi stay as they are.</p>
 <div class="row"><button class="b d" id="forgotBtn">Clear the settings password</button><span id="forgotMsg"></span></div>
</section>
</main>
<script>
const $=id=>document.getElementById(id);
const esc=s=>String(s==null?'':s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const show=(el,on)=>el.classList.toggle('hide',!on);
function msg(el,text,ok){el.textContent=text||'';el.className=ok===true?'ok':ok===false?'err':'muted';}
async function call(path,data){
  const r=await fetch(path,data?{method:'POST',body:new URLSearchParams(data)}:{});
  let j={};try{j=await r.json();}catch(e){}
  if(!r.ok)throw new Error(j.error||('Error '+r.status));
  return j;
}
function copyText(t){const ta=document.createElement('textarea');ta.value=t;document.body.appendChild(ta);ta.select();try{document.execCommand('copy');}catch(e){}ta.remove();}
function bars(r){return r>-55?'\u2582\u2584\u2586\u2588':r>-67?'\u2582\u2584\u2586':r>-78?'\u2582\u2584':'\u2582';}

let HOST='mailbox.local';
async function init(){
  let S={};try{S=await call('/api/state');}catch(e){}
  if(S.host)HOST=S.host;
  if(S.connected){
    $('already').innerHTML=`Mail Flag is connected to <b>${esc(S.ssid)}</b>. Its settings page is at <b>http://${esc(HOST)}</b> (or http://${esc(S.ip)}) on that network. To use a different Wi-Fi, choose it below.`;
    show($('already'),true);
  }
  show($('forgot'),!!S.hasAdmin);
  scan();
}
async function scan(){
  msg($('scanMsg'),'Scanning...');const t0=Date.now();
  const go=async()=>{
    let r;try{r=await call('/api/wifi/scan');}catch(e){msg($('scanMsg'),e.message,false);return;}
    if(r.scanning&&Date.now()-t0<15000){setTimeout(go,1500);return;}
    msg($('scanMsg'),r.networks.length?'Tap your network.':'No networks found.');
    $('scanList').innerHTML=r.networks.map(n=>`<li class="net" data-ssid="${esc(n.ssid)}"><div class="grow ell">${esc(n.ssid)}${n.secure?'':' <span class="muted">(open)</span>'}</div><span class="muted">${bars(n.rssi)}</span></li>`).join('');
    document.querySelectorAll('#scanList .net').forEach(li=>li.onclick=()=>{$('w-ssid').value=li.dataset.ssid;$('w-pass').focus();});
  };
  go();
}
$('scanBtn').onclick=scan;
$('w-show').onchange=()=>{$('w-pass').type=$('w-show').checked?'text':'password';};
function showDone(ssid,ip){
  document.querySelectorAll('.dSsid').forEach(e=>e.textContent=ssid);
  $('dAddr').textContent='http://'+HOST;
  $('dShort').textContent='http://'+HOST.replace(/\.local$/,'')+'/';
  $('dIp').textContent='http://'+ip;
  ['already','form','forgot'].forEach(i=>show($(i),false));
  show($('done'),true);window.scrollTo(0,0);
}
$('copyAddr').onclick=()=>{copyText($('dAddr').textContent);$('copyAddr').textContent='Copied';setTimeout(()=>$('copyAddr').textContent='Copy address',1500);};
$('wifiGo').onclick=async()=>{
  const ssid=$('w-ssid').value.trim(),pass=$('w-pass').value,m=$('wifiMsg');
  if(!ssid){msg(m,'Choose or type your network name.',false);return;}
  if(pass.length>0&&pass.length<8){msg(m,'Wi-Fi passwords have at least 8 characters.',false);return;}
  $('wifiGo').disabled=true;
  try{await call('/api/wifi/connect',{ssid,pass});}catch(e){msg(m,e.message,false);$('wifiGo').disabled=false;return;}
  msg(m,'Connecting... this can take 20 seconds.');const t0=Date.now();
  const poll=async()=>{
    let r;
    try{r=await call('/api/wifi/test');}catch(e){
      if(Date.now()-t0<90000){msg(m,'Waiting for your phone to rejoin the hotspot...');setTimeout(poll,2000);}
      else{msg(m,'Lost contact. Rejoin the MailFlag hotspot and reload this page.',false);$('wifiGo').disabled=false;}
      return;}
    if(r.state==='connecting'&&Date.now()-t0<60000){setTimeout(poll,1500);return;}
    $('wifiGo').disabled=false;
    if(r.state==='connected')showDone(ssid,r.ip);
    else msg(m,(r.msg||'Could not connect')+'. Check the password and try again.',false);
  };
  setTimeout(poll,1500);
};
$('forgotBtn').onclick=async()=>{
  if(!confirm('Clear the password of the settings page?'))return;
  try{await call('/api/admin/clear',{});show($('forgotBtn'),false);msg($('forgotMsg'),'Cleared. Create a new one when you open the settings page on your home Wi-Fi.',true);}
  catch(e){msg($('forgotMsg'),e.message,false);}
};
init();
</script></body></html>
)rawhtml";

// ---------------------------------------------------------------------------------------
// Home network: all settings.

static const char INDEX_HTML[] = R"rawhtml(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mail Flag</title>
<link rel="stylesheet" href="/style.css">
</head><body>
<header><h1>Mail Flag</h1><span id="flagPill" class="pillh hide"></span></header>
<nav id="tabs" class="hide">
<button data-t="status">Status</button><button data-t="accounts">Accounts</button><button data-t="wifi">Wi-Fi</button><button data-t="settings">Settings</button>
</nav>
<main>
<section id="v-create" class="card hide">
 <h2>Create a password for this page</h2>
 <p class="muted">Anyone on your home Wi-Fi can reach this page, so it's protected. You'll use this password to log in from other phones or computers.</p>
 <label for="newPw1">Password (at least 6 characters)</label><input id="newPw1" type="password" autocomplete="new-password">
 <label for="newPw2">Same password again</label><input id="newPw2" type="password" autocomplete="new-password">
 <div class="row"><button class="b" id="createBtn">Save and continue</button><span id="createMsg"></span></div>
</section>
<section id="v-login" class="card hide">
 <h2>Log in</h2>
 <label for="loginPw">Settings password</label><input id="loginPw" type="password" autocomplete="current-password">
 <div class="row"><button class="b" id="loginBtn">Log in</button><span id="loginMsg"></span></div>
 <p class="muted">Forgot it? Hold the button on Mail Flag for 5 seconds, join its <b id="loginAp">MailFlag</b> hotspot and choose "Forgot the settings password?".</p>
</section>

<div id="t-status" class="tab hide">
 <section id="nextStep" class="card next hide"><h2>Next step: add your mail account</h2>
  <p>Mail Flag is online. Add the mail account it should watch, and the flag goes up when new mail arrives.</p>
  <div class="row"><button class="b" id="nextAdd">Add mail account</button></div></section>
 <section class="card"><h2>Flag</h2><div id="flagState"></div><ul id="pendList" class="list"></ul>
  <div class="row"><button class="b" id="ackBtn">Lower the flag</button><button class="b s" id="testMailBtn">Send a test mail</button></div>
  <p class="muted">The test mail raises the flag and plays the new-mail animation, without touching your mailbox.</p></section>
 <section class="card"><h2>Accounts</h2><ul id="acctStatus" class="list"></ul></section>
 <section class="card"><h2>Device</h2><div id="devInfo" class="muted"></div></section>
</div>

<div id="t-accounts" class="tab hide">
 <section class="card" id="acctListCard"><h2>Mail accounts</h2><ul id="acctList" class="list"></ul>
  <div class="row"><button class="b" id="addAcct">Add account</button></div></section>
 <section class="card hide" id="acctForm">
  <h2 id="formTitle">Add account</h2>
  <label for="f-preset">Provider</label>
  <select id="f-preset"><option value="gmail">Gmail</option><option value="outlook">Outlook / Hotmail / Microsoft 365</option><option value="icloud">iCloud</option><option value="yahoo">Yahoo</option><option value="custom">Other (IMAP)</option></select>
  <p id="f-help" class="muted"></p>
  <label for="f-label">Name (optional, shown on errors)</label><input id="f-label" type="text" maxlength="40">
  <div id="imapFields">
   <div id="hostFields"><label for="f-host">IMAP server</label><input id="f-host" type="text" autocapitalize="off" spellcheck="false">
    <label for="f-port">Port</label><input id="f-port" type="number" value="993">
    <label class="chk"><input id="f-ssl" type="checkbox" checked> Use SSL/TLS (strongly recommended)</label></div>
   <label for="f-user">Email address / username</label><input id="f-user" type="text" autocapitalize="off" autocomplete="off" spellcheck="false">
   <label for="f-pass">App password</label><input id="f-pass" type="password" autocomplete="new-password">
  </div>
  <div id="msFields">
   <label for="f-cid">Microsoft app (client) ID</label><input id="f-cid" type="text" autocapitalize="off" spellcheck="false" placeholder="00000000-0000-0000-0000-000000000000">
   <label for="f-tenant">Account type</label><select id="f-tenant"><option value="common">Personal or work (common)</option><option value="consumers">Personal only (consumers)</option><option value="organizations">Work or school only (organizations)</option></select>
   <p id="msSigned" class="muted"></p>
  </div>
  <label class="chk" id="primRow"><input id="f-prim" type="checkbox" checked> <span id="primLbl"></span></label>
  <label class="chk"><input id="f-nl" type="checkbox" checked> Ignore newsletters and mailing lists</label>
  <label for="f-ign">Never raise the flag for (addresses or @domains, comma separated)</label><textarea id="f-ign"></textarea>
  <label for="f-alw">Always raise the flag for (beats every filter)</label><textarea id="f-alw"></textarea>
  <label class="chk"><input id="f-en" type="checkbox" checked> Account enabled</label>
  <div class="row">
   <button class="b" id="saveAcct">Save</button>
   <button class="b hide" id="msSignIn">Save and sign in with Microsoft</button>
   <button class="b s" id="testAcct">Test connection</button>
   <button class="b s" id="cancelAcct">Back</button>
  </div>
  <p id="acctMsg"></p>
  <div id="msBox" class="card hide" style="background:#f8fafc">
   <div id="msText"></div><div id="msCode" class="code"></div>
   <div class="row"><a id="msLink" target="_blank" rel="noopener" class="hide">Open microsoft.com/devicelogin</a><button class="b s hide" id="msCopy">Copy code</button><button class="b s" id="msCancel">Cancel</button></div>
  </div>
 </section>
</div>

<div id="t-wifi" class="tab hide">
 <section class="card"><h2>Connection</h2><div id="wifiNow"></div></section>
 <section class="card"><h2>Saved networks</h2><p class="muted">Mail Flag uses the strongest saved network in range.</p><ul id="wifiSaved" class="list"></ul></section>
 <section class="card"><h2>Add a backup network</h2>
  <div class="row" style="margin-top:0"><button class="b s" id="scanBtn">Scan again</button><span id="scanMsg" class="muted"></span></div>
  <ul id="scanList" class="list"></ul>
  <label for="w-ssid">Network name</label><input id="w-ssid" type="text" autocapitalize="off" autocomplete="off" spellcheck="false">
  <label for="w-pass">Password</label><input id="w-pass" type="password" autocomplete="off">
  <label class="chk"><input id="w-show" type="checkbox"> Show password</label>
  <p class="muted">Mail Flag only works with 2.4 GHz Wi-Fi. To move it to a different Wi-Fi right away, hold its button for 5 seconds and use the setup hotspot.</p>
  <div class="row"><button class="b" id="wifiGo">Save network</button></div>
  <p id="wifiMsg"></p>
 </section>
</div>

<div id="t-settings" class="tab hide">
 <section class="card"><h2>Mail check</h2>
  <label for="s-poll">Check every ... seconds (30 to 600)</label><input id="s-poll" type="number" min="30" max="600"></section>
 <section class="card"><h2>Flag servo</h2>
  <label for="s-down">Flag down angle (0 to 180)</label><div class="row" style="margin-top:0"><input id="s-down" type="number" min="0" max="180" style="flex:1;width:auto"><button class="b s" data-servo="s-down">Test</button></div>
  <label for="s-up">Flag up angle (0 to 180)</label><div class="row" style="margin-top:0"><input id="s-up" type="number" min="0" max="180" style="flex:1;width:auto"><button class="b s" data-servo="s-up">Test</button></div>
  <p class="muted">Test moves the flag for 3 seconds. Save to keep the angles.</p></section>
 <section class="card"><h2>Screen</h2><label for="s-bright">Brightness</label><input id="s-bright" type="range" min="1" max="255" style="width:100%"></section>
 <section class="card"><h2>Microsoft (Outlook)</h2>
  <label for="s-cid">App (client) ID</label><input id="s-cid" type="text" autocapitalize="off" spellcheck="false">
  <label for="s-tenant">Account type</label><select id="s-tenant"><option value="common">Personal or work (common)</option><option value="consumers">Personal only (consumers)</option><option value="organizations">Work or school only (organizations)</option></select></section>
 <div class="row" style="margin:0 0 12px"><button class="b" id="saveSettings">Save settings</button><span id="setMsg"></span></div>
 <section class="card"><h2>Settings password</h2><input id="adminPw" type="password" placeholder="New password, at least 6 characters" autocomplete="new-password">
  <div class="row"><button class="b s" id="adminSave">Change password</button><span id="adminMsg"></span></div></section>
 <section class="card"><h2>Factory reset</h2><p class="muted">Erases Wi-Fi networks, accounts and settings. Holding the button for 10 seconds does the same.</p>
  <div class="row"><button class="b d" id="resetBtn">Factory reset</button><button class="b s" id="logoutBtn">Log out</button></div></section>
</div>
</main>
<script>
const $=id=>document.getElementById(id);
const esc=s=>String(s==null?'':s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const show=(el,on)=>el.classList.toggle('hide',!on);
let S={},ST=null,accounts=[],msCfg={},editIdx=-1,tab='status';
const timers={};

async function api(path,data){
  const r=await fetch(path,data?{method:'POST',body:new URLSearchParams(data)}:{});
  let j={};try{j=await r.json();}catch(e){}
  if(r.status===401){boot();throw new Error('Please log in');}
  if(!r.ok)throw new Error(j.error||('Error '+r.status));
  return j;
}
function msg(el,text,ok){el.textContent=text||'';el.className=ok===true?'ok':ok===false?'err':'muted';}
function ago(s){if(s==null)return '';if(s<60)return s+' s';if(s<3600)return Math.round(s/60)+' min';if(s<86400)return Math.round(s/3600)+' h';return Math.round(s/86400)+' d';}
function copyText(t){const ta=document.createElement('textarea');ta.value=t;document.body.appendChild(ta);ta.select();try{document.execCommand('copy');}catch(e){}ta.remove();}

async function boot(){
  try{S=await(await fetch('/api/state')).json();}catch(e){return;}
  ['v-create','v-login','tabs','flagPill'].forEach(i=>show($(i),false));
  document.querySelectorAll('.tab').forEach(t=>show(t,false));
  clearInterval(timers.status);
  if(!S.hasAdmin){show($('v-create'),true);$('newPw1').focus();return;}
  if(!S.auth){$('loginAp').textContent=S.apSsid||'MailFlag';show($('v-login'),true);$('loginPw').focus();return;}
  show($('tabs'),true);
  openTab(tab);
  refresh();
  timers.status=setInterval(refresh,4000);
}
function openTab(t){
  tab=t;
  document.querySelectorAll('nav button').forEach(b=>b.classList.toggle('on',b.dataset.t===t));
  document.querySelectorAll('.tab').forEach(x=>show(x,x.id==='t-'+t));
  if(t==='accounts'){show($('acctForm'),false);show($('acctListCard'),true);return loadAccounts();}
  if(t==='wifi'){loadWifi();scan();}
  if(t==='settings')loadSettings();
}
document.querySelectorAll('nav button').forEach(b=>b.onclick=()=>openTab(b.dataset.t));

$('createBtn').onclick=async()=>{
  const a=$('newPw1').value,b=$('newPw2').value;
  if(a.length<6){msg($('createMsg'),'Use at least 6 characters',false);return;}
  if(a!==b){msg($('createMsg'),'The two passwords are different',false);return;}
  try{await api('/api/admin',{password:a});$('newPw1').value=$('newPw2').value='';msg($('createMsg'),'');boot();}
  catch(e){msg($('createMsg'),e.message,false);}
};
$('newPw2').onkeydown=e=>{if(e.key==='Enter')$('createBtn').click();};
$('loginBtn').onclick=async()=>{try{await api('/api/login',{password:$('loginPw').value});$('loginPw').value='';msg($('loginMsg'),'');boot();}catch(e){msg($('loginMsg'),e.message,false);}};
$('loginPw').onkeydown=e=>{if(e.key==='Enter')$('loginBtn').click();};
$('logoutBtn').onclick=async()=>{await api('/api/logout',{});boot();};
$('adminSave').onclick=async()=>{
  const pw=$('adminPw').value;
  if(pw.length<6){msg($('adminMsg'),'Use at least 6 characters',false);return;}
  try{await api('/api/admin',{password:pw});$('adminPw').value='';msg($('adminMsg'),'Saved',true);}catch(e){msg($('adminMsg'),e.message,false);}
};

// ---------------------------------------------------------------- status
async function refresh(){
  try{ST=await api('/api/status');}catch(e){return;}
  const pill=$('flagPill');show(pill,true);pill.textContent=ST.flagUp?'Flag up':'Flag down';
  show($('nextStep'),ST.accountCount===0);
  const n=ST.pending.length;
  $('flagState').innerHTML=ST.flagUp?'<b>Up</b>: '+n+' new mail'+(n>1?'s':''):'Down: nothing new.';
  $('pendList').innerHTML=ST.pending.map(p=>`<li><div class="grow"><div class="ell"><b>${esc(p.from)}</b> <span class="muted">${esc(p.account)}</span></div><div class="ell muted">${esc(p.subject)}</div></div></li>`).join('');
  $('ackBtn').disabled=!ST.flagUp;
  $('acctStatus').innerHTML=ST.accounts.length?ST.accounts.map(a=>`<li><div class="grow"><b>${esc(a.label)}</b><div class="${a.ok?'ok':(a.checked?'err':'muted')}">${esc(a.text)}</div></div><span class="muted">${a.checked?ago(a.ago)+' ago':''}</span></li>`).join(''):'<li class="muted">No accounts yet.</li>';
  const w=ST.wifi,d=ST.device;
  $('devInfo').innerHTML=`Wi-Fi: ${w.connected?esc(w.ssid)+' ('+w.rssi+' dBm), '+esc(w.ip):'not connected'}<br>Setup hotspot: ${w.ap?esc(w.apSsid)+' (on)':'off'}<br>Screen: ${d.screen?'connected':'<span class="err">not found</span> (check SDA on GPIO5, SCL on GPIO6)'}<br>Firmware ${esc(d.version)}, running for ${ago(d.uptime)}, free memory ${Math.round(d.heap/1024)} KB`;
  renderWifiNow();
}
$('ackBtn').onclick=async()=>{await api('/api/ack',{});setTimeout(refresh,300);};
$('testMailBtn').onclick=async()=>{await api('/api/testmail',{});setTimeout(refresh,300);};
$('nextAdd').onclick=async()=>{await openTab('accounts');editAcct(-1);};

// ---------------------------------------------------------------- accounts
const PRESETS={
 gmail:{host:'imap.gmail.com',prim:'Only the Primary tab (ignore Promotions, Social, Updates, Forums)',help:'Gmail needs an app password: turn on 2-Step Verification, then create one at myaccount.google.com/apppasswords. Your normal password won\'t work.'},
 outlook:{ms:true,prim:'Only the Focused Inbox (turn off if you don\'t use Focused Inbox)',help:'Outlook uses Microsoft sign-in, no password is stored. You need the client ID of your own free app registration (see the README).'},
 icloud:{host:'imap.mail.me.com',help:'iCloud needs an app-specific password: account.apple.com, Sign-In and Security, App-Specific Passwords. Use your full iCloud address as username.'},
 yahoo:{host:'imap.mail.yahoo.com',help:'Yahoo needs an app password: Account Security, Generate app password.'},
 custom:{host:'',help:'Any IMAP server. Use an app password if your provider offers one.'}
};
async function loadAccounts(){
  let r;try{r=await api('/api/accounts');}catch(e){return;}
  accounts=r.accounts;msCfg={cid:r.msClientId,tenant:r.msTenant};
  $('acctList').innerHTML=accounts.length?accounts.map(a=>`<li><div class="grow"><div class="ell"><b>${esc(a.label||a.msEmail||a.user||'Account')}</b> <span class="pill">${esc(a.provider)}</span>${a.enabled?'':' <span class="muted">(off)</span>'}</div><div class="ell muted">${esc(a.type==='ms'?(a.signedIn?a.msEmail:'Not signed in yet'):a.user)}</div></div><button class="b s" onclick="editAcct(${a.i})">Edit</button><button class="b d" onclick="delAcct(${a.i})">Delete</button></li>`).join(''):'<li class="muted">No accounts yet.</li>';
  $('addAcct').disabled=accounts.length>=r.max;
}
function presetChanged(keep){
  const p=$('f-preset').value,P=PRESETS[p];
  $('f-help').textContent=P.help;
  show($('imapFields'),!P.ms);show($('msFields'),!!P.ms);show($('hostFields'),p==='custom');
  if(!keep&&!P.ms&&p!=='custom'){$('f-host').value=P.host;$('f-port').value=993;$('f-ssl').checked=true;}
  show($('primRow'),!!P.prim);if(P.prim)$('primLbl').textContent=P.prim;
  show($('msSignIn'),!!P.ms);
}
$('f-preset').onchange=()=>presetChanged(false);
function editAcct(i){
  editIdx=i;const a=accounts.find(x=>x.i===i)||{};
  $('formTitle').textContent=i<0?'Add account':'Edit account';
  $('f-preset').value=a.preset||'gmail';
  $('f-label').value=a.label||'';
  $('f-host').value=a.host||'';$('f-port').value=a.port||993;$('f-ssl').checked=a.ssl!==false;
  $('f-user').value=a.user||'';$('f-pass').value='';
  $('f-pass').placeholder=a.hasPass?'Saved. Leave empty to keep it.':'';
  $('f-cid').value=msCfg.cid||'';$('f-tenant').value=msCfg.tenant||'common';
  $('msSigned').textContent=a.type==='ms'?(a.signedIn?'Signed in as '+a.msEmail:'Not signed in yet.'):'';
  $('f-prim').checked=a.primaryOnly!==false;$('f-nl').checked=a.ignoreNewsletters!==false;
  $('f-ign').value=a.ignoreSenders||'';$('f-alw').value=a.alwaysSenders||'';$('f-en').checked=a.enabled!==false;
  presetChanged(i>=0);
  msg($('acctMsg'),'');show($('msBox'),false);stopMs();
  show($('acctForm'),true);show($('acctListCard'),false);
  $('testAcct').disabled=i<0;
  window.scrollTo(0,0);
}
$('addAcct').onclick=()=>editAcct(-1);
$('cancelAcct').onclick=()=>{stopMs();show($('acctForm'),false);show($('acctListCard'),true);loadAccounts();};
async function delAcct(i){if(!confirm('Remove this account from the device?'))return;try{await api('/api/accounts/delete',{i});}catch(e){alert(e.message);}loadAccounts();refresh();}
function formData(){return{i:editIdx,preset:$('f-preset').value,label:$('f-label').value,host:$('f-host').value,port:$('f-port').value,ssl:$('f-ssl').checked?1:0,user:$('f-user').value,pass:$('f-pass').value,primaryOnly:$('f-prim').checked?1:0,ignoreNewsletters:$('f-nl').checked?1:0,ignoreSenders:$('f-ign').value,alwaysSenders:$('f-alw').value,enabled:$('f-en').checked?1:0,msClientId:$('f-cid').value,msTenant:$('f-tenant').value};}
async function saveAcct(){
  const r=await api('/api/accounts/save',formData());
  editIdx=r.i;$('testAcct').disabled=false;$('f-pass').value='';
  await loadAccounts();
  const a=accounts.find(x=>x.i===editIdx);if(a)$('f-pass').placeholder=a.hasPass?'Saved. Leave empty to keep it.':'';
  refresh();
}
$('saveAcct').onclick=async()=>{try{await saveAcct();msg($('acctMsg'),'Saved. Mail Flag checks this account now.',true);}catch(e){msg($('acctMsg'),e.message,false);}};
$('testAcct').onclick=async()=>{
  if(editIdx<0)return;
  msg($('acctMsg'),'Testing... this can take 10 to 20 seconds.');
  try{await api('/api/accounts/test',{i:editIdx});}catch(e){msg($('acctMsg'),e.message,false);return;}
  const t0=Date.now();
  const poll=async()=>{
    let r;try{r=await api('/api/accounts/test?i='+editIdx);}catch(e){setTimeout(poll,2000);return;}
    if(r.busy||!r.done){if(Date.now()-t0<90000)setTimeout(poll,1500);else msg($('acctMsg'),'No answer. Try again.',false);return;}
    msg($('acctMsg'),r.msg,r.ok);
  };
  setTimeout(poll,1500);
};
$('msSignIn').onclick=async()=>{
  if(!$('f-cid').value.trim()){msg($('acctMsg'),'Enter the Microsoft app (client) ID first.',false);return;}
  try{await saveAcct();await api('/api/ms/start',{i:editIdx});}catch(e){msg($('acctMsg'),e.message,false);return;}
  msg($('acctMsg'),'');show($('msBox'),true);$('msText').textContent='Asking Microsoft for a code...';$('msCode').textContent='';
  show($('msLink'),false);show($('msCopy'),false);
  stopMs();timers.ms=setInterval(pollMs,2000);
};
async function pollMs(){
  let r;try{r=await api('/api/ms/status');}catch(e){return;}
  if(r.state==='waiting'){
    $('msText').innerHTML='On any phone or PC, open <b>microsoft.com/devicelogin</b>, enter this code and sign in. It\'s also on the device\'s screen.';
    $('msCode').textContent=r.userCode;$('msLink').href=r.uri||'https://microsoft.com/devicelogin';show($('msLink'),true);show($('msCopy'),true);
  }else if(r.state==='success'){stopMs();show($('msBox'),false);msg($('acctMsg'),r.message+'. Mail Flag checks this account now.',true);$('msSigned').textContent=r.message;loadAccounts();refresh();}
  else if(r.state==='failed'){stopMs();show($('msBox'),false);msg($('acctMsg'),r.message,false);}
  else if(r.state==='idle'){stopMs();show($('msBox'),false);}
}
function stopMs(){clearInterval(timers.ms);}
$('msCopy').onclick=()=>{copyText($('msCode').textContent);$('msCopy').textContent='Copied';setTimeout(()=>$('msCopy').textContent='Copy code',1500);};
$('msCancel').onclick=async()=>{stopMs();show($('msBox'),false);try{await api('/api/ms/cancel',{});}catch(e){}};

// ---------------------------------------------------------------- Wi-Fi
function bars(r){return r>-55?'\u2582\u2584\u2586\u2588':r>-67?'\u2582\u2584\u2586':r>-78?'\u2582\u2584':'\u2582';}
function renderWifiNow(){
  if(!ST)return;const w=ST.wifi;
  $('wifiNow').innerHTML=w.connected?`Connected to <b>${esc(w.ssid)}</b> (${w.rssi} dBm)<br><span class="muted">Address: http://${esc(S.host||'mailbox.local')} (or http://${esc(w.ip)})</span>`:'<span class="err">Not connected</span>';
}
async function loadWifi(){
  let r;try{r=await api('/api/wifi/list');}catch(e){return;}
  $('wifiSaved').innerHTML=r.networks.length?r.networks.map((n,i)=>`<li><div class="grow ell">${esc(n.ssid)}</div>${i>0?`<button class="b s" title="Move up" onclick="wifiUp(${i})">&uarr;</button>`:''}<button class="b d" onclick="wifiDel(${i})">Remove</button></li>`).join(''):'<li class="muted">None yet.</li>';
  renderWifiNow();
}
async function wifiUp(i){await api('/api/wifi/up',{i});loadWifi();}
async function wifiDel(i){if(!confirm('Remove this network? If it is the one Mail Flag uses now, it disconnects when it next reconnects.'))return;await api('/api/wifi/remove',{i});loadWifi();}
async function scan(){
  msg($('scanMsg'),'Scanning...');const t0=Date.now();
  const go=async()=>{
    let r;try{r=await api('/api/wifi/scan');}catch(e){msg($('scanMsg'),e.message,false);return;}
    if(r.scanning&&Date.now()-t0<15000){setTimeout(go,1500);return;}
    msg($('scanMsg'),r.networks.length?'Tap a network to use it.':'No networks found.');
    $('scanList').innerHTML=r.networks.map(n=>`<li class="net" data-ssid="${esc(n.ssid)}"><div class="grow ell">${esc(n.ssid)}${n.secure?'':' <span class="muted">(open)</span>'}</div><span class="muted">${bars(n.rssi)}</span></li>`).join('');
    document.querySelectorAll('#scanList .net').forEach(li=>li.onclick=()=>{$('w-ssid').value=li.dataset.ssid;$('w-pass').focus();});
  };
  go();
}
$('scanBtn').onclick=scan;
$('w-show').onchange=()=>{$('w-pass').type=$('w-show').checked?'text':'password';};
$('wifiGo').onclick=async()=>{
  const ssid=$('w-ssid').value.trim(),pass=$('w-pass').value;
  if(!ssid){msg($('wifiMsg'),'Enter the network name.',false);return;}
  if(pass.length>0&&pass.length<8){msg($('wifiMsg'),'Wi-Fi passwords have at least 8 characters.',false);return;}
  try{await api('/api/wifi/add',{ssid,pass});msg($('wifiMsg'),'Saved. Mail Flag uses it when it is the strongest saved network in range.',true);$('w-pass').value='';loadWifi();}
  catch(e){msg($('wifiMsg'),e.message,false);}
};

// ---------------------------------------------------------------- settings
async function loadSettings(){
  let r;try{r=await api('/api/settings');}catch(e){return;}
  $('s-poll').value=r.pollSec;$('s-down').value=r.servoDown;$('s-up').value=r.servoUp;$('s-bright').value=r.brightness;
  $('s-cid').value=r.msClientId;$('s-tenant').value=['common','consumers','organizations'].includes(r.msTenant)?r.msTenant:'common';
}
$('saveSettings').onclick=async()=>{
  try{await api('/api/settings',{pollSec:$('s-poll').value,servoDown:$('s-down').value,servoUp:$('s-up').value,brightness:$('s-bright').value,msClientId:$('s-cid').value,msTenant:$('s-tenant').value});msg($('setMsg'),'Saved',true);}
  catch(e){msg($('setMsg'),e.message,false);}
};
document.querySelectorAll('[data-servo]').forEach(b=>b.onclick=()=>api('/api/servo',{angle:$(b.dataset.servo).value}).catch(()=>{}));
$('resetBtn').onclick=async()=>{
  if(!confirm('Erase all Wi-Fi networks, accounts and settings? This cannot be undone.'))return;
  try{await api('/api/reset',{});}catch(e){}
  clearInterval(timers.status);
  document.querySelector('main').innerHTML='<div class="card"><h2>Factory reset</h2><p>Mail Flag is restarting. Join its setup hotspot to start again.</p></div>';
};
boot();
</script></body></html>
)rawhtml";
