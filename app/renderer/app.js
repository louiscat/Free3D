const $ = (id) => document.getElementById(id);
const logEl = $('log');
function log(msg) { console.log(msg); logEl.textContent += msg + '\n'; logEl.scrollTop = logEl.scrollHeight; }

let workDir = '';
let currentFile = null;
// 启动时获取系统下载目录（跨平台）
(async () => {
  try { workDir = await window.api.getDownloadsDir(); }
  catch { workDir = ''; }
})();

// ---------- 3D 渲染（Three.js + OBJLoader） ----------
const glCanvas = $('glcanvas');
const renderer = new THREE.WebGLRenderer({ canvas: glCanvas, antialias: true });
renderer.setClearColor(0x2a2a2a);
const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(45, 1, 0.1, 2000);
camera.position.set(60, 50, 80);
camera.lookAt(0, 0, 0);
scene.add(new THREE.AmbientLight(0xffffff, 0.6));
const dirLight = new THREE.DirectionalLight(0xffffff, 1.0);
dirLight.position.set(50, 100, 50);
scene.add(dirLight);
// 不加网格（相机正对时网格会变成一条横杠）

let modelMesh = null;

// trackball：相机固定，模型绕世界轴旋转（屏幕轴=世界轴）
camera.position.set(0, 0, 160);
camera.up.set(0, 1, 0);
camera.lookAt(0, 0, 0);

let dragging = false, dragMode = 'orbit', lastX = 0, lastY = 0;
glCanvas.addEventListener('mousedown', (e) => {
  dragging = true;
  dragMode = (e.button === 2) ? 'roll' : 'orbit';
  lastX = e.clientX; lastY = e.clientY;
});
window.addEventListener('mouseup', () => { dragging = false; });
glCanvas.addEventListener('contextmenu', (e) => e.preventDefault());
window.addEventListener('mousemove', (e) => {
  if (!dragging || !modelMesh) return;
  const dx = e.clientX - lastX, dy = e.clientY - lastY;
  if (dragMode === 'roll') {
    // 右键：绕 Z 轴（屏幕法线）翻滚
    modelMesh.rotateOnWorldAxis(new THREE.Vector3(0, 0, 1), -dx * 0.005);
  } else {
    // 左右：绕 Y 轴（逆时针）；上下：绕 X 轴（逆时针）
    modelMesh.rotateOnWorldAxis(new THREE.Vector3(0, 1, 0), dx * 0.005);
    modelMesh.rotateOnWorldAxis(new THREE.Vector3(1, 0, 0), dy * 0.005);
  }
  lastX = e.clientX; lastY = e.clientY;
});
glCanvas.addEventListener('wheel', (e) => {
  e.preventDefault();
  const factor = 1 + e.deltaY * 0.001;
  camera.position.multiplyScalar(factor);
  const dist = camera.position.length();
  if (dist < 20) camera.position.setLength(20);
  if (dist > 500) camera.position.setLength(500);
});

function canvasSize(canvas) {
  const parent = canvas.parentElement;
  let w = parent.clientWidth, h = parent.clientHeight;
  if (w <= 0) w = window.innerWidth / 2;
  if (h <= 0) h = window.innerHeight - 220;
  return [w, h];
}

function resize3d() {
  const [w, h] = canvasSize(glCanvas);
  if (w <= 0 || h <= 0) return;
  glCanvas.style.width = w + 'px';
  glCanvas.style.height = h + 'px';
  renderer.setSize(w, h, false);
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
}
new ResizeObserver(resize3d).observe(glCanvas.parentElement);
resize3d();

function animate() {
  requestAnimationFrame(animate);
  renderer.render(scene, camera);
}
animate();

// 自己解析 OBJ（我们的 OBJ 只有 v 顶点 + f 三角面）
function parseObj(text) {
  const verts = [];
  const positions = [];
  for (const line of text.split(/\r?\n/)) {
    const p = line.trim().split(/\s+/);
    if (p[0] === 'v' && p.length >= 4) {
      verts.push([+p[1], +p[2], +p[3]]);
    } else if (p[0] === 'f') {
      const idxs = [];
      for (let i = 1; i < p.length; i++) {
        const vi = parseInt(p[i].split('/')[0], 10) - 1;
        if (vi >= 0 && vi < verts.length) idxs.push(vi);
      }
      // 三角化（支持四边形）
      for (let i = 1; i + 1 < idxs.length; i++) {
        positions.push(...verts[idxs[0]], ...verts[idxs[i]], ...verts[idxs[i + 1]]);
      }
    }
  }
  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3));
  geo.computeVertexNormals();
  return geo;
}

function renderObj(objText) {
  resize3d();
  if (modelMesh) { scene.remove(modelMesh); modelMesh = null; }
  try {
    const geo = parseObj(objText);
    const mat = new THREE.MeshStandardMaterial({ color: 0x7fa7c9, roughness: 0.5, metalness: 0.2, side: THREE.DoubleSide });
    geo.computeBoundingBox();
    const box = geo.boundingBox;
    const center = box.getCenter(new THREE.Vector3());
    const size = box.getSize(new THREE.Vector3());
    const maxDim = Math.max(size.x, size.y, size.z) || 1;
    const s = 80 / maxDim;
    // 先平移到原点，再缩放（保证旋转中心 = 模型中心）
    geo.translate(-center.x, -center.y, -center.z);
    geo.scale(s, s, s);
    geo.computeVertexNormals();
    const mesh = new THREE.Mesh(geo, mat);
    scene.add(mesh);
    modelMesh = mesh;
  } catch (e) {
    log('OBJ 渲染失败: ' + e.message);
  }
}

// ---------- DXF 二维渲染（canvas 2D） ----------
function parseDxf(text) {
  const lines = text.split(/\r?\n/).map((s) => s.trim());
  const ents = [];
  let inEnt = false, cur = null;
  for (let i = 0; i + 1 < lines.length; i += 2) {
    const code = lines[i], val = lines[i + 1];
    if (code === '0') {
      if (val === 'ENDSEC') { if (cur) ents.push(cur); cur = null; inEnt = false; }
      else if (inEnt) { if (cur) ents.push(cur); cur = { type: val, d: {} }; }
    } else if (code === '2' && val === 'ENTITIES') {
      inEnt = true;
    } else if (inEnt && cur) {
      cur.d[code] = val;
    }
  }
  if (cur) ents.push(cur);
  return ents;
}

let dxfState = null;   // { ents, minX, minY, maxX, maxY }
let dxfView = { scale: 1, ox: 0, oy: 0 };

function renderDxf(text) {
  const ents = parseDxf(text);
  log(`DXF: ${ents.length} 实体`);
  if (ents.length === 0) { dxfState = null; drawDxf(); return; }

  let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
  for (const e of ents) {
    const d = e.d;
    if (e.type === 'LINE') {
      const x1 = +d['10'], y1 = +d['20'], x2 = +d['11'], y2 = +d['21'];
      minX = Math.min(minX, x1, x2); maxX = Math.max(maxX, x1, x2);
      minY = Math.min(minY, y1, y2); maxY = Math.max(maxY, y1, y2);
    } else if (e.type === 'CIRCLE' || e.type === 'ARC') {
      const cx = +d['10'], cy = +d['20'], r = +d['40'];
      minX = Math.min(minX, cx - r); maxX = Math.max(maxX, cx + r);
      minY = Math.min(minY, cy - r); maxY = Math.max(maxY, cy + r);
    }
  }
  if (!isFinite(minX)) { dxfState = null; drawDxf(); return; }
  dxfState = { ents, minX, minY, maxX, maxY };
  fitDxf();
  drawDxf();
}

function fitDxf() {
  const canvas = $('dxfcanvas');
  const [w, h] = canvasSize(canvas);
  const s = dxfState;
  const pad = 40;
  const scale = Math.min((w - pad * 2) / (s.maxX - s.minX || 1), (h - pad * 2) / (s.maxY - s.minY || 1));
  dxfView.scale = scale;
  dxfView.ox = (w - (s.maxX - s.minX) * scale) / 2 - s.minX * scale;
  dxfView.oy = (h + (s.maxY - s.minY) * scale) / 2 - s.maxY * scale;
}

function drawDxf() {
  const canvas = $('dxfcanvas');
  const [w, h] = canvasSize(canvas);
  canvas.width = w; canvas.height = h;
  canvas.style.width = w + 'px';
  canvas.style.height = h + 'px';
  const ctx = canvas.getContext('2d');
  ctx.fillStyle = '#fafafa'; ctx.fillRect(0, 0, w, h);

  if (!dxfState) { ctx.fillStyle = '#999'; ctx.fillText('（无 DXF 数据）', 20, 30); return; }

  const { ents } = dxfState;
  const { scale, ox, oy } = dxfView;
  const tx = (x) => x * scale + ox;
  const ty = (y) => -y * scale + oy;

  for (const e of ents) {
    const d = e.d;
    ctx.strokeStyle = d['8'] === 'ANNOTATION' ? '#888' : '#222';
    ctx.lineWidth = d['8'] === 'ANNOTATION' ? 0.8 : 1.4;
    if (e.type === 'LINE') {
      ctx.beginPath();
      ctx.moveTo(tx(+d['10']), ty(+d['20']));
      ctx.lineTo(tx(+d['11']), ty(+d['21']));
      ctx.stroke();
    } else if (e.type === 'CIRCLE') {
      ctx.beginPath();
      ctx.arc(tx(+d['10']), ty(+d['20']), +d['40'] * scale, 0, Math.PI * 2);
      ctx.stroke();
    } else if (e.type === 'ARC') {
      ctx.beginPath();
      ctx.arc(tx(+d['10']), ty(+d['20']), +d['40'] * scale, +d['50'] * Math.PI / 180, +d['51'] * Math.PI / 180);
      ctx.stroke();
    } else if (e.type === 'TEXT') {
      // 前端不显示标注文字（DXF 文件里保留，供 CAD 编辑检查）
    }
  }
}

// 窗口 resize 时重绘 DXF
new ResizeObserver(() => { if (dxfState) drawDxf(); }).observe($('dxfcanvas').parentElement);

// 缩放 + 拖动
const dxfCanvasEl = $('dxfcanvas');
dxfCanvasEl.addEventListener('wheel', (e) => {
  e.preventDefault();
  if (!dxfState) return;
  const rect = dxfCanvasEl.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  const factor = 1 + e.deltaY * 0.001;
  dxfView.ox = mx - (mx - dxfView.ox) * factor;
  dxfView.oy = my - (my - dxfView.oy) * factor;
  dxfView.scale *= factor;
  drawDxf();
});
let dxfDragging = false, dxfLastX = 0, dxfLastY = 0;
dxfCanvasEl.addEventListener('mousedown', (e) => { dxfDragging = true; dxfLastX = e.clientX; dxfLastY = e.clientY; });
window.addEventListener('mouseup', () => { dxfDragging = false; });
window.addEventListener('mousemove', (e) => {
  if (!dxfDragging || !dxfState) return;
  dxfView.ox += e.clientX - dxfLastX;
  dxfView.oy += e.clientY - dxfLastY;
  dxfLastX = e.clientX; dxfLastY = e.clientY;
  drawDxf();
});

// ---------- 主流程 ----------
$('btnSelect').onclick = async () => {
  currentFile = await window.api.selectFile();
  if (currentFile) log('已选择图纸: ' + currentFile);
};

$('btnDir').onclick = async () => {
  const dir = await window.api.selectDir();
  if (dir) { workDir = dir; log('保存路径: ' + dir); }
};

// ---------- 设置面板 ----------
const DEFAULT_DEVICE_TIPS = [
  { name: '排针', tips: '塑料座长≈针数×针距；针总长=塑高+上方伸出+下方伸出；方针截面' },
  { name: '法兰', tips: '螺栓孔在节圆上均布；中心孔；圆盘直径' },
  { name: '板件', tips: '外轮廓+通孔；孔位坐标；板厚' },
  { name: '轴', tips: '各段直径和长度；总长=各段之和；端部倒角' },
];

function loadSettings() {
  try { return JSON.parse(localStorage.getItem('free3d-settings') || '{}'); }
  catch { return {}; }
}
function saveSettings(s) { localStorage.setItem('free3d-settings', JSON.stringify(s)); }
let settings = loadSettings();
if (!settings.deviceTips || !Array.isArray(settings.deviceTips)) {
  settings.deviceTips = DEFAULT_DEVICE_TIPS.map((t) => ({ ...t }));
}

function renderDeviceTips() {
  const list = $('deviceTipsList');
  list.innerHTML = '';
  (settings.deviceTips || []).forEach((t, i) => {
    const row = document.createElement('div');
    row.className = 'tip-row';
    const name = document.createElement('input');
    name.className = 'tip-name';
    name.placeholder = '器件名';
    name.value = t.name || '';
    const tips = document.createElement('input');
    tips.className = 'tip-text';
    tips.placeholder = '识别要点';
    tips.value = t.tips || '';
    const del = document.createElement('button');
    del.className = 'del';
    del.textContent = '删除';
    del.onclick = () => { settings.deviceTips.splice(i, 1); renderDeviceTips(); };
    row.appendChild(name);
    row.appendChild(tips);
    row.appendChild(del);
    list.appendChild(row);
  });
}

$('btnAddTip').onclick = () => { settings.deviceTips.push({ name: '', tips: '' }); renderDeviceTips(); };

function collectDeviceTips() {
  const rows = document.querySelectorAll('#deviceTipsList .tip-row');
  settings.deviceTips = [];
  rows.forEach((row) => {
    const name = row.querySelector('.tip-name').value.trim();
    const tips = row.querySelector('.tip-text').value.trim();
    if (name || tips) settings.deviceTips.push({ name, tips });
  });
}

// 构建最终 prompt：基础 prompt + 当前零件注意细节 + 器件识别要点
async function buildFinalPrompt() {
  let base = settings.prompt;
  if (!base) { try { base = await window.api.getDefaultPrompt(); } catch {} }
  const parts = [];
  const note = $('partNote').value.trim();
  if (note) parts.push('当前这个零件的特别注意点：' + note);
  const tips = (settings.deviceTips || []).filter((t) => t.name && t.tips);
  if (tips.length > 0) {
    parts.push('已知器件类型的识别要点（供参考，遇到对应器件时遵守）：\n' +
      tips.map((t) => `- ${t.name}：${t.tips}`).join('\n'));
  }
  if (parts.length === 0) return base;
  return base + '\n\n' + parts.join('\n\n');
}

$('btnSettings').onclick = async () => {
  $('settingsApiKey').value = settings.apiKey || '';
  $('settingsModel').value = settings.model || '';
  $('settingsBaseUrl').value = settings.baseUrl || '';
  if (settings.prompt) {
    $('settingsPrompt').value = settings.prompt;
  } else {
    try { $('settingsPrompt').value = await window.api.getDefaultPrompt(); }
    catch { $('settingsPrompt').value = ''; }
  }
  renderDeviceTips();
  $('settingsModal').classList.remove('hidden');
};
$('btnSettingsClose').onclick = () => $('settingsModal').classList.add('hidden');
$('btnSettingsSave').onclick = async () => {
  settings.apiKey = $('settingsApiKey').value.trim();
  settings.model = $('settingsModel').value.trim();
  settings.baseUrl = $('settingsBaseUrl').value.trim();
  const p = $('settingsPrompt').value;
  let def = '';
  try { def = await window.api.getDefaultPrompt(); } catch {}
  settings.prompt = (p === def) ? '' : p;  // 和默认一样则存空（跟随内置更新）
  collectDeviceTips();
  saveSettings(settings);
  $('settingsModal').classList.add('hidden');
  log('设置已保存');
};
$('btnSettingsReset').onclick = async () => {
  $('settingsApiKey').value = '';
  $('settingsModel').value = '';
  $('settingsBaseUrl').value = '';
  try { $('settingsPrompt').value = await window.api.getDefaultPrompt(); }
  catch { $('settingsPrompt').value = ''; }
  settings.deviceTips = DEFAULT_DEVICE_TIPS.map((t) => ({ ...t }));
  renderDeviceTips();
};

// ---------- 输入处理（跨平台：pdf.js + canvas，不依赖系统命令） ----------
async function renderPdfFirstPage(base64Data) {
  const pdfjsLib = await import('../node_modules/pdfjs-dist/build/pdf.min.mjs');
  pdfjsLib.GlobalWorkerOptions.workerSrc = '../node_modules/pdfjs-dist/build/pdf.worker.min.mjs';
  const bytes = Uint8Array.from(atob(base64Data), (c) => c.charCodeAt(0));
  const pdf = await pdfjsLib.getDocument({ data: bytes }).promise;
  const page = await pdf.getPage(1);
  const viewport = page.getViewport({ scale: 1.6 });
  const canvas = document.createElement('canvas');
  canvas.width = viewport.width;
  canvas.height = viewport.height;
  const ctx = canvas.getContext('2d');
  await page.render({ canvasContext: ctx, viewport }).promise;
  return canvas.toDataURL('image/png');
}

function mimeOf(path) {
  const ext = path.split('.').pop().toLowerCase();
  const m = { jpg: 'jpeg', jpeg: 'jpeg', png: 'png', webp: 'webp', gif: 'gif', bmp: 'bmp' };
  return m[ext] || 'png';
}

async function resizeImage(base64Data, filePath) {
  const dataUrl = 'data:image/' + mimeOf(filePath) + ';base64,' + base64Data;
  const img = new Image();
  img.src = dataUrl;
  await img.decode();
  const maxDim = 1024;
  const scale = Math.min(1, maxDim / Math.max(img.width, img.height));
  const canvas = document.createElement('canvas');
  canvas.width = Math.round(img.width * scale);
  canvas.height = Math.round(img.height * scale);
  canvas.getContext('2d').drawImage(img, 0, 0, canvas.width, canvas.height);
  return canvas.toDataURL('image/png');
}

async function processInputToPng(filePath, base) {
  const ext = filePath.toLowerCase();
  const base64 = await window.api.readFileBinary(filePath);
  let dataUrl;
  if (ext.endsWith('.pdf')) {
    dataUrl = await renderPdfFirstPage(base64);
  } else {
    dataUrl = await resizeImage(base64, filePath);
  }
  const pngPath = base + '.input.png';
  await window.api.writeDataUrl(pngPath, dataUrl);
  return pngPath;
}

$('btnRun').onclick = async () => {
  if (!currentFile) { log('请先选择图纸'); return; }
  if (!workDir) { log('请先选择保存路径'); return; }
  const stamp = Date.now();
  const tmpDir = await window.api.getTmpDir();
  const tmpBase = tmpDir + '/' + stamp;
  const paramsJson = tmpBase + '.json';  // 中间产物（临时）
  const outBase = workDir + '/' + stamp;
  const dxfFile = outBase + '.dxf';      // 用户产物
  const stepFile = outBase + '.step';    // 用户产物
  const objFile = outBase + '.obj';      // 用户产物
  $('status').textContent = '识别中…';
  log('▶ 开始处理: ' + currentFile);

  try {
    const fext = currentFile.toLowerCase();
    if (fext.endsWith('.dxf') || fext.endsWith('.dwg')) {
      // 三视图 DXF/DWG：提取几何实体（精确坐标）→ AI 文本识别，AI 剔除干扰元素
      await window.api.dxf2part(currentFile, paramsJson, settings.apiKey || '', settings.model || '', settings.baseUrl || '');
      log('✓ DXF/DWG 几何识别 → ' + paramsJson);
    } else {
      // 图片/PDF：前端处理成 PNG（pdf.js 渲染 PDF + canvas 缩小），跨平台
      const pngPath = await processInputToPng(currentFile, tmpBase);
      const finalPrompt = await buildFinalPrompt();
      await window.api.vision(pngPath, paramsJson, settings.apiKey || '', finalPrompt, settings.model || '', settings.baseUrl || '');
      log('✓ 识别完成 → ' + paramsJson);
    }
    // ② dxf-out 检查图
    await window.api.dxfOut(paramsJson, dxfFile);
    log('✓ DXF 检查图 → ' + dxfFile);
    const dxfText = await window.api.readFile(dxfFile);
    renderDxf(dxfText);
    // ③ step 建模
    await window.api.step(paramsJson, stepFile);
    log('✓ STEP 模型 → ' + stepFile);
    // ④ step2obj + 渲染
    await window.api.step2obj(stepFile, objFile);
    const objText = await window.api.readFile(objFile);
    renderObj(objText);
    log('✓ 3D 渲染完成');
    $('status').textContent = '完成 ✓';
  } catch (e) {
    log('✗ 出错: ' + e.message);
    $('status').textContent = '出错';
  }
};

log('Free3D 就绪。选择图纸 → 识别并生成。');
