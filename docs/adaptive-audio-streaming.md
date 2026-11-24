# 自动流畅播放

局域网音乐新增“自动（流畅优先）”，新配置默认启用。明确选择过“原始音质”的配置继续保留，可在局域网音乐页面的音质下拉框切换为自动，或设置 `Lan/PreferredQualityProfile=auto`。

## 选档与转码

服务端根据客户端当前播放连接的接收速度、卡顿和稳定播放时长选档，每个客户端独立反馈。

| 档位 | AAC 目标码率 | 用途 |
| --- | --- | --- |
| speech-saver | 48 kbps，单声道、24 kHz | 弱网应急 |
| data-saver | 96 kbps | 网络未知时默认 |
| balanced | 128 kbps，双声道、48 kHz | 网络稳定后升档 |
| high | 256 kbps | 保留原有手动高音质选项，自动模式不使用 |

速度按十进制 kbps 计算，保留约一半带宽余量：测量值低于 192 kbps 时选 48，192–255 时最多 96，256 及以上最多 128。首次不直接升到 128。连续卡顿可立即从 128 降至 96、从 96 降至 48；可直接使用已准备的 48 档，减少等待。稳定播放至少 60 秒并且仍有近期速度样本，才允许在下一首升一级，播放过程中不主动升档。

FFmpeg 在现有后台队列中生成带 faststart 元数据的 M4A 文件，相同源文件版本与档位共用缓存。原有 high/data-saver 的编码版本及缓存标识不变。默认一个转码任务并行运行，每个编码任务限制两个线程；编码最长 10 分钟，工具探测与输出校验也有超时。首次准备需要完成整首转码，因此超大文件首次播放可能出现准备等待；这不是 HLS 分段转码。后续播放使用缓存。96/128 档准备好后会预备同曲的 48 档，供弱网时快速切换。

客户端收到 preparing 会保持等待，每 1–5 秒轮询，整体等待上限 180 秒；单次请求 15 秒超时，短时网络失败最多重试 3 次。自动模式无法转码时显示明确错误，避免无提示地重新拉取大体积原文件。服务器任务可继续完成，下次播放可命中缓存。

## 播放恢复与缓存

- 播放后持续缓冲 2 秒触发降档；首次启动的缓冲等待 8 秒后才考虑降档，避免正常启动被误判。
- 重新打开低码率流后跳转到之前的位置。准备期间暂停会保持暂停，停止、切歌会作废旧请求，拖动进度会更新恢复位置。
- 使用通过 Range、长度、版本校验的实际网络字节测量速度，排除首批突发数据。速度下降立即更新，回升缓慢平滑；样本超过 60 秒不再用于升档。缓存命中和后台下载不作为播放带宽样本。
- 48/96/128 档的新缓存项使用至多 32 KiB 分片，避免等待默认 512 KiB 分片收齐才出声。已有缓存清单仍可使用。
- 缓冲及弱网时取消下一首预取，将带宽留给当前播放。低码率版本继续支持 HEAD、ETag、Range 和离线缓存，身份按实际档位隔离。
- 下载始终走原文件接口，保持原始文件内容及原来的断点续传能力。

## 服务端接口

配对设备凭据或现有有效账户认证：

```http
POST /media/representations/:mediaId/auto/prepare
Authorization: Bearer <token>
Content-Type: application/json

{"network":{"throughput_kbps":120,"current_profile":"data-saver","rebuffer_count":1,"stable_seconds":0}}
```

`network` 可省略；所有字段都是不可信提示，服务端检查类型、范围并只选择固定编码档。没有客户端提供的 FFmpeg 参数或文件路径。

响应沿用 `{code,message,payload}`。`payload.state` 为 ready/preparing/unavailable/failed，`requested_profile` 为 auto，`selected_profile` 为选定档，`actual_profile` 只在准备完成时存在有效值，`fallback` 固定为 null。ready 提供 `representation.content_url`；preparing 返回 202 和 `retry_after_seconds` / `Retry-After`，客户端继续 POST 相同提示。unavailable 返回 503，failed 返回 422。不存在媒体返回 404，未认证返回 401。

内容地址形如 `/media/representations/:mediaId/speech-saver/content`，继续携带认证，可请求 `Range: bytes=...`。客户端只接受同源内容地址，保留证书指纹固定策略，不跟随准备接口重定向。

## 部署

Docker 镜像已包含 FFmpeg/ffprobe，新部署默认 `TRANSCODING_ENABLED=true`。已有 `.env` 若显式为 false，需要改为 true 并更新、重启服务。非 Docker 部署需要安装工具并确保在 PATH 中，或设置 `QTMUSIC_FFMPEG_PATH` 和 `QTMUSIC_FFPROBE_PATH`。原文件目录不被转码修改；派生文件存储在现有 representations 缓存目录，继续受磁盘配额和清理控制。

本次更改已在本地构建验证，没有自动部署到远端服务器。应用环境需要同时更新服务端和客户端。工具缺失、禁用转码、旧服务端均会明确提示，可通过手动音质选项选择原始文件播放。

## 验证

服务端测试覆盖默认/弱网/卡顿选档、升档滞回、非法提示、认证、并发请求合并、缓存复用、Range/HEAD/416、工具缺失与原始下载。使用本机真实 FFmpeg 生成并验证 48 kbps 单声道 AAC，确认 faststart、文件缩小及 Range 读取。

客户端测试覆盖准备轮询、短时断网、取消、同源地址约束、不回退原文件、降档后位置恢复、暂停/停止/拖动、手动音质保持及最低档不循环切换。HTTP 限速集成以 16 KiB/s 验证小分片启动和带宽反馈；真实服务器跨机器网络环境仍需部署后验收。

本地结果：服务端 15 项通过；客户端 8 组 CTest 通过；播放协调器 13 项通过；HTTP 缓存集成 17 项通过。主程序和局域网音乐插件已成功编译。

编码参数参考 [FFmpeg AAC 编码器文档](https://ffmpeg.org/ffmpeg-codecs.html#aac)；M4A 使用 [MOV/MP4 faststart](https://ffmpeg.org/ffmpeg-formats.html#mov_002c-mp4_002c-ismv)。
