此为原作者使用生成式AI对项目进行脱敏提取优化代码后的产物，不代表原作者原版实际效果，滥用后果由二次开发者独自承担。

# PC Agent

手表 -> 服务器 DeepSeek -> 电脑。电脑主动连服务器 WebSocket，不需要公网 IP 或端口映射。

## 安装

Windows:

```bat
pip install websockets pillow
set SERVER_URL=ws://YOUR_SERVER_HOST/pc
set PC_TOKEN=服务器上的 PC_TOKEN
python pc_agent.py
```

macOS / Linux 同理，媒体键、锁屏、截图目前主要按 Windows 实现。

## 安全边界

- 只接受固定动作
- 不接受任意 shell
- 打开应用有白名单
- 服务端和 PC 端各校验一次
- PC 端主动外连，不开放入站端口
- token 独立，不复用 relay token

## 支持动作

- open_app: browser / edge / chrome / vscode / explorer / notepad / calculator / spotify
- media_play_pause
- media_next
- media_prev
- volume_up
- volume_down
- mute
- lock_screen
- screenshot
