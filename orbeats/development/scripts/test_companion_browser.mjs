// Offline browser regression: app + headless Chromium/CDP must already be running.
// node development/scripts/test_companion_browser.mjs [app URL] [CDP URL] [output dir]
import assert from 'node:assert/strict';
import { mkdir, writeFile } from 'node:fs/promises';
const app = process.argv[2] || 'http://127.0.0.1:18765';
const cdp = process.argv[3] || 'http://127.0.0.1:19222';
const output = process.argv[4] || 'temp/orbeats-browser-evidence';
await mkdir(output, { recursive: true });
const page = await (await fetch(cdp + '/json/new?about:blank', { method: 'PUT' })).json();
const socket = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
const keepAlive = setInterval(() => {}, 1000);
let next = 0;
const pending = new Map(), errors = [], covers = new Map();
const png = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=';
const wav = Buffer.alloc(44 + 44100 * 4);
wav.write('RIFF'); wav.writeUInt32LE(wav.length - 8, 4); wav.write('WAVEfmt ', 8);
wav.writeUInt32LE(16, 16); wav.writeUInt16LE(1, 20); wav.writeUInt16LE(2, 22);
wav.writeUInt32LE(44100, 24); wav.writeUInt32LE(44100 * 4, 28);
wav.writeUInt16LE(4, 32); wav.writeUInt16LE(16, 34); wav.write('data', 36); wav.writeUInt32LE(wav.length - 44, 40);
function send(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = ++next;
    const timer = setTimeout(() => { pending.delete(id); reject(Error('CDP timed out: '+method)); }, 10000);
    pending.set(id, { resolve: value => {clearTimeout(timer);resolve(value)}, reject: error => {clearTimeout(timer);reject(error)} });
    socket.send(JSON.stringify({ id, method, params }));
  });
}
socket.onmessage = ({ data }) => {
  const m = JSON.parse(data);
  if (m.id) {
    const p = pending.get(m.id); if (!p) return;
    pending.delete(m.id); m.error ? p.reject(Error(JSON.stringify(m.error))) : p.resolve(m.result);
  }
  if (m.method === 'Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.text);
  if (m.method === 'Fetch.requestPaused') {
    const { requestId, request } = m.params;
    const url = new URL(request.url);
    let status = 200, type = 'image/png', body = png;
    if (url.pathname.endsWith('/cover')) {
      const count = (covers.get(url.pathname) || 0) + 1; covers.set(url.pathname, count);
      if (url.pathname.includes('000001') && count === 1) { status = 503; body = ''; }
    }
    if (url.pathname.endsWith('/preview') || url.pathname.endsWith('.mp3')) { type = 'audio/wav'; body = wav.toString('base64'); }
    send('Fetch.fulfillRequest', { requestId, responseCode: status, responseHeaders: [{ name: 'Content-Type', value: type }], body })
      .catch(e => errors.push(e.message));
  }
};
async function evaluate(expression) {
  const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true, userGesture: true });
  assert(!r.exceptionDetails, JSON.stringify(r.exceptionDetails)); return r.result.value;
}
async function until(expression) {
  for (let i = 0; i < 100; i++) {
    if (await evaluate(expression)) return;
    await new Promise(resolve => setTimeout(resolve, 50));
  }
  throw Error('Timed out: ' + expression + '\n' + JSON.stringify(await evaluate("({deletes:window.testDeletes,removing:state.removing,loading:state.libraryLoading,ready:state.libraryReady,queue:state.queue,songs:state.songs.length,feedback:document.getElementById('library-feedback').textContent,notice:document.getElementById('notice').textContent,confirm:document.getElementById('confirm-action').open})")));
}
async function checkDownloadsModal() {
  await evaluate(`(()=>{const spacer=document.createElement('div');spacer.id='scroll-fixture';spacer.style.height='3000px';document.querySelector('main').append(spacer);scrollTo(0,200);document.getElementById('open-downloads').click();const content=document.createElement('div');content.id='modal-scroll-fixture';content.style.height='2000px';document.getElementById('downloads').append(content)})()`);
  const originalScroll = await evaluate('scrollY');
  const mainScroll = await evaluate("document.querySelector('main').scrollTop");
  const rect = await evaluate("(()=>{const d=document.getElementById('downloads'),r=d.getBoundingClientRect();d.scrollTop=d.scrollHeight;return {x:r.x+r.width/2,y:r.y+r.height/2,left:r.left,top:r.top}})()");
  await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: rect.x, y: rect.y, deltaX: 0, deltaY: 600 });
  await new Promise(resolve => setTimeout(resolve, 150));
  assert.equal(await evaluate('scrollY'), originalScroll, 'Modal bottom scrolled background');
  await evaluate("document.getElementById('downloads').scrollTop=0");
  await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: rect.x, y: rect.y, deltaX: 0, deltaY: -600 });
  await new Promise(resolve => setTimeout(resolve, 150));
  assert.equal(await evaluate('scrollY'), originalScroll, 'Modal top scrolled background');
  // Inert background/backdrop must not move either.
  await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: 2, y: 2, deltaX: 0, deltaY: 600 });
  await new Promise(resolve => setTimeout(resolve, 150));
  assert.equal(await evaluate('scrollY'), originalScroll, 'Backdrop wheel scrolled background');
  assert.equal(await evaluate("getComputedStyle(document.documentElement).overflow"), 'hidden');
  // Padding is inside the bounding box; clicking it must leave the panel open.
  const inside = {x:rect.left+4,y:rect.top+4};
  for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', {type,...inside,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('downloads').open"), true);
  // A drag which started inside must not become an outside-click dismissal.
  await send('Input.dispatchMouseEvent', {type:'mousePressed',...inside,button:'left',clickCount:1});
  await send('Input.dispatchMouseEvent', {type:'mouseMoved',x:2,y:2,buttons:1});
  await send('Input.dispatchMouseEvent', {type:'mouseReleased',x:2,y:2,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('downloads').open"), true);
  for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', {type,x:2,y:2,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('downloads').open"), false, 'Backdrop click did not dismiss');
  assert.equal(await evaluate("document.querySelector('main').scrollTop"), mainScroll, 'Modal scrolled desktop content');
  if (await evaluate('innerWidth>720')) {
    assert.equal(await evaluate("getComputedStyle(document.documentElement).overflow"), 'hidden');
    assert.equal(await evaluate("getComputedStyle(document.querySelector('main')).overflowY"), 'auto');
  } else assert.notEqual(await evaluate("getComputedStyle(document.documentElement).overflow"), 'hidden');
  await evaluate("document.getElementById('modal-scroll-fixture').remove();document.getElementById('scroll-fixture').remove();scrollTo(0,0)");
}
async function checkDetailsBackdrop() {
  const rect=await evaluate("(()=>{const r=document.getElementById('details').getBoundingClientRect();return {left:r.left,top:r.top}})()");
  const inside={x:rect.left+4,y:rect.top+4};
  for(const type of ['mousePressed','mouseReleased'])await send('Input.dispatchMouseEvent',{type,...inside,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('details').open"),true,'Detail padding dismissed dialog');
  await send('Input.dispatchMouseEvent',{type:'mousePressed',...inside,button:'left',clickCount:1});
  await send('Input.dispatchMouseEvent',{type:'mouseMoved',x:2,y:2,buttons:1});
  await send('Input.dispatchMouseEvent',{type:'mouseReleased',x:2,y:2,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('details').open"),true,'Detail drag dismissed dialog');
  await evaluate("(()=>{const d=document.getElementById('details');d.dispatchEvent(new PointerEvent('pointerdown',{clientX:2,clientY:2,isPrimary:true,button:0}));d.dispatchEvent(new PointerEvent('pointercancel'));d.dispatchEvent(new MouseEvent('click',{clientX:2,clientY:2}))})()");
  assert.equal(await evaluate("document.getElementById('details').open"),true,'Cancelled gesture dismissed dialog');
  for(const type of ['mousePressed','mouseReleased'])await send('Input.dispatchMouseEvent',{type,x:2,y:2,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('details').open"),false,'Detail outside click did not dismiss');
}
async function checkInstallationLog() {
  await evaluate(`(()=>{
    window.savedLogHistory=structuredClone(window.testQueue.history);
    window.testQueue.history=Array.from({length:80},(_,i)=>({id:'log-history-'+i,map_id:'abc',title:'History song '+i,status:'complete'}));
    document.getElementById('open-downloads').click();document.getElementById('downloads').scrollTop=0;
  })()`);
  await until("document.querySelectorAll('#queue-history li').length===80");
  assert.equal(await evaluate("document.getElementById('diagnostics').hidden"),true);
  assert.equal(await evaluate("document.getElementById('toggle-log').getAttribute('aria-expanded')"),'false');
  assert.equal(await evaluate("Boolean(document.getElementById('installation-log').compareDocumentPosition(document.getElementById('queue-list'))&Node.DOCUMENT_POSITION_FOLLOWING)"),true);
  assert.equal(await evaluate("(()=>{const r=document.getElementById('toggle-log').getBoundingClientRect(),d=document.getElementById('downloads').getBoundingClientRect();return r.top>=d.top&&r.bottom<=d.bottom})()"),true,'Log toggle buried below long history');
  await evaluate("document.getElementById('toggle-log').click();window.testProgress.lines.push(...Array.from({length:300},(_,i)=>'log-line-'+i));window.testProgress.index=window.testProgress.lines.length");
  await until("document.getElementById('log').textContent.includes('log-line-299')");
  await until("(()=>{const l=document.getElementById('log');return l.scrollHeight-l.clientHeight-l.scrollTop<=4})()");
  assert.equal(await evaluate("document.getElementById('log-title').textContent"),'Installation log');
  assert.equal(await evaluate("document.getElementById('toggle-log').textContent"),'Hide log');
  assert.equal(await evaluate("(()=>{const l=document.getElementById('log');return l.clientHeight<=281&&l.scrollHeight>l.clientHeight})()"),true);
  await evaluate("document.getElementById('log').focus();document.getElementById('log').scrollTop=0");
  await until("!state.logFollowing&&!document.getElementById('log-latest').hidden");
  const before=await evaluate("({page:scrollY,dialog:document.getElementById('downloads').scrollTop,log:document.getElementById('log').scrollTop})");
  await evaluate("window.testProgress.lines.push('new output while reading earlier');window.testProgress.index++");
  await until("state.rawLog.includes('new output while reading earlier')");
  assert.deepEqual(await evaluate("({page:scrollY,dialog:document.getElementById('downloads').scrollTop,log:document.getElementById('log').scrollTop})"),before,'Polling stole reader scroll');
  assert.equal(await evaluate("document.activeElement.id"),'log');
  await evaluate("document.getElementById('toggle-log').click()");
  assert.equal(await evaluate('state.logFollowing'),false);
  await evaluate("document.getElementById('toggle-log').click()");
  assert.equal(await evaluate('state.logFollowing'),false);
  await evaluate("document.getElementById('log-latest').click()");
  await until("state.logFollowing&&document.getElementById('log-latest').hidden&&(()=>{const l=document.getElementById('log');return l.scrollHeight-l.clientHeight-l.scrollTop<=4})()");
  await evaluate("document.getElementById('close-downloads').click();window.testProgress.lines.push('closed-dialog-output');window.testProgress.index++");
  await until("state.rawLog.includes('closed-dialog-output')");
  assert.equal(await evaluate("document.getElementById('downloads').open"),false,'New output auto-opened dialog');
  await evaluate("document.getElementById('open-downloads').click()");
  await until("(()=>{const l=document.getElementById('log');return l.scrollHeight-l.clientHeight-l.scrollTop<=4})()");
  const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
  await writeFile(output+'/downloads-long-history.png',Buffer.from(shot.data,'base64'));
  await evaluate("document.getElementById('toggle-log').click();document.getElementById('close-downloads').click();window.testQueue.history=window.savedLogHistory");
}
const fixture = {
  id: '4cb11', metadata: { songName: 'Browser fixture <img src=x onerror=alert(1)>', songAuthorName: 'Artist', levelAuthorName: 'Mapper', duration: 209, bpm: 132 },
  uploaded: new Date().toISOString(), stats: { score: .95, upvotes: 50, downvotes: 2, downloads: 1000, plays: 2000 }, tags: ['dance'],
  description: '<script>window.pwned=true</script>', versions: [{ hash: 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa', diffs: [{ characteristic: 'Standard', difficulty: 'Expert', ne: false, me: false, chroma: false, cinema: false, notes: 1024, bombs: 16, obstacles: 94, nps: 4.9, njs: 14 }], coverURL: 'https://cdn.beatsaver.com/fixture.png', previewURL: 'https://cdn.beatsaver.com/fixture.mp3' }]
};
const song = { id: 'bsd_additive_000000000000000000000001', title: 'Installed fixture', author: 'Artist', duration: 209, bpm: 132, bytes: 1000, mask: 8, stats: [[0, 0, 0, 0, 0], [0, 0, 0, 0, 0], [0, 0, 0, 0, 0], [1024, 16, 94, 14, 0], [0, 0, 0, 0, 0]] };
const hooks = `(()=>{const original=window.fetch.bind(window),map=${JSON.stringify(fixture)},song=${JSON.stringify(song)};window.testOriginalSongs=[{...song,info:map},{...song,id:song.id.replace(/1$/,'2'),title:'Compression [Vorbis test]'}];window.testSongs=structuredClone(window.testOriginalSongs);window.testPluginWrites=[];window.testUpdateOffline=false;window.testDeletes=[];window.testDeleteError='';window.testDeleteDelay=false;window.testQueue={pending:[],active:null,history:[],paused:true,message:''};window.testProgress={job:null,running:false,index:0,lines:[]};window.confirm=()=>{throw Error('Native browser confirmation used')};window.fetch=async(url,options={})=>{const path=String(url);let value;
if(path==='/api/orbis/settings'){if(options.method==='POST'){const body=JSON.parse(options.body);(window.testSavedRequests??=[]).push(body);window.testSavedAddress=body.ip;value={ok:true}}else value={ip:window.testSavedAddress||'192.168.1.67',port:2121,user:'anonymous',template:'',updates:{state:'not_checked',message:'Official GitHub release has not been checked.'}}}
else if(path==='/api/orbis/setup'){if(window.testSetupStatusDelay&&!window.testResolveSetupStatus)await new Promise(resolve=>{window.testResolveSetupStatus=resolve});value={ready:!!window.testSetupReady,cleanup_required:!!window.testSetupRequested,complete:!!window.testSetupReady&&!window.testSetupRequested,activity:{busy:!!window.testSetupDelay,phase:"Validating synthetic template"}}}
else if(path.startsWith('/api/orbis/setup/')&&options.method==='POST'){const action=path.split('/').at(-1);(window.testSetupCalls??=[]).push(action);if(action==='collect'&&!window.testSetupRequested&&!window.testSetupReady)return new Response(JSON.stringify({detail:'No existing template. Prepare extraction first.'}),{status:400,headers:{'Content-Type':'application/json'}});if(action==='collect'&&window.testSetupDelay)await new Promise(resolve=>{window.testResolveSetup=resolve});if(window.testSetupError)return new Response(JSON.stringify({detail:'fixture conversion refused'}),{status:400,headers:{'Content-Type':'application/json'}});if(action==='request')window.testSetupRequested=true;if(action==='collect')window.testSetupReady=true;if(action==='finish')window.testSetupRequested=false;value={ok:true,message:action==='request'?'Launch Beat Saber yourself, then Fetch template.':action==='collect'?'Template validated. Close Beat Saber before finalizing.':'Extraction settings restored.'}}
else if(path==='/api/orbis/recovery/install-lock'&&options.method==='POST'){(window.testRecoveryRequests??=[]).push(JSON.parse(options.body));if(window.testRecoveryDelay)await new Promise(resolve=>{window.testResolveRecovery=resolve});if(window.testRecoveryError)return new Response(JSON.stringify({detail:'Lock is not empty; nothing removed'}),{status:400,headers:{'Content-Type':'application/json'}});value={ok:true,removed:true,message:'Empty installation lock removed. No installation restarted.'}}
else if(path==='/api/orbis/connection/test'){const body=JSON.parse(options.body);(window.testAddressRequests??=[]).push(body);if(window.testConnectionDelay)await new Promise(resolve=>{window.testResolveConnection=resolve});if(body.ip.includes(':')||window.testConnectionError)return new Response(JSON.stringify({detail:body.ip.includes(':')?'Enter an IP address only, without :2121.':'fixture FTP refused'}),{status:400,headers:{'Content-Type':'application/json'}});value={ok:true,ip:body.ip,port:2121}}
else if(path==='/api/orbis/plugin'&&(!options.method||options.method==='GET'))value={installed:true,installed_version:'0.8068',available_version:'0.8071',capability_matches:true,declared_version_matches:true,max_songs:8,registration:'registered_once',runtime_verified:false};
else if(path==='/api/orbis/extras'){if(options.method==='POST'){window.testPluginWrites.push('bundled-extras');value={ok:true,message:'Extras installed (offline fixture)'}}else value={installed:true,installed_version:'0.0008',available_version:'0.0009',registration:'enabled'}}
else if(path==='/api/orbis/updates')value=window.testUpdateOffline?{state:'unavailable',message:'Update check unavailable. This does not mean up to date.'}:{state:'checked',message:'Official GitHub release checked.',versions:{app:{current:'0.1.13',latest:'0.1.14',update_available:true},main:{current:'0.8079',latest:'0.8079',update_available:false},extras:{current:'0.0009',latest:'0.0010',update_available:true}}};
else if(path.startsWith('/api/orbis/updates/')&&options.method==='POST'){window.testPluginWrites.push(path.split('/').at(-1));value={ok:true,message:'Release installed (offline fixture)'}}
else if(path==='/api/ping')value={webapp_version:'0.7.15',pipeline_version:'0.5383',plugin_version:'v0.8071'};
else if(path.startsWith('/api/orbis/search?'))value={docs:window.testSearchPages?.[new URL(path,location.href).searchParams.get('page')]||[map]};
else if(path.startsWith('/api/jobs/lines?')){const p=window.testProgress,q=new URL(path,location.href).searchParams;value={...p,lines:p.lines.slice(q.get('job_id')===p.job?.id?Number(q.get('after')):0)}}
else if(path==='/api/install-queue'){if(options.method==='POST'){const b=JSON.parse(options.body);(window.testQueueRequests??=[]).push(b);window.testQueue.pending.push({id:'entry-'+b.map_id,map_id:b.map_id,title:b.title,status:'queued',...(b.changes?{changes:b.changes}:{})});value={ok:true}}else value=window.testQueue}
else if(path==='/api/install-queue/clear'){window.testQueue.pending=[];window.testQueue.paused=true;value=window.testQueue}
else if(path==='/api/install-queue/pause'){window.testQueue.paused=true;value=window.testQueue}
else if(path==='/api/install-queue/start'){window.testQueue.paused=false;value=window.testQueue}
else if(path.startsWith('/api/install-queue/')&&options.method==='DELETE'){window.testQueue.pending=window.testQueue.pending.filter(e=>e.id!==path.split('/').at(-1));value=window.testQueue}
else if(path==='/api/jobs/status')value={running:false};
else if(path==='/api/orbis/library'){window.testLibraryReads=(window.testLibraryReads||0)+1;value={songs:window.testSongs}}
else if(path==='/api/orbis/library/remove'&&options.method==='POST'){const ids=JSON.parse(options.body).ids;(window.testBatchRequests??=[]).push(ids);window.testDeletes.push(...ids);if(window.testDeleteDelay)await new Promise(resolve=>{window.testResolveDelete=resolve});if(ids.includes(window.testDeleteError))return new Response(JSON.stringify({detail:'fixture removal failed'}),{status:503,headers:{'Content-Type':'application/json'}});window.testSongs=window.testSongs.filter(s=>!ids.includes(s.id));value={ok:true,removed:ids,cleanup_pending:[],count:window.testSongs.length}}
else if(path.startsWith('/api/orbis/map/')&&path.endsWith('/check')&&options.method==='POST'){if(window.testCheckDelay)await new Promise(resolve=>{window.testResolveCheck=resolve});const changes=window.testCheckChanges||[];value={hash:window.testCheckHash||map.versions[0].hash,blockers:window.testCheckBlockers||[],changes,approval:changes.length?'a'.repeat(24):'',message:'Fixture archive converted.'}}
else if(path.startsWith('/api/orbis/phone')){const action=path.split('/')[4]||'';if(action)(window.testPhoneCalls??=[]).push(action);const p=window.testPhone??={enabled:false,url:'',error:'',code:'',expires_in:0,qr:'',phones:[]};if(action==='enable'||action==='code')Object.assign(p,{enabled:true,url:'http://192.168.1.20:8766',code:'ABCD-2345',expires_in:600,qr:'<svg viewBox="0 0 10 10"><rect width="9" height="9"/></svg>'});if(action==='disable')Object.assign(p,{enabled:false,url:'',code:'',qr:''});if(action==='forget')p.phones=p.phones.filter(x=>x.id!==JSON.parse(options.body).id);value=structuredClone(p)}
else if(path.startsWith('/api/'))throw Error('Unexpected API during offline test: '+path);
else return original(url,options);return new Response(JSON.stringify(value),{headers:{'Content-Type':'application/json'}});};})();`;
function luminance(rgb) {
  return rgb.match(/[\d.]+/g).slice(0, 3).map(n => { const c = Number(n) / 255; return c <= .04045 ? c / 12.92 : ((c + .055) / 1.055) ** 2.4; })
    .reduce((sum, c, i) => sum + c * [.2126, .7152, .0722][i], 0);
}
const contrast = [];
try {
  await send('Runtime.enable'); await send('Page.enable'); await send('Network.enable');
  await send('Network.setCacheDisabled', { cacheDisabled: true });
  await send('Fetch.enable', { patterns: [{ urlPattern: '*://cdn.beatsaver.com/fixture*' }, { urlPattern: '*/api/orbis/library/*/cover*' }, { urlPattern: '*/api/orbis/library/*/preview' }] });
  await send('Page.addScriptToEvaluateOnNewDocument', { source: hooks });
  await send('Emulation.setDeviceMetricsOverride', { width: 1440, height: 1100, deviceScaleFactor: 1, mobile: false });
  await send('Page.bringToFront'); await send('Page.navigate', { url: app });
  await until("document.querySelectorAll('#results .card').length===1");
  // First launch never auto-targets the console. Scoped writes require an
  // explicit confirmation; failure and fetched-but-not-restored are not done.
  assert.equal(await evaluate("!document.getElementById('setup').hidden"),true);
  assert.deepEqual(await evaluate("window.testSetupCalls||[]"),[]);
  assert.equal(await evaluate("document.querySelector('aside #versions, aside .sidebar-foot')===null"),true);
  assert.equal(await evaluate("document.querySelector('aside nav [data-tab=setup]')===null"),true);
  await evaluate("document.getElementById('setup-settings').click()");
  assert.equal(await evaluate("!document.getElementById('settings').hidden"),true);
  for(const width of [1440,390]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height:width===390?844:1100,deviceScaleFactor:1,mobile:width<720});
    assert.equal(await evaluate("(()=>{const a=document.querySelector('.settings-heading h1').getBoundingClientRect(),b=document.getElementById('open-setup').getBoundingClientRect();return a.width>0&&b.width>0&&b.left>=a.right-1&&Math.abs(b.top+b.height/2-a.top-a.height/2)<24&&document.documentElement.scrollWidth<=innerWidth+1})()"),true);
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/settings-setup-button-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  assert.equal(await evaluate("document.getElementById('release-settings').nextElementSibling.id"),'installation-recovery');
  await evaluate("document.getElementById('recover-install-lock').click()");
  await until("document.getElementById('confirm-action').open");
  assert.equal(await evaluate("document.getElementById('confirm-action').textContent.includes('EVERY computer')"),true);
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click()");
  await until("!state.confirming");
  assert.deepEqual(await evaluate("window.testRecoveryRequests||[]"),[]);
  await evaluate("window.testRecoveryDelay=true;document.getElementById('recover-install-lock').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("!!window.testResolveRecovery&&document.getElementById('recover-install-lock').disabled");
  assert.deepEqual(await evaluate("window.testRecoveryRequests"),[{confirm_all_writers_stopped:true}]);
  await evaluate("window.testRecoveryDelay=false;window.testResolveRecovery()");
  await until("!document.getElementById('recover-install-lock').disabled&&document.getElementById('recovery-status').textContent.includes('No installation restarted')");
  await evaluate("window.testRecoveryError=true;document.getElementById('recover-install-lock').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("!document.getElementById('recover-install-lock').disabled&&document.getElementById('recovery-status').textContent.includes('Lock is not empty')");
  await evaluate("document.getElementById('dismiss-notice').click();document.getElementById('open-setup').click()");
  assert.equal(await evaluate("!document.getElementById('setup').hidden"),true);
  assert.equal(await evaluate("document.querySelectorAll('#setup h2').length"),4);
  await evaluate("document.getElementById('setup-collect').click()");
  await until("document.getElementById('setup-status').textContent.includes('Setup not completed')&&!document.getElementById('setup-collect').disabled");
  assert.equal(await evaluate("!!window.testSetupReady"),false);
  assert.equal(await evaluate("document.getElementById('setup-progress').hidden&&document.getElementById('setup-activity').dataset.state==='failed'&&document.getElementById('setup-activity').getAttribute('aria-busy')==='false'"),true);
  await evaluate("document.getElementById('setup-request').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click()");
  await until("!state.confirming");
  assert.deepEqual(await evaluate("window.testSetupCalls"),['collect']);
  await evaluate("document.getElementById('setup-request').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("window.testSetupRequested&&!document.getElementById('setup-finish').disabled");
  await evaluate("window.testSetupDelay=true;document.getElementById('setup-collect').click()");
  await until("!!window.testResolveSetup");
  await until("document.getElementById('setup-status').textContent.includes('Validating synthetic template')&&document.getElementById('setup-elapsed').textContent.includes('elapsed')");
  assert.equal(await evaluate("document.getElementById('setup-activity-title').textContent"),'Setup is working');
  assert.equal(await evaluate("document.getElementById('setup-activity').getAttribute('aria-busy')==='true'&&!document.getElementById('setup-progress').hidden&&!document.getElementById('setup-progress').hasAttribute('aria-valuenow')"),true);
  for (const [width,height] of [[1440,1100],[390,844]]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<720});
    assert.equal(await evaluate("(()=>{const p=document.getElementById('setup-activity'),bar=document.getElementById('setup-progress').getBoundingClientRect(),grid=document.querySelector('#setup .settings-grid').getBoundingClientRect();p.scrollIntoView({block:'start'});return bar.width>200&&bar.height>=12&&bar.bottom<=grid.top&&parseFloat(getComputedStyle(document.getElementById('setup-status')).fontSize)>=17&&document.documentElement.scrollWidth<=innerWidth+1})()"),true);
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/setup-running-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'reduce'}]});
  assert.equal(await evaluate("getComputedStyle(document.querySelector('#setup-progress span')).animationName"),'none');
  await send('Emulation.setEmulatedMedia',{features:[]});
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  assert.equal(await evaluate("document.getElementById('setup-collect').disabled&&document.getElementById('setup-request').disabled"),true);
  await evaluate("window.testSetupDelay=false;window.testResolveSetup()");
  await until("window.testSetupReady&&!document.getElementById('setup-collect').disabled");
  assert.equal(await evaluate("document.getElementById('setup-status').textContent.includes('Ready to install songs')"),false);
  assert.equal(await evaluate("document.getElementById('setup-progress').hidden&&document.getElementById('setup-activity').getAttribute('aria-busy')==='false'"),true);
  for (const [width,height] of [[1440,1100],[390,844]]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<720});
    assert.equal(await evaluate("document.documentElement.scrollWidth<=innerWidth+1"),true);
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/first-setup-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  await evaluate("document.getElementById('setup-finish').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("document.getElementById('setup-status').textContent.includes('Ready to install songs')");
  assert.deepEqual(await evaluate("window.testSetupCalls"),['collect','request','collect','finish']);
  assert.equal(await evaluate("document.getElementById('setup-request').disabled&&document.getElementById('setup-finish').disabled"),true);
  assert.equal(await evaluate("document.getElementById('setup-next').textContent.includes('Skip extraction and finalization')"),true);
  assert.equal(await evaluate("document.getElementById('setup-collect').textContent"),'Use verified local template');
  await evaluate("document.getElementById('setup-collect').click()");
  await until("window.testSetupCalls.length===5&&!document.getElementById('setup-collect').disabled");
  assert.deepEqual(await evaluate("window.testSetupCalls"),['collect','request','collect','finish','collect']);
  // A poll returning after a failed POST must not revive the loading bar.
  await evaluate("window.testSetupDelay=true;window.testSetupStatusDelay=true;window.testSetupError=true;delete window.testResolveSetupStatus;document.getElementById('setup-collect').click()");
  await until("!!window.testResolveSetupStatus");
  await evaluate("window.testSetupDelay=false;window.testSetupStatusDelay=false;window.testResolveSetup()");
  await until("document.getElementById('setup-status').textContent.includes('fixture conversion refused')&&!document.getElementById('setup-collect').disabled");
  await evaluate("window.testResolveSetupStatus()");
  await new Promise(resolve=>setTimeout(resolve,150));
  assert.equal(await evaluate("document.getElementById('setup-progress').hidden&&document.getElementById('setup-activity').dataset.state==='failed'&&document.getElementById('setup-status').textContent.includes('fixture conversion refused')"),true);
  await evaluate("window.testSetupError=false");
  await evaluate("document.getElementById('dismiss-notice').click();setTab('discover');document.querySelector('main').scrollTop=0");
  // All20 songs remain in the grid; horizontal pagination stays below it at any column count.
  await evaluate(`window.savedPagination=document.getElementById('pagination');window.testSearchPages=[Array.from({length:20},(_,i)=>({...state.maps[0],id:(4096+i).toString(16),metadata:{...state.maps[0].metadata,songName:'Result '+(i+1)}})),Array.from({length:3},(_,i)=>({...state.maps[0],id:(8192+i).toString(16)}))];search()`);
  await until("document.querySelectorAll('#results .card').length===20");
  assert.deepEqual(await evaluate("[...document.querySelectorAll('#results .card h3')].map(e=>e.textContent)"),Array.from({length:20},(_,i)=>'Result '+(i+1)));
  assert.equal(await evaluate("document.getElementById('results').nextElementSibling===window.savedPagination&&!document.querySelector('#results #pagination')"),true);
  assert.equal(await evaluate("document.getElementById('previous').disabled&&!document.getElementById('next').disabled"),true);
  assert.equal(await evaluate("(()=>{const p=document.getElementById('pagination').getBoundingClientRect(),r=document.getElementById('results').getBoundingClientRect(),a=document.getElementById('previous').getBoundingClientRect(),b=document.getElementById('next').getBoundingClientRect();return r.width>0&&p.top>=r.bottom&&Math.abs(a.top-b.top)<1&&a.right<b.left})()"),true);
  await evaluate("document.getElementById('next').click()");
  await until("document.getElementById('page-number').textContent==='Page 2'&&document.querySelectorAll('#results .card').length===3");
  assert.equal(await evaluate("!document.getElementById('previous').disabled&&document.getElementById('next').disabled&&document.getElementById('pagination')===window.savedPagination"),true);
  // A partial page still keeps pagination separate and horizontal.
  assert.equal(await evaluate("(()=>{const p=document.getElementById('pagination').getBoundingClientRect(),r=document.getElementById('results').getBoundingClientRect(),a=document.getElementById('previous').getBoundingClientRect(),b=document.getElementById('next').getBoundingClientRect();return r.width>0&&p.top>=r.bottom&&Math.abs(a.top-b.top)<1&&a.right<b.left})()"),true);
  await evaluate("document.getElementById('previous').click()");
  await until("document.getElementById('page-number').textContent==='Page 1'&&document.querySelectorAll('#results .card').length===20");
  // Fullscreen: five song columns, no sixth pagination tile/extra grid row.
  await send('Emulation.setDeviceMetricsOverride', {width:1920,height:1080,deviceScaleFactor:1,mobile:false});
  assert.equal(await evaluate("getComputedStyle(document.getElementById('results')).gridTemplateColumns.split(' ').length"),5);
  assert.equal(await evaluate("document.getElementById('results').children.length===20&&document.getElementById('results').nextElementSibling===window.savedPagination"),true);
  await evaluate("document.querySelector('main').scrollTop=document.querySelector('main').scrollHeight");
  const paginationShot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
  await writeFile(output+'/pagination-horizontal-fullscreen.png',Buffer.from(paginationShot.data,'base64'));
  await send('Emulation.setDeviceMetricsOverride', {width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  await evaluate("window.testSearchPages=[[]];search()");
  await until("document.querySelector('#results .empty')?.textContent.includes('No maps found')");
  assert.equal(await evaluate("document.getElementById('results').nextElementSibling===window.savedPagination&&document.getElementById('previous').disabled&&document.getElementById('next').disabled"),true);
  await evaluate("delete window.testSearchPages;search();document.querySelector('main').scrollTop=0");
  await until("document.querySelectorAll('#results .card').length===1");
  assert.equal(await evaluate('document.title'), 'OrBeats');
  assert.equal(await evaluate("document.getElementById('sort').value"), 'Relevance');
  assert.deepEqual(await evaluate("[...document.getElementById('sort').options].map(o=>o.value)"), ['Relevance', 'Latest', 'Rating', 'Curated']);
  assert.deepEqual(await evaluate("[...document.getElementById('period').options].map(o=>o.value)"), ['all', 'week', 'month']);
  assert.equal(await evaluate("[...document.querySelectorAll('link[rel=stylesheet][href*=companion],script[src*=companion]')].every(e=>/\\?v=[0-9a-f]{20}/.test(e.href||e.src))"), true);
  assert.equal(await evaluate("(()=>{const r=document.querySelector('#open-downloads svg').getBoundingClientRect(),b=document.getElementById('open-downloads').getBoundingClientRect();return r.width===22&&r.height===22&&b.height<=56})()"), true);

  assert.equal(await evaluate("Boolean(document.querySelector('main header, .brand small'))"), false);
  assert.equal(await evaluate("document.querySelector('#results h3').textContent"), fixture.metadata.songName);
  assert.equal(await evaluate("document.querySelectorAll('#results h3 img').length"), 0);
  assert.equal(await evaluate("document.querySelector('#results .rating').textContent.includes('52 votes')"), true);
  assert.equal(await evaluate("(()=>{const r=document.querySelector('#results .meta .rating'),b=r?.previousElementSibling;return Boolean(r&&b&&b.textContent.includes('BPM')&&getComputedStyle(r).fontSize===getComputedStyle(b).fontSize&&getComputedStyle(r).fontFamily===getComputedStyle(b).fontFamily&&getComputedStyle(r).color===getComputedStyle(b).color&&!r.querySelector('small')&&!r.textContent.includes('Few'))})()"), true);

  assert.equal(await evaluate("document.querySelector('#results .compatibility').textContent.includes('No known blockers')"), true);
  assert.equal(await evaluate("document.querySelector('#results').textContent.includes('plays')"), false);
  await evaluate("state.maps.push({...state.maps[0],id:'badd',versions:[{diffs:[{characteristic:'Standard',difficulty:'Expert',ne:true}]}]});document.getElementById('results').innerHTML=state.maps.map(card).join('');updateQueueButtons()");
  assert.equal(await evaluate("document.querySelector('[data-install=badd]').disabled"), true);
  assert.equal(await evaluate("document.querySelectorAll('#results .compatibility')[1].textContent.includes('Not compatible')"), true);
  await evaluate("renderDiscovery()");
  assert.equal(await evaluate("document.getElementById('hide-incompatible').checked&&!document.querySelector('[data-install=badd]')"), true);
  await evaluate("document.getElementById('hide-incompatible').click()");
  assert.equal(await evaluate("Boolean(document.querySelector('[data-install=badd]'))"), true);
  await evaluate("state.maps.pop();state.maps.push({id:'unknown',metadata:{songName:'Unknown'},versions:[{hash:'bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb'}]});document.getElementById('hide-incompatible').click()");
  assert.equal(await evaluate("document.querySelectorAll('#results .card').length===2"), true);
  await evaluate("state.maps.pop();renderDiscovery();showDetails(0);window.testCheckBlockers=['PS4 wall layer 3 unsupported'];document.getElementById('check-map').click()");
  await until("document.getElementById('map-check-result').textContent.includes('layer 3')");
  assert.equal(await evaluate("document.querySelectorAll('#results .card').length===0&&document.querySelector('#detail-content [data-install]').disabled"), true);
  await evaluate("document.getElementById('close-details').click();state.archiveChecks.clear();renderDiscovery();showDetails(0);window.testCheckHash='cccccccccccccccccccccccccccccccccccccccc';document.getElementById('check-map').click()");
  await until("document.getElementById('map-check-result').textContent.includes('updated')");
  assert.equal(await evaluate("state.archiveChecks.size"), 0);
  await evaluate("document.getElementById('close-details').click();delete window.testCheckHash;delete window.testCheckBlockers;renderDiscovery()");

  assert.equal(await evaluate("mediaURL('https://beatsaver.com.evil.test/track.mp3')"), null);
  await evaluate("document.querySelector('#results [data-preview]').click()");
  await until("document.querySelector('#results [data-preview]').getAttribute('aria-pressed')==='true'");
  assert.equal(await evaluate("document.getElementById('details').open"), false);
  await evaluate("document.querySelector('#results [data-preview]').click()");
  assert.equal(await evaluate('previewAudio.paused'), true);
  // A map that is not convertible 1:1 asks first, lists every change as text, and Cancel adds nothing.
  await evaluate("window.testCheckChanges=['Removes Chroma: custom light effects','<img src=x onerror=window.pwned=true>'];document.querySelector('#results [data-install]').click()");
  await until("document.getElementById('confirm-action').open");
  assert.equal(await evaluate("document.getElementById('confirm-title').textContent"), 'This map can\u2019t be converted 1:1');
  assert.deepEqual(await evaluate("[...document.querySelectorAll('#confirm-list li')].map(e=>e.textContent)"), ['Removes Chroma: custom light effects', '<img src=x onerror=window.pwned=true>']);
  assert.equal(await evaluate("document.querySelectorAll('#confirm-list img').length"), 0);
  assert.equal(await evaluate("document.getElementById('confirm-question').textContent.includes('Do you want to proceed?')"), true);
  for (const [width,height] of [[1440,1100],[390,844]]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<720});
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/approve-changes-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click()");
  await until("!state.confirming&&state.adding.size===0");
  assert.deepEqual(await evaluate("window.testQueueRequests||[]"), []);
  assert.equal(await evaluate("document.querySelector('#results .compatibility').textContent.includes('Installs with changes')"), true);
  // Agreeing sends the approval code and the exact text that was shown.
  await evaluate("document.querySelector('#results [data-install]').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("document.getElementById('download-count').textContent==='1'");
  assert.deepEqual(await evaluate("window.testQueueRequests"), [{map_id: fixture.id, title: fixture.metadata.songName, approval: 'a'.repeat(24), changes: ['Removes Chroma: custom light effects', '<img src=x onerror=window.pwned=true>']}]);
  await evaluate("document.getElementById('open-downloads').click()");
  assert.equal(await evaluate("document.getElementById('queue-list').textContent.includes('With changes')"), true);
  await evaluate("document.getElementById('close-downloads').click();window.testQueue.pending=[];delete window.testCheckChanges;state.archiveChecks.clear();renderDiscovery()");
  await until("document.getElementById('download-count').hidden");
  // A refused archive explains why where the user is looking, and is not queued.
  await evaluate("window.testCheckBlockers=['No difficulty can be installed'];document.querySelector('#results [data-install]').click()");
  await until("!document.getElementById('notice').hidden&&document.getElementById('notice-message').textContent.includes('No difficulty can be installed')");
  assert.equal(await evaluate("window.testQueueRequests.length"), 1);
  await evaluate("document.getElementById('dismiss-notice').click();delete window.testCheckBlockers;state.archiveChecks.clear();renderDiscovery();window.testCheckDelay=true;document.querySelector('#results [data-install]').click()");
  await until("!!window.testResolveCheck&&document.querySelector('#results [data-install]').textContent==='Checking\u2026'&&document.querySelector('#results [data-install]').disabled");
  await evaluate("window.testCheckDelay=false;window.testResolveCheck()");
  await until("document.getElementById('download-count').textContent==='1'");
  assert.equal(await evaluate("'approval' in window.testQueueRequests[1]"), false);
  assert.equal(await evaluate("document.getElementById('downloads').open"), false);
  assert.equal(await evaluate("document.getElementById('notice').hidden"), true);
  assert.equal(await evaluate("document.querySelector('main #job')"), null);
  // Bottom toast never reflows content or steals focus, and is dismissible.
  const beforeToast=await evaluate("({top:document.querySelector('.hero').getBoundingClientRect().top,scroll:scrollY})");
  await evaluate("document.getElementById('query').focus();notify('<img src=x onerror=alert(1)> Preview unavailable')");
  assert.equal(await evaluate("document.getElementById('notice-message').textContent.includes('<img')"),true);
  assert.equal(await evaluate("document.querySelectorAll('#notice-message img').length"),0);
  assert.equal(await evaluate("document.querySelector('main #notice')"),null);
  assert.deepEqual(await evaluate("({top:document.querySelector('.hero').getBoundingClientRect().top,scroll:scrollY})"),beforeToast);
  assert.equal(await evaluate("document.activeElement.id"),'query');
  assert.equal(await evaluate("(()=>{const r=document.getElementById('notice').getBoundingClientRect(),s=getComputedStyle(document.getElementById('notice'));return r.bottom<=innerHeight&&r.bottom>=innerHeight-50&&s.position==='fixed'&&!s.backgroundColor.includes('rgba')})()"),true);
  await evaluate("document.getElementById('open-downloads').click();notify('Notification above Downloads')");
  assert.equal(await evaluate("document.getElementById('notice').matches(':popover-open')"),true);
  const closeBox=await evaluate("(()=>{const r=document.getElementById('dismiss-notice').getBoundingClientRect();return {x:r.x+r.width/2,y:r.y+r.height/2}})()");
  for(const type of ['mousePressed','mouseReleased'])await send('Input.dispatchMouseEvent',{type,...closeBox,button:'left',clickCount:1});
  assert.equal(await evaluate("document.getElementById('notice').hidden"),true);
  assert.equal(await evaluate("document.getElementById('downloads').open"),true);
  await evaluate("document.getElementById('close-downloads').click()");
  await checkDownloadsModal();
  await evaluate("document.getElementById('open-downloads').click();document.getElementById('queue-start').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click()");
  await evaluate("document.getElementById('queue-clear').click()");
  await until("document.getElementById('queue-total').textContent==='0'");
  await evaluate("document.getElementById('close-downloads').click()");
  assert.equal(await evaluate("document.getElementById('confirm-action').open"), false);
  assert.equal(await evaluate('state.busy'), false);
  await until("!state.confirming");
  await evaluate("void(window.testConfirmation=confirmAction('Regression', 'No action is executed.', 'Confirm'))");
  assert.equal(await evaluate("document.getElementById('confirm-accept').click();window.testConfirmation"), true);
  await evaluate("void(window.testConfirmation=confirmAction('Regression', 'Escape must cancel even after a prior confirmation.', 'Confirm'))");
  await send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27 });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27 });
  assert.equal(await evaluate('window.testConfirmation'), false);
  await evaluate("document.querySelector('[data-detail]').click()");
  assert.equal(await evaluate("document.getElementById('details').open"), true);
  assert.equal(await evaluate("document.getElementById('detail-content').textContent.includes('1024')"), true);
  assert.equal(await evaluate("document.getElementById('detail-content').textContent.includes('DOWNLOADS')||document.getElementById('detail-content').textContent.includes('PLAYS')"), false);

  assert.equal(await evaluate('Boolean(window.pwned)'), false);
  await checkDetailsBackdrop();
  await evaluate("document.querySelector('[data-tab=library]').click()");
  await until("document.querySelectorAll('#installed .card').length===2");
  await until("[...document.querySelectorAll('#installed img')].every(i=>i.complete&&i.naturalWidth===1&&i.src.includes('/api/orbis/library/'))");
  assert(covers.get('/api/orbis/library/' + song.id + '/cover') >= 2, 'Transient cover failure was not retried');
  assert.equal(await evaluate("document.querySelectorAll('#installed [data-preview]').length"), 0);
  await evaluate("document.querySelectorAll('[data-installed-info]')[0].click()");
  assert.equal(await evaluate("document.querySelectorAll('#detail-content [data-preview]').length"), 0);
  assert.equal(await evaluate("document.querySelector('#detail-content [data-remove]')!==null"), true);
  await evaluate("document.getElementById('close-details').click();document.querySelectorAll('[data-installed-info]')[1].click()");
  assert.equal(await evaluate("document.getElementById('detail-content').textContent.includes('1024')"), true);
  assert.equal(await evaluate("document.getElementById('details').open"), true);
  await evaluate("document.getElementById('close-details').click()");
  // Selection is opt-in; whole card/image/text toggles only during edit mode.
  assert.equal(await evaluate("document.getElementById('library-selection').hidden"), true);
  assert.equal(await evaluate("document.querySelectorAll('#installed input[type=checkbox]').length"), 0);
  await evaluate("document.querySelector('#installed .art').click()");
  assert.equal(await evaluate('state.selectedSongs.size'), 0);
  await evaluate("document.getElementById('edit-selection').click();document.querySelector('#installed .art').click()");
  assert.equal(await evaluate('state.selectedSongs.size'), 1);
  assert.equal(await evaluate("document.querySelector('[data-song-tile]').getAttribute('aria-checked')"), 'true');
  await evaluate("document.querySelector('[data-song-tile]').dispatchEvent(new KeyboardEvent('keydown',{key:' ',bubbles:true}))");
  assert.equal(await evaluate('state.selectedSongs.size'), 0);
  await evaluate("document.querySelector('#installed h3').click()");
  assert.equal(await evaluate('state.selectedSongs.size'), 1);
  assert.equal(await evaluate("document.querySelectorAll('#installed .song-select').length"), 0);
  // The real paused-queue case used to silently stash the reason in Downloads.
  await evaluate("window.testQueue.pending=[{id:'pending',map_id:'55528',title:'Brainrot Giga Choir',status:'queued'}];window.testQueue.paused=true");
  await until("!document.getElementById('library-guard').hidden");
  assert.equal(await evaluate("document.getElementById('library-guard-message').textContent.includes('queue paused')"), true);
  assert.equal(await evaluate("[...document.querySelectorAll('#installed [data-remove]')].every(b=>b.disabled)"), true);
  await evaluate("document.getElementById('select-all-songs').click()");
  assert.equal(await evaluate("document.getElementById('selection-count').textContent"), '2 selected');
  assert.equal(await evaluate("document.getElementById('remove-selected').disabled"), true);
  assert.deepEqual(await evaluate('window.testDeletes'), []);
  assert.equal(await evaluate("document.getElementById('log-title').textContent"),'Last installation log');
  for (const mode of ['light', 'dark']) {
    await evaluate(`document.documentElement.dataset.theme='${mode}'`);
    const capture = await send('Page.captureScreenshot', {format:'png',captureBeyondViewport:false});
    await writeFile(output + '/library-' + mode + '.png', Buffer.from(capture.data,'base64'));
  }
  await evaluate("document.getElementById('library-downloads').click()");
  assert.equal(await evaluate("document.getElementById('downloads').open"), true);
  await evaluate("document.getElementById('queue-clear').click()");
  await until("document.getElementById('library-guard').hidden");
  assert.equal(await evaluate("document.getElementById('remove-selected').disabled"), false);
  await evaluate("document.getElementById('close-downloads').click();document.getElementById('clear-selection').click();document.getElementById('edit-selection').click()");
  // Compression-test IDs behave exactly like ordinary IDs; no destructive call
  // is made before confirmation (including Escape and cancel).
  await evaluate("document.querySelectorAll('#installed [data-remove]')[1].click()");
  await until("document.getElementById('confirm-action').open");
  assert.equal(await evaluate("document.getElementById('confirm-message').textContent.includes('[Vorbis test]')"), true);
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click();document.querySelectorAll('#installed [data-remove]')[1].click();document.getElementById('confirm-accept').click()");
  await until("!document.getElementById('confirm-action').open&&!state.confirming");
  assert.deepEqual(await evaluate('window.testDeletes'), []);
  await evaluate("document.querySelectorAll('#installed [data-remove]')[1].click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("window.testDeletes.length===1&&!state.removing&&state.songs.length===1");
  assert.deepEqual(await evaluate('window.testDeletes'), [song.id.replace(/1$/, '2')]);
  // Bulk work is one request/transaction, selected-only, retaining unselected maps.
  await evaluate("window.testSongs=[...structuredClone(window.testOriginalSongs),{...window.testOriginalSongs[0],id:'bsd_additive_000000000000000000000003',title:'Unselected song'}];window.testDeletes=[];window.testBatchRequests=[];loadLibrary()");
  await until("document.querySelectorAll('#installed .card').length===3&&!state.libraryLoading");
  await evaluate("if(!state.editingSelection)document.getElementById('edit-selection').click();document.querySelectorAll('[data-song-tile]')[0].click();document.querySelectorAll('[data-song-tile]')[1].click();document.getElementById('remove-selected').click()");
  await until("document.getElementById('confirm-action').open");
  assert.equal(await evaluate("document.getElementById('confirm-title').textContent"), 'Remove 2 maps?');
  assert.equal(await evaluate("document.getElementById('confirm-message').textContent.includes('Unselected song')"), false);
  assert.equal(await evaluate("document.querySelectorAll('#confirm-message img').length"), 0);
  await evaluate("window.testDeleteDelay=true;document.getElementById('confirm-accept').click()");
  await until("window.testDeletes.length===2&&state.removing");
  assert.equal(await evaluate("document.getElementById('refresh-library').disabled&&document.getElementById('remove-selected').disabled"), true);
  await evaluate("window.testDeleteDelay=false;window.testResolveDelete()");
  await until("!state.removing&&state.songs.length===1");
  assert.deepEqual(await evaluate('window.testDeletes'), [song.id, song.id.replace(/1$/, '2')]);
  assert.equal(await evaluate('window.testBatchRequests.length'), 1);
  assert.equal(await evaluate('state.songs[0].title'), 'Unselected song');
  assert.equal(await evaluate('state.selectedSongs.size'), 0);
  // A rejected batch changes no selected maps; retain selections after refresh.
  await evaluate("window.testSongs=[...structuredClone(window.testOriginalSongs),{...window.testOriginalSongs[0],id:'bsd_additive_000000000000000000000003',title:'Last song'}];window.testDeletes=[];window.testDeleteError=window.testOriginalSongs[1].id;loadLibrary()");
  await until("document.querySelectorAll('#installed .card').length===3&&!state.libraryLoading");
  await evaluate("document.getElementById('select-all-songs').click();document.getElementById('remove-selected').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("!state.removing&&window.testDeletes.length===3");
  assert.equal(await evaluate('state.songs.length'), 3);
  assert.equal(await evaluate('state.selectedSongs.size'), 3);
  assert.equal(await evaluate("document.getElementById('notice-message').textContent.includes('fixture removal failed')"), true);
  // Selection is pruned against fresh manifests, never silently retargeted.
  await evaluate("window.testDeleteError='';window.testSongs=window.testSongs.slice(2);loadLibrary()");
  await until("!state.libraryLoading&&state.songs.length===1");
  assert.equal(await evaluate('state.selectedSongs.size'), 1);
  await evaluate("document.querySelector('[data-tab=settings]').click()");
  // Test uses unsaved typed address, never the saved target/library/setup path.
  await evaluate("window.libraryReadsBeforeTest=window.testLibraryReads;document.getElementById('ip').value=' 192.0.2.9 ';window.testConnectionDelay=true;document.getElementById('test-connection').click()");
  await until("window.testAddressRequests?.length===1&&document.getElementById('test-connection').disabled&&window.testResolveConnection");
  assert.deepEqual(await evaluate('window.testAddressRequests'),[{ip:'192.0.2.9'}]);
  assert.equal(await evaluate("!window.testSavedRequests&&window.testLibraryReads===window.libraryReadsBeforeTest"),true);
  await evaluate("window.testConnectionDelay=false;window.testResolveConnection()");
  await until("!document.getElementById('test-connection').disabled&&document.getElementById('notice-message').textContent.includes('192.0.2.9:2121')");
  await evaluate("document.getElementById('ip').value='192.0.2.9:2121';document.getElementById('test-connection').click()");
  await until("window.testAddressRequests.length===2&&!document.getElementById('test-connection').disabled&&document.getElementById('notice-message').textContent.includes('without :2121')");
  await evaluate("document.getElementById('ip').value='192.0.2.10';window.testConnectionError=true;document.getElementById('test-connection').click()");
  await until("window.testAddressRequests.length===3&&!document.getElementById('test-connection').disabled&&document.getElementById('notice-message').textContent.includes('fixture FTP refused')");
  assert.equal(await evaluate("!window.testSavedRequests&&window.testLibraryReads===window.libraryReadsBeforeTest"),true);
  await evaluate("window.testConnectionError=false;document.getElementById('connection').requestSubmit()");
  await until("window.testSavedAddress==='192.0.2.10'");
  async function checkSettingsLayout(mobile) {
    const boxes = await evaluate(`(()=>{
      const box = element => {const r=element.getBoundingClientRect();return {left:r.left,right:r.right,top:r.top,bottom:r.bottom,width:r.width,height:r.height}};
      return {connection:box(document.getElementById('connection')),updates:box(document.getElementById('release-settings')),plugins:box(document.getElementById('plugin-settings')),viewport:innerWidth,overflow:document.documentElement.scrollWidth>innerWidth};
    })()`);
    assert(Math.abs(boxes.connection.left-boxes.updates.left)<1);
    assert(Math.abs(boxes.connection.width-boxes.updates.width)<1);
    assert(Math.abs(boxes.updates.top-boxes.connection.bottom-20)<1, 'Updates immediately below connection, not beneath the plugin column');
    assert(boxes.connection.height<500, 'Connection card must remain content-sized');
    assert.equal(boxes.overflow,false);
    if (mobile) {
      assert(boxes.plugins.top>=boxes.updates.bottom, 'Mobile columns stack without overlap');
      assert.equal(await evaluate("(()=>{const [a,b]=[...document.querySelectorAll('#connection button')].map(e=>e.getBoundingClientRect());return Math.abs(a.left-b.left)<1&&Math.abs(a.right-b.right)<1&&b.top-a.bottom>=8})()"),true,'Stacked buttons align with a gap');
    }
    else {
      assert(boxes.plugins.left>boxes.connection.right);
      assert(Math.abs(boxes.plugins.top-boxes.connection.top)<1);
    }
    for (const box of [boxes.connection,boxes.updates,boxes.plugins]) assert(box.left>=0&&box.right<=boxes.viewport);
    await evaluate("document.querySelector('main').scrollTop=0;scrollTo(0,0)");
    const screenshot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/settings-'+(mobile?'mobile':'desktop')+'.png',Buffer.from(screenshot.data,'base64'));
  }
  await checkSettingsLayout(false);
  // Phone access is off until asked for; the code and QR appear only while it is on.
  assert.deepEqual(await evaluate("window.testPhoneCalls||[]"), []);
  assert.equal(await evaluate("document.getElementById('phone-pairing').hidden&&document.getElementById('phone-qr').childElementCount===0"), true);
  await evaluate("document.getElementById('phone-toggle').click()");
  await until("document.getElementById('phone-code').textContent==='ABCD-2345'&&document.querySelector('#phone-qr svg')!==null");
  assert.equal(await evaluate("document.getElementById('phone-toggle').textContent"), 'Turn off phone access');
  for (const [width,height] of [[1440,1100],[390,844]]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<720});
    await evaluate("document.getElementById('dismiss-notice').click();document.getElementById('phone-settings').scrollIntoView({block:'start'})");
    assert.equal(await evaluate("document.documentElement.scrollWidth<=innerWidth+1&&document.getElementById('phone-qr').getBoundingClientRect().width>=150"), true);
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/phone-access-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1100,deviceScaleFactor:1,mobile:false});
  // A finished pairing shows up without touching the page, uses up the code, and can be signed out.
  await evaluate("Object.assign(window.testPhone,{code:'',qr:'',phones:[{id:'p1',name:'<b>iPhone</b>',paired:Date.now()/1000}]})");
  await until("document.querySelectorAll('#phone-list li').length===1&&document.getElementById('phone-code').textContent===''");
  assert.equal(await evaluate("document.querySelectorAll('#phone-list b').length===0&&document.getElementById('phone-qr').childElementCount===0"), true);
  await evaluate("document.querySelector('#phone-list button').click()");
  await until("document.querySelectorAll('#phone-list li').length===0");
  await evaluate("document.getElementById('phone-toggle').click()");
  await until("document.getElementById('phone-pairing').hidden&&!document.getElementById('phone-toggle').disabled");
  assert.deepEqual(await evaluate("window.testPhoneCalls"), ['enable', 'forget', 'disable']);
  await evaluate("document.getElementById('check-plugin-version').click()");
  await until("document.getElementById('plugin-version').textContent.includes('Installed: 0.8068')");
  assert.equal(await evaluate("document.getElementById('plugin-version').textContent.includes('8-song profile')"),true);
  assert.equal(await evaluate("document.getElementById('plugin-version').textContent.includes('Available: 0.8071')"),true);

  assert.equal(await evaluate("document.querySelector('aside #theme')"), null);
  assert.equal(await evaluate("document.querySelector('aside').textContent.includes('Local companion')"),false);
  await evaluate("document.getElementById('check-extras-version').click()");
  await until("document.getElementById('extras-version').textContent.includes('Installed: 0.0008')");
  await evaluate("document.getElementById('deploy-extras').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.querySelector('#confirm-action [value=cancel]').click()");
  // The close event is queued: wait for the real confirmation guard to clear
  // before asking to reopen, rather than racing the browser's dialog lifecycle.
  await until("!state.confirming&&!document.getElementById('confirm-action').open");
  assert.deepEqual(await evaluate('window.testPluginWrites'),[]);
  await evaluate("document.getElementById('deploy-extras').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("window.testPluginWrites.length===1");
  assert.deepEqual(await evaluate('window.testPluginWrites'),['bundled-extras']);
  await evaluate("document.getElementById('check-updates').click()");
  await until("document.getElementById('updates').textContent.includes('latest 0.1.14 (update available)')");
  assert.equal(await evaluate("document.getElementById('updates').textContent.includes('app: bundled 0.1.13, latest 0.1.14')"),true);
  await evaluate("window.testUpdateOffline=true;document.getElementById('check-updates').click()");
  await until("document.getElementById('updates').textContent.includes('does not mean up to date')");
  await evaluate("document.getElementById('release-extras').click()");
  await until("document.getElementById('confirm-action').open");
  await evaluate("document.getElementById('confirm-accept').click()");
  await until("window.testPluginWrites.length===2");
  assert.deepEqual(await evaluate('window.testPluginWrites'),['bundled-extras','extras']);
  // Wheel repeatedly into both scroll limits; sidebar geometry must not follow.
  const asideTop=await evaluate("document.querySelector('aside').getBoundingClientRect().top");
  await evaluate("document.getElementById('theme-settings').scrollIntoView({block:'center'})");
  for(const deltaY of [2000,2000,-4000,-4000]) {
    await send('Input.dispatchMouseEvent',{type:'mouseWheel',x:1000,y:400,deltaX:0,deltaY});
    await new Promise(resolve=>setTimeout(resolve,80));
    assert.equal(await evaluate("document.querySelector('aside').getBoundingClientRect().top"),asideTop);
    assert.equal(await evaluate('scrollY'),0);
  }
  assert.equal(await evaluate("document.getElementById('ip').value"), '192.0.2.10');
  await evaluate(`window.testProgress={job:{id:'1793030351128670239',exit_code:null,cancelled:false},running:true,index:4,lines:['   Project: /private/project','[additive] Retaining 3 library entries; unrelated map files are not audited.','[additive] Validating and converting map/audio...','[additive] Import refused: fixture error']}`);
  await until("state.jobId==='1793030351128670239'");
  assert.equal(await evaluate("document.getElementById('log').textContent.includes('Project:')||document.getElementById('log').textContent.includes('[additive]')||document.getElementById('log').textContent.includes('Retaining 3')"), false);
  assert.equal(await evaluate("state.rawLog.includes('/private/project')"), true);
  assert.equal(await evaluate("document.querySelectorAll('#diagnostics pre').length"), 1);
  assert.equal(await evaluate("document.querySelector('#raw-log')"), null);
  await checkInstallationLog();
  assert.equal(await evaluate("document.getElementById('downloads').open"), false);
  await evaluate("window.testQueue.error=true;window.testQueue.message='Queue could not start: fixture error'");
  await until("document.getElementById('download-activity').classList.contains('failed')");
  assert.equal(await evaluate("document.getElementById('downloads').open"), false);
  assert.equal(await evaluate("document.getElementById('open-downloads').getAttribute('aria-label').includes('attention needed')"), true);
  await evaluate("window.testQueue.error=false;window.testQueue.history=[{id:'retry-failed',map_id:'a123',title:'Failed <img src=x>',status:'failed',error:'Import refused: fixture'}]");
  await until("document.querySelector('[data-queue-retry]')!==null");
  assert.equal(await evaluate("document.querySelectorAll('#queue-history img').length"),0);
  await evaluate("document.getElementById('open-downloads').click();document.querySelector('[data-queue-retry]').click()");
  await until("window.testQueue.pending.some(e=>e.map_id==='a123')");
  assert.equal(await evaluate("window.testQueue.pending.find(e=>e.map_id==='a123').title"),'Failed <img src=x>');
  assert.equal(await evaluate("document.querySelector('[data-queue-retry]').disabled"),true);
  assert.equal(await evaluate("window.testQueue.paused"),true);
  await evaluate("document.getElementById('queue-clear').click();document.getElementById('close-downloads').click()");
  await evaluate("window.testProgress={job:{id:'1793030351128670240',exit_code:0,cancelled:false},running:false,index:1,lines:['[additive] Complete']};window.testQueue.message='Queue finished.'");
  await until("state.jobId==='1793030351128670240'&&document.getElementById('log').textContent==='Complete\\n'");
  assert.equal(await evaluate("document.getElementById('log-title').textContent"),'Last installation log');
  for (const mode of ['light', 'dark']) {
    await evaluate(`document.documentElement.dataset.theme='${mode}';document.getElementById('deploy-plugin').scrollIntoView({block:'center'})`);
    const box = await evaluate("(()=>{const r=document.getElementById('deploy-plugin').getBoundingClientRect();return {x:r.x+r.width/2,y:r.y+r.height/2}})()");
    await send('Input.dispatchMouseEvent', { type: 'mouseMoved', ...box });
    await new Promise(resolve => setTimeout(resolve, 250));
    const style = await evaluate("(()=>{const s=getComputedStyle(document.getElementById('deploy-plugin'));return {fg:s.color,bg:s.backgroundColor}})()");
    const a = luminance(style.fg), b = luminance(style.bg), ratio = (Math.max(a, b) + .05) / (Math.min(a, b) + .05);
    assert(ratio >= 4.5, `${mode} primary hover contrast ${ratio}`); contrast.push({ theme: mode, ratio, ...style });
    await evaluate("document.querySelector('[data-tab=discover]').click();scrollTo(0,0)");
    await evaluate("notify('Preview unavailable. Check your connection and try again.')");
    const shot = await send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false });
    await writeFile(output + '/desktop-' + mode + '.png', Buffer.from(shot.data, 'base64'));
    await evaluate("document.getElementById('open-downloads').click()");
    const downloadShot = await send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false });
    await writeFile(output + '/downloads-' + mode + '.png', Buffer.from(downloadShot.data, 'base64'));
    await evaluate("document.getElementById('close-downloads').click();document.querySelector('[data-tab=settings]').click()");
  }
  await send('Emulation.setDeviceMetricsOverride', { width: 390, height: 844, deviceScaleFactor: 1, mobile: true });
  await evaluate("document.querySelector('[data-tab=discover]').click();scrollTo(0,0)");
  await until('document.documentElement.scrollWidth<=innerWidth');
  // Four equal, thumb-sized tabs stay at the bottom edge while the page scrolls behind them.
  assert.deepEqual(await evaluate("(()=>{const b=[...document.querySelectorAll('aside button')].filter(e=>e.offsetParent).map(e=>e.getBoundingClientRect()),a=document.querySelector('aside').getBoundingClientRect();return {count:b.length,row:b.every(r=>Math.abs(r.top-b[0].top)<1),size:b.every(r=>r.height>=48&&r.width>=80),bottom:Math.abs(a.bottom-innerHeight)<1}})()"), {count:4,row:true,size:true,bottom:true});
  assert.equal(await evaluate("[...document.querySelectorAll('input:not([type=checkbox]),select')].every(e=>parseFloat(getComputedStyle(e).fontSize)>=16)"), true, 'iOS zooms into smaller fields');
  const shot = await send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false });
  await writeFile(output + '/mobile-dark.png', Buffer.from(shot.data, 'base64'));
  await evaluate("document.getElementById('open-downloads').click()");
  assert.equal(await evaluate("document.getElementById('downloads').getBoundingClientRect().width<=innerWidth"), true);
  await evaluate("window.testQueue.history=Array.from({length:80},(_,i)=>({id:'mobile-history-'+i,map_id:'abc',title:'History '+i,status:'complete'}));document.getElementById('toggle-log').click();document.getElementById('downloads').scrollTop=0");
  await until("document.querySelectorAll('#queue-history li').length===80");
  assert.equal(await evaluate("(()=>{const r=document.getElementById('toggle-log').getBoundingClientRect();return r.top>=0&&r.bottom<=innerHeight&&document.getElementById('log').clientHeight<=281})()"),true);
  const mobileDialog = await send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false });
  await writeFile(output + '/downloads-mobile.png', Buffer.from(mobileDialog.data, 'base64'));
  await evaluate("document.getElementById('close-downloads').click()");
  await checkDownloadsModal();
  await evaluate("showDetails(0)");
  await checkDetailsBackdrop();
  await evaluate("document.querySelector('[data-tab=settings]').click();scrollTo(0,0)");
  await checkSettingsLayout(true);
  await evaluate("document.querySelector('[data-tab=library]').click();scrollTo(0,0)");
  assert.equal(await evaluate('document.documentElement.scrollWidth<=innerWidth'), true);
  await evaluate("notify('Removal stopped: one map needs attention. Review Downloads and retry when ready.')");
  const libraryMobile = await send('Page.captureScreenshot', {format:'png',captureBeyondViewport:false});
  await writeFile(output + '/library-mobile.png', Buffer.from(libraryMobile.data,'base64'));
  assert.deepEqual(errors, []);
  await evaluate("setTab('discover')");
  assert.equal(await evaluate("document.getElementById('discover').hidden"),false);
  assert.equal(await evaluate("document.getElementById('results').nextElementSibling===document.getElementById('pagination')"),true);
  assert.equal(await evaluate("(()=>{const p=document.getElementById('pagination').getBoundingClientRect(),r=document.getElementById('results').getBoundingClientRect(),a=document.getElementById('previous').getBoundingClientRect(),b=document.getElementById('next').getBoundingClientRect();return r.width>0&&p.top>=r.bottom&&Math.abs(a.top-b.top)<1&&a.right<b.left})()"),true);
  for(const width of [1440,390]) {
    await send('Emulation.setDeviceMetricsOverride',{width,height:width===390?844:1100,deviceScaleFactor:1,mobile:width<720});
    await evaluate("document.getElementById('dismiss-notice').click();document.querySelector('.filters').scrollIntoView({block:'center'})");
    assert.equal(await evaluate("(()=>{const input=document.getElementById('hide-incompatible'),label=input.closest('label'),a=input.getBoundingClientRect(),b=label.getBoundingClientRect();return getComputedStyle(label).display==='flex'&&a.width===18&&a.height===18&&b.height>=44&&Math.abs(a.top+a.height/2-b.top-b.height/2)<1&&document.documentElement.scrollWidth<=innerWidth+1})()"),true);
    const shot=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:false});
    await writeFile(output+'/compatibility-filter-'+width+'.png',Buffer.from(shot.data,'base64'));
  }
  await send('Page.addScriptToEvaluateOnNewDocument',{source:"window.testQueue.history=[{id:'old-success',status:'complete',title:'Previously installed'}]"});
  await send('Page.navigate',{url:app+'#setup'});
  await send('Page.reload',{ignoreCache:true});
  await until("!window.testSetupReady&&window.testQueue?.history[0]?.id==='old-success'&&document.querySelectorAll('#results .card').length===1&&!document.getElementById('discover').hidden");
  assert.equal(await evaluate("window.testSetupReady||false"),false);
  assert.deepEqual(await evaluate("window.testSetupCalls||[]"),[]);
  await send('Page.addScriptToEvaluateOnNewDocument',{source:"window.testSetupRequested=true"});
  await send('Page.navigate',{url:app+'#discover'});
  await send('Page.reload',{ignoreCache:true});
  await until("window.testSetupRequested&&document.querySelectorAll('#results .card').length===1&&!document.getElementById('setup').hidden");
  assert.equal(await evaluate("window.testQueue.history[0].status==='complete'&&!window.testSetupReady"),true);
  assert.deepEqual(await evaluate("window.testSetupCalls||[]"),[]);
  assert.deepEqual(errors,[]);
  console.log(JSON.stringify({ ok: true, viewport: '1440x1100 + 390x844', checks: ['minimal header/brand', 'escaped metadata', 'cover click preview start/stop', 'library cover retry without search cache', 'new and legacy map information without library playback controls', 'visible paused-queue removal guard', 'compression-test removal and single-request selected-only batch removal', 'batch failure retains maps and refreshes selection', 'aligned 18px checkbox and 44px label on desktop/mobile', 'older completed profiles skip setup but pending restoration always forces setup', 'known-incompatible filter and exact-revision archive wall check', 'opt-in whole-card/keyboard library selection', 'metadata compatibility hints, vote counts and relative dates', 'quiet sidebar queue, failed-map Retry and popup', 'active/last log before80history entries, bounded desktop/mobile scroll, follow/pause/jump with no focus or page-scroll theft', 'solid dismissible bottom toast without reflow/focus theft', 'Downloads/details outside-click dismissal, padding/drag/cancel guards desktop/mobile', 'in-page confirmation/accept/cancel/Escape', 'primary button hover contrast', 'read-only binary plugin version and registration check', 'Extras/version and explicit confirmed bundled/release installation (mock writes only)', 'official updates/offline state', 'sidebar stable under repeated wheel scrolling', 'compact connection + Updates columns on desktop and mobile', 'settings', 'no horizontal overflow', 'no JS exceptions'], contrast, consoleWrites: false, api: 'offline fixtures', screenshots: output }, null, 2));
} finally {
  clearInterval(keepAlive);
  socket.close(); await fetch(cdp + '/json/close/' + page.id);
}
