const SVG_ICONS = {
  folder: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M22 19a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h5l2 3h9a2 2 0 0 1 2 2z"></path></svg>',
  file: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"></path><polyline points="14 2 14 8 20 8"></polyline></svg>',
  code: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="16 18 22 12 16 6"></polyline><polyline points="8 6 2 12 8 18"></polyline></svg>',
  settings: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3"></circle><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 0 1 0 2.83 2 2 0 0 1-2.83 0l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-2 2 2 2 0 0 1-2-2v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 0 1-2.83 0 2 2 0 0 1 0-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1-2-2 2 2 0 0 1 2-2h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 0 1 0-2.83 2 2 0 0 1 2.83 0l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 2-2 2 2 0 0 1 2 2v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 0 1 2.83 0 2 2 0 0 1 0 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 2 2 2 2 0 0 1-2 2h-.09a1.65 1.65 0 0 0-1.51 1z"></path></svg>',
  web: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"></circle><line x1="2" y1="12" x2="22" y2="12"></line><path d="M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"></path></svg>',
  zip: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M21 8v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2z"></path><line x1="16" y1="13" x2="8" y2="13"></line><line x1="16" y1="17" x2="8" y2="17"></line><polyline points="10 9 9 9 8 9"></polyline></svg>',
  video: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polygon points="23 7 16 12 23 17 23 7"></polygon><rect x="1" y="5" width="15" height="14" rx="2" ry="2"></rect></svg>',
  audio: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"></path><circle cx="6" cy="18" r="3"></circle><circle cx="18" cy="16" r="3"></circle></svg>',
  font: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="4 7 4 4 20 4 20 7"></polyline><line x1="9" y1="20" x2="15" y2="20"></line><line x1="12" y1="4" x2="12" y2="20"></line></svg>',
  edit: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M11 4H4a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7"></path><path d="M18.5 2.5a2.121 2.121 0 0 1 3 3L12 15l-4 1 1-4 9.5-9.5z"></path></svg>',
  delete: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="3 6 5 6 21 6"></polyline><path d="M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6m3 0V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2"></path><line x1="10" y1="11" x2="10" y2="17"></line><line x1="14" y1="11" x2="14" y2="17"></line></svg>',
  extract: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M14 3v4a1 1 0 0 0 1 1h4"></path><path d="M17 21h-10a2 2 0 0 1 -2 -2v-14a2 2 0 0 1 2 -2h7l5 5v11a2 2 0 0 1 -2 2z"></path><path d="M12 10v6"></path><path d="M9.5 12.5l2.5 -2.5l2.5 2.5"></path><path d="M9.5 16.5l2.5 2.5l2.5 -2.5"></path></svg>',
  sortAsc: '<svg xmlns="http://www.w3.org/2000/svg" width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="18 15 12 9 6 15"></polyline></svg>',
  sortDesc: '<svg xmlns="http://www.w3.org/2000/svg" width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="6 9 12 15 18 9"></polyline></svg>',
  threeDots: '<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="1"></circle><circle cx="12" cy="5" r="1"></circle><circle cx="12" cy="19" r="1"></circle></svg>',
  rename: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"></path><path d="M14 2v6h6"></path><path d="M10 13h4"></path><path d="M10 17h4"></path></svg>',
  download: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"></path><polyline points="7 10 12 15 17 10"></polyline><line x1="12" y1="15" x2="12" y2="3"></line></svg>',
  logStream: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><line x1="3" y1="6" x2="21" y2="6"></line><line x1="3" y1="12" x2="21" y2="12"></line><line x1="3" y1="18" x2="21" y2="18"></line></svg>'
};

const UPLOAD_CHUNK_SIZE = 1024 * 512;
const MAX_LOG_ENTRIES = 1000;
const VPX_INTERNAL_MIME = "application/x-vpx-source";

const VIEWERS = {
  text: { container: "editor", breadcrumb: "editor-breadcrumb" },
  image: { container: "image-viewer", breadcrumb: "image-breadcrumb", media: "image-display" },
  video: { container: "video-viewer", breadcrumb: "video-breadcrumb", media: "video-display" },
  audio: { container: "audio-viewer", breadcrumb: "audio-breadcrumb", media: "audio-display" }
};

const FileTypeHelper = {
  EDITABLE_EXTENSIONS: new Set(['vbs', 'ini', 'txt', 'xml', 'json', 'fnt', 'nix', 'pup']),
  READ_ONLY_EXTENSIONS: new Set(['log', 'html']),
  IMAGE_EXTENSIONS: new Set(['jpg', 'jpeg', 'png', 'gif', 'bmp', 'webp', 'svg']),
  VIDEO_EXTENSIONS: new Set(['mp4', 'webm']),
  AUDIO_EXTENSIONS: new Set(['mp3', 'wav', 'ogg', 'm4a']),
  EXTRACTABLE_EXTENSIONS: new Set(['zip', 'vpxz']),

  isImage: (ext) => FileTypeHelper.IMAGE_EXTENSIONS.has(ext),
  isVideo: (ext) => FileTypeHelper.VIDEO_EXTENSIONS.has(ext),
  isAudio: (ext) => FileTypeHelper.AUDIO_EXTENSIONS.has(ext),
  isViewable: (ext) => FileTypeHelper.EDITABLE_EXTENSIONS.has(ext) || FileTypeHelper.READ_ONLY_EXTENSIONS.has(ext),
  isEditable: (ext) => FileTypeHelper.EDITABLE_EXTENSIONS.has(ext),
  isExtractable: (ext) => FileTypeHelper.EXTRACTABLE_EXTENSIONS.has(ext),
  isReadOnly: (ext) => FileTypeHelper.READ_ONLY_EXTENSIONS.has(ext),

  viewerKind: (ext) => {
    if (FileTypeHelper.isViewable(ext)) return "text";
    if (FileTypeHelper.isImage(ext)) return "image";
    if (FileTypeHelper.isVideo(ext)) return "video";
    if (FileTypeHelper.isAudio(ext)) return "audio";
    return null;
  },

  getIcon: (ext, isDir) => {
    if (isDir) return SVG_ICONS.folder;

    const iconMap = {
      txt: SVG_ICONS.file, log: SVG_ICONS.file, ini: SVG_ICONS.settings,
      json: SVG_ICONS.code, xml: SVG_ICONS.code, vbs: SVG_ICONS.code,
      html: SVG_ICONS.web, zip: SVG_ICONS.zip, vpxz: SVG_ICONS.zip, fnt: SVG_ICONS.font,
      nix: SVG_ICONS.settings, pup: SVG_ICONS.settings,
      mp4: SVG_ICONS.video, webm: SVG_ICONS.video,
      mp3: SVG_ICONS.audio, wav: SVG_ICONS.audio, ogg: SVG_ICONS.audio, m4a: SVG_ICONS.audio
    };
    return iconMap[ext] || SVG_ICONS.file;
  }
};

let _directory = "";
let _data = [];
let _sortColumn = "name";
const _sortOrders = { name: "asc", size: "asc", date: "desc" };
let _listToken = 0;
let _routeToken = 0;
let _viewToken = 0;
let _historyIndex = 0;
let _ignoreNextPop = false;
let _searchTimer = null;

let _statusData = null;
let _infoData = null;
let _statusWs = null;

let _editorView = null;
let _currentFilePath = null;
let _isViewingFile = false;
let _viewerPushed = false;
let _isReadOnly = true;
let _originalContent = null;
let _hasChanges = false;
let _isSaving = false;

let _logEventSource = null;
let _logEntries = [];
let _logFilterTimer = null;

let _currentContextMenu = null;
let _activeDragSource = null;

const UploadQueue = {
  jobs: [],
  active: false,
  totalFiles: 0,
  completedFiles: 0,
  totalBytes: 0,
  completedBytes: 0,
  currentBytes: 0,
  failures: 0,

  enqueue(jobs) {
    for (const job of jobs) {
      this.jobs.push(job);
      this.totalFiles++;
      this.totalBytes += job.file.size;
    }
    if (!this.active) {
      this.run();
    }
  },

  percent() {
    if (this.totalBytes === 0) return 100;
    return Math.min(100, Math.floor(((this.completedBytes + this.currentBytes) / this.totalBytes) * 100));
  },

  report(name) {
    const count = this.totalFiles > 1 ? ` (${this.completedFiles + 1}/${this.totalFiles})` : "";
    showStatusMessage("main-status", `Uploading ${name}... ${this.percent()}%${count}`, "info", true);
  },

  async run() {
    this.active = true;
    while (this.jobs.length > 0) {
      const job = this.jobs.shift();
      this.currentBytes = 0;
      try {
        await uploadBlob(job.path, job.file, (offset) => {
          this.currentBytes = offset;
          this.report(job.file.name);
        });
      } catch (error) {
        console.error("Upload failed:", job.path, error);
        this.failures++;
      }
      this.completedBytes += job.file.size;
      this.completedFiles++;
    }
    this.finish();
  },

  finish() {
    const files = this.totalFiles;
    const failures = this.failures;
    this.active = false;
    this.totalFiles = 0;
    this.completedFiles = 0;
    this.totalBytes = 0;
    this.completedBytes = 0;
    this.currentBytes = 0;
    this.failures = 0;

    if (failures > 0) {
      showStatusMessage("main-status", `✗ ${failures} of ${files} file${files === 1 ? "" : "s"} failed to upload`, "error", true);
    } else {
      showStatusMessage("main-status", `✓ Uploaded ${files} file${files === 1 ? "" : "s"}`, "success");
    }
    refreshFiles();
  }
};

function byId(id) {
  return document.getElementById(id);
}

function joinPath(directory, name) {
  return directory ? `${directory}/${name}` : name;
}

function splitPath(filePath) {
  const index = filePath.lastIndexOf('/');
  return index === -1
    ? { directory: "", filename: filePath }
    : { directory: filePath.substring(0, index), filename: filePath.substring(index + 1) };
}

function baseName(filePath) {
  return splitPath(filePath).filename;
}

function extensionOf(fileName) {
  const index = fileName.lastIndexOf('.');
  return index === -1 ? "" : fileName.substring(index + 1).toLowerCase();
}

function downloadUrl(filePath) {
  return `download?q=${encodeURIComponent(filePath)}`;
}

function hashFor(directory, fileName = null) {
  if (fileName === null) return directory ? `#${encodeURIComponent(directory)}` : '#';
  return `#${directory ? encodeURIComponent(directory) + '/' : ''}${encodeURIComponent(fileName)}`;
}

function currentHashPath() {
  const hash = window.location.hash ? window.location.hash.substring(1) : '';
  try {
    return decodeURIComponent(hash);
  } catch (error) {
    return hash;
  }
}

function showStatusMessage(elementId, message, type, persistent = false) {
  const statusElement = byId(elementId);
  statusElement.textContent = message;

  if (type === "error") {
    statusElement.style.color = "var(--danger-color)";
  } else if (type === "success") {
    statusElement.style.color = "var(--success-color)";
  } else {
    statusElement.style.color = "var(--text-secondary)";
  }

  if (statusElement.clearTimeout) {
    clearTimeout(statusElement.clearTimeout);
    statusElement.clearTimeout = null;
  }

  if (!persistent) {
    statusElement.clearTimeout = setTimeout(() => {
      statusElement.textContent = "";
      statusElement.clearTimeout = null;
    }, 3000);
  }
}

function fetchInfo() {
  return fetch('/info')
    .then(response => response.json())
    .then(data => {
      _infoData = data;
      updateStatusDisplay();
    });
}

function connectStatusWebSocket() {
  const wsProtocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const ws = new WebSocket(`${wsProtocol}//${window.location.host}/status`);
  _statusWs = ws;

  ws.onmessage = (event) => {
    let newStatusData;
    try {
      newStatusData = JSON.parse(event.data);
    } catch (error) {
      console.error('Error parsing status WebSocket message:', error);
      return;
    }

    const filesChanged = _statusData && newStatusData.lastUpdate && _statusData.lastUpdate !== newStatusData.lastUpdate;
    _statusData = newStatusData;
    updateStatusDisplay();

    if (filesChanged && !UploadQueue.active) {
      refreshFiles();
    }
  };

  ws.onclose = () => {
    if (_statusWs !== ws) return;
    _statusData = null;
    byId('current-table').textContent = 'Connection failed';
    byId('header-actions').style.display = 'none';
    setTimeout(connectStatusWebSocket, 5000);
  };
}

function updateStatusDisplay() {
  if (_infoData) {
    byId('version-info').textContent = _infoData.version;
  }

  if (!_statusData) return;

  const currentTable = byId('current-table');
  currentTable.textContent = '';

  if (_statusData.running && _statusData.currentTable) {
    const { directory, filename } = splitPath(_statusData.currentTable);
    const folder = baseName(directory);
    if (folder) {
      const folderSpan = document.createElement('span');
      folderSpan.style.wordBreak = 'break-all';
      folderSpan.textContent = folder;
      const fileSpan = document.createElement('span');
      fileSpan.style.whiteSpace = 'nowrap';
      fileSpan.textContent = filename;
      currentTable.append(folderSpan, '/', fileSpan);
    } else {
      currentTable.textContent = filename;
    }
  } else {
    currentTable.textContent = 'No table running';
  }

  byId('header-actions').style.display = _statusData.running ? '' : 'none';
}

function sendCommand(cmd) {
  if (cmd === 'shutdown' && !confirm('Are you sure you want to exit the current table?')) return;

  fetch(`command?cmd=${encodeURIComponent(cmd)}`, { method: "POST" })
    .then((response) => {
      if (response.ok) {
        showStatusMessage("main-status", cmd === 'shutdown' ? "Exit table command sent" : `${cmd.toUpperCase()} command sent`, "info");
      } else {
        showStatusMessage("main-status", "Command failed", "error");
      }
    })
    .catch((error) => {
      console.error("Error:", error);
      showStatusMessage("main-status", "Command failed", "error");
    });
}

async function requestFiles(directory) {
  const response = await fetch(`files?q=${encodeURIComponent(directory)}`);
  if (!response.ok) {
    throw new Error(`Listing failed with status ${response.status}`);
  }
  return response.json();
}

function applyListing(directory, data) {
  if (directory !== _directory) {
    byId("search-input").value = "";
  }
  _directory = directory;
  _data = data;
  sortFiles();
  updateSortIndicators();
  updateBreadcrumb(directory);
  renderFiles();
}

async function loadFiles(directory) {
  const token = ++_listToken;
  try {
    const data = await requestFiles(directory);
    if (token !== _listToken) return;
    applyListing(directory, data);
  } catch (error) {
    if (token !== _listToken) return;
    console.error("Error:", error);
    showStatusMessage("main-status", "Could not open folder", "error");
  }
}

function refreshFiles() {
  return loadFiles(_directory);
}

function showDirectory(path) {
  if (path !== _directory) {
    byId("search-input").value = "";
    _data = [];
    renderFiles();
  }
  _directory = path;
  updateBreadcrumb(path);
  return loadFiles(path);
}

function navigateToPath(path) {
  hideViewers();

  const url = hashFor(path);
  if (window.location.hash !== url && !(url === '#' && window.location.hash === '')) {
    pushHistory(url);
  }

  showDirectory(path);
}

function pushHistory(url) {
  _historyIndex++;
  history.pushState({ index: _historyIndex }, '', url);
}

function openEntry(file) {
  if (file.isDir) {
    navigateToPath(joinPath(_directory, file.name));
    return;
  }

  const kind = FileTypeHelper.viewerKind(file.ext);
  if (kind) {
    openViewer(file.name, kind);
  }
}

function createFileListItem(file) {
  const listItem = document.createElement("li");
  listItem.className = "file-item";
  listItem.style.cursor = "pointer";
  listItem.dataset.name = file.name.toLowerCase();

  const filePath = joinPath(_directory, file.name);
  setupFileDragSource(listItem, filePath);
  if (file.isDir) {
    setupDropTarget(listItem, () => filePath);
  }

  listItem.onclick = () => openEntry(file);
  listItem.oncontextmenu = (e) => {
    e.preventDefault();
    showContextMenu(e, file);
  };

  const nameDiv = document.createElement("div");
  nameDiv.className = "file-name";

  const mainRowDiv = document.createElement("div");

  const icon = document.createElement("span");
  icon.className = "file-icon";
  icon.innerHTML = FileTypeHelper.getIcon(file.ext, file.isDir);
  mainRowDiv.appendChild(icon);

  const link = document.createElement("a");
  link.href = "#";
  link.textContent = file.name;
  link.draggable = false;
  link.onclick = (e) => e.preventDefault();
  mainRowDiv.appendChild(link);

  nameDiv.appendChild(mainRowDiv);
  listItem.appendChild(nameDiv);

  const dateDiv = document.createElement("div");
  dateDiv.className = "file-date";
  dateDiv.textContent = formatDate(file.date);
  listItem.appendChild(dateDiv);

  const sizeDiv = document.createElement("div");
  sizeDiv.className = "file-size";
  sizeDiv.textContent = file.isDir ? "" : formatFileSize(file.size);
  listItem.appendChild(sizeDiv);

  const actionsDiv = document.createElement("div");
  actionsDiv.className = "file-actions";

  const menuIcon = document.createElement("span");
  menuIcon.className = "menu-icon";
  menuIcon.innerHTML = SVG_ICONS.threeDots;
  menuIcon.title = "More actions";
  menuIcon.onclick = (e) => {
    e.stopPropagation();
    showContextMenu(e, file);
  };
  actionsDiv.appendChild(menuIcon);
  listItem.appendChild(actionsDiv);

  return listItem;
}

function createParentDirItem(parentDirectory) {
  const listItem = document.createElement("li");
  listItem.className = "file-item";
  listItem.style.cursor = "pointer";
  setupDropTarget(listItem, () => parentDirectory);
  listItem.onclick = () => navigateToPath(parentDirectory);

  const nameDiv = document.createElement("div");
  nameDiv.className = "file-name";
  const mainRowDiv = document.createElement("div");

  const folderIcon = document.createElement("span");
  folderIcon.className = "file-icon";
  folderIcon.innerHTML = SVG_ICONS.folder;
  mainRowDiv.appendChild(folderIcon);

  const link = document.createElement("a");
  link.href = "#";
  link.textContent = "..";
  link.onclick = (e) => e.preventDefault();
  mainRowDiv.appendChild(link);
  nameDiv.appendChild(mainRowDiv);
  listItem.appendChild(nameDiv);

  listItem.appendChild(document.createElement("div"));
  listItem.appendChild(document.createElement("div"));
  listItem.appendChild(document.createElement("div"));

  return listItem;
}

function renderFiles() {
  const fragment = document.createDocumentFragment();

  if (_directory !== "") {
    fragment.appendChild(createParentDirItem(splitPath(_directory).directory));
  }

  _data.forEach((file) => fragment.appendChild(createFileListItem(file)));

  byId("file-list").replaceChildren(fragment);
  applyFileFilter();
}

function formatDate(dateString) {
  if (!dateString) return "";

  const date = new Date(dateString);
  if (isNaN(date.getTime())) return "";

  return date.toLocaleDateString() + ' ' + date.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

function formatFileSize(size) {
  if (size === 0) return "0 Bytes";
  const units = ["Bytes", "KB", "MB", "GB", "TB"];
  const i = Math.min(units.length - 1, Math.floor(Math.log(size) / Math.log(1024)));

  if (i === 0) {
    return `${size} ${units[i]}`;
  }

  return `${(size / Math.pow(1024, i)).toFixed(2)} ${units[i]}`;
}

function updateSortIndicators() {
  for (const column of ["name", "size", "date"]) {
    const icon = _sortOrders[column] === "asc" ? SVG_ICONS.sortAsc : SVG_ICONS.sortDesc;
    byId(`${column}-sort-indicator`).innerHTML = column === _sortColumn ? icon : "";
  }
}

function toggleSort(column) {
  if (_sortColumn === column) {
    _sortOrders[column] = _sortOrders[column] === "asc" ? "desc" : "asc";
  } else {
    _sortColumn = column;
  }

  sortFiles();
  updateSortIndicators();
  renderFiles();
  return false;
}

function sortFiles() {
  const direction = _sortOrders[_sortColumn] === "asc" ? 1 : -1;
  const time = (file) => (file.date ? new Date(file.date).getTime() : 0) || 0;

  _data.sort((a, b) => {
    if (a.isDir !== b.isDir) return a.isDir ? -1 : 1;

    let result;
    if (_sortColumn === "size") {
      result = a.size - b.size;
    } else if (_sortColumn === "date") {
      result = time(a) - time(b);
    } else {
      result = 0;
    }

    if (result === 0) {
      result = a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
    }
    return result * direction;
  });
}

function applyFileFilter() {
  const searchTerm = byId("search-input").value.toLowerCase();

  byId("file-list").querySelectorAll(".file-item").forEach((item) => {
    const name = item.dataset.name;
    item.style.display = name === undefined || name.includes(searchTerm) ? "" : "none";
  });
}

function filterFiles() {
  clearTimeout(_searchTimer);
  _searchTimer = setTimeout(applyFileFilter, 200);
}

function newFolder() {
  let folderName = prompt("Enter the folder name:");
  if (folderName === null || folderName.trim() === "") return;

  folderName = folderName.trim();
  fetch(`folder?q=${encodeURIComponent(joinPath(_directory, folderName))}`, { method: "POST" })
    .then((response) => {
      if (response.ok) {
        showStatusMessage("main-status", "Folder created successfully!", "success");
        refreshFiles();
      } else {
        showStatusMessage("main-status", "Failed to create folder", "error");
      }
    })
    .catch((error) => {
      console.error("Error:", error);
      showStatusMessage("main-status", "Error creating folder", "error");
    });
}

function uploadFile() {
  const fileInput = document.createElement("input");
  fileInput.type = "file";
  fileInput.multiple = true;

  fileInput.addEventListener("change", () => {
    enqueueFiles(fileInput.files, _directory);
  });

  fileInput.click();
}

function enqueueFiles(files, targetDir) {
  UploadQueue.enqueue(Array.from(files).map((file) => ({ path: joinPath(targetDir, file.name), file })));
}

async function uploadBlob(filePath, blob, onProgress) {
  const { directory, filename } = splitPath(filePath);
  let offset = 0;

  while (true) {
    if (onProgress) onProgress(offset);

    const chunk = blob.slice(offset, offset + UPLOAD_CHUNK_SIZE);
    const response = await fetch(`/upload?offset=${offset}&q=${encodeURIComponent(directory)}&file=${encodeURIComponent(filename)}&length=${blob.size}`, {
      method: "POST",
      body: chunk
    });
    if (!response.ok) {
      throw new Error(`Upload failed with status ${response.status}`);
    }

    const written = parseInt(await response.text(), 10);
    if (chunk.size === 0 || (Number.isFinite(written) && written >= blob.size)) {
      return;
    }
    offset += chunk.size;
  }
}

function readEntry(entry) {
  return new Promise((resolve, reject) => entry.file(resolve, reject));
}

function readDirectory(directoryEntry) {
  const reader = directoryEntry.createReader();
  const entries = [];
  return new Promise((resolve, reject) => {
    const next = () => {
      reader.readEntries((batch) => {
        if (batch.length === 0) {
          resolve(entries);
          return;
        }
        entries.push(...batch);
        next();
      }, reject);
    };
    next();
  });
}

async function collectUploadJobs(entries, targetDir, jobs) {
  for (const entry of entries) {
    const path = joinPath(targetDir, entry.name);
    if (entry.isFile) {
      jobs.push({ path, file: await readEntry(entry) });
    } else if (entry.isDirectory) {
      await fetch(`/folder?q=${encodeURIComponent(path)}`, { method: 'POST' }).catch(() => {});
      await collectUploadJobs(await readDirectory(entry), path, jobs);
    }
  }
}

async function uploadDataTransferToDir(dataTransfer, targetDir) {
  const entries = Array.from(dataTransfer.items || [])
    .filter((item) => item.kind === 'file')
    .map((item) => item.webkitGetAsEntry())
    .filter(Boolean);

  if (entries.length === 0) {
    enqueueFiles(dataTransfer.files, targetDir);
    return;
  }

  showStatusMessage("main-status", "Preparing upload...", "info", true);
  const jobs = [];
  try {
    await collectUploadJobs(entries, targetDir, jobs);
  } catch (error) {
    showStatusMessage("main-status", `✗ Could not read dropped files: ${error.message}`, "error", true);
    return;
  }
  UploadQueue.enqueue(jobs);
}

async function moveFileToDir(sourcePath, targetDir) {
  const fileName = baseName(sourcePath);
  const destPath = joinPath(targetDir, fileName);

  if (sourcePath === destPath) return;

  showStatusMessage("main-status", `Moving ${fileName}...`, "info", true);
  try {
    const response = await fetch(`/move?q=${encodeURIComponent(sourcePath)}&dest=${encodeURIComponent(destPath)}`, { method: "POST" });
    if (response.ok) {
      showStatusMessage("main-status", `✓ Moved ${fileName}`, "success");
      refreshFiles();
    } else if (response.status === 409) {
      showStatusMessage("main-status", `✗ ${fileName} already exists in target folder`, "error", true);
    } else {
      showStatusMessage("main-status", `✗ Failed to move ${fileName}`, "error", true);
    }
  } catch (error) {
    showStatusMessage("main-status", `✗ Move failed: ${error.message}`, "error", true);
  }
}

function isExternalFileDrag(e) {
  return e.dataTransfer && e.dataTransfer.types && e.dataTransfer.types.includes('Files');
}

function isInternalMoveDrag(e) {
  return e.dataTransfer && e.dataTransfer.types && e.dataTransfer.types.includes(VPX_INTERNAL_MIME);
}

function isSelfOrAncestorMove(sourcePath, targetDir) {
  if (splitPath(sourcePath).directory === (targetDir || '')) return true;
  if (targetDir === sourcePath) return true;
  if (targetDir && targetDir.startsWith(sourcePath + '/')) return true;
  return false;
}

function setupDropTarget(element, getTargetDir, options = {}) {
  const { acceptInternalMove = true } = options;
  let counter = 0;

  const accepts = (e) => isExternalFileDrag(e) || (acceptInternalMove && isInternalMoveDrag(e));
  const rejectsMove = (e) => acceptInternalMove && isInternalMoveDrag(e) && _activeDragSource &&
    isSelfOrAncestorMove(_activeDragSource, getTargetDir());

  element.addEventListener("dragenter", (e) => {
    if (!accepts(e) || rejectsMove(e)) return;
    e.preventDefault();
    e.stopPropagation();
    counter++;
    element.classList.add("drag-over");
  });

  element.addEventListener("dragover", (e) => {
    if (!accepts(e) || rejectsMove(e)) return;
    e.preventDefault();
    e.stopPropagation();
    e.dataTransfer.dropEffect = isInternalMoveDrag(e) ? "move" : "copy";
  });

  element.addEventListener("dragleave", (e) => {
    if (!accepts(e)) return;
    counter--;
    if (counter <= 0) {
      counter = 0;
      element.classList.remove("drag-over");
    }
  });

  element.addEventListener("drop", async (e) => {
    if (!accepts(e)) return;
    e.preventDefault();
    e.stopPropagation();
    counter = 0;
    element.classList.remove("drag-over");

    const targetDir = getTargetDir();

    if (acceptInternalMove && isInternalMoveDrag(e)) {
      const sourcePath = e.dataTransfer.getData(VPX_INTERNAL_MIME);
      if (sourcePath && !isSelfOrAncestorMove(sourcePath, targetDir)) {
        await moveFileToDir(sourcePath, targetDir);
      }
      return;
    }

    await uploadDataTransferToDir(e.dataTransfer, targetDir);
  });
}

function setupFileDragSource(element, sourcePath) {
  element.draggable = true;

  element.addEventListener("dragstart", (e) => {
    e.dataTransfer.effectAllowed = "move";
    e.dataTransfer.setData(VPX_INTERNAL_MIME, sourcePath);
    _activeDragSource = sourcePath;
    element.classList.add("dragging");
  });

  element.addEventListener("dragend", () => {
    _activeDragSource = null;
    element.classList.remove("dragging");
  });
}

function setupDragAndDrop() {
  let dragCounter = 0;

  document.addEventListener("dragenter", (e) => {
    if (!isExternalFileDrag(e)) return;
    e.preventDefault();
    dragCounter++;
    document.body.classList.add("dragging-files");
  }, true);

  document.addEventListener("dragover", (e) => {
    if (!isExternalFileDrag(e)) return;
    e.preventDefault();
    e.dataTransfer.dropEffect = "none";
  }, true);

  document.addEventListener("dragleave", (e) => {
    if (!isExternalFileDrag(e)) return;
    dragCounter--;
    if (dragCounter <= 0) {
      dragCounter = 0;
      document.body.classList.remove("dragging-files");
    }
  }, true);

  document.addEventListener("drop", (e) => {
    if (!isExternalFileDrag(e)) return;
    dragCounter = 0;
    document.body.classList.remove("dragging-files");
  }, true);

  setupDropTarget(byId("file-list"), () => _directory, { acceptInternalMove: false });
}

async function performFileOperation(url, method, messages) {
  showStatusMessage("main-status", messages.loading, "info", true);

  try {
    const response = await fetch(url, { method });

    if (response.ok) {
      showStatusMessage("main-status", messages.success, "success");
      refreshFiles();
    } else {
      showStatusMessage("main-status", messages.statusCodes?.[response.status] || messages.error, "error");
    }
  } catch (error) {
    console.error("Error:", error);
    showStatusMessage("main-status", messages.error, "error");
  }
}

function deleteFile(fileName) {
  if (!confirm(`Are you sure you want to delete ${fileName}?`)) return;

  performFileOperation(`delete?q=${encodeURIComponent(joinPath(_directory, fileName))}`, 'DELETE', {
    loading: `Deleting ${fileName}...`,
    success: `Deleted ${fileName}`,
    error: `Failed to delete ${fileName}`
  });
}

function extractFile(fileName) {
  performFileOperation(`extract?q=${encodeURIComponent(joinPath(_directory, fileName))}`, 'POST', {
    loading: `Extracting ${fileName}...`,
    success: `Extracted ${fileName}`,
    error: `Failed to extract ${fileName}`
  });
}

function renameFile(fileName) {
  const newName = prompt(`Rename ${fileName} to:`, fileName);
  if (!newName || newName === fileName) return;

  performFileOperation(`rename?q=${encodeURIComponent(joinPath(_directory, fileName))}&name=${encodeURIComponent(newName)}`, 'POST', {
    loading: `Renaming ${fileName}...`,
    success: `Renamed ${fileName}`,
    error: `Failed to rename ${fileName}`,
    statusCodes: {
      409: `${newName} already exists`,
      404: `${fileName} not found`
    }
  });
}

function downloadFile(filePath) {
  const link = document.createElement('a');
  link.href = downloadUrl(filePath);
  link.download = baseName(filePath);
  link.style.display = 'none';
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
}

function downloadCurrentFile() {
  if (_currentFilePath) {
    downloadFile(_currentFilePath);
  }
}

function showContextMenu(event, file) {
  closeContextMenu();

  const menuItems = [];
  const kind = file.isDir ? null : FileTypeHelper.viewerKind(file.ext);

  if (kind) {
    const isEditable = FileTypeHelper.isEditable(file.ext);
    menuItems.push({
      icon: isEditable ? SVG_ICONS.edit : SVG_ICONS.logStream,
      text: isEditable ? 'Edit' : 'View',
      action: () => openViewer(file.name, kind)
    });
  }

  if (!file.isDir && FileTypeHelper.isExtractable(file.ext)) {
    menuItems.push({ icon: SVG_ICONS.extract, text: 'Extract', action: () => extractFile(file.name) });
  }

  if (!file.isDir) {
    menuItems.push({ icon: SVG_ICONS.download, text: 'Download', action: () => downloadFile(joinPath(_directory, file.name)) });
  }

  menuItems.push({ icon: SVG_ICONS.rename, text: 'Rename', action: () => renameFile(file.name) });
  menuItems.push({ icon: SVG_ICONS.delete, text: 'Delete', action: () => deleteFile(file.name) });

  const menu = document.createElement('div');
  menu.className = 'context-menu';
  menu.style.position = 'fixed';
  menu.style.left = event.clientX + 'px';
  menu.style.top = event.clientY + 'px';
  menu.style.zIndex = '1000';

  menuItems.forEach(item => {
    const menuItem = document.createElement('div');
    menuItem.className = 'context-menu-item';
    menuItem.innerHTML = `
      <span class="context-menu-icon">${item.icon}</span>
      <span class="context-menu-text">${item.text}</span>
    `;
    menuItem.onclick = () => {
      closeContextMenu();
      item.action();
    };
    menu.appendChild(menuItem);
  });

  document.body.appendChild(menu);
  _currentContextMenu = menu;

  const rect = menu.getBoundingClientRect();
  if (rect.right > window.innerWidth) {
    menu.style.left = Math.max(0, event.clientX - rect.width) + 'px';
  }
  if (rect.bottom > window.innerHeight) {
    menu.style.top = Math.max(0, event.clientY - rect.height) + 'px';
  }
}

function closeContextMenu() {
  if (_currentContextMenu) {
    _currentContextMenu.remove();
    _currentContextMenu = null;
  }
}

function toggleDropdown(id) {
  const dropdown = byId(id);
  const show = !dropdown.classList.contains('show');
  hideDropdowns();
  dropdown.classList.toggle('show', show);
}

function hideDropdowns() {
  document.querySelectorAll('.actions-dropdown-content.show').forEach((dropdown) => dropdown.classList.remove('show'));
}

function menuAction(action) {
  hideDropdowns();
  action();
  return false;
}

function updateBreadcrumb(currentPath, fileName = null, containerId = 'breadcrumb') {
  const breadcrumb = byId(containerId);
  breadcrumb.innerHTML = '';

  const addLink = (text, path, isCurrent) => {
    const item = document.createElement('a');
    item.className = isCurrent ? 'breadcrumb-item current' : 'breadcrumb-item';
    item.href = hashFor(path);
    item.textContent = text;
    item.onclick = (e) => {
      e.preventDefault();
      if (!isCurrent) {
        confirmUnsavedChanges(() => navigateToPath(path));
      }
    };
    breadcrumb.appendChild(item);
  };

  const addSeparator = () => {
    const separator = document.createElement('span');
    separator.className = 'breadcrumb-separator';
    separator.textContent = '/';
    breadcrumb.appendChild(separator);
  };

  addLink('My Drive', '', !currentPath && !fileName);

  const parts = currentPath ? currentPath.split('/').filter(part => part.length > 0) : [];
  let buildPath = '';

  parts.forEach((part, index) => {
    addSeparator();
    buildPath = joinPath(buildPath, part);
    addLink(part, buildPath, index === parts.length - 1 && !fileName);
  });

  if (fileName) {
    addSeparator();

    const fileItem = document.createElement('span');
    fileItem.className = 'breadcrumb-item current';
    fileItem.textContent = fileName;
    if (containerId === VIEWERS.text.breadcrumb) {
      fileItem.id = 'editor-breadcrumb-filename';
    }
    breadcrumb.appendChild(fileItem);
  }
}

function hideViewers() {
  _viewToken++;

  for (const viewer of Object.values(VIEWERS)) {
    byId(viewer.container).style.display = "none";

    if (viewer.media) {
      const element = byId(viewer.media);
      if (element.pause) element.pause();
      element.removeAttribute("src");
      if (element.load) element.load();
    }
  }

  if (_editorView) {
    _editorView.destroy();
    _editorView = null;
  }

  byId("main").style.display = "flex";
  _currentFilePath = null;
  _isViewingFile = false;
  _viewerPushed = false;
  _originalContent = null;
  _hasChanges = false;
}

async function createEditor(content, fileName, readOnly) {
  const container = byId("editor-content");

  try {
    _editorView = await createMonacoEditor(container, content, {
      readOnly: readOnly,
      fileName: fileName,
      theme: 'light'
    });
  } catch (error) {
    console.error('Failed to create Monaco editor:', error);
    _editorView = null;
    container.innerHTML = '<div class="monaco-error"></div>';
    container.firstChild.textContent = `Failed to load editor. Error: ${error.message}`;
  }
}

async function openViewer(fileName, kind, push = true) {
  const directory = _directory;
  const filePath = joinPath(directory, fileName);
  const token = ++_viewToken;
  let text = null;

  if (kind === "text") {
    try {
      const response = await fetch(downloadUrl(filePath));
      if (!response.ok) throw new Error(`Download failed with status ${response.status}`);
      text = await response.text();
    } catch (error) {
      console.error("Error:", error);
      if (token === _viewToken) {
        showStatusMessage("main-status", `Error loading ${fileName}`, "error");
      }
      return;
    }
    if (token !== _viewToken) return;
  }

  hideViewers();

  const viewer = VIEWERS[kind];
  _currentFilePath = filePath;
  _isViewingFile = true;
  _viewerPushed = push;

  if (push) {
    pushHistory(hashFor(directory, fileName));
  }

  updateBreadcrumb(directory, fileName, viewer.breadcrumb);
  byId("main").style.display = "none";
  byId(viewer.container).style.display = "flex";

  if (kind === "text") {
    const viewToken = _viewToken;
    _originalContent = text;
    _isReadOnly = FileTypeHelper.isReadOnly(extensionOf(fileName));
    updateEditorMenu();

    await createEditor(text, fileName, _isReadOnly);
    if (viewToken !== _viewToken) {
      if (_editorView) {
        _editorView.destroy();
        _editorView = null;
      }
      return;
    }
    if (_editorView) {
      _editorView.focus();
    }
    return;
  }

  const element = byId(viewer.media);
  if (kind === "image") {
    element.style.opacity = "0.5";
    element.alt = fileName;
    element.onload = () => { element.style.opacity = "1"; };
    element.onerror = () => {
      element.style.opacity = "1";
      element.alt = "Failed to load image";
    };
  }
  element.src = downloadUrl(filePath);
}

function closeViewer() {
  if (!_isViewingFile) return;

  confirmUnsavedChanges(() => {
    _hasChanges = false;
    if (_viewerPushed) {
      history.back();
    } else {
      navigateToPath(_directory);
    }
  });
}

function unsavedChangesMessage() {
  const fileName = _currentFilePath ? baseName(_currentFilePath) : 'file';
  return `You have unsaved changes in ${fileName}. Are you sure you want to leave without saving?`;
}

function confirmUnsavedChanges(callback) {
  if (!_hasChanges || confirm(unsavedChangesMessage())) {
    callback();
  }
}

function setHasChanges(hasChanges) {
  _hasChanges = hasChanges;
  updateEditorMenu();

  const filenameElement = byId('editor-breadcrumb-filename');
  if (filenameElement && _currentFilePath) {
    const fileName = baseName(_currentFilePath);
    filenameElement.textContent = hasChanges ? fileName + ' *' : fileName;
    filenameElement.classList.toggle('has-changes', hasChanges);
  }
}

function checkForChanges() {
  if (!_editorView || _originalContent === null || _isReadOnly) return;

  const hasChanges = _editorView.editor.getValue() !== _originalContent;
  if (hasChanges !== _hasChanges) {
    setHasChanges(hasChanges);
  }
}

function saveCurrentFile() {
  if (!_editorView || !_currentFilePath || _isReadOnly || !_hasChanges || _isSaving) return;

  const filePath = _currentFilePath;
  const content = _editorView.editor.getValue();

  _isSaving = true;
  showStatusMessage("editor-status", "Saving...", "info", true);
  uploadBlob(filePath, new Blob([content])).then(() => {
    showStatusMessage("editor-status", "File saved successfully!", "success");
    if (_currentFilePath === filePath) {
      _originalContent = content;
      checkForChanges();
    }
  }).catch((error) => {
    console.error("Save failed:", error);
    showStatusMessage("editor-status", "Save failed", "error");
  }).finally(() => {
    _isSaving = false;
  });
}

function revertChanges() {
  if (_editorView && _originalContent !== null && _hasChanges) {
    _editorView.editor.setValue(_originalContent);
    showStatusMessage("editor-status", "Changes reverted", "info");
  }
}

function updateEditorMenu() {
  const saveAction = byId('editor-save-action');
  const revertAction = byId('editor-revert-action');

  saveAction.style.display = _isReadOnly ? 'none' : 'block';
  revertAction.style.display = _isReadOnly ? 'none' : 'block';
  saveAction.classList.toggle('disabled', !_hasChanges);
  revertAction.classList.toggle('disabled', !_hasChanges);
  byId('editor-download-action').classList.toggle('disabled', _hasChanges);
}

function toggleLogViewer() {
  if (byId('log-viewer').style.display === 'flex') {
    closeLogViewer();
  } else {
    document.body.classList.remove('dragging-files');
    byId('log-viewer').style.display = 'flex';
    connectToLogStream();
  }
}

function closeLogViewer() {
  byId('log-viewer').style.display = 'none';
  if (_logEventSource) {
    _logEventSource.close();
    _logEventSource = null;
    byId('log-status').textContent = 'Disconnected';
  }
}

function connectToLogStream() {
  if (_logEventSource) {
    _logEventSource.close();
  }

  byId('log-status').textContent = 'Connecting...';

  const eventSource = new EventSource('/log-stream');
  _logEventSource = eventSource;

  eventSource.onopen = () => {
    byId('log-status').textContent = 'Connected';
    resetLogEntries();
  };

  eventSource.onmessage = (event) => {
    addLogEntry(event.data);
  };

  eventSource.onerror = () => {
    if (_logEventSource !== eventSource) return;
    byId('log-status').textContent = 'Connection error';
    if (eventSource.readyState === EventSource.CLOSED) {
      setTimeout(() => {
        if (_logEventSource === eventSource) {
          connectToLogStream();
        }
      }, 3000);
    }
  };
}

function logEntryMatches(logText, filter) {
  return filter === '' || logText.toLowerCase().includes(filter);
}

function resetLogEntries() {
  _logEntries = [];
  byId('log-content').replaceChildren();
  updateLogCount();
}

function addLogEntry(logText) {
  const logContent = byId('log-content');
  const filter = byId('log-filter').value.toLowerCase();

  _logEntries.push(logText);
  while (_logEntries.length > MAX_LOG_ENTRIES) {
    _logEntries.shift();
    logContent.firstChild.remove();
  }

  const logEntry = document.createElement('div');
  logEntry.className = 'log-entry';
  logEntry.textContent = logText;
  logEntry.style.display = logEntryMatches(logText, filter) ? 'block' : 'none';
  logContent.appendChild(logEntry);

  updateLogCount();

  if (byId('auto-scroll').checked) {
    logContent.scrollTop = logContent.scrollHeight;
  }
}

function updateLogCount() {
  const filter = byId('log-filter').value.toLowerCase();
  const total = _logEntries.length;

  if (filter === '') {
    byId('log-count').textContent = `${total} entries`;
  } else {
    const visible = _logEntries.filter((logText) => logEntryMatches(logText, filter)).length;
    byId('log-count').textContent = `${visible} visible (${total} total)`;
  }
}

function applyLogFilter() {
  const filter = byId('log-filter').value.toLowerCase();

  byId('log-content').querySelectorAll('.log-entry').forEach((entry) => {
    entry.style.display = logEntryMatches(entry.textContent, filter) ? 'block' : 'none';
  });

  updateLogCount();
}

function filterLogs() {
  clearTimeout(_logFilterTimer);
  _logFilterTimer = setTimeout(applyLogFilter, 200);
}

function clearLogs() {
  const logStatus = byId('log-status');
  const originalText = logStatus.textContent;
  const restoreStatus = () => setTimeout(() => { logStatus.textContent = originalText; }, 2000);

  fetch('/command?cmd=cls', { method: 'POST' })
    .then((response) => {
      logStatus.textContent = response.ok ? 'Logs cleared' : 'Error clearing server logs';
    })
    .catch((error) => {
      console.error('Error clearing logs:', error);
      logStatus.textContent = 'Error clearing server logs';
    })
    .finally(() => {
      resetLogEntries();
      restoreStatus();
    });
}

function downloadLogs() {
  const blob = new Blob([_logEntries.join('\n')], { type: 'text/plain' });
  const url = URL.createObjectURL(blob);

  const link = document.createElement('a');
  link.href = url;
  link.download = `vpinball-logs-${new Date().toISOString().slice(0, 19).replace(/:/g, '-')}.txt`;
  link.style.display = 'none';
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);

  URL.revokeObjectURL(url);
}

function refreshTables() {
  showStatusMessage("main-status", "Refreshing tables...", "info");

  fetch('/command?cmd=refresh_tables', { method: 'POST' })
    .then(response => {
      if (response.ok) {
        showStatusMessage("main-status", "Tables refreshed successfully", "success");
        refreshFiles();
      } else {
        showStatusMessage("main-status", "Failed to refresh tables", "error");
      }
    })
    .catch(error => {
      console.error('Error refreshing tables:', error);
      showStatusMessage("main-status", "Error refreshing tables", "error");
    });
}

async function routeFromLocation() {
  const target = currentHashPath();
  const token = ++_routeToken;

  hideViewers();

  if (!target) {
    showDirectory('');
    return;
  }

  const { directory, filename } = splitPath(target);
  let entries;
  try {
    entries = await requestFiles(directory);
  } catch (error) {
    if (token === _routeToken) showDirectory(target);
    return;
  }
  if (token !== _routeToken) return;

  const entry = entries.find((candidate) => candidate.name === filename);
  if (entry && !entry.isDir) {
    _listToken++;
    applyListing(directory, entries);
    const kind = FileTypeHelper.viewerKind(entry.ext);
    if (kind) {
      openViewer(entry.name, kind, false);
    }
  } else {
    showDirectory(target);
  }
}

function handlePopState(event) {
  if (_ignoreNextPop) {
    _ignoreNextPop = false;
    return;
  }

  hideDropdowns();
  closeContextMenu();

  const index = event.state && typeof event.state.index === 'number' ? event.state.index : null;

  if (_hasChanges && !confirm(unsavedChangesMessage())) {
    _ignoreNextPop = true;
    history.go(index === null ? -1 : _historyIndex - index);
    return;
  }

  if (index === null) {
    _historyIndex++;
    history.replaceState({ index: _historyIndex }, '', window.location.href);
  } else {
    _historyIndex = index;
  }

  routeFromLocation();
}

function handleKeyDown(e) {
  if (e.key === 'Escape') {
    if (_currentContextMenu) {
      closeContextMenu();
    } else if (document.querySelector('.actions-dropdown-content.show')) {
      hideDropdowns();
    } else if (byId('log-viewer').style.display === 'flex') {
      closeLogViewer();
    } else {
      closeViewer();
    }
    return;
  }

  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's' && _isViewingFile && _editorView) {
    e.preventDefault();
    saveCurrentFile();
  }
}

function startup() {
  setupDragAndDrop();

  document.addEventListener('click', (e) => {
    if (_currentContextMenu && !_currentContextMenu.contains(e.target)) {
      closeContextMenu();
    }

    document.querySelectorAll('.actions-dropdown-content.show').forEach((dropdown) => {
      if (!dropdown.parentElement.contains(e.target)) {
        dropdown.classList.remove('show');
      }
    });
  });

  window.addEventListener('popstate', handlePopState);
  window.addEventListener('beforeunload', (e) => {
    if (_hasChanges) {
      e.preventDefault();
      e.returnValue = unsavedChangesMessage();
    }
  });
  document.addEventListener('keydown', handleKeyDown);

  byId('search-input').addEventListener('input', filterFiles);
  byId('log-filter').addEventListener('input', filterLogs);

  if (history.state && typeof history.state.index === 'number') {
    _historyIndex = history.state.index;
  } else {
    history.replaceState({ index: _historyIndex }, '', window.location.href);
  }

  fetchInfo().catch((error) => console.error('Error fetching info:', error));
  connectStatusWebSocket();
  routeFromLocation();
}

document.addEventListener("DOMContentLoaded", startup);
