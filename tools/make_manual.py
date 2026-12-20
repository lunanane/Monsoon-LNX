"""Builds docs/Monsoon-LNX_manual.pdf from the parts in docs/manual/.

    python tools/make_manual.py

Runs gen_panels.py (panels.html, buttons.html) and gen_voices.py
(voices.html), then joins manual_head.html, panels.html, manual_body.html,
voices.html, buttons.html and manual_tail.html into build/manual/manual.html and prints it to PDF with headless Edge (or
Chrome). The HTML parts are the source; the PDF is the deliverable.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PARTS = ["manual_head.html", "panels.html", "manual_body.html", "voices.html",
         "buttons.html", "manual_tail.html"]
GENERATORS = ["gen_panels.py", "gen_voices.py"]
BROWSERS = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
]


def main():
    src = os.path.join(ROOT, "docs", "manual")
    for g in GENERATORS:
        subprocess.run([sys.executable, os.path.join(src, g)], check=True, cwd=src)
    html = "".join(open(os.path.join(src, p), encoding="utf-8").read() for p in PARTS)
    out_dir = os.path.join(ROOT, "build", "manual")
    os.makedirs(out_dir, exist_ok=True)
    page = os.path.join(out_dir, "manual.html")
    with open(page, "w", encoding="utf-8") as f:
        f.write(html)
    pdf = os.path.join(ROOT, "docs", "Monsoon-LNX_manual.pdf")
    browser = next((b for b in BROWSERS if os.path.exists(b)), None)
    if not browser:
        sys.exit("no Edge or Chrome found; the HTML is at " + page)
    subprocess.run([browser, "--headless", "--disable-gpu", "--no-pdf-header-footer",
                    "--print-to-pdf=" + pdf, "file:///" + page.replace("\\", "/")],
                   check=True, timeout=120)
    print("wrote", pdf)


if __name__ == "__main__":
    main()
