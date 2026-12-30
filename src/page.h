#pragma once
// Dashboard HTML for the C3 AdBlocker web UI, kept in its own header so the
// Arduino IDE preprocessor doesn't choke on the inlined markup (issue #6).

const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>C3 AdBlock</title><style>
:root{color-scheme:light dark;--bg:#0d1117;--panel:#161b22;--line:#2d333b;--text:#e6edf3;--mut:#8b949e;--ok:#3fb950;--bad:#f85149;--warn:#f0883e}
@media(prefers-color-scheme:light){:root{--bg:#f6f8fa;--panel:#fff;--line:#d8dee4;--text:#1f2328;--mut:#59636e;--ok:#1a7f37;--bad:#cf222e;--warn:#bc4c00}}
*{box-sizing:border-box}
body{font:14px/1.45 system-ui,sans-serif;margin:0;background:var(--bg);color:var(--text)}
.wrap{max-width:960px;margin:auto;padding:0 16px}
header{background:var(--panel);border-bottom:1px solid var(--line);position:sticky;top:0;z-index:1}
h1{margin:0;font-size:17px;padding:14px 0 8px;display:flex;justify-content:space-between;gap:8px}
h1 small{font-weight:400;font-size:12px;color:var(--mut)}
nav{display:flex;gap:4px;overflow-x:auto}
nav a{padding:8px 12px;color:var(--mut);text-decoration:none;border-bottom:2px solid transparent;white-space:nowrap}
nav a.on{color:var(--text);border-color:var(--ok);font-weight:600}
main.wrap{padding-top:16px;padding-bottom:32px}
section{display:none}section.on{display:block}
.panel,.card,.tw{background:var(--panel);border:1px solid var(--line);border-radius:10px}
.panel{padding:14px 16px;margin-bottom:14px}
h2{font-size:15px;margin:22px 0 8px}.panel h2{margin:0 0 4px}
.mut,.panel p{color:var(--mut);font-size:12px;margin:4px 0 10px}
#blockbar{display:flex;align-items:center;flex-wrap:wrap;gap:12px;border-left:4px solid var(--ok)}
#blockbar.paused{border-left-color:var(--warn)}#blockstate{flex:1;font-size:16px}
.cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:10px}
.card{padding:12px 14px}.card .v{font-size:22px;font-weight:650;font-variant-numeric:tabular-nums}.card .l{color:var(--mut);font-size:12px}
.tw{overflow-x:auto;margin-bottom:14px}
table{width:100%;border-collapse:collapse;font-size:13px}
th,td{padding:9px 12px;text-align:left;border-bottom:1px solid var(--line)}
th{color:var(--mut);font-size:11px;text-transform:uppercase;letter-spacing:.04em}tbody tr:last-child td{border-bottom:0}
.b{color:var(--bad)}.a{color:var(--ok)}.tag{border:1px solid var(--bad);color:var(--bad);border-radius:4px;padding:0 5px;font-size:11px}
.end{text-align:right;white-space:nowrap}
button,input,select{font:inherit;color:var(--text);background:var(--bg);border:1px solid var(--line);border-radius:7px;padding:6px 11px}
a{color:var(--ok)}a.btn{display:inline-block;color:var(--text);text-decoration:none;border:1px solid var(--line);border-radius:7px;padding:6px 11px;background:var(--bg)}
button{cursor:pointer}button:hover{border-color:var(--mut)}button:disabled{opacity:.4;cursor:default}
button.go{background:var(--ok);border-color:var(--ok);color:var(--bg);font-weight:600}
button.ban,button.danger{color:var(--bad)}
:focus-visible{outline:2px solid var(--ok);outline-offset:2px}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:8px 0}.row input:not([size]){flex:1;min-width:180px}
.days label{white-space:nowrap}.row.days input:not([size]){min-width:0;flex:none}[hidden]{display:none!important}
.pager{padding:8px 12px;border-top:1px solid var(--line)}.pager:empty{display:none}
#offline{display:none;border-color:var(--bad);color:var(--bad)}
button:disabled{opacity:.5;cursor:default}
</style></head><body>
<header><div class=wrap><h1>🛡️ C3 AdBlock <small id=host></small></h1>
<nav><a href=#overview>Overview</a><a href=#devices>Devices</a><a href=#domains>Domains</a><a href=#rules>Rules</a><a href=#settings>Settings</a></nav></div></header>
<main class=wrap>
<div class=panel id=offline>Cannot reach the board. Retrying&hellip;</div>
<section id=t-overview>
<div class=panel id=blockbar><span id=blockdot style=font-size:20px>🛡️</span><b id=blockstate data-on=1>Blocking active</b>
<select id=pausedur aria-label="Pause length"><option value=30>30s</option><option value=300 selected>5 min</option><option value=1800>30 min</option><option value=0>until I re-enable</option></select>
<button id=pausebtn onclick=togglePause(this)>Pause</button></div>
<div class=cards id=sys></div>
<h2>Recently blocked</h2>
<div class=mut>A site or app broken? Find its domain here and allow it. Cleared on reboot.</div>
<div class=tw><table id=rb><thead><tr><th>Domain</th><th>Device</th><th>Times</th><th>Ago</th><th></th></tr></thead><tbody></tbody></table></div>
</section>
<section id=t-devices>
<div id=devlist><h2>Devices</h2><div class=mut>Open a device to see what it looked up.</div>
<div class=tw><table id=ct><thead><tr><th>Device</th><th>Group</th><th>MAC</th><th>Blocked</th><th>Allowed</th><th></th></tr></thead><tbody></tbody></table></div>
<h2>Groups</h2><div class=mut>Pick a device's group above. Set what a group may do under Rules.</div>
<div class=row><input id=gname maxlength=24 placeholder="Kids" aria-label="New group name"><button class=go onclick=addGroup(this)>Add group</button></div>
<div class=tw><table id=gt><tbody></tbody></table></div></div>
<div id=devone hidden><p><a href=#devices>&larr; All devices</a></p><h2 id=devname></h2>
<div class=mut>Recent domain names only, cleared on reboot. Allow and Block apply to every device; "here" means only this one.</div>
<div class=row><select id=qres aria-label=Result><option value="">Blocked and allowed</option><option value=1>Blocked</option><option value=0>Allowed</option></select></div>
<div class=tw><table id=qt><thead><tr><th>Domain</th><th>Result</th><th>Times</th><th>Ago</th><th></th></tr></thead><tbody></tbody></table></div></div>
</section>
<section id=t-domains>
<h2>Allowed</h2><div class=mut>Never blocked, subdomains included.</div>
<div class=row><input id=adom placeholder="example.com" aria-label="Domain to allow"><button class=go onclick=addAllow(this)>Allow domain</button></div>
<div class=tw><table id=al><tbody></tbody></table></div>
<h2>Blocked by you</h2><div class=mut>Added on top of the blocklist.</div>
<div class=row><input id=dom placeholder="ads.example.com" aria-label="Domain to block"><button class=go onclick=addDom(this)>Block domain</button></div>
<div class=tw><table id=cl><tbody></tbody></table></div>
</section>
<section id=t-rules>
<h2>Add a rule</h2><div class=mut>A ban beats a block, which beats an allow. Rules stay on while blocking is paused.</div>
<div class=row><select id=rwhat aria-label=What><option value=0>Ban all internet</option><option value=1>Block a domain</option><option value=2>Allow a domain</option></select>
<input id=rdom placeholder="video.example.com" aria-label=Domain hidden>for<select id=rtarget aria-label="Group or device"></select></div>
<div class=row><select id=rwhen aria-label=When><option value=always>always</option><option value=3600>for 1 hour</option><option value=86400>for 1 day</option><option value=604800>for 1 week</option><option value=2592000>for 30 days</option><option value=week>weekly hours</option><option value=dates>between dates</option></select>
<span class="row days" id=rweek hidden></span>
<span class=row id=rdates hidden>from<input type=datetime-local id=rfrom aria-label=From>to<input type=datetime-local id=rto aria-label=To></span>
<button class=go onclick=addRule(this)>Add rule</button></div>
<div class=tw><table id=rl><thead><tr><th>Rule</th><th>Who</th><th>When</th><th>Now</th><th></th></tr></thead><tbody></tbody></table></div>
<div class=panel><h2>Clock</h2><p>Weekly hours need your time zone. Board time: <span id=btime>&mdash;</span></p>
<div class=row><select id=tz aria-label="Time zone"></select><button onclick=saveZone(this)>Save time zone</button></div></div>
</section>
<section id=t-settings>
<div class=panel><h2>Upload blocklist</h2><p>Build <code>blocklist.bin</code> with <code>tools/build_blocklist.py</code>. No USB needed.</p>
<form id=upf class=row><input type=file id=blf accept=.bin><button>Upload blocklist</button><span id=upmsg class=mut></span></form></div>
<div class=panel><h2>Automatic blocklist update</h2><p>Downloads a prebuilt <code>blocklist.bin</code> on a schedule. Last: <span id=ustat>&mdash;</span></p>
<div class=row><input id=uurl placeholder="https://host/blocklist.bin" aria-label="Update URL">every <input id=uiv size=3 value=24 aria-label=Hours>h
<button onclick=saveUpd(this)>Save</button><button onclick=fetchNow(this)>Fetch now</button></div></div>
<div class=panel><h2>Upstream DNS</h2><p>Where allowed lookups go. Keep the default if this board is a backup resolver.</p>
<div class=row><input id=dnsip placeholder="9.9.9.9" size=16 aria-label="Upstream DNS address"><button onclick=saveDns(this)>Save</button><span id=dnsmsg class=mut></span></div>
<div class=row><button onclick="presetDns('1.1.1.1',this)">Cloudflare</button><button onclick="presetDns('94.140.14.14',this)">AdGuard</button><button onclick="dnsMode('router',this)">Use router's DNS</button><button onclick="dnsMode('reset',this)">Default (Quad9)</button></div></div>
<div class=panel><h2>Firmware update</h2><p>Upload <code>.pio/build/&lt;env&gt;/firmware.bin</code>. First tap the board's BOOT button once (marked B on XIAO, beside the USB plug; do not hold). Then click Flash firmware within 5 minutes.</p>
<form id=fwf class=row><input type=file id=fwb accept=.bin><button>Flash firmware</button><span id=fwmsg class=mut></span></form></div>
<div class=panel><h2>WiFi</h2><p>Forgets this network and reopens the setup page. The admin password stays.</p>
<button class=danger onclick="if(confirm('Forget saved WiFi and reboot into the setup portal?'))forgetWifi(this)">Forget WiFi</button></div>
</section>
</main><script>
function fmt(n){return n.toLocaleString()}
// Largest whole unit only: 45s, 3m, 2h, 5d, 2w, 1mo.
function ago(s){const u=[[2592000,'mo'],[604800,'w'],[86400,'d'],[3600,'h'],[60,'m']].find(x=>s>=x[0]);
return u?Math.floor(s/u[0])+u[1]:s+'s'}
function esc(s){return String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]))}
// A plain <img>/<form> CSRF can't set a custom header, only same-origin fetch()
// can — so requiring this on every mutating request blocks drive-by CSRF even
// though the server can't otherwise tell a forged request from a real one over
// plain HTTP Basic Auth (browsers auto-replay cached Basic Auth cross-origin).
const CSRF_HDRS={'X-Requested-With':'c3-adblock'}
// Runs work with its controls disabled, so nothing can be started twice.
async function busy(els,work){els.forEach(e=>e.disabled=true);try{await work()}finally{els.forEach(e=>e.disabled=false)}}
// Every change goes through here. Tables redraw while a request runs, which would
// re-enable their buttons, so a URL still in flight is also refused.
const inFlight=new Set();
async function act(url,b){if(inFlight.has(url))return;inFlight.add(url);
await busy([b],async()=>{try{let r=await fetch(url,{headers:CSRF_HDRS});if(!r.ok)alert('✗ '+await r.text());await load()}finally{inFlight.delete(url)}})}
function togglePause(b){act(blockstate.dataset.on=='1'?'/pause?s='+pausedur.value:'/resume',b)}
const PER_PAGE=10,pages={};
// Renders one page of rows; a Prev/Next bar appears only when there is more than one.
function show(t,rows,empty){if(t.contains(document.activeElement)&&document.activeElement.tagName==='SELECT')return;
let last=Math.max(0,Math.ceil(rows.length/PER_PAGE)-1),p=pages[t.id]=Math.min(pages[t.id]||0,last);
t.tBodies[0].innerHTML=rows.slice(p*PER_PAGE,(p+1)*PER_PAGE).join('')||`<tr><td class=mut>${empty}</td></tr>`;
let bar=document.getElementById(t.id+'pg');if(!bar){bar=document.createElement('div');bar.id=t.id+'pg';bar.className='pager';t.after(bar);
bar.onclick=e=>{let d=+e.target.dataset.d;if(d){pages[t.id]+=d;load()}}}
let html=last?`<button data-d=-1 ${p?'':'disabled'}>Prev</button> <span class=mut>${p+1} / ${last+1} (${rows.length})</span> <button data-d=1 ${p<last?'':'disabled'}>Next</button>`:'';
if(bar.dataset.html!==html){bar.dataset.html=html;bar.innerHTML=html}}
async function load(){let s=await(await fetch('/stats.json')).json();
host.textContent=s.ip;
let on=s.blocking!==false;blockstate.dataset.on=on?'1':'0';
blockdot.textContent=on?'🛡️':'⏸️';blockbar.classList.toggle('paused',!on);
blockstate.textContent=on?'Blocking active':(s.resumeIn>0?'Paused — resumes in '+s.resumeIn+'s':'Paused');
pausebtn.textContent=on?'Pause':'Resume';pausedur.style.display=on?'':'none';
sys.innerHTML=[['Total blocked',fmt(s.blocked),'b'],['Total allowed',fmt(s.allowed),'a'],['Share blocked',(100*s.blocked/(s.blocked+s.allowed||1)).toFixed(1)+' %',''],['Blocklist domains',fmt(s.domains),''],
['Devices',s.clients.length,''],['WiFi',s.rssi+' dBm',''],['Temp',s.temp+' °C',''],['Free RAM',Math.round(s.heap/1024)+' KB',''],['Uptime',s.uptime,''],['Started',new Date(Date.now()-s.up*1000).toLocaleString([],{month:'short',day:'numeric',hour:'numeric',minute:'2-digit'}),'']]
.map(c=>`<div class=card><div class="v ${c[2]}">${c[1]}</div><div class=l>${c[0]}</div></div>`).join('');
groups=s.groups;rules=s.rules;devices=s.clients;
const gopts=g=>'<option value=0>No group</option>'+groups.map(x=>`<option value=${x.id}${x.id===g?' selected':''}>${esc(x.name)}</option>`).join('');
show(ct,s.clients.sort((a,b)=>(b.blocked+b.allowed)-(a.blocked+a.allowed)).map(c=>
`<tr><td>${c.name?esc(c.name)+'<br><span class=mut>'+c.ip+'</span>':c.ip}${c.banned?' <span class=tag>BANNED</span>':c.ruled?' <span class=tag>BLOCKED BY RULE</span>':''}</td><td><select class=grp data-mac="${c.mac}" aria-label=Group>${gopts(c.group)}</select></td><td>${c.mac}</td>
<td class=b>${fmt(c.blocked)}</td><td class=a>${fmt(c.allowed)}</td>
<td class=end><a class=btn href="#devices/${c.ip}">Activity</a> <button class=ban data-ip="${c.ip}">${c.banned?'Unban':'Ban'}</button> <button class=nm data-mac="${c.mac}" data-name="${esc(c.name)}">Name</button></td></tr>`),'no devices yet');
let who=Object.fromEntries(s.clients.map(c=>[c.ip,c.name||c.ip]));
show(gt,groups.map(g=>`<tr><td>${esc(g.name)}</td><td class=mut>${devices.filter(c=>c.group===g.id).length} seen</td><td class=end><button class=gdel data-id=${g.id} data-name="${esc(g.name)}">remove</button></td></tr>`),'no groups yet');
show(rl,rules.map(r=>`<tr><td>${esc(ruleName(r))}</td><td>${esc(targetName(r))}</td><td>${esc(whenText(r))}</td><td class=${r.on?'b':'mut'}>${r.on?'on':r.until&&r.until*1000<Date.now()?'ended':'waiting'}</td><td class=end><button data-u="/rule?del=${r.id}">remove</button></td></tr>`),'no rules yet');
let targets=groups.map(g=>`<option value="g=${g.id}">Group: ${esc(g.name)}</option>`).join('')+devices.filter(c=>c.mac!=='00:00:00:00:00:00').map(c=>`<option value="mac=${c.mac}">${esc(c.name||c.ip)}</option>`).join('');
if(document.activeElement!==rtarget&&rtarget.dataset.html!==targets){let keep=rtarget.value;rtarget.dataset.html=targets;rtarget.innerHTML=targets;if(keep)rtarget.value=keep}
if(s.clockSet===false)fetch('/time?t='+Math.floor(Date.now()/1000),{headers:CSRF_HDRS});
btime.textContent=s.clock||(s.clockSet?'choose a time zone below':'not known yet');
if(document.activeElement!==tz&&!tz.dataset.picked)tz.value=s.tz||browserZone();
show(rb,s.recent.sort((a,b)=>a.ago-b.ago).map(r=>`<tr><td>${esc(r.d)}</td><td>${esc(who[r.ip]||r.ip)}</td><td>${r.n}</td><td>${ago(r.ago)}</td><td class=end><button class=alw data-d="${esc(r.d)}">Allow</button></td></tr>`),'nothing blocked yet');
show(al,s.allow.map(d=>`<tr><td>${esc(d)}</td><td class=end><button class=unal data-d="${esc(d)}">remove</button></td></tr>`),'none yet');
show(cl,s.custom.map(d=>`<tr><td>${esc(d)}</td><td class=end><button class=rmbtn data-d="${esc(d)}">remove</button></td></tr>`),'none yet');
if(picked())await activity(who,picked());
if(document.activeElement!=uurl)uurl.value=s.upurl||'';
if(document.activeElement!=uiv)uiv.value=s.upiv||24;
if(document.activeElement!=dnsip)dnsip.value=s.dns||'';
dnsmsg.textContent=s.dnsSource||'';
ustat.textContent=s.upstat||'—';}
// "#devices/192.168.4.20" opens one device; anything else after the slash is ignored.
function picked(){return(location.hash.match(/^#devices\/([0-9.]+)$/)||[])[1]}
async function activity(who,ip){let q=await(await fetch('/queries.json')).json();
const dev=devices.find(c=>c.ip===ip)||{};
devname.textContent=who[ip]&&who[ip]!==ip?who[ip]+' ('+ip+')':ip;
show(qt,q.filter(e=>e.ip===ip&&(qres.value===''||e.b==qres.value)).sort((a,b)=>a.ago-b.ago).map(e=>
`<tr><td>${esc(e.d)}</td><td class=${e.b?'b':'a'}>${e.b?'Blocked':'Allowed'}</td><td>${e.n}</td><td>${ago(e.ago)}</td><td class=end>${actions(e,dev)}</td></tr>`),'no recent lookups');}
let groups=[],rules=[],devices=[];
const covers=(rule,d)=>d===rule||d.endsWith('.'+rule);
const who2=(g,mac)=>g?'&g='+g:'&mac='+mac;
function ruleUrl(a,d,g,mac){return'/rule?a='+a+'&d='+encodeURIComponent(d)+who2(g,mac)}
function ruleName(r){return r.a===0?'Ban all internet':(r.a===1?'Block ':'Allow ')+r.d}
const DAYS=['Sun','Mon','Tue','Wed','Thu','Fri','Sat'];
const clockText=m=>String(m/60|0).padStart(2,'0')+':'+String(m%60).padStart(2,'0');
const dateText=t=>new Date(t*1000).toLocaleString([],{month:'short',day:'numeric',hour:'numeric',minute:'2-digit'});
function whenText(r){let p=[];
if(r.days)p.push(DAYS.filter((_,i)=>r.days>>i&1).join(' ')+(r.start===r.end?', all day':', '+clockText(r.start)+'–'+clockText(r.end)));
if(r.from)p.push('from '+dateText(r.from));if(r.until)p.push('until '+dateText(r.until));
return p.join(', ')||'always'}
function targetName(r){if(r.g)return'Group: '+((groups.find(g=>g.id===r.g)||{}).name||r.g);
let c=devices.find(c=>c.mac===r.mac);return c?c.name||c.ip:r.mac}
function button(url,label){return`<button data-u="${esc(url)}">${label}</button>`}
// A lookup stopped by a rule offers to lift that rule; "Allow" would not override it.
function actions(e,dev){const mine=rules.filter(r=>r.on&&(r.g?r.g===dev.group:r.mac===dev.mac));
if(e.b&&mine.some(r=>r.a===0))return'<a class=btn href=#rules>Banned by a rule</a>';
const hit=mine.find(r=>r.a===1&&covers(r.d,e.d));
if(hit)return button('/rule?del='+hit.id,hit.g?'Unblock for group':'Unblock here');
let html=button((e.b?'/allow':'/addblock')+'?d='+encodeURIComponent(e.d),e.b?'Allow':'Block');
if(!e.b&&dev.mac){html+=' '+button(ruleUrl(1,e.d,0,dev.mac),'Block here');
if(dev.group)html+=' '+button(ruleUrl(1,e.d,dev.group),'Block for group')}
return html}
qres.onchange=()=>{pages.qt=0;load()};
document.addEventListener('click',e=>{let u=e.target.dataset.u;if(u)act(u,e.target)});
function addGroup(b){let n=gname.value.trim();if(n){act('/group?name='+encodeURIComponent(n),b);gname.value=''}}
// The time zones offered, as the board's C library spells them.
const ZONES=[['US Eastern','EST5EDT,M3.2.0,M11.1.0','America/New_York'],['US Central','CST6CDT,M3.2.0,M11.1.0','America/Chicago'],
['US Mountain','MST7MDT,M3.2.0,M11.1.0','America/Denver'],['US Arizona','MST7','America/Phoenix'],['US Pacific','PST8PDT,M3.2.0,M11.1.0','America/Los_Angeles'],
['Alaska','AKST9AKDT,M3.2.0,M11.1.0','America/Anchorage'],['Hawaii','HST10','Pacific/Honolulu'],['Atlantic','AST4ADT,M3.2.0,M11.1.0','America/Halifax'],
['Mexico City','CST6','America/Mexico_City'],['Bogota, Lima','<-05>5','America/Bogota'],['Sao Paulo, Buenos Aires','<-03>3','America/Sao_Paulo'],
['UTC','UTC0','UTC'],['UK, Ireland','GMT0BST,M3.5.0/1,M10.5.0','Europe/London'],['Central Europe','CET-1CEST,M3.5.0,M10.5.0/3','Europe/Paris'],
['Eastern Europe','EET-2EEST,M3.5.0/3,M10.5.0/4','Europe/Athens'],['India','IST-5:30','Asia/Kolkata'],['China','CST-8','Asia/Shanghai'],
['Japan','JST-9','Asia/Tokyo'],['Sydney','AEST-10AEDT,M10.1.0,M4.1.0/3','Australia/Sydney']];
tz.innerHTML=ZONES.map(z=>`<option value="${esc(z[1])}">${z[0]}</option>`).join('');
function browserZone(){let n=Intl.DateTimeFormat().resolvedOptions().timeZone;return(ZONES.find(z=>z[2]===n)||ZONES[11])[1]}
tz.onchange=()=>tz.dataset.picked=1;
function saveZone(b){delete tz.dataset.picked;act('/timezone?tz='+encodeURIComponent(tz.value),b)}
rweek.innerHTML=DAYS.map((d,i)=>`<label><input type=checkbox value=${i} ${i>0&&i<6?'checked':''}>${d}</label>`).join('')+'<input type=time id=rstart value="08:00" aria-label="Start time">to<input type=time id=rend value="18:00" aria-label="End time">';
rwhat.onchange=()=>rdom.hidden=rwhat.value==='0';
rwhen.onchange=()=>{rweek.hidden=rwhen.value!=='week';rdates.hidden=rwhen.value!=='dates'};
const minutes=v=>{let[h,m]=v.split(':');return h*60+ +m};
const epoch=v=>v?Math.floor(new Date(v).getTime()/1000):0;
// The "when" part of the request, or null if the form is incomplete.
function whenQuery(){let w=rwhen.value;
if(w==='always')return'';
if(w==='week'){let days=[...rweek.querySelectorAll(':checked')].reduce((n,c)=>n|1<<c.value,0);
return days&&rstart.value&&rend.value?`&days=${days}&start=${minutes(rstart.value)}&end=${minutes(rend.value)}`:null}
if(w==='dates')return rfrom.value||rto.value?`&from=${epoch(rfrom.value)}&until=${epoch(rto.value)}`:null;
return'&until='+(Math.floor(Date.now()/1000)+ +w)}
function addRule(b){let d=rwhat.value==='0'?'':rdom.value.trim(),when=whenQuery();
if(!rtarget.value)return alert('No device or group yet.');
if(rwhat.value!=='0'&&!d)return alert('Enter a domain.');
if(when===null)return alert('Pick the days and times, or a date.');
act('/rule?a='+rwhat.value+'&d='+encodeURIComponent(d)+'&'+rtarget.value+when,b);rdom.value=''}
ct.addEventListener('change',e=>{if(e.target.classList.contains('grp')){e.target.blur();act('/assign?mac='+e.target.dataset.mac+'&g='+e.target.value,e.target)}});
gt.addEventListener('click',e=>{if(e.target.classList.contains('gdel')&&confirm('Remove group "'+e.target.dataset.name+'" and its rules?'))act('/group?del='+e.target.dataset.id,e.target)});
function addDom(b){let d=dom.value.trim();if(d){act('/addblock?d='+encodeURIComponent(d),b);dom.value=''}}
ct.addEventListener('click',e=>{if(e.target.classList.contains('ban'))act('/ban?ip='+e.target.dataset.ip,e.target)});
cl.addEventListener('click',e=>{if(e.target.classList.contains('rmbtn'))act('/unblock?d='+encodeURIComponent(e.target.dataset.d),e.target)});
function addAllow(b){let d=adom.value.trim();if(d){act('/allow?d='+encodeURIComponent(d),b);adom.value=''}}
rb.addEventListener('click',e=>{if(e.target.classList.contains('alw'))act('/allow?d='+encodeURIComponent(e.target.dataset.d),e.target)});
al.addEventListener('click',e=>{if(e.target.classList.contains('unal'))act('/unallow?d='+encodeURIComponent(e.target.dataset.d),e.target)});
ct.addEventListener('click',e=>{if(!e.target.classList.contains('nm'))return;let n=prompt('Device name (empty to remove)',e.target.dataset.name);if(n!==null)act('/name?mac='+encodeURIComponent(e.target.dataset.mac)+'&n='+encodeURIComponent(n),e.target)});
function saveUpd(b){act('/setupdate?u='+encodeURIComponent(uurl.value.trim())+'&h='+(parseInt(uiv.value)||24),b)}
function fetchNow(b){ustat.textContent='fetching...';act('/fetchnow',b)}
function forgetWifi(b){b.disabled=true;fetch('/forgetwifi',{headers:CSRF_HDRS}).then(r=>r.text()).then(t=>alert(t),()=>b.disabled=false)}
function saveDns(b){let v=dnsip.value.trim();if(v)act('/setdns?ip='+encodeURIComponent(v),b)}
function presetDns(ip,b){dnsip.value=ip;saveDns(b)}
function dnsMode(m,b){act('/setdns?'+m+'=1',b)}
fwf.onsubmit=async e=>{e.preventDefault();let f=fwb.files[0];if(!f)return;fwmsg.textContent='flashing '+(f.size/1048576).toFixed(2)+' MB...';
let fd=new FormData();fd.append('f',f);
await busy([...fwf.querySelectorAll('input,button')],async()=>{
try{let r=await fetch('/update',{method:'POST',headers:CSRF_HDRS,body:fd});
if(r.ok)await rebooted();else fwmsg.textContent='✗ '+await r.text();}
catch(_){await rebooted();}})};
// Waits for the board to return; a fresh uptime proves it really restarted.
async function rebooted(){const nap=ms=>new Promise(r=>setTimeout(r,ms));
fwmsg.textContent='✓ rebooting, about 15s...';await nap(8000);
for(let i=0;i<20;i++){try{let s=await(await fetch('/stats.json',{signal:AbortSignal.timeout(3000)})).json();
fwmsg.textContent=s.up<60?'✓ update installed, board is back':'✗ board did not restart; not installed';fwf.reset();return}catch(_){await nap(2000)}}
fwmsg.textContent='✗ board not back; check power, then reload';}
upf.onsubmit=async e=>{e.preventDefault();let f=blf.files[0];if(!f)return;
upmsg.textContent='uploading '+(f.size/1048576).toFixed(2)+' MB...';
let fd=new FormData();fd.append('f',f);
await busy([...upf.querySelectorAll('input,button')],async()=>{
try{let r=await fetch('/upload',{method:'POST',headers:CSRF_HDRS,body:fd});upmsg.textContent=r.ok?'✓ updated':'✗ '+await r.text();}
catch(_){upmsg.textContent='✗ upload failed';}});
blf.value='';setTimeout(load,600);};
// One tab per URL hash, so a reload stays where you were.
function tab(){let want=location.hash.slice(1).split('/')[0],links=[...document.querySelectorAll('nav a')];
if(!links.some(a=>a.hash==='#'+want))want='overview';
links.forEach(a=>a.classList.toggle('on',a.hash==='#'+want));
document.querySelectorAll('section').forEach(e=>e.classList.toggle('on',e.id==='t-'+want));
devlist.hidden=!!picked();devone.hidden=!picked();pages.qt=0;qt.tBodies[0].innerHTML='';devname.textContent='';}
addEventListener('hashchange',()=>{tab();poll()});tab();
function poll(){load().then(()=>offline.style.display='none',()=>offline.style.display='block')}
poll();setInterval(poll,3000);
</script></body></html>)HTML";
