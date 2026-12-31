# 宿主音乐工具

此清单随宿主编译，供助手和命令终端共用。音量指令由[音量插件](../plugins/volume_control/README.md)按启停状态提供。

```qtmusic-tools
[
  {"name":"help","suggest":0,"description":"列出当前可用命令","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:你(?:现在)?(?:都)?(?:能|会)(?:帮我)?做什么|(?:你)?(?:都)?(?:有|支持)哪些(?:功能|指令|操作)|指令帮助|查看(?:可用)?指令)"}],
   "examples":["你能做什么"]},
  {"name":"status","suggest":1,"description":"读取播放器当前状态","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:查看|查询|看看|告诉我)?(?:当前|现在)?(?:的)?(?:播放状态|状态|正在(?:播放|放)的歌|在放什么(?:歌)?|放的(?:是)?什么歌|播的(?:是)?什么歌|音量(?:是|有)?多少|播放进度|播放模式)|这(?:是|首是)(?:什么|哪首)歌|谁唱的|(?:查看|看看|查询)?(?:当前|现在)(?:正在)?播放的歌曲信息|(?:这首歌|当前歌曲|音乐)?(?:还有多久|还剩多长时间|还剩多少时间)"},
     {"match":"查一下(?:现在|当前)?(?:的)?(?:播放状态|音量|播放进度)|(?:告诉我)?(?:现在|当前)?(?:正在)?(?:听|放|播|播放)的(?:是)?(?:哪一?首|什么)(?:歌|歌曲)?|(?:告诉我)?这首(?:歌)?(?:是)?谁唱的"}],
   "examples":["现在放的是什么歌"]},
  {"name":"search","description":"按标题、作者、专辑搜索本地或已配对音乐馆","readOnly":true,"parameters":{"type":"object","properties":{"source":{"type":"string","enum":["local","server"]},"query":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":50},"offset":{"type":"integer","minimum":0,"maximum":10000}},"required":["source","query"],"additionalProperties":false},"examples":["搜索本地歌曲《晴天》"]},
  {"name":"tags.search","examples":["搜索音乐馆标签《爵士》"],"description":"查询音乐馆已审核标准标签","readOnly":true,"parameters":{"type":"object","properties":{"source":{"type":"string","enum":["server"]},"query":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":50},"offset":{"type":"integer","minimum":0,"maximum":10000}},"required":["query"],"additionalProperties":false}},
  {"name":"tags.tracks","examples":["查看音乐馆标签《爵士》下的歌曲"],"description":"按一个真实标签检索音乐馆歌曲","readOnly":true,"parameters":{"type":"object","properties":{"source":{"type":"string","enum":["server"]},"tagRef":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":50},"offset":{"type":"integer","minimum":0,"maximum":10000}},"required":["tagRef"],"additionalProperties":false}},
  {"name":"track.get","examples":["查看《山海》的歌曲详情"],"description":"读取已返回歌曲的元数据","readOnly":true,"parameters":{"type":"object","properties":{"trackRef":{"type":"string","minLength":1,"maxLength":256}},"required":["trackRef"],"additionalProperties":false}},
  {"name":"tracks.select","description":"收集一个标签、专辑或歌手的全部歌曲，宿主自动分页并按字段精确匹配，返回 selectionRef 和数量，不播放。最多1000首；专辑可用 artist 限定同名专辑。标签仅支持 server，先 tags.search 取得 tagRef。","readOnly":true,"parameters":{"type":"object","properties":{"source":{"type":"string","enum":["local","server"]},"kind":{"type":"string","enum":["tag","album","artist"]},"query":{"type":"string","minLength":1,"maxLength":256},"tagRef":{"type":"string","minLength":1,"maxLength":256},"artist":{"type":"string","minLength":1,"maxLength":256}},"required":["source","kind"],"additionalProperties":false},"examples":["把本地歌手《周杰伦》的所有歌做成歌单《晴天》"]},
  {"name":"track.current","examples":["把正在播放的这首歌加入歌单《晚风》"],"description":"读取当前歌曲及它在本次会话里的 trackRef，不提供路径。","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false}},
  {"name":"library.play","description":"从本地音乐、我喜欢或最近播放创建队列。随机一首只替换为抽到的那首。","readOnly":false,"parameters":{"type":"object","properties":{"view":{"type":"string","enum":["local","favorites","recent","sample"]}},"required":["view"],"additionalProperties":false},
   "direct":[
     {"match":"(?:播放|放|播|放一下|我想听|听听)(?:全部|所有)?(?:本地音乐|本地歌曲|本地的歌|本地曲库)","arguments":{"view":"local"}},
     {"match":"(?:播放|放|播|我想听|听听)(?:我的?喜欢|我的?收藏|收藏夹)(?:的?(?:歌|歌曲|音乐))?","arguments":{"view":"favorites"}},
     {"match":"(?:播放|放|播|我想听|听听)(?:最近播放|最近听过)(?:的?(?:歌|歌曲|音乐))?","arguments":{"view":"recent"}},
     {"match":"(?:随机)?(?:放|来|播|播放|挑|选)(?:一)?首(?:歌|音乐|本地音乐|本地歌曲)|随便放(?:首歌|点音乐|一首歌?)|(?:随机)?(?:放|来)一首|来点音乐|来一?首歌试试","arguments":{"view":"sample"}}],
   "examples":["播放本地音乐","播放我喜欢的歌","来一首歌"]},
  {"name":"play","description":"播放已有的歌曲、歌单或整批收集结果，trackRef、playlistRef、selectionRef 三选一。","readOnly":false,"parameters":{"type":"object","properties":{"trackRef":{"type":"string","minLength":1,"maxLength":256},"playlistRef":{"type":"string","minLength":1,"maxLength":256},"selectionRef":{"type":"string","minLength":1,"maxLength":256}},"required":[],"additionalProperties":false},"examples":["播放本地歌曲《山海》"]},
  {"name":"pause","suggest":12,"description":"暂停播放","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:暂停|停一下|停一停|暂停一下)(?:音乐|播放|这首歌|放歌)?"}],
   "examples":["暂停一下"]},
  {"name":"resume","description":"继续播放","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:继续|恢复|接着)(?:播放|放|听)?(?:音乐|歌曲|这首歌|这首)?|播放|放歌"},
     {"match":"播放音乐|继续听歌|接着放歌|开始听歌"}],
   "examples":["继续播放"]},
  {"name":"stop","description":"停止播放","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:停止|关掉|关闭)(?:播放|音乐|放歌|播放音乐)|停止"}],
   "examples":["停止播放"]},
  {"name":"next","suggest":11,"description":"切换到当前队列的下一首，并等待播放器确认开始播放。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:(?:切换|切|换|跳|播放|播)(?:到|至|成)?|来|我想听|想听)?下一首(?:歌|音乐)?|换(?:一?首(?:歌|音乐)?|个歌)|切(?:一首歌?|歌)|换一?首歌?听听|跳过(?:这首(?:歌)?)?"},
     {"match":"(?:下首|下一曲|下曲)(?:歌)?|切到下一曲"}],
   "examples":["换一首"]},
  {"name":"previous","description":"切换到当前队列的上一首，并等待播放器确认开始播放。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:(?:切换|切|换|回|跳|播放|播|我想听|想听)(?:到|至|成)?)?上一首(?:歌|音乐)?"},
     {"match":"(?:上首|上一曲|上曲)(?:歌)?|切到上一曲"}],
   "examples":["回到上一首"]},
  {"name":"seek","suggest":4,"description":"将当前音乐跳到秒数 seconds、相对移动 deltaSeconds 或跳到百分比 percent，三选一。只影响音乐；无法确认时不报告已跳转。","readOnly":false,"parameters":{"type":"object","properties":{"seconds":{"type":"integer","minimum":0,"maximum":86400},"deltaSeconds":{"type":"integer","minimum":-86400,"maximum":86400},"percent":{"type":"integer","minimum":0,"maximum":100}},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:快进|前进|往前(?:跳|快进|进)?|向前(?:跳|快进|进)?|跳过)(.{1,16})","duration":"deltaSeconds"},
     {"match":"(?:快退|后退|倒退|倒回|回退|往回(?:退|跳|倒)?|向后退)(.{1,16})","duration":"deltaSeconds","negative":true},
     {"match":"(?:把|将)?(?:播放)?(?:进度条?|歌曲)?(?:跳|跳转|拖|快进|调|移动|回|退)(?:到|至)(.{1,16})","duration":"seconds"},
     {"match":"(?:把|将)?(?:播放)?(?:进度条?|歌曲)?(?:跳|跳转|拖|快进|调|移动|回|退)(?:到|至)(?:百分之([0-9零一二三四五六七八九十百两]{1,6})|([0-9零一二三四五六七八九十百两]{1,6})%)","integer":"percent"},
     {"match":"(?:跳到|放到|(?:把)?进度(?:条)?(?:调|拉|拖)到)(?:一半|中间)","arguments":{"percent":50}},
     {"match":"(?:回到(?:这首歌的?)?开头|从头(?:播放|开始|再来|听)|重新播放这首歌|回到最开始)","arguments":{"seconds":0}}],
   "examples":["快进半分钟","往回退十秒","跳到一分半","跳到 02:05","进度调到百分之六十"]},
  {"name":"queue.list","suggest":9,"description":"分页查看当前播放队列，序号从 1 开始。","readOnly":true,"parameters":{"type":"object","properties":{"offset":{"type":"integer","minimum":0,"maximum":1000000},"limit":{"type":"integer","minimum":1,"maximum":50}},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:查看|看看|查询|显示|告诉我)?(?:当前)?(?:的)?(?:播放队列|播放列表|队列)(?:里|里面|中)?(?:有(?:什么|哪些)歌(?:曲)?)?"}],
   "examples":["看看播放队列"]},
  {"name":"queue.play","description":"按用户指定的序号播放当前队列第几首。序号从 1 开始，不替换队列。","readOnly":false,"parameters":{"type":"object","properties":{"number":{"type":"integer","minimum":1,"maximum":1000000}},"required":["number"],"additionalProperties":false},
   "direct":[
     {"match":"(?:播(?:放)?|切到|切换到|换到|跳到)?(?:当前)?(?:播放队列|播放列表|队列|列表)(?:里|里面|中)?的?第([0-9零一二三四五六七八九十百两]{1,6})首(?:歌)?","integer":"number"}],
   "examples":["播放队列里的第二首"]},
  {"name":"favorite.set","suggest":8,"description":"将当前歌曲加入或移出我喜欢，按实际保存结果答复。","readOnly":false,"parameters":{"type":"object","properties":{"liked":{"type":"boolean"}},"required":["liked"],"additionalProperties":false},
   "direct":[
     {"match":"(?:把|将)?(?:(?:(?:当前|这)首?|正在播放的(?:这首)?)(?:歌|歌曲|音乐)?)?(?:收藏(?:一下|起来)?|加(?:入|到|进)(?:我的?喜欢|我的?收藏|收藏夹)|点个红心|点个赞)|(?:喜欢|收藏)(?:这首|当前)(?:歌曲|歌|音乐)?","arguments":{"liked":true}},
     {"match":"取消这首(?:歌)?的(?:收藏|喜欢)|(?:取消收藏|取消喜欢|取消红心)(?:这首|当前)?(?:歌|歌曲|音乐)?|(?:把)?这首(?:歌)?(?:取消收藏|移出(?:收藏夹|我喜欢|我的收藏))","arguments":{"liked":false}},
     {"match":"(?:把)?这首(?:歌)?(?:收藏到|放入|放到)(?:我的?喜欢|我的?收藏|收藏夹)","arguments":{"liked":true}}],
   "examples":["把这首收藏起来","取消收藏"]},
  {"name":"mode.set","suggest":6,"description":"设置播放顺序：loop 列表循环、random 随机播放、repeat-one 单曲循环。","readOnly":false,"parameters":{"type":"object","properties":{"mode":{"type":"string","enum":["loop","random","repeat-one"]}},"required":["mode"],"additionalProperties":false},
   "direct":[
     {"match":"(?:把|将)?(?:播放(?:模式|顺序))?(?:开启|打开|开|改|调|换|切换|切|设(?:置)?)?(?:为|成|到)?(?:单曲循环|单曲重复|(?:现在)?循环播放这(?:一)?首(?:歌)?)(?:模式)?","arguments":{"mode":"repeat-one"}},
     {"match":"(?:把|将)?(?:播放(?:模式|顺序))?(?:开启|打开|开|改|调|换|切换|切|设(?:置)?)?(?:为|成|到)?(?:列表循环|循环播放列表|顺序循环)(?:模式)?","arguments":{"mode":"loop"}},
     {"match":"(?:把|将)?(?:播放(?:模式|顺序))?(?:开启|打开|开|改|调|换|切换|切|设(?:置)?)?(?:为|成|到)?(?:随机播放|随机|打乱播放)(?:模式)?","arguments":{"mode":"random"}}],
   "examples":["单曲循环","随机播放","列表循环"]},
  {"name":"app.open","suggest":10,"description":"打开指定页面。settings 软件设置，server 服务器，assistant 音乐助手，downloads 下载管理，plugins 插件管理，local 本地音乐，favorites 我喜欢，recent 最近播放，lyrics 歌词，theme 主题，desktop-pet 桌宠，voice 语音，playlist 歌单，online 在线音乐，phone 手机互联，board 灵犀音箱，visualizer 可视化，speed 倍速，mv MV，upload 上传。页面不可用时报告失败，不启用插件。","readOnly":false,"parameters":{"type":"object","properties":{"page":{"type":"string","enum":["settings","server","assistant","downloads","plugins","local","favorites","recent","lyrics","theme","desktop-pet","voice","playlist","online","phone","board","visualizer","speed","mv","upload"]}},"required":["page"],"additionalProperties":false},
   "direct":[
     {"match":"(?:打开|跳到|查看|去|进入|切到)(?:(?:软件|系统|总)?设置)(?:页面|页|界面)?","arguments":{"page":"settings"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到)(?:服务器|音乐馆|局域网音乐)(?:页面|页|界面)?","arguments":{"page":"server"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到)(?:音乐助手|助手)(?:页面|页|界面)?","arguments":{"page":"assistant"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到)(?:下载管理|下载列表|传输中心)(?:页面|页|界面)?","arguments":{"page":"downloads"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到)(?:插件管理|插件)(?:页面|页|界面)?","arguments":{"page":"plugins"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:本地音乐|本地曲库|曲库|主页)(?:页面|页|界面)?","arguments":{"page":"local"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:我的?喜欢|我喜欢的音乐|我的?收藏|收藏夹)(?:页面|页|界面)?","arguments":{"page":"favorites"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:最近播放|播放历史|最近听过)(?:页面|页|界面)?","arguments":{"page":"recent"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:歌词|歌词页|沉浸式播放|播放详情|大屏歌词)(?:页面|页|界面)?","arguments":{"page":"lyrics"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:主题|换肤|主题切换)(?:页面|页|界面)?","arguments":{"page":"theme"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:桌宠|桌面宠物)(?:页面|页|界面)?","arguments":{"page":"desktop-pet"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:语音|语音设置)(?:页面|页|界面)?","arguments":{"page":"voice"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:歌单|歌单管理|我的歌单)(?:页面|页|界面)?","arguments":{"page":"playlist"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:在线音乐|联网音乐|联网歌曲|在线歌曲)(?:页面|页|界面)?","arguments":{"page":"online"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:手机互联|手机联动|手机连接)(?:页面|页|界面)?","arguments":{"page":"phone"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:灵犀音箱|音箱|开发板)(?:页面|页|界面)?","arguments":{"page":"board"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:可视化|音乐可视化|频谱)(?:页面|页|界面)?","arguments":{"page":"visualizer"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:倍速|播放速度|音乐倍速)(?:页面|页|界面)?","arguments":{"page":"speed"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:MV|MV播放器|视频播放器)(?:页面|页|界面)?","arguments":{"page":"mv"}},
     {"match":"(?:打开|跳到|查看|去|进入|切到|显示|切换到)(?:上传|音乐上传|上传歌曲)(?:页面|页|界面)?","arguments":{"page":"upload"}}],
   "examples":["打开设置","打开下载管理","打开歌词","打开我喜欢"]},
  {"name":"server.status","suggest":13,"description":"读取音乐馆连接状态、同步状态和曲目数量，不返回地址、凭据或证书。","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:查看|查询|看看)?(?:音乐馆|服务器)(?:的)?(?:连接状态|状态|连上了吗|连接了吗|在线吗|同步状态)"}],
   "examples":["服务器连上了吗"]},
  {"name":"playlist.list","description":"列出当前账户可访问的歌单，可按歌单名精确匹配。","readOnly":true,"parameters":{"type":"object","properties":{"limit":{"type":"integer","minimum":1,"maximum":50},"offset":{"type":"integer","minimum":0,"maximum":10000},"name":{"type":"string","minLength":1,"maxLength":128}},"required":[],"additionalProperties":false},
   "direct":[
     {"match":"(?:看看|列出|查看|显示)?(?:我的|我有哪些|全部|所有)歌单"}],
   "examples":["我有哪些歌单"]},
  {"name":"playlist.get","examples":["看看歌单《晚风》","播放歌单《晚风》的第二首"],"description":"查询歌单内容","readOnly":true,"parameters":{"type":"object","properties":{"playlistRef":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":50},"offset":{"type":"integer","minimum":0,"maximum":10000}},"required":["playlistRef"],"additionalProperties":false}},
  {"name":"playlist.create","description":"创建命名歌单；可传 selectionRef 在同一事务中加入整批歌曲。默认封面为内置 bg.png，无需传封面。持久化请求去重，不播放。","readOnly":false,"parameters":{"type":"object","properties":{"name":{"type":"string","minLength":1,"maxLength":128},"description":{"type":"string","maxLength":1024},"selectionRef":{"type":"string","minLength":1,"maxLength":256}},"required":["name"],"additionalProperties":false},"examples":["建一个叫「晚风」的歌单"]},
  {"name":"playlist.addselection","examples":["把本地歌手《周杰伦》的所有歌加入歌单《晚风》"],"description":"把 tracks.select 返回的全部歌曲一次加入已有歌单，自动去重，返回 added/skipped/failed 数量，不改变名称或封面，不播放。","readOnly":false,"parameters":{"type":"object","properties":{"playlistRef":{"type":"string","minLength":1,"maxLength":256},"selectionRef":{"type":"string","minLength":1,"maxLength":256}},"required":["playlistRef","selectionRef"],"additionalProperties":false}},
  {"name":"playlist.add","description":"批量加歌并逐项报告 added/skipped/failed","readOnly":false,"parameters":{"type":"object","properties":{"playlistRef":{"type":"string","minLength":1,"maxLength":256},"trackRefs":{"type":"array","minItems":1,"maxItems":50,"items":{"type":"string","minLength":1,"maxLength":256}}},"required":["playlistRef","trackRefs"],"additionalProperties":false},"examples":["把《晴天》加入歌单「晚风」"]}
]
```
