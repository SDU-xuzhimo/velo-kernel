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

interface RoomInfo {
  joined?: boolean;
  id?: string;
  name?: string;
  domain_id?: string;
}

interface ChannelInfo {
  id: string;
  name: string;
  kind: string;
  unread_count?: number;
  member_count?: number;
  last_message?: {
    preview?: string;
    sender_name?: string;
  };
  voice?: {
    count?: number;
    participants?: Array<{display_name?: string}>;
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

interface SessionInfo {
  id: string;
  device_id: string;
  device_name: string;
  platform: string;
  created_at: number;
  last_used_at: number;
  expires_at: number;
  absolute_expires_at: number;
  current: boolean;
}

interface BootstrapInfo {
  auth_state?: string;
  base_url?: string;
  ws_url?: string;
  version?: string;
  device?: DeviceInfo;
  user?: UserInfo;
  room?: RoomInfo;
  channels?: ChannelInfo[];
}

interface AuthStatePayload {
  state?: string;
}

interface ErrorPayload {
  code?: string;
  message?: string;
  request_type?: string;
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

interface RoomStatePayload {
  joined?: boolean;
  room_id?: string;
  room_name?: string;
  domain_id?: string;
}

interface SignalingStatePayload {
  state?: string;
}

interface SessionsPayload {
  sessions?: SessionInfo[];
}

interface SessionRevokedPayload {
  id?: string;
}

interface SenderUpdatedPayload {
  user_id?: string;
  display_name?: string;
  avatar_file_id?: string;
}

interface ChannelActivityPayload {
  channel_id?: string;
  preview?: string;
  unread_count?: number;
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
type UploadPurpose = 'chat'|'avatar';
type TabName = 'channels'|'profile';

interface TransferTask {
  id: string;
  type: TaskType;
  purpose?: DownloadPurpose|UploadPurpose;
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

interface KnownUser {
  id: string;
  name: string;
  avatarFileId?: string;
}

const handler = VeloUi.getRemote();

function byId<T extends HTMLElement>(id: string): T {
  const element = document.getElementById(id);
  if (!element) {
    throw new Error(`Missing UI element: ${id}`);
  }
  return element as T;
}

const views = {
  restoring: byId<HTMLElement>('restoring-view'),
  login: byId<HTMLElement>('login-view'),
  password: byId<HTMLElement>('password-view'),
  home: byId<HTMLElement>('home-view'),
};

const eventLog = byId<HTMLElement>('event-log');
const connectionStatus = byId<HTMLElement>('connection-status');
const authError = byId<HTMLElement>('auth-error');
const passwordError = byId<HTMLElement>('password-error');
const loginButton = byId<HTMLButtonElement>('login-button');
const registerButton = byId<HTMLButtonElement>('register-button');
const usernameInput = byId<HTMLInputElement>('username');
const passwordInput = byId<HTMLInputElement>('password');
const rememberAccount = byId<HTMLInputElement>('remember-account');
const oldPasswordInput = byId<HTMLInputElement>('old-password');
const newPasswordInput = byId<HTMLInputElement>('new-password');

const navChannels = byId<HTMLButtonElement>('nav-channels');
const navProfile = byId<HTMLButtonElement>('nav-profile');
const channelsLayout = byId<HTMLElement>('channels-layout');
const profileView = byId<HTMLElement>('profile-view');
const roomNameElement = byId<HTMLElement>('room-name');
const roomSubtitleElement = byId<HTMLElement>('room-subtitle');
const channelSearchInput = byId<HTMLInputElement>('channel-search');
const textChannelList = byId<HTMLUListElement>('text-channel-list');
const voiceChannelList = byId<HTMLUListElement>('voice-channel-list');
const userAvatar = byId<HTMLElement>('user-avatar');
const userName = byId<HTMLElement>('user-name');
const userHandle = byId<HTMLElement>('user-handle');

const channelTitle = byId<HTMLElement>('channel-title');
const channelSubtitle = byId<HTMLElement>('channel-subtitle');
const chatStatus = byId<HTMLElement>('chat-status');
const messagesElement = byId<HTMLElement>('messages');
const composer = byId<HTMLFormElement>('composer');
const messageInput = byId<HTMLInputElement>('message-input');
const attachButton = byId<HTMLButtonElement>('attach-button');
const memberCount = byId<HTMLElement>('member-count');
const onlineMemberList = byId<HTMLUListElement>('online-member-list');
const taskList = byId<HTMLElement>('task-list');

const profileAvatar = byId<HTMLElement>('profile-avatar');
const profileName = byId<HTMLElement>('profile-name');
const profileUsername = byId<HTMLElement>('profile-username');
const profileChannelCount = byId<HTMLElement>('profile-channel-count');
const profileDeviceCount = byId<HTMLElement>('profile-device-count');
const accountIdUsername = byId<HTMLElement>('account-id-username');
const deviceList = byId<HTMLElement>('device-list');
const profileStorageStatus = byId<HTMLElement>('profile-storage-status');

const editProfileModal = byId<HTMLElement>('edit-profile-modal');
const editProfileForm = byId<HTMLFormElement>('edit-profile-form');
const editDisplayName = byId<HTMLInputElement>('edit-display-name');
const editProfileError = byId<HTMLElement>('edit-profile-error');
const avatarUploadStatus = byId<HTMLElement>('avatar-upload-status');
const changePasswordModal = byId<HTMLElement>('change-password-modal');
const profilePasswordForm = byId<HTMLFormElement>('profile-password-form');
const profileOldPassword = byId<HTMLInputElement>('profile-old-password');
const profileNewPassword = byId<HTMLInputElement>('profile-new-password');
const profilePasswordError = byId<HTMLElement>('profile-password-error');
const createChannelModal = byId<HTMLElement>('create-channel-modal');
const createChannelForm = byId<HTMLFormElement>('create-channel-modal-form');
const createChannelName = byId<HTMLInputElement>('create-channel-name');
const createChannelKind = byId<HTMLSelectElement>('create-channel-kind');
const createChannelError = byId<HTMLElement>('create-channel-error');
const createChannelSubmit =
    byId<HTMLButtonElement>('create-channel-submit');

let device: DeviceInfo = {id: '', name: '', platform: 'windows'};
let currentUser: UserInfo|null = null;
let authState = 'logged_out';
let room: RoomInfo = {};
let channels: ChannelInfo[] = [];
let activeChannelId = '';
let pendingOpenChannelId = '';
let channelSearch = '';
let currentTab: TabName = 'channels';
let sessions: SessionInfo[] = [];
let sessionsLoaded = false;
let sessionsLoading = false;
let creatingChannel = false;

const messagesByChannel = new Map<string, Map<string, MessageInfo>>();
const uploadTasks = new Map<string, TransferTask>();
const downloadTasks = new Map<string, TransferTask>();
const knownUsers = new Map<string, KnownUser>();
const emojiDisplayCache = new Map<string, string>();
const emojiRequests = new Set<string>();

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

function formatTime(ms?: number): string {
  if (!ms) {
    return '';
  }
  return new Date(ms).toLocaleTimeString([], {hour: '2-digit', minute: '2-digit'});
}

function formatDateTime(ms?: number): string {
  if (!ms) {
    return '';
  }
  const date = new Date(ms);
  return `${date.getMonth() + 1}月${date.getDate()}日 ${formatTime(ms)}`;
}

function avatarInitial(name: string): string {
  const trimmed = name.trim();
  return trimmed ? trimmed.slice(0, 1).toUpperCase() : '?';
}

function avatarVariantClass(id: string): string {
  if (currentUser && id === currentUser.id) {
    return '';
  }
  let hash = 0;
  for (let i = 0; i < id.length; i++) {
    hash = (hash * 31 + id.charCodeAt(i)) | 0;
  }
  return `alt-avatar-${Math.abs(hash) % 4 + 1}`;
}

function createAvatar(id: string, name: string, extraClass = ''): HTMLElement {
  const avatar = document.createElement('div');
  avatar.className = `avatar ${avatarVariantClass(id)} ${extraClass}`.trim();
  avatar.textContent = avatarInitial(name || id);
  return avatar;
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
  document.body.dataset['view'] = name;
}

function setAuthError(message: string): void {
  authError.textContent = message;
  authError.hidden = message.length === 0;
}

function setPasswordError(message: string): void {
  passwordError.textContent = message;
  passwordError.hidden = message.length === 0;
}

function setModalError(element: HTMLElement, message: string): void {
  element.textContent = message;
  element.hidden = message.length === 0;
}

function setChatStatus(message: string): void {
  chatStatus.textContent = message;
}

function setProfileStorageStatus(message: string): void {
  profileStorageStatus.textContent = message;
}

function formatErrorMessage(data: ErrorPayload, fallback: string): string {
  const code = data.code || '';
  const messages: Record<string, string> = {
    session_invalid: '登录已失效，请重新登录',
    invalid_credentials: '账号或密码错误',
    username_taken: '账号已存在',
    registration_disabled: '当前未开放注册',
    invalid_request: '请求内容无效',
    rate_limited: '操作过于频繁，请稍后再试',
    network_error: '网络连接失败，请稍后重试',
    channel_exists: '同名频道已存在',
    invalid_channel_name: '频道名称无效',
    invalid_channel_kind: '频道类型无效',
    invalid_room: '尚未加入房间',
    invalid_channel: '频道不存在或已被删除',
    channel_full: '频道人数已满',
    forbidden: '没有操作权限',
  };
  if (messages[code]) {
    return messages[code];
  }
  return [code, data.message].filter(Boolean).join(': ') || fallback;
}

function setConnectionStatus(state: string): void {
  const labels: Record<string, string> = {
    ready: '在线',
    connected: '在线',
    connecting: '连接中',
    authenticating: '认证中',
    reconnecting: '重连中',
    disconnected: '离线',
    offline: '离线',
  };
  connectionStatus.textContent = labels[state] || state;
  const online = state === 'ready' || state === 'connected';
  connectionStatus.classList.toggle('online', online);
  connectionStatus.title = `连接状态：${state}`;
}

function updateKnownUser(id: string, name: string, avatarFileId?: string): void {
  if (!id) {
    return;
  }
  const existing = knownUsers.get(id);
  knownUsers.set(id, {
    id,
    name: name || existing?.name || id,
    avatarFileId: avatarFileId || existing?.avatarFileId || '',
  });
}

function updateMessageSenderProfile(
    userId: string,
    displayName: string,
): void {
  for (const channelMessages of messagesByChannel.values()) {
    for (const message of channelMessages.values()) {
      if (message.sender_id === userId && displayName) {
        message.sender_name = displayName;
      }
    }
  }
}

function renderUser(): void {
  if (!currentUser) {
    userName.textContent = 'Velo user';
    userHandle.textContent = '未登录';
    userAvatar.textContent = 'V';
    profileName.textContent = 'Velo user';
    profileUsername.textContent = '@username';
    accountIdUsername.textContent = '@username';
    profileAvatar.textContent = 'V';
    return;
  }
  updateKnownUser(currentUser.id, currentUser.display_name || currentUser.username);
  const displayName =
      currentUser.display_name || currentUser.username || 'Velo user';
  const username = currentUser.username || '';
  userName.textContent = displayName;
  userHandle.textContent = '在线';
  userAvatar.textContent = avatarInitial(displayName);
  profileName.textContent = displayName;
  profileUsername.textContent = `@${username} · 在线`;
  accountIdUsername.textContent = `@${username}`;
  profileAvatar.textContent = avatarInitial(displayName);
}

function compareChannels(a: ChannelInfo, b: ChannelInfo): number {
  if (a.kind !== b.kind) {
    return a.kind === 'text' ? -1 : 1;
  }
  return (a.name || a.id).localeCompare(b.name || b.id, 'zh-CN');
}

function renderRoomHeader(): void {
  const name = room.name || room.id || 'SKTalk';
  roomNameElement.textContent = name;
  const textCount = channels.filter((c) => c.kind === 'text').length;
  const voiceCount = channels.filter((c) => c.kind !== 'text').length;
  const activeMembers = collectActiveMembers().length;
  roomSubtitleElement.textContent =
      `${channels.length} 个频道 · ${activeMembers} 位活跃成员` +
      (textCount + voiceCount > 0 ? '' : ' · 正在加载');
}

function renderChannelList(): void {
  textChannelList.replaceChildren();
  voiceChannelList.replaceChildren();
  const query = channelSearch.trim().toLowerCase();
  const sorted = [...channels].sort(compareChannels);
  let textShown = 0;
  let voiceShown = 0;

  for (const channel of sorted) {
    const preview = channel.last_message?.preview || '';
    const sender = channel.last_message?.sender_name || '';
    const haystack = `${channel.name || ''} ${preview} ${channel.id}`.toLowerCase();
    if (query && !haystack.includes(query)) {
      continue;
    }
    const isVoice = channel.kind === 'voice';

    const item = document.createElement('li');
    const button = document.createElement('button');
    button.type = 'button';
    button.className = `channel-item ${isVoice ? 'voice-item' : ''} ` +
        (channel.id === activeChannelId ? 'active' : '');
    button.title = channel.name || channel.id;

    const top = document.createElement('div');
    top.className = 'channel-top';
    const kind = document.createElement('span');
    kind.className = 'channel-kind';
    kind.textContent = isVoice ? '◉' : '#';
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

    if (isVoice) {
      const meta = document.createElement('div');
      meta.className = 'voice-meta';
      const voiceCount = channel.voice?.count ?? channel.member_count ?? 0;
      meta.textContent =
          voiceCount > 0 ? `${voiceCount} 人在麦 · 点击进入` : '空闲 · 点击开始语音';
      button.append(meta);
      voiceShown++;
    } else {
      const previewLine = document.createElement('div');
      previewLine.className = 'channel-preview';
      previewLine.textContent =
          preview ? (sender ? `${sender}：${preview}` : preview) : '暂无消息';
      button.append(previewLine);
      textShown++;
    }

    button.addEventListener('click', () => {
      if (isVoice) {
        setChatStatus('Windows 语音将在下一阶段支持');
        return;
      }
      activeChannelId = channel.id;
      pendingOpenChannelId = channel.id;
      updateChatHeader(channel);
      renderChannelList();
      handler.openChannel(channel.id);
    });
    item.append(button);
    (isVoice ? voiceChannelList : textChannelList).append(item);
  }

  if (textShown === 0) {
    const empty = document.createElement('li');
    empty.className = 'channel-empty';
    empty.textContent = query ? '没有匹配的文字频道' : '暂无文字频道';
    textChannelList.append(empty);
  }
  if (voiceShown === 0) {
    const empty = document.createElement('li');
    empty.className = 'channel-empty';
    empty.textContent = query ? '没有匹配的语音频道' : '暂无语音频道';
    voiceChannelList.append(empty);
  }
  renderRoomHeader();
}

function currentTextChannel(): ChannelInfo|undefined {
  return channels.find((channel) => channel.id === activeChannelId &&
      channel.kind === 'text');
}

function defaultTextChannel(): ChannelInfo|undefined {
  const textChannels = channels.filter((channel) => channel.kind === 'text');
  if (textChannels.length === 0) {
    return undefined;
  }
  return textChannels.find((channel) => channel.id === 'channel-general') ||
      textChannels[0];
}

function updateChatHeader(channel?: ChannelInfo): void {
  const active = channel || currentTextChannel();
  if (!active) {
    channelTitle.textContent = '闲聊茶馆';
    channelSubtitle.textContent = '选择文字频道';
    return;
  }
  channelTitle.textContent = active.name || active.id;
  const memberCountValue = active.member_count || collectActiveMembers().length;
  channelSubtitle.textContent =
      `文字频道 · ${memberCountValue > 0 ? memberCountValue + ' 位活跃成员' : '默认打开'}`;
  messageInput.placeholder = `在 ${active.name || active.id} 说点什么...`;
}

function ensureDefaultTextChannelOpen(): void {
  if (authState !== 'logged_in') {
    return;
  }
  const clicked = channels.find((channel) => channel.id === activeChannelId &&
      channel.kind === 'text');
  const target = clicked || defaultTextChannel();
  if (!target) {
    activeChannelId = '';
    pendingOpenChannelId = '';
    composer.hidden = true;
    renderChannelList();
    renderMessages();
    renderMembers();
    return;
  }
  if (target.id !== activeChannelId) {
    activeChannelId = target.id;
    updateChatHeader(target);
    renderChannelList();
    renderMessages();
  }
  if (pendingOpenChannelId !== target.id && !clicked) {
    pendingOpenChannelId = target.id;
    handler.openChannel(target.id);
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

function collectActiveMembers(): KnownUser[] {
  const result = new Map<string, KnownUser>();
  if (currentUser) {
    const name =
        currentUser.display_name || currentUser.username || 'Velo user';
    result.set(currentUser.id, {id: currentUser.id, name});
  }
  const messages = getActiveMessages();
  for (const message of messages) {
    if (!message.sender_id) {
      continue;
    }
    const known = knownUsers.get(message.sender_id);
    result.set(message.sender_id, {
      id: message.sender_id,
      name: message.sender_name || known?.name || message.sender_id,
    });
  }
  for (const known of knownUsers.values()) {
    if (!result.has(known.id) && known.id === activeChannelId) {
      result.set(known.id, known);
    }
  }
  return [...result.values()].sort((a, b) => {
    if (currentUser && a.id === currentUser.id) {
      return -1;
    }
    if (currentUser && b.id === currentUser.id) {
      return 1;
    }
    return a.name.localeCompare(b.name, 'zh-CN');
  });
}

function renderMembers(): void {
  onlineMemberList.replaceChildren();
  const members = collectActiveMembers();
  memberCount.textContent = `${members.length} 人`;
  for (const member of members) {
    const isSelf = Boolean(currentUser && member.id === currentUser.id);
    const item = document.createElement('li');
    item.className = `member-item ${isSelf ? '' : 'derived'}`;
    item.append(createAvatar(member.id, member.name));
    const info = document.createElement('div');
    info.className = 'member-info';
    const name = document.createElement('div');
    name.className = 'member-name';
    name.textContent = member.name;
    const status = document.createElement('div');
    status.className = 'member-status';
    status.textContent = isSelf ? '你 · 在线' : '近期发言';
    info.append(name, status);
    item.append(info);
    onlineMemberList.append(item);
  }
  updateChatHeader();
}

function displayMessageBody(element: HTMLElement, body: string): void {
  const cached = emojiDisplayCache.get(body);
  if (cached !== undefined) {
    element.textContent = cached;
    return;
  }
  element.textContent = body;
  if (!body || emojiRequests.has(body) || !body.includes('[')) {
    return;
  }
  emojiRequests.add(body);
  void handler.getEmojiDisplayText(body).then(({text}) => {
    emojiDisplayCache.set(body, text);
    element.textContent = text;
  }).catch(() => {
    // Keep the raw body when emoji expansion is unavailable.
  });
}

function renderMessages(): void {
  messagesElement.replaceChildren();
  if (!activeChannelId || !currentTextChannel()) {
    const empty = document.createElement('div');
    empty.className = 'empty-state';
    empty.textContent = '选择一个文字频道开始聊天';
    messagesElement.append(empty);
    return;
  }
  const messages = getActiveMessages();
  if (messages.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-state';
    empty.textContent = '还没有消息，发一句打个招呼吧';
    messagesElement.append(empty);
    return;
  }
  const dividerRow = document.createElement('div');
  dividerRow.className = 'day-divider-row';
  const divider = document.createElement('span');
  divider.className = 'day-divider';
  divider.textContent = '今天';
  dividerRow.append(divider);
  messagesElement.append(dividerRow);

  for (const message of messages) {
    const mine = Boolean(currentUser && message.sender_id === currentUser.id);
    const senderName =
        mine ? (currentUser?.display_name || message.sender_name || '我') :
               (message.sender_name || message.sender_id || '未知用户');
    updateKnownUser(message.sender_id, senderName);

    const row = document.createElement('div');
    row.className = `message-row ${mine ? 'mine' : ''}`;
    row.append(createAvatar(message.sender_id, senderName));

    const stack = document.createElement('div');
    stack.className = 'message-stack';
    const meta = document.createElement('div');
    meta.className = 'message-meta';
    const sender = document.createElement('span');
    sender.className = 'message-sender';
    sender.textContent = senderName;
    const time = document.createElement('span');
    time.textContent = formatTime(message.created_at_ms);
    meta.append(sender, time);
    stack.append(meta);

    if (message.body) {
      const bubble = document.createElement('div');
      bubble.className = 'message-bubble';
      displayMessageBody(bubble, message.body);
      stack.append(bubble);
    } else if (!message.attachments || message.attachments.length === 0) {
      const bubble = document.createElement('div');
      bubble.className = 'message-bubble';
      bubble.textContent = `[${message.kind || '消息'}]`;
      stack.append(bubble);
    }

    if (message.attachments && message.attachments.length > 0) {
      const attachmentList = document.createElement('div');
      attachmentList.className = 'attachment-list';
      for (const attachment of message.attachments) {
        const item = document.createElement('div');
        item.className = 'attachment';
        const icon = document.createElement('div');
        icon.className = 'attachment-icon';
        const rawName = attachment.name || attachment.file_id;
        const extension = rawName.includes('.') ?
            rawName.split('.').pop()?.toUpperCase().slice(0, 4) || '' : '';
        icon.textContent = attachment.sticker ? 'S' : (extension || 'FILE');

        const info = document.createElement('div');
        info.className = 'attachment-info';
        const name = document.createElement('div');
        name.className = 'attachment-name';
        name.textContent = rawName;
        const size = document.createElement('div');
        size.className = 'attachment-size';
        const sizeText = formatBytes(attachment.size || 0);
        size.textContent = attachment.sticker ?
            '收藏表情' : (sizeText || '文件');
        info.append(name, size);
        item.append(icon, info);

        if (!attachment.sticker) {
          const actions = document.createElement('div');
          actions.className = 'attachment-actions';
          const open = document.createElement('button');
          open.type = 'button';
          open.textContent = '打开';
          open.addEventListener('click', () => {
            void openAttachment(attachment);
          });
          const save = document.createElement('button');
          save.type = 'button';
          save.textContent = '另存为';
          save.addEventListener('click', () => {
            void saveAttachment(attachment);
          });
          actions.append(open, save);
          item.append(actions);
        }
        attachmentList.append(item);
      }
      stack.append(attachmentList);
    }

    if (message.status === 'pending') {
      const state = document.createElement('div');
      state.className = 'message-state';
      state.textContent = '发送中…';
      stack.append(state);
    }

    row.append(stack);
    messagesElement.append(row);
  }
  messagesElement.scrollTop = messagesElement.scrollHeight;
}

function openChannelView(channel: ChannelInfo): void {
  activeChannelId = channel.id;
  pendingOpenChannelId = '';
  const existingIndex = channels.findIndex((item) => item.id === channel.id);
  if (existingIndex >= 0) {
    channels[existingIndex] = {...channels[existingIndex], ...channel};
  } else {
    channels = [...channels, channel];
  }
  setChatStatus('');
  composer.hidden = channel.kind !== 'text';
  updateChatHeader(channel);
  renderChannelList();
  renderMessages();
  renderMembers();
}

function closeChannelView(channelId: string): void {
  if (channelId !== activeChannelId) {
    return;
  }
  activeChannelId = '';
  pendingOpenChannelId = '';
  setChatStatus('');
  renderChannelList();
  ensureDefaultTextChannelOpen();
  renderMessages();
  renderMembers();
}

function renderTask(task: TransferTask): HTMLElement {
  const row = document.createElement('div');
  row.className = `task ${task.status === 'failed' ? 'error' : ''}`;

  const name = document.createElement('div');
  name.className = 'task-name';
  name.textContent = task.purpose === 'avatar' ? `头像：${task.name}` : task.name;
  row.append(name);

  const status = document.createElement('div');
  status.className = 'task-status';
  let statusText = task.status;
  if (task.status === 'completed' && task.localPath) {
    statusText = `已保存：${task.localPath}`;
  }
  if (task.status === 'failed' && task.error) {
    statusText = `失败：${task.error}`;
  } else if (task.progress > 0 && task.progress < 100 &&
             task.status !== 'completed') {
    statusText = `${task.status} ${Math.round(task.progress)}%`;
  }
  status.textContent = statusText;
  row.append(status);

  const actions = document.createElement('div');
  actions.className = 'task-actions';
  if (task.status === 'failed') {
    const remove = document.createElement('button');
    remove.type = 'button';
    remove.textContent = '移除';
    remove.addEventListener('click', () => {
      if (task.type === 'upload') {
        uploadTasks.delete(task.id);
      } else {
        downloadTasks.delete(task.id);
      }
      renderTasks();
    });
    actions.append(remove);
  } else if (task.status === 'completed') {
    if (task.localPath) {
      const open = document.createElement('button');
      open.type = 'button';
      open.textContent = '打开';
      open.addEventListener('click', () => {
        if (task.localPath) {
          handler.openLocalPath(task.localPath);
        }
      });
      actions.append(open);
    }
    const dismiss = document.createElement('button');
    dismiss.type = 'button';
    dismiss.textContent = '移除';
    dismiss.addEventListener('click', () => {
      if (task.type === 'upload') {
        uploadTasks.delete(task.id);
      } else {
        downloadTasks.delete(task.id);
      }
      renderTasks();
    });
    actions.append(dismiss);
  } else {
    const cancel = document.createElement('button');
    cancel.type = 'button';
    cancel.textContent = '取消';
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
  if (tasks.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-note';
    empty.textContent = '暂无传输任务';
    taskList.append(empty);
    return;
  }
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
  const contentUrl = `/files/${attachment.file_id}/content?variant=${variant}`;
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
  if (!activeChannelId || !currentTextChannel()) {
    setChatStatus('请先打开一个文字频道');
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
    purpose: 'chat',
    name,
    status: 'starting',
    progress: 0,
    channelId,
  });
  renderTasks();
}

async function pickAvatarUpload(): Promise<void> {
  setModalError(editProfileError, '');
  const {json} = await handler.pickUploadFile();
  const file = parseJson<PickedFilePayload>(json, {});
  if (!file.path) {
    return;
  }
  const name = file.name || file.path.split(/[\\/]/).pop() || 'avatar';
  const mime = file.mime || 'application/octet-stream';
  const {id} = await handler.startUpload(file.path, name, mime);
  const key = id.toString();
  uploadTasks.set(key, {
    id: key,
    type: 'upload',
    purpose: 'avatar',
    name,
    status: 'starting',
    progress: 0,
  });
  avatarUploadStatus.textContent = `正在上传 ${name}…`;
  renderTasks();
}

function renderDevices(): void {
  deviceList.replaceChildren();
  if (!sessionsLoaded) {
    const loading = document.createElement('div');
    loading.className = 'empty-note';
    loading.textContent = sessionsLoading ? '正在加载登录设备…' : '打开此页面即可加载登录设备';
    deviceList.append(loading);
    return;
  }
  if (sessions.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-note';
    empty.textContent = '暂无登录设备记录';
    deviceList.append(empty);
    return;
  }
  const sorted = [...sessions].sort((a, b) => Number(b.current) - Number(a.current));
  for (const session of sorted) {
    const row = document.createElement('div');
    row.className = 'device-row';
    const icon = document.createElement('div');
    icon.className = 'device-icon';
    icon.textContent = session.platform.toLowerCase().includes('win') ? 'PC' : 'APP';
    const info = document.createElement('div');
    info.className = 'device-info';
    const name = document.createElement('div');
    name.className = 'device-name';
    name.textContent = session.device_name || session.device_id || '未知设备';
    const meta = document.createElement('div');
    meta.className = 'device-meta';
    const platform = session.platform === 'windows' ? 'Windows' :
        (session.platform || '未知平台');
    const timeText = session.last_used_at ?
        `最后活跃 ${formatDateTime(session.last_used_at)}` :
        `创建于 ${formatDateTime(session.created_at)}`;
    meta.textContent = `${platform} · ${timeText}`;
    info.append(name, meta);
    row.append(icon, info);
    if (session.current) {
      const badge = document.createElement('span');
      badge.className = 'current-badge';
      badge.textContent = '当前';
      row.append(badge);
    } else {
      const revoke = document.createElement('button');
      revoke.type = 'button';
      revoke.className = 'text-button';
      revoke.textContent = '下线';
      revoke.addEventListener('click', () => {
        handler.revokeSession(session.id);
      });
      row.append(revoke);
    }
    deviceList.append(row);
  }
}

function renderProfile(): void {
  renderUser();
  profileChannelCount.textContent = `${channels.length} 个频道`;
  profileDeviceCount.textContent =
      sessionsLoaded ? `${sessions.length} 台` : '...';
  renderDevices();
}

function selectTab(tab: TabName): void {
  currentTab = tab;
  navChannels.classList.toggle('active', tab === 'channels');
  navProfile.classList.toggle('active', tab === 'profile');
  channelsLayout.hidden = tab !== 'channels';
  profileView.hidden = tab !== 'profile';
  if (tab === 'profile') {
    renderProfile();
    if (authState === 'logged_in' && !sessionsLoading) {
      sessionsLoading = true;
      handler.loadSessions();
      renderDevices();
    }
  } else {
    renderChannelList();
    renderMembers();
  }
}

function openModal(element: HTMLElement): void {
  element.hidden = false;
}

function closeModal(element: HTMLElement): void {
  element.hidden = true;
}

function closeAllModals(): void {
  closeModal(editProfileModal);
  closeModal(changePasswordModal);
  closeModal(createChannelModal);
}

function openEditProfileModal(): void {
  if (!currentUser) {
    return;
  }
  editDisplayName.value =
      currentUser.display_name || currentUser.username || '';
  avatarUploadStatus.textContent = currentUser.avatar_file_id ?
      `已绑定头像 ${currentUser.avatar_file_id.slice(0, 8)}` :
      '尚未设置头像，上传图片即可更新';
  setModalError(editProfileError, '');
  openModal(editProfileModal);
  editDisplayName.focus();
}

function openChangePasswordModal(): void {
  profileOldPassword.value = '';
  profileNewPassword.value = '';
  setModalError(profilePasswordError, '');
  openModal(changePasswordModal);
  profileOldPassword.focus();
}

function openCreateChannelModal(kind: 'text'|'voice'): void {
  createChannelName.value = '';
  createChannelKind.value = kind;
  creatingChannel = false;
  createChannelSubmit.disabled = false;
  createChannelSubmit.textContent = '创建';
  setModalError(createChannelError, '');
  openModal(createChannelModal);
  createChannelName.focus();
}

function finishCreateChannelRequest(): void {
  creatingChannel = false;
  createChannelSubmit.disabled = false;
  createChannelSubmit.textContent = '创建';
}

function handleAuthState(state: string): void {
  authState = state;
  logEvent(`auth.state=${state}`);
  if (state === 'restoring' || state === 'authenticating') {
    showView('restoring');
    byId<HTMLElement>('restoring-text').textContent =
        state === 'restoring' ? '正在恢复会话…' : '正在登录…';
    return;
  }
  if (state === 'password_change_required') {
    setPasswordError('');
    showView('password');
    return;
  }
  if (state === 'logged_in') {
    setAuthError('');
    closeAllModals();
    showView('home');
    renderUser();
    renderChannelList();
    renderMessages();
    renderMembers();
    renderTasks();
    selectTab(currentTab);
    ensureDefaultTextChannelOpen();
    return;
  }
  if (state === 'network_unavailable') {
    setAuthError('网络不可用，请检查网络后重试');
    loginButton.disabled = false;
    registerButton.disabled = false;
    showView('login');
    return;
  }
  if (state === 'logged_out' || state === 'logging_out') {
    currentUser = null;
    channels = [];
    room = {};
    activeChannelId = '';
    pendingOpenChannelId = '';
    messagesByChannel.clear();
    sessions = [];
    sessionsLoaded = false;
    sessionsLoading = false;
    knownUsers.clear();
    currentTab = 'channels';
    loginButton.disabled = false;
    registerButton.disabled = false;
    closeAllModals();
    renderUser();
    renderProfile();
    renderMessages();
    selectTab('channels');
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
      if (task.purpose === 'avatar' && !editProfileModal.hidden) {
        avatarUploadStatus.textContent =
            `正在上传 ${task.name}… ${Math.round(task.progress)}%`;
      }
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
      if (task.purpose === 'avatar') {
        if (fileId) {
          avatarUploadStatus.textContent = '头像上传完成，正在保存资料…';
          handler.updateProfile(
              editDisplayName.value.trim() ||
                  currentUser?.display_name || '',
              fileId);
        } else {
          avatarUploadStatus.textContent = '上传完成但未返回文件 ID';
        }
        uploadTasks.delete(key);
        renderTasks();
        break;
      }
      renderTasks();
      if (fileId) {
        if (task.channelId && task.channelId !== activeChannelId) {
          activeChannelId = task.channelId;
          pendingOpenChannelId = task.channelId;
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
          '上传失败';
      if (task.purpose === 'avatar') {
        avatarUploadStatus.textContent = `头像上传失败：${task.error}`;
        setModalError(editProfileError, avatarUploadStatus.textContent);
      }
      renderTasks();
      break;
    }
    case 'upload.canceled': {
      uploadTasks.delete(key);
      if (task?.purpose === 'avatar') {
        avatarUploadStatus.textContent = '头像上传已取消';
      }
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
          '下载失败';
      renderTasks();
      break;
    }
    case 'download.canceled': {
      downloadTasks.delete(key);
      renderTasks();
      break;
    }
    case 'download.cache.cleared': {
      setProfileStorageStatus('下载缓存已清理');
      setChatStatus('下载缓存已清理');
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
      updateKnownUser(currentUser.id,
          currentUser.display_name || currentUser.username);
      renderUser();
      renderMessages();
      renderMembers();
      renderProfile();
      break;
    }
    case 'auth.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      const message = formatErrorMessage(data, '认证失败');
      setAuthError(message);
      loginButton.disabled = false;
      registerButton.disabled = false;
      if (authState !== 'logged_in') {
        showView('login');
      }
      break;
    }
    case 'auth.offline': {
      setChatStatus('离线模式');
      logEvent('auth offline: using cached session');
      break;
    }
    case 'auth.sessions': {
      const data = parseJson<SessionsPayload>(payload, {});
      sessions = Array.isArray(data.sessions) ? data.sessions : [];
      sessionsLoaded = true;
      sessionsLoading = false;
      renderProfile();
      break;
    }
    case 'auth.sessions.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      sessionsLoaded = true;
      sessionsLoading = false;
      deviceList.replaceChildren();
      const error = document.createElement('div');
      error.className = 'empty-note';
      error.textContent = formatErrorMessage(data, '加载登录设备失败');
      deviceList.append(error);
      break;
    }
    case 'auth.session.revoked': {
      const data = parseJson<SessionRevokedPayload>(payload, {});
      if (data.id) {
        sessions = sessions.filter((session) => session.id !== data.id);
        renderProfile();
      }
      break;
    }
    case 'auth.profile.updated': {
      closeModal(editProfileModal);
      avatarUploadStatus.textContent = '';
      setProfileStorageStatus('个人资料已更新');
      renderProfile();
      break;
    }
    case 'auth.profile.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      setModalError(editProfileError, formatErrorMessage(data, '保存资料失败'));
      break;
    }
    case 'auth.password.changed': {
      closeModal(changePasswordModal);
      setPasswordError('');
      setProfileStorageStatus('密码已修改');
      if (authState === 'password_change_required') {
        showView('login');
      }
      break;
    }
    case 'auth.password.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      const message = formatErrorMessage(data, '修改密码失败');
      setPasswordError(message);
      setModalError(profilePasswordError, message);
      break;
    }
    case 'room.state': {
      const data = parseJson<RoomStatePayload>(payload, {});
      room = {
        joined: data.joined,
        id: data.room_id || room.id,
        name: data.room_name || room.name,
        domain_id: data.domain_id || room.domain_id,
      };
      renderRoomHeader();
      break;
    }
    case 'room.channels': {
      const data = parseJson<ChannelsPayload>(payload, {});
      if (Array.isArray(data.channels)) {
        channels = data.channels;
        renderChannelList();
        ensureDefaultTextChannelOpen();
        renderMembers();
        if (currentTab === 'profile') {
          renderProfile();
        }
      }
      break;
    }
    case 'room.channel.created': {
      const data = parseJson<ChannelPayload>(payload, {});
      if (data.channel) {
        if (!channels.some((channel) => channel.id === data.channel?.id)) {
          channels = [...channels, data.channel];
        }
        renderChannelList();
        if (currentTab === 'profile') {
          renderProfile();
        }
        setChatStatus(`已创建频道：${data.channel.name || data.channel.id}`);
      }
      finishCreateChannelRequest();
      closeModal(createChannelModal);
      break;
    }
    case 'chat.channel.opened': {
      const data = parseJson<ChannelPayload>(payload, {});
      if (data.channel) {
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
      updateKnownUser(message.sender_id, message.sender_name || message.sender_id);
      let channelMessages = messagesByChannel.get(message.channel_id);
      if (!channelMessages) {
        channelMessages = new Map<string, MessageInfo>();
        messagesByChannel.set(message.channel_id, channelMessages);
      }
      channelMessages.set(message.id, message);
      if (message.channel_id === activeChannelId) {
        renderMessages();
        renderMembers();
      }
      break;
    }
    case 'chat.message.deleted': {
      const data = parseJson<MessageDeletedPayload>(payload, {});
      if (data.channel_id && data.message_id) {
        messagesByChannel.get(data.channel_id)?.delete(data.message_id);
        if (data.channel_id === activeChannelId) {
          renderMessages();
          renderMembers();
        }
      }
      break;
    }
    case 'chat.sender.updated': {
      const data = parseJson<SenderUpdatedPayload>(payload, {});
      if (data.user_id) {
        updateKnownUser(data.user_id,
            data.display_name || data.user_id, data.avatar_file_id);
        updateMessageSenderProfile(data.user_id, data.display_name || '');
        renderMessages();
        renderMembers();
      }
      break;
    }
    case 'chat.channel.activity': {
      const data = parseJson<ChannelActivityPayload>(payload, {});
      if (data.channel_id) {
        const channel = channels.find((c) => c.id === data.channel_id);
        if (channel) {
          channel.unread_count = data.unread_count ?? channel.unread_count;
          if (data.preview) {
            channel.last_message = {
              ...(channel.last_message || {}),
              preview: data.preview,
            };
          }
          renderChannelList();
        }
      }
      break;
    }
    case 'chat.history.loaded': {
      setChatStatus('');
      renderMessages();
      break;
    }
    case 'chat.error': {
      const data = parseJson<ErrorPayload>(payload, {});
      const message = formatErrorMessage(data, '聊天发生错误');
      if (data.request_type === 'channel.create' &&
          !createChannelModal.hidden) {
        finishCreateChannelRequest();
        setModalError(createChannelError, message);
      } else {
        setChatStatus([data.code, data.message].filter(Boolean).join(': ') ||
            '聊天发生错误');
      }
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

function loadRememberedAccount(): void {
  try {
    const stored = localStorage.getItem('velo.rememberedAccount');
    if (stored) {
      usernameInput.value = stored;
      rememberAccount.checked = true;
    }
  } catch {
    // localStorage may be unavailable in restricted WebUI contexts.
  }
}

function saveRememberedAccount(username: string, remember: boolean): void {
  try {
    if (remember) {
      localStorage.setItem('velo.rememberedAccount', username);
    } else {
      localStorage.removeItem('velo.rememberedAccount');
    }
  } catch {
    // Ignore storage failures.
  }
}

async function bootstrap(): Promise<void> {
  try {
    const {json} = await handler.getBootstrap();
    const info = parseJson<BootstrapInfo>(json, {});
    if (info.device) {
      device = info.device;
    }
    if (info.user) {
      currentUser = info.user;
      updateKnownUser(currentUser.id,
          currentUser.display_name || currentUser.username);
    }
    if (info.room) {
      room = info.room;
    }
    if (Array.isArray(info.channels)) {
      channels = info.channels;
    }
    renderUser();
    renderChannelList();
    renderTasks();
    renderProfile();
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
  byId<HTMLFormElement>('login-form').addEventListener('submit', (event) => {
    event.preventDefault();
    setAuthError('');
    const username = usernameInput.value.trim();
    const password = passwordInput.value;
    if (!username || !password) {
      setAuthError('请输入账号和密码');
      return;
    }
    saveRememberedAccount(username, rememberAccount.checked);
    loginButton.disabled = true;
    registerButton.disabled = true;
    showView('restoring');
    byId<HTMLElement>('restoring-text').textContent = '正在登录…';
    handler.login(
        username, password, device.id,
        device.name || 'Windows PC', device.platform || 'windows');
  });

  registerButton.addEventListener('click', () => {
    setAuthError('');
    const username = usernameInput.value.trim();
    const password = passwordInput.value;
    if (!username || !password) {
      setAuthError('请输入账号和密码');
      return;
    }
    saveRememberedAccount(username, rememberAccount.checked);
    loginButton.disabled = true;
    registerButton.disabled = true;
    handler.register(
        username, password, device.id,
        device.name || 'Windows PC', device.platform || 'windows');
  });

  byId<HTMLButtonElement>('toggle-password').addEventListener('click', () => {
    const showing = passwordInput.type === 'text';
    passwordInput.type = showing ? 'password' : 'text';
    const toggle = byId<HTMLButtonElement>('toggle-password');
    toggle.classList.toggle('visible', !showing);
    const label = showing ? '显示密码' : '隐藏密码';
    toggle.title = label;
    toggle.setAttribute('aria-label', label);
  });

  byId<HTMLFormElement>('password-form').addEventListener('submit', (event) => {
    event.preventDefault();
    setPasswordError('');
    if (!oldPasswordInput.value || !newPasswordInput.value) {
      setPasswordError('请填写当前密码和新密码');
      return;
    }
    handler.changePassword(oldPasswordInput.value, newPasswordInput.value);
    oldPasswordInput.value = '';
    newPasswordInput.value = '';
  });

  byId<HTMLButtonElement>('password-logout').addEventListener('click', () => {
    handler.logout();
  });

  navChannels.addEventListener('click', () => {
    selectTab('channels');
  });
  navProfile.addEventListener('click', () => {
    selectTab('profile');
  });
  byId<HTMLButtonElement>('channel-user-card').addEventListener('click', () => {
    selectTab('profile');
  });

  channelSearchInput.addEventListener('input', () => {
    channelSearch = channelSearchInput.value;
    renderChannelList();
  });

  byId<HTMLButtonElement>('open-create-channel').addEventListener('click', () => {
    openCreateChannelModal('text');
  });
  byId<HTMLButtonElement>('add-text-channel').addEventListener('click', () => {
    openCreateChannelModal('text');
  });
  byId<HTMLButtonElement>('add-voice-channel').addEventListener('click', () => {
    openCreateChannelModal('voice');
  });

  composer.addEventListener('submit', (event) => {
    event.preventDefault();
    const body = messageInput.value.trim();
    if (!body || !activeChannelId || !currentTextChannel()) {
      return;
    }
    handler.sendChatMessage(body);
    messageInput.value = '';
  });

  attachButton.addEventListener('click', () => {
    void pickAndUploadAttachment();
  });

  byId<HTMLButtonElement>('load-older').addEventListener('click', () => {
    if (activeChannelId) {
      handler.loadOlderMessages(activeChannelId);
    }
  });

  byId<HTMLButtonElement>('clear-cache').addEventListener('click', () => {
    setProfileStorageStatus('正在清理下载缓存…');
    handler.clearDownloadCache();
  });
  byId<HTMLButtonElement>('clear-cache-profile').addEventListener('click', () => {
    setProfileStorageStatus('正在清理下载缓存…');
    handler.clearDownloadCache();
  });

  byId<HTMLButtonElement>('edit-profile-button').addEventListener('click', () => {
    openEditProfileModal();
  });
  byId<HTMLButtonElement>('edit-profile-button-2').addEventListener('click', () => {
    openEditProfileModal();
  });

  editProfileForm.addEventListener('submit', (event) => {
    event.preventDefault();
    const name = editDisplayName.value.trim();
    if (!name) {
      setModalError(editProfileError, '昵称不能为空');
      return;
    }
    setModalError(editProfileError, '');
    handler.updateProfile(name, currentUser?.avatar_file_id || '');
  });

  byId<HTMLButtonElement>('pick-avatar-button').addEventListener('click', () => {
    void pickAvatarUpload();
  });

  byId<HTMLButtonElement>('open-change-password').addEventListener('click', () => {
    openChangePasswordModal();
  });

  profilePasswordForm.addEventListener('submit', (event) => {
    event.preventDefault();
    setModalError(profilePasswordError, '');
    if (!profileOldPassword.value || !profileNewPassword.value) {
      setModalError(profilePasswordError, '请填写当前密码和新密码');
      return;
    }
    handler.changePassword(
        profileOldPassword.value, profileNewPassword.value);
    profileOldPassword.value = '';
    profileNewPassword.value = '';
  });

  byId<HTMLButtonElement>('profile-logout-button').addEventListener('click', () => {
    handler.logout();
  });
  byId<HTMLButtonElement>('profile-logout-all-button').addEventListener('click', () => {
    handler.logoutAll();
  });

  byId<HTMLButtonElement>('refresh-sessions').addEventListener('click', () => {
    sessionsLoading = true;
    renderDevices();
    handler.loadSessions();
  });

  byId<HTMLButtonElement>('copy-account-id').addEventListener('click', () => {
    const username = currentUser?.username || '';
    if (!username) {
      return;
    }
    const text = `@${username}`;
    if (navigator.clipboard && navigator.clipboard.writeText) {
      void navigator.clipboard.writeText(text).then(() => {
        setProfileStorageStatus('账号 ID 已复制');
      }).catch(() => {
        setProfileStorageStatus(`账号 ID：${text}`);
      });
    } else {
      setProfileStorageStatus(`账号 ID：${text}`);
    }
  });

  createChannelForm.addEventListener('submit', (event) => {
    event.preventDefault();
    if (creatingChannel) {
      return;
    }
    const name = createChannelName.value.trim();
    if (!name) {
      setModalError(createChannelError, '请输入频道名称');
      return;
    }
    setModalError(createChannelError, '');
    creatingChannel = true;
    createChannelSubmit.disabled = true;
    createChannelSubmit.textContent = '创建中…';
    handler.createChannel(name, createChannelKind.value);
  });

  document.querySelectorAll<HTMLElement>('[data-close-modal]').forEach((button) => {
    button.addEventListener('click', () => {
      const id = button.dataset['closeModal'];
      if (id) {
        closeModal(byId<HTMLElement>(id));
      }
    });
  });

  for (const modal of [editProfileModal, changePasswordModal, createChannelModal]) {
    modal.addEventListener('click', (event) => {
      if (event.target === modal) {
        closeModal(modal);
      }
    });
  }

  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') {
      closeAllModals();
    }
  });
}

document.addEventListener('DOMContentLoaded', () => {
  loadRememberedAccount();
  setupEvents();
  renderChannelList();
  renderMessages();
  renderMembers();
  renderTasks();
  renderProfile();
  const receiver = new VeloUiObserverReceiver(new Observer());
  handler.subscribe(receiver.$.bindNewPipeAndPassRemote());
  void bootstrap().then(() => {
    handler.restoreSession();
  });
});
