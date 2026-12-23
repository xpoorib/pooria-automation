"""A plain window for the desktop tests to act on. It reports what it really
received to a JSON file, so the tests never rely on the automation's own word.
"""
import json
import sys
import tkinter as tk

out = sys.argv[1]
root = tk.Tk()
root.title("PA Target Window")
root.geometry("420x300+120+110")
clicks = []


def select_all(event):
    text.tag_add("sel", "1.0", "end-1c")
    return "break"


text = tk.Text(root, height=6, width=44)
text.pack()
# Tk's own meaning of this shortcut differs between platforms.
text.bind("<Command-a>" if sys.platform == "darwin" else "<Control-a>", select_all)
pad = tk.Canvas(root, width=400, height=150, background="#ff0000", highlightthickness=0)
pad.pack()
for number in (1, 2, 3):
    pad.bind(f"<Button-{number}>", lambda e, n=number: clicks.append([n, e.x, e.y]))
pad.bind("<Double-Button-1>", lambda e: clicks.append(["double", e.x, e.y]))
wheel = []
pad.bind("<MouseWheel>", lambda e: wheel.append(e.delta))
pad.bind("<Button-4>", lambda e: wheel.append(1))
pad.bind("<Button-5>", lambda e: wheel.append(-1))


def report():
    state = {
        "text": text.get("1.0", "end-1c"),
        "clicks": clicks,
        "wheel": wheel,
        "pad": [pad.winfo_rootx(), pad.winfo_rooty()],
        "size": [root.winfo_width(), root.winfo_height()],
        "at": [root.winfo_rootx(), root.winfo_rooty()],
        "state": root.state(),
    }
    with open(out + ".tmp", "w", encoding="utf-8") as f:
        json.dump(state, f)
    try:
        import os

        os.replace(out + ".tmp", out)
    except OSError:
        pass
    root.after(60, report)


root.lift()
text.focus_force()
report()
root.mainloop()
