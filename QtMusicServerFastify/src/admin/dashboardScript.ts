export const dashboardScript = String.raw`'use strict';
const $=id=>document.getElementById(id);
const esc=t=>String(t??'').replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;').replaceAll("'","&#39;");
const paths={
 moon:'M20.7 13A9 9 0 0 1 11 3.3 9 9 0 1 0 20.7 13Z',
 sun:'M17 12a5 5 0 1 1-10 0 5 5 0 1 1 10 0M12 2v2M12 20v2M2 12h2M20 12h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1',
 search:'M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0m-2 5 6 6',
 play:'M7 4v16l13-8Z',
 home:'M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h7v7h-7z',
 music:'M8 18V5L21 2v13M8 9l13-3M8 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0M21 15a3 3 0 1 1-6 0a3 3 0 1 1 6 0',
 upload:'M4 8v12h16V8M8 7l4-4 4 4M12 3v12',
 devices:'M15 15H2V3h18v5M7 19h5M9 15v4M15 10h7v11h-7z',
 cache:'M3 6a9 3.5 0 1 0 18 0a9 3.5 0 1 0-18 0M3 6v12a9 3.5 0 0 0 18 0V6M3 12a9 3.5 0 0 0 18 0',
 refresh:'M20 8a9 9 0 0 0-16 0M20 3v5h-5M4 16a9 9 0 0 0 16 0M4 21v-5h5',
 scan:'M3 8V4h5M16 4h5v4M3 16v4h5M21 16v4h-5M2 12h20',
 shield:'M12 2L3 6v6q0 6 9 10q9-4 9-10V6zM8 12l3 3 5-6',
 right:'M9 5l7 7-7 7',plus:'M5 12h14M12 5v14'
};
const icon=k=>'<svg class="ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" stroke-linecap="round" aria-hidden="true"><path d="'+paths[k]+'"/></svg>';
document.querySelectorAll('[data-icon]').forEach(el=>el.innerHTML=icon(el.dataset.icon));
const prefersDark=matchMedia('(prefers-color-scheme:dark)');
const root=document.documentElement;
const dark=()=>root.dataset.theme?root.dataset.theme==='dark':prefersDark.matches;
function themeButton(){
 const text=dark()?'切换到浅色':'切换到深色';
 $('theme').title=text;
 $('theme').setAttribute('aria-label',text);
 $('theme').innerHTML=icon(dark()?'sun':'moon');
}
prefersDark.addEventListener('change',themeButton);
themeButton();
const pages={home:'曲库总览',music:'音乐曲库',upload:'上传审核',devices:'设备管理',cache:'转码缓存'};
const num=n=>Number(n||0).toLocaleString('zh-CN');
const date=n=>{const t=new Date(n);return !n||!isFinite(t.getTime())?'暂无记录':t.toLocaleString('zh-CN',{month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',hour12:false})};
function size(n){let i=0;while(n>=1024&&i<4){n/=1024;i++}return (Number.isInteger(n)?n:n.toFixed(1))+' '+['B','KB','MB','GB','TB'][i]}
const btn=(action,text,kind='soft',id='')=>'<button class="'+kind+'" data-action="'+action+'" data-id="'+esc(id)+'">'+text+'</button>';
const tile=(type,color='')=>'<span class="tile '+color+'">'+icon(type)+'</span>';
const empty=(key,text)=>'<div class="empty">'+icon(key)+'<p>'+text+'</p></div>';
let route='home',offset=0,query='',seq=0,visit=0,snapshot,timer,toastTimer,pendingAction,deviceRows=[],items=[],busy=false;
const perPage=18;
function notify(message){$('toast').textContent=message;$('toast').hidden=false;clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('toast').hidden=true,3800)}
async function api(path,body){
 const opts=body?{method:'POST',headers:{'x-qtmusic-csrf':csrf,'Content-Type':'application/json'},body:JSON.stringify(body)}:{};
 const r=await fetch('/api/'+path,opts);
 const result=await r.json().catch(()=>({}));
 if(!r.ok)throw Error(r.status===403?'设备验证失败，请从本机启动器重新打开。':r.status===502?'连接中断，请检查管理服务或隧道。':r.status===404?'记录已变化，请刷新。':result.message||'请求失败，请稍后重试。');
 return result.payload;
}
let navRoute,navCount;
function nav(){
 const pending=snapshot?.pending??0;
 if(navRoute===route&&navCount===pending)return;
 const nav=document.querySelector('nav');
 const focused=nav.contains(document.activeElement)?document.activeElement.hash:null;
 navRoute=route;navCount=pending;
 nav.innerHTML=Object.entries(pages).map(([key,name],i)=>
 (i===0?'<label>工作区</label>':i===3?'<label>服务器</label>':'')+'<a href="#'+key+'" '+(route===key?'aria-current="page"':'')+'>'+icon(key)+name+
 (key==='upload'&&snapshot?.pending?'<em>'+num(snapshot.pending)+'</em>':'')+'</a>').join('');
 if(focused)Array.from(nav.querySelectorAll('a')).find(a=>a.hash===focused)?.focus({preventScroll:true});
}
const palette=['#73e4c4','#ffc477','#fc8e73','#97bbfc','#d5aafa','#e8e6b3','#5ba7cf','#feb4ce','#94cdb0'];
function disc(lib){
 let sum=0,arcs='';
 lib.formats.forEach((f,i)=>{
  const share=f.count/Math.max(1,lib.total)*100;
  arcs+='<circle data-slice="'+i+'" r="145" pathLength="100" fill="none" stroke="'+palette[i%palette.length]+'" stroke-width="10" stroke-dasharray="'+Math.max(.05,share-.5)+' 100" stroke-dashoffset="'+(-sum)+'"><title>'+esc(f.quality.toUpperCase())+' · '+num(f.count)+' 首</title></circle>';
  sum+=share;
 });
 let grooves='';
 for(let i=56;i<139;i+=4)grooves+='<circle r="'+i+'" stroke="#afafba" stroke-width=".8" stroke-opacity="'+(i%5===0?.41:.19)+'" fill="none"/>';
 return '<svg class="disc" viewBox="-170 -170 340 340" role="img" aria-label="唱片外圈按音频格式显示曲目占比">'+
 '<defs><linearGradient id="shine" x1="0" y1="0" x2="1" y2=".5"><stop stop-color="#313135"/><stop offset=".38" stop-color="#16171f"/><stop offset=".55" stop-color="#494852"/><stop offset=".75" stop-color="#18191e"/><stop offset="1" stop-color="#282632"/></linearGradient></defs>'+
 '<circle r="164" fill="#17191f"/><circle r="161" fill="url(#shine)" stroke="#84818b"/><circle r="155" stroke="#908f99" stroke-dasharray="1 5" stroke-width="3" fill="none"/>'+grooves+'<g class="rings" transform="rotate(-90)">'+arcs+'</g>'+
 '<g class="label-spin"><circle r="52" fill="#bd5539"/><path d="M-51 6h102a51 51 0 0 1-102 0" fill="#eb8259"/><circle r="46" fill="none" stroke="#ffd69a"/><circle r="15" fill="#943521"/><circle r="6" fill="#ffeace"/><g fill="#fff9d5" text-anchor="middle" font-family="Georgia,serif" font-weight="bold"><text y="-22" font-size="13">QtMusic</text><text y="32" font-size="8" letter-spacing="2">STEREO</text></g></g>'+
 '<g transform="translate(110 -108) rotate(16)" stroke-linejoin="round" stroke-linecap="round"><path d="M2 7v102l-32 42" stroke="#0006" stroke-width="11" fill="none"/><path d="M0 0v107l-32 40" stroke="#f6d091" stroke-width="6" fill="none"/><circle r="13" fill="#4e4841" stroke="#ffdc9f" stroke-width="3"/><rect x="-42" y="140" width="24" height="13" rx="3" transform="rotate(-46 -30 146)" fill="#ca5735" stroke="#ffe2af" stroke-width="2"/></g></svg>';
}
function libraryArt(l){
 const metric=(n,label)=>'<div><small>'+label+'</small><strong>'+n+'</strong></div>';
 const legend=l.formats.map((f,i)=>'<button type="button" data-format="'+i+'" aria-label="'+esc(f.quality.toUpperCase())+' · '+num(f.count)+' 首"><i style="--dot:'+palette[i%palette.length]+'"></i>'+esc(f.quality.toUpperCase())+' '+(100*f.count/Math.max(l.total,1)).toFixed(1)+'%</button>').join('');
 return $('landscape').innerHTML+disc(l)+'<div class="artTitle"><p>曲库总量</p><div class="big">'+num(l.total)+'<b>首歌曲</b></div>'+
 '<div class="legend">'+legend+'</div></div>'+
 '<div class="numbers">'+metric(num(l.artists),'艺术家')+metric(num(l.albums),'专辑')+metric(size(l.bytes),'音频大小')+'</div>';
}
function highlightFormat(button,active){
 const hero=button.closest('.hero');
 if(!hero)return;
 const segment=hero.querySelector('[data-slice="'+button.dataset.format+'"]');
 hero.classList.toggle('inspecting',active);
 segment?.classList.toggle('lit',active);
 const label=hero.querySelector('.artTitle p');
 label.textContent=active ? button.getAttribute('aria-label') : '曲库总量';
}
for(const type of ['pointerover','pointerout','focusin','focusout','click']){
 document.addEventListener(type,e=>{
  const button=e.target.closest('button[data-format]');
  if(!button||(e.relatedTarget instanceof Node&&button.contains(e.relatedTarget)))return;
  if(type==='click')button.focus({preventScroll:true});
  const active=type==='pointerover'||type==='focusin'||type==='click';
  if(!active && type==='pointerout'){
  const focused=document.activeElement.closest('button[data-format]');
  if(focused){
   for(const lit of document.querySelectorAll('.rings .lit'))lit.classList.remove('lit');
   highlightFormat(focused,true);return;
  }
 }
  for(const lit of document.querySelectorAll('.rings .lit'))lit.classList.remove('lit');
  highlightFormat(button,active);
 });
}
function cover(t){
 const pairs=[['#9ddbeb','#355e81'],['#f6c689','#ab6255'],['#b3e4cd','#326c74'],['#c6b6f0','#565999'],['#93b4fc','#495692']];
 const seed=Array.from(t.title+t.artist).reduce((n,c)=>(n*31+c.charCodeAt(0))>>>0,0);
 const [sky,land]=pairs[seed%pairs.length];
 return '<svg class="cover" viewBox="0 0 44 44" aria-hidden="true"><rect width="44" height="44" fill="'+sky+'"/><circle cx="'+(10+seed%24)+'" cy="14" r="7" fill="#fff4da"/><path d="M0 30L'+seed%33+' 14L44 32V44H0Z" fill="'+land+'" opacity=".5"/><path d="M0 36L'+(18+seed%25)+' 21L44 28V44H0Z" fill="'+land+'"/><path d="M0 38q12 -6 44 1" fill="none" stroke="white" opacity=".4"/></svg>';
}
function songs(rows,recent=false){
 if(!rows.length)return empty('music',query?'没有匹配的歌曲，换个关键词试试。':'曲库为空。将音频放入服务器音乐目录后，点击扫描曲库。');
 return '<div class="line col"><div>歌曲 / 艺术家</div><div>格式</div><span>文件大小</span>'+(recent?'':'<span class="extra">入库更新</span>')+'</div>'+
 rows.map(t=>'<div class="line"><div class="song">'+cover(t)+'<div class="data"><strong title="'+esc(t.title)+'">'+esc(t.title)+'</strong><small>'+esc(t.artist||'未知艺术家')+(t.album?' · '+esc(t.album):'')+'</small></div></div><div><span class="badge">'+esc(t.quality.toUpperCase())+'</span></div><span>'+size(t.fileSize)+'</span>'+(recent?'':'<span class="extra">'+date(t.updatedAt)+'</span>')+'</div>').join('');
}
function title(sub,actions=''){return '<div class="between title"><div><h1>'+pages[route]+'</h1><p>'+sub+'</p></div>'+actions+'</div>'}
function scanCard(s){
 const r=s.result||{};
 const stat=(n,k)=>'<div><small>'+k+'</small><b>'+num(n)+'</b></div>';
 return '<div class="panelHead"><h2>曲库扫描</h2><span class="ok '+(s.running?'working':s.lastScanError?'bad':'')+'">'+(s.running?'扫描中':s.lastScanError?'上次失败':s.lastScanAt?'已完成':'待扫描')+'</span></div>'+
 '<div><div class="between"><strong class="metric">'+num(s.inspected)+' <small style="display:inline">个文件</small></strong><small>'+num(s.durationMs)+' ms</small></div>'+
 '<progress '+(s.running?'':s.lastScanAt?'value="1" max="1"':'value="0" max="1"')+' aria-label="扫描进度"></progress><p>'+(s.lastScanError?esc(s.lastScanError):'复用 '+num(s.reused)+' 首 · 计算指纹 '+num(s.hashed)+' 首')+'</p></div>'+
 '<div class="stats">'+stat(r.inserted,'新增')+stat(r.updated,'更新')+stat(r.removed,'移除')+'</div>';
}
function dashboard(o){
 const task=(key,cls,desc,value)=>'<a class="task" href="#'+key+'">'+tile(key,cls)+'<div><strong>'+pages[key]+'</strong><small>'+desc+'</small></div><b id="count-'+key+'">'+value+'</b>'+icon('right')+'</a>';
 return title('<span id="lastScan">上次扫描  '+date(o.scan.lastScanAt)+'</span>',btn('scan',icon('scan')+'扫描曲库','primary'))+
 '<div class="grid"><div class="hero" id="overviewArt">'+libraryArt(o.library)+'</div>'+
 '<div class="panel scan" id="scanPanel">'+scanCard(o.scan)+'</div>'+
 '<div class="panel recent"><div class="panelHead"><h2>最近入库</h2>'+btn('library','查看曲库 '+icon('right'),'link')+'</div><div id="recentRows">'+songs(o.recent,true)+'</div></div>'+
 '<div class="stack"><div class="panel"><div class="panelHead"><h2>服务概况</h2></div>'+task('upload','amber','待处理文件',num(o.pending))+task('devices','blue','已授权设备',num(o.devices))+task('cache','','已用空间',size(o.cache.bytes))+'</div>'+
 '<div class="panel pair"><div class="panelHead"><h2>连接新设备</h2></div><p>在手机或电脑上输入配对码，有效期 5 分钟。</p>'+btn('pair',icon('plus')+'生成配对码','soft')+'</div></div></div>';
}
function pager(total){
 return '<div class="pager"><small>'+num(total)+' 条 · 第 '+(1+Math.floor(offset/perPage))+' 页</small>'+
 (offset?btn('prev','上一页'):'')+(offset+perPage<total?btn('next','下一页'):'')+'</div>';
}
function entry(primary,second,actions){
 return '<div class="action"><div class="data"><strong title="'+esc(primary)+'">'+esc(primary)+'</strong><small>'+esc(second)+'</small></div><div class="buttons">'+actions+'</div></div>';
}
function subpage(o){
 if(route==='music')return title('共 '+num(o.total)+' 首 · 版本 '+num(o.revision),btn('verify','完整校验'))+
 '<div class="panel"><form id="find" class="search">'+icon('search')+'<input type="search" aria-label="搜索音乐" maxlength="160" placeholder="搜索歌名、艺术家或专辑" value="'+esc(query)+'"><button type="submit">搜索</button>'+(query?btn('reset','清空'):'')+'</form>'+songs(o.tracks)+pager(o.total)+'</div>';
 if(route==='upload'){
   items=o.items;
   return title('待处理 '+num(o.total)+' 首 · 通过后自动加入曲库')+'<div class="panel">'+(items.map(u=>entry(u.originalName,
    u.username+' · '+size(u.size)+' · '+date(u.createdAt)+(u.status==='pending_review'?'':' · 上次操作失败'),
    btn('listen',icon('play')+'试听','soft',u.uploadId)+(u.status==='pending_review'?btn('reject','驳回','danger',u.uploadId)+btn('approve','通过','primary',u.uploadId):btn('retry','重试','primary',u.uploadId)))).join('')||empty('upload','暂无待审核文件。'))+pager(o.total)+'</div>';
 }
 if(route==='devices'){
  deviceRows=o.devices;
  return title('配对与访问权限',btn('pair','生成配对码','primary'))+'<div class="grid"><div class="panel"><div class="panelHead"><h2>配对设备</h2></div>'+
   (deviceRows.slice(offset,offset+perPage).map(d=>entry(d.displayName||d.deviceId,'上次访问 '+date(d.lastSeenAtMs),d.revokedAtMs?'<small>已撤销</small>':btn('revoke','撤销访问','danger',d.deviceId))).join('')||empty('devices','还没有配对设备。'))+pager(deviceRows.length)+'</div><div class="panel info">'+$('identity').innerHTML+btn('bootstrap','查看初始化码')+'</div></div>';
 }
 return title((o.enabled?'转码服务可用':'转码工具未就绪')+' · 共 '+num(o.total)+' 个缓存文件')+'<div class="panel">'+
 (o.artifacts.map(a=>entry(a.mediaId,a.profile+' · '+size(a.fileSize)+' · '+date(a.lastAccessedAt),btn(a.pinned?'unpin':'pin',a.pinned?'取消固定':'固定缓存','soft',a.artifactKey))).join('')||empty('cache','播放转码音频后，缓存记录将出现在这里。'))+pager(o.total)+'</div>';
}

function schedule(ms){
 clearTimeout(timer);
 timer=setTimeout(()=>{
  if(document.hidden||$('dialog').open||busy){schedule(2000);return;}
  load(true);
 },ms);
}
const changed=(a,b)=>JSON.stringify(a)!==JSON.stringify(b);
// Keep interactive DOM nodes alive during polling. A scan should not reset focus,
// interrupt the record, scroll the song list, or reopen a dismissed dialog.
function updateHome(previous,o){
 if(changed(previous.library,o.library))$('overviewArt').innerHTML=libraryArt(o.library);
 if(changed(previous.scan,o.scan)){
  $('scanPanel').innerHTML=scanCard(o.scan);
  $('lastScan').textContent='上次扫描  '+date(o.scan.lastScanAt);
 }
 if(changed(previous.recent,o.recent))$('recentRows').innerHTML=songs(o.recent,true);
 for(const [key,value] of Object.entries({upload:num(o.pending),devices:num(o.devices),cache:size(o.cache.bytes)})){
   const node=$('count-'+key);
   if(node.textContent!==value)node.textContent=value;
 }
}
async function load(silent=false,nextOffset=offset,nextQuery=query){
 const id=++seq;
 clearTimeout(timer);
 nav();
 const main=$('content');
 if(!silent)main.setAttribute('aria-busy','true');
 main.inert=main.dataset.page!==route;
 try{
  const target={music:'library',upload:'uploads',devices:'devices',cache:'representations'}[route];
  const [overview,rows]=await Promise.all([api('overview'),target?api(target+'?limit='+perPage+'&offset='+nextOffset+'&q='+encodeURIComponent(nextQuery)):null]);
  if(id!==seq)return;
  if(rows&&nextOffset>0&&nextOffset>=(rows.total??rows.devices?.length)){
   const total=rows.total??rows.devices?.length??0;
   return load(false,Math.floor(Math.max(0,total-1)/perPage)*perPage,nextQuery);
  }
  // A failed or superseded fetch leaves the current pager and query intact.
  offset=nextOffset;
  query=nextQuery;
  const previous=snapshot;
  snapshot=overview;
  nav();
  $('health').textContent='服务在线';
  $('connection').dataset.state='online';
  $('warning').hidden=true;
  if(route==='home'&&previous&&main.dataset.page==='home'&&$('overviewArt')){
   updateHome(previous,overview);
  }else if(!silent || route==='home'){
   const entering=main.dataset.page!==route;
   main.innerHTML=route==='home'?dashboard(overview):subpage(rows);
   main.dataset.page=route;
   if(entering && !matchMedia('(prefers-reduced-motion: reduce)').matches){
    main.animate([{opacity:.48,transform:'translateY(8px)'},{opacity:1,transform:'none'}],
      {duration:305,easing:'cubic-bezier(.2,.76,.3,1)'});
   }
  }
  const scanButton=document.querySelector('[data-action="scan"]');
  if(scanButton){
   scanButton.disabled=overview.scan.running;
   $('overviewArt').classList.toggle('scanning',overview.scan.running);
  }
  if(route==='home')schedule(overview.scan.running?1100:15000);
 }catch(e){
  if(id!==seq)return;
  $('health').textContent='连接失败';
  $('connection').dataset.state='error';
  $('warning').hidden=false;
  $('warning').textContent=e.message;
  if(main.dataset.page!==route){main.textContent='';delete main.dataset.page;}
  if(route==='home')schedule(8000);
 }finally{
  if(id===seq){main.inert=false;main.removeAttribute('aria-busy');}
 }
}
function navigate(){
 // An old visit may finish after we return to exactly the same URL.
 ++visit;busy=false;
 const key=location.hash.slice(1);
 route=Object.hasOwn(pages,key)?key:'home';query='';offset=0;clearTimeout(timer);
 if($('dialog').open)$('dialog').close();
 window.scrollTo(0,0);load();
}
function modal(name,body,confirm,fn){
 pendingAction=fn;
 $('dialogBody').innerHTML='<h2 id="dialogTitle">'+name+'</h2>'+body+'<div class="end">'+btn('close',confirm?'取消':'关闭')+(confirm?btn('yes',confirm,'primary'):'')+'</div>';
 $('dialog').showModal();
}
$('dialog').addEventListener('close',()=>{if(!$('dialog').open){$('dialogBody').replaceChildren();pendingAction=null}});
function review(action,id){
 const user=items.find(x=>x.uploadId===id);
 const reject=action==='reject'||user.status==='rejecting_failed';
 const label=action==='approve'?'通过审核':action==='reject'?'驳回上传':'重试';
 modal(label,'<p>'+esc(user.originalName)+(reject?'':' 将发布到服务器曲库。')+'</p>'+(reject?'<textarea id="reason" maxlength="500" rows="4" placeholder="请写明驳回原因"></textarea>':''),label,async current=>{
   const reason=$('reason')?.value.trim()||'';
   if(reject&&!reason){$('reason').focus();$('reason').placeholder='请先填写原因';return false;}
   const r=await api('uploads/'+encodeURIComponent(id)+'/review',{action,reason});
   if(current())notify(r.status==='approved'?'已发布到曲库':r.status==='rejected'?'已驳回':'操作未完成，请重试');
 });
}
document.addEventListener('submit',e=>{
 e.preventDefault();if(e.target.id==='find')load(false,0,e.target.querySelector('input').value.trim());
});
document.addEventListener('click',async e=>{
 const el=e.target.closest('button[data-action]');if(!el||busy)return;
 e.preventDefault();const {action:a,id}=el.dataset;
 const origin=visit;
 const current=()=>origin===visit;
 busy=true;
 try {
  if(a==='theme'){
   root.dataset.theme=dark()?'light':'dark';
   try{localStorage.setItem('qtMusicAdminTheme',root.dataset.theme)}catch{}
   themeButton();return;
  }
  if(a==='close')return $('dialog').close();
  if(a==='yes'){
   el.disabled=true;
   if(await pendingAction(current)===false||!current())return;
   $('dialog').close();await load();return;
  }
  if(a==='refresh'){
   el.classList.add('refreshing');
   try{await load()}finally{el.classList.remove('refreshing')}
   return;
  }
  if(a==='reset')return await load(false,0,'');
  if(a==='next'||a==='prev'){window.scrollTo(0,0);return await load(false,offset+(a==='next'?perPage:-perPage))}
  if(a==='library'){location.hash='music';return}
  if(a==='scan'){await api('scan',{full:false});if(!current())return;notify('已启动增量扫描');return await load()}
  if(a==='verify')return modal('完整校验','<p>将重新读取所有音频并计算指纹。大曲库可能需要较长时间。</p>','开始校验',async current=>{await api('scan',{full:true});if(current())location.hash='home'});
  if(a==='pair'||a==='bootstrap'){
   const r=await api(a==='pair'?'pairing-code':'bootstrap-code',{});
   if(!current())return;
   return modal(a==='pair'?'设备配对码':'首次初始化码','<div class="pin">'+esc(r.code)+'</div><p>'+(a==='pair'?'请在 5 分钟内输入。生成新码后旧码失效。':'仅用于创建首个管理员，请妥善保管。')+'</p>');
  }
  if(a==='listen')return modal('试听音频','<p>'+esc(items.find(i=>i.uploadId===id).originalName)+'</p><audio controls autoplay src="/api/uploads/'+encodeURIComponent(id)+'/preview"></audio>');
  if(['approve','reject','retry'].includes(a))return review(a,id);
  if(a==='revoke')return modal('撤销设备访问','<p>'+esc(deviceRows.find(d=>d.deviceId===id).displayName)+' 的登录会话将失效，再次连接需要重新配对。</p>','确认撤销',async current=>{await api('devices/'+encodeURIComponent(id)+'/revoke',{});if(current())notify('已撤销设备')});
  if(a==='pin'||a==='unpin'){await api('representations/'+encodeURIComponent(id)+'/pin',{pinned:a==='pin'});if(current())await load()}
 }catch(err){
   if(!current())return;
   if($('dialog').open)$('dialog').close();
   notify(a==='bootstrap'?'没有可领取的初始化码。':err.message);
 }finally{if(a==='yes')el.disabled=false;if(current())busy=false}
});
window.addEventListener('hashchange',navigate);navigate();
`;
