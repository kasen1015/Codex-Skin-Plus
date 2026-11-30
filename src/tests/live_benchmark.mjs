// 显式传入 --run 才修改本机 Codex 外观；不发送消息、不改会话数据，结束恢复未换肤状态。
import fs from 'node:fs/promises';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {once} from 'node:events';
import {execFileSync} from 'node:child_process';

const args = process.argv.slice(2);
const option = name => args[args.indexOf(name) + 1];
if (!args.includes('--run') || !args.includes('--cache-dir') || !args.includes('--output-dir')) {
  throw new Error('需要明确提供 --run、--cache-dir 和 --output-dir');
}
const output = path.resolve(option('--output-dir'));
await fs.mkdir(output, {recursive: true});
const port = args.includes('--port') ? Number(option('--port')) : 9336;
const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
const target = targets.find(item => item.type === 'page' && item.url === 'app://-/index.html');
if (!target) throw new Error('没有找到 Codex 主窗口');
const socket = new WebSocket(target.webSocketDebuggerUrl);
await once(socket, 'open');
let sequence = 0;
const pending = new Map();
socket.addEventListener('message', ({data}) => {
  const value = JSON.parse(data);
  const request = pending.get(value.id);
  if (!request) return;
  pending.delete(value.id);
  clearTimeout(request.timer);
  if (value.error) request.reject(new Error(JSON.stringify(value.error)));
  else request.resolve(value.result);
});

// 每次协议请求有上限；注入异常时也进入最终清理。
function send(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = ++sequence;
    const timer = setTimeout(() => { pending.delete(id); reject(new Error(`${method} 超时`)); }, 30000);
    pending.set(id, {resolve, reject, timer});
    socket.send(JSON.stringify({id, method, params}));
  });
}
async function evaluate(expression) {
  const result = await send('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
  if (result.exceptionDetails) throw new Error(result.exceptionDetails.text + ': ' + result.exceptionDetails.exception?.description);
  return result.result.value;
}
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
const cleanup = () => evaluate('window.__CODEX_DREAM_SKIN_STATE__?.cleanup?.(); void 0');
const report = {startedAt: new Date().toISOString(), themes: [], comparisons: [], switches: []};
report.focusEmulated = args.includes('--emulate-focus');
let cleanupAllowed = false;

// 只记录进程类别和占用，不读取会话内容。GPU 数值是 GPU 进程工作集，并非显存。
function processSnapshot() {
  const command = "[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false); $items=Get-CimInstance Win32_Process | Where-Object {$_.Name -in @('ChatGPT.exe','CodexAppearanceHost.exe','CodexPetStyle.exe')}; @($items | ForEach-Object { $p=Get-Process -Id $_.ProcessId -ErrorAction SilentlyContinue; if($p){$kind=if($_.Name -ne 'ChatGPT.exe'){$_.Name}elseif($_.CommandLine -match '--type=gpu-process'){'gpu'}elseif($_.CommandLine -match '--type=renderer'){'renderer'}else{'other'}; [pscustomobject]@{pid=$p.Id;kind=$kind;workingSet=$p.WorkingSet64;privateBytes=$p.PrivateMemorySize64;cpuSeconds=$p.CPU}}}) | ConvertTo-Json -Compress";
  return JSON.parse(execFileSync('powershell.exe', ['-NoProfile', '-Command', command], {encoding: 'utf8', windowsHide: true}));
}

// 在同一真实会话滚动区域运行固定时长，逐帧记录间隔并恢复滚动位置。
async function measure(label) {
  await delay(800);
  if (args.includes('--functional-only')) {
    report.comparisons.push({label, measured: false, reason: '当前桌面不能取得有效逐帧结果', processes: processSnapshot()});
    return;
  }
  if (await evaluate('document.visibilityState') !== 'visible') throw new Error('Codex 主窗口隐藏，不能取得有效逐帧结果');
  // 稳态对照统一先回收上一模式的临时载荷；切换压力测试另行记录未主动回收的内存。
  await send('HeapProfiler.collectGarbage');
  await delay(400);
  const result = await evaluate(`(async()=>{
    const candidates=[...document.querySelectorAll('.thread-scroll-container')].filter(n=>n.scrollHeight>n.clientHeight+50);
    const node=candidates[0]; if(!node) throw Error('当前会话没有可测量的滚动区域');
    const original=node.scrollTop, frames=[], idle=[], tasks=[];
    const extent=Math.max(0,node.scrollHeight-node.clientHeight);
    let position=original, direction=original>extent/2?-1:1, cancelled=false, frameId=0, finishPhase=null;
    const observer=new PerformanceObserver(list=>tasks.push(...list.getEntries().map(e=>({duration:e.duration,startTime:e.startTime}))));
    observer.observe({entryTypes:['longtask']});
    const cancel=()=>{cancelled=true;cancelAnimationFrame(frameId);node.scrollTop=original;observer.disconnect();finishPhase?.();};
    window.__CODEX_APPEARANCE_BENCHMARK_CANCEL__=cancel;
    async function phase(scrolling){if(cancelled)return;let previous=performance.now(),start=previous;return new Promise(resolve=>{
      finishPhase=resolve;
      function tick(now){const elapsed=now-previous;(scrolling?frames:idle).push(elapsed);previous=now;
        if(scrolling){position+=direction*600*Math.min(elapsed,100)/1000;if(position<0||position>extent){direction*=-1;position=Math.max(0,Math.min(extent,position));}node.scrollTop=position;}
        if(now-start<3500&&!cancelled)frameId=requestAnimationFrame(tick);else resolve();}frameId=requestAnimationFrame(tick);});}
    await phase(false); await phase(true); node.scrollTop=original; observer.disconnect();
    if(window.__CODEX_APPEARANCE_BENCHMARK_CANCEL__===cancel)delete window.__CODEX_APPEARANCE_BENCHMARK_CANCEL__;
    const percentile=(v,p)=>[...v].sort((a,b)=>a-b)[Math.min(v.length-1,Math.floor(v.length*p))];
    const state=window.__CODEX_DREAM_SKIN_STATE__;
    return {viewport:{width:innerWidth,height:innerHeight,dpr:devicePixelRatio},scrollPixelsPerSecond:600,cancelled,idleMedian:percentile(idle,.5),idleP95:percentile(idle,.95),scrollP95:percentile(frames,.95),scrollMax:Math.max(...frames),frames:frames.length,longTasks:tasks,themeMetrics:state?.metrics||null,heap:performance.memory?.usedJSHeapSize||null};
  })()`);
  result.label = label;
  result.garbageCollectedBeforeSteadyMeasure = true;
  result.processes = processSnapshot();
  report.comparisons.push(result);
  console.log(JSON.stringify({label, scrollP95: result.scrollP95, idleMedian: result.idleMedian, longTasks: result.longTasks.length}));
}

try {
  if (await evaluate('!!window.__CODEX_DREAM_SKIN_STATE__')) throw new Error('测试要求起始为原生主题，请先恢复主题');
  cleanupAllowed = true;
  await send('Page.bringToFront');
  if (report.focusEmulated) await send('Emulation.setFocusEmulationEnabled', {enabled: true});
  await delay(1200);
  await send('Performance.enable');
  const cache = path.resolve(option('--cache-dir'));
  const themes = [];
  for (const entry of await fs.readdir(cache, {withFileTypes: true})) {
    if (!entry.isDirectory()) continue;
    const file = path.join(cache, entry.name, 'theme.js');
    try {
      const script = await fs.readFile(file, 'utf8');
      const theme = JSON.parse(script.slice(script.lastIndexOf(', {') + 2).trim().slice(0, -1));
      if (!themes.some(item => item.theme.id === theme.id)) themes.push({script, theme, revision: entry.name});
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
    }
  }
  if (themes.length !== 7) throw new Error(`需要恰好 7 套现有主题，实际为 ${themes.length}`);
  await measure('原生 Codex');
  const grass = themes.find(item => item.theme.name === '草地天空');
  let originalLoader = null;
  if (args.includes('--original-engine')) {
    originalLoader = await import(pathToFileURL(path.join(option('--original-engine'), 'scripts/injector.mjs')));
    const original = await originalLoader.loadPayload(path.join(option('--original-themes'), grass.theme.id));
    await evaluate(original.payload);
    await delay(1600);
    await measure('Dream Skin 1.5.21 页面效果');
    await cleanup();
  }
  // 三种模式先在同一背景下完成稳态对照，随后才运行多主题截图和切换压力测试。
  await evaluate(grass.script);
  await delay(1600);
  await measure('整合版页面效果');
  if (!args.includes('--performance-only')) {
  for (const item of themes) {
    if (originalLoader) {
      const original = await originalLoader.loadPayload(path.join(option('--original-themes'), item.theme.id));
      await evaluate(original.payload);
      await delay(1800);
      const screenshot = await send('Page.captureScreenshot', {format: 'png'});
      await fs.writeFile(path.join(output, `${item.theme.id}-原版.png`), Buffer.from(screenshot.data, 'base64'));
    }
    await evaluate(item.script);
    let state;
    for (let attempt = 0; attempt < 40; attempt++) {
      state = await evaluate(`(()=>{const s=window.__CODEX_DREAM_SKIN_STATE__,r=document.documentElement;return {id:s?.themeId,ready:s?.imageReady,revision:s?.revision,active:r.getAttribute('data-dream-skin'),style:!!s?.styleSheet&&document.adoptedStyleSheets.includes(s.styleSheet)||!!s?.styleNode?.isConnected,analysisRuns:s?.metrics.analysisRuns,parts:document.querySelectorAll('[data-ds-part]').length,art:r.style.getPropertyValue('--dream-skin-art')}})()`);
      if (state.ready) break;
      await delay(100);
    }
    if (!state.ready || !state.style || state.active !== 'active' || state.id !== item.theme.id || !state.parts || state.analysisRuns !== 0) {
      throw new Error('主题实际页面验证失败：' + JSON.stringify(state));
    }
    await delay(800);
    const screenshot = await send('Page.captureScreenshot', {format: 'png'});
    await fs.writeFile(path.join(output, `${item.theme.id}.png`), Buffer.from(screenshot.data, 'base64'));
    report.themes.push({name: item.theme.name, ...state});
    console.log(JSON.stringify({theme: item.theme.name, verified: true, parts: state.parts}));
  }
  for (let index = 0; index < 20; index++) {
    const item = themes[index % themes.length];
    await evaluate(item.script);
    let state;
    for (let attempt=0; attempt<60; attempt++) {
      await delay(100);
      state = await evaluate('({ready:window.__CODEX_DREAM_SKIN_STATE__?.imageReady,heap:performance.memory?.usedJSHeapSize,styles:window.__CODEX_DREAM_SKIN_STYLE_SHEETS__?.size,analysis:window.__CODEX_DREAM_SKIN_ANALYSIS_CACHE__?.size})');
      if (state.ready) break;
    }
    if (!state.ready || state.styles !== 1) throw new Error('切换后图片或样式资源异常：' + JSON.stringify(state));
    report.switches.push({index: index + 1, theme: item.theme.name, ...state});
  }
  }
  report.afterSwitches = processSnapshot();
  await send('HeapProfiler.collectGarbage');
  report.afterGarbageCollection = await evaluate('({heap:performance.memory?.usedJSHeapSize,styles:window.__CODEX_DREAM_SKIN_STYLE_SHEETS__?.size,analysis:window.__CODEX_DREAM_SKIN_ANALYSIS_CACHE__?.size})');
  report.domCounters = await send('Memory.getDOMCounters');
  report.finishedAt = new Date().toISOString();
} finally {
  await evaluate('window.__CODEX_APPEARANCE_BENCHMARK_CANCEL__?.(); void 0');
  if (cleanupAllowed) await cleanup();
  if (report.focusEmulated) await send('Emulation.setFocusEmulationEnabled', {enabled: false});
  await fs.writeFile(path.join(output, 'results.json'), JSON.stringify(report, null, 2));
  socket.close();
}
