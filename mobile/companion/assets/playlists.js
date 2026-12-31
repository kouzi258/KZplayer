'use strict';
function makePlaylistUI(){
  const sources={phone:'手机',pc:'电脑',server:'服务器'};
  const selection=new Map();
  let lists=[],currentId=0,items=[],pending=null,renaming=false,removing=null;
  let pickSource='phone',pickLimit=60,entryLimit=60,busy=false,lastConnection='';
  const command=(op,arg={})=>send('playlist.'+op,JSON.stringify(arg));
  const selected=()=>lists.find(list=>list.id===currentId);
  const catalog=kind=>kind==='phone'?local:kind==='pc'?remote:online;
  const ref=songReference;
  const connection=()=>[!!state.connected,!!cloud.paired,cloud.address||''].join(':');
  const visible=()=>page==='library'&&source==='lists';
  const top=()=>{document.querySelector('main').scrollTop=0;};
  function el(tag,cls,text){
    const n=document.createElement(tag);
    if(cls)n.className=cls;
    if(text!==undefined)n.textContent=text;
    return n;
  }
  function glyph(name){
    const i=el('i');
    i.innerHTML=icon(name);
    return i;
  }
  function cover(list){
    const art=el('span','mixCover c'+(list.id%4));
    art.setAttribute('aria-hidden','true');
    art.append(el('b','mixDisc'),el('b','mixSleeve'));
    return art;
  }
  function label(title,detail){
    const text=el('span','mixText');
    text.append(el('strong','',title),el('small','',detail));
    return text;
  }
  function button(cls,text,click){
    const b=el('button',cls);
    b.type='button';
    b.setAttribute('aria-label',text);
    b.onclick=click;
    return b;
  }
  function submit(action,payload){
    if(busy)return;
    busy=true;
    command(action,payload);
  }
  function openList(id){
    currentId=id;items=[];entryLimit=60;
    top();
    lastConnection=connection();
    renderLibrary();
    command('open',{id});
  }
  function back(){currentId=0;items=[];top();renderLibrary();}
  function showName(edit,song=null){
    renaming=edit;pending=song;
    $('nameTitle').textContent=edit?'重命名歌单':'新建歌单';
    $('confirmName').textContent=edit?'保存':song?'创建并加入':'创建';
    $('collectionName').value=edit?selected().name:'';
    $('nameError').textContent='';
    $('nameSheet').showModal();
    $('collectionName').focus();
  }
  function listRow(list,choosing){
    const row=button('mixRow',(choosing?'加入':'打开')+list.name,()=>{
      if(choosing)submit('add',{id:list.id,songs:[pending]});
      else openList(list.id);
    });
    row.append(cover(list),label(list.name,list.count+' 首歌曲'),glyph(choosing?'addList':'right'));
    return row;
  }
  function addButton(song,index,kind){
    const b=button('action addToList','加入歌单 · '+song.title,()=>{
      pending=ref(song,index,kind);
      $('chooseTrack').textContent=song.title;
      $('listChoices').textContent='';
      lists.forEach(list=>$('listChoices').appendChild(listRow(list,true)));
      $('chooseList').showModal();
    });
    b.append(glyph('addList'));
    return b;
  }
  function confirm(item){
    removing=item;
    $('confirmTitle').textContent=item?'从歌单移除这首歌？':'删除歌单？';
    $('confirmMessage').textContent='「'+(item?item.title:selected().name)+'」'+(item?'将从这张歌单移除。':'将被删除。')+'原歌曲文件会保留。';
    $('confirmAction').textContent=item?'移除':'删除';
    $('confirmList').showModal();
  }
  function render(){
    const list=selected();
    $('listHome').hidden=!!list;$('listDetail').hidden=!list;
    $('add').setAttribute('aria-label',list?'歌单选项':'新建歌单');
    $('add').innerHTML=icon(list?'menu':'plus');
    if(!list){
      $('collections').textContent='';
      lists.forEach(l=>$('collections').appendChild(listRow(l,false)));
      return;
    }
    $('heroArt').textContent='';$('heroArt').append(cover(list));
    $('listName').textContent=list.name;
    const ready=items.filter(t=>t.available).length;
    $('listCount').textContent=list.count+' 首歌曲'+(ready<items.length?' · '+(items.length-ready)+' 首待连接':'');
    $('playList').disabled=!ready;
    const box=$('entries');
    box.textContent='';
    items.slice(0,entryLimit).forEach((item,k)=>{
      const row=el('div','mixSong');
      const main=button('mixRow','播放 '+item.title,()=>{
        if(!item.available)return hint('请先连接原来的'+sources[item.source]);
        command('play',{id:list.id,entry:item.entry});
      });
      let sub=item.available?sources[item.source]:'需要连接原'+sources[item.source];
      if(item.artist&&!(item.source==='phone'&&item.artist==='手机本地'))sub+=' · '+item.artist;
      main.classList.toggle('unavailable',!item.available);
      main.append(el('span','mixNumber',String(k+1).padStart(2,'0')),label(item.title||'未命名歌曲',sub));
      const remove=button('minus','移除 '+item.title,()=>confirm(item));
      remove.append(glyph('minus'));
      row.append(main,remove);box.append(row);
    });
    $('moreEntries').hidden=items.length<=entryLimit;
    $('listMessage').textContent=!list.count?'歌单还是空的，添加几首喜欢的歌吧。':
      !items.length?'正在读取歌曲…':!ready?'连接原来的设备后，即可播放这些歌曲。':'';
  }
  function headerAction(){
    if(!currentId)return showName(false);
    $('menuTitle').textContent=selected().name;
    $('listMenu').showModal();
  }
  function updateCount(){
    $('saveSongs').disabled=selection.size===0;
    $('saveSongs').textContent=selection.size?'添加 '+selection.size+' 首':'添加';
  }
  function updatePicker(){
    if(!$('songSheet').open)return;
    const q=$('pickQuery').value.trim().toLowerCase();
    const list=catalog(pickSource),box=$('pickRows'),frag=document.createDocumentFragment();
    all('[data-pick]').forEach(b=>b.classList.toggle('on',b.dataset.pick===pickSource));
    let matched=0;
    for(let index=0;index<list.length;index++){
      const song=list[index];
      if(q&&![song.title,song.artist,song.album].join(' ').toLowerCase().includes(q))continue;
      if(++matched>pickLimit)break;
      const choice=ref(song,index,pickSource),key=pickSource+':'+song.id;
      const pick=button('mixRow choice','选择 '+song.title,()=>{
        if(selection.has(key))selection.delete(key);else selection.set(key,choice);
        pick.setAttribute('aria-pressed',String(selection.has(key)));
        updateCount();
      });
      pick.setAttribute('aria-pressed',String(selection.has(key)));
      pick.append(label(song.title||'未命名歌曲',song.artist||song.album||sources[pickSource]),glyph('check'));
      frag.appendChild(pick);
    }
    const server=pickSource==='server'&&cloud.paired;
    const loading=server&&cloudLoading==='on';
    const failed=server&&cloudLoading==='failed';
    if(!matched){
      const unpaired=pickSource==='pc'&&!state.connected||pickSource==='server'&&!server;
      const message=loading?'正在读取服务器曲库…':failed?'读取失败，请重试':
        unpaired?'请先连接'+sources[pickSource]:
        q&&server&&cloudMore?'已加载的歌曲中没有匹配项，可继续加载':
        q?'没有匹配的歌曲':pickSource==='phone'?'还没有导入手机音乐':'当前曲库为空';
      frag.appendChild(el('p','',message));
      if(!q&&!loading&&!failed){
        const browseButton=button('wide secondary',message,()=>{
          $('songSheet').close();
          if(unpaired)devices(pickSource==='server');else if(pickSource==='phone')send('pick');else browse(pickSource);
        });
        browseButton.textContent=unpaired?'去连接':pickSource==='phone'?'导入手机音乐':'打开曲库';
        frag.append(browseButton);
      }
    }
    if(matched>pickLimit||server&&cloudMore||failed){
      const localPage=matched>pickLimit;
      const title=localPage?'显示更多':failed?'重试':loading?'正在加载…':'显示更多';
      const more=button('wide',title,()=>{
        if(localPage)pickLimit+=60;
        else {
          pickLimit=Math.max(pickLimit,online.length+60);
          requestCloudList('',failed?cloudPaging:true);
        }
        updatePicker();
      });
      more.disabled=!localPage&&loading;
      more.textContent=title;
      frag.append(more);
    }
    box.textContent='';box.append(frag);
    updateCount();
  }
  function pickTab(kind){
    pickSource=kind;pickLimit=60;
    $('pickQuery').value='';$('pickRows').scrollTop=0;
    if(kind==='server'&&cloud.paired&&(cloudQuery||!online.length&&cloudLoading!=='on'))requestCloudList();
    updatePicker();
  }
  function refreshConnection(){
    const fresh=connection();
    if(fresh===lastConnection)return;
    lastConnection=fresh;
    if(currentId)command('open',{id:currentId});
    if($('songSheet').open){selection.clear();updatePicker();}
  }
  function receive(event,v){
    if(event==='playlistStarted'){output='phone';go('listen');return;}
    if(event==='playlistError'){
      busy=false;
      if($('nameSheet').open)$('nameError').textContent=v;
      else {all('dialog.sheet[open]').forEach(n=>n.close());hint(v);}
      return;
    }
    if(event==='playlists'){
      lists=v;
      if(!selected())currentId=0;
      if(visible())renderLibrary();
    }else if(event==='playlistRows'&&v.id===currentId){
      items=v.songs;
      if(visible())render();
    }else if(event==='playlistDone'){
      busy=false;
      all('dialog.sheet[open]').forEach(n=>n.close());
      if(v.action==='delete'){if(visible())back();hint('已删除歌单，原歌曲已保留');return;}
      if(v.action==='create'&&!v.requested&&visible())openList(v.id);
      else if(currentId===v.id)command('open',{id:currentId});
      if(v.requested){
        hint(!v.added?'这些歌曲已在歌单中':'已加入 '+v.added+' 首'+(v.requested>v.added?'，已跳过重复歌曲':''));
      }else hint(({create:'已创建歌单',rename:'已修改名称',remove:'已从歌单移除'})[v.action]);
    }
  }
  $('listBack').onclick=back;
  $('newList').onclick=()=>showName(false);
  $('newFromSong').onclick=()=>{$('chooseList').close();showName(false,pending);};
  $('renameList').onclick=()=>{$('listMenu').close();showName(true);};
  $('deleteList').onclick=()=>{$('listMenu').close();confirm(null);};
  $('confirmAction').onclick=()=>submit(removing?'remove':'delete',{id:currentId,entry:removing?removing.entry:0});
  $('nameForm').onsubmit=e=>{
    e.preventDefault();
    const name=$('collectionName').value.trim();
    if(!name||Array.from(name).length>40){$('nameError').textContent='歌单名请输入 1 到 40 个字';return;}
    submit(renaming?'rename':'create',{id:currentId,name,songs:pending?[pending]:[]});
  };
  $('playList').onclick=()=>command('play',{id:currentId});
  $('moreEntries').onclick=()=>{entryLimit+=60;render();};
  $('pickSongs').onclick=()=>{
    selection.clear();$('songSheet').showModal();
    pickTab(local.length?'phone':remote.length?'pc':online.length?'server':'phone');
  };
  $('pickQuery').oninput=()=>{pickLimit=60;updatePicker();};
  all('[data-pick]').forEach(b=>b.onclick=()=>pickTab(b.dataset.pick));
  $('saveSongs').onclick=()=>submit('add',{id:currentId,songs:Array.from(selection.values())});
  all('[data-close]').forEach(b=>b.onclick=()=>b.closest('dialog').close());
  return {render,headerAction,inDetail:()=>!!currentId,back,addButton,receive,refreshConnection,updatePicker};
}
