# 服务器管理 · `qt_music.admin`

| 调用 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.admin"` | 请求打开管理页，管理操作需要当前服务器的授权。 |
| 宿主能力 `server.administration` 的 `loadPendingUploads()`、`previewUpload(uploadId)` | 列表查询无参数，预览传上传记录 ID | 加载待审核列表，或试听指定上传。 |
| 同一接口的 `approveUpload(uploadId, operationId)`、`rejectUpload(uploadId, operationId, reason)` | 上传记录 ID、操作 ID，驳回时另传原因 | 提交通过或驳回决定。通过 `observe` 和 `snapshot()` 获取处理状态。 |
| 宿主能力 `music.tags` 的 `reviewProposal(proposalId, decision)` | 标签提案 ID 和审核决定 | 审核标签提案，需要标签审核权限。 |

[服务器管理接口](../../interface/IServerAdministrationService.h) · [标签审核参数](../../interface/IMusicTagService.h)
