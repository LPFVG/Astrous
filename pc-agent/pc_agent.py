#!/usr/bin/env python3
"""Small allowlisted PC agent for the CyberEyes watch.

Run on the PC:
    pip install websockets pillow
    set SERVER_URL=ws://YOUR_SERVER_HOST/pc
    set PC_TOKEN=YOUR_PC_TOKEN
    python pc_agent.py

The agent only accepts fixed actions. It never runs arbitrary shell commands.
"""
import asyncio
import ctypes
import datetime
import json
import os
import platform
import subprocess
import sys
import webbrowser
from pathlib import Path

import websockets

SERVER_URL = os.getenv("SERVER_URL", "ws://YOUR_SERVER_HOST/pc").rstrip("/")
PC_TOKEN = os.getenv("PC_TOKEN", "")
PC_ID = os.getenv("PC_ID", "default")
SYSTEM = platform.system()

ALLOWED_APPS = {"browser", "edge", "chrome", "vscode", "explorer", "notepad", "calculator", "spotify"}


def press_key(vk: int):
    if SYSTEM != "Windows":
        raise RuntimeError("media keys are only implemented on Windows")
    user32 = ctypes.windll.user32
    user32.keybd_event(vk, 0, 0, 0)
    user32.keybd_event(vk, 0, 2, 0)


def open_app(app: str) -> str:
    app = (app or "").lower().strip()
    if app not in ALLOWED_APPS:
        raise RuntimeError("app not allowlisted")
    if app == "browser":
        webbrowser.open("https://www.bing.com")
        return "已打开浏览器"
    if SYSTEM == "Windows":
        cmds = {
            "edge": ["msedge.exe"],
            "chrome": ["chrome.exe"],
            "vscode": ["code.cmd"],
            "explorer": ["explorer.exe"],
            "notepad": ["notepad.exe"],
            "calculator": ["calc.exe"],
            "spotify": ["spotify.exe"],
        }
        subprocess.Popen(cmds[app])
    elif SYSTEM == "Darwin":
        names = {"vscode": "Visual Studio Code", "explorer": "Finder", "notepad": "TextEdit",
                 "calculator": "Calculator", "spotify": "Spotify", "edge": "Microsoft Edge",
                 "chrome": "Google Chrome"}
        subprocess.Popen(["open", "-a", names.get(app, app)])
    else:
        cmds = {"vscode": ["code"], "explorer": ["xdg-open", "."], "notepad": ["gedit"],
                "calculator": ["gnome-calculator"], "spotify": ["spotify"],
                "edge": ["microsoft-edge"], "chrome": ["google-chrome"]}
        subprocess.Popen(cmds.get(app, [app]))
    return f"已打开 {app}"


def mouse_event(flags: int, dx: int = 0, dy: int = 0, data: int = 0):
    if SYSTEM != "Windows":
        raise RuntimeError("mouse control is only implemented on Windows")
    ctypes.windll.user32.mouse_event(flags, dx, dy, data, 0)


def execute(action: str, app: str = "", args: dict | None = None) -> str:
    args = args or {}
    if action == "mouse_move":
        mouse_event(0x0001, int(args.get("dx", 0)), int(args.get("dy", 0)))
        return "移动"
    if action == "mouse_click":
        button = int(args.get("button", 1))
        down, up = (0x0002, 0x0004) if button != 2 else (0x0008, 0x0010)
        mouse_event(down); mouse_event(up)
        return "左键" if button != 2 else "右键"
    if action == "mouse_scroll":
        mouse_event(0x0800, 0, 0, int(args.get("wheel", 0)) * 120)
        return "滚动"
    if action == "open_app":
        return open_app(app)
    if action == "media_play_pause":
        press_key(0xB3); return "播放/暂停"
    if action == "media_next":
        press_key(0xB0); return "下一首"
    if action == "media_prev":
        press_key(0xB1); return "上一首"
    if action == "volume_up":
        press_key(0xAF); return "音量加"
    if action == "volume_down":
        press_key(0xAE); return "音量减"
    if action == "mute":
        press_key(0xAD); return "静音切换"
    if action == "lock_screen":
        if SYSTEM == "Windows":
            ctypes.windll.user32.LockWorkStation(); return "已锁屏"
        raise RuntimeError("lock_screen only implemented on Windows")
    if action == "screenshot":
        from PIL import ImageGrab
        out = Path.home() / "Pictures" / f"cybereyes_{datetime.datetime.now():%Y%m%d_%H%M%S}.png"
        out.parent.mkdir(parents=True, exist_ok=True)
        ImageGrab.grab().save(out)
        return f"截图已保存到 {out}"
    raise RuntimeError("unsupported action")


async def main():
    if not PC_TOKEN:
        print("PC_TOKEN is empty; set it to the same value as the server.", file=sys.stderr)
        return
    url = f"{SERVER_URL}?token={PC_TOKEN}&id={PC_ID}"
    while True:
        try:
            async with websockets.connect(url, ping_interval=20, ping_timeout=20) as ws:
                print(f"PC agent connected: {url}")
                async for raw in ws:
                    msg = json.loads(raw)
                    if msg.get("type") != "command":
                        continue
                    try:
                        result = execute(msg.get("action", ""), msg.get("app", ""), msg.get("args", {}))
                        await ws.send(json.dumps({"type": "result", "id": msg.get("id"), "ok": True, "message": result}, ensure_ascii=False))
                    except Exception as e:
                        await ws.send(json.dumps({"type": "result", "id": msg.get("id"), "ok": False, "message": str(e)}, ensure_ascii=False))
        except Exception as e:
            print(f"PC agent disconnected: {e}; reconnecting in 3s")
            await asyncio.sleep(3)


if __name__ == "__main__":
    asyncio.run(main())
