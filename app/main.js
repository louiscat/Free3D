const { app, BrowserWindow, ipcMain, dialog } = require('electron');
const { execFile } = require('child_process');
const path = require('path');
const fs = require('fs');
const os = require('os');

const BIN_NAME = process.platform === 'win32' ? 'free3d.exe' : 'free3d';
const FREED3_BIN = app.isPackaged
  ? path.join(process.resourcesPath, 'free3d', BIN_NAME)
  : path.join(__dirname, '..', 'build', process.platform === 'win32' ? 'Release' : '', BIN_NAME);

// 打包后 PATH 没有 /opt/homebrew/bin，PDF 转换用系统自带 sips（只转第一页）

function createWindow() {
  const win = new BrowserWindow({
    width: 1500,
    height: 950,
    title: 'Free3D',
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false,
    },
  });
  win.loadFile(path.join(__dirname, 'renderer', 'index.html'));
  win.webContents.on('console-message', (e, level, message) => {
    console.log('[renderer]', message);
  });
}

// 执行 free3d 命令
function runFree3d(args) {
  return new Promise((resolve, reject) => {
    execFile(FREED3_BIN, args, { timeout: 300000 }, (err, stdout, stderr) => {
      if (err) reject(new Error(stderr || err.message));
      else resolve(stdout);
    });
  });
}

ipcMain.handle('select-file', async () => {
  const r = await dialog.showOpenDialog({
    properties: ['openFile'],
    filters: [
      { name: '图纸/模型', extensions: ['png', 'jpg', 'jpeg', 'webp', 'bmp', 'tiff', 'gif', 'heic', 'pdf', 'dxf', 'dwg'] },
    ],
  });
  return r.canceled ? null : r.filePaths[0];
});

ipcMain.handle('select-dir', async () => {
  const r = await dialog.showOpenDialog({ properties: ['openDirectory'] });
  return r.canceled ? null : r.filePaths[0];
});

ipcMain.handle('get-tmp-dir', () => path.join(os.tmpdir(), 'free3d-ui'));
ipcMain.handle('get-downloads-dir', () => app.getPath('downloads'));

ipcMain.handle('read-file', (e, p) => fs.readFileSync(p, 'utf8'));
ipcMain.handle('read-file-binary', (e, p) => fs.readFileSync(p).toString('base64'));
ipcMain.handle('write-data-url', (e, filePath, dataUrl) => {
  const dir = path.dirname(filePath);
  if (!fs.existsSync(dir)) fs.mkdirSync(dir, { recursive: true });
  const base64 = dataUrl.split(',')[1];
  fs.writeFileSync(filePath, Buffer.from(base64, 'base64'));
  return true;
});

ipcMain.handle('vision', async (e, image, out, key, prompt, model, baseUrl) => {
  const apiKey = key || process.env.DEEPSEEK_API_KEY || '';
  if (!apiKey) {
    throw new Error('请填写 API Key，或设置环境变量 DEEPSEEK_API_KEY');
  }
  const dir = path.dirname(out);
  if (!fs.existsSync(dir)) fs.mkdirSync(dir, { recursive: true });

  // image 已是前端处理好的 PNG（PDF 渲染 / 图片缩小都在前端做了，跨平台）
  const args = ['vision', '--part', 'part', '--image', image, '--out', out, '--key', apiKey];
  if (model) args.push('--model', model);
  if (baseUrl) args.push('--base-url', baseUrl);
  if (prompt && prompt.trim()) {
    const promptFile = out + '.prompt.txt';
    fs.writeFileSync(promptFile, prompt);
    args.push('--prompt-file', promptFile);
  }
  return runFree3d(args);
});

ipcMain.handle('default-prompt', () => runFree3d(['prompt']));

ipcMain.handle('step', (e, params, out) => runFree3d(['step', '--params', params, '--out', out]));

ipcMain.handle('dxf-out', (e, params, out) =>
  runFree3d(['dxf-out', '--params', params, '--out', out]));

ipcMain.handle('dxf2part', (e, dxf, out, key, model, baseUrl) => {
  const apiKey = key || process.env.DEEPSEEK_API_KEY || '';
  const args = ['dxf2part', '--dxf', dxf, '--out', out];
  if (apiKey) args.push('--key', apiKey);
  if (model) args.push('--model', model);
  if (baseUrl) args.push('--base-url', baseUrl);
  return runFree3d(args);
});

ipcMain.handle('step2obj', (e, step, obj) =>
  runFree3d(['step2obj', '--step', step, '--out', obj]));

app.whenReady().then(createWindow);
app.on('window-all-closed', () => app.quit());
