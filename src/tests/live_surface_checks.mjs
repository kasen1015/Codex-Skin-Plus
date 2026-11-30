// 在真实 Codex 渲染器内放置短时部件夹具，验证中文、代码、表格、菜单和逐字变更；不发送会话消息。
import fs from 'node:fs/promises';
import {once} from 'node:events';
const args = process.argv.slice(2);
if (!args.includes('--run') || !args.includes('--payload') || !args.includes('--output')) throw Error('需要 --run、--payload 和 --output');
const option = key => args[args.indexOf(key) + 1];
const targets = await (await fetch('http://127.0.0.1:9336/json/list')).json();
const target = targets.find(item => item.type === 'page' && item.url === 'app://-/index.html');
if (!target) throw Error('没有找到 Codex 主窗口');
const socket = new WebSocket(target.webSocketDebuggerUrl);
await once(socket, 'open');
let next = 0;
const pending = new Map();
socket.addEventListener('message', ({data}) => {
  const message = JSON.parse(data), request = pending.get(message.id);
  if (!request) return;
  pending.delete(message.id); clearTimeout(request.timer);
  if (message.error) request.reject(Error(JSON.stringify(message.error))); else request.resolve(message.result);
});
function send(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = ++next, timer = setTimeout(() => {pending.delete(id); reject(Error('部件回归协议超时'));}, 15000);
    pending.set(id, {resolve, reject, timer}); socket.send(JSON.stringify({id, method, params}));
  });
}
async function evaluate(expression) {
  const result = await send('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
  if (result.exceptionDetails) throw Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
  return result.result.value;
}
let installed = false;
try {
  if (await evaluate('!!window.__CODEX_DREAM_SKIN_STATE__')) throw Error('请先恢复主题，再运行独立部件回归');
  await evaluate(await fs.readFile(option('--payload'), 'utf8')); installed = true;
  for (let index = 0; index < 60; index++) {
    if (await evaluate('window.__CODEX_DREAM_SKIN_STATE__?.imageReady')) break;
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  const report = await evaluate(`(async()=>{
    const state=window.__CODEX_DREAM_SKIN_STATE__;
    if(!state?.imageReady)throw Error('主题背景没有完成加载');
    const owner=document.querySelector('[data-ds-part="message"]');
    if(!owner)throw Error('当前页面没有消息部件，无法进行实际渲染器回归');
    const fixture=document.createElement('div'),menu=document.createElement('div');
    fixture.style.cssText='position:absolute;left:-10000px;top:0;width:320px';
    const code=document.createElement('pre'),text=document.createElement('code');
    code.setAttribute('data-markdown-copy','code-block');text.textContent='const 外观 = "薄荷玻璃";';code.append(text);
    const table=document.createElement('table'),row=document.createElement('tr'),cell=document.createElement('td');
    cell.textContent='外观设置已保存';row.append(cell);table.append(row);
    const stream=document.createElement('span');fixture.append(code,table,stream);owner.append(fixture);
    const pause=ms=>new Promise(resolve=>setTimeout(resolve,ms));
    try{
      await pause(300);
      const before=state.metrics.partPasses;
      for(const character of '正在应用当前外观方案'){stream.textContent+=character;await pause(25);}
      await pause(150);
      const after=state.metrics.partPasses;
      const readable=node=>getComputedStyle(node).display!=='none'&&getComputedStyle(node).visibility!=='hidden'&&Number(getComputedStyle(node).opacity)>0;
      menu.setAttribute('role','menu');menu.textContent='外观选项';
      menu.style.cssText='position:fixed;left:-10000px;top:0;width:220px';document.body.append(menu);await pause(200);
      const result={codeFixture:readable(code)&&text.textContent==='const 外观 = "薄荷玻璃";',tableFixture:readable(table)&&cell.textContent==='外观设置已保存',chineseText:stream.textContent==='正在应用当前外观方案',streamMutationNoRescan:before===after,partPassesBefore:before,partPassesAfter:after,menuScope:state.scope?.overlay===true};
      if(!result.codeFixture||!result.tableFixture||!result.chineseText||!result.streamMutationNoRescan||!result.menuScope)throw Error(JSON.stringify(result));
      return result;
    }finally{fixture.remove();menu.remove();}
  })()`);
  await fs.writeFile(option('--output'), JSON.stringify(report, null, 2));
  console.log(JSON.stringify(report));
} finally {
  if (installed) await evaluate('window.__CODEX_DREAM_SKIN_STATE__?.cleanup();void 0');
  socket.close();
}
