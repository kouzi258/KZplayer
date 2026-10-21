# 桌宠内语音开关

用户要求取消独立语音界面，直接接入桌宠，并提供语音助手开关；沿用已授权直接实施的偏好。

DeepSeek Voice 保留为无页面的后台插件，继续复用现有 MCP、宿主音频队列和最终回复观察。取消 IPluginWidget/IPluginWidgetPresentation 与导航元数据，不创建任何页面。桌宠设置与右键菜单提供同一个“开启语音助手”选项，复用 DeepSeekVoice/v1/autoRead 保存状态，保留已设置的音量与心跳偏好。

桌宠通过同步 assistant.voice.configure 事件发布 enabled 和 active；active 表示桌宠插件已经启动。后台插件仅在 active && enabled 时朗读，关闭或桌宠停止时立即取消自身任务。后台启动时发出 assistant.voice.settings.query，已运行的桌宠回应当前配置，解决任意加载顺序及后台重载。启停及设置变更建立历史基线，不重读旧回复。桌宠停用不覆盖用户的 enabled 偏好。

验证无页面 DLL、最终回复去重、开关取消、无桌宠时不朗读、两种启动顺序、桌宠停止、持久化和右键/设置同步。MCP 与宿主播放实现保持原有链路，更新两个业务 DLL 和完整运行包。
