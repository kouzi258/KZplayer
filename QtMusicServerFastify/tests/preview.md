# QtMusic 本机测试

解压到独立目录，在安装了 Node.js 22 和 pnpm 的 Windows 电脑上双击 Preview-Admin.cmd。首次运行需联网安装依赖。
也可在此目录依次执行 `pnpm install --prod --frozen-lockfile` 和 `pnpm start`，然后打开 <http://127.0.0.1:21643/>。

本机预览使用临时密钥、独立数据目录和 144 条示例记录，仅监听本机回环地址。不需要 MySQL、SSH 或正式管理员密钥。示例曲目用于索引，审核区提供可试听的测试音频。
预览一小时后自动关闭，可按 Ctrl+C 提前结束。该包仅供演示管理网页，正式部署请使用 release/server 下的 Linux 压缩包 QtMusicServer-Linux.tar.gz。
