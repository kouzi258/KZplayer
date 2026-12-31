# 播放定时

| 说法 | 执行效果 |
| --- | --- |
| 定时状态 | 查看电脑音乐定时和上次执行结果。 |
| 播完这首就停 | 本首自然结束时停止，换歌或退出时解除。 |
| 取消定时 | 撤销电脑定时，不影响音箱。 |
| 十分钟后暂停 | 倒计时结束时暂停、继续或播放歌单。 |
| 晚上八点播放歌单《晚风》 | 指定本地时间暂停、继续或播放歌单。 |

同时保留一个任务，设置成功后才替换旧任务。按电脑本地时间预约下一次指定时刻。提前核对当前账户下的歌单，重名时暂停操作。退出或停用插件会取消定时，灵犀音箱的定时独立。

```qtmusic-tools
[
  {"name":"plugin.timer.status","description":"查看电脑音乐定时和上次执行结果。","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},"examples":["定时状态"],"suggest":100,
   "intents":[{"match":"(?:查询|查看|看看)?(?:播放|睡眠)?定时(?:器)?(?:状态|剩余时间)|还有多久(?:暂停|停止|播放|关音乐)|(?:音乐)?定时(?:还)?(?:剩|有)多久","arguments":{}}],"localIntents":true,"localOnly":true},
  {"name":"plugin.timer.end","description":"本首自然结束时停止，换歌或退出时解除。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},"examples":["播完这首就停"],"suggest":4,
   "intents":[{"match":"(?:播放|播|听|放)完这首(?:歌)?(?:以后|后|就|再)?(?:停(?:止)?(?:播放|音乐)?|暂停|关掉音乐)|这首(?:歌)?(?:播|放)完(?:就)?停(?:止)?(?:播放)?","arguments":{}}],"localIntents":true,"localOnly":true},
  {"name":"plugin.timer.cancel","description":"撤销电脑定时，不影响音箱。","readOnly":false,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},"examples":["取消定时"],"suggest":100,
   "intents":[{"match":"(?:取消|关闭|清除)(?:播放|睡眠|音乐)?定时(?:器|暂停|播放|关闭|停止)?","arguments":{}}],"localIntents":true,"localOnly":true},
  {"name":"plugin.timer.after","description":"倒计时结束时暂停、继续或播放歌单。","readOnly":false,"parameters":{"type":"object","properties":{"seconds":{"type":"integer","minimum":1,"maximum":86400},"action":{"type":"string","enum":["pause","resume"]},"playlist":{"type":"string","minLength":1,"maxLength":128}},"required":["seconds","action"],"additionalProperties":false},"examples":["十分钟后暂停"],"suggest":8,
   "intents":[{"match":"(.{1,16}?)(?:之后|以后|后)(?:帮我)?(?:暂停(?:播放|音乐)?|停歌|停止(?:播放|音乐)?|关掉音乐|关音乐)","duration":"seconds","arguments":{"action":"pause"}},
     {"match":"过(.{1,16}?)(?:帮我)?(?:把)?(?:播放|音乐)?(?:暂停|停掉|关掉|停止)","duration":"seconds","arguments":{"action":"pause"}},
     {"match":"(.{1,16}?)(?:之后|以后|后)(?:继续|恢复)(?:播放|放歌|音乐|听歌)?","duration":"seconds","arguments":{"action":"resume"}},
     {"match":"(.{1,16}?)(?:之后|以后|后)(?:播放|放|播)歌单《([^《》]+)》","duration":"seconds","title":"playlist","arguments":{"action":"resume"}}],"localIntents":true,"localOnly":true},
  {"name":"plugin.timer.at","description":"指定本地时间暂停、继续或播放歌单。","readOnly":false,"parameters":{"type":"object","properties":{"minuteOfDay":{"type":"integer","minimum":0,"maximum":1439},"action":{"type":"string","enum":["pause","resume"]},"playlist":{"type":"string","minLength":1,"maxLength":128}},"required":["minuteOfDay","action"],"additionalProperties":false},"examples":["晚上八点播放歌单《晚风》"],"suggest":11,
   "intents":[{"match":"((?:(?:早上|上午|中午|下午|晚上|夜里|凌晨)?[0-9零一二三四五六七八九十两]{1,3}点(?:半|[0-9零一二三四五六七八九十两]{1,3}分?)?|[0-9]{1,2}[:：][0-9]{2}))(?:帮我)?(?:暂停(?:播放|音乐)?|停歌|停止(?:播放|音乐)?|关掉音乐|关音乐)","clock":"minuteOfDay","arguments":{"action":"pause"}},
     {"match":"((?:(?:早上|上午|中午|下午|晚上|夜里|凌晨)?[0-9零一二三四五六七八九十两]{1,3}点(?:半|[0-9零一二三四五六七八九十两]{1,3}分?)?|[0-9]{1,2}[:：][0-9]{2}))(?:继续|恢复)(?:播放|放歌|音乐|听歌)?","clock":"minuteOfDay","arguments":{"action":"resume"}},
     {"match":"((?:(?:早上|上午|中午|下午|晚上|夜里|凌晨)?[0-9零一二三四五六七八九十两]{1,3}点(?:半|[0-9零一二三四五六七八九十两]{1,3}分?)?|[0-9]{1,2}[:：][0-9]{2}))(?:播放|放|播)歌单《([^《》]+)》","clock":"minuteOfDay","title":"playlist","arguments":{"action":"resume"}}],"localIntents":true,"localOnly":true}
]
```
