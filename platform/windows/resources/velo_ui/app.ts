// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {VeloUiObserverInterface} from './velo_ui.mojom-webui.js';
import {VeloUi, VeloUiObserverReceiver} from './velo_ui.mojom-webui.js';

interface DeviceInfo {
  id: string;
  name: string;
  platform: string;
}

interface UserInfo {
  id: string;
  username: string;
  display_name: string;
  avatar_file_id: string;
  password_change_required: boolean;
}

interface ChannelInfo {
  id: string;
  name: string;
  kind: string;
  unread_count?: number;
  last_message?: {
    preview?: string;
    sender_name?: string;
  };
}

interface AttachmentInfo {
  file_id: string;
  kind?: string;
  name?: string;
  mime?: string;
  size?: number;
  sha256?: string;
  download_url?: string;
  sticker?: boolean;
}

interface MessageInfo {
  id: string;
  channel_id: string;
  sender_id: string;
  sender_name: string;
  body: string;
  kind: string;
  attachments?: AttachmentInfo[];
  created_at_ms?: number;
  server_seq?: number;
  status?: string;
}

interface BootstrapInfo {
  auth_state?: string;
  base_url?: string;
  device?: DeviceInfo;
  user?: UserInfo;
  channels?: ChannelInfo[];
}

interface AuthStatePayload {
  state?: string;
}

interface ErrorPayload {
  code?: string;
  message?: string;
}

interface ChannelsPayload {
  channels?: ChannelInfo[];
}

interface ChannelPayload {
  channel?: ChannelInfo;
}

interface ChannelClosedPayload {
  channel_id?: string;
}

interface MessagePayload {
  message?: MessageInfo;
}

interface MessageDeletedPayload {
  channel_id?: string;
  message_id?: string;
}

interface SignalingStatePayload {
  state?: string;
}

interface PickedFilePayload {
  path?: string;
  name?: string;
  mime?: string;
  size_bytes?: number;
}

interface UploadEventPayload {
  upload_id?: number;
  overall_progress?: number;
  phase?: string;
  delay_ms?: number;
  code?: string;
  message?: string;
  file?: {
    id?: string;
    mime?: string;
    kind?: string;
    size_bytes?: number;
    sha256?: string;
    content_url?: string;
  };
}

interface DownloadEventPayload {
  download_id?: number;
  downloaded_bytes?: number;
  total_bytes?: number;
  delay_ms?: number;
  code?: string;
  message?: string;
  file?: {
    id?: string;
    mime?: string;
    kind?: string;
    variant?: string;
    size_bytes?: number;
    sha256?: string;
    local_path?: string;
  };
}

type TaskType = 'upload'|'download';
type DownloadPurpose = 'open'|'save';

interface TransferTask {
  id: string;
  type: TaskType;
  purpose?: DownloadPurpose;
  name: string;
  status: string;
  progress: number;
  error?: string;
  channelId?: string;
  fileId?: string;
  variant?: string;
  localPath?: string;
  destinationPath?: string;
}

const handler = VeloUi.getRemote();

const views = {
  restoring: document.getElementById('restoring-view') as HTMLElement,
  login: document.getElementById('login-view') as HTMLElement,
  password: document.getElementById('password-view') as HTMLElement,
  home: document.getElementById('home-view') as HTMLElement,
};

const eventLog = document.getElementById('event-log') as HTMLElement;
const authBadge = document.getElementById('auth-badge') as HTMLElement;
const connectionStatus =
    document.getElementById('connection-status') as HTMLElement;
const authError = document.getElementById('auth-error') as HTMLElement;
const passwordError =
    document.getElementById('password-error') as HTMLElement;
const serverInfo = document.getElementById('server-info') as HTMLElement;
const deviceNameInput =
    document.getElementById('device-name') as HTMLInputElement;
const usernameInput = document.getElementById('username') as HTMLInputElement;
const passwordInput = document.getElementById('password') as HTMLInputElement;
const oldPasswordInput =
    document.getElementById('old-password') as HTMLInputElement;
const newPasswordInput =
    document.getElementById('new-password') as HTMLInputElement;
const userAvatar = document.getElementById('user-avatar') as HTMLElement;
const userName = document.getElementById('user-name') as HTMLElement;
const userHandle = document.getElementById('user-handle') as HTMLElement;
const channelList = document.getElementById('channel-list') as HTMLElement;
const taskList = document.getElementById('task-list') as HTMLElement;
const channelTitle = document.getElementById('channel-title') as HTMLElement;
const channelSubtitle =
    document.getElementById('channel-subtitle') as HTMLElement;
const chatStatus = document.getElementById('chat-status') as HTMLElement;
const messagesElement = document.getElementById('messages') as HTMLElement;
const composer = document.getElementById('composer') as HTMLFormElement;
const messageInput =
    document.getElementById('message-input') as HTMLInputElement;
const attachButton =
    document.getElementById('attach-button') as HTMLButtonElement;

let device: DeviceInfo = {id: '', name: '', platform: 'windows'};
let currentUser: UserInfo|null = null;
let authState = 'logged_out';
let channels: ChannelInfo[] = [];
let activeChannelId = '';
const messagesByChannel = new Map<string, Map<string, MessageInfo>>();
const uploadTasks = new Map<string, TransferTask>();
const downloadTasks = new Map<string, TransferTask>();

function parseJson<T>(text: string, fallback: T): T {
  try {
    return JSON.parse(text) as T;
  } catch {
    return fallback;
  }
}

function normalizeId(value: unknown): string {
  const number = Number(value ?? 0);
  return String(Math.trunc(Number.isFinite(number) ? number : 0));
}

function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) {
    return '';
  }
  if (bytes < 1024) {
    return `${bytes} B`;
  }
  if (bytes < 1024 * 1024) {
    return `${(bytes / 1024).toFixed(1)} KB`;
  }
  return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
}

function logEvent(line: string): void {
  const now = new Date().toLocaleTimeString();
  eventLog.textContent = `${now} ${line}\n${eventLog.textContent ?? ''}`;
  if (eventLog.textContent.length > 12000) {
    eventLog.textContent = eventLog.textContent.slice(0, 12000);
  }
}

function showView(name: keyof typeof views): void {
  for (const key of Object.keys(views) as Array<keyof typeof views>) {
    views[key].hidden = key !== name;
  }
}

function setAuthError(message: string): void {
  authError.textContent = message;
  authError.hidden = message.length === 0;
}

function setPasswordError(message: string): void {
  passwordError.textContent = message;
  passwordError.hidden = message.length === 0;
}

function setChatStatus(message: string): void {
  chatStatus.textContent = message;
}

function setConnectionStatus(state: string): void {
  connectionStatus.textContent = state;
  connectionStatus.classList.toggle(
      'online', state === 'ready' || state === 'connected');
}

function renderUser(): void {
  if (!currentUser) {
    userName.textContent = 'Velo user';
    userHandle.textContent = '';
    userAvatar.textContent = 'V';
    return;
  }
  const displayName =
      currentUser.display_name || currentUser.username || 'Velo user';
  userName.textContent = displayName;
  userHandle.textContent = `@${currentUser.username || ''}`;
  userAvatar.textContent = displayName.slice(0, 1).toUpperCase();
}

function renderChannelList(): void {
  channelList.replaceChildren();
  const sorted = [...channels].sort((a, b) => {
    if (a.kind !== b.kind) {
      return a.kind === 'text' ? -1 : 1;
    }
    return a.name.localeCompare(b.name);
  });
  for (const channel of sorted) {
    const item = document.createElement('li');
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'channel-item';
    if (channel.id === activeChannelId) {
      button.classList.add('active');
    }

    const top = document.createElement('div');
    top.className = 'channel-top';
    const kind = document.createElement('span');
    kind.className = 'channel-kind';
    kind.textContent = channel.kind === 'voice' ? '◉' : '#';
    const name = document.createElement('span');
    name.className = 'channel-name';
    name.textContent = channel.name || channel.id;
    top.append(kind, name);

    if (channel.unread_count && channel.unread_count > 0) {
      const unread = document.createElement('span');
      unread.className = 'unread';
      unread.textContent = String(channel.unread_count);
      top.append(unread);
    }
    button.append(top);

    if (channel.last_message?.preview) {
      const preview = document.createElement('div');
      preview.className = 'channel-preview';
      const sender = channel.last_message.sender_name ?? '';
      preview.textContent =
          sender ? `${sender}: ${channel.last_message.preview}` :
                   channel.last_message.preview;
      button.append(preview);
    }

    button.addEventListener('click', () => {
      if (channel.kind !== 'text') {
        setChatStatus('Voice is not available on Windows yet');
        return;
      }
      handler.openChannel(channel.id);
    });
    item.append(button);
    channelList.append(item);
  }
}

function renderTask(task: TransferTask): HTMLElement {
  const row = document.createElement('div');
  row.className = 'task';
  if (task.status === 'failed') {
    row.classList.add('error');
  }

  const name = document.createElement('div');
  name.className = 'task-name';
  name.textContent = task.name;
  row.append(name);

  const status = document.createElement('div');
  status.className = 'task-status';
  let statusText = task.status;
  if (task.status === 'failed' && task.error) {
    statusText = `failed: ${task.error}`;
  } else if (task.progress > 0 && task.progress < 100 &&
             task.status !== 'completed') {
    statusText = `${task.status} ${Math.round(task.progress)}%`;
  } else if (task.status === 'completed' && task.localPath) {
    statusText = `saved: ${task.localPath}`;
  }
  status.textContent = statusText;
  row.append(status);

  const actions = document.createElement('div');
  actions.className = 'task-actions';

  if (task.status === 'failed') {
    const retry = document.createElement('button');
    retry.type = 'button';
    retry.className = 'secondary';
    retry.textContent = 'Retry';
    retry.addEventListener('click', () => {
      task.status = 'retrying';
      task.error = undefined;
      renderTasks();
      if (task.type === 'upload') {
        handler.retryUpload(BigInt(task.id));
      } else {
        handler.retryDownload(BigInt(task.id));
      }
    });
    actions.append(retry);

    const cancel = document.createElement('button');
    cancel.type = 'button';
    cancel.className = 'secondary';
    cancel.textContent = 'Remove';
    cancel.addEventListener('click', () => {
      if (task.type === 'upload') {
        handler.cancelUpload(BigInt(task.id));
        uploadTasks.delete(task.id);
      } else {
        handler.cancelDownload(BigInt(task.id));
        downloadTasks.delete(task.id);
      }
      renderTasks();
    });
    actions.append(cancel);
  } else if (task.status === 'completed') {
    if (task.localPath) {
      const open = document.createElement('button');
      open.type = 'button';
      open.className = 'secondary';
      open.textContent = 'Open';
      open.addEventListener('click', () => {
        if (task.localPath) {
          handler.openLocalPath(task.localPath);
        }
      });
      actions.append(open);
    }
    const dismiss = document.createElement('button');
    dismiss.type = 'button';
    dismiss.className = 'secondary';
    dismiss.textContent = 'Dismiss';
    dismiss.addEventListener('click', () => {
      downloadTasks.delete(task.id);
      uploadTasks.delete(task.id);
      renderTasks();
    });
    actions.append(dismiss);
  } else {
    const cancel = document.createElement('button');
    cancel.type = 'button';
    cancel.className = 'secondary';
    cancel.textContent = 'Cancel';
    cancel.addEventListener('click', () => {
      if (task.type === 'upload') {
        handler.cancelUpload(BigInt(task.id));
      } else {
        handler.cancelDownload(BigInt(task.id));
      }
    });
    actions.append(cancel);
  }

  if (actions.childElementCount > 0) {
    row.append(actions);
  }
  return row;
}

function renderTasks(): void {
  taskList.replaceChildren();
  const tasks = [...uploadTasks.values(), ...downloadTasks.values()];
  for (const task of tasks) {
    taskList.append(renderTask(task));
  }
}

async function openAttachment(attachment: AttachmentInfo): Promise<void> {
  if (!attachment.file_id) {
    return;
  }
  const variant = 'original';
  const {id} = await handler.startCachedDownload(attachment.file_id, variant);
  const key = id.toString();
  downloadTasks.set(key, {
    id: key,
    type: 'download',
    purpose: 'open',
    name: attachment.name || attachment.file_id,
    status: 'queued',
    progress: 0,
    fileId: attachment.file_id,
    variant,
  });
  renderTasks();
}

async function saveAttachment(attachment: AttachmentInfo): Promise<void> {
  if (!attachment.file_id) {
    return;
  }
  const defaultName = attachment.name || attachment.file_id;
  const {path} = await handler.pickSaveFile(defaultName);
  if (!path) {
    return;
  }
  const variant = 'original';
  const contentUrl =
      `/files/${attachment.file_id}/content?variant=${variant}`;
  const {id} = await handler.startFileDownload(
      attachment.file_id, contentUrl, defaultName,
      attachment.mime || 'application/octet-stream',
      attachment.kind || 'file', attachment.sha256 || '',
      BigInt(Math.max(0, Math.trunc(attachment.size || 0))), path);
  const key = id.toString();
  downloadTasks.set(key, {
    id: key,
    type: 'download',
    purpose: 'save',
    name: defaultName,
    status: 'queued',
    progress: 0,
    fileId: attachment.file_id,
    variant,
    destinationPath: path,
  });
  renderTasks();
}

async function pickAndUploadAttachment(): Promise<void> {
  if (!activeChannelId) {
    setChatStatus('Select a text channel before attaching files');
    return;
  }
  const channelId = activeChannelId;
  const {json} = await handler.pickUploadFile();
  const file = parseJson<PickedFilePayload>(json, {});
  if (!file.path) {
    return;
  }
  const name = file.name || file.path.split(/[\\/]/).pop() || 'attachment';
  const mime = file.mime || 'application/octet-stream';
  const {id} = await handler.startUpload(file.path, name, mime);
  const key = id.toString();
  uploadTasks.set(key, {
    id: key,
    type: 'upload',
    name,
    status: 'starting',
    progress: 0,
    channelId,
  });
  renderTasks();
}

function getActiveMessages(): MessageInfo[] {
  const map = messagesByChannel.get(activeChannelId);
  if (!map) {
    return [];
  }
  return [...map.values()].sort((a, b) => {
    const aSeq = a.server_seq ?? 0;
    const bSeq = b.server_seq ?? 0;
    if (aSeq !== bSeq && aSeq > 0 && bSeq > 0) {
      return aSeq - bSeq;
    }
    return (a.created_at_ms ?? 0) - (b.created_at_ms ?? 0);
  });
}

function renderMessages(): void {
  messagesElement.replaceChildren();
  if (!activeChannelId) {
    const empty = document.createElement('div');
    empty.className = 'empty-state';
    empty.textContent = 'Select a text channel to start chatting.';
    messagesElement.append(empty);
    return;
  }
  const messages = getActiveMessages();
  if (messages.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-state';
    empty.textContent = 'No messages yet.';
    messagesElement.append(empty);
    return;
  }
  for (const message of messages) {
    const row = document.createElement('div');
    row.className = 'message';
    if (currentUser && message.sender_id === currentUser.id) {
      row.classList.add('mine');
    }

    const meta = document.createElement('div');
    meta.className = 'message-meta';
    const time = message.created_at_ms ?
        new Date(message.created_at_ms).toLocaleTimeString() : '';
    const status = message.status === 'pending' ? ' · sending' : '';
    meta.textContent = `${message.sender_name || message.sender_id} ${time}${status}`;

    const body = document.createElement('div');
    body.className = 'message-body';
    if (message.body) {
      body.textContent = message.body;
    } else if (!message.attachments || message.attachments.length === 0) {
      body.textContent = `[${message.kind}]`;
    }
    row.append(meta, body);

    if (message.attachments && message.attachments.length > 0) {
      const attachmentList = document.createElement('div');
      attachmentList.className = 'attachment-list';
      for (const attachment of message.attachments) {
        const item = document.createElement('div');
        item.className = 'attachment';
        const label = document.createElement('span');
        label.className = 'attachment-name';
        label.textContent =
            `${attachment.sticker ? 'Sticker' : 'File'}: ${attachment.name || attachment.file_id}`;
        item.append(label);
        if (attachment.size) {
          const size = document.createElement('span');
          size.className = 'attachment-size';
          size.textContent = formatBytes(attachment.size);
          item.append(size);
        }
        if (!attachment.sticker) {
          const actions = document.createElement('div');
          actions.className = 'attachment-actions';
          const open = document.createElement('button');
          open.type = 'button';
          open.className = 'secondary';
          open.textContent = 'Open';
          open.addEventListener('click', () => {
            void openAttachment(attachment);
          });
          const save = document.createElement('button');
          save.type = 'button';
          save.className = 'secondary';
          save.textContent = 'Save as…';
          save.addEventListener('click', () => {
            void saveAttachment(attachment);
          });
          actions.append(open, save);
          item.append(actions);
        }
        attachmentList.append(item);
      }
      row.append(attachmentList);
    }

    messagesElement.append(row);
  }
  messagesElement.scrollTop = messagesElement.scrollHeight;
}

function openChannelView(channel: ChannelInfo): void {
  activeChannelId = channel.id;
  channelTitle.textContent = `# ${channel.name || channel.id}`;
  const permissionText =
      channel.kind === 'text' ? 'Text channel' : 'Voice channel';
  channelSubtitle.textContent = `${permissionText} · ${channel.id}`;
  composer.hidden = channel.kind !== 'text';
  setChatStatus('');
  renderChannelList();
  renderMessages();
}

function closeChannelView(channelId: string): void {
  if (channelId !== activeChannelId) {
    return;
  }
  activeChannelId = '';
  channelTitle.textContent = 'Select a channel';
  channelSubtitle.textContent = '';
  composer.hidden = true;
  renderChannelList();
  renderMessages();
}

function handleAuthState(state: string): void {
  authState = state;
  authBadge.textContent = state.replace(/_/g, ' ');
  logEvent(`auth.state=${state}`);
  if (state === 'restoring' || state === 'authenticating') {
    showView('restoring');
    const restoringText = document.getElementById('restoring-text');
    if (restoringText) {
      restoringText.textContent =
          state === 'restoring' ? 'Restoring session…' : 'Signing in…';
    }
    return;
  }
  if (state === 'password_change_required') {
    setPasswordError('');
    showView('password');
    return;
  }
  if (state === 'logged_in') {
    setAuthError('');
    showView('home');
    renderUser();
    renderChannelList();
    renderMessages();
    return;
  }
  if (state === 'network_unavailable') {
    showView('login');
    return;
  }
  if (state === 'logged_out' || state === 'logging_out') {
    currentUser = null;
    channels = [];
    activeChannelId = '';
    messagesByChannel.clear();
    renderUser();
    renderChannelList();
    renderMessages();
    showView('login');
  }
}

function handleUploadEvent(type: string, payload: string): void {
  const data = parseJson<UploadEventPayload>(payload, {});
  const key = normalizeId(data.upload_id);
  const task = uploadTasks.get(key);

  switch (type) {
    case 'upload.progress': {
      if (!task) {
        break;
      }
      const phase = data.phase || 'uploading';
      task.status = phase;
      task.progress = Math.max(
          0, Math.min(100, (data.overall_progress || 0) * 100));
      renderTasks();
      break;
    }
    case 'upload.retrying':
    case 'upload.recreating': {
      if (!task) {
        break;
      }
      task.status = type === 'upload.retrying' ? 'retrying' : 'recreating';
      renderTasks();
      break;
    }
    case 'upload.completed': {
      if (!task) {
        break;
      }
      const file = data.file || {};
      const fileId = file.id || '';
      const fileMime = file.mime || 'application/octet-stream';
      const fileKind = file.kind || 'file';
      const fileSize = Number(file.size_bytes || 0);
      task.status = 'completed';
      task.progress = 100;
      renderTasks();
      if (fileId) {
        if (task.channelId && task.channelId !== activeChannelId) {
          handler.openChannel(task.channelId);
        }
        handler.sendChatAttachment(
            fileId, fileKind, task.name, fileMime,
            BigInt(Math.max(0, Math.trunc(fileSize))), false);
        uploadTasks.delete(key);
        renderTasks();
      }
      break;
    }
    case 'upload.failed': {
      if (!task) {
        break;
      }
      task.status = 'failed';
      task.error = [data.code, data.message].filter(Boolean).join(': ') ||
          'upload failed';
      renderTasks();
      break;
    }
    case 'upload.canceled': {
      uploadTasks.delete(key);
      renderTasks();
      break;
    }
    default:
      break;
  }
}

function handleDownloadEvent(type: string, payload: string): void {
  const data = parseJson<DownloadEventPayload>(payload, {});
  const key = normalizeId(data.download_id);
  const task = downloadTasks.get(key);

  switch (type) {
    case 'download.progress': {
      if (!task) {
        break;
      }
      task.status = 'downloading';
      const total = Number(data.total_bytes || 0);
      const done = Number(data.downloaded_bytes || 0);
      if (total > 0) {
        task.progress = Math.max(0, Math.min(100, (done * 100) / total));
      }
      renderTasks();
      break;
    }
    case 'download.retrying': {
      if (!task) {
        break;
      }
      task.status = 'retrying';
      renderTasks();
      break;
    }
    case 'download.completed': {
      if (!task) {
        break;
      }
      const localPath = data.file?.local_path || '';
      task.status = 'completed';
      task.progress = 100;
      task.localPath = localPath;
      renderTasks();
      if (task.purpose === 'open' && localPath) {
        handler.openLocalPath(localPath);
      }
      break;
    }
    case 'download.failed': {
      if (!task) {
        break;
      }
      task.status = 'failed';
      task.error = [data.code, data.message].filter(Boolean).join(': ') ||
          'download failed';
      renderTasks();
      break;
    }
    case 'download.canceled': {
      downloadTasks.delete(key);
      renderTasks();
      break;
    }
    case 'download.cache.cleared': {
      setChatStatus('Download cache cleared');
      break;
    }
    default:
      break;
  }
}

function handleEvent(type: string, payload: string): void {
  logEvent(`event ${type} ${payload}`);
  if (type.startsWith('upload.')) {
    handleUploadEvent(type, payload);
    return;
  }
  if (type.startsWith('download.')) {
    handleDownloadEvent(type, payload);
    return;
  }
  switch (type) {
    case 'auth.state': {
      const data = parseJson<AuthStatePayload>(payload, {});
      if (data.state) {
        handleAuthState(data.state);
      }
      break;
    }
    case 'auth.user': {
      currentUser = parseJson<UserInfo>(payload, {
        id: '',
        username: '',
        display_name: '',
        avatar_file_id: '',
        password_change_required: false,
      });
      renderUser();
      renderMessages();
      break;
    }
    case 'auth.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      const message = [data.code, data.message].filter(Boolean).join(': ') ||
          'Authentication failed';
      setAuthError(message);
      if (authState !== 'logged_in') {
        showView('login');
      }
      break;
    }
    case 'auth.offline': {
      setChatStatus('Offline mode');
      logEvent('auth offline: using cached session');
      break;
    }
    case 'auth.password.changed': {
      setPasswordError('');
      break;
    }
    case 'auth.password.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      setPasswordError([data.code, data.message].filter(Boolean).join(': ') ||
                       'Password change failed');
      break;
    }
    case 'room.channels': {
      const data = parseJson<ChannelsPayload>(payload, {});
      if (Array.isArray(data.channels)) {
        channels = data.channels;
        renderChannelList();
        if (activeChannelId) {
          const active = channels.find((c) => c.id === activeChannelId);
          if (active) {
            channelTitle.textContent = `# ${active.name || active.id}`;
          }
        }
      }
      break;
    }
    case 'chat.channel.opened': {
      const data = parseJson<ChannelPayload>(payload, {});
      if (data.channel) {
        if (!channels.some((c) => c.id === data.channel?.id)) {
          channels = [...channels, data.channel];
        }
        openChannelView(data.channel);
      }
      break;
    }
    case 'chat.channel.closed': {
      const data = parseJson<ChannelClosedPayload>(payload, {});
      if (data.channel_id) {
        closeChannelView(data.channel_id);
      }
      break;
    }
    case 'chat.message.added':
    case 'chat.message.updated': {
      const data = parseJson<MessagePayload>(payload, {});
      const message = data.message;
      if (!message || !message.id || !message.channel_id) {
        break;
      }
      let channelMessages = messagesByChannel.get(message.channel_id);
      if (!channelMessages) {
        channelMessages = new Map<string, MessageInfo>();
        messagesByChannel.set(message.channel_id, channelMessages);
      }
      channelMessages.set(message.id, message);
      if (message.channel_id === activeChannelId) {
        renderMessages();
      }
      break;
    }
    case 'chat.message.deleted': {
      const data = parseJson<MessageDeletedPayload>(payload, {});
      if (data.channel_id && data.message_id) {
        messagesByChannel.get(data.channel_id)?.delete(data.message_id);
        if (data.channel_id === activeChannelId) {
          renderMessages();
        }
      }
      break;
    }
    case 'chat.channel.activity': {
      const data = parseJson<{
        channel_id?: string;
        preview?: string;
        unread_count?: number;
      }>(payload, {});
      if (data.channel_id) {
        const channel = channels.find((c) => c.id === data.channel_id);
        if (channel) {
          channel.unread_count = data.unread_count ?? channel.unread_count;
          renderChannelList();
        }
      }
      break;
    }
    case 'chat.history.loaded': {
      setChatStatus('');
      break;
    }
    case 'chat.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      setChatStatus([data.code, data.message].filter(Boolean).join(': ') ||
                    'Chat error');
      break;
    }
    case 'signaling.state': {
      const data = parseJson<SignalingStatePayload>(payload, {});
      if (data.state) {
        setConnectionStatus(data.state);
      }
      break;
    }
    default:
      break;
  }
}

class Observer implements VeloUiObserverInterface {
  onEvent(type: string, payload: string): void {
    handleEvent(type, payload);
  }
}

async function bootstrap(): Promise<void> {
  try {
    const {json} = await handler.getBootstrap();
    const info = parseJson<BootstrapInfo>(json, {});
    if (info.device) {
      device = info.device;
      if (!deviceNameInput.value) {
        deviceNameInput.value = device.name;
      }
    }
    if (info.base_url) {
      serverInfo.textContent = info.base_url;
    }
    if (info.user) {
      currentUser = info.user;
      renderUser();
    }
    if (Array.isArray(info.channels)) {
      channels = info.channels;
      renderChannelList();
    }
    if (info.auth_state === 'logged_in' ||
        info.auth_state === 'password_change_required') {
      handleAuthState(info.auth_state);
    } else {
      showView('restoring');
    }
  } catch (error) {
    logEvent(`bootstrap failed: ${String(error)}`);
    showView('login');
  }
}

function setupEvents(): void {
  document.getElementById('login-form')?.addEventListener('submit', (event) => {
    event.preventDefault();
    setAuthError('');
    const username = usernameInput.value.trim();
    const password = passwordInput.value;
    if (!username || !password) {
      setAuthError('Username and password are required');
      return;
    }
    const deviceName =
        deviceNameInput.value.trim() || device.name || 'Windows PC';
    showView('restoring');
    const restoringText = document.getElementById('restoring-text');
    if (restoringText) {
      restoringText.textContent = 'Signing in…';
    }
    handler.login(username, password, device.id, deviceName, device.platform);
  });

  document.getElementById('register-button')?.addEventListener('click', () => {
    setAuthError('');
    const username = usernameInput.value.trim();
    const password = passwordInput.value;
    if (!username || !password) {
      setAuthError('Username and password are required');
      return;
    }
    const deviceName =
        deviceNameInput.value.trim() || device.name || 'Windows PC';
    handler.register(username, password, device.id, deviceName, device.platform);
  });

  document.getElementById('password-form')?.addEventListener('submit', (event) => {
    event.preventDefault();
    setPasswordError('');
    if (!oldPasswordInput.value || !newPasswordInput.value) {
      setPasswordError('Both password fields are required');
      return;
    }
    handler.changePassword(oldPasswordInput.value, newPasswordInput.value);
    oldPasswordInput.value = '';
    newPasswordInput.value = '';
  });

  document.getElementById('password-logout')?.addEventListener('click', () => {
    handler.logout();
  });

  document.getElementById('logout-button')?.addEventListener('click', () => {
    handler.logout();
  });

  document.getElementById('create-channel-form')?.addEventListener(
      'submit', (event) => {
        event.preventDefault();
        const input =
            document.getElementById('new-channel-name') as HTMLInputElement;
        const name = input.value.trim();
        if (!name) {
          return;
        }
        handler.createChannel(name, 'text');
        input.value = '';
      });

  composer.addEventListener('submit', (event) => {
    event.preventDefault();
    const body = messageInput.value.trim();
    if (!body || !activeChannelId) {
      return;
    }
    handler.sendChatMessage(body);
    messageInput.value = '';
  });

  attachButton.addEventListener('click', () => {
    void pickAndUploadAttachment();
  });

  document.getElementById('load-older')?.addEventListener('click', () => {
    if (activeChannelId) {
      handler.loadOlderMessages(activeChannelId);
    }
  });

  document.getElementById('clear-cache')?.addEventListener('click', () => {
    handler.clearDownloadCache();
  });
}

document.addEventListener('DOMContentLoaded', () => {
  setupEvents();
  renderMessages();
  renderTasks();
  const receiver = new VeloUiObserverReceiver(new Observer());
  handler.subscribe(receiver.$.bindNewPipeAndPassRemote());
  void bootstrap().then(() => {
    handler.restoreSession();
  });
});
