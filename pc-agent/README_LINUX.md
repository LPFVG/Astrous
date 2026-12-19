此为原作者使用生成式AI对项目进行脱敏提取优化代码后的产物，不代表原作者原版实际效果，滥用后果由二次开发者独自承担。

# Astrous PC Agent — Linux

## 安装

```bash
sudo apt install python3-pip xdotool playerctl
python3 -m pip install websockets pillow
```

X11 会话可用 XTest；Wayland 下鼠标/媒体键可能被合成器限制，建议登录时选择 X11。

## 运行

```bash
export SERVER_URL=ws://YOUR_SERVER_HOST/pc
export PC_TOKEN=服务器上的 PC_TOKEN
export PC_ID=linux-desktop
python3 pc_agent_linux.py
```

## 支持动作

```text
open_app: browser / edge / chrome / vscode / explorer / notepad / calculator / spotify
mouse_move / mouse_click / mouse_scroll
media_play_pause / media_next / media_prev
volume_up / volume_down / mute
lock_screen
screenshot
```

安全边界与 Windows 版相同：固定动作、应用白名单、不执行任意 shell、主动外连服务器。
