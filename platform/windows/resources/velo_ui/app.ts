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

interface MessageInfo {
  id: string;
  channel_id: string;
  sender_id: string;
  sender_name: string;
  body: string;
  kind: string;
  attachments?: Array<{name?: string; kind?: string}>;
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

interface AuthErrorPayload {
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
const channelTitle = document.getElementById('channel-title') as HTMLElement;
const channelSubtitle =
    document.getElementById('channel-subtitle') as HTMLElement;
const chatStatus = document.getElementById('chat-status') as HTMLElement;
const messagesElement = document.getElementById('messages') as HTMLElement;
const composer = document.getElementById('composer') as HTMLFormElement;
const messageInput =
    document.getElementById('message-input') as HTMLInputElement;

let device: DeviceInfo = {id: '', name: '', platform: 'windows'};
let currentUser: UserInfo|null = null;
let authState = 'logged_out';
let channels: ChannelInfo[] = [];
let activeChannelId = '';
const messagesByChannel = new Map<string, Map<string, MessageInfo>>();

function parseJson<T>(text: string, fallback: T): T {
  try {
    return JSON.parse(text) as T;
  } catch {
    return fallback;
  }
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
  connectionStatus.classList.toggle('online', state === 'ready' || state === 'connected');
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
    } else if (message.attachments && message.attachments.length > 0) {
      body.textContent = message.attachments
                              .map((a) => `[${a.kind ?? 'file'}] ${a.name ?? ''}`)
                              .join('\n');
    } else {
      body.textContent = `[${message.kind}]`;
    }

    row.append(meta, body);
    messagesElement.append(row);
  }
  messagesElement.scrollTop = messagesElement.scrollHeight;
}

function openChannelView(channel: ChannelInfo): void {
  activeChannelId = channel.id;
  channelTitle.textContent = `# ${channel.name || channel.id}`;
  const permissionText = channel.kind === 'text' ? 'Text channel' : 'Voice channel';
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

function handleEvent(type: string, payload: string): void {
  logEvent(`event ${type} ${payload}`);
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
      const data = parseJson<AuthErrorPayload>(payload, {});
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
      const data = parseJson<AuthErrorPayload>(payload, {});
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
    case 'room.channel.created': {
      const data = parseJson<ChannelPayload>(payload, {});
      if (data.channel) {
        handleEvent('room.channels', JSON.stringify({channels}));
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
      const data = parseJson<AuthErrorPayload>(payload, {});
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
    case 'auth.sessions': {
      logEvent('sessions updated');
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
    const deviceName = deviceNameInput.value.trim() || device.name || 'Windows PC';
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
    const deviceName = deviceNameInput.value.trim() || device.name || 'Windows PC';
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

  document.getElementById('create-channel-form')?.addEventListener('submit', (event) => {
    event.preventDefault();
    const input = document.getElementById('new-channel-name') as HTMLInputElement;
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

  document.getElementById('load-older')?.addEventListener('click', () => {
    if (activeChannelId) {
      handler.loadOlderMessages(activeChannelId);
    }
  });
}

document.addEventListener('DOMContentLoaded', () => {
  setupEvents();
  renderMessages();
  const receiver = new VeloUiObserverReceiver(new Observer());
  handler.subscribe(receiver.$.bindNewPipeAndPassRemote());
  void bootstrap().then(() => {
    handler.restoreSession();
  });
});
