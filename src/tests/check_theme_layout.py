"""用真实浏览器回归 Codex 任务行嵌套选中状态，所有产物写入指定临时目录。"""
from pathlib import Path
import argparse
import json
import os
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--data-dir", type=Path, required=True)
args = parser.parse_args()
root = args.data_dir.resolve()
root.mkdir(parents=True, exist_ok=True)
source = Path(__file__).resolve().parents[1]
css = (source / "vendor/dreamskin/windows/assets/dream-skin.css").read_text("utf8") + "\n" + (source / "compatibility/windows-local.css").read_text("utf8")
renderer = (source / "vendor/dreamskin/windows/assets/renderer-inject.js").read_text("utf8")
renderer = renderer.replace("__DREAM_SKIN_CSS_JSON__", json.dumps(css)).replace("__DREAM_SKIN_ART_JSON__", json.dumps("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aU1sAAAAASUVORK5CYII="))
renderer = renderer.replace("__DREAM_SKIN_THEME_JSON__", json.dumps({"id": "layout-regression", "appearance": "dark", "userTransparency": 30}))
for name in ("VERSION", "STYLE_REVISION", "PAYLOAD_REVISION"):
    renderer = renderer.replace("__DREAM_SKIN_" + name + "_JSON__", json.dumps("layout-regression"))
html = """<!doctype html><html data-dream-skin="active" data-dream-shell="dark"><meta charset="utf-8">
<style>html{--ds-accent-rgb:235 178 115;--ds-bg-rgb:19 19 19;--ds-text:#f0f0f0} .sidebar-item{height:30px;box-sizing:border-box;border-radius:10px}button{border:0;background:transparent}</style>
<style>
.anchorHost-regression{position:fixed;top:0;left:0;width:0;height:0;margin:0;padding:0;border:0;overflow:visible}
#hoverAnchor{position:fixed;left:60px;top:250px;width:324px;height:30px;anchor-name:--hover-regression}
#hoverCard{position:fixed;position-anchor:--hover-regression;position-area:span-end end;position-try-fallbacks:flip-block,flip-inline;inset:auto;margin:0 0 0 2px;width:220px;height:60px}
</style><aside class="app-shell-left-panel">
<div class="sidebar-item" data-app-action-sidebar-thread-row data-app-action-sidebar-thread-selected="true" aria-current="page">
<button data-interactive-row-button="true" aria-current="page">缩小任务框</button><button aria-label="任务操作">…</button>
</div><div data-app-action-sidebar-thread-row><button data-interactive-row-button="true">重做运营平台</button></div>
</aside>
<div id="hoverAnchor">任务锚点</div>
<div class="anchorHost-regression" id="hoverHost" role="dialog" popover="manual"><div id="hoverCard" data-anchor-positioning="native">任务悬浮预览</div></div>
<script>RENDERER;

const row=document.querySelector('[data-app-action-sidebar-thread-selected]'),button=row.querySelector('[data-interactive-row-button]');
const a=getComputedStyle(row),b=getComputedStyle(button);
const result={outerHighlight:a.backgroundColor!=='rgba(0, 0, 0, 0)',singleBackground:b.backgroundColor==='rgba(0, 0, 0, 0)',singleBorder:parseFloat(b.borderTopWidth)===0,singleShadow:b.boxShadow==='none',rowHeight:row.getBoundingClientRect().height===30};
const host=document.getElementById('hoverHost'),card=document.getElementById('hoverCard'),anchor=document.getElementById('hoverAnchor');
host.showPopover();const rect=card.getBoundingClientRect(),origin=anchor.getBoundingClientRect();
result.hoverBesideRow=Math.abs(rect.left-origin.right-2)<1&&Math.abs(rect.top-origin.top)<1;
result.hoverGlassOnCard=getComputedStyle(card).backdropFilter.includes('blur');
result.anchorHostUnfiltered=getComputedStyle(host).backdropFilter==='none';
result.dialogPartOnCard=card.getAttribute('data-ds-part')==='dialog'&&!host.hasAttribute('data-ds-part');
anchor.style.top='120px';const moved=card.getBoundingClientRect();
result.hoverFollowsAnchor=Math.abs(moved.top-120)<1&&Math.abs(moved.left-origin.right-2)<1;
anchor.style.left=(innerWidth-350)+'px';const nearRight=card.getBoundingClientRect();
result.hoverRightBoundary=nearRight.left>=0&&nearRight.right<=innerWidth;
anchor.style.left='60px';anchor.style.top=(innerHeight-40)+'px';const nearBottom=card.getBoundingClientRect();
result.hoverBottomBoundary=nearBottom.top>=0&&nearBottom.bottom<=innerHeight;

host.hidePopover();
document.body.dataset.results=JSON.stringify(result);document.body.dataset.check=Object.values(result).every(Boolean)?'pass':'fail';
</script></html>""".replace("RENDERER", renderer)
page = root / "theme-layout.html"
page.write_text(html, "utf8")
edge = Path(os.environ["PROGRAMFILES(X86)"]) / "Microsoft/Edge/Application/msedge.exe"
r = subprocess.run([str(edge), "--headless", "--disable-gpu", "--no-first-run", "--disable-extensions", "--user-data-dir=" + str(root / "edge-profile"), "--dump-dom", page.as_uri()], capture_output=True, timeout=30)
(root / "result.html").write_bytes(r.stdout)
assert r.returncode == 0 and b'data-check="pass"' in r.stdout, r.stdout.decode("utf8", errors="replace")[-1300:]
print("任务行单层高亮、悬浮卡片锚点定位及玻璃效果归属检查通过")
