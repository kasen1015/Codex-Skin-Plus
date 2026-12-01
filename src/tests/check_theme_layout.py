"""用真实浏览器回归 Codex 任务行、悬浮定位和输入框主题配色，所有产物写入指定临时目录。"""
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
// 使用新版输入框属性复现任务页；比较实际配色，避免只检查 CSS 字符串。
const fixture=document.createElement('section');
fixture.innerHTML='<div data-codex-composer-root data-composer-placement="thread"><div data-ds-part="composer" data-composer-surface-variant="default" data-composer-radius-variant="default" style="width:736px;box-sizing:border-box"><div data-composer-body style="height:100px;background:#ffffff;border:1px solid #999;box-shadow:0 1px 4px #999"></div></div></div><div data-codex-composer-root data-composer-placement="home"><div data-ds-part="composer" data-composer-surface-variant="default" data-composer-radius-variant="default"><div data-composer-body style="height:100px;background:#ffffff;border:1px solid #999;box-shadow:0 1px 4px #999"></div></div></div><div data-user-message-bubble="true" class="bg-user-message">检查任务输入框与消息外观</div>';
document.body.append(fixture);
const nativeStyle=document.createElement('style');
nativeStyle.textContent='html[data-theme=light]{--color-background-user-message:#e8e8ea}html[data-theme=dark]{--color-background-user-message:#303030}.bg-user-message{background:var(--color-background-user-message)}';
document.head.append(nativeStyle);
const message=fixture.querySelector('[data-user-message-bubble]');
const surface=fixture.querySelector('[data-composer-placement="thread"] [data-ds-part="composer"]'),body=surface.firstElementChild,home=fixture.querySelector('[data-composer-placement="home"] [data-ds-part="composer"]'),htmlRoot=document.documentElement;
htmlRoot.setAttribute('data-dream-shell','light');
htmlRoot.setAttribute('data-theme','dark');
htmlRoot.style.setProperty('--ds-panel-rgb','251 247 238');
htmlRoot.style.setProperty('--ds-muted-rgb','98 97 92');
htmlRoot.style.setProperty('--ds-bg-rgb','251 247 238');
htmlRoot.style.setProperty('--ds-upload-panel-alpha','0.59');
result.lightThreadThemeColor=getComputedStyle(surface).backgroundColor==='rgba(251, 247, 238, 0.59)';
result.lightHomeThemeColor=getComputedStyle(home).backgroundColor==='rgba(251, 247, 238, 0.59)';
result.homeBodyUnpainted=getComputedStyle(home.firstElementChild).backgroundColor==='rgba(0, 0, 0, 0)'&&parseFloat(getComputedStyle(home.firstElementChild).borderTopWidth)===0;
result.lightBodyTransparent=getComputedStyle(body).backgroundColor==='rgba(0, 0, 0, 0)';
result.lightThreadSingleSurface=surface.getBoundingClientRect().width===736&&surface.getBoundingClientRect().height===102&&getComputedStyle(surface).padding==='0px'&&getComputedStyle(surface).borderRadius==='22px';
result.lightBodyUnpainted=parseFloat(getComputedStyle(body).borderTopWidth)===0&&getComputedStyle(body).boxShadow==='none';
result.lightMessageTheme=getComputedStyle(message).backgroundColor==='rgba(251, 247, 238, 0.59)';
htmlRoot.setAttribute('data-theme','light');
result.lightNativeSwitch=getComputedStyle(message).backgroundColor==='rgba(251, 247, 238, 0.59)'&&surface.getBoundingClientRect().height===102;
result.lightThreadBlur=getComputedStyle(surface).backdropFilter.includes('blur');
htmlRoot.setAttribute('data-dream-art-wide','true');
result.lightImmersiveLayout=surface.getBoundingClientRect().height===100&&body.getBoundingClientRect().width===736;
result.lightImmersiveThemeColor=getComputedStyle(surface).backgroundColor==='rgba(251, 247, 238, 0.59)';
htmlRoot.removeAttribute('data-dream-art-wide');
htmlRoot.style.setProperty('--ds-panel-rgb','220 235 250');
htmlRoot.style.setProperty('--ds-upload-panel-alpha','0.8');
result.lightThreadThemeSwitch=getComputedStyle(surface).backgroundColor==='rgba(220, 235, 250, 0.8)';
result.lightHomeThemeSwitch=getComputedStyle(home).backgroundColor===getComputedStyle(surface).backgroundColor;
result.lightMessageThemeSwitch=getComputedStyle(message).backgroundColor==='rgba(220, 235, 250, 0.8)';
htmlRoot.setAttribute('data-dream-shell','dark');
htmlRoot.style.setProperty('--ds-panel-rgb','30 35 40');
result.darkThreadUnaffected=getComputedStyle(surface).backgroundColor==='rgba(30, 35, 40, 0.8)'&&getComputedStyle(surface).borderRadius==='22px';
result.darkBodyUnpainted=getComputedStyle(body).backgroundColor==='rgba(0, 0, 0, 0)'&&parseFloat(getComputedStyle(body).borderTopWidth)===0&&getComputedStyle(body).boxShadow==='none';
result.darkMessageTheme=getComputedStyle(message).backgroundColor==='rgba(30, 35, 40, 0.8)';
htmlRoot.setAttribute('data-theme','dark');
result.darkNativeSwitch=getComputedStyle(message).backgroundColor==='rgba(30, 35, 40, 0.8)';
message.style.backgroundColor='rgb(100, 60, 140)';
result.customMessagePaintPreserved=getComputedStyle(message).backgroundColor==='rgb(100, 60, 140)';

document.body.dataset.results=JSON.stringify(result);document.body.dataset.check=Object.values(result).every(Boolean)?'pass':'fail';
</script></html>""".replace("RENDERER", renderer)
page = root / "theme-layout.html"
page.write_text(html, "utf8")
edge = Path(os.environ["PROGRAMFILES(X86)"]) / "Microsoft/Edge/Application/msedge.exe"
r = subprocess.run([str(edge), "--headless", "--disable-gpu", "--no-first-run", "--disable-extensions", "--user-data-dir=" + str(root / "edge-profile"), "--dump-dom", page.as_uri()], capture_output=True, timeout=30)
(root / "result.html").write_bytes(r.stdout)
assert r.returncode == 0 and b'data-check="pass"' in r.stdout, r.stdout.decode("utf8", errors="replace")[-1300:]
print("任务行、悬浮卡片、输入框单层外观、消息配色及原生深浅切换回归检查通过")
