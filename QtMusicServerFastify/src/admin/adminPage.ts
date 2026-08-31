function escapeHtml(value: string): string {
  return value
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

export function adminPage(input: {
  displayName: string;
  serverId: string;
  fingerprint: string;
  csrfToken: string;
}): string {
  const shortFingerprint = input.fingerprint.split(':').slice(0, 8).join(':');
  return `<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>QtMusic 局域网管理</title>
  <style>
    body{font-family:system-ui,sans-serif;margin:40px;max-width:760px;color:#172033;background:#f5f8fb}
    main{background:white;border:1px solid #b7c7d8;padding:28px;border-radius:8px}
    button{padding:8px 14px;margin-right:8px} code{font-size:1.05rem} li{margin:10px 0}
  </style>
</head>
<body><main>
  <h1>${escapeHtml(input.displayName)}</h1>
  <p>服务器 ID：<code>${escapeHtml(input.serverId)}</code></p>
  <p>证书指纹：<code>${escapeHtml(shortFingerprint)}</code></p>
  <button id="issue">生成 5 分钟配对码</button>
  <strong id="code">------</strong>
  <h2>已登记设备</h2><ul id="devices"></ul>
  <h2>转码缓存</h2><p id="transcode-status"></p><ul id="representations"></ul>
</main>
<script>
const csrf=${JSON.stringify(input.csrfToken)};
async function call(path, options={}) {
  options.headers={...(options.headers||{}),'x-qtmusic-csrf':csrf};
  const response=await fetch(path,options);
  if(!response.ok) throw new Error('request failed: '+response.status);
  return response.json();
}
async function refresh(){
  const result=await call('/api/devices');
  const list=document.getElementById('devices'); list.textContent='';
  for(const device of result.payload.devices){
    const item=document.createElement('li');
    item.textContent=device.displayName+' ('+device.deviceId+') ';
    const button=document.createElement('button'); button.textContent='撤销';
    button.onclick=async()=>{await call('/api/devices/'+encodeURIComponent(device.deviceId)+'/revoke',{method:'POST'});await refresh();};
    item.appendChild(button); list.appendChild(item);
  }
  const representations=await call('/api/representations');
  document.getElementById('transcode-status').textContent=representations.payload.enabled?'FFmpeg 可用':'转码未启用或工具不可用';
  const artifacts=document.getElementById('representations'); artifacts.textContent='';
  for(const artifact of representations.payload.artifacts){
    const item=document.createElement('li');
    item.textContent=artifact.profile+' · '+artifact.mediaId+' · '+Math.round(artifact.fileSize/1024)+' KiB ';
    const button=document.createElement('button'); button.textContent=artifact.pinned?'取消固定':'固定';
    button.onclick=async()=>{await call('/api/representations/'+encodeURIComponent(artifact.artifactKey)+'/pin',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({pinned:!artifact.pinned})});await refresh();};
    item.appendChild(button); artifacts.appendChild(item);
  }
}
document.getElementById('issue').onclick=async()=>{
  const result=await call('/api/pairing-code',{method:'POST'});
  document.getElementById('code').textContent=result.payload.code;
};
refresh();
</script></body></html>`;
}
