// Loopback-only, synthetic music. No user library or credentials are used.
import fs from 'node:fs'
import tls from 'node:tls'
import https from 'node:https'
import crypto from 'node:crypto'
import { createRequire } from 'node:module'
const selfsigned = createRequire(new URL('../../../QtMusicServerFastify/package.json', import.meta.url))('selfsigned')
const legacy=process.env.QTLINK_LEGACY==='1'
const latency = Number(process.env.QTLINK_LATENCY || 95)
const pair = await selfsigned.generate([{ name:'commonName', value:'QtMusic local fixture' }],{ keySize:2048,algorithm:'sha256' })
const tlsOptions = {key:pair.private,cert:pair.cert}
const pin = new crypto.X509Certificate(pair.cert).fingerprint256
const audio = Buffer.alloc(9*1024*1024+48044)
audio.write('RIFF')
audio.writeUInt32LE(audio.length-8,4)
audio.write('WAVEfmt ',8)
audio.writeUInt32LE(16,16)
audio.writeUInt16LE(1,20)
audio.writeUInt16LE(2,22)
audio.writeUInt32LE(48000,24)
audio.writeUInt32LE(192000,28)
audio.writeUInt16LE(4,32)
audio.writeUInt16LE(16,34)
audio.write('data',36)
audio.writeUInt32LE(audio.length-44,40)
for (let i=44;i<audio.length;i+=4) {
  const sample = Math.round(600*Math.sin((i-44)*Math.PI*220/96000))
  audio.writeInt16LE(sample,i)
  audio.writeInt16LE(sample,i+2)
}
if(process.env.QTLINK_SAMPLE)fs.writeFileSync(process.env.QTLINK_SAMPLE,audio)
const hash=crypto.createHash('sha256').update(audio).digest('hex')
const tag='"fixture-v1"'
const tracks = ['Lake Song','Night Train','Rainy Day'].map((title,i)=>({music_id:'music-'+i,title,artist:'QtMusic',album:'Lab',quality:'wav',file_size:audio.length,content_hash:hash,etag:tag}))
let stats = {}
function reset(){stats={legacy,pcConnections:0,httpConnections:0,pcRead:0,pcWrite:0,httpRead:0,httpDownload:0,httpWrite:0,pcBytes:0,httpBytes:0,errors:0}}
reset()
const record = (name,data) => { console.log(name,JSON.stringify(data)) }
const server = https.createServer(tlsOptions, async (req,res)=>{
  const path=req.url.split('?')[0]
  const pieces=[]
  for await(const b of req) pieces.push(b)
  const json = data => {res.setHeader('Content-Type','application/json');res.end(JSON.stringify({payload:data}))}
  if(path==='/probe'){record('sample',stats);json(stats);reset();return}
  const reply = ()=>{
    if(res.destroyed)return
    if(path==='/connection/info')return json({serverId:'test-lake',protocolVersion:1,certificateFingerprint:pin,displayName:'QtMusic Test'})
    if(path==='/connection/pair')return json({token:'fixture'})
    if(path==='/v1/session/login')return json({accessToken:'local-fixture',accessExpiresAtMs:Date.now()+3600000,userId:'local-test',username:'Lab'})
    if(path==='/media/list'||path==='/media/search')return json({list:tracks})
    if(path.startsWith('/media/stream/') || path.startsWith('/media/download/')){
      const [,s,e]=/^bytes=(\d+)-(\d+)$/.exec(req.headers.range||'')||[]
      const start=Number(s),end=Number(e)
      if(!Number.isInteger(start)||start<0||end<start||end>=audio.length){stats.errors++;res.writeHead(416);return res.end()}
      if(path.startsWith('/media/download/'))stats.httpDownload++
      stats.httpRead++;stats.httpBytes+=end-start+1
      const etag=path.endsWith('/changed')?'"changed"':tag
      res.writeHead(206,{'Content-Range':'bytes '+start+'-'+end+'/'+audio.length,'ETag':etag,'Content-Type':'audio/wav','Content-Length':end-start+1})
      return res.end(audio.subarray(start,end+1))
    }
    if(path==='/v1/uploads/parts'){
      const data=Buffer.concat(pieces)
      const start=data.indexOf('\r\n\r\n')+4, end=data.lastIndexOf('\r\n--')
      const offset=Number(req.headers['x-qtmusic-offset']),n=end-start
      if(n<1||offset<0||offset+n>audio.length||!audio.subarray(offset,offset+n).equals(data.subarray(start,end))){stats.errors++;res.writeHead(409);return res.end()}
      if(!legacy)res.setHeader('X-QtMusic-Max-Part',4*1024*1024)
      const part=req.headers['x-qtmusic-part-size']?Number(req.headers['x-qtmusic-part-size']):1024*1024
      if(![1048576,4194304].includes(part)||n!==Math.min(part,audio.length-offset)||(legacy&&part!==1048576)){stats.errors++;res.writeHead(400);return res.end()}
      stats.httpWrite++
      return json({received_bytes:offset+n,status:offset+n===audio.length?'pending_review':'receiving'})
    }
    res.writeHead(404);res.end()
  }
  setTimeout(reply,latency)
})
server.on('secureConnection',()=>stats.httpConnections++)
server.listen(49231,'127.0.0.1')
const pc = tls.createServer(tlsOptions,socket=>{
  stats.pcConnections++
  socket.setNoDelay(true)
  socket.setTimeout(12000,()=>socket.destroy())
  socket.on('error',()=>{})
  let input=Buffer.alloc(0),busy=false,expected=0
  function parse(){
    if(busy)return
    const end=input.indexOf(10)
    if(end<0)return
    const req=JSON.parse(input.subarray(0,end).toString())
    const n=req.op==='put'?req.length:0
    if(input.length<end+1+n){expected=end+1+n; return}
    expected=0
    const body=input.subarray(end+1,end+1+n)
    input=input.subarray(end+1+n)
    busy=true
    const respond=(obj,b=Buffer.alloc(0))=>{
      const keep=!legacy && req.keepAlive && !obj.error && ['audio','put','stat','list','state'].includes(req.op)
      if(keep)Object.assign(obj,{keepAlive:true,maxPart:1536*1024})
      const answer=Buffer.concat([Buffer.from(JSON.stringify(obj)+'\n'),b])
      if(!keep)return socket.end(answer)
      socket.write(answer,()=>{busy=false;parse()})
    }
    const offset=req.offset||0
    setTimeout(()=>{
      if(socket.destroyed)return
      if(req.op==='pair')return respond({pending:'fixture'})
      if(req.op==='list')return respond({tracks:tracks.map(t=>({id:t.music_id,title:t.title,artist:t.artist})),more:false})
      if(req.op==='stat')return respond({size:audio.length,name:'Lake Song.wav',version:'v1'})
      if(req.op==='audio'){
        stats.pcRead++
        const b=audio.subarray(offset,offset+(legacy?384*1024:Math.min(1536*1024,req.length||384*1024)))
        stats.pcBytes+=b.length
        return respond({size:audio.length,length:b.length,version:"v1"},b)
      }
      if(req.op==='put'){
        if(!audio.subarray(offset,offset+n).equals(body)){stats.errors++;return respond({error:'changed'})}
        stats.pcWrite++
        return respond({offset:offset+n,saved:'Lake Song.wav'})
      }
      return respond({libraryId:'pc-library',receive:true,playing:false,title:'Desktop'})
    },latency)
  }
  let chunks=[],size=0
  socket.on('data',d=>{
    chunks.push(d);size+=d.length
    if(input.length+size<expected)return
    input=Buffer.concat([input,...chunks]);chunks=[];size=0;parse()
  })
})
if(process.env.QTLINK_SAMPLE)record('ready',{latency,bytes:audio.length,desktop:'qt'})
// Leave the real desktop protocol port free for Qt and the desktop test suite.
else pc.listen(49232,'127.0.0.1',()=>record('ready',{latency,bytes:audio.length}))
