import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { RoomEnvironment } from 'three/addons/environments/RoomEnvironment.js';

const $ = (s) => document.querySelector(s);
const api = (p) => fetch('/api/' + p).then(async (r) => { if (!r.ok) throw new Error((await r.json()).error || r.status); return r; });
const fmtSize = (n) => n > 1e6 ? (n / 1e6).toFixed(1) + ' MB' : n > 1e3 ? (n / 1e3).toFixed(0) + ' KB' : n + ' B';

const PAINT_LABEL = {
  paint_bodyshell: 'Carroceria', paint_chassis: 'Chassi', paint_wheel: 'Rodas', paint_barsfront: 'Barras dianteiras',
  paint_barsback: 'Barras traseiras', paint_barsside: 'Barras laterais', paint_barsroof: 'Barras do teto',
  paint_barsengine: 'Barras do motor', paint_lightsf: 'Farol', paint_swingarm: 'Braço oscilante',
};
const SLOT_LABEL = { body_shell: 'Carroceria', wheel: 'Rodas', boost_bottles: 'Garrafas de boost', bars_roof: 'Barras do teto',
  bars_f: 'Barras dianteiras', bars_b: 'Barras traseiras', bars_side: 'Barras laterais', swingarm: 'Braço oscilante',
  lights_f: 'Farol', bars_engine: 'Barras do motor' };
const SWAP_SLOTS = ['body_shell', 'wheel', 'boost_bottles', 'bars_roof', 'bars_f', 'bars_b', 'bars_side', 'swingarm', 'lights_f', 'bars_engine'];
const PAINT_KEY = { body_shell: 'paint_bodyshell', mudguard: 'paint_bodyshell', forks_t_shell: 'paint_bodyshell', forks_b_shell: 'paint_bodyshell',
  wheel: 'paint_wheel', boost_bottles: 'paint_chassis', bars_roof: 'paint_barsroof', bars_f: 'paint_barsfront', bars_b: 'paint_barsback',
  bars_side: 'paint_barsside', swingarm: 'paint_swingarm', lights_f: 'paint_lightsf', bars_engine: 'paint_barsengine', chassis: 'paint_chassis', '': 'paint_chassis' };

// ------------------------------------------------------------------ three.js scene
const view = $('#view');
const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.0;
view.appendChild(renderer.domElement);
const scene = new THREE.Scene();
scene.background = new THREE.Color(0x20242b);
const pmrem = new THREE.PMREMGenerator(renderer);
scene.environment = pmrem.fromScene(new RoomEnvironment(renderer), 0.04).texture;
const camera = new THREE.PerspectiveCamera(40, 1, 0.01, 500);
camera.position.set(4, 2, 5);
const controls = new OrbitControls(camera, renderer.domElement);
controls.enableDamping = true;
const sun = new THREE.DirectionalLight(0xffffff, 2.2);
sun.position.set(3, 6, 2);
scene.add(sun, new THREE.HemisphereLight(0xdde6ff, 0x202020, 0.4));
const grid = new THREE.GridHelper(20, 40, 0x444a55, 0x2c3038);
scene.add(grid);
let root = new THREE.Group();
scene.add(root);

function resize() {
  const r = view.getBoundingClientRect();
  renderer.setSize(r.width, r.height, false);
  renderer.domElement.style.width = r.width + 'px';
  renderer.domElement.style.height = r.height + 'px';
  camera.aspect = r.width / Math.max(1, r.height);
  camera.updateProjectionMatrix();
}
new ResizeObserver(resize).observe(view);
renderer.setAnimationLoop(() => {
  if ($('#spin').checked) root.rotation.y += 0.004;
  controls.update();
  renderer.render(scene, camera);
});

function frame(obj) {
  const box = new THREE.Box3().setFromObject(obj);
  if (box.isEmpty()) return;
  const c = box.getCenter(new THREE.Vector3()), s = box.getSize(new THREE.Vector3()).length();
  grid.position.y = box.min.y;
  controls.target.copy(c);
  camera.position.copy(c).add(new THREE.Vector3(0.75, 0.35, 0.9).normalize().multiplyScalar(s * 1.15));
  camera.near = s / 200; camera.far = s * 50; camera.updateProjectionMatrix();
}
$('#resetCam').onclick = () => frame(root);

// ------------------------------------------------------------------ textures & materials
const texLoader = new THREE.TextureLoader();
const texCache = new Map();
function tex(path, srgb = true) {
  const k = path + srgb;
  if (!texCache.has(k)) {
    const t = texLoader.load('/api/texture.png?max=2048&path=' + encodeURIComponent(path));
    t.flipY = false;
    t.wrapS = t.wrapT = THREE.RepeatWrapping;
    t.colorSpace = srgb ? THREE.SRGBColorSpace : THREE.NoColorSpace;
    t.anisotropy = 8;
    texCache.set(k, t);
  }
  return texCache.get(k);
}

let paints = {};
const state = { kind: null, name: null, vdef: null, saved: null, meta: null, mats: new Map() };

function paintFor(category) {
  const key = PAINT_KEY[category] ?? 'paint_chassis';
  const arr = state.vdef?.[key];
  return arr ? paints[arr[0]] : null;
}
window.ov = { scene, state, camera, controls, renderer, get root() { return root; } };
// car_paint json: baseColour + metallicColour (flake tint, the visible colour of 'met' paints), linear
function paintRGB(cp) {
  const b = cp.baseColour, f = cp.metallicColour || [0, 0, 0];
  return [0, 1, 2].map((i) => Math.min(1, b[i] + f[i]));
}
function applyPaint(m, cp) {
  if (!cp) return;
  m.color.setRGB(...paintRGB(cp));
  m.metalness = cp.metallicness ?? 0;
  m.roughness = 0.18 + 0.82 * (cp.roughness ?? 0.3);
  m.clearcoat = cp.metallicness > 0.5 ? 0.2 : 0.8;
  m.clearcoatRoughness = 0.08;
}
function colorTex(o) {
  return o.textures.find((t) => t.endsWith('_c.gtx') && !t.includes('thin_film') && !t.includes('blank'));
}
// Approximation of the game's materials (the real shaders mix 4 paint slots with masks; see README)
function makeMaterial(o) {
  const tpl = o.template || '';
  const m = new THREE.MeshPhysicalMaterial({ color: 0x9a9a9a, roughness: 0.5, metalness: 0.0, side: THREE.FrontSide });
  const bodyTpl = tpl.startsWith('body_paint') || tpl.startsWith('body_fibre');
  const painted = bodyTpl || tpl.startsWith('metal_paint') || tpl.startsWith('metal_painted') || tpl === 'wheel';
  if (state.kind === 'vehicle' && painted) {
    applyPaint(m, paintFor(o.category));
    if (tpl.startsWith('body_paint') && state.vdef?._livery_texture && $('#showLivery').checked) {
      // livery = decals with alpha over the base paint: rgb = mix(paint, livery.rgb, livery.a)
      m.map = tex(state.vdef._livery_texture);
      m.onBeforeCompile = (sh) => {
        sh.fragmentShader = sh.fragmentShader.replace('#include <map_fragment>',
          '#ifdef USE_MAP\n vec4 lv = texture2D( map, vMapUv );\n diffuseColor.rgb = mix( diffuseColor.rgb, lv.rgb, lv.a );\n#endif');
      };
      m.customProgramCacheKey = () => 'livery';
    }
  } else if (tpl.startsWith('tyre')) {
    m.color.setRGB(0.02, 0.02, 0.02); m.roughness = 0.85;
  } else if (tpl.startsWith('carbon')) {
    m.color.setRGB(0.012, 0.012, 0.014); m.roughness = 0.2; m.clearcoat = 1;
  } else {
    const c = colorTex(o);
    if (c) { m.map = tex(c); m.color.setRGB(1, 1, 1); }
    if (tpl.startsWith('alpha') || tpl.includes('glass')) { m.alphaTest = 0.5; m.transparent = false; }
    if (tpl.includes('glass') || tpl.includes('window')) { m.transparent = true; m.opacity = 0.35; }
  }
  m.envMapIntensity = 0.45;
  m.wireframe = $('#wire').checked;
  return m;
}
function refreshMaterials() {
  root.traverse((n) => { if (n.isMesh) { n.material.dispose(); n.material = makeMaterial(n.userData.o); } });
}

// ------------------------------------------------------------------ mesh loading
async function loadMeshes(metaUrl, binUrl, label) {
  status('Carregando ' + label + '…');
  const t0 = performance.now();
  const [meta, bin] = await Promise.all([api(metaUrl).then((r) => r.json()), api(binUrl).then((r) => r.arrayBuffer())]);
  const g = new THREE.Group();
  let tris = 0;
  for (const o of meta.objects) {
    // engine space is left-handed (D3D, clockwise front faces): mirroring Z alone gives three.js' right-handed CCW
    const geo = new THREE.BufferGeometry();
    const pos = new Float32Array(bin, o.pos[0], o.pos[1]);
    for (let i = 2; i < pos.length; i += 3) pos[i] = -pos[i];
    geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    if (o.nrm) {
      const nrm = new Float32Array(bin, o.nrm[0], o.nrm[1]);
      for (let i = 2; i < nrm.length; i += 3) nrm[i] = -nrm[i];
      geo.setAttribute('normal', new THREE.BufferAttribute(nrm, 3));
    }
    if (o.uv) geo.setAttribute('uv', new THREE.BufferAttribute(new Float32Array(bin, o.uv[0], o.uv[1]), 2));
    const idx = new Uint32Array(bin, o.idx[0], o.idx[1]);
    geo.setIndex(new THREE.BufferAttribute(idx, 1));
    if (!o.nrm) geo.computeVertexNormals();
    const mesh = new THREE.Mesh(geo, null);
    mesh.userData.o = o;
    mesh.material = makeMaterial(o);
    mesh.name = o.name;
    g.add(mesh);
    tris += o.tris;
  }
  root.traverse((n) => { if (n.isMesh) { n.geometry.dispose(); n.material.dispose(); } });
  scene.remove(root);
  root = new THREE.Group();
  root.add(g);
  scene.add(root);
  state.meta = meta;
  $('#hud').textContent = `${label} · ${meta.objects.length} partes · ${tris.toLocaleString('pt-BR')} triângulos · ${fmtSize(meta.bytes)}`;
  status('Pronto (' + ((performance.now() - t0) / 1000).toFixed(1) + ' s)');
  return g;
}

function status(t) { $('#status').textContent = t; }
function lod() { return $('#lod').value; }

async function openModel(path) {
  state.kind = 'model'; state.name = path; state.vdef = null;
  $('#right').hidden = true;
  hideOverlay();
  const q = 'path=' + encodeURIComponent(path) + '&lod=' + lod();
  await loadMeshes('model?' + q, 'model.bin?' + q, path.split('/').pop());
  frame(root);
}

let lastSwaps = null;
async function openVehicle(name, keepCamera = false) {
  if (state.name !== name || state.kind !== 'vehicle') {
    const vd = await api('vehicledef?name=' + encodeURIComponent(name)).then((r) => r.json());
    state.vdef = vd; state.saved = JSON.stringify(strip(vd));
  }
  state.kind = 'vehicle'; state.name = name;
  hideOverlay();
  renderRight();
  await reloadVehicleGeometry();
  if (!keepCamera) frame(root);
  document.querySelectorAll('#vlist li').forEach((li) => li.classList.toggle('sel', li.dataset.name === name));
}
async function reloadVehicleGeometry() {
  const q = 'name=' + encodeURIComponent(state.name) + '&lod=' + lod() + '&vdef=' + encodeURIComponent(JSON.stringify(strip(state.vdef)));
  lastSwaps = JSON.stringify(state.vdef.swaps);
  await loadMeshes('vehicle?' + q, 'vehicle.bin?' + q, state.name);
}
const strip = (vd) => Object.fromEntries(Object.entries(vd).filter(([k]) => !k.startsWith('_')));

// ------------------------------------------------------------------ right panel (paints / parts)
function swatchCss(cp) {
  if (!cp) return '#888';
  const c = new THREE.Color().setRGB(...paintRGB(cp));
  return '#' + c.getHexString(THREE.SRGBColorSpace);
}
function renderRight() {
  const vd = state.vdef;
  $('#right').hidden = false;
  $('#rtitle').textContent = state.name;
  $('#rsub').textContent = `${vd.vehicle_type || ''} · livery ${vd.livery}${vd._livery_texture ? '' : ' (sem textura)'} · ${vd._modded ? 'modificado (mods)' : 'original'}`;
  // parts
  const parts = $('#parts');
  parts.innerHTML = '';
  const opts = vd._options || {};
  SWAP_SLOTS.forEach((slot, i) => {
    const nums = opts[slot] || [];
    if (!nums.length) return;
    const row = document.createElement('div');
    row.className = 'row';
    const sel = document.createElement('select');
    if (slot !== 'body_shell' && slot !== 'wheel') sel.add(new Option('nenhuma', 0));
    nums.forEach((n) => sel.add(new Option('swp' + String(n).padStart(2, '0'), n)));
    sel.value = vd.swaps[i] ?? 0;
    sel.onchange = async () => { vd.swaps[i] = +sel.value; markDirty(); await reloadVehicleGeometry(); };
    row.append(Object.assign(document.createElement('span'), { textContent: SLOT_LABEL[slot] }), sel);
    parts.append(row);
  });
  // paints
  const pp = $('#paintsPanel');
  pp.innerHTML = '';
  const names = Object.keys(paints).sort();
  Object.keys(PAINT_LABEL).filter((k) => vd[k]).forEach((key) => {
    const box = document.createElement('div');
    box.className = 'paintgroup';
    box.append(Object.assign(document.createElement('div'), { className: 'gname', textContent: PAINT_LABEL[key] }));
    vd[key].forEach((pname, si) => {
      const slot = document.createElement('div');
      slot.className = 'slot';
      const sw = document.createElement('div');
      sw.className = 'sw';
      sw.style.background = swatchCss(paints[pname]);
      const sel = document.createElement('select');
      names.forEach((n) => sel.add(new Option(n.replace(/_/g, ' '), n)));
      sel.value = pname;
      sel.onchange = () => { vd[key][si] = sel.value; sw.style.background = swatchCss(paints[sel.value]); markDirty(); refreshMaterials(); };
      slot.append(sw, Object.assign(document.createElement('span'), { className: 'lbl', textContent: si === 0 ? 'Cor 1 (base)' : 'Cor ' + (si + 1) }), sel);
      box.append(slot);
    });
    pp.append(box);
  });
  markDirty();
}
function markDirty() {
  const dirty = JSON.stringify(strip(state.vdef)) !== state.saved;
  $('#save').textContent = dirty ? 'Salvar como mod •' : 'Salvar como mod';
}
$('#save').onclick = async () => {
  const r = await fetch('/api/save_vehicledef', { method: 'POST', body: JSON.stringify({ name: state.name, vdef: strip(state.vdef) }) }).then((r) => r.json());
  if (r.error) { $('#saveinfo').textContent = 'Erro: ' + r.error; return; }
  state.saved = JSON.stringify(strip(state.vdef));
  state.vdef._modded = true;
  $('#saveinfo').textContent = 'Salvo em ' + r.saved + '. O launcher monta o mod na próxima vez que abrir o jogo.';
  markDirty(); renderVehicleList();
};
$('#reset').onclick = async () => {
  await fetch('/api/reset_vehicledef', { method: 'POST', body: JSON.stringify({ name: state.name }) });
  state.name = null;
  $('#saveinfo').textContent = 'Mod removido; voltou ao original do jogo.';
  const n = document.querySelector('#vlist li.sel')?.dataset.name;
  vehicles = await api('vehicledefs').then((r) => r.json());
  renderVehicleList();
  if (n) openVehicle(n, true);
};

// ------------------------------------------------------------------ left: vehicles
let vehicles = [];
let vtype = '';
function renderVehicleList() {
  const f = $('#vfilter').value.toLowerCase().split(/\s+/).filter(Boolean);
  const ul = $('#vlist');
  ul.innerHTML = '';
  vehicles.filter((v) => (!vtype || v.type === vtype) && f.every((t) => v.name.includes(t))).forEach((v) => {
    const li = document.createElement('li');
    li.dataset.name = v.name;
    li.textContent = v.name;
    if (v.modded) li.append(Object.assign(document.createElement('span'), { className: 'tag', textContent: 'mod' }));
    if (v.name === state.name) li.classList.add('sel');
    li.onclick = () => openVehicle(v.name).catch((e) => status('Erro: ' + e.message));
    ul.append(li);
  });
}
$('#vfilter').oninput = renderVehicleList;
document.querySelectorAll('#vtypes button').forEach((b) => b.onclick = () => {
  document.querySelectorAll('#vtypes button').forEach((x) => x.classList.toggle('on', x === b));
  vtype = b.dataset.t; renderVehicleList();
});

// ------------------------------------------------------------------ left: files
function fileItem(e, depth) {
  const li = document.createElement('li');
  li.style.setProperty('--d', depth);
  li.className = e.dir ? 'dir' : 'file';
  li.title = e.path;
  li.textContent = e.name.replace(/\/$/, '') || e.path;
  if (!e.dir) li.append(Object.assign(document.createElement('span'), { className: 'sz', textContent: fmtSize(e.size) }));
  li.onclick = async (ev) => {
    ev.stopPropagation();
    if (e.dir) {
      if (li.classList.toggle('open')) {
        const kids = await api('tree?path=' + encodeURIComponent(e.path)).then((r) => r.json());
        let after = li;
        for (const k of kids) { const c = fileItem(k, depth + 1); c.dataset.parent = e.path; after.after(c); after = c; }
      } else {
        let n = li.nextElementSibling;
        while (n && +n.style.getPropertyValue('--d') > depth) { const x = n.nextElementSibling; n.remove(); n = x; }
      }
      return;
    }
    document.querySelectorAll('#ftree li.sel').forEach((x) => x.classList.remove('sel'));
    li.classList.add('sel');
    openFile(e).catch((err) => status('Erro: ' + err.message));
  };
  return li;
}
async function loadTreeRoot() {
  const ul = $('#ftree');
  ul.innerHTML = '';
  (await api('tree?path=').then((r) => r.json())).forEach((e) => ul.append(fileItem(e, 0)));
}
let searchTimer;
$('#fsearch').oninput = () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(async () => {
    const q = $('#fsearch').value.trim();
    if (q.length < 2) return loadTreeRoot();
    const res = await api('search?q=' + encodeURIComponent(q)).then((r) => r.json());
    const ul = $('#ftree');
    ul.innerHTML = '';
    res.forEach((e) => {
      const i = e.path.lastIndexOf('/');
      const li = fileItem({ ...e, name: e.path.slice(i + 1) }, 0);
      li.append(Object.assign(document.createElement('span'), { className: 'sz', textContent: e.path.slice(0, i + 1) }));
      ul.append(li);
    });
    status(res.length + (res.length >= 400 ? '+' : '') + ' resultados');
  }, 250);
};
async function openFile(e) {
  const p = e.path, ext = p.split('.').pop().toLowerCase();
  if (ext === 'gso') return openModel(p);
  if (p.startsWith('art:models/vehicles/vehicledefs/') && ext === 'json') {
    document.querySelector('[data-tab=vehicles]').click();
    return openVehicle(p.split('/').pop().replace('.json', ''));
  }
  if (ext === 'gtx' || ext === 'gmp') {
    const info = await api('texinfo?path=' + encodeURIComponent(p)).then((r) => r.json()).catch(() => null);
    showOverlay(`<h3>${p}</h3><p class="muted">${info ? `${info.w}×${info.h} (máx. ${info.full ? info.full[0] + '×' + info.full[1] : '?'}), formato ${info.fmt}${info.supported ? '' : ' — ainda não suportado'}` : ''}</p>` +
      (info?.supported ? `<img src="/api/texture.png?max=4096&path=${encodeURIComponent(p)}">` : ''));
    return;
  }
  if (['json', 'txt', 'cfg', 'csv', 'ini', 'xml'].includes(ext) || e.size < 4096) {
    const t = await api('raw?path=' + encodeURIComponent(p)).then((r) => r.text());
    const pre = document.createElement('pre');
    pre.textContent = t.length > 400000 ? t.slice(0, 400000) + '\n…' : t;
    showOverlay(`<h3>${p}</h3>`);
    $('#overlayBody').append(pre);
    return;
  }
  showOverlay(`<h3>${p}</h3><p>${fmtSize(e.size)} — formato ainda sem visualizador.</p>`);
}
function showOverlay(html) { $('#overlayBody').innerHTML = html; $('#overlay').hidden = false; }
function hideOverlay() { $('#overlay').hidden = true; }
$('#closeOverlay').onclick = hideOverlay;

// ------------------------------------------------------------------ toolbar
document.querySelectorAll('#tabs button').forEach((b) => b.onclick = () => {
  document.querySelectorAll('#tabs button').forEach((x) => x.classList.toggle('on', x === b));
  document.querySelectorAll('.tab').forEach((t) => t.classList.toggle('on', t.id === 'tab-' + b.dataset.tab));
});
$('#wire').onchange = refreshMaterials;
$('#showLivery').onchange = refreshMaterials;
$('#lod').onchange = () => state.kind === 'vehicle' ? reloadVehicleGeometry() : state.kind === 'model' ? openModel(state.name) : 0;
$('#shot').onclick = () => {
  renderer.render(scene, camera);
  const a = document.createElement('a');
  a.href = renderer.domElement.toDataURL('image/png');
  a.download = (state.name || 'onrush').split('/').pop().replace('.gso', '') + '.png';
  a.click();
};
$('#exportObj').onclick = async () => {
  if (!state.kind) return;
  status('Exportando…');
  const body = { kind: state.kind, name: state.name, lod: +lod(), vdef: state.vdef };
  const r = await fetch('/api/export', { method: 'POST', body: JSON.stringify(body) }).then((r) => r.json());
  status(r.error ? 'Erro: ' + r.error : 'Exportado em ' + r.folder);
};

// ------------------------------------------------------------------ boot
// game version picker (Xbox port / Xbox / PS4 / other dumps); the server remembers the list
async function loadSources(info) {
  const sel = $('#source');
  const list = await api('sources').then((r) => r.json());
  sel.innerHTML = '';
  for (const x of list) sel.append(new Option(x.label, x.id, x.active, x.active));
  sel.append(new Option('+ Adicionar pasta…', 'add'));
  sel.title = info.game;
  sel.onchange = async () => {
    const add = sel.value === 'add';
    status(add ? 'Escolha a pasta na janela que abriu…' : 'Trocando de versão…');
    const r = await fetch(add ? '/api/add_source' : '/api/source', { method: 'POST',
      body: JSON.stringify(add ? {} : { id: +sel.value }) }).then((r) => r.json());
    if (r.error) status('Erro: ' + r.error);
    if (r.ok) location.reload();
    else loadSources(info);
  };
  const ro = !info.writable;
  $('#save').disabled = $('#reset').disabled = ro;
  $('#save').title = ro ? 'Mods só podem ser salvos na versão do port (Xbox port).' : '';
}

(async () => {
  const info = await api('info').then((r) => r.json());
  loadSources(info);
  paints = await api('paints').then((r) => r.json());
  vehicles = await api('vehicledefs').then((r) => r.json());
  renderVehicleList();
  loadTreeRoot();
  status(`${info.files.toLocaleString('pt-BR')} arquivos · ${vehicles.length} presets de veículo`);
  const first = new URLSearchParams(location.search).get('v') || 'car_01_bodyshell_01_03';
  openVehicle(first).catch((e) => status('Erro: ' + e.message));
})();
