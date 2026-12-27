/* ================= UI：选择文本 → NBT 文件树 → 生成 .mcstructure ================= */
const $ = (id) => document.getElementById(id);

const DEMO = `# 文本示例（NBT 预设）
# 一个 { } 就是一条，多个会依次排开
{CustomName:'{"text":"§b示例箱子","color":"aqua"}', Items:
 [{Name:"minecraft:tnt",Count:64b,Slot:0b}
 ,{Name:"minecraft:flint_and_steel",Count:1b,Slot:1b}], id:"minecraft:chest"}

# 再来一条，自动摆到旁边
{Items:[{Name:"minecraft:diamond",Count:64b,Slot:0b}
       ,{Name:"minecraft:netherite_ingot",Count:16b,Slot:1b}], id:"minecraft:chest"}`;

/* 固定参数：不需要用户设置 */
const OPTS = {
  mode: 'auto',
  spacing: 1,
  cols: 8,
  defaultBlock: 'minecraft:chest',
  defaultEntity: 'minecraft:armor_stand',
  itemMode: 'chest',
};

/* 触屏上说的“长按”，桌面上说的“右键”，同一套菜单 */
const IS_TOUCH = (typeof matchMedia === 'function' && matchMedia('(pointer:coarse)').matches)
  || (typeof navigator !== 'undefined' && navigator.maxTouchPoints > 0);
const ACT_WORD = IS_TOUCH ? '长按' : '右键';

const state = { entries: [], warnings: [], loaded: false, text: '', struct: null, textKind: 0 };

/* ---------- 工具 ---------- */
function escapeHtml(s) {
  return String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}
function toast(msg) {
  const t = $('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(toast._t);
  toast._t = setTimeout(() => t.classList.remove('show'), 2200);
}
// 自动识别 UTF-8 / GBK（Windows 记事本另存的 TXT 常是 GBK）
function decodeText(u8) {
  if (!u8 || !u8.length) return '';
  if (u8[0] === 0xEF && u8[1] === 0xBB && u8[2] === 0xBF) u8 = u8.subarray(3);
  try { return new TextDecoder('utf-8', { fatal: true }).decode(u8); } catch (e) {}
  for (const enc of ['gbk', 'gb18030']) {
    try { return new TextDecoder(enc).decode(u8); } catch (e) {}
  }
  return new TextDecoder('utf-8').decode(u8);
}
function toBase64(bytes) {
  let s = '';
  const chunk = 0x8000;
  for (let i = 0; i < bytes.length; i += chunk) {
    s += String.fromCharCode.apply(null, bytes.subarray(i, i + chunk));
  }
  return btoa(s);
}

/* ---------- NBT 树渲染 ---------- */
const TYPE_NAME = {
  string: '字符串', byte: '字节', short: '短整', int: '整型', long: '长整',
  float: '浮点', double: '双精', list: '列表', compound: '复合',
  byte_array: '字节数组', int_array: '整型数组', long_array: '长整数组',
};
const NUM_SUFFIX = { byte: 'b', short: 's', int: '', long: 'L', float: 'f', double: 'd' };

function isContainer(tag) {
  return tag && (tag.t === 'compound' || tag.t === 'list' || tag.t === 'byte_array' || tag.t === 'int_array' || tag.t === 'long_array');
}
function kidsOf(tag) {
  if (tag.t === 'compound') return Object.keys(tag.v).map((k) => [k, tag.v[k]]);
  if (tag.t === 'list') return tag.v.map((x, i) => ['[' + i + ']', x]);
  if (tag.t === 'byte_array') return tag.v.map((x, i) => ['[' + i + ']', { t: 'byte', v: x }]);
  if (tag.t === 'int_array') return tag.v.map((x, i) => ['[' + i + ']', { t: 'int', v: x }]);
  if (tag.t === 'long_array') return tag.v.map((x, i) => ['[' + i + ']', { t: 'long', v: x }]);
  return [];
}
function summary(tag) {
  if (tag.t === 'compound') return '{' + Object.keys(tag.v).length + ' 项}';
  if (tag.t === 'list') return '[ ' + tag.v.length + ' 项 ]';
  if (tag.t === 'byte_array') return '[B; ' + tag.v.length + ' 项]';
  if (tag.t === 'int_array') return '[I; ' + tag.v.length + ' 项]';
  if (tag.t === 'long_array') return '[L; ' + tag.v.length + ' 项]';
  return '';
}
function valueCell(tag) {
  const t = tag.t;
  if (t === 'string') {
    let s = tag.v;
    const cut = s.length > 46 ? s.slice(0, 46) + '…' : s;
    return { cls: 'str', html: '"' + escapeHtml(cut) + '"' };
  }
  if (t === 'byte' || t === 'short' || t === 'int' || t === 'long' || t === 'float' || t === 'double') {
    const suf = NUM_SUFFIX[t] || '';
    return { cls: 'num', html: escapeHtml(String(tag.v)) + suf };
  }
  return { cls: 'nul', html: '' };
}

function pathAttr(e, path) {
  if (e === undefined || e === null || !path) return '';
  return ' data-e="' + e + '" data-p="' + escapeHtml(JSON.stringify(path)) + '"';
}

let treeStyle = 'list';
try { treeStyle = localStorage.getItem('box_tree_style') || 'list'; } catch (e) {}
if (treeStyle !== 'tree') treeStyle = 'list';

/* ---------- NBT 树：懒加载 + 就地编辑（仿 FunsboxNBT：按层展开、按批渲染） ---------- */
const PAGE = 200;          /* 每个容器一次渲染多少项 */
const PAGE_ENTRY = 120;    /* 条目列表一次显示多少条 */
const OPEN_KEY = (e, path) => e + '|' + path.join('\u0001');
let openSet = new Set();   /* 记住哪些节点是展开的，重绘后还原 */
let entriesShown = PAGE_ENTRY;

function typeNameOf(tag) { return TYPE_NAME[tag.t] || tag.t; }

/* 数一数整棵树有多少个节点（仿参考实现，标题上给个规模感） */
function countNodes(tag) {
  if (!tag) return 0;
  let n = 1;
  const t = tag.t;
  if (t === 'compound' && tag.v) {
    for (const kk in tag.v) n += countNodes(tag.v[kk]);
  } else if (t === 'list' && Array.isArray(tag.v)) {
    for (let i = 0; i < tag.v.length; i++) n += countNodes(tag.v[i]);
  }
  return n;
}
function totalNodes() {
  /* 大文本有几十万节点，每次重绘都数一遍会卡；条目没换就复用上次的结果 */
  if (state._nodesFor === state.entries && typeof state._nodeCount === 'number') return state._nodeCount;
  let n = 0;
  for (let i = 0; i < state.entries.length; i++)
    n += countNodes({ t: 'compound', v: state.entries[i].nbt || {} });   /* 条目的根是个复合 */
  state._nodesFor = state.entries;
  state._nodeCount = n;
  return n;
}

/* ---------- 长按 = 右键（安卓没有右键） ----------
   电脑上右键一行弹出全部编辑功能；手机上对这行（尤其是那个值）按住 0.42 秒，
   弹同一个菜单。手指一动超过 12px 就当成在滚列表，立刻取消。 */
const LONG_MS = 420, LONG_SLOP = 12;
let lpTimer = null, lpX = 0, lpY = 0, lpFired = 0;
function clearLongPress() { if (lpTimer) { clearTimeout(lpTimer); lpTimer = null; } }
function startLongPress(x, y, fn) {
  clearLongPress();
  lpX = x; lpY = y;
  lpTimer = setTimeout(() => {
    lpTimer = null;
    lpFired = Date.now();
    try { if (navigator.vibrate) navigator.vibrate(15); } catch (e) {}
    fn();
  }, LONG_MS);
}
function moveLongPress(x, y) {
  if (lpTimer && Math.hypot(x - lpX, y - lpY) > LONG_SLOP) clearLongPress();
}
/* 长按弹完菜单，手指抬起时浏览器还会补一个 click——那一下会把“改值”框又打开，挡掉它。
   只挡「和长按点基本同一个位置」的那一下，之后点菜单按钮（位置不同）照常生效。 */
document.addEventListener('click', (ev) => {
  if (!lpFired || Date.now() - lpFired > 900) return;
  const x = ev.clientX, y = ev.clientY;
  if (typeof x !== 'number' || Math.hypot(x - lpX, y - lpY) < 40) {
    ev.stopPropagation(); ev.preventDefault();
  }
}, true);

/* 一行的公共部分：小三角 + 名字 + 类型 + 值/摘要 + 操作按钮 */
function makeRowNode(o) {
  const node = document.createElement('div');
  node.className = 'node';
  const row = document.createElement('div');
  row.className = 'nrow';
  const container = isContainer(o.tag);
  if (container) row.classList.add('has');

  const caret = document.createElement('span');
  caret.className = 'caret';
  caret.textContent = container ? '▶' : '·';
  row.appendChild(caret);

  const k = document.createElement('span');
  k.className = 'k';
  k.textContent = o.label === '' ? '（根）' : o.label;
  row.appendChild(k);

  const t = document.createElement('span');
  t.className = 't';
  t.textContent = typeNameOf(o.tag);
  row.appendChild(t);

  if (container) {
    const v = document.createElement('span');
    v.className = 'v nul';
    v.textContent = summary(o.tag);
    row.appendChild(v);
  } else {
    const vc = valueCell(o.tag);
    const v = document.createElement('span');
    v.className = 'v ' + vc.cls;
    v.innerHTML = vc.html;
    if (o.editable) {
      v.dataset.p = '1';          /* 没有这个属性，CSS 里的虚线下划线就挂不上，看着根本不像能点 */
      v.title = '点一下改这个值';
      v.style.cursor = 'pointer';
      v.onclick = (ev) => { ev.stopPropagation(); editValue(o.e, o.path, v); };
    }
    row.appendChild(v);
  }

  if (o.editable) {
    const ops = document.createElement('span');
    ops.className = 'ops';
    const more = document.createElement('b');
    more.className = 'op more';
    more.textContent = '⋯';
    more.title = '更多：改名字 / 改类型 / 复制 / 上下移';
    more.onclick = (ev) => { ev.stopPropagation(); rowMenu(o.e, o.path); };
    ops.appendChild(more);
    if (container && o.tag.t !== 'byte_array' && o.tag.t !== 'int_array' && o.tag.t !== 'long_array') {
      const add = document.createElement('b');
      add.className = 'op add';
      add.textContent = '+';
      add.title = o.tag.t === 'list' ? '在末尾加一项' : '加一个字段';
      add.onclick = (ev) => { ev.stopPropagation(); addField(o.e, o.path); };
      ops.appendChild(add);
    }
    const del = document.createElement('b');
    del.className = 'op del';
    del.textContent = '×';
    del.title = o.path.length ? '删掉这一项' : '删掉这一条';
    del.onclick = (ev) => { ev.stopPropagation(); delField(o.e, o.path); };
    ops.appendChild(del);
    row.appendChild(ops);
  }

  node.appendChild(row);

  /* 右键 / 长按：把这一行的全部编辑功能叫出来（和 exe 的右键菜单一一对应） */
  row.addEventListener('contextmenu', (ev) => {
    ev.preventDefault();
    if (o.editable) rowMenu(o.e, o.path);
  });
  if (o.editable) {
    row.addEventListener('touchstart', (ev) => {
      if (ev.touches.length !== 1) { clearLongPress(); return; }
      const t0 = ev.touches[0];
      startLongPress(t0.clientX, t0.clientY, () => {
        row.classList.add('lp');
        rowMenu(o.e, o.path).then(() => row.classList.remove('lp'));
      });
    }, { passive: true });
    row.addEventListener('touchmove', (ev) => {
      const t0 = ev.touches && ev.touches[0];
      if (t0) moveLongPress(t0.clientX, t0.clientY);
    }, { passive: true });
    /* 抬手指：长按已经弹了菜单就在源头掐掉这个补偿 click（非 passive 才能 preventDefault） */
    row.addEventListener('touchend', (ev) => {
      const fired = !!lpTimer ? 0 : lpFired;
      clearLongPress();
      if (fired && Date.now() - fired < 900) { ev.preventDefault(); ev.stopPropagation(); }
    }, { passive: false });
    row.addEventListener('touchcancel', clearLongPress, { passive: true });
  }

  if (container) {
    const box = document.createElement('div');
    box.className = 'nkids';
    node.appendChild(box);
    node._kidsBox = box;
    node._o = o;
    row.onclick = () => toggleNode(node, o);
    row._node = node;
    node._headEl = row;
    if (settings.expandAll) ensureLiveObs().observe(row);
    if (openSet.has(OPEN_KEY(o.e, o.path))) {
      node.classList.add('open');
      fillKids(box, o);
    }
  }
  return node;
}

function kidsOfPath(tag) {
  if (tag.t === 'compound') return Object.keys(tag.v).map((kk) => ({ label: kk, tag: tag.v[kk], seg: kk }));
  if (tag.t === 'list') return tag.v.map((x, i) => ({ label: '[' + i + ']', tag: x, seg: i }));
  return [];
}

function fillKids(box, o) {
  if (box._gap) { box.innerHTML = ''; box._gap = 0; box._shown = 0; }
  const kids = kidsOfPath(o.tag);
  let shown = box._shown || 0;
  const frag = document.createDocumentFragment();
  const end = Math.min(kids.length, shown + PAGE);
  for (let i = shown; i < end; i++) {
    const it = kids[i];
    frag.appendChild(makeRowNode({
      e: o.e, path: o.path.concat(it.seg), tag: it.tag, label: it.label,
      depth: (o.depth || 0) + 1, editable: o.editable,
    }));
  }
  box._shown = end;
  const old = box.querySelector(':scope > .more');
  if (old) old.remove();
  box.appendChild(frag);
  if (end < kids.length) {
    const m = document.createElement('div');
    m.className = 'nrow more';
    m.innerHTML = '<span class="v nul">显示更多（还有 ' + (kids.length - end).toLocaleString() + ' 项）</span>';
    m.onclick = (ev) => { ev.stopPropagation(); fillKids(box, o); };
    box.appendChild(m);
    watchMore(m, () => fillKids(box, o));
  }
}

function toggleNode(node, o) {
  node._auto = false;
  autoNodes.delete(node);
  const key = OPEN_KEY(o.e, o.path);
  const box = node._kidsBox;
  if (node.classList.contains('open')) {
    node.classList.remove('open');
    openSet.delete(key);
    return;
  }
  if (!box._shown) fillKids(box, o);
  node.classList.add('open');
  openSet.add(key);
}

/* 全部展开：只铺「眼前这一段」——滑到哪铺哪，滑远的换成同高占位，滑回来立刻还原 */
const ROW_BUDGET = 2500;      /* 同时存在的明细行上限（条目头不算） */
let liveObs = null, sweepTimer = 0;
const autoNodes = new Set();

/* 明细行数：条目头每行有两个（看到那行 + 隐藏的根节点行），不算进预算 */
function treeRowCount() {
  const t = $('tree');
  if (!t) return 0;
  const heads = t.querySelectorAll('.entry > .nrow.erow').length;
  return Math.max(0, t.getElementsByClassName('nrow').length - heads * 2 - 4);
}
/* 收起 = 换成一块同高的占位：行没了，但布局高度不变，滚动不会跳、也不会把滚动顶回去 */
function collapseAuto(node) {
  const box = node._kidsBox;
  if (!box || box._gap) return;
  const h = box.offsetHeight;
  if (h <= 0) return;
  box.innerHTML = '<div class="vgap" style="height:' + h + 'px"></div>';
  box._gap = h;
  box._shown = 0;
  autoNodes.delete(node);
}
function refillAuto(node) {
  const box = node._kidsBox;
  if (!box || !box._gap) return false;
  const o = node._o;
  box.innerHTML = '';
  box._gap = 0;
  box._shown = 0;
  fillKids(box, o);
  node.classList.add('open');
  autoNodes.add(node);
  return true;
}
/* 重排前把「自动铺开」的记录清掉（DOM 要重建，留着也没用，还容易越滚越多） */
function dropAutoOpens() {
  for (const n of autoNodes) n._auto = false;
  autoNodes.clear();
}
/* 滑远的那批收起来：滚动时扫一遍，比 IntersectionObserver 靠谱 */
function sweepAuto() {
  if (!settings.expandAll) return;
  const vh = window.innerHeight || 800;
  for (const n of Array.from(autoNodes)) {
    if (!n.isConnected || !n._kidsBox) { autoNodes.delete(n); continue; }
    const all = n.getBoundingClientRect();
    const head = (n._headEl || n).getBoundingClientRect();
    if (all.bottom < -600 || head.top > vh + 1200) collapseAuto(n);   /* 整块滑出视野才收 */
  }
}
function ensureSweep() {
  if (ensureSweep._on) return;
  ensureSweep._on = true;
  const kick = () => {
    if (sweepTimer) return;
    sweepTimer = requestAnimationFrame(() => { sweepTimer = 0; sweepAuto(); });
  };
  document.addEventListener('scroll', kick, true);
  window.addEventListener('resize', kick);
}
function ensureLiveObs() {
  ensureSweep();
  if (liveObs) return liveObs;
  liveObs = new IntersectionObserver((list) => {
    for (const it of list) {
      if (!it.isIntersecting) continue;
      if (!settings.expandAll) continue;
      const node = it.target._node || it.target;
      if (!node || !node._o || !node._kidsBox) continue;
      if (refillAuto(node)) continue;                    /* 之前收起来的，就地还原 */
      if (node.classList.contains('open')) continue;
      if (treeRowCount() > ROW_BUDGET) continue;          /* 到顶了先不铺，等远处收起来 */
      if (!node._kidsBox._shown) fillKids(node._kidsBox, node._o);
      node.classList.add('open');
      node._auto = true;
      autoNodes.add(node);
    }
  }, { root: null, rootMargin: '600px 0px 600px 0px' });
  return liveObs;
}

/* 「显示更多」行滑到眼前就接着铺（只影响这一层，行数很小） */
let moreObs = null;
function watchMore(el, go) {
  el._go = go;
  if (!settings.expandAll) return;
  if (!moreObs) {
    moreObs = new IntersectionObserver((list) => {
      for (const it of list) {
        if (!it.isIntersecting) continue;
        const t = it.target;
        moreObs.unobserve(t);
        if (t._go) t._go();          /* 条目行本身很便宜，滑到就自动往上加 */
      }
    }, { root: null, rootMargin: '320px' });
  }
  moreObs.observe(el);
}

/* 小文件一次铺开 */
function autoOpen(roots, budget) {
  let rows = 0;
  const queue = roots.slice();
  while (queue.length && rows < budget) {
    const node = queue.shift();
    const o = node._o;
    if (!o || !isContainer(o.tag)) continue;
    const n = kidsOfPath(o.tag).length;
    if (!n) continue;
    if (!node._kidsBox._shown) fillKids(node._kidsBox, o);
    node.classList.add('open');
    openSet.add(OPEN_KEY(o.e, o.path));
    rows += Math.min(n, PAGE);
    for (const ch of Array.from(node._kidsBox.children)) {
      if (ch._o && isContainer(ch._o.tag)) queue.push(ch);
      if (rows >= budget) break;
    }
  }
}

function renderTree(skipStruct) {
  /* renderStruct 自己也会调 renderTree 画条目，这里要能跳过上面的转派，否则互相调用直接爆栈 */
  if (!skipStruct && state.struct) return renderStruct();
  const tree = $('tree'), warns = $('warns'), info = $('treeInfo');
  const KIND = { block: ['方块', 'block'], entity: ['实体', 'entity'], item: ['物品箱', 'item'], struct: ['结构', 'block'] };
  if (!state.entries.length) {
    const rawText = (($('input') && $('input').value) || '').trim();
    let emptyMsg = '选择一个 TXT 文件，这里会列出里面的 NBT';
    if (state.loaded) {
      if (!rawText) emptyMsg = '文本是空的，先粘入或打开一个 TXT';
      else if (state.warnings && state.warnings.length) {
        /* 全部提示都是「已跳过」时（例如只给了 /give），别报成“文本损坏”，
           那份文本一点问题都没有，只是里面没有能变成结构的东西。 */
        const onlyCmd = state.warnings.every((w) => String(w).indexOf('这不是 NBT 文本') >= 0);
        const allSkipped = state.warnings.every((w) => String(w).indexOf('已跳过') >= 0 || String(w).indexOf('已忽略') >= 0);
        emptyMsg = onlyCmd
          ? '这不是 NBT 文本 —— 里面只有游戏指令。指令在游戏里直接敲就有用，不需要经过本软件。'
          : allSkipped
          ? '这段文本里没有可以变成结构的内容。看看下面的提示。'
          : '这段 NBT 文本可能不完整或已损坏：有 ' + state.warnings.length +
            ' 处没能看懂，也没凑出完整的条目。检查括号/引号是否闭合、文本是否被截断。';
      }
      else emptyMsg = '这段 NBT 文本里没解析出条目：内容可能不完整、被截断或已损坏（括号/引号没闭合最常见）。';
    }
    tree.innerHTML = '<div class="empty">' + emptyMsg + '</div>';
    info.textContent = state.loaded ? '0 条' : '—';
    warns.innerHTML = state.warnings.length
      ? '<div class="warnbox">' + state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
    return;
  }

  const total = state.entries.length;
  if (entriesShown < PAGE_ENTRY) entriesShown = PAGE_ENTRY;
  const n = Math.min(total, entriesShown);
  const frag = document.createDocumentFragment();
  for (let i = 0; i < n; i++) {
    const e = state.entries[i];
    const kd = KIND[e.kind] || KIND.block;
    const wrap = document.createElement('div');
    wrap.className = 'entry';

    const erow = document.createElement('div');
    erow.className = 'nrow has erow';
    const caret = document.createElement('span');
    caret.className = 'caret';
    caret.textContent = '▶';
    erow.appendChild(caret);
    const idx = document.createElement('span');
    idx.className = 'idx';
    idx.textContent = (i + 1);
    erow.appendChild(idx);
    const tg = document.createElement('span');
    tg.className = 'tag ' + kd[1];
    tg.textContent = kd[0];
    erow.appendChild(tg);
    const idk = document.createElement('span');
    idk.className = 'k';
    idk.textContent = e.id;
    erow.appendChild(idk);
    const pos = document.createElement('span');
    pos.className = 'pos';
    pos.textContent = Array.isArray(e.pos) ? '(' + e.pos.join(', ') + ')' : '自动排列';
    erow.appendChild(pos);
    /* 指令翻译来的条目，标一下来源，免得看着像凭空变出来的箱子 */
    if (e.itemOf) {
      const io = document.createElement('span');
      io.className = 'pos';
      io.textContent = '来自物品 ' + String(e.itemOf).replace('minecraft:', '');
      erow.appendChild(io);
    }
    const ops = document.createElement('span');
    ops.className = 'ops';
    const del = document.createElement('b');
    del.className = 'op del';
    del.textContent = '×';
    del.title = '删掉这一条';
    del.onclick = (ev) => { ev.stopPropagation(); delField(i, []); };
    ops.appendChild(del);
    erow.appendChild(ops);
    wrap.appendChild(erow);

    const rootTag = { t: 'compound', v: e.nbt || {} };
    const node = makeRowNode({ e: i, path: [], tag: rootTag, label: '', depth: 0, editable: true });
    node.classList.add('hiddenHead');
    wrap.appendChild(node);
    const box = node._kidsBox;
    const key = OPEN_KEY(i, []);
    if (openSet.has(key) || (total <= 8)) {
      fillKids(box, node._o);
      node.classList.add('open');
      openSet.add(key);
    }
    erow.onclick = () => toggleNode(node, node._o);
    erow._node = node;
    node._headEl = erow;
    /* 条目头这一行（「1 方块 minecraft:xxx」）以前右键/长按是死的，只有子行能弹菜单。
       这里补上，和子行一样：电脑右键、手机长按，弹的就是这一条的全部操作。 */
    erow.addEventListener('contextmenu', (ev) => { ev.preventDefault(); rowMenu(i, []); });
    erow.addEventListener('touchstart', (ev) => {
      if (ev.touches.length !== 1) { clearLongPress(); return; }
      const t0 = ev.touches[0];
      startLongPress(t0.clientX, t0.clientY, () => {
        erow.classList.add('lp');
        rowMenu(i, []).then(() => erow.classList.remove('lp'));
      });
    }, { passive: true });
    erow.addEventListener('touchmove', (ev) => {
      const t0 = ev.touches && ev.touches[0];
      if (t0) moveLongPress(t0.clientX, t0.clientY);
    }, { passive: true });
    erow.addEventListener('touchend', () => { clearLongPress(); }, { passive: true });
    if (settings.expandAll) ensureLiveObs().observe(erow);
    frag.appendChild(wrap);
  }
  if (n < total) {
    const m = document.createElement('div');
    m.className = 'nrow more';
    m.innerHTML = '<span class="v nul">显示更多条目（还有 ' + (total - n).toLocaleString() + ' 条，共 ' + total.toLocaleString() + ' 条）</span>';
    m.onclick = () => { entriesShown += PAGE_ENTRY * 2; renderTree(); };
    frag.appendChild(m);
    m._go = () => { entriesShown += PAGE_ENTRY * 2; renderTree(); };
  }
  const keepTop = tree.scrollTop;
  if (settings.expandAll) dropAutoOpens();
  tree.innerHTML = '';
  tree.appendChild(frag);
  if (keepTop) tree.scrollTop = keepTop;
  if (settings.expandAll) {
    Array.from(tree.querySelectorAll('.entry > .nrow.erow')).forEach((er) => {
      if (er._node) ensureLiveObs().observe(er);
    });
    const mo = tree.querySelector(':scope > .more');
    if (mo && mo._go) watchMore(mo, mo._go);
  } else if (total <= 8) autoOpen(Array.from(tree.querySelectorAll('.entry > .node')), 600);

  info.textContent = totalNodes().toLocaleString() + ' 个节点' +
    (settings.expandAll ? ' · 已全部展开' : ' · 先展开 ' + PAGE + ' 行');
  warns.innerHTML = state.warnings.length
    ? '<div class="warnbox">有 ' + state.warnings.length + ' 处没看懂，已跳过：<br>' +
      state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
}

/* ---------- 自绘输入 / 确认（安卓 WebView 不支持 prompt、confirm） ---------- */
let askResolve = null;
/* 安卓 WebView 里一次点击会补发一个“影子 click”（坐标跟原点击一样），弹窗刚显示就被它
   打在遮罩/按钮上关掉（表现为弹一下就没、值改不了）。这里只挡这种影子 click：
   弹窗打开后用户真正按下的点击（有新的 pointerdown、位置也不同）照常生效。 */
let lastPX = 0, lastPY = 0, pressX = 0, pressY = 0, pressAt = 0;
document.addEventListener('pointerdown', (e) => {
  lastPX = pressX = e.clientX; lastPY = pressY = e.clientY; pressAt = Date.now();
}, true);
document.addEventListener('touchstart', (e) => {
  const t = e.touches && e.touches[0];
  if (t) { lastPX = pressX = t.clientX; lastPY = pressY = t.clientY; pressAt = Date.now(); }
}, true);
const askOpen = { x: 0, y: 0, t: 0 }, setOpen = { x: 0, y: 0, t: 0 }, abOpen = { x: 0, y: 0, t: 0 };
const markOpen = (o) => { o.x = lastPX; o.y = lastPY; o.t = Date.now(); };
function isGhost(e, o) {
  if (!o.t || Date.now() - o.t > 700) return false;
  const p = (e.changedTouches && e.changedTouches[0]) || e;
  const x = p.clientX, y = p.clientY;
  if (typeof x !== 'number' || typeof y !== 'number') return false;
  if (pressAt > o.t && Math.hypot(x - pressX, y - pressY) < 12) return false;
  return Math.hypot(x - o.x, y - o.y) < 36;
}
let askKind = 'text', askMenuEl = null;
function aboutAskEnd(v) {
  const r = askResolve; askResolve = null;
  $('askMask').classList.add('hidden');
  if (askMenuEl) { askMenuEl.remove(); askMenuEl = null; }
  if (r) r(v);
}
/* 统一准备弹层：防止上一次的类型（菜单/确认）残留 */
function prepAsk(kind) {
  if (askResolve) { const r = askResolve; askResolve = null; r(null); }
  askKind = kind;
  $('askOk').classList.toggle('hidden', kind === 'menu');
  $('askNo').classList.toggle('hidden', kind === 'menu');
  $('askInput').classList.toggle('hidden', kind !== 'text');
  if (askMenuEl) { askMenuEl.remove(); askMenuEl = null; }
}
function askMenu(title, items, msg) {
  return new Promise((resolve) => {
    prepAsk('menu');
    askResolve = resolve;
    $('askTitle').textContent = title || '操作';
    $('askMsg').textContent = msg || '';
    $('askMsg').classList.toggle('hidden', !msg);
    const box = document.createElement('div');
    box.className = 'menulist';
    for (const it of items) {
      if (!it) continue;
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'btn ghost menurow' + (it.danger ? ' danger' : '');
      b.textContent = it.label;
      b.onclick = (ev) => { ev.stopPropagation(); aboutAskEnd(it.key); };
      box.appendChild(b);
    }
    $('askMsg').parentNode.insertBefore(box, $('askMsg').nextSibling);
    askMenuEl = box;
    markOpen(askOpen);
    $('askMask').classList.remove('hidden');
  });
}
function askText(title, def, msg) {
  return new Promise((resolve) => {
    prepAsk('text');
    askResolve = resolve;
    $('askTitle').textContent = title || '输入';
    $('askMsg').textContent = msg || '';
    $('askMsg').classList.toggle('hidden', !msg);
    const inp = $('askInput');
    inp.value = def == null ? '' : String(def);
    inp.classList.remove('hidden');
    /* 值里有换行时整个框跟着长高，最高到屏幕的 55%（最多 460px），再高就上下滚 */
    const grow = () => {
      try {
        inp.style.height = 'auto';
        const cap = Math.min(460, Math.round(window.innerHeight * 0.55));
        inp.style.height = Math.max(Math.min(inp.scrollHeight || 38, cap), 38) + 'px';
        inp.style.overflowY = (inp.scrollHeight || 0) > cap ? 'auto' : 'hidden';
      } catch (e) {}
    };
    inp.oninput = grow;
    grow();
    markOpen(askOpen);
    $('askMask').classList.remove('hidden');
    setTimeout(() => { try { inp.focus(); const n = inp.value.length; inp.setSelectionRange(n, n); } catch (e) {} }, 30);
  });
}
function askConfirm(title, msg) {
  return new Promise((resolve) => {
    prepAsk('confirm');
    askResolve = (v) => resolve(v === true);
    $('askTitle').textContent = title || '确认';
    $('askMsg').textContent = msg || '';
    $('askMsg').classList.remove('hidden');
    markOpen(askOpen);
    $('askMask').classList.remove('hidden');
  });
}
/* 纯指令文本：去掉空行和 # 注释后，每一行都以 / 开头。
   这种东西里没有「哪个位置摆什么方块」的数据，转不出结构文件，所以在入口就拒绝，不往程序里读。 */
function looksLikeOnlyCommands(text) {
  const lines = String(text || '').split(/\r?\n/).map((s) => s.trim()).filter((s) => s && s.charAt(0) !== '#');
  if (!lines.length) return false;
  return lines.every((l) => l.charAt(0) === '/');
}
function refuseCmdText() {
  return askMenu('这不是 NBT 文本', [{ key: 'ok', label: '知道了' }],
    '这里只有游戏指令。\n\n' +
    '指令在游戏里敲一下就生效，里面没有「哪个位置摆什么方块」的数据，软件没法把它变成结构文件。\n\n' +
    '要转结构，请用真正的 NBT 文本：{ 开头的物品/方块 NBT，或结构 NBT 文本（带 format_version / block_indices）。');
}

/* Esc 关弹层 / Enter 确认（exe 那边就是这两个键，网页版以前只有鼠标能关） */
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape') {
    if (!$('askMask').classList.contains('hidden')) { e.preventDefault(); aboutAskEnd(null); return; }
    if (!$('modeMenu').classList.contains('hidden')) { $('modeMenu').classList.add('hidden'); return; }
    if (!$('setMask').classList.contains('hidden')) { $('setMask').classList.add('hidden'); return; }
    if (!$('aboutMask').classList.contains('hidden')) { $('aboutMask').classList.add('hidden'); return; }
    return;
  }
  if (e.key === 'Enter' && !$('askMask').classList.contains('hidden') && askKind !== 'menu') {
    const ae = document.activeElement;
    if (ae && ae.id === 'askInput' && !(e.ctrlKey || e.metaKey)) return;  /* 输入框里回车是换行 */
    e.preventDefault();
    $('askOk').click();
  }
});
$('askOk').onclick = (e) => { if (isGhost(e, askOpen)) return; aboutAskEnd(askKind === 'confirm' ? true : $('askInput').value); };
$('askNo').onclick = (e) => { if (isGhost(e, askOpen)) return; aboutAskEnd(askKind === 'text' ? null : false); };
$('askX').onclick = (e) => { if (isGhost(e, askOpen)) return; aboutAskEnd(askKind === 'text' ? null : false); };
/* 改值框只认「确定 / 取消 / 关闭」三个按钮：安卓软键盘弹出的一瞬间页面会重排，
   手指抬起时那一下很容易落到遮罩空白处，原来就被当成“点外面”把框关掉。 */
$('askMask').onclick = (e) => { e.stopPropagation(); };
$('askInput').addEventListener('keydown', (e) => {
  if (e.isComposing || e.keyCode === 229) return;
  if (e.key === 'Enter') { e.preventDefault(); aboutAskEnd($('askInput').value); }
  else if (e.key === 'Escape') { e.preventDefault(); aboutAskEnd(null); }
});

/* ---------- 加 / 删 ---------- */
async function addField(entryIdx, path) {
  let parent;
  try { parent = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  if (!isContainer(parent)) { toast('这一层不能再加东西'); return; }
  let key = null;
  if (parent.t === 'compound') {
    key = await askText('新增字段', '', '新字段的名字，例如 Command / CustomName');
    if (key === null) return;
    key = key.trim();
    if (!key) { toast('名字不能是空的'); return; }
    if (parent.v[key] !== undefined) { toast('已经有 ' + key + ' 了，点它的值直接改'); return; }
  }
  const v = await askText('这一项的值', '0', 'SNBT 写法：1b / 64 / "文字" / [1,2] / {a:1b}');
  if (v === null) return;
  let fresh;
  try { fresh = parseSNBT(v.trim()); }
  catch (e) { toast('不是合法的 SNBT：' + e.message); return; }
  if (parent.t === 'compound') parent.v[key] = fresh;
  else parent.v.push(fresh);
  if (parent.t === 'list') openSet.add(OPEN_KEY(entryIdx, path));
  markGenDirty(); renderTree(); updateGen();
  toast('已添加 ' + (key || '新的一项'));
}

/* ---------- 撤销 / 重做（只管删除，和 exe 一样：删了能整枝找回来） ---------- */
const undoStack = [], redoStack = [];
const UNDO_MAX = 20;
function pushUndo(rec) {
  undoStack.push(rec);
  if (undoStack.length > UNDO_MAX) undoStack.shift();
  redoStack.length = 0;
}
function doUndo() {
  const r = undoStack.pop();
  if (!r) { toast('没有可以撤销的删除了'); return; }
  r.undo();
  redoStack.push(r);
  markGenDirty(); renderTree(); updateGen();
  toast(r.undoMsg || '已撤销上一步删除');
}
function doRedo() {
  const r = redoStack.pop();
  if (!r) { toast('没有可以重做的删除'); return; }
  r.redo();
  undoStack.push(r);
  markGenDirty(); renderTree(); updateGen();
  toast(r.redoMsg || '已重做删除');
}
document.addEventListener('keydown', (e) => {
  if (!(e.ctrlKey || e.metaKey)) return;
  const tag = (document.activeElement && document.activeElement.tagName) || '';
  if (tag === 'INPUT' || tag === 'TEXTAREA') return;   /* 输入框里让浏览器自己撤销 */
  const k = String(e.key || '').toLowerCase();
  if (k === 'z' && !e.shiftKey) { e.preventDefault(); doUndo(); }
  else if (k === 'y' || (k === 'z' && e.shiftKey)) { e.preventDefault(); doRedo(); }
});

async function delField(entryIdx, path) {
  if (!path.length) {
    if (!(await askConfirm('删掉这一条？', '第 ' + (entryIdx + 1) + ' 条（' + state.entries[entryIdx].id + '）'))) return;
    const gone = state.entries[entryIdx];
    pushUndo({
      undoMsg: '已撤销（第 ' + (entryIdx + 1) + ' 条回来了）',
      redoMsg: '已重做删除',
      undo() { state.entries.splice(entryIdx, 0, gone); },
      redo() { state.entries.splice(entryIdx, 1); },
    });
    state.entries.splice(entryIdx, 1);
    entriesShown = Math.max(PAGE_ENTRY, entriesShown);
    markGenDirty(); renderTree(); updateGen();
    toast('已删掉这一条');
    return;
  }
  const last = path[path.length - 1];
  let parent;
  try { parent = tagAtPath(entryIdx, path.slice(0, -1)); } catch (e) { toast(e.message); return; }
  const label = parent.t === 'compound' ? last : '第 ' + last + ' 项';
  let sub = 0;
  try {
    const tt = tagAtPath(entryIdx, path);
    if (tt) sub = tt.t === 'compound' ? Object.keys(tt.v).length : (Array.isArray(tt.v) ? tt.v.length : 0);
  } catch (e) {}
  const dmsg = sub > 0
    ? '它下面还有 ' + sub + ' 项（整枝），会连着一起删掉；删错了能撤销'
    : '删掉后可以直接点「生成结构文件」重新出文件（也能 Ctrl+Z / 撤销 找回）';
  if (!(await askConfirm('删掉 ' + label + '？', dmsg))) return;
  const goneTag = parent.t === 'compound' ? parent.v[last] : parent.v[Number(last)];
  const isList = parent.t !== 'compound';
  pushUndo({
    undoMsg: '已撤销删除（' + label + ' 连同下面的子项回来了）',
    redoMsg: '已重做删除',
    undo() {
      if (isList) parent.v.splice(Number(last), 0, goneTag);
      else parent.v[last] = goneTag;
    },
    redo() {
      if (isList) parent.v.splice(Number(last), 1);
      else delete parent.v[last];
    },
  });
  if (parent.t === 'compound') delete parent.v[last];
  else if (Array.isArray(parent.v)) parent.v.splice(Number(last), 1);
  else { toast('这一层删不了'); return; }
  markGenDirty(); renderTree(); updateGen();
  toast('已删掉 ' + label);
}

/* ---------- 完整 NBT 编辑：改名字 / 改类型 / 复制 / 粘贴 / 上下移 ----------
   和 exe 的 10 项菜单一一对应，手机上用「⋯」弹出操作面板 */
let clipField = null;          /* {label, tag} 深拷贝的剪贴板 */
const SCALAR_TYPES = ['byte', 'short', 'int', 'long', 'float', 'double', 'string'];

function deepCloneTag(t) {
  if (!t || typeof t !== 'object') return t;
  switch (t.t) {
    case 'compound': { const o = {}; for (const k in t.v) o[k] = deepCloneTag(t.v[k]); return { t: 'compound', v: o }; }
    case 'list': return { t: 'list', v: t.v.map(deepCloneTag) };
    case 'byte_array': case 'int_array': case 'long_array': return { t: t.t, v: t.v.slice() };
    default: return { t: t.t, v: t.v };
  }
}
/* 取某一层容器；根那一层用 getter/setter 代理到 entry.nbt，避免改了个副本 */
function containerAt(entryIdx, path) {
  if (!path.length) {
    const e = state.entries[entryIdx];
    if (!e.nbt) e.nbt = {};
    return { t: 'compound', get v() { return e.nbt; }, set v(x) { e.nbt = x; } };
  }
  return tagAtPath(entryIdx, path);
}
function refreshTree() { markGenDirty(); renderTree(); updateGen(); }

async function renameField(entryIdx, path) {
  if (!path.length) { toast('这是这一条的根，根没有名字'); return; }
  const parent = containerAt(entryIdx, path.slice(0, -1));
  if (parent.t !== 'compound') { toast('列表里的项没有名字，只能改值'); return; }
  const old = String(path[path.length - 1]);
  const nn = await askText('改名字', old, '只换键名，值和位置都不动');
  if (nn === null) return;
  const k = nn.trim();
  if (!k) { toast('名字不能是空的'); return; }
  if (k === old) return;
  if (Object.prototype.hasOwnProperty.call(parent.v, k)) { toast('同一层已经有「' + k + '」了'); return; }
  const nd = {};
  for (const kk of Object.keys(parent.v)) { if (kk === old) nd[k] = parent.v[kk]; else nd[k] = parent.v[kk]; }
  parent.v = nd;
  refreshTree();
  toast('已改名为 ' + k);
}

/* 复合 ↔ 列表 互转：内容照原样搬，键序（ord）跟着走，字节才不会乱 */
async function retypeContainerAt(entryIdx, path) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  if (tag.t !== 'compound' && tag.t !== 'list') { toast('这个类型没法互转'); return; }
  const pick = await askMenu('改成什么类型', [
    { key: 'compound', label: '复合（一组带名字的字段）' },
    { key: 'list', label: '列表（一串同类型的项）' },
  ], '现在是 ' + typeNameOf(tag) + '，里面的内容会照原样搬过去');
  if (!pick || pick === tag.t) return;
  let fresh;
  if (pick === 'list') {
    const okeys = (Array.isArray(tag.ord) && tag.ord.length) ? tag.ord : Object.keys(tag.v || {});
    const arr = [];
    for (const k of okeys) { const c = tag.v[k]; if (c && c.t) arr.push(c); }
    if (arr.length && !arr.every((c) => c.t === arr[0].t)) { toast('里面类型不一样，列表要求同一类型，先改一致再转'); return; }
    fresh = { t: 'list', v: arr };
  } else {
    const o = {}; const ord = [];
    (tag.v || []).forEach((c, i) => { if (c && c.t) { o[String(i)] = c; ord.push(String(i)); } });
    fresh = { t: 'compound', v: o, ord };
  }
  try { setPath(entryIdx, path, fresh); } catch (e) { toast('转换失败：' + e.message); return; }
  markGenDirty();
  refreshTree(); updateGen();
  toast('已改成 ' + typeNameOf(fresh));
}

async function retypeField(entryIdx, path) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  if (SCALAR_TYPES.indexOf(tag.t) < 0) { toast('只有单个数字/文字能改类型（列表、复合、数组不行）'); return; }
  const pick = await askMenu('改成什么类型',
    SCALAR_TYPES.map((t) => ({ key: t, label: typeNameOf({ t }) })),
    '现在是 ' + typeNameOf(tag) + '，数值会照原样带过去');
  if (!pick || pick === tag.t) return;
  const num = tag.t === 'string' ? (parseFloat(String(tag.v)) || 0) : (Number(tag.v) || 0);
  let fresh;
  if (pick === 'string') fresh = { t: 'string', v: tag.t === 'string' ? String(tag.v) : String(tag.v) };
  else if (pick === 'float' || pick === 'double') fresh = { t: pick, v: num };
  else fresh = { t: pick, v: Math.trunc(num) };
  setPath(entryIdx, path, fresh);
  refreshTree();
  toast('已改成 ' + typeNameOf(fresh));
}

function copyField(entryIdx, path) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  const raw = path.length ? String(path[path.length - 1]) : (state.entries[entryIdx].id || '根');
  const label = /^\d+$/.test(raw) ? '第' + raw + '项' : raw;
  clipField = { label, tag: deepCloneTag(tag) };
  toast('已复制「' + label + '」，点目标那一层的 ⋯ 粘贴');
}

function pasteField(entryIdx, path) {
  if (!clipField) { toast('剪贴板还是空的，先在某一项上点 ⋯ → 复制'); return; }
  let at;
  try { at = containerAt(entryIdx, path); } catch (e) { toast(e.message); return; }
  const fresh = deepCloneTag(clipField.tag);
  if (at.t === 'compound') {
    let k = clipField.label, n = 2;
    while (Object.prototype.hasOwnProperty.call(at.v, k)) k = clipField.label + '_' + (n++);
    at.v[k] = fresh;
    toast('已粘贴为 ' + k);
  } else if (at.t === 'list') {
    at.v.push(fresh);
    openSet.add(OPEN_KEY(entryIdx, path));
    toast('已粘到列表末尾');
  } else { toast('这一层不能粘贴'); return; }
  refreshTree();
}

function moveField(entryIdx, path, dir) {
  if (!path.length) { toast('这一条是根，不能上下移动'); return; }
  const parent = containerAt(entryIdx, path.slice(0, -1));
  const last = String(path[path.length - 1]);
  if (parent.t === 'compound') {
    const keys = Object.keys(parent.v);
    const i = keys.indexOf(last), j = i + dir;
    if (i < 0) { toast('找不到这一项，刷新后再试'); return; }
    if (j < 0) { toast('已经在最上面了'); return; }
    if (j >= keys.length) { toast('已经在最下面了'); return; }
    const nd = {};
    keys.forEach((kk, idx) => {
      if (idx === i) nd[keys[j]] = parent.v[keys[j]];
      else if (idx === j) nd[keys[i]] = parent.v[keys[i]];
      else nd[kk] = parent.v[kk];
    });
    parent.v = nd;
  } else if (parent.t === 'list') {
    const i = Number(last), j = i + dir;
    if (j < 0) { toast('已经是第一项了'); return; }
    if (j >= parent.v.length) { toast('已经是最后一项了'); return; }
    const tmp = parent.v[i]; parent.v[i] = parent.v[j]; parent.v[j] = tmp;
  } else { toast('这一层不能移动'); return; }
  refreshTree();
  toast(dir < 0 ? '已上移' : '已下移');
}

async function rowMenu(entryIdx, path) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  const isRoot = !path.length;
  const scalar = SCALAR_TYPES.indexOf(tag.t) >= 0;
  const lastSeg = isRoot ? '' : String(path[path.length - 1]);
  let parentType = 'compound';
  if (!isRoot) { try { parentType = containerAt(entryIdx, path.slice(0, -1)).t; } catch (e) { parentType = 'compound'; } }
  const items = [];
  const pv = scalar ? (String(tag.v == null ? '' : tag.v).slice(0, 16) || '空') : '';
  if (scalar) items.push({ key: 'edit', label: '改这个值（' + pv + '）' });
  if (scalar && !isRoot) items.push({ key: 'type', label: '改类型（现在是 ' + (typeNameOf(tag) || '') + '）' });
  if (!isRoot && parentType === 'compound') items.push({ key: 'rename', label: '改名字（' + String(lastSeg).slice(0, 16) + '）' });
  items.push({ key: 'copy', label: '复制这一项（连子项）' });
  if (clipField) items.push({ key: 'paste', label: '粘贴到这一层' });
  if (undoStack.length) items.push({ key: 'undo', label: '↩ 撤销上一次删除' });
  const plainPair = tag.t === 'compound' || tag.t === 'list';
  if (plainPair) items.push({ key: 'ct', label: '改类型（复合 ↔ 列表）' });
  if (isContainer(tag) && tag.t !== 'byte_array' && tag.t !== 'int_array' && tag.t !== 'long_array') {
    items.push({ key: 'add', label: tag.t === 'list' ? '在末尾加一项' : '加一个字段' });
  }
  if (!isRoot) {
    items.push({ key: 'up', label: '上移一位' });
    items.push({ key: 'down', label: '下移一位' });
    items.push({ key: 'del', label: '删掉这一项', danger: true });
  } else {
    items.push({ key: 'delRoot', label: '删掉这一条', danger: true });
  }
  const pick = await askMenu('这一项怎么改', items,
    (isRoot ? '第 ' + (entryIdx + 1) + ' 条 · ' : '') + (typeNameOf(tag) || '') +
    (isRoot ? '' : ' · ' + String(lastSeg).slice(0, 24)));
  if (!pick) return;
  if (pick === 'edit') { editValue(entryIdx, path, null); return; }
  if (pick === 'type') { retypeField(entryIdx, path); return; }
  if (pick === 'ct') { retypeContainerAt(entryIdx, path); return; }
  if (pick === 'rename') { renameField(entryIdx, path); return; }
  if (pick === 'copy') { copyField(entryIdx, path); return; }
  if (pick === 'paste') { pasteField(entryIdx, path); return; }
  if (pick === 'undo') { doUndo(); return; }
  if (pick === 'add') { addField(entryIdx, path); return; }
  if (pick === 'up') { moveField(entryIdx, path, -1); return; }
  if (pick === 'down') { moveField(entryIdx, path, 1); return; }
  if (pick === 'del') { delField(entryIdx, path); return; }
  if (pick === 'delRoot') { delField(entryIdx, []); return; }
}

function applyTreeStyle() {
  const t = treeStyle === 'tree';
  const a = $('tvList'), b = $('tvTree');
  if (a) a.classList.toggle('on', !t);
  if (b) b.classList.toggle('on', t);
  if (state.struct) { renderStruct(); return; }
  renderTree();
}

/* ---------- 点值改值 ---------- */
function tagAtPath(entryIdx, path) {
  const entry = state.entries[entryIdx];
  if (!entry) throw new Error('条目不存在');
  let node = { t: 'compound', v: entry.nbt || {} };
  for (const step of path) {
    if (node.t === 'compound') {
      const nx = node.v[step];
      if (!nx) throw new Error('找不到字段 ' + step);
      node = nx;
    } else if (node.t === 'list') {
      const nx = node.v[step];
      if (!nx) throw new Error('第 ' + step + ' 项不存在');
      node = nx;
    } else {
      throw new Error('这一层不能再往里点');
    }
  }
  return node;
}

function setPath(entryIdx, path, fresh) {
  const entry = state.entries[entryIdx];
  if (path.length === 1) { entry.nbt[path[0]] = fresh; return; }
  const parent = tagAtPath(entryIdx, path.slice(0, -1));
  const last = path[path.length - 1];
  if (parent.t === 'compound') parent.v[last] = fresh;
  else parent.v[Number(last)] = fresh;
}

async function editValue(entryIdx, path, span) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  const isStr = tag.t === 'string';        /* 字符串：框里只放引号里的内容，引号程序自己补 */
  const before = isStr ? String(tag.v == null ? '' : tag.v) : tagToSNBT(tag, 0);
  /* 十多万字的值塞进输入框会让整个页面卡死（安卓更明显），直接在左边文本里改更稳 */
  if (before.length > 100000) {
    toast('这个值太长（' + before.length.toLocaleString() + ' 字符），这么大的值在界面里改会卡');
    return;
  }
  const input = await askText('改这个值', before, isStr
    ? '只改引号里的文字就行，两边的引号会自动补上，不用自己加'
    : 'SNBT 写法：1b / 64 / "名字" / [1,2] / {a:1b}，类型要和原来一致');
  if (input === null) return;
  let fresh;
  if (isStr) {
    if (input === before) { toast('值没有改动'); return; }
    let v = input;
    if (v.length >= 2 && v[0] === '"' && v[v.length - 1] === '"') v = v.slice(1, -1);   /* 自己带了引号就脱一层 */
    fresh = { t: 'string', v };
  } else {
    if (input.trim() === before.trim()) { toast('值没有改动'); return; }
    try { fresh = parseSNBT(input.trim()); }
    catch (e) { toast('不是合法 SNBT：' + e.message); return; }
  }
  /* 原类型是 byte/short/long/float/double，用户只敲了个 7（→ 会被当成 int）时，
     按原类型自动补齐，别为这点事卡住人。类型真不兼容的（比如给个字符串）照样拦。 */
  if (fresh && fresh.t === 'int' && tag.t !== 'int' &&
      ['byte', 'short', 'long', 'float', 'double'].indexOf(tag.t) >= 0) {
    const n = Number(fresh.v);
    if (isFinite(n)) fresh = { t: tag.t, v: n };
  }
  if (!fresh || fresh.t !== tag.t) {
    toast('类型要一致：原来是 ' + (TYPE_NAME[tag.t] || tag.t) + '，你给的是 ' + (fresh && TYPE_NAME[fresh.t] || '?'));
    return;
  }
  try { setPath(entryIdx, path, fresh); } catch (e) { toast('改不动：' + e.message); return; }
  markGenDirty();
  if (span) {
    const v = valueCell(fresh);
    span.className = 'v ' + v.cls;
    span.innerHTML = v.html;
  }
  updateGen();
  toast('已改：' + path.join(' / '));
}

/* 树的点击：值 → 改值；行 → 展开/收起（+ / × 由行内按钮自己处理） */
$('tree').addEventListener('click', (ev) => {
  const val = ev.target.closest('.v[data-p]');
  if (val) {
    const idx = Number(val.getAttribute('data-e'));
    let path = [];
    try { path = JSON.parse(val.getAttribute('data-p')); } catch (e) {}
    editValue(idx, path, val);
  }
});

/* ---------- 解析 ---------- */
function parseNow(silent) {
  const text = $('input').value;
  openSet.clear();          /* 新文本：旧的展开状态和分页都作废 */
  entriesShown = PAGE_ENTRY;
  state.text = text;
  state.loaded = true;
  state.textKind = detectTextKind(text);
  state.cmdOnly = looksLikeOnlyCommands(text);
  syncSelTitle();
  setNeteaseMode(state.textKind === 2);   /* 网易文本走网易版的方块 ID */
  if (!text.trim()) {
    state.entries = []; state.warnings = [];
    renderTree(); updateGen();
    if (!silent) toast('文本是空的');
    return false;
  }
  state.struct = null;
  state.structTag = null;
  try {
    const S = structureTextToStructure(text);
    if (S) {
      state.struct = S;
      /* 结构文本自己的 NBT 原样留着：树里显示/编辑的就是它，生成时直接写回去，
         这样实体、palette 版本、facing 这些一个都不会掉（以前这里会拿 entries 重建，实体全丢） */
      try { state.structTag = S.toNBT(true); } catch (e2) { state.structTag = null; }
      state.entries = [];
      state.warnings = [];
      syncSelTitle();            /* 解析出结构文本了，标题跟着改成「结构 NBT 文本」 */
      renderTree(); updateGen();
      return true;
    }
  } catch (e) {}
  /* 看着像结构文本、但里面没有能还原的方块（palette 缺 name、索引全空等）：说清楚，别当成普通 NBT 预设去猜 */
  if (/"size"\s*:/.test(text) && /"structure"\s*:/.test(text) && /"block_indices"\s*:/.test(text)) {
    state.entries = [];
    state.warnings = ['这段结构文本里没有可还原的方块（检查 size / block_indices / block_palette），也没有实体'];
    renderTree(); updateGen();
    if (!silent) toast('结构文本里没有可还原的方块');
    return false;
  }
  let r;
  try {
    r = parseLines(text, OPTS);
  } catch (err) {
    state.entries = []; state.warnings = ['解析出错：' + err.message];
    renderTree(); updateGen();
    return false;
  }
  state.entries = r.entries || [];
  state.warnings = r.warnings || [];
  renderTree();
  updateGen();
  syncSelTitle();
  return state.entries.length > 0;
}

function updateGen() {
  const box = $('genstat');
  if (state.struct) {
    const S = state.struct, b = S.bounds();
    let sx = b.hi[0] - b.lo[0] + 1, sy = b.hi[1] - b.lo[1] + 1, sz = b.hi[2] - b.lo[2] + 1;
    if (S.fixedSize) { [sx, sy, sz] = S.fixedSize; }
    box.innerHTML = '结构文本 · <b>' + S.blocks.size + '</b> 方块 · 尺寸 <b>' + sx + '×' + sy + '×' + sz + '</b>';
    return;
  }
  if (!state.entries.length) { box.textContent = state.loaded ? '没有可生成的条目' : '还未选择文本'; return; }
  if (!state._genDirty && state._genHtml && state._genFor === state.entries) { box.innerHTML = state._genHtml; return; }
  let size = '';
  try {
    const st = buildStructure(state.entries, OPTS);
    const b = st.bounds();
    let sx = b.hi[0] - b.lo[0] + 1, sz = b.hi[2] - b.lo[2] + 1;
    let sy = b.hi[1] - b.lo[1] + 1;
    if (st.fixedSize) { [sx, sy, sz] = st.fixedSize; }
    size = ' · 尺寸 <b>' + sx + '×' + sy + '×' + sz + '</b>';
    if (sx > 64 || sy > 256 || sz > 64) size += '（偏大，结构方块会截断）';
  } catch (e) {}
  state._genFor = state.entries;
  state._genDirty = false;
  state._genHtml = '已解析 <b>' + state.entries.length + '</b> 个条目（点值改值，' + ACT_WORD + '加/删）' + size;
  box.innerHTML = state._genHtml;
}
function markGenDirty() { state._genDirty = true; }

/* 轻量动画：切模式淡入、生成成功闪一下 */
function softIn(el) {
  if (!el) return;
  el.classList.remove('softin');
  void el.offsetWidth;
  el.classList.add('softin');
}
function flashBtn(el) {
  if (!el) return;
  el.classList.remove('flash');
  void el.offsetWidth;
  el.classList.add('flash');
  setTimeout(() => el.classList.remove('flash'), 700);
}

/* ---------- 保存 ---------- */
function saveBytes(name, bytes) {
  if (window.AndroidBridge && typeof window.AndroidBridge.saveFile === 'function') {
    try { window.AndroidBridge.saveFile(name, toBase64(bytes)); return true; }
    catch (e) { toast('保存失败：' + e.message); return false; }
  }
  const blob = new Blob([bytes], { type: 'application/octet-stream' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url; a.download = name;
  document.body.appendChild(a);
  a.click();
  setTimeout(() => { URL.revokeObjectURL(url); a.remove(); }, 5000);
  return true;
}

function safeName(v, max) {
  let n = String(v == null ? '' : v)
    .replace(/§[0-9a-fk-or]/gi, '')          /* 去掉 § 颜色代码 */
    .replace(/\.mcstructure$/i, '')
    .replace(/[\\/:*?"<>|\r\n\t]/g, '_')      /* 系统不允许的字符 */
    .replace(/[\u0000-\u001f]/g, '')
    .trim()
    .replace(/^[. ]+|[. ]+$/g, '');
  return n.slice(0, max || 32);
}

function cleanName() {
  return safeName($('name').value, 32);
}

/* 去掉名字里的广告词：大神 / 114514 / 代刷 / 点MOD … */
const JUNK_WORDS = ['大神','代刷','点MOD','点mod','点 MOD','MOD版','mod版','外挂','免费',
  '无敌','加强版','极限版','整版','测试版','测试','最新版','定制','专属','刷物品','刷物',
  '作弊','破解','内部版','内部'];

function cleanBoxName(v) {
  let n = String(v || '').replace(/§[0-9a-fk-or]/gi, '').replace(/§/g, '');
  JUNK_WORDS.forEach((w) => { n = n.split(w).join(''); });
  n = n.replace(/\d{4,}/g, '');
  n = n.replace(/[\\/:*?"<>|\r\n\t]/g, '_').replace(/^[\s_\-.]+|[\s_\-.]+$/g, '');
  return n.slice(0, 40);
}

/* 从文本内部读盒子名字：优先 CustomName，其次 Name，再清洗广告词 */
function detectName(text) {
  if (!text) return '';
  const pick = (key) => {
    const i = text.indexOf(key);
    if (i < 0) return '';
    const c = text.indexOf(':', i);
    if (c < 0 || c - i > 24) return '';
    let j = c + 1;
    while (j < text.length && (text[j] === ' ' || text[j] === '\t')) j++;
    const q = text[j] === '"' || text[j] === "'" ? text[j] : '"';
    if (text[j] === q) j++;
    let out = '';
    while (j < text.length && text[j] !== q && text[j] !== '\n' && text[j] !== '"') { out += text[j++]; }
    return out;
  };
  let raw = pick('CustomName');
  if (!raw) raw = pick('displayName');
  if (!raw) {
    const m = /"Name"\s*:\s*"([^"]{1,64})"/.exec(text);
    if (m) raw = m[1];
  }
  if (!raw) return '';
  const v = cleanBoxName(raw);
  return v && v.toLowerCase() !== 'minecraft' ? v : '';
}

/* NBT 编辑器：把改完的模型写回 .txt */
function saveText() {
  if (!state.entries.length && !parseNow(true)) {
    toast(($('input').value || '').trim() ? '这段文本里没解析出条目，改不了' : '先选择一个 TXT 文本');
    return;
  }
  if (settings.autoName) {
    const dn = detectName(state.text || $('input').value);
    if (dn) $('name').value = dn;
  }
  const name = cleanName() || 'NBT文本';
  $('name').value = name;
  let text;
  try { text = entriesToText(state.entries); }
  catch (e) { toast('导出失败：' + e.message); return; }
  const bytes = new TextEncoder().encode(text);
  saveBytes(name + '.txt', bytes);
  $('genstat').innerHTML = '已保存 <b>' + name + '.txt</b> · ' + state.entries.length +
    ' 条 · ' + (bytes.length / 1024).toFixed(1) + ' KB';
  toast('已保存 NBT 文本');
}


/* ---------- 导出 .mcpack 模组（基岩版数据包，1.16 到最新都能吃） ---------- */
function uuid4() {
  if (window.crypto && typeof crypto.randomUUID === 'function') {
    try { return crypto.randomUUID(); } catch (e) {}
  }
  const h = () => Math.floor(Math.random() * 16);
  return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, (c) => {
    const r = h();
    return (c === 'x' ? r : ((r & 3) | 8)).toString(16);
  });
}
function packManifest(title) {
  return JSON.stringify({
    format_version: 2,
    header: {
      name: 'NBT文本互转结构文件 · ' + title,
      description: '用 /structure load 结构名 ~ ~ ~ 加载；由 NBT文本互转结构文件 生成',
      uuid: uuid4(),
      version: [1, 0, 0],
      min_engine_version: [1, 16, 0],
    },
    modules: [{ type: 'data', uuid: uuid4(), version: [1, 0, 0] }],
  }, null, 2);
}
function buildPackBytes(title, items) {
  const files = [{ name: 'manifest.json', data: new TextEncoder().encode(packManifest(title)) }];
  for (const it of items) files.push({ name: 'structures/' + it.name + '.mcstructure', data: it.bytes });
  return makeZip(files);
}

function exportPack() {
  if (!state.entries.length) {
    if (!parseNow(true)) {
      toast(($('input').value || '').trim() ? '这段文本里没解析出条目' : '先选择一个 TXT 文本');
      return;
    }
  }
  if (settings.autoName) {
    const dn = detectName(state.text || $('input').value);
    if (dn) $('name').value = dn;
  }
  const name = cleanName() || '结构';
  $('name').value = name;
  let bytes, pack;
  try {
    bytes = writeNBT(buildStructure(state.entries, OPTS).toNBT(true), '');
    pack = buildPackBytes(name, [{ name: name, bytes: bytes }]);
  } catch (e) { toast('打包失败：' + e.message); return; }
  saveBytes(name + '.mcpack', pack);
  $('genstat').innerHTML = '已导出模组 <b>' + escapeHtml(name) + '.mcpack</b> · ' +
    (pack.length / 1024).toFixed(1) + ' KB<br>进游戏启用后输入 <code>/structure load ' + escapeHtml(name) + ' ~ ~ ~</code>';
  toast('已导出 ' + name + '.mcpack');
}

/* 多个 TXT 合成一个模组 */
function pickPackFiles() {
  const inp = document.createElement('input');
  inp.type = 'file';
  inp.accept = '.txt,.json,.log,.mcfunction,text/plain';
  inp.multiple = true;
  inp.onchange = async () => {
    const fs = Array.from(inp.files || []);
    if (!fs.length) return;
    const items = [];
    for (const f of fs) {
      let text = '';
      try { text = await f.text(); } catch (e) { continue; }
      let entries;
      try { entries = parseLines(text, OPTS).entries || []; } catch (e) { entries = []; }
      if (!entries.length) continue;
      let nm = safeName(f.name.replace(/\.[^.]+$/, ''), 40);
      if (settings.autoName) { const dn = detectName(text); if (dn) nm = dn; }
      nm = nm || 'box';
      /* 同名文件（例如不同目录里都叫 a.txt）不能互相覆盖：依次加 _2 _3 */
      if (items.some((it) => it.name === nm)) {
        let k = 2; while (items.some((it) => it.name === nm + '_' + k)) k++;
        nm = nm + '_' + k;
      }
      let bytes;
      try { bytes = writeNBT(buildStructure(entries, OPTS).toNBT(true), ''); } catch (e) { continue; }
      items.push({ name: nm, bytes: bytes });
      $('genstat').textContent = '正在打包… ' + items.length + ' 个结构';
    }
    if (!items.length) { toast('这些文本都没解析出条目'); return; }
    let pack;
    try { pack = buildPackBytes('结构包', items); } catch (e) { toast('打包失败：' + e.message); return; }
    saveBytes('结构包.mcpack', pack);
    $('genstat').innerHTML = '已导出 <b>结构包.mcpack</b> · ' + items.length + ' 个结构 · ' +
      (pack.length / 1024).toFixed(1) + ' KB<br>结构名：' + items.map((i) => escapeHtml(i.name)).join('、');
    toast('已导出结构包.mcpack（' + items.length + ' 个）');
  };
  inp.click();
}

function generate() {
  if (appMode === 'struct') { exportSnbt(); return; }
  if (appMode === 'edit') { saveText(); return; }
  if (!state.entries.length && !state.struct) {
    if (!parseNow(true)) {
      const w = (state.warnings && state.warnings[0]) || '';
      if (!($('input').value || '').trim()) toast('先选择一个 TXT 文本');
      else if (w) toast(String(w).slice(0, 120));
      else toast('这不是 NBT 文本：没有可生成的内容。请粘 NBT 预设（{...}）或结构 NBT 文本；游戏指令请直接在游戏里执行');
      return;
    }
  }
  if (settings.autoName) {
    const dn = detectName(state.text || $('input').value);
    if (dn) $('name').value = dn;
  }
  const name = cleanName();
  if (!name) { toast('先填个文件名，再生成'); $('name').focus(); return; }
  $('name').value = name;
  let bytes;
  try {
    if (state.structTag) {                 /* 结构文本：原样写回（含实体），不做二次重建 */
      bytes = writeNBT(state.structTag, '');
      saveBytes(name + '.mcstructure', bytes);
      flashBtn($('generate'));
      const kb0 = (bytes.length / 1024).toFixed(1);
      $('genstat').innerHTML = '已生成 <b>' + name + '.mcstructure</b> · ' + kb0 + ' KB';
      toast('已生成 ' + name + '.mcstructure');
      return;
    }
    const st = state.struct || buildStructure(state.entries, OPTS);
    if (!st.blocks.size && !st.entities.length) { toast('这段结构文本里没有可还原的方块（检查 size / block_indices / block_palette）'); return; }
    bytes = writeNBT(st.toNBT(true), '');
  } catch (e) { toast('生成失败：' + e.message); return; }
  saveBytes(name + '.mcstructure', bytes);
  flashBtn($('generate'));
  const kb = (bytes.length / 1024).toFixed(1);
  $('genstat').innerHTML = '已生成 <b>' + name + '.mcstructure</b> · ' + kb + ' KB';
  toast('已生成 ' + name + '.mcstructure');
}

/* ---------- 批量生成：每条一个 .mcstructure，打成一个 zip ---------- */
/* ================= 大文件：先数条数，超 10 万直接拒绝 ================= */
const BIG_LIMIT = 4 * 1024 * 1024;      /* 超过 4 MB 先扫一遍数条数 */
const BIG_BLK = 8 * 1024 * 1024;        /* 每次读 8 MB */
const BIG_CHUNK = 50000;                /* 每卷条数（手机上更省内存） */
let bigFile = null;                     /* {file,size,open,firstStart,listClose,cuts,count} */
let bigBusy = false;

function readSlice(file, start, len) {
  return new Promise((res, rej) => {
    const fr = new FileReader();
    fr.onload = () => res(new Uint8Array(fr.result || new ArrayBuffer(0)));
    fr.onerror = () => rej(new Error('读取失败'));
    fr.readAsArrayBuffer(file.slice(start, start + len));
  });
}
const tdStrict = new TextDecoder('utf-8');

/* 找列表起点：Occupants:[ / Items:[ */
async function findListOpen(file) {
  const keys = ['Occupants:[', 'Items:['];
  const keysB = keys.map((k) => new TextEncoder().encode(k));
  const limit = Math.min(file.size, 64 * 1024 * 1024);
  for (let off = 0; off < limit; off += BIG_BLK) {
    const b = await readSlice(file, off, Math.min(BIG_BLK + 64, file.size - off));
    for (const kb of keysB) {
      const p = indexOfBytes(b, kb);
      if (p >= 0) return off + p + kb.length;
    }
  }
  return -1;
}
function indexOfBytes(hay, needle) {
  const n = needle.length, last = hay.length - n;
  const c0 = needle[0];
  outer:
  for (let i = 0; i <= last; i++) {
    if (hay[i] !== c0) continue;
    for (let j = 1; j < n; j++) if (hay[i + j] !== needle[j]) continue outer;
    return i;
  }
  return -1;
}

/* 逐字节扫描（UTF-8 多字节字节都 >= 0x80，不会和结构符号冲突，所以按字节扫是安全的） */
async function scanBigFile(file, onProg) {
  const open = await findListOpen(file);
  if (open < 0) throw new Error('没有找到可拆分的列表（Occupants / Items）');
  let pos = open, depth = 0, quote = 0, esc = 0, started = 0;
  let count = 0, volStart = -1, firstStart = -1, listClose = -1;
  const cuts = [];
  while (pos < file.size) {
    const b = await readSlice(file, pos, Math.min(BIG_BLK, file.size - pos));
    if (!b.length) break;
    for (let i = 0; i < b.length; i++) {
      const ch = b[i];
      if (quote) {
        if (esc) { esc = 0; continue; }
        if (ch === 92) { esc = 1; continue; }
        if (ch === quote) quote = 0;
        continue;
      }
      if (ch === 34 || ch === 39) { quote = ch; started = 1; if (depth === 0 && firstStart < 0) firstStart = pos + i; continue; }
      if (ch === 32 || ch === 9 || ch === 13 || ch === 10) continue;
      if (depth === 0) {
        if (ch === 93) {
          listClose = pos + i;
          if (count > 0 && volStart >= 0) { cuts.push(volStart, pos + i); volStart = -1; }
          break;
        }
        if (ch === 44) {
          if (count > 0 && (count % BIG_CHUNK) === 0 && volStart >= 0) { cuts.push(volStart, pos + i); volStart = -1; }
          started = 0;
          continue;
        }
        if (ch === 123 || ch === 91) {
          if (!started) { started = 1; count++; if (volStart < 0) volStart = pos + i; }
          if (firstStart < 0) firstStart = pos + i;
          depth++;
          continue;
        }
        continue;
      }
      if (ch === 123 || ch === 91) depth++;
      else if (ch === 125 || ch === 93) depth--;
    }
    pos += b.length;
    if (onProg) onProg(Math.min(1, pos / file.size));
    if (listClose >= 0) break;
  }
  if (listClose < 0) throw new Error('列表没有闭合（文本可能被截断）');
  if (firstStart < 0) throw new Error('列表是空的');
  return { open, firstStart, listClose, cuts, count };
}

/* ---------------- 大文件扫描用的工具 ---------------- */
function rle16(b, o) { return b[o] | (b[o + 1] << 8); }
function rle32(b, o) { return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0; }
function wle32(b, o, v) { b[o] = v & 255; b[o + 1] = (v >>> 8) & 255; b[o + 2] = (v >>> 16) & 255; b[o + 3] = (v >>> 24) & 255; }

function skipPayload(b, p, end, type) {
  switch (type) {
    case 1: return p + 1;
    case 2: return p + 2;
    case 3: case 5: return p + 4;
    case 4: case 6: return p + 8;
    case 8: { const n = rle16(b, p); return p + 2 + n; }
    case 7: case 11: case 12: {
      const n = rle32(b, p);
      const mul = type === 7 ? 1 : (type === 11 ? 4 : 8);
      return p + 4 + n * mul;
    }
    case 9: {
      const et = b[p]; const n = rle32(b, p + 1);
      let q = p + 5;
      for (let i = 0; i < n; i++) { const r = skipPayload(b, q, end, et); if (r <= q) throw new Error('NBT 结构异常'); q = r; }
      return q;
    }
    case 10: {
      let q = p;
      for (;;) {
        const t = b[q]; q++;
        if (t === 0) return q;
        const nl = rle16(b, q); q += 2 + nl;
        q = skipPayload(b, q, end, t);
      }
    }
    default: throw new Error('NBT 类型异常 ' + type);
  }
}

/* 找名为 name 的列表，返回 {countPos, payStart, payEnd, count}，取跨度最大的那个候选 */
function findListPayload(b, name) {
  const nb = new TextEncoder().encode(name);
  let best = null;
  for (let i = 0; i + 9 + nb.length <= b.length; i++) {
    if (b[i] !== 9) continue;
    if (rle16(b, i + 1) !== nb.length) continue;
    let same = true;
    for (let k = 0; k < nb.length; k++) if (b[i + 3 + k] !== nb[k]) { same = false; break; }
    if (!same) continue;
    const cpos = i + 3 + nb.length;
    if (b[cpos] !== 10) continue;
    const cnt = rle32(b, cpos + 1);
    if (!cnt) continue;
    let end;
    try { end = skipPayload(b, cpos, b.length, 9); } catch (e) { continue; }
    const span = end - (cpos + 5);
    if (!best || span > best.span) best = { countPos: cpos + 1, payStart: cpos + 5, payEnd: end, count: cnt, span };
  }
  return best;
}

function sameBytes(a, aOff, b, bOff, len) {
  if (len === 0) return true;
  for (let i = 0; i < len; i++) if (a[aOff + i] !== b[bOff + i]) return false;
  return true;
}

const MAX_ENTRIES = 100000;             /* 上限：10 万条 */
const MAX_BYTES = 64 * 1024 * 1024;     /* 兜底：文件别超过 64 MB */

async function startBig(f) {
  bigFile = null;
  state.entries = []; state.struct = null; state.structTag = null; state.warnings = []; state.loaded = false;
  $('input').value = '';
  $('counter').textContent = '';
  renderTree(); updateGen();
  $('fileline').innerHTML = '<span class="ok">✔</span> <b>' + escapeHtml(f.name) + '</b> <span>' +
    (f.size / 1048576).toFixed(0) + ' MB</span>';
  const show = (t) => { $('genstat').innerHTML = t; };
  show('正在检查条数 …');
  bigBusy = true;
  try {
    /* 结构文本（format_version / size / block_indices）整份就是一条，
       不能拿“数物品条目”的逻辑去扫它（会报“没有找到可拆分的列表”） */
    const head = decodeText(await readSlice(f, 0, Math.min(262144, f.size)));
    if (/"format_version"\s*:/.test(head) && /"size"\s*:/.test(head)) {
      bigBusy = false;
      if (f.size > MAX_BYTES) {
        show('这个结构文本有 <b>' + (f.size / 1048576).toFixed(0) + ' MB</b>，超过 64 MB 上限，不支持。');
        toast('超过上限，不支持');
        return;
      }
      toast('这是结构文本，整份读入');
      loadPlain(f);
      return;
    }
    const info = await scanBigFile(f, (p) => {
      show('正在检查条数 … <b>' + Math.round(p * 100) + '%</b>（' + (f.size / 1048576).toFixed(0) + ' MB）');
    });
    bigBusy = false;
    if (info.count > MAX_ENTRIES || f.size > MAX_BYTES) {
      const why = info.count > MAX_ENTRIES
        ? ('这个文本里有 <b>' + info.count + '</b> 条 NBT，超过 10 万上限，不支持。<br>' +
           '实测 4 万条以内能正常进游戏；超过 10 万，游戏里基本刷不出来，转换也可能失败。<br>' +
           '2000 万条那种：明确不支持。要用就把文本拆成 10 万条以内再导入。')
        : ('这个文件有 <b>' + (f.size / 1048576).toFixed(0) + ' MB</b>，太大了，不支持。<br>只处理 10 万条以内的 NBT 文本。');
      show(why);
      toast('超过上限，不支持');
      return;
    }
    toast('共 ' + info.count + ' 条，10 万以内，直接生成 1 个文件');
    loadPlain(f);
  } catch (e) {
    bigBusy = false;
    show('这个文件读不了：' + escapeHtml(e.message));
    toast('读不了：' + e.message);
  }
}

/* 6 万条以内（含几 MB 的文件）：整份读进来，走普通生成 */
function loadPlain(f) {
  bigFile = null;
  if (appMode === 'text') $('generate').textContent = '生成结构文件';
  const fr = new FileReader();
  fr.onload = () => {
    if (/\.mcstructure$/i.test(f.name || '')) {
      $('input').value = '';
      $('fileline').innerHTML = '<span>还没选文件</span>';
      state.loaded = false; state.entries = []; state.warnings = []; state.struct = null; state.structTag = null; state.textKind = 0;
      renderTree(); updateGen();
      toast('这是结构文件，不是 NBT 文本');
      askMenu('这是结构文件', [{ key: 'ok', label: '知道了' }],
        '「' + f.name + '」是 .mcstructure 结构文件，不是 NBT 文本。\n\n要把它变成文本，请切到「结构文件 → NBT 文本」，用「打开结构文件」或直接拖进来。');
      return;
    }
    const txt = decodeText(new Uint8Array(fr.result || new ArrayBuffer(0)));
    if (looksLikeOnlyCommands(txt)) {
      /* 纯指令：读都不读进去，直接弹窗拒绝 */
      $('input').value = '';
      $('fileline').innerHTML = '<span>还没选文件</span>';
      state.loaded = false; state.entries = []; state.warnings = []; state.struct = null; state.structTag = null; state.textKind = 0;
      renderTree(); updateGen();
      toast('这是游戏指令，不是 NBT 文本，没有载入');
      refuseCmdText();
      return;
    }
    $('input').value = txt;
    const base = safeName(f.name.replace(/\.[^.]+$/, ''), 28);
    state.baseName = base || '';
    if (base) $('name').value = base;
    if (settings.autoName) {
      const dn = detectName($('input').value);
      if (dn) { $('name').value = dn; toast('已按文本里的名字命名：' + dn); }
    }
    $('fileline').innerHTML = '<span class="ok">✔</span> <b>' + escapeHtml(f.name) + '</b>';
    /* 大文本解析要几秒，先让「正在解析」画出来，再干活，别让人以为死机了 */
    const heavy = $('input').value.length > 200000;
    if (heavy) {
      $('tree').innerHTML = '<div class="empty">正在解析 ' + $('input').value.length.toLocaleString() + ' 个字符…</div>';
      $('genstat').textContent = '正在解析…';
    }
    const run = () => {
      parseNow(true);
      const n = state.entries.length;
      toast(n ? '识别到 ' + n + ' 条 NBT' : '没认出 NBT，看一下文本格式');
    };
    if (heavy) setTimeout(run, 30); else run();
  };
  fr.readAsArrayBuffer(f);
}

/* ---------- 设置 ---------- */
const settings = { autoName: false, expandAll: false };
try {
  const raw = localStorage.getItem('nbt_settings');
  if (raw) Object.assign(settings, JSON.parse(raw));
} catch (e) {}

function saveSettings() {
  try { localStorage.setItem('nbt_settings', JSON.stringify(settings)); } catch (e) {}
}

/* 树太长时给个「回到顶部」，滑下来才出现 */
function treeScrollBox() {
  const t = $('tree');
  if (t && t.scrollHeight > t.clientHeight + 40) return t;
  return null;
}
function updateToTop() {
  const b = $('toTop'), t = $('tree');
  if (!b || !t) return;
  const box = treeScrollBox();
  const scrolled = box ? box.scrollTop : (window.scrollY - (t.getBoundingClientRect().top + window.scrollY - 120));
  b.classList.toggle('hidden', scrolled < 400);
}
$('toTop').onclick = () => {
  const t = $('tree');
  const box = treeScrollBox();
  if (box) box.scrollTo({ top: 0, behavior: 'smooth' });
  else window.scrollTo({ top: Math.max(0, window.scrollY + t.getBoundingClientRect().top - 90), behavior: 'smooth' });
  toast('已回到 NBT 树顶部');
};
document.addEventListener('scroll', () => requestAnimationFrame(updateToTop), true);
window.addEventListener('resize', updateToTop);

/* 首屏卡片入场只播一次：动画走完就把总开关关掉，之后切功能不再重播，避免闪 */
setTimeout(() => document.documentElement.classList.add('settled'), 700);

/* 一进来先把「全部展开」按钮的字对上存档里的开关 */
try {
  const eb = $('expandAllBtn');
  if (eb) eb.textContent = settings.expandAll ? '收起全部' : '全部展开';
} catch (e) {}

$('openSet').onclick = () => { markOpen(setOpen);
  $('setAutoName').checked = !!settings.autoName;
  $('setExpandAll').checked = !!settings.expandAll;
  $('setMask').classList.remove('hidden');
};
$('closeSet').onclick = () => $('setMask').classList.add('hidden');
$('setMask').onclick = (e) => { if (e.target === $('setMask') && !isGhost(e, setOpen)) $('setMask').classList.add('hidden'); };
function setExpandAllUI(on) {
  settings.expandAll = !!on;
  saveSettings();
  const sw = $('setExpandAll');
  if (sw) sw.checked = settings.expandAll;
  const b = $('expandAllBtn');
  if (b) b.textContent = settings.expandAll ? '收起全部' : '全部展开';
  if (state.entries.length || state.struct) { entriesShown = PAGE_ENTRY; renderTree(); }
}
$('setExpandAll').onchange = (e) => {
  setExpandAllUI(e.target.checked);
  toast(settings.expandAll ? '已全部展开：滑到哪铺到哪，不会卡' : '已收起来');
};
$('expandAllBtn').onclick = () => {
  setExpandAllUI(!settings.expandAll);
  toast(settings.expandAll ? '已全部展开：滑到哪铺到哪，不会卡' : '已收起来');
};
$('setAutoName').onchange = (e) => {
  settings.autoName = e.target.checked;
  saveSettings();
  if (settings.autoName) {
    const src = state.text || $('input').value;
    if (!src || !src.trim()) { $('name').value = ''; toast('还没有文本，名字框先留空'); return; }
    const dn = detectName(src);
    if (dn) { $('name').value = dn; toast('已按文本里的名字命名：' + dn); }
    else toast('文本里没找到名字');
  } else {
    $('name').value = state.baseName || '';
    toast(state.baseName ? '已还原成 TXT 文件名' : '已关掉自动识别');
  }
};


$('openAbout').onclick = () => { markOpen(abOpen); $('aboutMask').classList.remove('hidden'); };
$('closeAbout').onclick = () => $('aboutMask').classList.add('hidden');
$('aboutMask').onclick = (e) => { if (e.target === $('aboutMask') && !isGhost(e, abOpen)) $('aboutMask').classList.add('hidden'); };
['gitLink', 'gitLinkGh'].forEach((id) => {
  const el = $(id);
  if (!el) return;
  el.onclick = (e) => {
    if (window.AndroidBridge && window.AndroidBridge.openUrl) {
      e.preventDefault();
      window.AndroidBridge.openUrl(el.href);
    }
  };
});

/* ---------- 事件 ---------- */
$('pick').onclick = () => $('file').click();
$('file').onchange = (ev) => {
  const list = ev.target.files ? Array.prototype.slice.call(ev.target.files) : [];
  ev.target.value = '';
  if (!list.length) return;
  const f = list[0];
  if (f.size > BIG_LIMIT) { startBig(f); return; }
  loadPlain(f);
};
$('fileBatch').onchange = (ev) => {
  const list = ev.target.files ? Array.prototype.slice.call(ev.target.files) : [];
  ev.target.value = '';
  if (list.length) collectBatch(list);      /* 批量：一个文本一个结构 */
};

/* ---------- 批量文本：多选 → 勾选 → 批量生成到自选文件夹 ---------- */
const BATCH_MAX = 100000;
let batchItems = [];   /* {name, entries, count, ok, checked} */

function readText(file) {
  return new Promise((res, rej) => {
    const fr = new FileReader();
    fr.onload = () => res(String(fr.result || ''));
    fr.onerror = () => rej(fr.error || new Error('读取失败'));
    fr.readAsText(file, 'utf-8');
  });
}

async function collectBatch(files) {
  batchItems = [];
  $('batchStat').textContent = '正在读取 ' + files.length + ' 个文本…';
  for (const f of files) {
    let text = '';
    try { text = await readText(f); } catch (e) {}
    let entries = [];
    try { entries = parseLines(text, OPTS).entries || []; } catch (e) {}
    const cmdOnly = looksLikeOnlyCommands(text);
    const ok = !cmdOnly && entries.length > 0 && entries.length <= BATCH_MAX && f.size <= BIG_LIMIT * 16;
    batchItems.push({ name: f.name, text, entries, count: entries.length, ok, checked: ok, cmdOnly });
  }
  renderBatch();
}

function renderBatch() {
  if (!batchItems.length) { $('cardBatch').classList.add('hidden'); return; }
  $('cardBatch').classList.remove('hidden');
  const okN = batchItems.filter((b) => b.ok).length;
  $('batchInfo').textContent = okN + ' / ' + batchItems.length + ' 个可生成';
  const wrap = $('batchList');
  wrap.innerHTML = '';
  batchItems.forEach((b, i) => {
    const row = document.createElement('label');
    row.style.cssText = 'display:flex;align-items:center;gap:10px;padding:8px 10px;border-bottom:1px solid rgba(255,255,255,.06);cursor:pointer';
    const cb = document.createElement('input');
    cb.type = 'checkbox';
    cb.checked = b.checked;
    cb.disabled = !b.ok;
    cb.style.cssText = 'width:18px;height:18px;flex:0 0 auto';
    cb.onchange = () => { b.checked = cb.checked; refreshBatchStat(); };
    const nm = document.createElement('span');
    nm.textContent = b.name;
    nm.style.cssText = 'flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap';
    const st = document.createElement('span');
    st.textContent = b.ok ? b.count + ' 条' : (b.count > BATCH_MAX ? b.count + ' 条（超过 10 万，不支持）' : '没有可转换的条目');
    st.style.cssText = 'flex:0 0 auto;font-size:12px;opacity:.65';
    row.appendChild(cb); row.appendChild(nm); row.appendChild(st);
    wrap.appendChild(row);
  });
  refreshBatchStat();
}

function refreshBatchStat() {
  const n = batchItems.filter((b) => b.ok && b.checked).length;
  $('batchStat').textContent = '已勾选 ' + n + ' 个文本，点上面按钮选保存文件夹';
}

$('batchClear').onclick = () => { batchItems = []; renderBatch(); };

/* 选一个输出目录：安卓走 SAF，电脑浏览器走目录选择 API */
async function pickOutDir() {
  if (window.AndroidBridge && typeof window.AndroidBridge.pickFolder === 'function') {
    if (!window.AndroidBridge.hasFolder || !window.AndroidBridge.hasFolder()) {
      window.AndroidBridge.pickFolder();
      await new Promise((r) => { window.__onFolderPicked = () => r(true); setTimeout(r, 120000); });
    }
    return { kind: 'android' };
  }
  if (window.showDirectoryPicker) {
    try { return { kind: 'fs', dir: await window.showDirectoryPicker({ mode: 'readwrite' }) }; }
    catch (e) { return null; }
  }
  return { kind: 'download' };
}

async function writeTo(dir, name, bytes) {
  if (dir.kind === 'android') return window.AndroidBridge.saveToFolder(name, toBase64(bytes));
  if (dir.kind === 'fs') {
    const fh = await dir.dir.getFileHandle(name, { create: true });
    const w = await fh.createWritable();
    await w.write(bytes); await w.close();
    return true;
  }
  const blob = new Blob([bytes], { type: 'application/octet-stream' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url; a.download = name;
  document.body.appendChild(a); a.click();
  setTimeout(() => { URL.revokeObjectURL(url); a.remove(); }, 5000);
  return true;
}

$('batchGo').onclick = async () => {
  const todo = batchItems.filter((b) => b.ok && b.checked);
  if (!todo.length) { toast('先勾选要生成的文本'); return; }
  const dir = await pickOutDir();
  if (!dir) { toast('没有选择保存文件夹'); return; }
  let ok = 0, i = 0;
  for (const b of todo) {
    i++;
    $('batchStat').textContent = '正在生成… ' + i + ' / ' + todo.length;
    await new Promise((r) => setTimeout(r, 0));
    try {
      const bytes = writeNBT(buildStructure(b.entries, OPTS).toNBT(true), '');
      let nm = safeName(b.name.replace(/\.[^.]+$/, ''), 40);
      if (settings.autoName) { const dn = detectName(b.text); if (dn) nm = dn; }
      nm = nm || 'box';
      if (await writeTo(dir, nm + '.mcstructure', bytes)) ok++;
    } catch (e) {}
  }
  $('batchStat').textContent = '批量完成：' + ok + ' / ' + todo.length + ' 个已保存' + (dir.kind === 'android' ? '到所选文件夹' : '');
  toast('批量生成完成 ' + ok + ' 个');
};
$('pasteBtn').onclick = () => {
  pasteOpen = !pasteOpen;
  syncPaste();
  if (!$('pasteWrap').classList.contains('hidden')) $('input').focus();
};
let parseTimer = 0;
function scheduleParse() {
  clearTimeout(parseTimer);
  parseTimer = setTimeout(() => { parseTimer = 0; parseNow(true); }, 220);
}
/* 直接 Ctrl+V 进文本框也拦：纯指令不让粘 */
$('input').addEventListener('paste', (e) => {
  let t = '';
  try { t = (e.clipboardData || window.clipboardData).getData('text') || ''; } catch (err) {}
  if (looksLikeOnlyCommands(t)) {
    e.preventDefault();
    toast('这是游戏指令，不是 NBT 文本，没有粘贴');
    refuseCmdText();
  }
});

$('input').addEventListener('input', () => {
  $('counter').textContent = $('input').value.length + ' 字符';
  $('fileline').innerHTML = '<span>（来自粘贴的文本）</span>';
  scheduleParse();
});
$('demo').onclick = () => {
  $('input').value = DEMO;
  $('input').dispatchEvent(new Event('input'));
};
$('clear').onclick = () => {
  $('input').value = '';
  $('name').value = '';          /* 清空时名字一起清掉，别留上一次的 */
  state.baseName = '';
  state.text = '';
  $('fileline').innerHTML = '<span>还没选文件</span>';
  state.loaded = false; state.entries = []; state.warnings = []; state.struct = null; state.structTag = null; state.textKind = 0;
  bigFile = null;
  structFile = null;                    /* 结构模式也真清掉，不然还能导出上一次的结构 */
  $('counter').textContent = '';
  applyMode();                          /* 按钮文案按当前功能重排，别让结构模式显示「生成结构文件」 */
  if (appMode === 'struct') { renderStruct(); updateGenStruct(); }
  else { renderTree(); updateGen(); }
  resetTreeScroll();
};
$('generate').onclick = generate;
$('packOne').onclick = () => exportPack();
$('packBatch').onclick = () => pickPackFiles();
$('batch').onclick = () => {
  if (appMode === 'edit') {      /* 编辑器里第二个按钮：改完直接出结构文件 */
    const keep = appMode;
    appMode = 'text';
    try { generate(); } finally { appMode = keep; }
    return;
  }
  $('fileBatch').click();        /* 批量：多选 TXT，每个文件一个结构 */
};
$('name').addEventListener('keydown', (e) => { if (e.key === 'Enter') generate(); });
/* 名字空着时只显示提示，不挂一个空方框 + 扩展名 */
function syncNameBox() {
  const box = $('name').closest('.namebox');
  if (box) box.classList.toggle('empty', !$('name').value.trim());
}
$('name').addEventListener('input', syncNameBox);
syncNameBox();

/* 首屏提速：先把界面壳画出来，树的首次渲染推到下一帧再做（启动观感更快） */
requestAnimationFrame(() => { renderTree(); updateGen(); });

/* ---------- 三种功能：文本→结构文件 / 结构文件→文本 / NBT 编辑器 ---------- */
let appMode = 'text';   /* text | struct | edit */
let structFile = null;

const MODE_LABEL = {
  text: '📄 功能：文本 → 结构文件',
  struct: '📦 功能：结构 → NBT 文本',
  edit: '🛠 功能：NBT 编辑器',
};

/* 横屏平板 / 电脑：文本区常显（仿三栏工作台）；竖屏手机：按「粘贴」展开 */
const WIDE_MQ = window.matchMedia('(min-width:900px) and (orientation:landscape), (min-width:900px) and (hover:hover) and (pointer:fine)');
let pasteOpen = false;
function isWide() { return !!(WIDE_MQ && WIDE_MQ.matches); }
function syncPaste() {
  const show = (appMode === 'text' || appMode === 'edit') && (pasteOpen || isWide());
  $('pasteWrap').classList.toggle('hidden', !show);
}

/* 左栏标题：跟 exe 一样带文本类型（网易文本 / 国际文本） */
function syncSelTitle() {
  const el = $('selTitleText');
  if (!el) return;
  if (appMode === 'struct') { el.textContent = '1. 选择结构文件'; return; }
  if (state.cmdOnly) { el.textContent = '1. 文本（不是 NBT）'; return; }
  if (state.struct) { el.textContent = '1. 结构 NBT 文本'; return; }   /* 别把结构文本说成普通文本 */
  const k = state.textKind | 0;
  el.textContent = k === 2 ? '1. 文本（网易文本）' : (k === 1 ? '1. 文本（国际文本）' : '1. 选择文本');
}

function applyMode() {
  const t = appMode === 'text';
  const e = appMode === 'edit';
  const st = appMode === 'struct';
  $('modeLabel').textContent = MODE_LABEL[appMode] || MODE_LABEL.text;
  $('modeMenu').querySelectorAll('button').forEach((b) => {
    b.classList.toggle('on', b.dataset.m === appMode);
  });
  $('pick').classList.toggle('hidden', st);
  $('pickS').classList.toggle('hidden', !st);
  $('pasteBtn').classList.toggle('hidden', st);
  syncSelTitle();
  $('genTitleText').textContent = st ? '2. 导出文本'
    : (e ? '2. 保存 / 生成' : '2. 生成结构文件');
  $('ext').textContent = st || e ? '.txt' : '.mcstructure';
  $('generate').textContent = st ? '导出 NBT 文本'
    : (e ? '保存 NBT 文本（.txt）' : '生成结构文件');
  if ($('packOne')) $('packOne').classList.toggle('hidden', st || e);
  if ($('packBatch')) $('packBatch').classList.toggle('hidden', st || e);
  const bt = $('batch');
  if (bt) {
    bt.classList.toggle('hidden', st);
    bt.textContent = e ? '生成结构文件' : '批量生成（多选文本）';
    if (e) bt.classList.add('primary'); else bt.classList.remove('primary');
  }
  const dm = $('demo');
  if (dm) dm.classList.toggle('hidden', st);   /* 结构转文本用不上示例，只留清空 */
  if (st) pasteOpen = false;
  syncPaste();
  const hint = $('fmtHint');
  if (hint) hint.innerHTML = st
    ? '<b style="color:var(--text)">支持的输入：</b><code>.mcstructure</code> 结构文件<br>'
      + '<b style="color:var(--text)">输出：</b>标准 SNBT 文本 <code>.txt</code>（Mojangson，可直接编辑，也能再转回结构文件）'
    : (e
        ? '<b style="color:var(--text)">怎么改：</b>点树的<code>黄色值</code>改内容，行尾 <code>+</code> 加字段、<code>×</code> 删项<br>'
        + '<b style="color:var(--text)">保存：</b>「保存 NBT 文本」存成 <code>.txt</code>；「生成结构文件」直接出 <code>.mcstructure</code>'
        : '<b style="color:var(--text)">支持的文本：</b>NBT 预设（Mojangson）、结构 NBT 文本、物品 NBT 文本（不支持游戏指令）<br>'
          + '<b style="color:var(--text)">结构文件（.mcstructure）：</b>只支持 1.21.130 及以下的基岩版<br>'
          + '<b style="color:var(--text)">模组（.mcpack）：</b>走模组导入，1.16 及以上（含最新版）都能加载');
}

$('modeBtn').onclick = (ev) => { ev.stopPropagation(); $('modeMenu').classList.toggle('hidden'); };
$('modeMenu').onclick = (ev) => {
  const b = ev.target.closest('button[data-m]');
  if (!b) return;
  $('modeMenu').classList.add('hidden');
  setMode(b.dataset.m);
};
document.addEventListener('click', (ev) => {
  if (!$('modeMenu').classList.contains('hidden') && !ev.target.closest('#modeDrop'))
    $('modeMenu').classList.add('hidden');
});

let nodeBudget = 0;
function nodeHTMLBudget(key, tag, depth, maxDepth) {
  if (nodeBudget <= 0) return '';
  nodeBudget--;
  const container = isContainer(tag);
  const kids = container ? kidsOf(tag) : [];
  const limit = 40;
  let head;
  if (container) {
    head = '<span class="k">' + escapeHtml(key) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v nul">' + escapeHtml(summary(tag)) + '</span>';
  } else {
    const v = valueCell(tag);
    head = '<span class="k">' + escapeHtml(key) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v ' + v.cls + '">' + v.html + '</span>';
  }
  const open = depth <= maxDepth ? ' open' : '';
  const cls = kids.length ? ' has' : '';
  const caret = kids.length ? '▶' : '·';
  let inner = '';
  if (kids.length) {
    const shown = kids.slice(0, limit);
    inner = '<div class="nkids">' + shown.map(([k, v]) => nodeHTMLBudget(k, v, depth + 1, maxDepth)).join('') +
      (kids.length > limit ? '<div class="nrow"><span class="v nul">… 还有 ' + (kids.length - limit) + ' 项</span></div>' : '') +
      '</div>';
  }
  return '<div class="node' + open + '">' +
    '<div class="nrow' + cls + '"><span class="caret">' + caret + '</span>' + head + '</div>' +
    inner + '</div>';
}

function palDefault(tag) {
  const st = tag && tag.t === 'compound' ? tag.v.structure : null;
  const pal = st && st.t === 'compound' ? st.v.palette : null;
  if (!pal || pal.t !== 'compound') return null;
  return pal.v['default'] && pal.v['default'].t === 'compound' ? pal.v['default'].v : pal.v;
}

function structSummary(tag) {
  const out = { size: [0, 0, 0], blocks: 0, be: 0, palette: 0 };
  if (!tag || tag.t !== 'compound') return out;
  const sz = tag.v.size;
  if (sz && sz.t === 'list' && sz.v.length === 3) out.size = sz.v.map((x) => Number(x.v));
  const def = palDefault(tag);
  if (def) {
    const bp = def.block_palette;
    let names = [];
    if (bp && bp.t === 'list') names = bp.v.map((p) => String(p.v && p.v.name ? p.v.name.v : ''));
    out.palette = names.length;
    const bi = tag.v.structure.v.block_indices;
    if (bi && bi.t === 'list' && bi.v[0] && bi.v[0].t === 'list') {
      for (const v of bi.v[0].v) {
        const idx = Number(v.v);
        if (idx > 0 && names[idx] && names[idx] !== 'minecraft:air' && names[idx] !== 'minecraft:structure_void') out.blocks++;
      }
    }
    if (def.block_position_data && def.block_position_data.t === 'compound')
      out.be = Object.keys(def.block_position_data.v).length;
  }
  return out;
}

function renderStruct() {
  const tree = $('tree'), info = $('treeInfo'), warns = $('warns');
  /* 两种来源：读进来的 .mcstructure（structFile），或文本里解析出来的结构文本（structTag）。
     结构文件模式下优先结构文件；文本模式下用的是自己解析出来的那份，不能被结构文件顶掉 */
  let src = null, fromFile = false;
  if (appMode === 'struct' && structFile) { src = structFile.tag; fromFile = true; }
  else if (state.structTag) { src = state.structTag; }
  else if (structFile) { src = structFile.tag; fromFile = true; }
  if (!src) {
    tree.innerHTML = '<div class="empty">选一个 .mcstructure 文件，这里列出它的完整 NBT</div>';
    info.textContent = '—';
    warns.innerHTML = '';
    return;
  }
  /* 以前这里是一坨纯 HTML 快照，只有看的份：点不了、右键没反应、改不了值。
     现在统一走可编辑树（和文本模式同一套行、同一套右键/长按菜单），
     改完直接按「保存 NBT 文本」就行。 */
  if (fromFile) { state.struct = null; state.structTag = null; }   /* 换成结构文件了，旧的“结构文本”作废 */
  state.entries = [{ kind: 'struct', id: '结构 NBT 根', pos: null, nbt: src.v }];
  entriesShown = PAGE_ENTRY;
  renderTree(true);
  const sm = structSummary(src);
  info.textContent = sm.size.join('×') + ' · ' + sm.blocks + ' 方块 / ' + sm.be + ' 实体';
  warns.innerHTML = fromFile
    ? '<div class="warnbox">这是结构文件的完整 NBT（含箱子里的东西）。点「导出 NBT 文本」存成 .txt，改完还能再喂回来生成结构文件。</div>'
    : '<div class="warnbox">这是结构文本的完整 NBT（含实体和方块实体）。改完点「生成结构文件」，原样写回，不会丢东西。</div>';
}

function updateGenStruct() {
  const box = $('genstat');
  if (!structFile) { box.textContent = '选好结构文件后这里显示尺寸与方块数'; return; }
  const sm = structSummary(structFile.tag);
  box.innerHTML = '尺寸 <b>' + sm.size.join('×') + '</b> · <b>' + sm.blocks + '</b> 方块 · <b>' + sm.be + '</b> 个方块实体';
}

function exportSnbt() {
  if (!structFile) { toast('先选一个 .mcstructure 文件'); return; }
  if (settings.autoName) {
    const fromFile = structFile && structFile.name ? structFile.name.replace(/\.mcstructure$/i, '') : '';
    const dn = fromFile || detectName(state.text || $('input').value);
    if (dn) $('name').value = dn;
  }
  const name = cleanName();
  if (!name) { toast('先填个文件名，再导出'); $('name').focus(); return; }
  $('name').value = name;
  let text;
  try { text = tagToSNBT(structFile.tag, 0) + '\n'; } catch (e) { toast('导出失败：' + e.message); return; }
  const bytes = new TextEncoder().encode(text);
  saveBytes(name + '_NBT.txt', bytes);
  $('genstat').innerHTML = '已导出 <b>' + name + '_NBT.txt</b> · ' + (bytes.length / 1024).toFixed(1) + ' KB';
  toast('已导出 NBT 文本');
}

function setMode(m) {
  const prev = appMode;
  if (m === 'struct' && prev !== 'struct') {
    /* 进结构模式：左边的文本用不上，把文件名一起收起来，别让旧 TXT 名挂在导出框里 */
    state._txtName = $('name').value;
    $('name').value = '';
  } else if (m !== 'struct' && prev === 'struct') {
    /* 切回文本/编辑器：文件名原样还回来 */
    if (state._txtName !== undefined) {
      $('name').value = state._txtName;
      state._txtName = undefined;
      syncNameBox();
    }
  }
  appMode = m;
  applyMode();
  if (m === 'struct') { renderStruct(); updateGenStruct(); }
  else { renderTree(); updateGen(); }
}

$('tvList').onclick = () => {
  treeStyle = 'list';
  try { localStorage.setItem('box_tree_style', treeStyle); } catch (e) {}
  setExpandAllUI(false);      /* 精简：只展开一层，条目分开折叠 */
  applyTreeStyle();
};
$('tvTree').onclick = () => {
  treeStyle = 'tree';
  try { localStorage.setItem('box_tree_style', treeStyle); } catch (e) {}
  setExpandAllUI(true);       /* 树状：整棵树连续铺开 */
  applyTreeStyle();
};

$('pickS').onclick = () => $('fileS').click();
function loadStructFile(f) {
  const fr = new FileReader();
  fr.onload = () => {
    const bytes = new Uint8Array(fr.result || new ArrayBuffer(0));
    let parsed;
    try { parsed = readNBT(bytes); }
    catch (e) { toast('不是有效的结构文件：' + e.message); return; }
    structFile = { name: f.name, tag: parsed.tag };
    state.struct = null; state.structTag = null;
    $('fileline').innerHTML = '<span class="ok">✔</span> <b>' + escapeHtml(f.name) + '</b> <span>' +
      (bytes.length / 1024).toFixed(1) + ' KB</span>';
    /* 保留原始大小写和汉字，只把文件系统不认的字符换掉（以前统一转小写，ABC 会变成 abc） */
    const base = f.name.replace(/\.[^.]+$/, '').replace(/[\\/:*?"<>|\r\n\t]/g, '_').replace(/^_+|_+$/g, '');
    state.baseName = base ? base.slice(0, 26) : '';
    if (base) $('name').value = base.slice(0, 26);
    renderStruct(); updateGenStruct();
    toast('已读入 ' + f.name);
  };
  fr.readAsArrayBuffer(f);
}
$('fileS').onchange = (ev) => {
  const f = ev.target.files && ev.target.files[0];
  ev.target.value = '';
  if (f) loadStructFile(f);
};

/* ---------- 拖拽：文件直接拖进窗口 ---------- */
['dragenter', 'dragover'].forEach((k) => document.addEventListener(k, (e) => {
  e.preventDefault();
  try { e.dataTransfer.dropEffect = 'copy'; } catch (err) {}
}));
document.addEventListener('drop', (e) => {
  e.preventDefault();
  const f = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0];
  if (!f) return;
  if (/\.mcstructure$/i.test(f.name)) {
    if (typeof setMode === 'function' && appMode !== 'struct') setMode('struct');
    loadStructFile(f);
    return;
  }
  if (typeof setMode === 'function' && appMode !== 'text') setMode('text');
  if (f.size > BIG_LIMIT) startBig(f); else loadPlain(f);   /* loadPlain 里会拒绝纯指令 */
});

applyMode();

/* 布局切换：转屏 / 改窗口大小时同步文本框的显隐 */
document.body.classList.toggle('wide', isWide());
(function () {
  const on = () => { document.body.classList.toggle('wide', isWide()); syncPaste(); };
  if (WIDE_MQ.addEventListener) WIDE_MQ.addEventListener('change', on);
  else if (WIDE_MQ.addListener) WIDE_MQ.addListener(on);
  window.addEventListener('resize', on);
})();

/* 重渲染时保住树的横向/纵向位置：改完一个值不该把树弹回最左边 */
const _renderTreeKeep = renderTree;
renderTree = function () {
  const t = $('tree');
  const sl = t ? t.scrollLeft : 0, stp = t ? t.scrollTop : 0;
  const r = _renderTreeKeep.apply(this, arguments);
  if (t) { t.scrollLeft = sl; t.scrollTop = stp; }
  return r;
};
function resetTreeScroll() {
  const t = $('tree');
  if (t) { t.scrollLeft = 0; t.scrollTop = 0; }
}

/* 初始：按保存的树样式显示 */
applyTreeStyle();

/* 安卓/移动端：软键盘弹出时可视高度会变小，把遮罩层钉在“可视区域”上，
   保证弹窗和“确定”按钮不被键盘挡住；无键盘时数值等于整屏，外观不变。 */
let vvTimer = 0, vvLast = -1;
const applySheetView = () => {
  const vv = window.visualViewport;
  const h = Math.round(vv ? vv.height : window.innerHeight);
  const t = Math.round(vv ? vv.offsetTop : 0);
  if (h === vvLast) return;
  vvLast = h;
  ['askMask', 'setMask', 'aboutMask'].forEach((id) => {
    const m = document.getElementById(id);
    if (!m) return;
    m.style.top = t + 'px';
    m.style.bottom = 'auto';
    m.style.height = h + 'px';
  });
};
const syncSheetView = () => { clearTimeout(vvTimer); vvTimer = setTimeout(applySheetView, 120); };
if (window.visualViewport) {
  visualViewport.addEventListener('resize', syncSheetView);
  visualViewport.addEventListener('scroll', syncSheetView);
}
window.addEventListener('resize', syncSheetView);

/* 安卓返回键：先关掉打开着的弹窗/菜单，全关掉了才让系统退出程序。 */
window.__onBack = () => {
  const vis = (id) => { const m = document.getElementById(id); return m && !m.classList.contains('hidden'); };
  if (vis('askMask')) { if ($('askInput').classList.contains('hidden')) aboutAskEnd(false); else aboutAskEnd(null); return true; }
  if (vis('setMask')) { $('setMask').classList.add('hidden'); return true; }
  if (vis('aboutMask')) { $('aboutMask').classList.add('hidden'); return true; }
  const mm = $('modeMenu');
  if (mm && !mm.classList.contains('hidden')) { mm.classList.add('hidden'); return true; }
  return false;
};

/* ---------- 启动动画：遮罩淡出 + 主体上浮（只播一次，失败也有兜底） ---------- */
(function bootFx() {
  const html = document.documentElement;
  let done = false;
  function finish() {
    if (done) return; done = true;
    html.classList.remove('booting');
    html.classList.add('booted');
    setTimeout(() => { const b = document.getElementById('boot'); if (b) b.remove(); }, 560);
  }
  const wait = () => setTimeout(finish, 480);
  if (document.readyState === 'complete') wait();
  else window.addEventListener('load', wait, { once: true });
  setTimeout(finish, 2600);   /* 兜底：任何异常也不会把界面锁在遮罩后面 */
})();
