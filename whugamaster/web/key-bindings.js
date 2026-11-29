(() => {
  'use strict';

  const defaults = { jump: 'Space', crouch: 'KeyC', assist: 'KeyR' };
  const names = { jump: '跳跃', crouch: '蹲下 / 起身', assist: '自瞄模式' };
  const fixed = {
    KeyW: '移动', KeyA: '移动', KeyS: '移动', KeyD: '移动',
    KeyH: '切换视角', KeyK: '收起队友画面', KeyL: '放大队友画面',
    KeyM: '地图', KeyP: '标点', KeyQ: '小陀螺',
    ArrowUp: '转头', ArrowDown: '转头', ArrowLeft: '转头', ArrowRight: '转头',
    F11: '全屏'
  };
  const storageKey = 'whugamaster.keyBindings.v1';
  const actions = Object.keys(defaults);
  const buttons = document.querySelectorAll('[data-bind-action]');
  const status = document.getElementById('binding-status');
  const settings = document.getElementById('key-settings');
  let bindings = load();
  let editing = null;

  function allowed(code) {
    return typeof code === 'string' && !Object.hasOwn(fixed, code) &&
      /^(Key[A-Z]|Digit[0-9]|Space|ShiftLeft|ShiftRight)$/.test(code);
  }

  function load() {
    try {
      const saved = JSON.parse(window.localStorage.getItem(storageKey));
      if (saved && actions.every(action => allowed(saved[action])) &&
          new Set(actions.map(action => saved[action])).size === actions.length) {
        return Object.fromEntries(actions.map(action => [action, saved[action]]));
      }
    } catch (_) { /* Storage can be unavailable in a private or restricted browser. */ }
    return { ...defaults };
  }

  function keyName(code) {
    if (code === 'Space') return '空格';
    if (code === 'ShiftLeft') return '左 Shift';
    if (code === 'ShiftRight') return '右 Shift';
    return code.replace(/^(Key|Digit)/, '');
  }

  function label(action) {
    return keyName(bindings[action]);
  }

  function refresh() {
    for (const button of buttons) {
      const action = button.dataset.bindAction;
      button.textContent = editing === action ? '请按新键…' : label(action);
      button.setAttribute('aria-pressed', String(editing === action));
      button.setAttribute('aria-label', names[action] + '，当前键位 ' + label(action));
    }
    for (const hint of document.querySelectorAll('[data-binding-label]')) {
      hint.textContent = label(hint.dataset.bindingLabel);
    }
  }

  function save(message) {
    editing = null;
    try {
      window.localStorage.setItem(storageKey, JSON.stringify(bindings));
    } catch (_) {
      message += '。当前浏览器只能保留到本次关闭页面';
    }
    refresh();
    status.textContent = message + '。';
    window.dispatchEvent(new Event('whuga-keybindings-change'));
  }

  function cancelCapture() {
    if (!editing) return;
    editing = null;
    refresh();
    status.textContent = '已取消改键。';
  }

  function handleKeyDown(event) {
    if (!editing) return false;
    if (!settings.open || document.getElementById('menu-layer').hidden) {
      cancelCapture();
      return false;
    }
    event.preventDefault();
    event.stopPropagation();
    if (event.repeat) return true;
    const code = event.code;
    if (code === 'Escape') {
      cancelCapture();
      return true;
    }
    if (event.ctrlKey || event.altKey || event.metaKey ||
        (event.shiftKey && code !== 'ShiftLeft' && code !== 'ShiftRight')) {
      status.textContent = '请单独按一个键。';
      return true;
    }
    if (Object.hasOwn(fixed, code)) {
      status.textContent = '这个键用于「' + fixed[code] + '」，请换一个。';
      return true;
    }
    if (!allowed(code)) {
      status.textContent = '请选择字母、数字、空格或左右 Shift。';
      return true;
    }
    const owner = actions.find(action => action !== editing && bindings[action] === code);
    if (owner) {
      status.textContent = '这个键已用于「' + names[owner] + '」，请换一个。';
      return true;
    }
    bindings[editing] = code;
    save(names[editing] + '已设为 ' + keyName(code));
    return true;
  }

  for (const button of buttons) {
    button.addEventListener('click', () => {
      if (editing === button.dataset.bindAction) {
        cancelCapture();
        return;
      }
      editing = button.dataset.bindAction;
      refresh();
      status.textContent = '请按「' + names[editing] + '」的新键，Esc 取消。';
    });
  }
  document.getElementById('reset-key-bindings').addEventListener('click', () => {
    bindings = { ...defaults };
    save('三个键位已恢复默认');
  });
  settings.addEventListener('toggle', () => { if (!settings.open) cancelCapture(); });
  window.addEventListener('blur', cancelCapture);
  window.whugaKeys = { code: action => bindings[action], label, handleKeyDown, cancelCapture };
  refresh();
})();
