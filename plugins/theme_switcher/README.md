# 主题切换 · `qt_music.theme_switcher`

| 调用或通知 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `capability="ui.theme-selector"` | 打开主题选择页。 |
| 调用 `themeManager()->setTheme(themeId)` | `themeId` 从 `availableThemes()` 取得 | 应用所选主题并刷新已登记的控件。 |
| 调用 `themeManager()->setBackgroundImage(filePath, &error)` | 本地图片路径和错误输出 | 更换当前主题的背景。失败返回 `false`，原因写入 `error`。 |
| 监听宿主 `theme.changed` | `themeId`、`displayName`、`apiVersion`、`revision`、`tokens` | 获取生效后的主题和颜色等样式值。换主题请调用上方的 `setTheme`。 |

## AI 可调用工具

- `plugin.theme.list` 查看当前主题和可用主题。 例如“查看当前主题”。
- `plugin.theme.set` 切换到已安装的主题并核对生效结果。 例如“把主题换成暖纸”。

```qtmusic-tools
[
  {"name":"plugin.theme.list","description":"查看当前主题和可用主题。","readOnly":true,"parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false},"localIntents":true,"examples":["查看当前主题"],
   "intents":[
      {"match":"(?:查询|查看|看看|列出)?(?:当前主题|现在的主题|可用主题|主题列表|有哪些主题)(?:是什么)?","arguments":{}}
   ]},
  {"name":"plugin.theme.set","description":"切换到已安装的主题并核对生效结果。","readOnly":false,"parameters":{"type":"object","properties":{"id":{"type":"string","enum":["warm_paper","midnight_forest","stage_dark","studio_light","cyberpunk","tavern_adventure"]}},"required":["id"],"additionalProperties":false},"localIntents":true,"suggest":8,"examples":["把主题换成暖纸"],
   "intents":[
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)暖纸(?:主题|皮肤)?","arguments":{"id":"warm_paper"}},
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)午夜森林(?:主题|皮肤)?","arguments":{"id":"midnight_forest"}},
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)月下行舟(?:主题|皮肤)?","arguments":{"id":"stage_dark"}},
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)湖畔日落(?:主题|皮肤)?","arguments":{"id":"studio_light"}},
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)赛博朋克(?:主题|皮肤)?","arguments":{"id":"cyberpunk"}},
      {"match":"(?:把|将)?(?:软件)?(?:主题|皮肤)?(?:换|切换|切|改|调|设(?:置)?)(?:成|到|为)酒馆冒险(?:主题|皮肤)?","arguments":{"id":"tavern_adventure"}}
   ]}
]
```
