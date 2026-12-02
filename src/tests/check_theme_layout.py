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

// 模拟 Codex 自定义强调色的字段依赖，检查皮肤是否接管实际控件而非只覆盖发送按钮。
const accentStyle=document.createElement('style');
accentStyle.textContent=':root{--color-ring:var(--color-ring-accent);--link-primary-text-color:var(--color-text-accent);--link-primary-text-color-hover:var(--color-text-accent-hover);--color-button-accent:var(--color-background-accent-solid);--color-button-accent-hover:var(--color-background-accent-solid-hover);--color-button-accent-active:var(--color-background-accent-solid-active);--color-token-on-accent:var(--color-text-accent-solid);--color-text-danger:#c21c25;--color-text-success:#087f5b}:root:not([data-theme]),[data-theme=light],[data-theme=dark]{--codex-base-accent:#b65cff;--color-accent:#b65cff;--color-text-accent:#6d3799;--color-text-accent-hover:#522973;--color-ring-accent:#b65cff;--app-color-icon-accent:#b65cff;--app-color-text-accent:#b65cff;--app-color-background-accent-active:#f1d7fb;--color-background-text-selection:var(--app-color-background-accent-active);--color-background-accent-solid:#9e50de;--color-background-accent-solid-hover:#8b46c3;--color-background-accent-solid-active:#783da9;--color-text-accent-solid:#ffffff;--color-background-accent-soft-alpha:rgba(182,92,255,.10);--color-background-primary-solid:#4a235f;--color-text-primary-solid:#ffffff}.native-accent-link{color:var(--link-primary-text-color)}.native-accent-button{background:var(--color-button-accent);color:var(--color-token-on-accent)}.native-primary-button{background:var(--color-background-primary-solid);color:var(--color-text-primary-solid)}.native-accent-focus{outline:2px solid var(--color-ring)}.native-accent-link::selection{background:var(--color-background-text-selection);color:var(--color-text)}';
document.head.append(accentStyle);
const accentFixture=document.createElement('div');
accentFixture.innerHTML='<a class="native-accent-link" href="#accent">主题链接</a><button class="native-accent-button">主题操作</button><button class="native-primary-button">主要操作</button><input class="native-accent-focus">';
document.body.append(accentFixture);
const accentLink=accentFixture.querySelector('a'),accentButton=accentFixture.querySelector('button'),primaryButton=accentFixture.querySelector('.native-primary-button'),accentFocus=accentFixture.querySelector('input');
const context=document.createElement('canvas').getContext('2d');
// 用浏览器解析 color-mix，按实际像素计算文字对比度。
const pixel=(value)=>{context.clearRect(0,0,1,1);context.fillStyle=value;context.fillRect(0,0,1,1);return [...context.getImageData(0,0,1,1).data]};
const luminance=(rgb)=>rgb.slice(0,3).map(v=>{v/=255;return v<=.04045?v/12.92:((v+.055)/1.055)**2.4}).reduce((sum,v,i)=>sum+v*[.2126,.7152,.0722][i],0);
const contrast=(a,b)=>{const x=luminance(a),y=luminance(b);return (Math.max(x,y)+.05)/(Math.min(x,y)+.05)};
// 原生导航会在局部重设强调文字，悬浮提示另用一组反色字段，不能只测试根节点颜色。
const foregroundStyle=document.createElement('style');
foregroundStyle.textContent=':root{--tooltip-background-color:var(--color-background-tooltip);--tooltip-text-color:var(--color-text-tooltip);--tooltip-shortcut-background-color:var(--color-background-tooltip-shortcut)}:root:not([data-theme]),[data-theme=light],[data-theme=dark]{--codex-base-ink:#4a235f;--app-color-text-foreground:#4a235f;--app-color-icon-primary:#4a235f;--wallpaper-sidebar-text:color-mix(in oklab,var(--app-color-text-foreground),oklab(from var(--wallpaper-average-color,var(--app-color-text-foreground)) none a b / none) 25%);--color-background-neutral-solid:var(--app-color-text-foreground);--color-text-neutral-solid:#fff4fa;--color-background-tooltip:light-dark(var(--color-background-neutral-solid),#fff4fa);--color-text-tooltip:light-dark(#fff4fa,#4a235f);--color-text-tooltip-shortcut:var(--color-text-tooltip);--color-background-tooltip-shortcut:color-mix(in srgb,var(--color-text-tooltip) 25%,transparent)}.native-nav{--color-text-emphasis:var(--wallpaper-sidebar-text,var(--app-color-text-foreground))}.native-brand{color:var(--color-text-emphasis)}.native-tooltip{background:var(--tooltip-background-color);color:var(--tooltip-text-color)}.native-tooltip kbd{background:var(--tooltip-shortcut-background-color);color:var(--color-text-tooltip-shortcut)}';
document.head.append(foregroundStyle);
const foregroundFixture=document.createElement('div');
foregroundFixture.innerHTML='<div class="native-nav"><span class="native-brand">Codex</span></div><div class="native-tooltip">添加文件等内容<kbd>@</kbd></div>';
document.body.append(foregroundFixture);
const brand=foregroundFixture.querySelector('.native-brand'),tooltip=foregroundFixture.querySelector('.native-tooltip'),shortcut=foregroundFixture.querySelector('kbd');
// 文件与变更卡片共用工具栏按钮；原生背景来自独立的浅色浮层配置。
const toolbarStyle=document.createElement('style');
toolbarStyle.textContent=':root:not([data-theme]),[data-theme=light],[data-theme=dark]{--app-color-background-elevated-secondary:rgba(255,246,251,.96);--color-background-neutral-soft-alpha:var(--app-color-background-elevated-secondary);--color-background-secondary-ghost-hover:rgba(74,35,95,.078);--color-background-secondary-ghost-active:rgba(74,35,95,.12)}.native-toolbar{background:var(--color-background-neutral-soft-alpha);color:var(--color-text)}.native-toolbar[data-state=open]{background:var(--color-background-secondary-ghost-hover)}.native-toolbar[data-check-state=pressed]{background:var(--color-background-secondary-ghost-active)}.native-toolbar:disabled,.native-toolbar[aria-disabled=true]{opacity:.4;cursor:default}';
document.head.append(toolbarStyle);
const toolbarFixture=document.createElement('div');
toolbarFixture.innerHTML='<button class="native-toolbar">打开</button><button class="native-toolbar" disabled>查看变更</button><button class="native-toolbar" aria-disabled="true">打开</button>';
document.body.append(toolbarFixture);
const toolbar=toolbarFixture.firstElementChild,disabledToolbar=toolbarFixture.children[1],ariaDisabledToolbar=toolbarFixture.children[2];
// 新版原生滚动区直接读取边框色，模拟它在皮肤之后加载，验证侧栏和横向滚动区均不再透出紫色。
const scrollStyle=document.createElement('style');
scrollStyle.textContent=':root:not([data-theme]),[data-theme=light],[data-theme=dark]{--color-border:rgba(74,35,95,.111);--color-token-scrollbar-slider-background:rgba(74,35,95,.111);--color-token-scrollbar-slider-hover-background:rgba(74,35,95,.166);--color-token-scrollbar-slider-active-background:rgba(74,35,95,.166);--scrollbar-color:rgba(74,35,95,.3)}.overflow-y-auto,.overflow-x-auto{scrollbar-width:thin;scrollbar-color:var(--color-border) transparent}.hide-scrollbar{scrollbar-width:none}';
document.head.append(scrollStyle);
const scrollFixture=document.createElement('div');
scrollFixture.innerHTML='<div class="overflow-y-auto" style="height:40px;width:100px;overflow-y:auto"><div style="height:200px">任务列表</div></div><div class="overflow-x-auto hide-scrollbar" style="width:80px;overflow-x:auto"><div style="width:300px">横向列表</div></div><div class="expected-scrollbar"></div>';
document.body.append(scrollFixture);
const verticalScroll=scrollFixture.children[0],horizontalScroll=scrollFixture.children[1],expectedScroll=scrollFixture.children[2];
// 文件变更统计与路径拥有独立原生字段，模拟深浅切换及卡片局部字段覆盖。
const changeStyle=document.createElement('style');
changeStyle.textContent='[data-theme=light]{--color-codex-git-added:#00a240;--color-codex-git-deleted:#ba2623}[data-theme=dark]{--color-codex-git-added:#00a240;--color-codex-git-deleted:#e02e2a}.text-codex-git-added{color:var(--color-codex-git-added)}.text-codex-git-deleted{color:var(--color-codex-git-deleted)}[class~="group/turn-diff-file-row"]{--color-codex-description:rgba(74,35,95,.7);--color-text:#4a235f}.text-codex-description{color:var(--color-codex-description)}.text-default{color:var(--color-text)}';
document.head.append(changeStyle);
const changeFixture=document.createElement('div');
changeFixture.innerHTML='<span class="text-codex-git-added">+55</span><div class="group/turn-diff-file-row"><span class="text-codex-description">src/services/</span><span class="text-default">appearance.cpp</span><span class="text-codex-git-added">+26</span><span class="text-codex-git-deleted">-0</span></div>';
document.body.append(changeFixture);
const changeRow=changeFixture.children[1],pathPrefix=changeRow.children[0],pathName=changeRow.children[1],added=changeRow.children[2],deleted=changeRow.children[3],totalAdded=changeFixture.children[0];
for(const [shell,accent,text,panel] of [['light','#9bd8c8','#111111',[251,247,238]],['dark','#80cbc4','#f4f4f4',[20,25,30]]]){
  htmlRoot.setAttribute('data-dream-shell',shell);
  htmlRoot.style.setProperty('--ds-green',accent);htmlRoot.style.setProperty('--ds-accent-rgb',pixel(accent).slice(0,3).join(' '));htmlRoot.style.setProperty('--ds-on-accent','#000000');htmlRoot.style.setProperty('--ds-text',text);htmlRoot.style.setProperty('--ds-text-rgb',pixel(text).slice(0,3).join(' '));htmlRoot.style.setProperty('--ds-panel-rgb',panel.join(' '));htmlRoot.style.setProperty('--ds-panel','rgb('+panel.join(' ')+')');
  const samples=[];
  for(const native of ['light','dark']){
    htmlRoot.setAttribute('data-theme',native);
    expectedScroll.style.scrollbarColor='rgb('+pixel(accent).slice(0,3).join(' ')+' / .38) transparent';
    const expectedScrollColor=getComputedStyle(expectedScroll).scrollbarColor;
    result[shell+native+'ScrollbarPalette']=getComputedStyle(verticalScroll).scrollbarColor===expectedScrollColor&&getComputedStyle(horizontalScroll).scrollbarColor===expectedScrollColor;
    const scrollTokens=['--color-token-scrollbar-slider-background','--color-token-scrollbar-slider-hover-background','--color-token-scrollbar-slider-active-background'];
    result[shell+native+'ScrollbarStates']=scrollTokens.every((name,index)=>{expectedScroll.style.backgroundColor='var('+name+')';const value=pixel(getComputedStyle(expectedScroll).backgroundColor);return value.slice(0,3).every((v,i)=>Math.abs(v-pixel(accent)[i])<=2)&&Math.abs(value[3]-[.38,.58,.72][index]*255)<=1});
    verticalScroll.scrollTop=20;horizontalScroll.scrollLeft=20;
    result[shell+native+'ScrollbarBehavior']=verticalScroll.scrollTop===20&&horizontalScroll.scrollLeft===20&&getComputedStyle(verticalScroll).scrollbarWidth==='thin'&&getComputedStyle(horizontalScroll).scrollbarWidth==='none';
    const addedInk=pixel(getComputedStyle(added).color),deletedInk=pixel(getComputedStyle(deleted).color);
    result[shell+native+'ChangeSemanticColors']=addedInk[1]>addedInk[0]&&addedInk[1]>addedInk[2]&&deletedInk[0]>deletedInk[1]&&deletedInk[0]>deletedInk[2]&&contrast(addedInk,panel)>=4.5&&contrast(deletedInk,panel)>=4.5;
    result[shell+native+'ChangePalette']=JSON.stringify(addedInk)===JSON.stringify(pixel(shell==='light'?'#087f5b':'#73d69b'))&&JSON.stringify(deletedInk)===JSON.stringify(pixel(shell==='light'?'#b42318':'#ff9b94'))&&getComputedStyle(totalAdded).color===getComputedStyle(added).color;
    result[shell+native+'ChangePath']=JSON.stringify(pixel(getComputedStyle(pathPrefix).color))===JSON.stringify(pixel(getComputedStyle(htmlRoot).getPropertyValue('--ds-muted')))&&JSON.stringify(pixel(getComputedStyle(pathName).color))===JSON.stringify(pixel(text));
    result[shell+native+'ChangeTextPreserved']=added.textContent==='+26'&&deleted.textContent==='-0'&&pathName.textContent==='appearance.cpp';
    const link=pixel(getComputedStyle(accentLink).color),fill=pixel(getComputedStyle(accentButton).backgroundColor),ink=pixel(getComputedStyle(accentButton).color),selection=pixel(getComputedStyle(accentLink,'::selection').backgroundColor),focus=pixel(getComputedStyle(accentFocus).outlineColor);
    result[shell+native+'AccentFill']=JSON.stringify(fill)===JSON.stringify(pixel(accent));
    result[shell+native+'PrimaryFill']=JSON.stringify(pixel(getComputedStyle(primaryButton).backgroundColor))===JSON.stringify(fill);
    result[shell+native+'AccentInk']=contrast(fill,ink)>=4.5;
    result[shell+native+'AccentLink']=link[1]>link[0]&&link[1]>link[2]&&contrast(link,panel)>=4.5;
    result[shell+native+'AccentSelection']=selection[1]>selection[0]&&selection[1]>selection[2]&&selection[3]>=55&&selection[3]<=75;
    result[shell+native+'AccentFocus']=focus[1]>focus[0]&&focus[1]>focus[2]&&contrast(focus,panel)>=3;
    const brandInk=pixel(getComputedStyle(brand).color),tipFill=pixel(getComputedStyle(tooltip).backgroundColor),tipInk=pixel(getComputedStyle(tooltip).color),keyFill=pixel(getComputedStyle(shortcut).backgroundColor),keyInk=pixel(getComputedStyle(shortcut).color);
    result[shell+native+'BrandInk']=JSON.stringify(brandInk)===JSON.stringify(pixel(text));
    result[shell+native+'TooltipPalette']=JSON.stringify(tipFill)===JSON.stringify(shell==='light'?pixel(text):[...panel,255])&&JSON.stringify(tipInk)===JSON.stringify(shell==='light'?[...panel,255]:pixel(text));
    result[shell+native+'TooltipContrast']=contrast(tipFill,tipInk)>=4.5;
    const keyBackground=keyFill.slice(0,3).map((v,i)=>v*keyFill[3]/255+tipFill[i]*(1-keyFill[3]/255));
    result[shell+native+'TooltipShortcut']=JSON.stringify(keyInk)===JSON.stringify(tipInk)&&keyFill[3]>=55&&keyFill[3]<=75&&contrast(keyInk,keyBackground)>=4.5;
    const toolbarSamples=[];
    for(const state of ['normal','open','pressed']){
      toolbar.removeAttribute('data-state');toolbar.removeAttribute('data-check-state');
      if(state==='open')toolbar.setAttribute('data-state','open');
      if(state==='pressed')toolbar.setAttribute('data-check-state','pressed');
      const controlStyle=getComputedStyle(toolbar),controlFill=pixel(controlStyle.backgroundColor),controlInk=pixel(controlStyle.color),composed=controlFill.slice(0,3).map((v,i)=>v*controlFill[3]/255+panel[i]*(1-controlFill[3]/255));
      result[shell+native+state+'ToolbarContrast']=contrast(controlInk,composed)>=4.5&&JSON.stringify(controlInk)===JSON.stringify(pixel(text));
      toolbarSamples.push(controlFill);
    }
    result[shell+native+'ToolbarPalette']=toolbarSamples[0][3]>=15&&toolbarSamples[0][3]<=40&&toolbarSamples[0].slice(0,3).every((v,i)=>Math.abs(v-pixel(text)[i])<=8);
    result[shell+native+'ToolbarStates']=toolbarSamples[0][3]<toolbarSamples[1][3]&&toolbarSamples[1][3]<toolbarSamples[2][3];
    result[shell+native+'ToolbarEnabled']=!toolbar.disabled&&!toolbar.hasAttribute('aria-disabled')&&getComputedStyle(toolbar).opacity==='1';
    result[shell+native+'ToolbarDisabled']=disabledToolbar.disabled&&ariaDisabledToolbar.getAttribute('aria-disabled')==='true'&&getComputedStyle(disabledToolbar).opacity==='0.4'&&getComputedStyle(ariaDisabledToolbar).opacity==='0.4';
    toolbar.removeAttribute('data-state');toolbar.removeAttribute('data-check-state');
    samples.push([link,fill,ink,selection,focus,brandInk,tipFill,tipInk,keyFill,keyInk,toolbarSamples]);
  }
  result[shell+'NativeAccentIndependent']=JSON.stringify(samples[0])===JSON.stringify(samples[1]);
}
htmlRoot.style.setProperty('--ds-green','#e6b450');htmlRoot.style.setProperty('--ds-accent-rgb','230 180 80');
result.accentPaletteSwitch=JSON.stringify(pixel(getComputedStyle(accentButton).backgroundColor))===JSON.stringify(pixel('#e6b450'))&&pixel(getComputedStyle(accentLink,'::selection').backgroundColor)[0]>200;
result.semanticColorsPreserved=getComputedStyle(htmlRoot).getPropertyValue('--color-text-danger').trim()==='#c21c25'&&getComputedStyle(htmlRoot).getPropertyValue('--color-text-success').trim()==='#087f5b';
htmlRoot.removeAttribute('data-dream-skin');
result.nativeChangeRestored=getComputedStyle(added).color==='rgb(0, 162, 64)'&&getComputedStyle(deleted).color==='rgb(224, 46, 42)'&&getComputedStyle(pathName).color==='rgb(74, 35, 95)';
result.nativeScrollbarRestored=getComputedStyle(verticalScroll).scrollbarColor==='rgba(74, 35, 95, 0.11) rgba(0, 0, 0, 0)';
result.nativeToolbarRestored=JSON.stringify(pixel(getComputedStyle(toolbar).backgroundColor))===JSON.stringify(pixel('rgba(255,246,251,.96)'));
result.nativeForegroundRestored=JSON.stringify(pixel(getComputedStyle(brand).color))===JSON.stringify(pixel('#4a235f'));
result.nativeAccentRestored=JSON.stringify(pixel(getComputedStyle(accentButton).backgroundColor))===JSON.stringify(pixel('#9e50de'))&&JSON.stringify(pixel(getComputedStyle(accentLink,'::selection').backgroundColor))===JSON.stringify(pixel('#f1d7fb'));

document.body.dataset.results=JSON.stringify(result);document.body.dataset.check=Object.values(result).every(Boolean)?'pass':'fail';
</script></html>""".replace("RENDERER", renderer)
page = root / "theme-layout.html"
page.write_text(html, "utf8")
edge = Path(os.environ["PROGRAMFILES(X86)"]) / "Microsoft/Edge/Application/msedge.exe"
r = subprocess.run([str(edge), "--headless", "--disable-gpu", "--no-first-run", "--disable-extensions", "--user-data-dir=" + str(root / "edge-profile"), "--dump-dom", page.as_uri()], capture_output=True, timeout=30)
(root / "result.html").write_bytes(r.stdout)
assert r.returncode == 0 and b'data-check="pass"' in r.stdout, r.stdout.decode("utf8", errors="replace")[-1300:]
print("任务行、悬浮卡片、输入框单层外观、消息配色、强调色、标题与悬浮提示、工具栏按钮、滚动条、变更统计与文件路径及原生深浅切换回归检查通过")
