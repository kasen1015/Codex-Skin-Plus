static constexpr const char* InjectionFunction = R"PETSTYLE(// 此脚本只给原桌宠页面添加样式，任务内容和事件继续使用 Codex 的实现。
((cssText, mode, restore) => {
  const styleId = 'codex-native-pet-style';
  const attribute = 'data-codex-native-pet-style';
  const stateKey = '__CODEX_NATIVE_PET_STYLE_ALIGNMENT__';
  if (restore) {
    window[stateKey]?.stop();
    delete window[stateKey];
    document.getElementById(styleId)?.remove();
    document.documentElement?.removeAttribute(attribute);
    return { restored: true };
  }
  const route = new URLSearchParams(location.search).get('initialRoute') || '';
  const isPet = location.protocol === 'app:' && (
    route === '/avatar-overlay' || route.startsWith('/avatar-overlay/') ||
    location.pathname.endsWith('/avatar-overlay-composition-surface.html') ||
    Boolean(document.querySelector('[data-avatar-overlay-size="mascot"]'))
  );
  if (!isPet || !document.documentElement) return { surface: false };
  let style = document.getElementById(styleId);
  if (!style) {
    style = document.createElement('style');
    style.id = styleId;
    document.documentElement.appendChild(style);
  }
  if (style.textContent !== cssText) style.textContent = cssText;
  document.documentElement.setAttribute(attribute, mode);
  let state = window[stateKey];
  if (!state) {
    state = { tray: null, mascot: null, frame: 0 };
    state.align = () => {
      const tray = document.querySelector('[data-avatar-overlay-size="notification-tray"]');
      const mascot = document.querySelector('[data-avatar-overlay-size="mascot"]');
      if (tray !== state.tray) {
        if (state.tray) state.resizeObserver.unobserve(state.tray);
        state.tray?.style.removeProperty('--codex-native-pet-offset');
        state.tray = tray;
        if (tray) state.resizeObserver.observe(tray);
      }
      if (mascot !== state.mascot) {
        if (state.mascot) state.resizeObserver.unobserve(state.mascot);
        state.mascot = mascot;
        if (mascot) state.resizeObserver.observe(mascot);
      }
      if (!tray) return;
      if (getComputedStyle(tray).getPropertyValue('--codex-native-pet-align').trim() !== '1' || !mascot) {
        if (tray.style.getPropertyValue('--codex-native-pet-offset')) tray.style.removeProperty('--codex-native-pet-offset');
        return;
      }
      const cardBox = tray.getBoundingClientRect();
      const mascotBox = mascot.getBoundingClientRect();
      if (!cardBox.width || !mascotBox.width) return;
      const distance = mascotBox.right - cardBox.right;
      if (Math.abs(distance) < 0.2) return;
      const previous = parseFloat(tray.style.getPropertyValue('--codex-native-pet-offset')) || 0;
      // 独立的 translate 不覆盖 Codex 自己用于拖动、堆叠和淡入的 transform。
      const offset = Math.round((previous + distance) * 64) / 64;
      tray.style.setProperty('--codex-native-pet-offset', offset + 'px');
    };
    state.schedule = () => {
      if (state.frame) return;
      state.frame = requestAnimationFrame(() => { state.frame = 0; state.align(); });
    };
    state.resizeObserver = new ResizeObserver(state.schedule);
    state.observer = new MutationObserver(records => {
      // 宠物逐帧切换精灵样式不改变卡片位置，避免因此每帧查询布局。
      if (records.some(record => record.type === 'childList' ||
        record.target.matches?.('[data-avatar-overlay-size="notification-tray"],[data-avatar-overlay-size="mascot"]') ||
        state.tray?.contains(record.target))) state.schedule();
    });
    state.observer.observe(document.documentElement, {
      subtree: true, childList: true, attributes: true,
      attributeFilter: ['style', 'class', 'data-avatar-overlay-size']
    });
    window.addEventListener('resize', state.schedule);
    state.stop = () => {
      state.observer.disconnect();
      state.resizeObserver.disconnect();
      cancelAnimationFrame(state.frame);
      window.removeEventListener('resize', state.schedule);
      state.tray?.style.removeProperty('--codex-native-pet-offset');
    };
    window[stateKey] = state;
  }
  state.align();
  // 背板也使用 activity 材质。用含前景内容的元素确认实际任务卡片。
  const cards = [...document.querySelectorAll('[data-avatar-overlay-material-variant="activity"]')]
    .filter(node => node.querySelector('[data-avatar-overlay-activity-content]'));
  return {
    surface: true,
    count: cards.length,
    widths: cards.map(node => Math.round(node.getBoundingClientRect().width)),
    rightEdgeErrors: cards.map(node => {
      const mascot = document.querySelector('[data-avatar-overlay-size="mascot"]');
      return mascot ? Math.round((node.getBoundingClientRect().right - mascot.getBoundingClientRect().right) * 10) / 10 : null;
    }),
    // 只读取颜色和尺寸，避免将会话正文写入工具日志。
    applied: cards.length > 0 && cards.every(node => {
      if (node.getBoundingClientRect().width < 1) return false;
      const computed = getComputedStyle(node);
      return mode === 'probe'
        ? computed.outlineColor === 'rgb(175, 248, 219)' && computed.outlineStyle === 'solid'
        : computed.backgroundImage.includes('gradient');
    })
  };
})
)PETSTYLE";
