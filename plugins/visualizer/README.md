# 音乐可视化 · `qt_music.visualizer`

| 宿主通知 | 插件读取的参数 | 效果 |
| --- | --- | --- |
| `music.playback.snapshot` | `sessionId`、`playing` | 设置当前可视化会话。正在播放且页面可见时，插件订阅音频分析帧。 |
| `music.audio.frame` | 相同的 `sessionId`，音量 `rms`、峰值 `peak`、频段列表 `bands`、节拍 `beat` 和置信度 `confidence`，可附 `visualBands`、`spectralMagnitudes`、`timestampMs` | 更新歌词页中的实时频谱、星环或粒子效果。切歌后丢弃旧会话的帧。 |

## AI 可调用工具

- `plugin.visual.mode` 切换可视化样式，0 流光频谱、1 星环脉冲、2 粒子音浪。 例如“把可视化切到星环脉冲”。
- `plugin.visual.intensity` 调整动感强度，范围 50 到 150。 例如“动感强度调到一百二十”。
- `plugin.visual.motion` 开启或关闭音乐可视化的动态效果。 例如“打开可视化动效”。

```qtmusic-tools
[
  {"name":"plugin.visual.mode","description":"切换可视化样式，0 流光频谱、1 星环脉冲、2 粒子音浪。","readOnly":false,"parameters":{"type":"object","properties":{"mode":{"type":"integer","minimum":0,"maximum":2}},"required":["mode"],"additionalProperties":false},"localIntents":true,"examples":["把可视化切到星环脉冲"],
   "intents":[
      {"match":"(?:把|将)?(?:音乐)?(?:可视化|频谱)?(?:效果|样式|模式)?(?:切换|切|换|改|调|设(?:置)?)(?:成|到|为)(?:流光频谱|频谱)(?:模式)?","arguments":{"mode":0}},
      {"match":"(?:把|将)?(?:音乐)?(?:可视化|频谱)?(?:效果|样式|模式)?(?:切换|切|换|改|调|设(?:置)?)(?:成|到|为)(?:星环脉冲|星环)(?:模式)?","arguments":{"mode":1}},
      {"match":"(?:把|将)?(?:音乐)?(?:可视化|频谱)?(?:效果|样式|模式)?(?:切换|切|换|改|调|设(?:置)?)(?:成|到|为)(?:粒子音浪|粒子)(?:模式)?","arguments":{"mode":2}}
   ]},
  {"name":"plugin.visual.intensity","description":"调整动感强度，范围 50 到 150。","readOnly":false,"parameters":{"type":"object","properties":{"value":{"type":"integer","minimum":50,"maximum":150}},"required":["value"],"additionalProperties":false},"localIntents":true,"examples":["动感强度调到一百二十"],
   "intents":[
      {"match":"(?:把|将)?(?:可视化)?(?:动感|动效|频谱)强度(?:调|设(?:置)?|改)(?:到|为|成)([0-9零一二三四五六七八九十百两]{1,6})%?","integer":"value"}
   ]},
  {"name":"plugin.visual.motion","description":"开启或关闭音乐可视化的动态效果。","readOnly":false,"parameters":{"type":"object","properties":{"enabled":{"type":"boolean"}},"required":["enabled"],"additionalProperties":false},"localIntents":true,"examples":["打开可视化动效"],
   "intents":[
      {"match":"(?:打开|开启|开)(?:音乐)?可视化(?:动态效果|动效)","arguments":{"enabled":true}},
      {"match":"(?:关掉|关闭|关)(?:音乐)?可视化(?:动态效果|动效)","arguments":{"enabled":false}}
   ]}
]
```
