#!/usr/bin/env python3
"""Linux PC agent for the Astrous watch.

Install:
    python3 -m pip install websockets pillow
Run:
    SERVER_URL=ws://YOUR_SERVER_HOST/pc \
    PC_TOKEN=YOUR_TOKEN \
    PC_ID=linux-desktop \
    python3 pc_agent_linux.py

It accepts only the same allowlisted actions as the Windows agent.
Linux desktop control uses X11/XTest when available, with xdotool/pactl/
playerctl/loginctl fallbacks for common desktop environments. Wayland
compositors may restrict synthetic input; use an X11 session for full control.
"""
import asyncio
import ctypes
import ctypes.util
import datetime
import json
import os
import platform
import shutil
import subprocess
import sys
import webbrowser
from pathlib import Path

import websockets

SERVER_URL = os.getenv("SERVER_URL", "ws://YOUR_SERVER_HOST/pc").rstrip("/")
PC_TOKEN = os.getenv("PC_TOKEN", "")
PC_ID = os.getenv("PC_ID", "linux-desktop")
ALLOWED_APPS = {"browser", "edge", "chrome", "vscode", "explorer", "notepad", "calculator", "spotify"}

_x11 = None
_xtst = None
_display = None


def _load_x11():
    global _x11, _xtst, _display
    if _display:
        return True
    if not os.environ.get("DISPLAY"):
        return False
    try:
        name = ctypes.util.find_library("X11") or "libX11.so.6"
        tname = ctypes.util.find_library("Xtst") or "libXtst.so.6"
        _x11 = ctypes.CDLL(name)
        _xtst = ctypes.CDLL(tname)
        _x11.XOpenDisplay.restype = ctypes.c_void_p
        _x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        _x11.XStringToKeysym.restype = ctypes.c_ulong
        _x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
        _x11.XKeysymToKeycode.restype = ctypes.c_uint
        _x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        _x11.XFlush.argtypes = [ctypes.c_void_p]
        _x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        _xtst.XTestFakeRelativeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
        _xtst.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        _xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        _display = _x11.XOpenDisplay(None)
        if not _display:
            return False
        return True
    except Exception:
        return False


def _run(cmd, timeout=4):
    try:
        p = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           timeout=timeout, check=False)
        return p.returncode == 0
    except Exception:
        return False


def _which(*names):
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    return None


def press_x11_keysym(keysym_name: str) -> bool:
    if not _load_x11():
        return False
    ks = _x11.XStringToKeysym(keysym_name.encode())
    kc = _x11.XKeysymToKeycode(_display, ks)
    if not kc:
        return False
    _xtst.XTestFakeKeyEvent(_display, kc, 1, 0)
    _xtst.XTestFakeKeyEvent(_display, kc, 0, 0)
    _x11.XFlush(_display)
    return True


def mouse_event(flags: int, dx: int = 0, dy: int = 0, data: int = 0):
    if _load_x11():
        if flags & 0x0001:
            _xtst.XTestFakeRelativeMotionEvent(_display, dx, dy, 0)
            _x11.XFlush(_display)
            return
        if flags & 0x0002:
            _xtst.XTestFakeButtonEvent(_display, 1, 1, 0)
            _xtst.XTestFakeButtonEvent(_display, 1, 0, 0)
            _x11.XFlush(_display)
            return
        if flags & 0x0008:
            _xtst.XTestFakeButtonEvent(_display, 3, 1, 0)
            _xtst.XTestFakeButtonEvent(_display, 3, 0, 0)
            _x11.XFlush(_display)
            return
        if flags & 0x0800:
                                                                 
            btn = 4 if data > 0 else 5
            for _ in range(max(1, abs(int(data)))):
                _xtst.XTestFakeButtonEvent(_display, btn, 1, 0)
                _xtst.XTestFakeButtonEvent(_display, btn, 0, 0)
            _x11.XFlush(_display)
            return
                                                 
    xdo = _which("xdotool")
    if flags & 0x0001 and xdo:
        _run([xdo, "mousemove_relative", "--", str(dx), str(dy)])
        return
    if flags & 0x0002 and xdo:
        _run([xdo, "click", "1"])
        return
    if flags & 0x0008 and xdo:
        _run([xdo, "click", "3"])
        return
    if flags & 0x0800 and xdo:
        btn = "4" if data > 0 else "5"
        _run([xdo, "click", "--repeat", str(max(1, abs(int(data)))), btn])
        return
    raise RuntimeError("鼠标控制需要 X11（XTest 或 xdotool）；Wayland 下请改用 X11 会话")


def press_key(vk: int = 0, keysym: str = ""):
                                                                        
    if keysym:
        if _load_x11() and press_x11_keysym(keysym):
            return
        xdo = _which("xdotool")
        if xdo and _run([xdo, "key", keysym]):
            return
                                                               
    if keysym in ("XF86AudioPlay", "XF86AudioPause"):
        if _which("playerctl") and _run(["playerctl", "play-pause"]):
            return
    if keysym == "XF86AudioNext" and _which("playerctl") and _run(["playerctl", "next"]):
        return
    if keysym == "XF86AudioPrev" and _which("playerctl") and _run(["playerctl", "previous"]):
        return
    if keysym in ("XF86AudioRaiseVolume", "XF86AudioLowerVolume", "XF86AudioMute"):
        if _which("pactl"):
            arg = {"XF86AudioRaiseVolume": "+5%", "XF86AudioLowerVolume": "-5%", "XF86AudioMute": "toggle"}[keysym]
            if _run(["pactl", "set-sink-volume", "@DEFAULT_SINK@", arg] if keysym != "XF86AudioMute" else ["pactl", "set-sink-mute", "@DEFAULT_SINK@", "toggle"]):
                return
    raise RuntimeError("媒体键控制不可用；请确认在 X11 会话并安装 xdotool/playerctl")


def open_app(app: str) -> str:
    app = (app or "").lower().strip()
    if app not in ALLOWED_APPS:
        raise RuntimeError("app not allowlisted")
    if app == "browser":
        webbrowser.open("https://www.bing.com")
        return "已打开浏览器"
    choices = {
        "edge": ["microsoft-edge", "microsoft-edge-stable", "microsoft-edge-beta"],
        "chrome": ["google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "chrome"],
        "vscode": ["code", "code-insiders"],
        "explorer": ["nautilus", "thunar", "dolphin", "nemo", "pcmanfm"],
        "notepad": ["gedit", "xed", "kate", "leafpad", "mousepad"],
        "calculator": ["gnome-calculator", "kcalc", "mate-calc", "qalculate-gtk"],
        "spotify": ["spotify", "flatpak"],
    }[app]
    if app == "explorer":
        _run(["xdg-open", "."]); return "已打开文件管理器"
    for c in choices:
        if _which(c):
            cmd = [c]
            if c == "flatpak": cmd = ["flatpak", "run", "com.spotify.Client"]
            subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            return f"已打开 {app}"
    raise RuntimeError(f"未找到应用: {app}（可用 {', '.join(choices)}）")


def lock_screen() -> str:
    for cmd in (["loginctl", "lock-session"], ["xdg-screensaver", "lock"],
                ["gnome-screensaver-command", "-l"], ["swaylock"]):
        if _which(cmd[0]) and _run(cmd, timeout=3):
            return "已锁屏"
    raise RuntimeError("未找到可用的锁屏命令（loginctl/xdg-screensaver/swaylock）")


def screenshot() -> str:
    out = Path.home() / "Pictures" / f"astrous_{datetime.datetime.now():%Y%m%d_%H%M%S}.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    try:
        from PIL import ImageGrab
        ImageGrab.grab().save(out)
        return f"截图已保存到 {out}"
    except Exception:
        pass
    for cmd in (["grim", str(out)], ["scrot", str(out)], ["import", "-window", "root", str(out)]):
        if _which(cmd[0]) and _run(cmd, timeout=5):
            return f"截图已保存到 {out}"
    raise RuntimeError("截图失败：请安装 pillow、grim、scrot 或 imagemagick")


def execute(action: str, app: str = "", args: dict | None = None) -> str:
    args = args or {}
    if action == "mouse_move":
        mouse_event(0x0001, int(args.get("dx", 0)), int(args.get("dy", 0))); return "移动"
    if action == "mouse_click":
        button = int(args.get("button", 1))
        mouse_event(0x0002 if button != 2 else 0x0008); return "左键" if button != 2 else "右键"
    if action == "mouse_scroll":
        mouse_event(0x0800, 0, 0, int(args.get("wheel", 0))); return "滚动"
    if action == "open_app":
        return open_app(app)
    if action == "media_play_pause":
        press_key(keysym="XF86AudioPlay"); return "播放/暂停"
    if action == "media_next":
        press_key(keysym="XF86AudioNext"); return "下一首"
    if action == "media_prev":
        press_key(keysym="XF86AudioPrev"); return "上一首"
    if action == "volume_up":
        press_key(keysym="XF86AudioRaiseVolume"); return "音量加"
    if action == "volume_down":
        press_key(keysym="XF86AudioLowerVolume"); return "音量减"
    if action == "mute":
        press_key(keysym="XF86AudioMute"); return "静音切换"
    if action == "lock_screen":
        return lock_screen()
    if action == "screenshot":
        return screenshot()
    raise RuntimeError("unsupported action")


async def main():
    if not PC_TOKEN:
        print("PC_TOKEN is empty; set it to the same value as the server.", file=sys.stderr)
        return
    if platform.system() != "Linux":
        print("This agent targets Linux; on Windows use pc_agent.py", file=sys.stderr)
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
