# MV 播放器 · `qt_music.mv_player`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `mv.playback.requested` | `assetId` 为歌曲的音频资源 ID | 宿主查找绑定的 MV，解析视频地址并交给已启用的 MV 插件播放。 |
| 插件发出 `mv.playback.activated` | `playbackSessionId` 为当前视频会话 ID | 宿主核对会话和视频状态后暂停音乐，避免两路音频叠加。 |
| 插件发出 `mv.audio.requested` | `playbackSessionId` 和 `controlRevision`，均取当前视频状态中的字符串 | 请求切回音乐。宿主核对会话和控制版本，两边绑定同一首歌时对齐进度，再返回音乐播放页。 |

直接播放指定视频时，通过插件能力 `media.mv-player` 调用 `executeVideoCommand("video.play", {{"source", url}}, &error)`。用 `videoState()` 核对实际播放状态。[视频控制接口](../../interface/IMvPlayerService.h)

## AI 可调用工具

```qtmusic-tools
[
  {"name":"video.status","description":"读取 MV 视频播放器的实际状态，与音乐播放器状态独立；不返回文件路径或播放链接。","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:查询|查看|看看)?(?:当前)?(?:MV|视频)(?:的)?(?:播放)?(?:状态|进度)"}],
   "examples":["看看MV状态"]},
  {"name":"video.play","examples":["播放视频《D:/Videos/旅行.mp4》"],"direct":[{"match":"(?:播放|打开)(?:本地)?(?:视频|MV)《((?:[a-z]:[\\\\/]|/|\\.{1,2}[\\\\/])[^《》\\r\\n]+\\.(?:mp4|mkv|mov|webm|m4v|avi|flv|wmv|ts|mpeg|mpg))》","text":"source"}],"description":"播放用户本轮明确提供的视频直链或本地文件路径；原样使用 source，不能猜测地址或按视频标题搜索。没提供路径/链接时询问用户，或按用户要求用 video.open 选本地文件。","readOnly":false,"parameters":{"type":"object","properties":{"source":{"type":"string","minLength":1,"maxLength":4096}},"required":["source"],"additionalProperties":false}},
  {"name":"video.current","description":"播放当前音乐在曲库中唯一绑定的 MV。不需要链接或路径。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:播放|看|我想看|切到|切换到|放|打开)(?:当前歌曲|这首歌?|当前音乐)的?(?:MV|视频)|(?:播放|看|切换到)当前MV"}],
   "examples":["播放这首歌的MV"]},
  {"name":"video.open","description":"打开 MV 播放器的本地视频文件选择框，等待用户选文件。返回打开选择框并不代表视频已播放。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:打开|选择)(?:本地)?(?:视频|MV)(?:文件|选择器|文件选择器)|选择本地视频"}],
   "examples":["打开视频选择器"]},
  {"name":"video.pause","description":"暂停当前视频，不操作音乐播放队列。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"暂停(?:播放)?(?:当前)?(?:MV|视频)|(?:MV|视频)暂停"}],
   "examples":["暂停MV"]},
  {"name":"video.resume","description":"继续当前视频；没有已打开视频时需要用户提供来源。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:继续|恢复)(?:播放)?(?:当前)?(?:MV|视频)|(?:MV|视频)(?:继续|恢复)(?:播放)?"}],
   "examples":["继续播放视频"]},
  {"name":"video.stop","description":"停止当前视频，不操作音乐播放队列。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:停止|关掉|关闭)(?:播放)?(?:当前)?(?:MV|视频)"}],
   "examples":["关闭视频"]}
]
```
