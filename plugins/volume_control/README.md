# 音量控制

| 接口 | 效果 | 示例 |
| --- | --- | --- |
| volume.set | 设定播放器音量 | 把音量调到三十 |
| volume.adjust | 相对增减，范围限制为 0 到 100 | 声音小一点 |
| mute.set | 静音或恢复声音 | 取消静音 |

由现有播放内核执行并回读。停用后不再提供上述对话和终端指令，手动音量控件仍可使用。

```qtmusic-tools
[
  {"bindingPlugin":"qt_music.volume_control","name":"volume.set","suggest":5,"description":"将音乐音量设为 0 到 100；用户说调大或调小时先用 status 读取当前音量，再小幅调整。返回实际音量，不控制视频音量。","readOnly":false,"parameters":{"type":"object","properties":{"value":{"type":"integer","minimum":0,"maximum":100}},"required":["value"],"additionalProperties":false},
   "direct":[
     {"match":"(?:把|将)?(?:音乐|播放器)?(?:音量|声音)(?:给我)?(?:(?:调(?:整)?|改|设置|设|拉|开)?(?:到|成|至|为)?|(?:降低?|升高?|调低|调高|大|小)(?:到|至))(?:百分之)?([0-9零一二三四五六七八九十百两]{1,6})%?","integer":"value"},
     {"match":"(?:把)?(?:音量|声音)(?:调到|开到|调成|设为)?一半","arguments":{"value":50}},
     {"match":"(?:把)?(?:音量|声音)(?:拉满|开到最大|调到最大)","arguments":{"value":100}}],
   "examples":["把音量调到三十"]},
  {"bindingPlugin":"qt_music.volume_control","name":"volume.adjust","description":"按相对值调整当前音乐音量，自动限制在 0 到 100，返回实际音量。","readOnly":false,"parameters":{"type":"object","properties":{"delta":{"type":"integer","minimum":-100,"maximum":100}},"required":["delta"],"additionalProperties":false},
   "direct":[
     {"match":"(?:把)?(?:音量|声音)?(?:再)?(?:调|开|放|加)?大(?:声)?(?:一)?(?:点儿?|些)|响一点|调(?:大|高)(?:一点)?音量","arguments":{"delta":5}},
     {"match":"(?:把)?(?:音量|声音)?(?:再)?(?:调|开|放)?小(?:声)?(?:一)?(?:点儿?|些)|轻一点|调(?:小|低)(?:一点)?音量","arguments":{"delta":-5}},
     {"match":"(?:把)?(?:音量|声音)(?:调大|调高|增加|加|提高|增大)([0-9零一二三四五六七八九十百两]{1,6})(?:格|%)?","integer":"delta"},
     {"match":"(?:把)?(?:音量|声音)(?:调小|调低|降低|减少|减|减小)([0-9零一二三四五六七八九十百两]{1,6})(?:格|%)?","integer":"delta","negative":true}],
   "examples":["声音小一点","音量加十"]},
  {"bindingPlugin":"qt_music.volume_control","name":"mute.set","description":"设置音乐静音；muted=true 静音，false 恢复声音。","readOnly":false,"parameters":{"type":"object","properties":{"muted":{"type":"boolean"}},"required":["muted"],"additionalProperties":false},
   "direct":[
     {"match":"(?:开启|打开|开|设置为|切换到)?静音(?:模式)?|(?:把)?声音关掉|关闭声音","arguments":{"muted":true}},
     {"match":"(?:取消|关闭|解除|关掉|关了|关)静音(?:模式)?|(?:恢复|打开)声音","arguments":{"muted":false}}],
   "examples":["静音","恢复声音"]}
]
```
