#pragma once

// The console's web page (fw_portal.cpp serves it): Diagnostics, Settings, Test, Firmware. One file with no outside parts: the
// phone has no internet while it is on the hotspot. Everything from the bus goes in as text, never as HTML.

static const char kWebPage[] = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>El Camino</title>
<style>*{box-sizing:border-box}body{font:16px/1.4 system-ui,sans-serif;margin:0 auto;padding:16px;background:#111;color:#eee;max-width:640px}
h1{font-size:20px;margin:0 0 12px}h2{font-size:16px;margin:24px 0 4px;color:#e8a33a}input,button,select{font:inherit}
nav{display:flex;gap:6px}nav button{flex:1 1 auto;padding:10px 4px;background:#222;color:#ccc;border:1px solid #333;border-radius:6px}
nav button[aria-selected=true]{background:#e8a33a;color:#111;border-color:#e8a33a}
.r{display:flex;justify-content:space-between;align-items:center;gap:12px;padding:9px 0;border-bottom:1px solid #262626}
.r>:last-child{text-align:right}.l0{color:#7fd08a}.l2{color:#ff8a75}small,.n{color:#999}
select{background:#222;color:#eee;border:1px solid #444;border-radius:6px;padding:8px;max-width:60%}
input[type=range]{flex:1;min-width:0;height:32px;accent-color:#e8a33a}output{min-width:56px;text-align:right}
.s label{min-width:84px}:disabled{opacity:.45}.w{padding:10px;margin:6px 0;border-left:4px solid #e8a33a;background:#1c1c1c}
.w.s3{border-color:#ff6a50}#m{min-height:22px;color:#ff8a75;margin-top:10px}
.go{padding:10px 18px;margin-top:12px;background:#e8a33a;border:0;border-radius:6px;color:#111}progress{width:100%;height:18px}
#log{white-space:pre-wrap;color:#ccc}</style>
</head><body><h1>El Camino</h1>
<nav role="tablist"><button role="tab" data-t="diag">Diagnostics</button><button role="tab" data-t="set">Settings</button>
<button role="tab" data-t="test">Test</button><button role="tab" data-t="fw">Firmware</button></nav>
<div id="m" role="status"></div>
<section id="diag"><p class="n">Reading ...</p></section>
<section id="set" hidden><p class="n">Reading ...</p></section>
<section id="test" hidden><p class="n">Reading ...</p></section>
<section id="fw" hidden><p>Upload one <b>.elcfw</b> file at a time (PlatformIO writes it next to firmware.bin):</p>
<ul><li><b>console.elcfw</b>: this console</li><li><b>display-waveshare4c.elcfw</b>: the left and right screens</li>
<li><b>display-waveshare3c4.elcfw</b>: the center screen</li>
<li><b>audiocarrier.elcfw</b>: the audio card (the phone drops off until it is done)</li></ul>
<p><small>Keep the ignition on and the car still. A board restarts when done (a screen shows its progress); if the new firmware
does not start well it goes back to the old one by itself.</small></p>
<input type="file" id="f"><div id="v" class="n"></div><button id="b" class="go">Upload</button>
<p><progress id="p" max="1000" value="0"></progress></p><div id="log"></div></section>
<script>
// The console answers one request at a time, and none while a file goes: one request in flight, the next one 2 s after
// its answer, and nothing while uploading or while the page is in the background.
const $=id=>document.getElementById(id);
let tab='diag',up=false,held=0,timer=0,lost=0,shape='';
function el(t,c,x){const e=document.createElement(t);if(c)e.className=c;if(x!==undefined)e.textContent=x;return e}
function msg(t){$('m').textContent=t}
function get(u,o){const c=new AbortController(),k=setTimeout(()=>c.abort(),8000);
 return fetch(u,Object.assign({signal:c.signal,cache:'no-store'},o)).finally(()=>clearTimeout(k))}
function plan(ms){clearTimeout(timer);timer=setTimeout(tick,ms)}
async function tick(){
 if(!up&&!document.hidden&&tab!='fw'){const t=tab;
  try{const j=await(await get({diag:'/diag',set:'/settings',test:'/test'}[t])).json();if(lost>1)msg('');lost=0;
   if(t==tab&&!up){if(t=='diag')diag(j);else if(Date.now()>held)t=='test'?tests(j):sets(j)}}
  catch(e){if(++lost>1)msg('No answer from the console. Stay on its Wi-Fi network; if it closed, open it again from the console.')}}
 plan(2000)}
function show(t){tab=t;for(const b of document.querySelectorAll('nav button'))b.setAttribute('aria-selected',b.dataset.t==t);
 for(const s of ['diag','set','test','fw'])$(s).hidden=s!=t;msg('');if(t=='fw'){if(!up)job()}else plan(0)}
function job(){get('/status').then(r=>r.json()).then(s=>{if(!up){$('p').value=s.progress;$('log').textContent=s.text}}).catch(()=>{})}
function line(k,v,c){const r=el('div','r');r.append(el('span','',k),el('span',c||'',v));return r}
// A build's version is when it was made: the same minute here, in the file and in the board's serial log (there in UTC).
function when(s){return new Date(s*1000).toLocaleString([],{month:'short',day:'numeric',hour:'numeric',minute:'2-digit'})}
function diag(j){const d=el('div');
 d.append(el('h2','','Warnings'));
 if(!j.warnings.length)d.append(el('p','n','None'));
 j.warnings.sort((a,b)=>b.sev-a.sev);
 for(const w of j.warnings){const e=el('div','w s'+w.sev,w.text+' ');e.append(el('small','',w.from));d.append(e)}
 d.append(el('h2','','Boards'));
 for(const b of j.boards){const r=el('div','r'),a=el('span','',b.name+' ');a.append(el('small','',b.node+', '+(b.built?'built '+when(b.built):'firmware '+b.fw)));
  r.append(a,el('span',b.ok?'l0':'l2',b.ok?'up '+b.up:b.up));d.append(r)}
 for(const g of j.groups){d.append(el('h2','',g.title));for(const r of g.rows)d.append(line(r[0],r[1],'l'+r[2]))}
 $('diag').replaceChildren(d)}
let q=Promise.resolve();
function send(id,v){held=Date.now()+2500;msg('');
 q=q.then(()=>get('/set',{method:'POST',body:new URLSearchParams({id:id,v:v})})).then(async r=>{
  if(!r.ok){msg(await r.text());held=0}}).catch(()=>{msg('That change did not reach the console.');held=0}).then(()=>{held=held?Date.now()+1500:0;plan(held?1600:0)})}
function slider(id,label,min,max,step,fmt){const r=el('div','r s'),l=el('label','',label),i=el('input'),o=el('output');
 i.type='range';i.min=min;i.max=max;i.step=step;i.id='i-'+id;l.htmlFor=i.id;
 i.oninput=()=>{held=Date.now()+60000;o.textContent=fmt(i.value)};i.onchange=()=>send(id,i.value);
 i.put=v=>{i.value=v;o.textContent=fmt(v)};r.append(l,i,o);return r}
function pick(id,label,opts){const r=el('div','r'),l=el('label','',label),s=el('select');s.id='i-'+id;l.htmlFor=s.id;
 opts.forEach((x,n)=>{const o=el('option','',x);o.value=n;s.append(o)});
 s.onfocus=()=>{held=Date.now()+30000};s.onblur=()=>{if(held>Date.now()+3000)held=0};s.onchange=()=>send(id,s.value);
 s.put=(v,text)=>{const x=s.querySelector('[value="-1"]');if(x)x.remove();
  if(v<0){const o=el('option','',text);o.value=-1;o.disabled=true;s.prepend(o)}s.value=v};
 r.append(l,s);return r}
const db=v=>(v>0?'+':'')+v+' dB',hz=x=>x.endsWith('k')?x.slice(0,-1)+' kHz':x+' Hz';
function sets(j){const sh=JSON.stringify([j.items.map(i=>i.id),j.eq&&[j.eq.presets,j.eq.bands.map(b=>b.i)]]);
 if(sh!=shape){shape=sh;const d=el('div'),n=el('p','n','');n.id='nc';d.append(el('h2','','Display'),n);
  for(const i of j.items)d.append(i.options?pick(i.id,i.label,i.options):slider(i.id,i.label,10,100,5,v=>v+'%'));
  d.append(el('h2','','Equalizer'));
  if(!j.eq)d.append(el('p','n','The audio card is not heard.'));
  else{d.append(pick('eq','Preset',j.eq.presets));for(const b of j.eq.bands)d.append(slider('eq'+b.i,hz(b.label),-12,12,1,db))}
  $('set').replaceChildren(d)}
 $('nc').textContent=j.center?'Changes take effect at once.':'The center screen is not heard, so its settings cannot be changed.';
 for(const i of j.items){const e=$('i-'+i.id);e.put(i.value,i.text);e.disabled=!i.on}
 if(j.eq){$('i-eq').put(j.eq.preset,'');for(const b of j.eq.bands)$('i-eq'+b.i).put(b.db);
  if(j.eq.refused)msg('The audio card did not take that change.')}}
let made=false;
function tests(j){if(!made){made=true;const d=el('div'),b=el('button','go');b.id='tb';b.onclick=()=>send('t.on',b.dataset.on=='1'?0:1);
  d.append(el('p','n','Made-up readings for the screens. They replace the real sensors and show TEST DATA until you stop, close this page for 30 seconds or close the hotspot. Warnings can take up to 10 seconds to appear.'),b,
   pick('t.scene','Example',j.options));
  for(const i of j.items)d.append(i.options?pick('t.'+i.id,i.label,i.options):slider('t.'+i.id,i.label,i.min,i.max,i.step,v=>v+i.unit));
  $('test').replaceChildren(d)}
 const b=$('tb');b.dataset.on=j.on?1:0;b.textContent=j.on?'Stop test data':'Start test data';
 $('i-t.scene').put(j.scene,'Your own');for(const i of j.items)$('i-t.'+i.id).put(i.value,'')}
for(const b of document.querySelectorAll('nav button'))b.onclick=()=>show(b.dataset.t);
document.onvisibilitychange=()=>{if(!document.hidden)plan(0)};
$('f').onchange=async()=>{const f=$('f').files[0];$('v').textContent='';if(!f)return;
 const b=await new Promise(r=>{const x=new FileReader();x.onload=()=>r(new DataView(x.result));x.onerror=()=>r(null);x.readAsArrayBuffer(f.slice(0,64))});
 if(f!=$('f').files[0])return;
 if(!b||b.byteLength<64||b.getUint32(0)!=0x454c4657){$('v').textContent='This is not an .elcfw file.';return}
 let n='';for(let i=24;i<56&&b.getUint8(i);i++)n+=String.fromCharCode(b.getUint8(i));
 $('v').textContent=n+', built '+when(b.getUint32(20,true))+'. Diagnostics shows this time for the board once it runs this file.'};
$('b').onclick=()=>{const f=$('f').files[0];if(!f)return;
 const x=new XMLHttpRequest(),d=new FormData();d.append('file',f,f.name);const nav=document.querySelectorAll('nav button');
 const done=()=>{up=false;$('b').disabled=false;nav.forEach(b=>b.disabled=false)};
 up=true;$('b').disabled=true;nav.forEach(b=>b.disabled=true);$('p').value=0;$('log').textContent='Sending '+f.name+' ...';
 x.upload.onprogress=e=>{if(!e.lengthComputable)return;const q=e.loaded/e.total;$('p').value=q*1000;
  $('log').textContent=q<1?'Sending '+f.name+': '+Math.floor(q*100)+'% (a screen takes about 5 minutes, the audio card about 2)'
   :'Sent. Waiting for the boards to check and write it ...'};
 x.onload=()=>{$('p').value=x.status==200?1000:0;$('log').textContent=x.responseText;done()};
 x.onerror=()=>{$('log').textContent='The connection dropped. After a console update that is normal: it restarts. Otherwise stay on the ElCamino network and try again.';done()};
 x.open('POST','/update');x.send(d)};
show('diag');
</script></body></html>)HTML";
