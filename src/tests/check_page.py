"""在本地测试页面验证样式修改原元素、宽度切换和恢复，不连接 Codex。"""
from pathlib import Path
import json
import os
import subprocess
import argparse

parser = argparse.ArgumentParser()
parser.add_argument("--data-dir", type=Path, required=True)
args = parser.parse_args()
root = args.data_dir.resolve()
payload = (root / "inject.js").read_text("utf8").replace("location.protocol === 'app:'", "true")
css = (root / "style-check.css").read_text("utf8")
resized = (root / "style-width-check.css").read_text("utf8")
config = json.loads((root / "样式配置.json").read_text("utf8"))
colors = {"title": config.get("titleStartColor", "#AFF8DB"), "subtitle": config.get("subtitleColor", "#EDF1E9")}
html = '''<!doctype html><html><meta charset="utf-8"><style>
[data-avatar-overlay-size=notification-tray]{width:330px}
[data-avatar-overlay-material-variant=activity]{width:330px;height:56px;background:black;color:white}
</style><div data-avatar-overlay-size="mascot" style="position:absolute;left:400px;width:80px;height:87px"></div><div style="width:330px"><div data-avatar-overlay-size="notification-tray">
<div data-avatar-overlay-size="notification-tray-list" style="display:flex;flex-direction:column;align-items:center"><div style="opacity:1"><div data-avatar-overlay-size="notification-stack-visible-layout" style="width:330px"><div data-avatar-overlay-size="notification-stack-backing-layout" style="width:330px"><div data-avatar-overlay-measure="notification-tray-row">
<div data-avatar-overlay-material-variant="activity"><div data-avatar-overlay-activity-content>
<b data-avatar-overlay-activity-text="title">桌宠外观调整</b>
<span data-avatar-overlay-activity-text="subtitle">正在应用当前方案</span>
</div></div></div></div></div></div></div></div></div><script>
const inject = PAYLOAD;
const card = document.querySelector('[data-avatar-overlay-material-variant="activity"]');
const original = card;
const originalRight = card.getBoundingClientRect().right;
const checks = [];
const colors=COLORS;
const stateStyle=document.createElement('style');
// 模拟原生动态文字节点自己的颜色与填充；新增、替换子元素不应漏回原生黑字。
stateStyle.textContent='[data-avatar-overlay-activity-content]{color:#111;--color-text:#111;--color-text-secondary:#222}.native-pet-emphasis{color:var(--color-text);-webkit-text-fill-color:currentColor}.loading-shimmer-pure-text{--shimmer-text-secondary:var(--color-text-secondary);background-color:var(--shimmer-text-secondary);background-image:linear-gradient(90deg,transparent,#fff6,transparent);background-clip:text;-webkit-text-fill-color:transparent;animation:pet-check-shimmer 2s infinite}@keyframes pet-check-shimmer{from{background-position:0 0}to{background-position:200px 0}}';
document.head.append(stateStyle);
const resolveColor=value=>{const n=document.createElement('span');n.style.color=value;document.body.append(n);const c=getComputedStyle(n).color;n.remove();return c};

checks.push(inject('[data-avatar-overlay-material-variant=activity]{outline:2px solid #AFF8DB!important}', 'probe', false).applied);
checks.push(inject(CSS, 'glass', false).applied && card.getBoundingClientRect().width===330);
const title=card.querySelector('[data-avatar-overlay-activity-text=title]'),subtitle=card.querySelector('[data-avatar-overlay-activity-text=subtitle]');
for(const mode of ['light','dark']){
 document.documentElement.setAttribute('data-theme',mode);
 for(const state of ['running','complete','hover','stack','drag']){
  card.dataset.checkState=state;
  title.toggleAttribute('data-avatar-overlay-inline-subtitle',state==='complete');
  title.innerHTML='<strong class="native-pet-emphasis">新的任务标题</strong> · <span>任务预览</span>';
  subtitle.className=state==='running'?'loading-shimmer-pure-text':'';
  subtitle.toggleAttribute('data-avatar-overlay-loading',state==='running');
  checks.push(getComputedStyle(title.firstElementChild).color===resolveColor(colors.title)&&getComputedStyle(title.firstElementChild).webkitTextFillColor==='rgba(0, 0, 0, 0)');
  checks.push(getComputedStyle(card.querySelector('[data-avatar-overlay-activity-content]')).color===resolveColor(colors.title));
  subtitle.innerHTML='<span class="native-pet-emphasis">任务状态已更新</span>';
  checks.push(getComputedStyle(subtitle.firstElementChild).color===resolveColor(colors.subtitle));
  if(state==='running')checks.push(getComputedStyle(subtitle).animationName==='pet-check-shimmer'&&getComputedStyle(subtitle).backgroundImage.includes('gradient')&&getComputedStyle(subtitle).backgroundColor===resolveColor(colors.subtitle));
  else checks.push(getComputedStyle(subtitle).webkitTextFillColor===resolveColor(colors.subtitle));
 }
}

card.firstElementChild.setAttribute('data-avatar-overlay-waiting-request-body', 'true');
checks.push(inject(RESIZED, 'glass', false).applied && card.getBoundingClientRect().width===220);
const mascot=document.querySelector('[data-avatar-overlay-size="mascot"]');
checks.push(card.getBoundingClientRect().right===mascot.getBoundingClientRect().right);
mascot.style.left='420px';
inject(RESIZED, 'glass', false);
checks.push(card.getBoundingClientRect().right===mascot.getBoundingClientRect().right);
inject(RESIZED, 'glass', false);
checks.push(card.getBoundingClientRect().right===mascot.getBoundingClientRect().right);
card.firstElementChild.setAttribute('data-avatar-overlay-compact-waiting-request', 'exec');
checks.push(card.getBoundingClientRect().width===330);
card.firstElementChild.removeAttribute('data-avatar-overlay-compact-waiting-request');
const input=document.createElement('textarea');card.appendChild(input);
checks.push(card.getBoundingClientRect().width===330);
input.remove();
checks.push(card.getBoundingClientRect().width===220);
checks.push(original===document.querySelector('[data-avatar-overlay-material-variant="activity"]'));
checks.push(document.querySelectorAll('[data-avatar-overlay-material-variant="activity"]').length===1);
checks.push(inject('', '', true).restored && card.getBoundingClientRect().width===330);
checks.push(card.getBoundingClientRect().right===originalRight);
checks.push(!window.__CODEX_NATIVE_PET_STYLE_ALIGNMENT__);
document.body.setAttribute('data-check', checks.every(Boolean)?'pass':'fail');
document.body.setAttribute('data-results', JSON.stringify(checks));
</script></html>'''.replace("PAYLOAD", payload).replace("RESIZED", json.dumps(resized)).replace("CSS", json.dumps(css)).replace("COLORS", json.dumps(colors))
page = root / "page-check.html"
page.write_text(html, "utf8")
edge = Path(os.environ["PROGRAMFILES(X86)"]) / "Microsoft/Edge/Application/msedge.exe"
result = subprocess.run([str(edge), "--headless", "--disable-gpu", "--no-first-run", "--disable-extensions",
                         "--user-data-dir="+str(root / "edge-check"), "--dump-dom", page.as_uri()],
                        capture_output=True, timeout=30)
(root / "page-result.html").write_bytes(result.stdout)
assert b'data-check="pass"' in result.stdout, result.stdout.decode("utf8", errors="replace")[-2500:]
print("220像素、堆叠容器右对齐、宠物移动后对齐、重复注入无漂移、动态文字配色与流光保留及完整恢复检查通过")
