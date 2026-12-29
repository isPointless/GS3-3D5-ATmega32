// web_page.h - the one web page. Plain HTML, CSS and JavaScript, no outside files,
// so it works without internet.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pgmspace.h>

static const char WEB_PAGE[] PROGMEM = R"PAGE(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>GS3</title>
<style>
:root{--bg:#f4f2ef;--card:#fff;--ink:#222;--dim:#777;--line:#e3dfd9;--accent:#8a4b2a;--ok:#2e7d32;--bad:#c62828}
@media (prefers-color-scheme:dark){:root{--bg:#1b1a19;--card:#262422;--ink:#eee;--dim:#999;--line:#3a3734;--accent:#d08a5c}}
*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--ink)}
header{display:flex;justify-content:space-between;align-items:center;padding:14px 18px}
h1{font-size:20px;margin:0}h2{font-size:15px;margin:0 0 10px;color:var(--accent)}
main{max-width:760px;margin:0 auto;padding:0 12px 40px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px;margin:12px 0}
.row{display:flex;justify-content:space-between;gap:12px;padding:5px 0;border-bottom:1px solid var(--line)}
.row:last-child{border-bottom:0}.row span:first-child{color:var(--dim)}
.big{font-size:26px;font-weight:600}.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
button{font:inherit;padding:8px 14px;border-radius:8px;border:1px solid var(--line);background:var(--card);color:var(--ink);cursor:pointer}
button.main{background:var(--accent);border-color:var(--accent);color:#fff}button:disabled{opacity:.4;cursor:default}
.buttons{display:flex;gap:8px;flex-wrap:wrap;margin-top:10px}
.pill{font-size:12px;padding:2px 8px;border-radius:99px;background:var(--line)}
.ok{color:var(--ok)}.bad{color:var(--bad)}.dim{color:var(--dim)}
input,select{font:inherit;padding:5px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--ink);width:110px}
input[type=checkbox]{width:auto}
table{width:100%;border-collapse:collapse}td{padding:5px 0;border-bottom:1px solid var(--line);vertical-align:middle}
td.v{text-align:right;white-space:nowrap}td.m{width:150px;font-size:12px;padding-left:8px}
h3{font-size:13px;margin:14px 0 4px;color:var(--dim);font-weight:600}
#msg{position:fixed;bottom:14px;left:50%;transform:translateX(-50%);background:var(--ink);color:var(--bg);padding:8px 14px;border-radius:8px;display:none}
</style></head><body>
<header><h1>GS3</h1><span id="link" class="pill">…</span></header>
<main>
<div class="card"><h2>Machine</h2>
 <div class="grid">
  <div><div class="dim">Coffee boiler</div><div class="big" id="coffee">–</div><div class="dim" id="coffee_x"></div></div>
  <div><div class="dim">Steam boiler</div><div class="big" id="steam">–</div><div class="dim" id="steam_x"></div></div>
 </div>
 <div class="row"><span>State</span><span id="state">–</span></div>
 <div class="row"><span>Shot</span><span id="shot">–</span></div>
 <div class="row"><span>Alarms</span><span id="alarms">–</span></div>
 <div class="row"><span>Machine clock</span><span id="mclock">–</span></div>
 <div class="buttons">
  <button class="main" id="on" onclick="power(1)">Switch on</button>
  <button id="off" onclick="power(0)">Switch off</button>
  <button id="stop" onclick="post('/api/stop')">Stop drink</button>
 </div>
</div>

<div class="card"><h2>Scale</h2>
 <div class="row"><span>Scale</span><span id="scale">–</span></div>
 <div class="row"><span>Weight</span><span id="grams">–</span></div>
 <div class="row"><span>Saved scale</span><span id="saved">–</span></div>
 <div class="dim">The scale connects by itself when the machine is on and its scale is switched on
  (FN + 4), and is released when the machine is off. With a saved scale only that one connects.</div>
 <div class="buttons"><button id="save" onclick="post('/api/scale/save')">Save this scale</button>
  <button id="forget" onclick="post('/api/scale/forget')">Connect to any scale</button></div>
</div>

<div class="card"><h2>Settings</h2>
 <div id="settings" class="dim">Loading…</div>
 <div class="buttons"><button onclick="loadSettings()">Read again</button></div>
</div>

<div class="card"><h2>Time</h2>
 <div class="row"><span>Internet time</span><span id="now">–</span></div>
 <div class="row"><span>Sent to the machine</span><span id="sent">–</span></div>
 <div class="row"><span>Time zone</span><span><select id="zone"></select></span></div>
 <div class="buttons"><button onclick="saveZone()">Save time zone</button><button onclick="post('/api/time/send')">Send time now</button></div>
</div>

<div class="card"><h2>Counters</h2><div id="counters" class="dim">–</div>
 <div class="buttons"><button onclick="loadCounters()">Read</button></div></div>

<div class="card"><h2>Events</h2><div id="events" class="dim">–</div></div>
<div class="dim" id="module" style="text-align:center"></div>
</main><div id="msg"></div>
<script>
const $=id=>document.getElementById(id);
let st=null, F=false, values={};
const STATES={1:'starting',2:'probe test',3:'factory reset done',4:'standby',5:'on, filling',6:'on'};
const PHASES={7:'pre-brewing',8:'pouring',9:'pouring',10:'cleaning',11:'cleaning'};
const ALARMS=[[0x0001,'no flow'],[0x0018,'coffee probe'],[0x0060,'steam probe'],[0x0080,'tank empty'],
 [0x0100,'fill time-out'],[0x0200,'settings damaged'],[0x0400,'change filter'],[0x0800,'service due'],
 [0x1000,'clock not running'],[0x2000,'level probe (drain)']];
const ENDS={1:'volume',2:'weight',3:'key',4:'stopped here',5:'120 s limit',6:'machine off',7:'during pre-brewing',
 8:'volume backup: the weight was not reached',9:'fill time-out'};
const REASONS={1:'the machine is starting',3:'a menu is open on the machine',4:'a drink is running',5:'the boiler is being drained',
 6:'not allowed from here',7:'too many changes: wait a few minutes',8:'the text was just removed'};
const DAYS=['none','Mon','Tue','Wed','Thu','Fri','Sat','Sun'];
const CAUSES=['',' (schedule)',' (from here)',' (at power-up)'];
const ZONES=[['UTC0','UTC'],['GMT0BST,M3.5.0/1,M10.5.0','London, Lisbon'],['CET-1CEST,M3.5.0,M10.5.0/3','Amsterdam, Berlin, Paris, Rome, Madrid'],
 ['EET-2EEST,M3.5.0/3,M10.5.0/4','Athens, Helsinki'],['MSK-3','Moscow'],['EST5EDT,M3.2.0,M11.1.0','New York'],
 ['CST6CDT,M3.2.0,M11.1.0','Chicago'],['MST7MDT,M3.2.0,M11.1.0','Denver'],['PST8PDT,M3.2.0,M11.1.0','Los Angeles'],
 ['AEST-10AEDT,M10.1.0,M4.1.0/3','Sydney'],['JST-9','Tokyo']];
const deg=()=>F?'°F':'°C', t1=v=>(v/10).toFixed(1);

/* id, group, label, kind, extra. Kinds: temp, s10 (0.1 s), int, bool, grams, hour, min, day, choice, x10, x100, offset */
const SETTINGS=[
 [1,'Temperatures','Coffee','temp'],[2,'Temperatures','Steam','temp'],
 [3,'Pre-brewing','Pre-brewing','bool'],
 [4,'Pre-brewing','On, key 1','s10'],[5,'Pre-brewing','On, key 2','s10'],[6,'Pre-brewing','On, key 3','s10'],[7,'Pre-brewing','On, key 4','s10'],
 [8,'Pre-brewing','Pause, key 1','s10'],[9,'Pre-brewing','Pause, key 2','s10'],[10,'Pre-brewing','Pause, key 3','s10'],[11,'Pre-brewing','Pause, key 4','s10'],
 [12,'Taught','Key 1, volume','int','pulses'],[33,'Taught','Key 1, weight','grams'],
 [13,'Taught','Key 2, volume','int','pulses'],[34,'Taught','Key 2, weight','grams'],
 [14,'Taught','Key 3, volume','int','pulses'],[35,'Taught','Key 3, weight','grams'],
 [15,'Taught','Key 4, volume','int','pulses'],[36,'Taught','Key 4, weight','grams'],
 [16,'Taught','FN, at most','int','pulses'],[17,'Taught','Hot water','int','s'],
 [39,'Scale','Scale switched on (FN + 4)','bool'],[38,'Scale','Weight shot stops anyway at','int','% of the volume'],
 [27,'Automatic on and off','On, hour','hour'],[28,'Automatic on and off','On, minute','min'],
 [29,'Automatic on and off','Off, hour','hour'],[30,'Automatic on and off','Off, minute','min'],[31,'Automatic on and off','Day off','day'],
 [26,'Display','Shot timer','bool'],[32,'Display','12 h clock','bool'],
 [18,'Technician (read only)','Coffee kP','x10'],[19,'Technician (read only)','Coffee kI','x100'],[20,'Technician (read only)','Coffee kD','x10'],
 [21,'Technician (read only)','Steam kP','x10'],[22,'Technician (read only)','Steam kI','x100'],[23,'Technician (read only)','Steam kD','x10'],
 [24,'Technician (read only)','PID range','temp'],[25,'Technician (read only)','Coffee display offset','offset'],
 [40,'Technician (read only)','Unit','choice',['°C','°F']],[41,'Technician (read only)','Heating','choice',['FULL','HALF']],
 [42,'Technician (read only)','Tank','choice',['not present','present']],[43,'Technician (read only)','Hot water with pump','choice',['no','yes']],
 [44,'Technician (read only)','Probe sensitivity','choice',['LOW','MID','HIGH']],[45,'Technician (read only)','Service every','x100s','shots, 0 = never'],
 [46,'Technician (read only)','Filter every','int','litres, 0 = never'],[47,'Technician (read only)','Language','choice',['Italiano','Français','English']]];
const readOnly=id=>(id>=18&&id<=25)||id>=40;

function show(raw,k,x){            // stored value -> what you read
 switch(k){case 'temp':return t1(raw)+' '+deg();case 's10':return t1(raw)+' s';case 'bool':return raw?'on':'off';
 case 'grams':return raw?t1(raw)+' g':'none (stops at volume)';case 'hour':return raw>23?'not used':raw;case 'min':return raw>59?'–':raw;
 case 'day':return DAYS[raw]||raw;case 'choice':return x[raw]??raw;case 'x10':return t1(raw);case 'x100':return (raw/100).toFixed(2);
 case 'x100s':return raw*100;case 'offset':{const z=F?180:100;return ((raw-z)/10).toFixed(1)+' '+deg()}default:return raw}}
function input(id,raw,k,x){          // an editor for it
 if(k==='bool')return `<input type=checkbox id=s${id} ${raw?'checked':''}>`;
 if(k==='day')return `<select id=s${id}>${DAYS.map((d,i)=>`<option value=${i} ${i==raw?'selected':''}>${d}</option>`).join('')}</select>`;
 let v=raw,step=1;
 if(k==='temp'||k==='s10'||k==='grams'){v=(raw/10).toFixed(1);step=0.1}
 if(k==='hour'&&raw>23)v='';if(k==='min'&&raw>59)v='';
 return `<input type=number id=s${id} value="${v}" step=${step} min=0>`}
function readInput(id,k){            // editor -> stored value
 const e=$('s'+id);if(k==='bool')return e.checked?1:0;if(k==='day')return +e.value;
 if(e.value===''&&k==='hour')return 24;
 const n=parseFloat(e.value);if(isNaN(n))return null;
 return (k==='temp'||k==='s10'||k==='grams')?Math.round(n*10):Math.round(n)}

function renderSettings(){
 let h='',group='';
 for(const [id,g,label,k,x] of SETTINGS){
  if(!(id in values))continue;
  if(g!==group){h+=(group?'</table>':'')+`<h3>${g}</h3><table>`;group=g}
  const raw=values[id];
  h+=readOnly(id)?`<tr><td>${label}</td><td class=v>${show(raw,k,x)}</td><td class=m></td></tr>`
   :`<tr><td>${label}</td><td class=v>${input(id,raw,k,x)} <span class=dim>${typeof x==='string'?x:(k==='temp'?deg():k==='s10'?'s':k==='grams'?'g':'')}</span></td>`+
    `<td class=m><button onclick="saveSetting(${id},'${k}')">Save</button> <span id=r${id}></span></td></tr>`}
 $('settings').innerHTML=h?h+'</table>':'The machine did not answer.'}

async function loadSettings(){
 try{const r=await (await fetch('/api/settings')).json();F=r.fahrenheit;values=r.values;renderSettings()}catch(e){$('settings').textContent='No answer.'}}

function answer(r){
 if(r.result===-1)return ['No answer from the machine',false];
 if(r.result===0)return ['Done',true];if(r.result===6)return ['Done, changed to fit',true];
 if(r.result===2)return ['Out of range',false];
 return [(r.result===5?'Busy: ':'Refused: ')+(REASONS[r.reason]||('reason '+r.reason)),false]}

async function post(url,body){
 const r=await fetch(url,{method:'POST',headers:{'X-GS3':'1','Content-Type':'application/x-www-form-urlencoded'},body:body||''});
 if(!r.ok){toast('Refused: '+await r.text());return null}
 const j=await r.json();
 if('result' in j)toast(answer(j)[0]);else toast(j.ok?'Done':'Not possible now');
 poll();return j}
async function power(on){
 if(on&&!confirm('Switch the machine on? It heats up, also with nobody there.'))return;
 post('/api/power','on='+on)}
async function saveSetting(id,k){
 const v=readInput(id,k);if(v===null){toast('Not a number');return}
 const j=await post('/api/set',`id=${id}&value=${v}`);if(!j)return;
 const [text,ok]=answer(j);$('r'+id).textContent=ok?'✓':'✕';$('r'+id).className=ok?'ok':'bad';$('r'+id).title=text;
 if(ok)values[id]=v}
function saveZone(){post('/api/time/zone','zone='+encodeURIComponent($('zone').value))}

async function loadCounters(){
 try{const c=await (await fetch('/api/counters')).json();if(!c.ok){$('counters').textContent='No answer.';return}
  $('counters').innerHTML=[['Coffees',c.total],['Key 1',c.per_key[0]],['Key 2',c.per_key[1]],['Key 3',c.per_key[2]],['Key 4',c.per_key[3]],
   ['FN',c.per_key[4]],['Hot water',c.hot_water],['Since service',c.since_service],['Litres since filter change',c.filter_litres]]
   .map(([a,b])=>`<div class=row><span>${a}</span><span>${b}</span></div>`).join('')}catch(e){}}

const EVENTS={1:e=>'key '+e.arg,2:e=>'shot, key '+e.arg+(e.value?', stops at '+t1(e.value2)+' g':''),
 3:e=>'shot ended: '+(ENDS[e.arg]||e.arg)+' ('+e.value+' pulses'+(e.value2?', '+t1(e.value2)+' g':'')+')',4:e=>'scale lost during the shot',
 5:e=>'NO SCALE question, key '+e.arg,6:e=>e.value?'question: continued on volume':'question: cancelled',7:e=>'hot water',8:e=>'hot water ended',
 9:e=>'switched on'+(CAUSES[e.arg]||''),10:e=>'switched off'+(CAUSES[e.arg]||''),
 11:e=>'alarm on: bit '+e.arg,12:e=>'alarm off: bit '+e.arg,13:e=>'setting '+e.arg+' changed on the machine',14:e=>'drain: step '+e.arg,15:e=>'text removed'};

function render(d){
 const m=d.machine,s=m.status;st=s;
 $('link').textContent=m.present?'connected'+(m.firmware?' · firmware '+m.firmware:''):'no machine';
 $('link').className='pill '+(m.present?'ok':'bad');
 if(s){F=!!(s.flags&4);
  const box=(on,pid)=>on?'heating '+pid+' %':'';
  $('coffee').textContent=t1(s.coffee)+' '+deg();$('coffee_x').textContent='set '+t1(s.coffee_set)+' '+deg()+'  '+box(s.outputs&1,s.coffee_pid);
  $('steam').textContent=t1(s.steam)+' '+deg();$('steam_x').textContent='set '+t1(s.steam_set)+' '+deg()+'  '+box(s.outputs&2,s.steam_pid);
  let state=STATES[s.state]||s.state;if(PHASES[s.phase])state+=', '+PHASES[s.phase];if(s.activity&1)state+=', hot water';
  if(s.warmup_left)state+=`, ready in ${Math.floor(s.warmup_left/60)}:${String(s.warmup_left%60).padStart(2,'0')}`;
  $('state').textContent=state;
  const running=s.phase>=7&&s.phase<=11;
  $('shot').textContent=(running?'running: ':'last: ')+s.shot_seconds+' s, '+s.shot_pulses+' pulses'+
   (s.cup||s.target?', '+t1(s.cup)+' g'+(s.target?' of '+t1(s.target)+' g':''):'')+(running||!s.last_end?'':' · '+(ENDS[s.last_end]||''));
  const a=ALARMS.filter(([b])=>s.alarms&b).map(([,n])=>n);$('alarms').textContent=a.length?a.join(', '):'none';$('alarms').className=a.length?'bad':'';
  $('mclock').textContent=s.flags&8?`${String(s.hour).padStart(2,'0')}:${String(s.minute).padStart(2,'0')} ${DAYS[s.weekday]||''}`:'not running';
  $('on').disabled=s.state>=5;$('off').disabled=s.state<5;$('stop').disabled=!running&&!(s.activity&1)}
 const c=d.scale;
 $('scale').textContent=c.connected?`${c.name} (${c.type})${c.battery>=0?', battery '+c.battery+' %':''}`:c.connecting?'connecting…':'not connected';
 $('grams').textContent=c.connected?c.grams.toFixed(1)+' g':'–';
 $('saved').textContent=c.saved_mac?`${c.saved_name} (${c.saved_mac})`:'none: any scale';
 $('save').disabled=!c.connected;$('forget').disabled=!c.saved_mac;
 $('now').textContent=d.time.known?d.time.now:'not yet';
 $('sent').textContent=d.time.sent_ago?Math.round(d.time.sent_ago/60)+' min ago':'not yet';
 if(!$('zone').options.length){const known=ZONES.some(([z])=>z===d.time.zone);
  $('zone').innerHTML=(known?'':`<option value="${d.time.zone}">${d.time.zone}</option>`)+ZONES.map(([z,n])=>`<option value="${z}">${n}</option>`).join('');
  $('zone').value=d.time.zone}
 $('events').innerHTML=d.events.length?d.events.map(e=>`<div class=row><span>${e.ago<60?e.ago+' s':Math.round(e.ago/60)+' min'} ago</span><span>${(EVENTS[e.code]||(()=>'event '+e.code))(e)}</span></div>`).join(''):'none yet';
 $('module').textContent=`module ${d.module.version} · Wi-Fi ${d.module.rssi} dBm · up ${Math.round(d.module.uptime/60)} min`}

async function poll(){try{render(await (await fetch('/api/state')).json())}catch(e){$('link').textContent='module not reachable';$('link').className='pill bad'}}
function toast(t){const m=$('msg');m.textContent=t;m.style.display='block';clearTimeout(m.t);m.t=setTimeout(()=>m.style.display='none',2500)}
poll();setInterval(poll,1000);loadSettings();
</script></body></html>)PAGE";
