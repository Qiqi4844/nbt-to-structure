/* ================= UI：选择文本 → NBT 文件树 → 生成 .mcstructure ================= */
const $ = (id) => document.getElementById(id);

const DEMO = `# 文本示例（NBT 预设）
# 一个 { } 就是一条预设，多个可以堆在一起
{CustomName:'{"text":"§b示例箱子","color":"aqua"}', Items:
 [{Name:"minecraft:tnt",Count:64b,Slot:0b}
 ,{Name:"minecraft:flint_and_steel",Count:1b,Slot:1b}], id:"minecraft:chest"}

/setblock ~ ~ ~ minecraft:command_block ["facing_direction"=0] {Command:"say 你好", auto:1b}`;

/* 固定参数：不需要用户设置 */
const OPTS = {
  mode: 'auto',
  spacing: 1,
  cols: 8,
  defaultBlock: 'minecraft:chest',
  defaultEntity: 'minecraft:armor_stand',
  itemMode: 'chest',
};

const state = { entries: [], warnings: [], loaded: false, text: '', struct: null };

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

function nodeHTML(key, tag, depth, maxDepth, e, path) {
  const container = isContainer(tag);
  const kids = container ? kidsOf(tag) : [];
  const limit = 120;
  let head = '';
  if (container) {
    head = '<span class="k">' + escapeHtml(key) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v nul">' + escapeHtml(summary(tag)) + '</span>';
  } else {
    const v = valueCell(tag);
    head = '<span class="k">' + escapeHtml(key) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v ' + v.cls + '"' + (path ? ' title="点一下改这个值"' : '') + pathAttr(e, path) + '>' + v.html + '</span>';
  }
  const open = depth <= maxDepth ? ' open' : '';
  const cls = kids.length ? ' has' : '';
  const caret = kids.length ? '▶' : '·';
  let inner = '';
  if (kids.length) {
    const shown = kids.slice(0, limit);
    inner = '<div class="nkids">' + shown.map(([k, v], idx) =>
      nodeHTML(k, v, depth + 1, maxDepth, e, (path || []).concat(tag.t === 'compound' ? k : idx))).join('') +
      (kids.length > limit ? '<div class="nrow"><span class="v nul">… 还有 ' + (kids.length - limit) + ' 项</span></div>' : '') +
      '</div>';
  }
  return '<div class="node' + open + '">' +
    '<div class="nrow' + cls + '"><span class="caret">' + caret + '</span>' + head + '</div>' +
    inner + '</div>';
}

let treeStyle = 'list';
try { treeStyle = localStorage.getItem('box_tree_style') || 'list'; } catch (e) {}
if (treeStyle !== 'tree') treeStyle = 'list';

function renderTree() {
  if (state.struct) return renderStruct();
  if (treeStyle === 'tree') return renderBigTree();
  const tree = $('tree');
  const warns = $('warns');
  const info = $('treeInfo');
  if (!state.entries.length) {
    const rawText = (($('input') && $('input').value) || '').trim();
    let emptyMsg = '选择一个 TXT 文件，这里会列出里面的 NBT';
    if (state.loaded) {
      if (!rawText) emptyMsg = '文本是空的，先粘入或打开一个 TXT';
      else if (state.warnings && state.warnings.length)
        emptyMsg = '这段 NBT 文本可能不完整或已损坏：有 ' + state.warnings.length +
          ' 处没能看懂，也没凑出完整的条目。检查括号/引号是否闭合、文本是否被截断。';
      else emptyMsg = '这段 NBT 文本里没解析出条目：内容可能不完整、被截断或已损坏（括号/引号没闭合最常见）。';
    }
    tree.innerHTML = '<div class="empty">' + emptyMsg + '</div>';
    info.textContent = state.loaded ? '0 条' : '—';
    warns.innerHTML = state.warnings.length
      ? '<div class="warnbox">' + state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
    return;
  }
  const KIND = { block: ['方块', 'block'], entity: ['实体', 'entity'], item: ['物品箱', 'item'] };
  const html = state.entries.map((e, i) => {
    const k = KIND[e.kind] || KIND.block;
    const pos = Array.isArray(e.pos) ? '(' + e.pos.join(', ') + ')' : '自动排列';
    const nbt = e.nbt || {};
    const keys = Object.keys(nbt);
    const blocks = [];
    if (e.states && Object.keys(e.states).length) {
      blocks.push('<div class="node"><div class="nrow"><span class="caret">·</span>' +
        '<span class="k">states</span><span class="t">方块状态</span><span class="v nul">' +
        escapeHtml(JSON.stringify(e.states)) + '</span></div></div>');
    }
    for (const key of keys) blocks.push(nodeHTML(key, nbt[key], 1, 1, i, [key]));
    return '<div class="entry">' +
      '<div class="erow"><span class="idx">' + (i + 1) + '</span>' +
      '<span class="tag ' + k[1] + '">' + k[0] + '</span>' +
      '<span class="k">' + escapeHtml(e.id) + '</span>' +
      '<span class="pos">' + escapeHtml(pos) + '</span>' +
      (keys.length ? '' : '<span class="pos">（无附加 NBT）</span>') +
      '</div>' +
      (blocks.length ? '<div style="margin-top:2px">' + blocks.join('') + '</div>' : '') +
      '</div>';
  }).join('');
  tree.innerHTML = html;
  info.textContent = state.entries.length + ' 条';
  warns.innerHTML = state.warnings.length
    ? '<div class="warnbox">有 ' + state.warnings.length + ' 处没看懂，已跳过：<br>' +
      state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
}

/* 「树状」：整棵 NBT 树连续往下排，点一下展开（懒加载，几千条也不卡） */
let bigStore = [];

function bigNodeHTML(label, tag, e, path, depth) {
  const container = isContainer(tag);
  const kids = container ? kidsOf(tag) : [];
  let head;
  if (container) {
    head = '<span class="k">' + escapeHtml(label) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v nul">' + escapeHtml(summary(tag)) + '</span>';
  } else {
    const v = valueCell(tag);
    head = '<span class="k">' + escapeHtml(label) + '</span>' +
      '<span class="t">' + (TYPE_NAME[tag.t] || tag.t) + '</span>' +
      '<span class="v ' + v.cls + '"' + (path ? ' title="点一下改这个值"' : '') + pathAttr(e, path) + '>' + v.html + '</span>';
  }
  const id = bigStore.push({ kids: kids, e: e, path: path, list: tag.t !== 'compound', depth: depth || 0 }) - 1;
  const inner = kids.length ? '<div class="nkids" data-k="' + id + '"></div>' : '';
  return '<div class="node"><div class="nrow' + (kids.length ? ' has' : '') + '">' +
    '<span class="caret">' + (kids.length ? '▶' : '·') + '</span>' + head + '</div>' + inner + '</div>';
}

function bigFill(box, id) {
  const rec = bigStore[id] || { kids: [], depth: 0 };
  const kids = rec.kids || [];
  const LIMIT = 60;
  const d = rec.depth || 0;
  box.innerHTML = kids.slice(0, LIMIT).map(([k, v, seg], idx) => {
    const childPath = seg === null ? undefined : (rec.path || []).concat(seg === undefined ? (rec.list ? idx : k) : seg);
    return bigNodeHTML(k, v, rec.e, childPath, d + 1);
  }).join('') +
    (kids.length > LIMIT ? '<div class="nrow"><span class="v nul">… 还有 ' + (kids.length - LIMIT) + ' 项</span></div>' : '');
  // 自动再往下开一层，少点几下就能看到里面的值
  if (d + 1 <= 3) {
    box.querySelectorAll(':scope > .node > .nkids').forEach((b) => {
      const k = b.dataset.k;
      if (k !== undefined && !b.childElementCount) {
        bigFill(b, +k);
        b.parentElement.classList.add('open');
      }
    });
  }
}

function renderBigTree() {
  const tree = $('tree'), warns = $('warns'), info = $('treeInfo');
  if (!state.entries.length) {
    tree.innerHTML = '<div class="empty">' + (state.loaded ? '这段文本里没认出可用的 NBT 条目' : '选择一个 TXT 文件，这里会列出里面的 NBT') + '</div>';
    info.textContent = state.loaded ? '0 条' : '—';
    warns.innerHTML = state.warnings.length
      ? '<div class="warnbox">' + state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
    return;
  }
  const KIND = { block: '方块', entity: '实体', item: '物品箱' };
  const CAP = 800;
  bigStore = [];
  const n = Math.min(state.entries.length, CAP);
  let html = '';
  for (let i = 0; i < n; i++) {
    const e = state.entries[i];
    const kids = [];
    kids.push(['位置', { t: 'string', v: Array.isArray(e.pos) ? '(' + e.pos.join(', ') + ')' : '自动排列' }, null]);
    kids.push(['类型', { t: 'string', v: KIND[e.kind] || String(e.kind || '') }, null]);
    if (e.states && Object.keys(e.states).length) {
      const sm = [];
      for (const k in e.states) sm.push([k, { t: 'string', v: String(e.states[k]) }]);
      kids.push(['states', { t: 'compound', v: Object.fromEntries(sm) }, null]);
    }
    const nbt = e.nbt || {};
    for (const k in nbt) kids.push([k, nbt[k], k]);
    const label = '[' + (i + 1) + '] ' + e.id;
    const id = bigStore.push({ kids: kids, e: i, path: [], list: false, depth: 0 }) - 1;
    html += '<div class="node"><div class="nrow has"><span class="caret">▶</span>' +
      '<span class="k">' + escapeHtml(label) + '</span>' +
      '<span class="t">复合</span>' +
      '<span class="v nul">{' + kids.length + ' 项}</span></div>' +
      '<div class="nkids" data-k="' + id + '"></div></div>';
  }
  if (state.entries.length > n) {
    html += '<div class="nrow"><span class="v nul">… 还有 ' + (state.entries.length - n) +
      ' 条没显示（生成时仍全部转换）</span></div>';
  }
  tree.innerHTML = '<div class="entry">' + html + '</div>';
  if (n <= 5) {
    // 条数少时直接展开，省得再点一次
    tree.querySelectorAll('.entry > .node').forEach((node) => {
      const box = node.querySelector(':scope > .nkids');
      if (box && !box.childElementCount && box.dataset.k !== undefined) bigFill(box, +box.dataset.k);
      node.classList.add('open');
    });
  }
  info.textContent = state.entries.length + ' 条';
  warns.innerHTML = state.warnings.length
    ? '<div class="warnbox">有 ' + state.warnings.length + ' 处没看懂，已跳过：<br>' +
      state.warnings.slice(0, 8).map(escapeHtml).join('<br>') + '</div>' : '';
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

function editValue(entryIdx, path, span) {
  let tag;
  try { tag = tagAtPath(entryIdx, path); } catch (e) { toast(e.message); return; }
  const before = tagToSNBT(tag, 0);
  const input = window.prompt('改这个值（SNBT 写法：1b / 64 / "名字" / [1,2] / {a:1b}）', before);
  if (input === null) return;
  if (input.trim() === before.trim()) return;
  let fresh;
  try { fresh = parseSNBT(input.trim()); }
  catch (e) { toast('不是合法 SNBT：' + e.message); return; }
  if (!fresh || fresh.t !== tag.t) {
    toast('类型要一致：原来是 ' + (TYPE_NAME[tag.t] || tag.t) + '，你给的是 ' + (fresh && TYPE_NAME[fresh.t] || '?'));
    return;
  }
  try { setPath(entryIdx, path, fresh); } catch (e) { toast('改不动：' + e.message); return; }
  if (span) {
    const v = valueCell(fresh);
    span.className = 'v ' + v.cls;
    span.innerHTML = v.html;
  }
  updateGen();
  toast('已改：' + path.join(' / '));
}

$('tree').addEventListener('click', (ev) => {
  const val = ev.target.closest('.v[data-p]');
  if (val) {
    const idx = Number(val.getAttribute('data-e'));
    let path = [];
    try { path = JSON.parse(val.getAttribute('data-p')); } catch (e) {}
    editValue(idx, path, val);
    return;
  }
  const row = ev.target.closest('.nrow.has');
  if (!row) return;
  const node = row.parentElement;
  if (!node) return;
  const box = node.querySelector(':scope > .nkids');
  if (box && box.dataset.k !== undefined && !box.childElementCount) bigFill(box, +box.dataset.k);
  node.classList.toggle('open');
});

/* ---------- 解析 ---------- */
function parseNow(silent) {
  const text = $('input').value;
  state.text = text;
  state.loaded = true;
  if (!text.trim()) {
    state.entries = []; state.warnings = [];
    renderTree(); updateGen();
    if (!silent) toast('文本是空的');
    return false;
  }
  state.struct = null;
  try {
    const S = structureTextToStructure(text);
    if (S) {
      state.struct = S;
      state.entries = [];
      state.warnings = [];
      renderTree(); updateGen();
      return true;
    }
  } catch (e) {}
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
  return state.entries.length > 0;
}

function updateGen() {
  const box = $('genstat');
  if (state.struct) {
    const S = state.struct, b = S.bounds();
    const sx = b.hi[0] - b.lo[0] + 1, sy = b.hi[1] - b.lo[1] + 1, sz = b.hi[2] - b.lo[2] + 1;
    box.innerHTML = '结构文本 · <b>' + S.blocks.size + '</b> 方块 · 尺寸 <b>' + sx + '×' + sy + '×' + sz + '</b>';
    return;
  }
  if (!state.entries.length) { box.textContent = state.loaded ? '没有可生成的条目' : '选好文本后这里显示条数'; return; }
  let size = '';
  try {
    const st = buildStructure(state.entries, OPTS);
    const b = st.bounds();
    const sx = b.hi[0] - b.lo[0] + 1, sy = b.hi[1] - b.lo[1] + 1, sz = b.hi[2] - b.lo[2] + 1;
    size = ' · 尺寸 <b>' + sx + '×' + sy + '×' + sz + '</b>';
    if (sx > 64 || sy > 256 || sz > 64) size += '（偏大，结构方块会截断）';
  } catch (e) {}
  box.innerHTML = '<b>' + state.entries.length + '</b> 条' + size;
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

function generate() {
  if (appMode === 'struct') { exportSnbt(); return; }
  if (!state.entries.length && !state.struct) {
    if (!parseNow(true)) {
      if (!($('input').value || '').trim()) toast('先选择一个 TXT 文本');
      else toast('这段 NBT 文本可能不完整或已损坏，没解析出条目');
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
    const st = state.struct || buildStructure(state.entries, OPTS);
    bytes = writeNBT(st.toNBT(true), '');
  } catch (e) { toast('生成失败：' + e.message); return; }
  saveBytes(name + '.mcstructure', bytes);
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
  state.entries = []; state.struct = null; state.warnings = []; state.loaded = false;
  $('input').value = '';
  $('counter').textContent = '';
  renderTree(); updateGen();
  $('fileline').innerHTML = '<span class="ok">✔</span> <b>' + escapeHtml(f.name) + '</b> <span>' +
    (f.size / 1048576).toFixed(0) + ' MB</span>';
  const show = (t) => { $('genstat').innerHTML = t; };
  show('正在检查条数 …');
  bigBusy = true;
  try {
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
  $('generate').textContent = '生成结构文件';
  $('batch').textContent = '批量生成（多选 TXT）';
  const fr = new FileReader();
  fr.onload = () => {
    $('input').value = decodeText(new Uint8Array(fr.result || new ArrayBuffer(0)));
    const base = safeName(f.name.replace(/\.[^.]+$/, ''), 28);
    state.baseName = base || '';
    if (base) $('name').value = base;
    if (settings.autoName) {
      const dn = detectName($('input').value);
      if (dn) { $('name').value = dn; toast('已按文本里的名字命名：' + dn); }
    }
    $('fileline').innerHTML = '<span class="ok">✔</span> <b>' + escapeHtml(f.name) + '</b>';
    parseNow(true);
    const n = state.entries.length;
    toast(n ? '识别到 ' + n + ' 条 NBT' : '没认出 NBT，看一下文本格式');
  };
  fr.readAsArrayBuffer(f);
}

/* ---------- 设置 ---------- */
const settings = { autoName: false };
try {
  const raw = localStorage.getItem('nbt_settings');
  if (raw) Object.assign(settings, JSON.parse(raw));
} catch (e) {}

function saveSettings() {
  try { localStorage.setItem('nbt_settings', JSON.stringify(settings)); } catch (e) {}
}

$('openSet').onclick = () => {
  $('setAutoName').checked = !!settings.autoName;
  $('setMask').classList.remove('hidden');
};
$('closeSet').onclick = () => $('setMask').classList.add('hidden');
$('setMask').onclick = (e) => { if (e.target === $('setMask')) $('setMask').classList.add('hidden'); };
$('setAutoName').onchange = (e) => {
  settings.autoName = e.target.checked;
  saveSettings();
  if (settings.autoName) {
    const dn = detectName(state.text || $('input').value);
    if (dn) { $('name').value = dn; toast('已按文本里的名字命名：' + dn); }
    else toast('文本里没找到名字');
  } else {
    $('name').value = state.baseName || '';
    toast(state.baseName ? '已还原成 TXT 文件名' : '已关掉自动识别');
  }
};


$('openAbout').onclick = () => $('aboutMask').classList.remove('hidden');
$('closeAbout').onclick = () => $('aboutMask').classList.add('hidden');
$('aboutMask').onclick = (e) => { if (e.target === $('aboutMask')) $('aboutMask').classList.add('hidden'); };
$('gitLink').onclick = (e) => {
  if (window.AndroidBridge && window.AndroidBridge.openUrl) {
    e.preventDefault();
    window.AndroidBridge.openUrl($('gitLink').href);
  }
};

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
    const ok = entries.length > 0 && entries.length <= BATCH_MAX && f.size <= BIG_LIMIT * 16;
    batchItems.push({ name: f.name, text, entries, count: entries.length, ok, checked: ok });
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
$('input').addEventListener('input', () => {
  $('counter').textContent = $('input').value.length + ' 字符';
  $('fileline').innerHTML = '<span>（来自粘贴的文本）</span>';
  parseNow(true);
});
$('demo').onclick = () => {
  $('input').value = DEMO;
  $('input').dispatchEvent(new Event('input'));
};
$('clear').onclick = () => {
  $('input').value = '';
  $('fileline').innerHTML = '<span>还没选文件</span>';
  state.loaded = false; state.entries = []; state.warnings = []; state.struct = null;
  bigFile = null;
  $('generate').textContent = '生成结构文件';
  $('counter').textContent = '';
  renderTree(); updateGen();
};
$('generate').onclick = generate;
$('batch').onclick = () => $('fileBatch').click();   /* 批量：多选 TXT，每个文件一个结构 */
$('name').addEventListener('keydown', (e) => { if (e.key === 'Enter') generate(); });
/* 名字空着时只显示提示，不挂一个空方框 + 扩展名 */
function syncNameBox() {
  const box = $('name').closest('.namebox');
  if (box) box.classList.toggle('empty', !$('name').value.trim());
}
$('name').addEventListener('input', syncNameBox);
syncNameBox();

renderTree();
updateGen();

/* ---------- 模式：文本→结构文件 / 结构文件→NBT 文本 ---------- */
let appMode = 'text';
let structFile = null;

/* 横屏平板 / 电脑：文本区常显（仿三栏工作台）；竖屏手机：按「粘贴」展开 */
const WIDE_MQ = window.matchMedia('(min-width:900px), (min-width:600px) and (orientation:landscape)');
let pasteOpen = false;
function isWide() { return !!(WIDE_MQ && WIDE_MQ.matches); }
function syncPaste() {
  const show = appMode === 'text' && (pasteOpen || isWide());
  $('pasteWrap').classList.toggle('hidden', !show);
}

function applyMode() {
  const t = appMode === 'text';
  $('modeTxt').classList.toggle('active', t);
  $('modeStruct').classList.toggle('active', !t);
  $('pick').classList.toggle('hidden', !t);
  $('pickS').classList.toggle('hidden', t);
  $('pasteBtn').classList.toggle('hidden', !t);
  $('selTitleText').textContent = t ? '1. 选择文本' : '1. 选择结构文件';
  $('genTitle').textContent = t ? '2. 生成结构文件' : '2. 导出 NBT 文本';
  $('ext').textContent = t ? '.mcstructure' : '.txt';
  $('generate').textContent = t ? '生成结构文件' : '导出 NBT 文本';
  const bt = $('batch');
  if (bt) bt.classList.toggle('hidden', !t);
  const dm = $('demo');
  if (dm) dm.classList.toggle('hidden', !t);   /* 结构转文本用不上示例，只留清空 */
  if (!t) pasteOpen = false;
  syncPaste();
  const hint = $('fmtHint');
  if (hint) hint.innerHTML = t
    ? '<b style="color:var(--text)">支持的文本：</b>NBT 预设（Mojangson）、结构 NBT 文本、<code>/setblock</code> / <code>/summon</code> / <code>/give</code> 指令、物品 NBT 文本<br>'
      + '<b style="color:var(--text)">输出：</b><code>.mcstructure</code> 结构文件（支持基岩版 1.21.130 及以下版本）'
    : '<b style="color:var(--text)">支持的输入：</b><code>.mcstructure</code> 结构文件<br>'
      + '<b style="color:var(--text)">输出：</b>标准 SNBT 文本 <code>.txt</code>（Mojangson，可直接编辑，也能再转回结构文件）';
}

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
        if (idx > 0 && names[idx] && names[idx] !== 'minecraft:air') out.blocks++;
      }
    }
    if (def.block_position_data && def.block_position_data.t === 'compound')
      out.be = Object.keys(def.block_position_data.v).length;
  }
  return out;
}

function renderStruct() {
  const tree = $('tree'), info = $('treeInfo'), warns = $('warns');
  if (!structFile) {
    tree.innerHTML = '<div class="empty">选一个 .mcstructure 文件，这里列出它的完整 NBT</div>';
    info.textContent = '—';
    warns.innerHTML = '';
    return;
  }
  nodeBudget = 2500;
  tree.innerHTML = '<div class="entry">' + nodeHTMLBudget('结构 NBT 根', structFile.tag, 0, 1) + '</div>';
  const sm = structSummary(structFile.tag);
  info.textContent = sm.size.join('×') + ' · ' + sm.blocks + ' 方块 / ' + sm.be + ' 实体';
  warns.innerHTML = '<div class="warnbox">这是结构文件的完整 NBT（含箱子里的东西）。点「导出 NBT 文本」存成 .txt，改完还能再喂回来生成结构文件。</div>';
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
    const dn = detectName(state.text || $('input').value);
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
  appMode = m;
  applyMode();
  if (m === 'struct') { renderStruct(); updateGenStruct(); }
  else { renderTree(); updateGen(); }
}

$('tvList').onclick = () => {
  treeStyle = 'list';
  try { localStorage.setItem('box_tree_style', treeStyle); } catch (e) {}
  applyTreeStyle();
};
$('tvTree').onclick = () => {
  treeStyle = 'tree';
  try { localStorage.setItem('box_tree_style', treeStyle); } catch (e) {}
  applyTreeStyle();
};

$('modeTxt').onclick = () => setMode('text');
$('modeStruct').onclick = () => setMode('struct');
$('pickS').onclick = () => $('fileS').click();
$('fileS').onchange = (ev) => {
  const f = ev.target.files && ev.target.files[0];
  if (!f) return;
  const fr = new FileReader();
  fr.onload = () => {
    const bytes = new Uint8Array(fr.result || new ArrayBuffer(0));
    let parsed;
    try { parsed = readNBT(bytes); }
    catch (e) { toast('不是有效的结构文件：' + e.message); return; }
    structFile = { name: f.name, tag: parsed.tag };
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
  ev.target.value = '';
};

applyMode();

/* 布局切换：转屏 / 改窗口大小时同步文本框的显隐 */
document.body.classList.toggle('wide', isWide());
(function () {
  const on = () => { document.body.classList.toggle('wide', isWide()); syncPaste(); };
  if (WIDE_MQ.addEventListener) WIDE_MQ.addEventListener('change', on);
  else if (WIDE_MQ.addListener) WIDE_MQ.addListener(on);
  window.addEventListener('resize', on);
})();

/* 初始：按保存的树样式显示 */
applyTreeStyle();
