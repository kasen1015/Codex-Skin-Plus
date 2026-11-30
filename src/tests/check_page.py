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
checks.push(inject('[data-avatar-overlay-material-variant=activity]{outline:2px solid #AFF8DB!important}', 'probe', false).applied);
checks.push(inject(CSS, 'glass', false).applied && card.getBoundingClientRect().width===330);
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
</script></html>'''.replace("PAYLOAD", payload).replace("RESIZED", json.dumps(resized)).replace("CSS", json.dumps(css))
page = root / "page-check.html"
page.write_text(html, "utf8")
edge = Path(os.environ["PROGRAMFILES(X86)"]) / "Microsoft/Edge/Application/msedge.exe"
result = subprocess.run([str(edge), "--headless", "--disable-gpu", "--no-first-run", "--disable-extensions",
                         "--user-data-dir="+str(root / "edge-check"), "--dump-dom", page.as_uri()],
                        capture_output=True, timeout=30)
assert b'data-check="pass"' in result.stdout, result.stdout.decode("utf8", errors="replace")[-2500:]
print("220像素、堆叠容器右对齐、宠物移动后对齐、重复注入无漂移及完整恢复检查通过")
