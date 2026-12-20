/* ================= SNBT 解析（Mojangson，与工具箱 NBT 编辑器同语法） ================= */
class SnbtError extends Error {}

function isNumericStr(t) {
  const n = t.length;
  if (!n) return false;
  let i = 0, c = t.charCodeAt(0);
  if (c === 43 || c === 45) { i++; if (i >= n) return false; }
  let digits = 0;
  while (i < n) {
    c = t.charCodeAt(i);
    if (c >= 48 && c <= 57) { digits++; i++; } else break;
  }
  if (i < n && t.charCodeAt(i) === 46) {
    i++;
    while (i < n) {
      c = t.charCodeAt(i);
      if (c >= 48 && c <= 57) { digits++; i++; } else break;
    }
  }
  if (!digits || i !== n) {
    if (i !== n && (t.charCodeAt(i) === 101 || t.charCodeAt(i) === 69) && digits) {
      i++;
      c = t.charCodeAt(i);
      if (c === 43 || c === 45) i++;
      let ed = 0;
      while (i < n) {
        c = t.charCodeAt(i);
        if (c >= 48 && c <= 57) { ed++; i++; } else break;
      }
      return ed > 0 && i === n;
    }
    return false;
  }
  return true;
}



const Parser = class {
  constructor(s) { this.s = s; this.i = 0; this.n = s.length; }
  ws() {
    const s = this.s, n = this.n;
    let i = this.i;
    while (i < n) {
      const c = s.charCodeAt(i);
      if (c === 32 || c === 9 || c === 13 || c === 10) i++; else break;
    }
    this.i = i;
  }
  peek() { this.ws(); return this.i < this.n ? this.s[this.i] : ''; }
  parseValue() {
    const c = this.peek();
    if (c === '') throw new SnbtError('文本意外结束');
    if (c === '{') return this.parseCompound();
    if (c === '[') return this.parseList();
    if (c === '"' || c === "'") return { t: 'string', v: this.parseString() };
    const start = this.i, s = this.s, n = this.n;
    let i = this.i;
    while (i < n) {
      const c = s.charCodeAt(i);
      if (c === 32 || c === 9 || c === 13 || c === 10 || c === 44 || c === 93 || c === 125) break;
      i++;
    }
    this.i = i;
    return this.scalar(s.slice(start, i));
  }
  parseString() {
    const q = this.s[this.i++];
    const close = this.s.indexOf(q, this.i);
    if (close >= 0) {
      const seg = this.s.slice(this.i, close);
      if (seg.indexOf('\\') < 0) { this.i = close + 1; return seg; }
    }
    const out = [];
    while (this.i < this.n) {
      const ch = this.s[this.i];
      if (ch === '\\') {
        this.i++;
        if (this.i >= this.n) break;
        const e = this.s[this.i++];
        // \u00A7 这类转义（外部工具 / 网易 NBT 文本常见）必须还原，否则名字全变乱码
        if ((e === 'u' || e === 'U') && /^[0-9a-fA-F]{4}$/.test(this.s.substr(this.i, 4))) {
          let cp = parseInt(this.s.substr(this.i, 4), 16);
          this.i += 4;
          if (cp >= 0xd800 && cp <= 0xdbff && this.s[this.i] === '\\' &&
              /[uU]/.test(this.s[this.i + 1] || '') && /^[0-9a-fA-F]{4}$/.test(this.s.substr(this.i + 2, 4))) {
            const lo = parseInt(this.s.substr(this.i + 2, 4), 16);
            if (lo >= 0xdc00 && lo <= 0xdfff) { cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00); this.i += 6; }
          }
          out.push(String.fromCodePoint(cp));
          continue;
        }
        out.push({ n: '\n', t: '\t', r: '\r' }[e] ?? e);
      } else if (ch === q) { this.i++; return out.join(''); }
      else { out.push(ch); this.i++; }
    }
    throw new SnbtError('字符串没有闭合');
  }
  parseKey() {
    const c = this.peek();
    if (c === '"' || c === "'") return this.parseString();
    const start = this.i, s = this.s, n = this.n;
    let i = this.i;
    while (i < n) {
      const c = s.charCodeAt(i);
      if (c === 58 || c === 32 || c === 9 || c === 13 || c === 10) break;
      i++;
    }
    this.i = i;
    return s.slice(start, i);
  }
  parseCompound() {
    this.i++;
    const d = {};
    for (;;) {
      const c = this.peek();
      if (c === '}') { this.i++; return { t: 'compound', v: d }; }
      if (c === '') throw new SnbtError('复合标签没有闭合（缺 }）');
      const k = this.parseKey();
      if (this.peek() !== ':') throw new SnbtError('缺少冒号');
      this.i++;
      d[k] = this.parseValue();
      const c2 = this.peek();
      if (c2 === ',') { this.i++; continue; }
      if (c2 === '}') { this.i++; return { t: 'compound', v: d }; }
      throw new SnbtError('复合标签格式错误（缺 , 或 }）');
    }
  }
  parseList() {
    this.i++;
    let j = this.i;
    while (j < this.n && ' \t'.includes(this.s[j])) j++;
    if (j + 1 < this.n && 'BIL'.includes(this.s[j]) && this.s[j + 1] === ';') {
      const kind = this.s[j]; this.i = j + 2;
      const vals = [];
      for (;;) {
        const c = this.peek();
        if (c === ']') { this.i++; break; }
        if (c === '') throw new SnbtError('数组没有闭合');
        const v = this.parseValue();
        if (!['byte', 'short', 'int', 'long'].includes(v.t)) throw new SnbtError('数组中出现了非整数');
        vals.push(v.v);
        if (this.peek() === ',') this.i++;
      }
      return { t: { B: 'byte_array', I: 'int_array', L: 'long_array' }[kind], v: vals };
    }
    const vals = [];
    for (;;) {
      const c = this.peek();
      if (c === ']') { this.i++; return { t: 'list', v: vals }; }
      if (c === '') throw new SnbtError('列表没有闭合（缺 ]）');
      vals.push(this.parseValue());
      const c2 = this.peek();
      if (c2 === ',') { this.i++; continue; }
      if (c2 === ']') { this.i++; return { t: 'list', v: vals }; }
      throw new SnbtError('列表格式错误（缺 , 或 ]）');
    }
  }
  scalar(tok) {
    if (tok === '') throw new SnbtError('空值');
    const len = tok.length;
    if (len <= 5) {
      const low = tok.toLowerCase();
      if (low === 'true') return { t: 'byte', v: 1 };
      if (low === 'false') return { t: 'byte', v: 0 };
    }
    let core = tok, suf = '';
    const lastc = tok.charCodeAt(len - 1);
    if (len > 1 && (lastc === 98 || lastc === 66 || lastc === 115 || lastc === 83 ||
                    lastc === 108 || lastc === 76 || lastc === 102 || lastc === 70 ||
                    lastc === 100 || lastc === 68)) {
      const maybe = tok.slice(0, len - 1);
      if (isNumericStr(maybe)) { core = maybe; suf = tok[len - 1].toLowerCase(); }
    }
    if (suf || isNumericStr(core)) {
      if (suf === 'b') return { t: 'byte', v: Math.trunc(+core) };
      if (suf === 's') return { t: 'short', v: Math.trunc(+core) };
      if (suf === 'l') return { t: 'long', v: Math.trunc(+core) };
      if (suf === 'f') return { t: 'float', v: +core };
      if (suf === 'd') return { t: 'double', v: +core };
      if (core.indexOf('.') >= 0 || core.indexOf('e') >= 0 || core.indexOf('E') >= 0) return { t: 'double', v: +core };
      const v = parseInt(core, 10);
      return (v >= -2147483648 && v <= 2147483647) ? { t: 'int', v } : { t: 'long', v };
    }
    return { t: 'string', v: tok };
  }
};

function parseSNBT(text) {
  const p = new Parser(text);
  const v = p.parseValue();
  p.ws();
  if (p.i !== p.n) throw new SnbtError('内容后还有多余文本');
  return v;
}

/* ================= 结构构建 ================= */
// 方块状态版本号 = 游戏版本号按 (大版本<<24)|(次版本<<16)|(修订<<8)|构建 打包
// 18153475 = 1.21.0.3：能被 1.20.40 ~ 1.21.x 的游戏正常升级加载
// 注意：绝不能写得比玩家游戏版本更新（会被当成未知方块→空气），也不能太旧
const BLOCK_VERSION = 18153475;
const AIR = { name: 'minecraft:air', states: {}, version: BLOCK_VERSION };

/* 方块完整状态表（由游戏数据导出）：name -> {s:{状态:类型:值}, b:方块实体id}
   任何带状态的方块都必须在 palette 里写全 states，否则游戏解析不到该排列，直接变成空气 */
function beTableEntry(name) {
  return (typeof BLOCK_STATES !== 'undefined' && BLOCK_STATES && BLOCK_STATES[name]) || null;
}
function decodeState(enc) {
  const k = enc.slice(0, 1), v = enc.slice(2);
  if (k === 's') return { t: 'string', v };
  if (k === 'y') return { t: 'byte', v: Number(v) ? 1 : 0 };
  if (k === 'd') return { t: 'double', v: Number(v) };
  return { t: 'int', v: Math.round(Number(v)) };
}
// 旧版写法（facing_direction 2/3/4/5）→ 新版 cardinal_direction
const CARDINAL_BY_FACING = { 2: 'north', 3: 'south', 4: 'west', 5: 'east' };
function toNum(x) {
  if (x && typeof x === 'object' && x.t) x = x.v;
  if (typeof x === 'number') return x;
  const s = String(x == null ? '' : x).trim().replace(/[bslfd]$/i, '');
  const n = Number(s);
  return isFinite(n) ? n : 0;
}
function coerceState(given, def) {
  if (def.t === 'string') {
    let s = (given && typeof given === 'object' && given.t) ? given.v : given;
    if (typeof s === 'number') s = CARDINAL_BY_FACING[s] !== undefined ? CARDINAL_BY_FACING[s] : s;
    return { t: 'string', v: String(s) };
  }
  const num = toNum(given);
  if (def.t === 'byte') return { t: 'byte', v: num ? 1 : 0 };
  return { t: 'int', v: Math.round(num) };
}
// 把输入里给的状态补全成这个方块的完整状态集（多余/无效的键丢弃）
function fullStates(name, given) {
  // 潜影盒：显式写 facing_direction=1（开口朝上），否则游戏按默认摆成开口朝下
  if (String(name).indexOf('shulker_box') >= 0) {
    // 不管文本里写几，一律开口朝上
    return { facing_direction: { t: 'int', v: 1 } };
  }
  const e = beTableEntry(normId(name));
  if (!e || !e.s) return convStates(given);
  const out = {};
  for (const k in e.s) {
    const def = decodeState(e.s[k]);
    let g = given ? given[k] : undefined;
    if (g === undefined && def.t === 'string' && 'minecraft:cardinal_direction' === k) {
      const fd = given && (given.facing_direction !== undefined ? given.facing_direction : given.direction);
      if (fd !== undefined) g = CARDINAL_BY_FACING[Number((fd && fd.t) ? fd.v : fd)];
    }
    out[k] = (g === undefined || g === null) ? def : coerceState(g, def);
  }
  return out;
}

/* 方块实体类型名（Bedrock 用 "Chest" / "ShulkerBox" 这种，不是 minecraft:chest） */
const BE_ID_MAP = {
  chest: 'Chest', trapped_chest: 'Chest', ender_chest: 'EnderChest', barrel: 'Barrel',
  furnace: 'Furnace', lit_furnace: 'Furnace', blast_furnace: 'BlastFurnace', lit_blast_furnace: 'BlastFurnace',
  smoker: 'Smoker', lit_smoker: 'Smoker', hopper: 'Hopper', dispenser: 'Dispenser', dropper: 'Dropper',
  brewing_stand: 'BrewingStand', enchanting_table: 'EnchantTable', beacon: 'Beacon', jukebox: 'Jukebox',
  lectern: 'Lectern', campfire: 'Campfire', soul_campfire: 'Campfire', bell: 'Bell', conduit: 'Conduit',
  cauldron: 'Cauldron', comparator: 'Comparator', daylight_detector: 'DaylightDetector',
  noteblock: 'Music', flower_pot: 'FlowerPot', skull: 'Skull', head: 'Skull', bed: 'Bed', banner: 'Banner',
  sign: 'Sign', standing_sign: 'Sign', wall_sign: 'Sign', hanging_sign: 'Sign', hanging_wall_sign: 'Sign',
  structure_block: 'StructureBlock', jigsaw: 'JigsawBlock', command_block: 'CommandBlock',
  chain_command_block: 'CommandBlock', repeating_command_block: 'CommandBlock',
  moving_block: 'MovingBlock', piston: 'PistonArm', sticky_piston: 'PistonArm',
  chiseled_bookshelf: 'ChiseledBookshelf', decorated_pot: 'DecoratedPot', crafter: 'Crafter',
  trial_spawner: 'TrialSpawner', vault: 'Vault', sculk_sensor: 'SculkSensor',
  calibrated_sculk_sensor: 'CalibratedSculkSensor', end_gateway: 'EndGateway'
};

function blockEntityId(name) {
  const t = beTableEntry(normId(name));
  if (t && t.b) return t.b;
  const short = String(name || '').split(':').pop();
  if (BE_ID_MAP[short]) return BE_ID_MAP[short];
  if (/_shulker_box$/.test(short)) return 'ShulkerBox';
  const camel = short.split('_').filter(Boolean).map((w) => w[0].toUpperCase() + w.slice(1)).join('');
  return camel || 'Chest';
}

const BLOCK_ENTITY_IDS = new Set(('chest trapped_chest barrel furnace blast_furnace smoker hopper dispenser dropper ' +
  'brewing_stand enchanting_table jukebox lectern campfire soul_campfire beehive bee_nest ender_chest ' +
  'command_block chain_command_block repeating_command_block structure_block jigsaw mob_spawner beacon conduit ' +
  'daylight_detector comparator note_block flower_pot crafter vault trial_spawner chiseled_bookshelf ' +
  'sculk_sensor calibrated_sculk_sensor bell piston sticky_piston moving_piston decorated_pot').split(' '));

const BLOCK_ENTITY_SUFFIX = ['shulker_box', 'sign', 'bed', 'banner', 'skull', 'head', 'wall_sign', 'hanging_sign', 'candle'];

function normId(s) {
  s = (s || '').trim();
  if (!s) return s;
  const full = s.includes(':') ? s : 'minecraft:' + s;
  // 基岩版没有不带颜色的 shulker_box，只有 undyed_shulker_box
  return full === 'minecraft:shulker_box' ? 'minecraft:undyed_shulker_box' : full;
}
function shortId(s) { return (s || '').split(':').pop(); }

/* 物品是不是「能直接摆成方块」的（潜影盒 / 箱子 / 木桶 / 漏斗…以及任何方块物品） */
const CONTAINER_BLOCKS = ['chest', 'trapped_chest', 'barrel', 'hopper', 'dispenser', 'dropper', 'furnace',
  'lit_furnace', 'blast_furnace', 'lit_blast_furnace', 'smoker', 'lit_smoker', 'brewing_stand', 'crafter', 'decorated_pot'];
function isContainerBlockName(full) {
  const b = shortId(normId(full));
  if (b.indexOf('shulker_box') >= 0) return true;
  return CONTAINER_BLOCKS.indexOf(b) >= 0;
}
/* 这些「物品」放下去会变成别的方块（移动的方块 → 蜜蜂箱 之类），一律不摆成方块，只装箱 */
const NEVER_PLACE_BLOCKS = ['moving_block', 'movingblock', 'moving_piston', 'movingblock'];
function isNeverPlace(full) {
  return NEVER_PLACE_BLOCKS.indexOf(shortId(normId(full))) >= 0;
}
function isPlaceableBlock(full) {
  if (isNeverPlace(full)) return false;
  return isContainerBlockName(full) || !!BLOCK_STATES[normId(full)];
}

function isBlockEntityId(id) {
  const b = shortId(normId(id));
  if (BLOCK_ENTITY_IDS.has(b)) return true;
  return BLOCK_ENTITY_SUFFIX.some((p) => b === p || b.endsWith(p));
}

function convStates(states) {
  const out = {};
  for (const k in (states || {})) {
    const v = states[k];
    if (v && typeof v === 'object' && v.t) out[k] = v;
    else if (typeof v === 'boolean') out[k] = { t: 'byte', v: v ? 1 : 0 };
    else if (Number.isInteger(v)) out[k] = { t: 'int', v };
    else if (typeof v === 'number') out[k] = { t: 'double', v };
    else out[k] = { t: 'string', v: String(v) };
  }
  return out;
}

class Structure {
  constructor() { this.blocks = new Map(); this.entities = []; this.fixedSize = null; this.padUp = false; }
  key(x, y, z) { return x + ',' + y + ',' + z; }
  setBlock(x, y, z, name, states, nbt) {
    this.blocks.set(this.key(x, y, z), { pos: [x, y, z], name: normId(name), states: states || {}, nbt: nbt || null });
  }
  addEntity(id, pos, nbt) { this.entities.push({ identifier: normId(id), pos, nbt: nbt || {} }); }
  get empty() { return this.blocks.size === 0 && this.entities.length === 0; }

  bounds() {
    let x0 = Infinity, y0 = Infinity, z0 = Infinity, x1 = -Infinity, y1 = -Infinity, z1 = -Infinity;
    for (const b of this.blocks.values()) {
      const [x, y, z] = b.pos;
      x0 = Math.min(x0, x); y0 = Math.min(y0, y); z0 = Math.min(z0, z);
      x1 = Math.max(x1, x); y1 = Math.max(y1, y); z1 = Math.max(z1, z);
    }
    for (const e of this.entities) {
      const x = Math.floor(e.pos[0]), y = Math.floor(e.pos[1]), z = Math.floor(e.pos[2]);
      x0 = Math.min(x0, x); y0 = Math.min(y0, y); z0 = Math.min(z0, z);
      x1 = Math.max(x1, x); y1 = Math.max(y1, y); z1 = Math.max(z1, z);
    }
    if (x0 === Infinity) return { lo: [0, 0, 0], hi: [0, 0, 0] };
    return { lo: [x0, y0, z0], hi: [x1, y1, z1] };
  }

  toNBT(fillAir) {
    let lo, sx, sy, sz;
    const b0 = this.bounds();
    const useFixed = this.fixedSize && this.fixedSize.every((v) => v > 0) &&
      Array.from(this.blocks.values()).every((b) => b.pos[0] >= 0 && b.pos[1] >= 0 && b.pos[2] >= 0 &&
        b.pos[0] < this.fixedSize[0] && b.pos[1] < this.fixedSize[1] && b.pos[2] < this.fixedSize[2]);
    if (useFixed) {
      lo = [0, 0, 0];
      [sx, sy, sz] = this.fixedSize;
    } else {
      lo = b0.lo.slice();
      sx = b0.hi[0] - lo[0] + 1; sy = b0.hi[1] - lo[1] + 1; sz = b0.hi[2] - lo[2] + 1;
      // 游戏里用结构方块加载时内容会低一格：底下垫一层空气，让它长在结构方块那一层
      if (this.padUp && sy < 256) { lo[1] -= 1; sy += 1; }
    }
    const palette = [AIR];
    const pmap = new Map([['minecraft:air|', 0]]);
    const total = sx * sy * sz;
    if (total > 4194304) throw new Error('结构过大（' + sx + '×' + sy + '×' + sz + '），请减少条目或间距');
    const layer0 = new Array(total).fill(-1);
    const posData = {};

    for (const b of this.blocks.values()) {
      const [x, y, z] = b.pos;
      const states = fullStates(b.name, b.states);
      const sig = b.name + '|' + Object.keys(states).sort().map((k) => k + '=' + JSON.stringify(states[k].v)).join(',');
      let idx = pmap.get(sig);
      if (idx === undefined) {
        idx = palette.length;
        palette.push({ name: b.name, states, version: BLOCK_VERSION });
        pmap.set(sig, idx);
      }
      const i = (x - lo[0]) * (sy * sz) + (y - lo[1]) * sz + (z - lo[2]);
      layer0[i] = idx;
      if (b.nbt) {
        const nbt = Object.assign({}, b.nbt);
        // 从结构文件还原时已经有正确 id 的，不要覆盖
        const curId = nbt.id && nbt.id.t === 'string' ? nbt.id.v : '';
        if (!curId) nbt.id = { t: 'string', v: blockEntityId(b.name) };
        // 结构里的方块实体坐标是「相对结构原点」的，不能写世界坐标
        nbt.x = { t: 'int', v: x - lo[0] };
        nbt.y = { t: 'int', v: y - lo[1] };
        nbt.z = { t: 'int', v: z - lo[2] };
        if (!nbt.isMovable) nbt.isMovable = { t: 'byte', v: 1 };
        if (!nbt.Findable) nbt.Findable = { t: 'byte', v: 0 };
        posData[String(i)] = { t: 'compound', v: { block_entity_data: { t: 'compound', v: nbt } } };
      }
    }
    if (fillAir) for (let i = 0; i < total; i++) if (layer0[i] === -1) layer0[i] = 0;

    const ents = this.entities.map((e) => {
      const nbt = Object.assign({}, e.nbt);
      if (!nbt.identifier) nbt.identifier = { t: 'string', v: e.identifier };
      nbt.Pos = { t: 'list', v: [0, 1, 2].map((k) => ({ t: 'float', v: e.pos[k] - lo[k] })) };
      return {
        t: 'compound', v: {
          identifier: { t: 'string', v: e.identifier },
          pos: { t: 'list', v: [0, 1, 2].map((k) => ({ t: 'float', v: e.pos[k] - lo[k] })) },
          nbt: { t: 'compound', v: nbt },
        }
      };
    });

    return {
      t: 'compound', v: {
        format_version: { t: 'int', v: 1 },
        size: { t: 'list', v: [{ t: 'int', v: sx }, { t: 'int', v: sy }, { t: 'int', v: sz }] },
        structure: {
          t: 'compound', v: {
            block_indices: {
              t: 'list', v: [
                { t: 'list', v: layer0.map((n) => ({ t: 'int', v: n })) },
                { t: 'list', v: new Array(total).fill(0).map(() => ({ t: 'int', v: -1 })) },
              ]
            },
            entities: { t: 'list', v: ents },
            palette: {
              t: 'compound', v: {
                default: {
                  t: 'compound', v: {
                    block_palette: {
                      t: 'list', v: palette.map((p) => ({
                        t: 'compound', v: {
                          name: { t: 'string', v: p.name },
                          states: { t: 'compound', v: p.states },
                          version: { t: 'int', v: p.version },
                        }
                      }))
                    },
                    block_position_data: { t: 'compound', v: posData },
                  }
                }
              }
            },
          }
        },
        structure_world_origin: { t: 'list', v: [{ t: 'int', v: 0 }, { t: 'int', v: 0 }, { t: 'int', v: 0 }] },
      }
    };
  }
}

/* ================= NBT 写出（小端、未压缩） ================= */
const TAGS = { byte: 1, short: 2, int: 3, long: 4, float: 5, double: 6, string: 8, list: 9, compound: 10, byte_array: 7, int_array: 11, long_array: 12 };

class Buf {
  constructor(n) {
    this.a = new Uint8Array(n || 4096);
    this.n = 0;
    this.dv = new DataView(this.a.buffer);
  }
  need(k) {
    if (this.n + k <= this.a.length) return;
    let cap = this.a.length * 2;
    while (cap < this.n + k) cap *= 2;
    const b = new Uint8Array(cap);
    b.set(this.a.subarray(0, this.n));
    this.a = b;
    this.dv = new DataView(b.buffer);
  }
  u8(v) { this.need(1); this.a[this.n++] = v & 255; }
  i8(v) { this.need(1); this.a[this.n++] = v & 255; }
  i16(v) { this.need(2); this.a[this.n++] = v & 255; this.a[this.n++] = (v >> 8) & 255; }
  i32(v) { this.need(4); for (let i = 0; i < 4; i++) this.a[this.n++] = (v >> (8 * i)) & 255; }
  i64(v) {
    this.need(8);
    if (Number.isSafeInteger(v)) {
      this.dv.setInt32(this.n, v % 4294967296 | 0, true);
      this.dv.setInt32(this.n + 4, Math.floor(v / 4294967296) | 0, true);
      this.n += 8;
      return;
    }
    let big = BigInt.asUintN(64, BigInt(Math.trunc(v)));
    for (let i = 0; i < 8; i++) { this.a[this.n++] = Number(big & 255n); big >>= 8n; }
  }
  f32(v) { this.need(4); this.dv.setFloat32(this.n, v, true); this.n += 4; }
  f64(v) { this.need(8); this.dv.setFloat64(this.n, v, true); this.n += 8; }
  str(s) {
    let bytes = s.length <= 40 ? STRCACHE.get(s) : undefined;
    if (bytes === undefined) {
      bytes = ENC.encode(s);
      if (s.length <= 40) { if (STRCACHE.size > 8192) STRCACHE.clear(); STRCACHE.set(s, bytes); }
    }
    if (bytes.length > 65535) throw new Error('字符串过长');
    this.i16(bytes.length);
    this.need(bytes.length);
    this.a.set(bytes, this.n); this.n += bytes.length;
  }
  bytes() { return this.a.subarray(0, this.n); }
}
const ENC = new TextEncoder();
const STRCACHE = new Map();

function tagId(v) { return TAGS[v.t]; }

function writePayload(buf, v, rec) {
  switch (v.t) {
    case 'byte': buf.i8(v.v); break;
    case 'short': buf.i16(v.v); break;
    case 'int': buf.i32(v.v); break;
    case 'long': buf.i64(v.v); break;
    case 'float': buf.f32(v.v); break;
    case 'double': buf.f64(v.v); break;
    case 'string': buf.str(v.v); break;
    case 'byte_array': buf.i32(v.v.length); v.v.forEach((x) => buf.i8(x)); break;
    case 'int_array': buf.i32(v.v.length); v.v.forEach((x) => buf.i32(x)); break;
    case 'long_array': buf.i32(v.v.length); v.v.forEach((x) => buf.i64(x)); break;
    case 'list': {
      if (!v.v.length) { buf.u8(0); buf.i32(0); break; }
      buf.u8(tagId(v.v[0])); buf.i32(v.v.length);
      for (let i = 0; i < v.v.length; i++) writePayload(buf, v.v[i], rec);
      break;
    }
    case 'compound': {
      for (const k in v.v) {
        const c = v.v[k];
        buf.u8(tagId(c)); buf.str(k);
        if (rec && (k === 'Occupants' || k === 'Items') && c.t === 'list') {
          const p0 = buf.n;
          writePayload(buf, c, rec);
          const span = buf.n - p0;
          const slot = k === 'Occupants' ? 'occ' : 'it';
          const cur = rec[slot];
          if (!cur || span > cur.span) rec[slot] = { pos: p0, end: buf.n, count: c.v.length, span };
          continue;
        }
        writePayload(buf, c, rec);
      }
      buf.u8(0);
      break;
    }
    default: throw new Error('未知 NBT 类型 ' + v.t);
  }
}

function writeNBT(root, name, rec) {
  const buf = new Buf(8192);
  buf.u8(tagId(root)); buf.str(name || ''); writePayload(buf, root, rec);
  return buf.bytes();
}

/* ================= ZIP（store，用于 .mcpack） ================= */
const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    t[i] = c >>> 0;
  }
  return t;
})();
function crc32(bytes) {
  let c = 0xFFFFFFFF;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}

function makeZip(files) {
  // files: [{name, data:Uint8Array}]
  const enc = new TextEncoder();
  const chunks = [];
  const central = [];
  let offset = 0;
  for (const f of files) {
    const nameBytes = enc.encode(f.name);
    const crc = crc32(f.data);
    const lh = new Uint8Array(30 + nameBytes.length);
    const dv = new DataView(lh.buffer);
    dv.setUint32(0, 0x04034b50, true);
    dv.setUint16(4, 20, true);
    dv.setUint16(6, 0x0800, true); // UTF-8
    dv.setUint16(8, 0, true);      // store
    dv.setUint16(10, 0, true); dv.setUint16(12, 0, true);
    dv.setUint32(14, crc, true);
    dv.setUint32(18, f.data.length, true);
    dv.setUint32(22, f.data.length, true);
    dv.setUint16(26, nameBytes.length, true);
    dv.setUint16(28, 0, true);
    lh.set(nameBytes, 30);
    chunks.push(lh, f.data);

    const ch = new Uint8Array(46 + nameBytes.length);
    const cv = new DataView(ch.buffer);
    cv.setUint32(0, 0x02014b50, true);
    cv.setUint16(4, 20, true); cv.setUint16(6, 20, true);
    cv.setUint16(8, 0x0800, true);
    cv.setUint16(10, 0, true);
    cv.setUint16(12, 0, true); cv.setUint16(14, 0, true);
    cv.setUint32(16, crc, true);
    cv.setUint32(20, f.data.length, true);
    cv.setUint32(24, f.data.length, true);
    cv.setUint16(28, nameBytes.length, true);
    cv.setUint16(30, 0, true); cv.setUint16(32, 0, true);
    cv.setUint16(34, 0, true); cv.setUint16(36, 0, true);
    cv.setUint32(38, 0, true);
    cv.setUint32(42, offset, true);
    ch.set(nameBytes, 46);
    central.push(ch);

    offset += lh.length + f.data.length;
  }
  const centralSize = central.reduce((a, b) => a + b.length, 0);
  const eocd = new Uint8Array(22);
  const ev = new DataView(eocd.buffer);
  ev.setUint32(0, 0x06054b50, true);
  ev.setUint16(8, files.length, true);
  ev.setUint16(10, files.length, true);
  ev.setUint32(12, centralSize, true);
  ev.setUint32(16, offset, true);
  const total = offset + centralSize + 22;
  const out = new Uint8Array(total);
  let p = 0;
  for (const c of chunks) { out.set(c, p); p += c.length; }
  for (const c of central) { out.set(c, p); p += c.length; }
  out.set(eocd, p);
  return out;
}

/* ================= 文本 -> 条目 ================= */
// 条目: {kind:'block'|'entity'|'item', id, states, nbt, pos:[x,y,z]|null, raw}
function splitTopLevel(text) {
  // 把整段文本切成条目块：命令行 / 顶层复合体 / @指令行
  const items = [];
  let i = 0;
  const n = text.length;
  while (i < n) {
    const c = text[i];
    if (' \t\r\n;,，、|'.includes(c)) { i++; continue; }
    if (c === '#' || (c === '/' && (text[i + 1] === '/' || text[i + 1] === '*'))) {
      while (i < n && text[i] !== '\n') i++;
      continue;
    }
    if (c === '[') {
      // 先找到配对的 ]，再判断是「列表值」还是「分节标题 [预设1]」
      let j = i, depth = 0, q = null;
      while (j < n) {
        const ch = text[j];
        if (q) { if (ch === '\\') j++; else if (ch === q) q = null; }
        else if (ch === '"' || ch === "'") q = ch;
        else if (ch === '[') depth++;
        else if (ch === ']') { depth--; if (depth === 0) { j++; break; } }
        j++;
      }
      const inner = text.slice(i + 1, j - 1);
      if (!/^\s*[BIL]\s*;/.test(inner) && inner.indexOf('{') === -1 && inner.indexOf('[') === -1) {
        i = j;  // 标题行，跳过
        continue;
      }
    }
    if (c === '{' || c === '[') {
      // 括号配平（跳过字符串）
      const start = i;
      let depth = 0, q = null;
      while (i < n) {
        const ch = text[i];
        if (q) {
          if (ch === '\\') i++;
          else if (ch === q) q = null;
        } else if (ch === '"' || ch === "'") q = ch;
        else if (ch === '{' || ch === '[') depth++;
        else if (ch === '}' || ch === ']') { depth--; if (depth === 0) { i++; break; } }
        i++;
      }
      items.push({ type: 'snbt', text: text.slice(start, i) });
      continue;
    }
    // 一行
    const start = i;
    while (i < n && text[i] !== '\n') i++;
    const line = text.slice(start, i).trim();
    if (line) items.push({ type: 'line', text: line });
  }
  return items;
}

function tokenizeLine(line) {
  // 按空格切分，但保留 {...} 整体
  const out = [];
  let cur = '';
  let depth = 0, q = null;
  for (const ch of line) {
    if (q) { cur += ch; if (ch === q) q = null; continue; }
    if (ch === '"' || ch === "'") { q = ch; cur += ch; continue; }
    if (ch === '{' || ch === '[') { depth++; cur += ch; continue; }
    if (ch === '}' || ch === ']') { depth--; cur += ch; continue; }
    if (!depth && /\s/.test(ch)) { if (cur) { out.push(cur); cur = ''; } continue; }
    cur += ch;
  }
  if (cur) out.push(cur);
  return out;
}

function parseCoord(tok, base) {
  if (tok == null) return null;
  tok = String(tok).trim();
  if (tok.startsWith('~')) {
    const rest = tok.slice(1);
    return { rel: true, v: rest === '' ? 0 : Number(rest) };
  }
  const v = Number(tok);
  return Number.isFinite(v) ? { rel: false, v } : null;
}

function collectNbtText(tokens, from) {
  let s = '';
  for (let i = from; i < tokens.length; i++) {
    const t = tokens[i];
    if (!s && t[0] === '{') s = t;
    else if (s) s += ' ' + t;
    else break;
  }
  return s || null;
}

/* 解析一条「指令/DSL/纯 SNBT」为条目列表 */
function parseLines(text, opts) {
  const entries = [];
  const warnings = [];
  const blocks = splitTopLevel(text);

  for (const it of blocks) {
    if (it.type === 'snbt') {
      let val;
      try { val = parseSNBT(it.text); } catch (e) { warnings.push('无法解析的 NBT：' + short(it.text, 60) + '（' + e.message + '）'); continue; }
      if (val.t === 'list') {
        for (const item of val.v) {
          const e = snbtToEntry(item, opts, warnings);
          if (e) entries.push(e);
        }
        continue;
      }
      const e = snbtToEntry(val, opts, warnings);
      if (e) entries.push(e);
      continue;
    }

    let line = it.text.trim();
    if (line.startsWith('/')) line = line.slice(1).trim();
    if (!line) continue;

    if (line.startsWith('@')) {
      const e = parseDirective(line, opts, warnings);
      if (e) entries.push(e);
      continue;
    }

    const tokens = tokenizeLine(line);
    const cmd = (tokens[0] || '').toLowerCase();

    if (cmd === 'setblock' || cmd === 'setblockdestroy' || cmd === 'setblock_keep') {
      const e = parseSetblock(tokens, opts, warnings);
      if (e) entries.push(e);
      continue;
    }
    if (cmd === 'summon') {
      const e = parseSummon(tokens, opts, warnings);
      if (e) entries.push(e);
      continue;
    }
    if (cmd === 'give') {
      const e = parseGive(tokens, opts, warnings);
      if (e) entries.push(e);
      continue;
    }
    if (cmd === 'fill') {
      const es = parseFill(tokens, opts, warnings);
      es.forEach((x) => entries.push(x));
      continue;
    }
    // 直接以 SNBT 开头但没有 {} 的情况：尝试当作 NBT 文本
    if (line.startsWith('{')) {
      try {
        const val = parseSNBT(line);
        const e = snbtToEntry(val, opts, warnings);
        if (e) entries.push(e);
      } catch (err) { warnings.push('无法解析：' + short(line, 50)); }
      continue;
    }
    if (/^\[.*\]$/.test(line) || (/[:：]/.test(line) && !/[{}]/.test(line))) continue;
    warnings.push('未识别的行：' + short(line, 60));
  }
  return { entries: mergeItemEntries(entries), warnings };
}


/* 单个物品不再一台箱子：每 27 件装进同一台箱子 */
function mergeItemEntries(entries) {
  const out = [];
  let box = null;
  for (const e of entries) {
    const list = e.kind === 'item' && e.nbt && e.nbt.Items && e.nbt.Items.t === 'list' ? e.nbt.Items : null;
    if (!list) { out.push(e); box = null; continue; }
    for (const it of list.v) {
      if (it.t !== 'compound') continue;
      if (!box || box.nbt.Items.v.length >= 27) {
        box = { kind: 'item', id: e.id, nbt: { Items: { t: 'list', v: [] } }, pos: null, itemOf: e.itemOf };
        // 原物品有自定义名字：写到方块实体 CustomName，拆下来还是这个名字
        const disp = e.nbt && e.nbt.display && e.nbt.display.t === 'compound' ? e.nbt.display.v : null;
        const nm = disp && disp.Name && disp.Name.t === 'string' ? disp.Name
                 : (e.nbt && e.nbt.CustomName && e.nbt.CustomName.t === 'string' ? e.nbt.CustomName : null);
        if (nm && nm.v) box.nbt.CustomName = { t: 'string', v: nm.v };
        out.push(box);
      }
      const c = Object.assign({}, it.v);
      c.Slot = { t: 'byte', v: box.nbt.Items.v.length };
      box.nbt.Items.v.push({ t: 'compound', v: c });
    }
    if (box && box.nbt.Items.v.length >= 27) box = null;
  }
  return out;
}

function short(s, n) { s = s.replace(/\s+/g, ' '); return s.length > n ? s.slice(0, n) + '…' : s; }

function strOf(tagV) { return tagV && tagV.t === 'string' ? tagV.v : undefined; }

/* 纯 NBT 复合体 -> 条目（自动判断 方块实体 / 实体 / 物品） */
function snbtToEntry(val, opts, warnings) {
  if (val.t !== 'compound') {
    warnings.push('跳过非复合标签：' + val.t);
    return null;
  }
  const d = val.v;
  const idTag = d.id || d.Identifier || d.identifier;
  const id = strOf(idTag);
  const isItem = (d.Count !== undefined && d.Name !== undefined) || (d.item !== undefined);
  const mode = opts.mode || 'auto';

  if (mode === 'block') {
    let name = opts.defaultBlock || 'minecraft:chest';
    if (id && !isItem) name = id;
    return { kind: 'block', id: normId(name), states: {}, nbt: d, pos: null };
  }
  if (mode === 'entity') {
    let name = opts.defaultEntity || 'minecraft:armor_stand';
    if (id && !isItem) name = id;
    const nbt = Object.assign({}, d);
    delete nbt.identifier; delete nbt.Identifier;
    return { kind: 'entity', id: normId(name), nbt, pos: null };
  }

  // auto
  if (!id && d.Items && d.Items.t === 'list') {
    return { kind: 'block', id: normId('minecraft:chest'), states: {}, nbt: { Items: normalizeItems(d.Items), CustomName: d.CustomName } , pos: null };
  }
  if (!id && d.Item) {
    return { kind: 'entity', id: 'minecraft:item', nbt: d, pos: null };
  }
  // 物品（有 Name + Count）：先判断「是不是装了东西的容器」，再决定摆方块还是装箱
  if (isItem) {
    const iname = strOf(d.Name) || '';
    const tag = d.tag && d.tag.t === 'compound' ? d.tag.v : {};
    const topItems = d.Items && d.Items.t === 'list' ? d.Items : null;
    const tagItems = tag.Items && tag.Items.t === 'list' ? tag.Items : null;
    const contents = (tagItems && tagItems.v.length) ? tagItems : (topItems && topItems.v.length ? topItems : null);

    /* ① 外面已经是容器方块（潜影盒 / 箱子 / 桶 / 漏斗…）：不管空不空都直接摆成这个方块，
          绝对不再往外面套一层箱子 */
    if (iname && isContainerBlockName(iname)) {
      const full = normId(iname);
      let states = {};
      const blk = d.Block && d.Block.t === 'compound' ? d.Block.v : null;
      if (blk && blk.states && blk.states.t === 'compound') states = blk.states.v;
      const nbt = {};
      const srcItems = contents || (topItems || tagItems || null);
      if (srcItems) nbt.Items = normalizeItems(srcItems);
      const disp = tag.display && tag.display.t === 'compound' ? tag.display.v : null;
      if (disp && disp.Name && disp.Name.t === 'string') nbt.CustomName = { t: 'string', v: disp.Name.v };
      else if (d.CustomName && d.CustomName.t === 'string') nbt.CustomName = { t: 'string', v: d.CustomName.v };
      for (const k in tag) {
        if (['Items', 'display', 'Block', 'id', 'x', 'y', 'z'].indexOf(k) >= 0) continue;
        nbt[k] = tag[k];
      }
      return { kind: 'block', id: full, states, nbt: Object.keys(nbt).length ? nbt : null, pos: null };
    }

    /* ② moving_block 里裹着容器：直接摆那个容器，不再套箱子 */
    if (iname && isNeverPlace(iname)) {
      const me = tag.movingEntity && tag.movingEntity.t === 'compound' ? tag.movingEntity.v : null;
      const mid = me ? strOf(me.id) : '';
      if (mid && isContainerBlockName(mid)) {
        const nbt = {};
        if (me.Items && me.Items.t === 'list') nbt.Items = normalizeItems(me.Items);
        const nm = me.CustomName && me.CustomName.t === 'string' ? me.CustomName.v
          : (tag.display && tag.display.t === 'compound' && tag.display.v.Name ? String(tag.display.v.Name.v) : '');
        if (nm) nbt.CustomName = { t: 'string', v: nm };
        return { kind: 'block', id: normId(mid), states: {}, nbt: Object.keys(nbt).length ? nbt : null, pos: null };
      }
    }

    if (iname && contents && isPlaceableBlock(iname)) {
      // 装了东西的潜影盒 / 箱子 / 熔炉…：原样摆成那个方块，内容与名字进方块实体
      const full = normId(iname);
      let states = {};
      const blk = d.Block && d.Block.t === 'compound' ? d.Block.v : null;
      if (blk && blk.states && blk.states.t === 'compound') states = blk.states.v;
      const nbt = {};
      nbt.Items = normalizeItems(contents);
      const disp = tag.display && tag.display.t === 'compound' ? tag.display.v : null;
      if (disp && disp.Name && disp.Name.t === 'string') nbt.CustomName = { t: 'string', v: disp.Name.v };
      else if (d.CustomName && d.CustomName.t === 'string') nbt.CustomName = { t: 'string', v: d.CustomName.v };
      for (const k in tag) {
        if (['Items', 'display', 'Block', 'id', 'x', 'y', 'z'].indexOf(k) >= 0) continue;
        nbt[k] = tag[k];
      }
      return { kind: 'block', id: full, states, nbt, pos: null };
    }
    // 空壳物品（只有名字/没有内容）：统一装进箱子，27 件一箱
    const src = Object.assign({}, d);
    delete src.id;
    if (topItems) delete src.Items;
    if (src.tag && src.tag.t === 'compound') {
      const tg = Object.assign({}, src.tag.v);
      if (tg.Items && tg.Items.t === 'list' && tg.Items.v.length === 0) delete tg.Items;
      src.tag = { t: 'compound', v: tg };
    }
    const it = itemFrom(src);
    if (opts.itemMode === 'drop') return { kind: 'entity', id: 'minecraft:item', nbt: { Item: it }, pos: null, itemOf: strOf(d.Name) };
    return { kind: 'item', id: normId(opts.defaultItemBlock || 'minecraft:chest'), nbt: { Items: normalizeItems({ t: 'list', v: [it] }) }, pos: null, itemOf: strOf(d.Name) };
  }
  if (id && isBlockEntityId(id)) {
    const nbt = Object.assign({}, d); delete nbt.id;
    return { kind: 'block', id: normId(id), states: {}, nbt, pos: null };
  }
  if (id && !isBlockEntityId(id)) {
    const nbt = Object.assign({}, d); delete nbt.identifier; delete nbt.Identifier; delete nbt.id;
    return { kind: 'entity', id: normId(id), nbt, pos: null };
  }
  // 没有 id：按用户选择的兜底方式
  const behavior = opts.noIdBehavior || 'chest';
  if (behavior === 'chest' && opts.itemMode === 'drop') {
    return { kind: 'entity', id: 'minecraft:item', nbt: { Item: { t: 'compound', v: d } }, pos: null };
  }
  if (behavior === 'chest') {
    return { kind: 'item', id: normId(opts.defaultItemBlock || 'minecraft:chest'), nbt: { Items: normalizeItems({ t: 'list', v: [{ t: 'compound', v: d }] }) }, pos: null, itemOf: strOf(d.Name) };
  }
  if (behavior === 'entity') {
    return { kind: 'entity', id: normId(opts.defaultEntity || 'minecraft:armor_stand'), nbt: d, pos: null };
  }
  if (behavior === 'block') {
    return { kind: 'block', id: normId(opts.defaultBlock || 'minecraft:chest'), states: {}, nbt: d, pos: null };
  }
  warnings.push('缺少 id，已跳过：' + short(JSON.stringify(Object.keys(d)), 40));
  return null;
}

function normalizeItems(list) {
  const out = { t: 'list', v: [] };
  list.v.forEach((it, i) => {
    if (it.t !== 'compound') return;
    const c = Object.assign({}, it.v);
    if (!c.Slot) c.Slot = { t: 'byte', v: i };
    if (!c.Count) c.Count = { t: 'byte', v: 1 };
    if (!c.Damage) c.Damage = { t: 'short', v: 0 };
    // 物品自带的 Block 组件如果和物品本身对不上（常见于作弊文本里的 moving_block），会让物品变成未知物品，直接丢掉
    const blk = c.Block && c.Block.t === 'compound' ? c.Block.v : null;
    if (blk && blk.name && c.Name && String(blk.name.v) !== String(c.Name.v)) delete c.Block;
    out.v.push({ t: 'compound', v: c });
  });
  return out;
}

function itemFrom(d) {
  const item = Object.assign({ Count: { t: 'byte', v: 1 }, Slot: { t: 'byte', v: 0 } }, d);
  if (!item.Name && item.id) item.Name = item.id;
  delete item.id;
  return { t: 'compound', v: item };
}

function parseDirective(line, opts, warnings) {
  // @block <id> [x y z] {nbt}
  // @entity <id> [x y z] {nbt}
  // @item <id> [x y z] {itemNbt}
  const sp = line.indexOf(' ');
  const kind = line.slice(1, sp === -1 ? undefined : sp).toLowerCase();
  const rest = tokenizeLine(sp === -1 ? '' : line.slice(sp + 1));
  if (!rest.length) { warnings.push('指令为空：' + short(line, 40)); return null; }
  const id = rest[0];
  const nums = [];
  let k = 1;
  while (k < rest.length && nums.length < 3 && /^[~\-+.\d]/.test(rest[k])) { nums.push(rest[k]); k++; }
  const nbtText = collectNbtText(rest, k);
  let nbt = {};
  if (nbtText) {
    try { nbt = parseSNBT(nbtText).v; } catch (e) { warnings.push('NBT 解析失败：' + e.message); return null; }
  }
  let pos = null, rel = false;
  if (nums.length === 3) {
    pos = nums.map((t) => Number(t.replace('~', '')));
    rel = nums.some((t) => t.startsWith('~'));
  }
  if (kind === 'entity') return { kind: 'entity', id: normId(id), nbt, pos, rel };
  if (kind === 'item') {
    const it = itemFrom(nbt);
    if (opts.itemMode === 'drop') return { kind: 'entity', id: 'minecraft:item', nbt: { Item: it }, pos, itemOf: strOf(nbt.Name) };
    return { kind: 'item', id: normId(opts.defaultItemBlock || 'minecraft:chest'), nbt: { Items: normalizeItems({ t: 'list', v: [it] }) }, pos, itemOf: strOf(nbt.Name) };
  }
  return { kind: 'block', id: normId(id), states: {}, nbt, pos, rel };
}

function parseSetblock(tokens, opts, warnings) {
  if (tokens.length < 5) { warnings.push('setblock 参数不足'); return null; }
  const pos = tokens.slice(1, 4).map((t) => parseCoord(t));
  if (pos.some((p) => p === null)) { warnings.push('setblock 坐标无效'); return null; }
  const blockTok = tokens[4];
  const parsed = parseBlockToken(blockTok);
  const id = parsed.id;
  const states = parsed.states;
  let nbtFrom = 5;
  // 方块状态可能与 ID 分成两个 token：minecraft:chest ["facing"=2] {...}
  if (tokens[5] && tokens[5][0] === '[') {
    Object.assign(states, parseStates(tokens[5].replace(/^\[|\]$/g, '')));
    nbtFrom = 6;
  }
  const nbtText = collectNbtText(tokens, nbtFrom);
  let nbt = null;
  if (nbtText) {
    try { const v = parseSNBT(nbtText); nbt = v.t === 'compound' ? v.v : null; }
    catch (e) { warnings.push('方块 NBT 解析失败：' + e.message); }
  }
  return { kind: 'block', id: normId(id), states, nbt, pos: pos.map((p) => p.v), rel: pos.some((p) => p.rel) };
}

function parseStates(inner) {
  const states = {};
  if (!inner) return states;
  // 按逗号切，但跳过引号内的逗号
  const parts = [];
  let cur = '', q = null;
  for (const ch of inner) {
    if (q) { cur += ch; if (ch === q) q = null; continue; }
    if (ch === '"' || ch === "'") { q = ch; cur += ch; continue; }
    if (ch === ',') { parts.push(cur); cur = ''; continue; }
    cur += ch;
  }
  if (cur.trim()) parts.push(cur);
  for (const part of parts) {
    const eq = part.indexOf('=');
    if (eq === -1) continue;
    const key = part.slice(0, eq).trim().replace(/^["']|["']$/g, '');
    let val = part.slice(eq + 1).trim().replace(/^["']|["']$/g, '');
    if (/^-?\d+(\.\d+)?$/.test(val)) val = Number(val);
    else if (val === 'true' || val === 'false') val = val === 'true' ? { t: 'byte', v: 1 } : { t: 'byte', v: 0 };
    states[key] = val;
  }
  return states;
}

function parseBlockToken(tok) {
  // minecraft:chest["facing"=2] / chest [facing=2]
  const m = /^([A-Za-z0-9_:.\-]+)\s*(?:\[(.*)\])?$/.exec(tok.trim());
  if (!m) return { id: tok, states: {} };
  return { id: m[1], states: parseStates(m[2]) };
}

function parseSummon(tokens, opts, warnings) {
  if (tokens.length < 2) { warnings.push('summon 参数不足'); return null; }
  const id = tokens[1];
  let pos = null, rel = false, rest = 2;
  if (tokens.length >= 5) {
    const p = tokens.slice(2, 5).map((t) => parseCoord(t));
    if (!p.some((x) => x === null)) { pos = p.map((x) => x.v); rel = p.some((x) => x.rel); rest = 5; }
  }
  const nbtText = collectNbtText(tokens, rest);
  let nbt = {};
  if (nbtText) {
    try { nbt = parseSNBT(nbtText).v; } catch (e) { warnings.push('实体 NBT 解析失败：' + e.message); }
  }
  delete nbt.identifier;
  return { kind: 'entity', id: normId(id), nbt, pos, rel };
}

function parseGive(tokens, opts, warnings) {
  if (tokens.length < 2) { warnings.push('give 参数不足'); return null; }
  const name = tokens[1];
  let count = 1;
  let nbt = {};
  for (let i = 2; i < tokens.length; i++) {
    const t = tokens[i];
    if (/^\d+$/.test(t)) { count = parseInt(t, 10); continue; }
    if (t.startsWith('{')) {
      try { nbt = parseSNBT(tokens.slice(i).join(' ')).v; } catch (e) { warnings.push('give NBT 解析失败：' + e.message); }
      break;
    }
  }
  const item = Object.assign({}, nbt);
  item.Name = { t: 'string', v: normId(name) };
  item.Count = { t: 'byte', v: Math.max(1, Math.min(255, count)) };
  if (opts.itemMode === 'drop') return { kind: 'entity', id: 'minecraft:item', nbt: { Item: { t: 'compound', v: item } }, pos: null, itemOf: normId(name) };
  return { kind: 'item', id: normId(opts.defaultItemBlock || 'minecraft:chest'), nbt: { Items: normalizeItems({ t: 'list', v: [{ t: 'compound', v: item }] }) }, pos: null, itemOf: normId(name) };
}

function parseFill(tokens, opts, warnings) {
  const out = [];
  if (tokens.length < 8) { warnings.push('fill 参数不足'); return out; }
  const a = tokens.slice(1, 4).map((t) => parseCoord(t));
  const b = tokens.slice(4, 7).map((t) => parseCoord(t));
  if (a.some((x) => !x) || b.some((x) => !x)) { warnings.push('fill 坐标无效'); return out; }
  const { id, states } = parseBlockToken(tokens[7]);
  const x0 = Math.min(a[0].v, b[0].v), x1 = Math.max(a[0].v, b[0].v);
  const y0 = Math.min(a[1].v, b[1].v), y1 = Math.max(a[1].v, b[1].v);
  const z0 = Math.min(a[2].v, b[2].v), z1 = Math.max(a[2].v, b[2].v);
  const vol = (x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1);
  if (vol > 4096) { warnings.push('fill 区域过大（' + vol + ' 格），已跳过'); return out; }
  const rel = a.concat(b).some((p) => p.rel);
  for (let x = x0; x <= x1; x++) for (let y = y0; y <= y1; y++) for (let z = z0; z <= z1; z++)
    out.push({ kind: 'block', id: normId(id), states: Object.assign({}, states), nbt: null, pos: [x, y, z], rel, batch: true });
  return out;
}

/* ================= 条目 -> 结构（自动排列） ================= */
function isAbs(e) {
  return Array.isArray(e.pos) && e.pos.length === 3 && !e.rel && e.pos.every((n) => n != null && !Number.isNaN(n));
}

function buildStructure(entries, opts) {
  const st = new Structure();
  st.padUp = true;
  const spacing = Math.max(0, Math.min(16, opts.spacing ?? 1));
  const cols = Math.max(1, Math.min(64, opts.cols ?? 8));
  const used = new Set();
  const cell = (k) => [(k % cols) * (1 + spacing), 0, Math.floor(k / cols) * (1 + spacing)];
  const markUsed = (pos) => used.add(Math.floor(pos[0]) + ',' + Math.floor(pos[1]) + ',' + Math.floor(pos[2]));

  // 先占用显式坐标，避免自动排列撞上去
  for (const e of entries) if (isAbs(e)) markUsed(e.pos);

  let autoIndex = 0;
  const nextCell = () => {
    let p;
    do { p = cell(autoIndex++); } while (used.has(p.join(',')));
    return p;
  };

  for (const e of entries) {
    const abs = isAbs(e);
    let p;
    if (abs) p = e.pos.map((n) => Number(n));
    else p = nextCell();
    markUsed(abs ? p : [p[0], 0, p[2]]);

    if (e.kind === 'entity') {
      st.addEntity(e.id, [abs ? p[0] : p[0] + 0.5, abs ? p[1] : p[1], abs ? p[2] : p[2] + 0.5], e.nbt);
    } else {
      st.setBlock(Math.round(p[0]), Math.round(p[1]), Math.round(p[2]), e.id, e.states, e.nbt);
    }
  }
  return st;
}


/* ================= 结构 NBT 文本 → Structure（1:1 还原） ================= */
function looksLikeStructure(v) {
  if (!v || v.t !== 'compound') return false;
  const d = v.v;
  const sz = d.size, st = d.structure;
  if (!sz || sz.t !== 'list' || sz.v.length !== 3) return false;
  if (!st || st.t !== 'compound') return false;
  const bi = st.v.block_indices;
  return !!bi && (bi.t === 'list' || bi.t === 'int_array');
}
function arrayAt(layer, i) {
  if (!layer) return -1;
  if (layer.t === 'list') { const x = layer.v[i]; return x ? x.v : -1; }
  if (layer.t === 'int_array' || layer.t === 'byte_array') { const x = layer.v[i]; return x === undefined ? -1 : x; }
  return -1;
}
function structureFromNBTText(root) {
  const d = root.v;
  const sx = d.size.v[0].v, sy = d.size.v[1].v, sz = d.size.v[2].v;
  if (!(sx > 0 && sy > 0 && sz > 0)) return null;
  const st = d.structure.v;
  let bi = st.block_indices;
  let layer0 = bi.t === 'list' ? bi.v[0] : bi;
  if (!layer0) return null;
  const palC = st.palette;
  const palDef = palC ? (palC.t === 'compound' && palC.v['default'] && palC.v['default'].t === 'compound' ? palC.v['default'].v : palC.v) : null;
  const bpal = palDef && palDef.block_palette && palDef.block_palette.t === 'list' ? palDef.block_palette.v : null;
  if (!bpal) return null;

  const S = new Structure();
  const total = sx * sy * sz;
  const slotX = sy * sz;
  for (let p = 0; p < total; p++) {
    const vi = arrayAt(layer0, p);
    if (vi < 0 || vi >= bpal.length) continue;
    const pe = bpal[vi];
    if (!pe || pe.t !== 'compound') continue;
    const nm = strOf(pe.v.name);
    if (!nm || nm === 'minecraft:air' || nm === 'minecraft:structure_void') continue;
    const x = Math.floor(p / slotX), rem = p % slotX;
    const y = Math.floor(rem / sz), z = rem % sz;
    let states = {};
    if (pe.v.states && pe.v.states.t === 'compound') states = Object.assign({}, pe.v.states.v);
    S.setBlock(x, y, z, nm, states, null);
  }
  // 方块实体：箱子内容、牌子文字、命令方块指令…原样保留
  const bpd = palDef ? palDef.block_position_data : null;
  if (bpd && bpd.t === 'compound') {
    for (const key in bpd.v) {
      const wrap = bpd.v[key];
      if (!wrap || wrap.t !== 'compound') continue;
      const be = wrap.v.block_entity_data;
      if (!be || be.t !== 'compound') continue;
      const p = parseInt(key, 10);
      if (!(p >= 0 && p < total)) continue;
      const x = Math.floor(p / slotX), rem = p % slotX;
      const y = Math.floor(rem / sz), z = rem % sz;
      const hit = S.blocks.get(S.key(x, y, z));
      if (hit) hit.nbt = be.v;
    }
  }
  // 实体
  const ents = st.entities;
  if (ents && ents.t === 'list') {
    for (const en of ents.v) {
      if (!en || en.t !== 'compound') continue;
      const e = en.v;
      let id = strOf(e.identifier);
      const nb = e.nbt && e.nbt.t === 'compound' ? e.nbt.v : {};
      if (!id) id = strOf(nb.identifier);
      if (!id) continue;
      let pos = [0, 0, 0];
      if (e.pos && e.pos.t === 'list' && e.pos.v.length >= 3) pos = e.pos.v.slice(0, 3).map((t) => Number(t.v));
      S.addEntity(id, pos, nb);
    }
  }
  if (S.blocks.size || S.entities.length) { S.fixedSize = [sx, sy, sz]; return S; }
  return null;
}
function structureTextToStructure(text) {
  if (!text) return null;
  let t = text.replace(/^[\s\uFEFF]+/, '');
  if (t[0] !== '{') {
    const b = t.indexOf('{');
    if (b < 0 || b > 256) return null;
    t = t.slice(b);
  }
  let depth = 0, q = null, end = 0;
  for (let i = 0; i < t.length; i++) {
    const c = t[i];
    if (q) { if (c === '\\') { i++; continue; } if (c === q) q = null; }
    else if (c === '"' || c === "'") q = c;
    else if (c === '{') depth++;
    else if (c === '}') { depth--; if (!depth) { end = i + 1; break; } }
  }
  if (!end) return null;
  let root;
  try { root = parseSNBT(t.slice(0, end)); } catch (e) { return null; }
  if (!looksLikeStructure(root)) return null;
  return structureFromNBTText(root);
}


/* ================= 读 .mcstructure（小端 NBT）与 SNBT 文本导出 ================= */
function readNBT(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let p = 0;
  const dec = new TextDecoder('utf-8');
  const rdStr = () => {
    if (p + 2 > dv.byteLength) throw new Error('数据不完整');
    const len = dv.getUint16(p, true); p += 2;
    if (p + len > dv.byteLength) throw new Error('数据不完整');
    const out = dec.decode(new Uint8Array(bytes.buffer, bytes.byteOffset + p, len));
    p += len;
    return out;
  };
  const payload = (type) => {
    switch (type) {
      case 1: { const v = dv.getInt8(p); p += 1; return { t: 'byte', v }; }
      case 2: { const v = dv.getInt16(p, true); p += 2; return { t: 'short', v }; }
      case 3: { const v = dv.getInt32(p, true); p += 4; return { t: 'int', v }; }
      case 4: { const v = Number(dv.getBigInt64(p, true)); p += 8; return { t: 'long', v }; }
      case 5: { const v = dv.getFloat32(p, true); p += 4; return { t: 'float', v }; }
      case 6: { const v = dv.getFloat64(p, true); p += 8; return { t: 'double', v }; }
      case 7: { const n = dv.getInt32(p, true); p += 4; const a = []; for (let k = 0; k < n; k++) { a.push(dv.getInt8(p)); p += 1; } return { t: 'byte_array', v: a }; }
      case 8: return { t: 'string', v: rdStr() };
      case 9: {
        const it = dv.getUint8(p); p += 1;
        const n = dv.getInt32(p, true); p += 4;
        if (n < 0 || n > 20000000) throw new Error('列表长度异常');
        const a = [];
        for (let k = 0; k < n; k++) a.push(payload(it));
        return { t: 'list', v: a };
      }
      case 10: {
        const o = {};
        for (;;) {
          const tt = dv.getUint8(p); p += 1;
          if (tt === 0) break;
          const k = rdStr();
          o[k] = payload(tt);
        }
        return { t: 'compound', v: o };
      }
      case 11: { const n = dv.getInt32(p, true); p += 4; const a = []; for (let k = 0; k < n; k++) { a.push(dv.getInt32(p, true)); p += 4; } return { t: 'int_array', v: a }; }
      case 12: { const n = dv.getInt32(p, true); p += 4; const a = []; for (let k = 0; k < n; k++) { a.push(Number(dv.getBigInt64(p, true))); p += 8; } return { t: 'long_array', v: a }; }
      default: throw new Error('未知标签类型 ' + type);
    }
  };
  const type = dv.getUint8(p); p += 1;
  const name = rdStr();
  if (type !== 10) throw new Error('根不是复合标签，不是结构文件');
  const tag = payload(10);
  return { name, tag };
}

function fmtNum(x, prec) {
  if (!isFinite(x)) return '0';
  let s = Number(x).toPrecision(prec);
  if (s.indexOf('e') < 0 && s.indexOf('E') < 0) {
    if (s.indexOf('.') >= 0) s = s.replace(/0+$/, '').replace(/\.$/, '');
    if (s.indexOf('.') < 0) s += '.0';
  }
  return s;
}

function snbtQuoteStr(str) {
  // 换行原样输出：和原始 NBT 字节一致，任何解析器回读都不失真
  return '"' + String(str).replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"';
}

function tagToSNBT(tag, indent) {
  indent = indent || 0;
  const pad = (n) => '  '.repeat(n);
  switch (tag.t) {
    case 'byte': return String(tag.v) + 'b';
    case 'short': return String(tag.v) + 's';
    case 'int': return String(tag.v);
    case 'long': return String(tag.v) + 'L';
    case 'float': return fmtNum(tag.v, 9) + 'f';
    case 'double': return fmtNum(tag.v, 17) + 'd';
    case 'string': return snbtQuoteStr(tag.v);
    case 'list':
      if (!tag.v.length) return '[]';
      return '[\n' + tag.v.map((x) => pad(indent + 1) + tagToSNBT(x, indent + 1)).join(',\n') + '\n' + pad(indent) + ']';
    case 'compound': {
      const ks = Object.keys(tag.v);
      if (!ks.length) return '{}';
      return '{\n' + ks.map((k) => pad(indent + 1) + snbtQuoteStr(k) + ': ' + tagToSNBT(tag.v[k], indent + 1)).join(',\n') + '\n' + pad(indent) + '}';
    }
    case 'byte_array': return '[B;' + tag.v.map((x) => x + 'b').join(',') + ']';
    case 'int_array': return '[I;' + tag.v.map((x) => x).join(',') + ']';
    case 'long_array': return '[L;' + tag.v.map((x) => x + 'L').join(',') + ']';
    default: return '0b';
  }
}

/* 导出接口（Node 测试用） */
if (typeof module !== 'undefined') {
  module.exports = { parseSNBT, Parser, Structure, writeNBT, makeZip, parseLines, buildStructure, normId, isBlockEntityId, structureTextToStructure, mergeItemEntries, isPlaceableBlock, readNBT, tagToSNBT };
}
