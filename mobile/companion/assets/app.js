'use strict';
const $=id=>document.getElementById(id);
const all=s=>Array.from(document.querySelectorAll(s));
const send=(op,arg='')=>window.Music.send(op,String(arg));
const paths={
  left:'M15 5l-7 7 7 7',menu:'M4 12h.1M12 12h.1M20 12h.1',
  addList:'M3 5h15M3 11h11M3 17h6M17 13v8m-4-4h8',
  minus:'M5 12h14',check:'M5 12l4 4L19 6',
  files:'M7 19V4m-5 5 5-5 5 5M17 5v15m-5-5 5 5 5-5',
  server:'M4 3h16q1 0 1 1v5q0 1-1 1H4q-1 0-1-1V4q0-1 1-1Zm0 11h16q1 0 1 1v5q0 1-1 1H4q-1 0-1-1v-5q0-1 1-1ZM7 6.5h.1M7 17.5h.1',
  save:'M12 3v12m-5-5 5 5 5-5M4 15v4q0 2 2 2h12q2 0 2-2v-4',
  wave:'M2 11v2M6 7v10M10 3v18M14 8v8M18 5v14M22 10v4',
  mic:'M9 5a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0zM5 11v1a7 7 0 0 0 14 0v-1M12 19v3',
  send:'M12 20V4M5 11l7-7 7 7',stop:'M6 6h12v12H6z',
  insert:'M18 17 6 5m0 9V5h9',
  pc:'M2 4h20v13H2zM12 17v4m-5 0h10',
  phone:'M7 2h10q2 0 2 2v16q0 2-2 2H7q-2 0-2-2V4q0-2 2-2M10 19h4',
  note:'M9 17V6l12-3v12M9 10l12-3M9 17a3 3 0 1 1-6 0a3 3 0 0 1 6 0M21 15a3 3 0 1 1-6 0a3 3 0 0 1 6 0',
  record:'M22 12a10 10 0 1 1-20 0a10 10 0 1 1 20 0M15 12a3 3 0 1 1-6 0a3 3 0 1 1 6 0M6 11q1-4 5-5',
  devices:'M11 17H2V4h19v3M4 21h7m4-11h7v12h-7z',
  right:'M9 6l6 6-6 6', plus:'M12 4v16m-8-8h16',list:'M3 6h18M3 12h18M3 18h13',
  search:'M17 10a7 7 0 1 1-14 0a7 7 0 1 1 14 0M15 15l6 6',
  moon:'M14 2a9 9 0 1 0 8 12A9 9 0 0 1 14 2Z',refresh:'M20 5v6h-6M20 10a8 8 0 1 0-1 7',
  play:'M7 4l12 8-12 8z',pause:'M6 5h4v14H6zM14 5h4v14h-4z',prev:'M18 5L8 12l10 7zM5 5v14',next:'M6 5l10 7-10 7zM19 5v14',
  sound:'M3 9h4l5-4v14l-5-4H3zM16 8q4 4 0 8M19 5q7 7 0 14',
  shuffle:'M3 6c9 0 8 12 18 12m-3-3 3 3-3 3M3 18q4 0 6-4M15 7q2-1 6-1m-3-3 3 3-3 3',
  loop:'M4 11V9q0-3 3-3h13m-3-3 3 3-3 3M20 13v2q0 3-3 3H4m3-3-3 3 3 3',
  repeat:'M3 10V8q0-3 3-3h14m-3-3 3 3-3 3M21 14v2q0 3-3 3H4m3-3-3 3 3 3M10 11l2-2v6'
};
function icon(name){
  return '<svg aria-hidden="true" viewBox="0 0 24 24"><path '+(['play','pause','next','prev'].includes(name)?'fill="currentColor" ':'')+'d="'+(paths[name]||paths.loop)+'"/></svg>';
}
all('[data-i]').forEach(n=>n.innerHTML=icon(n.dataset.i));
let page='listen', output='phone',source='phone',local=[],remote=[],remoteIds=new Set(),limit=60,toast,
    state={phone:{},desktop:{}},near=new Set(),dragging='',dark=false;
const current=()=>output==='pc'?state.desktop:state.phone;
const ms=t=>Math.floor(t/60000)+':'+String(Math.floor(t/1000)%60).padStart(2,'0');
function hint(text){
  clearTimeout(toast); $('toast').textContent=text;$('toast').hidden=false;
  toast=setTimeout(()=>$('toast').hidden=true,3200);
}
function setTheme(value){
  dark=value==='dark';document.documentElement.classList.toggle('dark',dark);
  $('theme').setAttribute('aria-checked',String(dark));
}
function go(name){
  if(name==='files')renderFiles();
  if(name==='devices')target(direct);
  page=name;all('main section').forEach(n=>n.hidden=n.id!==name);
  all('nav button').forEach(b=>b.classList.toggle('active',b.dataset.go===name));
  send('discover',name==='devices'&&!direct&&!state.connected&&!state.pending?'on':'off');
  send('chat.open',name==='assistant'?'on':'off');
  renderChat();
  if(name==='library')renderLibrary();
  document.querySelector('main').scrollTop=0;
  if(name==='assistant' && turns.length)scrollChat();
  paint();
}
function range(el,n){
  if(el.id!==dragging)el.value=Number(n)||0;
  el.style.setProperty('--pct',el.value/el.max*100+'%');
}
function paint(){
  const connected=state.connected,pending=state.pending;
  $('link').classList.toggle('live',!!connected);
  $('link').lastElementChild.textContent=connected?'电脑在线':pending?'配对中':'连接电脑';
  $('pcname').textContent=connected?'电脑在线':pending?'等待确认':'连接电脑';
  $('pcdetail').textContent=state.host||'在同一 Wi-Fi 下发现 QtMusic';
  $('unpaired').hidden=!!(connected||pending);
  $('approval').hidden=!pending;
  $('digits').textContent=state.code||'······';
  $('linked').hidden=!connected;
  $('disconnect').hidden=!pending&&!connected;
  $('disconnect').textContent=pending?'取消配对':'断开连接';
  const song=current(), idle=!song.title;
  highlightSong();
  $('player').classList.toggle('remote',output==='pc');
  paintFiles();
  $('extraRemote').hidden=output!=='pc'||idle;
  $('mute').textContent=song.muted?'取消静音':'静音';
  $('speed').hidden=!song.rate;$('speed').textContent=(song.rate||100)/100+'× 倍速';
  $('welcome').hidden=!!connected||!idle||local.length>0;
  $('player').hidden=!$('welcome').hidden;
  all('[data-out]').forEach(b=>b.classList.toggle('on',b.dataset.out===output));
  $('disc').classList.toggle('playing',!!song.playing&&!song.loading);
  $('track').textContent=song.title||(output==='pc'?'电脑已就绪':'选一首喜欢的歌');
  $('artist').textContent=song.loading?'正在缓冲…':song.artist||(output==='pc'?'从电脑曲库选择歌曲':'在这部手机上播放');
  $('transport').hidden=idle;
  $('transfer').hidden=!connected||!remoteIds.has(song.id)||song.loading||(output==='phone'&&song.source!=='pc');
  $('transfer').textContent=output==='pc'?'接到手机继续听':'接到电脑继续听';
  $('browse').hidden=!idle;
  $('play').innerHTML=icon(song.playing?'pause':'play');
  $('mode').innerHTML=icon(song.mode);
  $('seek').disabled=!(song.duration>0);
  range($('seek'),1000*(song.position||0)/(song.duration||1));
  if(dragging!=='seek')$('at').textContent=ms(song.position||0);
  $('end').textContent=ms(song.duration||0);
  range($('volume'),song.volume);
  $('vol').textContent=$('volume').value;
}
function songReference(t,index,source){
  return {id:t.id,index,source,title:t.title??'',artist:t.artist??''};
}
let renderedList,renderedQuery='',renderedCount=0;
let playingRow=null;
const songRows=new Map();
function highlightSong(){
  if(page!=='library'||source==='lists')return;
  const phone=state.phone, pc=state.desktop;
  const song=source==='pc'&&pc.playing?pc:(phone.source===source?phone:null);
  const next=song?.playing&&!song.loading?songRows.get(song.id):null;
  if(next===playingRow)return;
  if(playingRow)playingRow.removeAttribute('aria-current');
  if(next)next.setAttribute('aria-current','true');
  playingRow=next;
}
function renderLibrary(append=false){
  const lists=source==='lists';
  $('listShelf').hidden=!lists;
  $('musicCatalog').hidden=lists;
  $('origin').hidden=lists&&playlistUI.inDetail();
  $('listBack').hidden=!$('origin').hidden;
  $('libraryTitle').textContent=lists?'我的歌单':'我的曲库';
  all('[data-source]').forEach(b=>b.classList.toggle('on',b.dataset.source===source));
  if(lists){playlistUI.render();return;}
  const pc=source==='pc',server=source==='server';
  const needsLink=server ? !cloud.paired : pc&&!state.connected;
  const list=needsLink?[]:server?online:pc?remote:local;
  const action=needsLink?(server?'连接服务器':'连接电脑'):pc||server?'刷新曲库':'导入音乐';
  $('add').setAttribute('aria-label',action);
  $('add').innerHTML=icon(needsLink?source:pc||server?'refresh':'plus');
  $('find').parentElement.hidden=needsLink;
  $('linkIcon').hidden=!needsLink;
  $('blank').classList.toggle('needsLink',needsLink);
  if(needsLink){
    clearTimeout(searchTimer);
    $('find').value='';
    $('linkIcon').innerHTML=icon(source);
  }
  const q=$('find').value.trim().toLowerCase();
  const searching=!server&&!!q;
  const ids=[];
  let count=list.length;
  if(searching){
    count=0;
    list.forEach((t,i)=>{
      if(![t.title,t.artist,t.album].some(part=>part&&part.toLowerCase().includes(q)))return;
      if(++count<=limit)ids.push(i);
    });
  }
  $('count').textContent=count?count+' 首歌曲'+(pc?' · 点歌名在电脑播':''):'';
  const banner=$('catalogBanner');
  banner.hidden=!server;
  if(server){
    $('catalogName').textContent=cloud.name||'服务器曲库';
    $('catalogHint').textContent=cloud.paired?'在手机上播放 · 可下载到本地':'连接后即可听歌';
    banner.classList.toggle('syncing',!needsLink&&cloudLoading==='on');
    $('count').textContent=needsLink?'':cloudLoading==='on'?'正在读取服务器曲库…':cloudLoading==='failed'?'连接失败 · 点右上角重试':
      online.length?(cloudMore?'已加载 ':'共 ')+online.length+' 首歌曲':'';
  }
  const box=$('songs'),fragment=document.createDocumentFragment();
  if(!append||renderedList!==list||renderedQuery!==q||renderedCount>limit){
    box.replaceChildren();songRows.clear();playingRow=null;renderedCount=0;
  }
  renderedList=list;renderedQuery=q;
  for(let position=renderedCount;position<Math.min(count,limit);position++){
    const i=searching?ids[position]:position;
    const t=list[i],row=document.createElement('div'),main=document.createElement('button');
    const art=document.createElement('b'),desc=document.createElement('span'),sub=document.createElement('small');
    const reference=JSON.stringify(songReference(t,i,source));
    row.className='trackRow';
    songRows.set(t.id,row);
    art.setAttribute('aria-hidden','true');
    art.textContent=String(i+1).padStart(2,'0');
    desc.textContent=t.title||'未命名歌曲';
    sub.textContent=t.artist||t.album||'未知歌手';
    if(server && t.quality){
      const format=document.createElement('em');
      format.textContent=t.quality.toUpperCase();
      sub.prepend(format);
    }
    desc.appendChild(sub);main.append(art,desc);
    main.onclick=()=>{
      output=pc?'pc':'phone';
      if(pc){ if(state.phone.playing)send('phone.pause');send('pc.select',t.id); }
      else send(server?'cloud.play':'local',reference);
      go('listen');
    };
    row.appendChild(main);
    if(pc){
      const b=document.createElement('button');b.className='action';b.textContent='手机听';
      b.onclick=()=>{output='phone';send('stream',reference);go('listen');};
      row.appendChild(b);
    }
    row.appendChild(playlistUI.addButton(t,i,source));
    const action=document.createElement('button');action.className='action';
    if(pc||server){
      action.innerHTML=icon('save');action.setAttribute('aria-label','下载到手机');
      action.onclick=()=>send('download.'+(pc?'pc':'server'),reference);
    }else{
      action.textContent='发送';action.onclick=()=>{chosen=reference;$('sendTitle').textContent=t.title;$('sendSheet').showModal();};
    }
    row.appendChild(action);fragment.appendChild(row);
  }
  renderedCount=Math.min(count,limit);
  box.append(fragment);
  highlightSong();
  $('more').hidden=needsLink||count<=limit&&!(server&&cloudMore);
  $('more').disabled=server&&(cloudLoading==='on'||cloudQuery!==$('find').value.trim());
  $('blank').hidden=!!count;
  $('blurb').textContent=q?'没有匹配的歌曲':!pc?'还没有本地歌曲':state.connected?'电脑曲库里还没有歌曲':'连接电脑后可浏览歌曲';
  $('start').textContent=q?'清除搜索':!pc?'从手机选歌':state.connected?'刷新曲库':'连接电脑';
  if(server){
    $('blurb').textContent=!cloud.paired?'配对后可浏览服务器音乐':cloudLoading==='on'?'正在读取…':cloudLoading==='failed'?'服务器暂不可用':q?'没有匹配的歌曲':'服务器曲库为空';
    $('start').textContent=!cloud.paired?'连接服务器':q?'清除搜索':'刷新曲库';
  }
}
function add(){
  if(source==='server'){
    if(!cloud.paired)return devices(true);
    const keyword=$('find').value.trim();
    requestCloudList(keyword,cloudLoading==='failed'&&cloudPaging&&keyword===cloudQuery);
  }else if(source==='phone')send('pick');
  else if(state.connected){send('pc.list');hint('正在刷新曲库');}
  else devices(false);
}
function find(){
  $('near').textContent='正在寻找开启联动的电脑…';near.clear();send('discover','on');
}
function control(op,arg){send(output+'.'+op,arg);}
let chat=null,turns=[],sending=false,showExamples=false;
const draft=$('draft'),main=document.querySelector('main');
function scrollChat(){
  if(page==='assistant')requestAnimationFrame(()=>main.scrollTop=main.scrollHeight);
}
function typeDraft(value){
  if(value!==undefined)draft.value=value;
  draft.style.height='auto';
  draft.style.height=Math.min(108,draft.scrollHeight)+'px';
  $('ask').disabled=sending||!draft.value.trim()||draft.value.length>1000;
}
function renderChat(){
  const connected=state.connected,ready=connected&&chat&&!chat.reason;
  $('composer').hidden=page!=='assistant'||!ready;
  if(page!=='assistant')return;
  const started=!!turns.length;
  $('assistant').classList.toggle('inChat',started);
  $('chatSubtitle').textContent=ready?'控制电脑 · '+chat.toolCount+' 项工具':'电脑音乐助手';
  $('chatIntro').hidden=started&&ready;
  $('chatGreeting').textContent=!connected?'让小汐帮你控制电脑':!chat?'正在连接小汐…':chat.reason?'助手暂不可用':'想让电脑做点什么？';
  $('chatHint').textContent=!connected?'配对后，说句话就能切歌、调音量、建歌单。':!chat?'正在读取电脑上可用的工具。':chat.reason||'挑一句试试，或点麦克风说出你的想法。';
  $('chatConnect').hidden=!!connected;
  $('examples').hidden=!ready||!started||chat.busy||!chat.prompts.length;
  $('examples').setAttribute('aria-expanded',String(showExamples));
  $('prompts').hidden=!ready||chat.busy||(started&&!showExamples);
  $('thinking').hidden=!ready||!chat.busy;
  $('thinking').lastElementChild.textContent=ready?chat.status:'';
  $('ask').hidden=!!(ready&&chat.busy);
  $('cancelChat').hidden=!ready||!chat.busy;
  $('cancelChat').disabled=sending;
  $('mic').disabled=sending;
  draft.readOnly=sending;
  if(ready)typeDraft();
}
function updateChat(next){
  const changed=!chat||chat.cursor!==next.cursor;
  if(next.accepted){typeDraft('');showExamples=false;}
  if(next.notice&&(!chat||chat.notice!==next.notice))hint(next.notice);
  if(!chat||JSON.stringify(chat.prompts)!==JSON.stringify(next.prompts)){
    const box=$('prompts');box.textContent='';
    for(const text of next.prompts||[]){
      const button=document.createElement('button');
      button.textContent=text;
      const mark=document.createElement('i');mark.innerHTML=icon('insert');button.appendChild(mark);
      button.onclick=()=>{if(!sending){typeDraft(text);showExamples=false;renderChat();scrollChat();}};
      box.appendChild(button);
    }
  }
  if(next.turns&&changed){
    turns=next.turns;
    const box=$('chatList');box.textContent='';
    for(const turn of turns){
      for(const field of ['user','reply']){
        if(!turn[field])continue;
        const row=document.createElement('p');
        row.textContent=turn[field];
        if(field==='user')row.className='mine';
        box.appendChild(row);
      }
    }
  }
  const repaint=changed||!chat||chat.busy!==next.busy||chat.status!==next.status||
    chat.reason!==next.reason||chat.toolCount!==next.toolCount||chat.accepted!==next.accepted;
  chat=next;
  if(repaint)renderChat();
  if(changed)scrollChat();
}
function submitChat(cancel=false){
  if(sending||!state.connected||!chat||chat.reason||!!chat.busy!==cancel)return;
  const text=draft.value.trim();
  if(!cancel&&(!text||text.length>1000))return;
  sending=true;draft.blur();renderChat();
  send(cancel?'chat.cancel':'chat.ask',cancel?'':text);
}
draft.oninput=()=>typeDraft();
draft.onfocus=()=>document.body.classList.add('writing');
draft.onblur=()=>document.body.classList.remove('writing');
draft.onkeydown=e=>{
  if(e.key==='Enter'&&!e.shiftKey&&!e.isComposing&&e.keyCode!==229){e.preventDefault();submitChat();}
};
$('composer').onsubmit=e=>{e.preventDefault();submitChat();};
$('cancelChat').onclick=()=>submitChat(true);
$('mic').onclick=()=>send('chat.voice');
$('examples').onclick=()=>{showExamples=!showExamples;renderChat();scrollChat();};
window.addEventListener('resize',()=>{if(document.activeElement===draft)scrollChat();});
window.receive=(event,v)=>{
  if(event.startsWith('playlist')){playlistUI.receive(event,v);return;}
  if(event==='cloud'){
    if(!v.paired||cloud.paired&&v.address!==cloud.address){
      online=[];cloudQuery='';cloudMore=cloudPaging=false;cloudLoading='';
    }
    cloud=v;renderServer();
    if(page==='library'&&source==='server')renderLibrary(true);
  }
  if(event==='cloudRows'){
    if(!cloud.paired||v.query!==cloudQuery)return;
    // A native page replaces the list or appends exactly once. If the WebView
    // was recreated between calls, request a clean page instead of mixing offsets.
    if(v.offset===0)online=v.rows;
    else if(v.offset===online.length)online.push(...v.rows);
    else {requestCloudList(cloudQuery);return;}
    cloudMore=v.more;cloudPaging=false;
    cloudLoading='off';
    if(page==='library'&&source==='server')renderLibrary(v.offset>0);
  }
  if(event==='cloudLoading'){
    cloudLoading=v;
    if(page==='library'&&source==='server')renderLibrary(true);
  }
  if(event==='jobs'){jobs=v;if(page==='files')renderFiles();return;}
  if(event==='added'&&page!=='files'){hint('已加入 '+v+' 个任务 · 在传输页查看进度');}
  if(event==='catalogAppend'){remote.push(...v);v.forEach(t=>remoteIds.add(t.id));if(page==='library'&&source==='pc')renderLibrary(true);}
  if(event==='chatReset'){
    chat=null;turns=[];sending=false;showExamples=false;typeDraft('');
    $('chatList').textContent='';$('prompts').textContent='';renderChat();
  }
  if(event==='chatSent'){sending=false;renderChat();}
  if(event==='chatUnsupported')updateChat({reason:'请先更新电脑上的 QtMusic 和手机联动插件。'});
  if(event==='chat')updateChat(v);
  if(event==='dictated'){
    const text=(draft.value+' '+v).trim();
    if(text.length>1000)hint('语音和草稿合计超过 1000 字，请分开发送');
    else{typeDraft(text);hint('请核对识别结果，再点发送');}
  }
  if(event==='hint')hint(v);
  if(event==='theme')setTheme(v);
  if(event==='saved'&&!$('ip').value)$('ip').value=v;
  if(event==='paired'){source=output='pc';hint('已连接电脑');}
  if(event==='moved'){output=v;hint(v==='pc'?'已切到电脑播放':'已切到手机播放');}
  if(event==='local'||event==='localAppend'||event==='catalog'){
    if(event==='local')local=v;
    else if(event==='localAppend'){for(const song of v)local.push(song);}
    else {remote=v;remoteIds=new Set(remote.map(t=>t.id));}
    if(page==='library'&&source===(event==='catalog'?'pc':'phone'))renderLibrary(event==='localAppend');
  }
  if(event==='discovered'&&!near.has(v)){
    if(!near.size)$('near').textContent='';
    near.add(v);const b=document.createElement('button');b.textContent=v+'    连接';b.onclick=()=>send('pair',v);
    $('near').appendChild(b);
  }
  if(event==='state'){
    const before=state;state=v;
    if(before.connected!==v.connected)renderChat();
    if(state.phone.errorText)hint(state.phone.errorText);
    if(!v.connected)output='phone';
    if((before.connected||before.pending)&&!v.connected&&!v.pending&&page==='devices'&&!direct)find();
    if(page==='library'&&before.connected!==state.connected)renderLibrary();
    if(before.desktop.mode&&state.desktop.mode&&before.desktop.mode!==state.desktop.mode&&output==='pc'||
       before.phone.mode&&before.phone.mode!==state.phone.mode&&output==='phone')
       hint(({loop:'列表循环',repeat:'单曲循环',shuffle:'随机播放'})[current().mode]);
  }
  if(event==='cloud'||event==='state')playlistUI.refreshConnection();
  if(['cloudRows','cloudLoading','catalog','catalogAppend','local','localAppend'].includes(event))playlistUI.updatePicker();
  paint();
};
window.goBack=()=>{const dialog=document.querySelector('dialog[open]');if(dialog)return dialog.close();if(page==='library'&&source==='lists'&&playlistUI.inDetail())return playlistUI.back();page==='listen'?send('background'):go('listen');};
all('[data-go]').forEach(b=>b.onclick=()=>{if(b.id==='browse')source=output;if(['chatConnect','link'].includes(b.id)||b.closest('#welcome'))direct=false;go(b.dataset.go);});
all('[data-source]').forEach(b=>b.onclick=()=>{clearTimeout(searchTimer);source=b.dataset.source;$('find').value='';limit=60;renderLibrary();if(source==='server'&&cloud.paired)requestCloudList();});
all('[data-out]').forEach(b=>b.onclick=()=>{if(b.dataset.out==='pc'&&!state.connected)return devices(false);output=b.dataset.out;go('listen');});
all('[data-control]').forEach(b=>b.onclick=()=>control(b.dataset.control));
$('play').onclick=()=>control(current().playing?'pause':'play');
$('transfer').onclick=()=>send(output==='pc'?'pc.take':'pc.transfer');
$('openLocal').onclick=()=>{source='phone';go('library');send('pick');};
$('add').onclick=()=>source==='lists'?playlistUI.headerAction():add();
$('start').onclick=()=>{if($('find').value){$('find').value='';if(source==='server')add();else renderLibrary();}else add();};
$('find').oninput=()=>{limit=60;clearTimeout(searchTimer);if(source==='server'&&cloud.paired){$('more').disabled=true;searchTimer=setTimeout(()=>{if(source==='server')requestCloudList($('find').value.trim());},320);}else renderLibrary();};
$('more').onclick=()=>{
  if(source==='server'&&cloud.paired&&limit>=online.length&&cloudMore){
    limit=online.length+60;requestCloudList(cloudQuery,true);return;
  }
  limit+=60;renderLibrary(true);
};
$('theme').onclick=()=>{setTheme(dark?'light':'dark');send('theme',dark?'dark':'light');};
$('manual').onsubmit=e=>{e.preventDefault();$('ip').blur();send('pair',$('ip').value.trim());};
$('disconnect').onclick=()=>send('disconnect');
$('scan').onclick=find;
for(const el of [$('seek'),$('volume')]){
  el.oninput=()=>{dragging=el.id;range(el,el.value);
    if(el.id==='seek')$('at').textContent=ms(current().duration*el.value/1000);else $('vol').textContent=el.value;};
  el.onchange=()=>{control(el.id,el.id==='seek'?Math.round(current().duration*el.value/1000):el.value);dragging='';};
  el.onpointercancel=()=>dragging='';
}
$('near').textContent='正在寻找开启联动的电脑…';
let cloud={},online=[],cloudQuery='',cloudMore=false,cloudPaging=false,cloudLoading='',jobs=[],direct=false,searchTimer,chosen=-1;
function requestCloudList(keyword='',append=false){
  if(append&&(!cloudMore||cloudLoading==='on'||keyword!==cloudQuery))return;
  clearTimeout(searchTimer);
  // The song picker needs the complete catalog even after a narrow search.
  if(keyword!==cloudQuery){online=[];cloudMore=false;}
  cloudQuery=keyword;cloudPaging=append;cloudLoading='on';
  if(append)send('cloud.more');else send('cloud.list',keyword);
  if(page==='library'&&source==='server')renderLibrary(true);
}
function target(server){
  direct=server;
  $('directPanel').hidden=!server;$('pcPanel').hidden=server;
  $('pcTarget').classList.toggle('on',!server);$('cloudTarget').classList.toggle('on',server);
  send('discover',!server&&page==='devices'&&!state.connected&&!state.pending?'on':'off');
}
function devices(server){target(server);go('devices');}
function browse(kind){
  if(kind==='pc'&&!state.connected)return devices(false);
  if(kind==='server'&&!cloud.paired)return devices(true);
  clearTimeout(searchTimer);source=kind;limit=60;$('find').value='';go('library');
  if(kind==='server')requestCloudList();
}
function renderServer(){
  const paired=!!cloud.paired,probe=!!cloud.pin&&!paired;
  $('directPanel').classList.toggle('connecting',!!cloud.busy);
  $('directPanel').classList.toggle('paired',paired);
  $('serverName').textContent=cloud.name||'直连音乐服务器';
  $('serverHint').textContent=cloud.busy?'正在连接…':paired?cloud.address:probe?'请核对证书指纹':'独立连接，无需打开电脑播放器';
  $('probe').hidden=paired||probe;$('pairServer').hidden=!probe;$('online').hidden=!paired;
  if(cloud.address&&!$('address').value)$('address').value=cloud.address;
  $('fingerprint').textContent=(cloud.pin||'').toUpperCase().replace(/(..)(?=.)/g,'$1 ');
  $('signIn').hidden=!!cloud.account;$('signedIn').hidden=!cloud.account;
  $('who').textContent=cloud.account||'';
  all('#directPanel button').forEach(b=>b.disabled=!!cloud.busy);
}
function paintFiles(){
  $('pcStatus').textContent=!state.connected?'未连接':state.desktop.receive?'已允许接收音乐':'仅遥控和下载';
  $('cloudStatus').textContent=cloud.account?'已登录 · '+cloud.account:(cloud.paired?'已配对 · 未登录':'未配对');
  $('toPC').textContent=!state.connected?'连接电脑':'发到电脑';
  $('toCloud').textContent=!cloud.paired?'连接服务器':!cloud.account?'登录并上传':'上传音乐';
}
function renderFiles(){
  const box=$('jobs');paintFiles();
  const ids=new Set(jobs.map(j=>j.id));
  all('#jobs article').forEach(card=>{if(!ids.has(card.dataset.id))card.remove();});
  $('fileBlank').hidden=!!jobs.length;
  const available=jobs.filter(j=>!j.writing&&!j.blocked);
  const running=available.filter(j=>['queued','running'].includes(j.state)).length;
  const paused=available.filter(j=>j.state==='paused').length;
  $('batch').hidden=running+paused<2;
  $('pauseAll').hidden=!running;
  $('resumeAll').hidden=!paused;
  $('resumeAll').textContent='继续传输 · '+paused;
  $('retryAll').hidden=!available.some(j=>j.state==='failed');
  $('tidy').hidden=!jobs.some(j=>['done','canceled'].includes(j.state));
  const completed=jobs.filter(j=>j.state==='done').length;
  $('jobTitle').textContent='传输记录'+(jobs.length?'  ·  已完成 '+completed+' / '+jobs.length:'');
  const format=n=>n>1048575?(n/1048576).toFixed(1)+' MiB':Math.ceil(n/1024)+' KiB';
  jobs.forEach(j=>{
    let card=$('file-'+j.id);
    if(!card){
      card=document.createElement('article');card.id='file-'+j.id;card.dataset.id=j.id;
      card.innerHTML='<div class="row"><strong></strong></div><small></small><progress></progress><small></small>';
      box.append(card);
    }
    const [head,label,bar,detail]=card.children;
    head.firstElementChild.textContent=j.name;
    const transitions=j.state+String(j.writing)+j.blocked;
    const rebuild=card.dataset.controls!==transitions;
    if(rebuild)head.querySelectorAll('button').forEach(b=>b.remove());
    card.dataset.controls=transitions;card.dataset.state=j.state;
    const action=(text,op)=>{
      const b=document.createElement('button');b.textContent=text;b.onclick=()=>op==='connect'?devices(!j.desktop):send('job.'+op,j.id);head.append(b);
    };
    if(rebuild&&!j.writing&&!['done','canceled'].includes(j.state)){
      if(['queued','running'].includes(j.state))action('暂停','pause');
      else if(j.blocked)action(j.blocked.includes('登录')?'登录':'连接','connect');
      else action(j.state==='failed'?'重试':'继续','resume');
      action('取消','cancel');
    }
    label.textContent=j.direction+'    ·    '+({done:'完成',canceled:'已取消',failed:'失败',queued:'排队中',paused:'已暂停',running:j.writing?'正在保存':'传输中'})[j.state]+
      (j.total?'    ·    '+Math.floor(j.current/j.total*100)+'%':'');
    bar.max=j.total||1;bar.value=j.current;
    detail.textContent=j.blocked||j.detail||(j.total?format(j.current)+' / '+format(j.total):'');

  });
}
function upload(to,index=''){
  if(to==='pc'&&!state.connected)return devices(false);
  if(to==='pc'&&!state.desktop.receive)return hint('请断开并重新配对，在电脑上勾选允许接收音频');
  if(to==='server'&&!cloud.account)return devices(true);
  send('upload.'+to,index);
}
$('pcTarget').onclick=()=>target(false);
$('cloudTarget').onclick=()=>target(true);
$('openServer').onclick=$('fromCloud').onclick=$('serverLibrary').onclick=()=>browse('server');
$('fromPC').onclick=$('linked').firstElementChild.onclick=()=>browse('pc');
$('toPC').onclick=()=>upload('pc');$('toCloud').onclick=()=>upload('server');
$('sendPC').onclick=()=>{$('sendSheet').close();upload('pc',chosen);};
$('sendCloud').onclick=()=>{$('sendSheet').close();upload('server',chosen);};
$('closeSend').onclick=()=>$('sendSheet').close();
$('tidy').onclick=()=>send('job.clear');
function batch(states,op){
  jobs.filter(j=>states.includes(j.state)&&!j.writing&&!j.blocked).forEach(j=>send('job.'+op,j.id));
}
$('retryAll').onclick=()=>batch(['failed'],'resume');
$('pauseAll').onclick=()=>batch(['running','queued'],'pause');
$('resumeAll').onclick=()=>batch(['paused'],'resume');
$('probe').onsubmit=e=>{e.preventDefault();$('address').blur();send('cloud.inspect',$('address').value.trim());};
$('pairServer').onsubmit=e=>{e.preventDefault();$('pairCode').blur();send('cloud.pair',$('pairCode').value);$('pairCode').value='';};
$('signIn').onsubmit=e=>{
  e.preventDefault();$('password').blur();
  if(!$('username').value.trim()||!$('password').value)return hint('请填写用户名和密码');
  send('cloud.login',JSON.stringify({user:$('username').value.trim(),password:$('password').value}));$('password').value='';
};
$('recheck').onclick=()=>send('cloud.reset');
$('logout').onclick=()=>send('cloud.logout');
$('forget').onclick=()=>$('confirmForget').showModal();
$('stay').onclick=()=>$('confirmForget').close();
$('remove').onclick=()=>{$('confirmForget').close();send('cloud.forget');};
$('mute').onclick=()=>control('mute',state.desktop.muted?0:1);
$('speed').onclick=()=>control('rate',state.desktop.rate>=200?50:state.desktop.rate+25);
$('skipAhead').onclick=()=>control('seek',Math.min(current().duration,current().position+15000));
$('skipBack').onclick=()=>control('seek',Math.max(0,current().position-15000));

const playlistUI=makePlaylistUI();
send('ready');
