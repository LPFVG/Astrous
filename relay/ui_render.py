                                                                          
                                                                                         
                                                            
import json, sys
from PIL import Image, ImageDraw, ImageFont

W, H = 410, 502
CREAM = (242, 235, 221)
NAVY = (31, 42, 68)
MUTED = (138, 129, 115)
LINE = (214, 204, 187)
FONT = "/opt/ds-relay/ui/NotoSansSC-Regular.ttf"
FALLBACK = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

def font(size, bold=False):
    for p in ([FONT, FALLBACK] if not bold else [FONT, FALLBACK]):
        try:
            return ImageFont.truetype(p, size)
        except Exception:
            pass
    return ImageFont.load_default()

def wrap(draw, text, maxw, f):
    out, cur = [], ""
    for ch in text:
        if ch == "\n":
            out.append(cur); cur = ""; continue
        if draw.textlength(cur + ch, font=f) > maxw and cur:
            out.append(cur); cur = ch
        else:
            cur += ch
    if cur or not out:
        out.append(cur)
    return out

def main():
    data = json.load(sys.stdin)
    title = data.get("title") or "Script UI"
    labels = data.get("labels") or []
    buttons = data.get("buttons") or []
    img = Image.new("RGB", (W, H), CREAM)
    d = ImageDraw.Draw(img)
            
    d.text((24, 22), title, font=font(28), fill=NAVY)
    d.text((320, 34), "Close", font=font(14), fill=NAVY)
    d.rounded_rectangle((316, 24, 392, 58), radius=12, outline=LINE, width=2)
    y = 92
    for text in labels:
        f = font(18)
        for ln in wrap(d, text, 362, f):
            d.text((24, y), ln, font=f, fill=NAVY)
            y += 28
        y += 8
    for b in buttons:
        if y + 46 > H - 20:
            break
        d.rounded_rectangle((24, y, 386, y + 46), radius=14, fill=NAVY)
        tx = b.get("text") or b
        if isinstance(tx, dict):
            tx = tx.get("text") or ""
        f = font(18)
        tw = d.textlength(str(tx), font=f)
        d.text(((W - tw) / 2, y + 11), str(tx), font=f, fill=CREAM)
        y += 56
                                                              
    d.line((24, H - 36, 386, H - 36), fill=LINE, width=1)
    d.text((24, H - 28), "watch 410x502 · simulated screen", font=font(12), fill=MUTED)
    img.save(sys.argv[1], "PNG")

if __name__ == "__main__":
    main()
