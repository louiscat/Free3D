const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('api', {
  selectFile: () => ipcRenderer.invoke('select-file'),
  selectDir: () => ipcRenderer.invoke('select-dir'),
  getTmpDir: () => ipcRenderer.invoke('get-tmp-dir'),
  getDownloadsDir: () => ipcRenderer.invoke('get-downloads-dir'),
  readFile: (p) => ipcRenderer.invoke('read-file', p),
  readFileBinary: (p) => ipcRenderer.invoke('read-file-binary', p),
  writeDataUrl: (filePath, dataUrl) => ipcRenderer.invoke('write-data-url', filePath, dataUrl),
  getDefaultPrompt: () => ipcRenderer.invoke('default-prompt'),
  vision: (image, out, key, prompt, model, baseUrl) => ipcRenderer.invoke('vision', image, out, key, prompt, model, baseUrl),
  step: (params, out) => ipcRenderer.invoke('step', params, out),
  dxfOut: (params, out) => ipcRenderer.invoke('dxf-out', params, out),
  dxf2part: (dxf, out, key, model, baseUrl) => ipcRenderer.invoke('dxf2part', dxf, out, key, model, baseUrl),
  step2obj: (step, obj) => ipcRenderer.invoke('step2obj', step, obj),
});
