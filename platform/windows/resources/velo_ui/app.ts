// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {EmojiPicker} from './emoji_picker.js';
import {ImageStore, preferredImageVariant} from './image_store.js';
import {renderTaskList} from './transfer_view.js';
import type {
  AttachmentInfo,
  AuthStatePayload,
  BootstrapInfo,
  ChannelActivityPayload,
  ChannelClosedPayload,
  ChannelInfo,
  ChannelPayload,
  ChannelsPayload,
  DeviceInfo,
  DownloadEventPayload,
  ErrorPayload,
  HistoryLoadedPayload,
  KnownUser,
  MessageDeletedPayload,
  MessageInfo,
  MessagePayload,
  OnlineUserInfo,
  PickedFilePayload,
  PresencePayload,
  RoomInfo,
  RoomStatePayload,
  SenderUpdatedPayload,
  SessionInfo,
  SessionRevokedPayload,
  SessionsPayload,
  SignalingStatePayload,
  StickersPayload,
  TabName,
  TransferTask,
  UploadEventPayload,
  UserInfo,
  VoiceParticipantInfo,
  VoiceStateInfo,
} from './types.js';
import {
  avatarInitial,
  avatarVariantClass,
  formatBytes,
  formatDateTime,
  formatErrorMessage,
  formatTime,
  normalizeId,
  parseJson,
} from './ui_utils.js';
import type {VeloUiObserverInterface} from './velo_ui.mojom-webui.js';
import {VeloUi, VeloUiObserverReceiver} from './velo_ui.mojom-webui.js';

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

const windowTitlebar = byId<HTMLElement>('window-titlebar');
const windowMinimizeButton =
    byId<HTMLButtonElement>('window-minimize-button');
const windowMaximizeButton =
    byId<HTMLButtonElement>('window-maximize-button');
const windowCloseButton = byId<HTMLButtonElement>('window-close-button');
const windowUser = byId<HTMLElement>('window-user');
const windowUserAvatar = byId<HTMLElement>('window-user-avatar');
const windowUserStatus = byId<HTMLElement>('window-user-status');
const windowUserStatusText =
    byId<HTMLElement>('window-user-status-text');
const contextMenu = byId<HTMLElement>('context-menu');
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
const transferDivider = byId<HTMLElement>('transfer-divider');
const transferHeader = byId<HTMLElement>('transfer-header');
const chatPanel = byId<HTMLElement>('chat-panel');
const voicePanel = byId<HTMLElement>('voice-panel');
const voiceTitle = byId<HTMLElement>('voice-title');
const voiceSubtitle = byId<HTMLElement>('voice-subtitle');
const voiceStatePill = byId<HTMLElement>('voice-state-pill');
const voiceLeaveButton = byId<HTMLButtonElement>('voice-leave-button');
const voiceError = byId<HTMLElement>('voice-error');
const voiceReconnect = byId<HTMLElement>('voice-reconnect');
const voiceStageCount = byId<HTMLElement>('voice-stage-count');
const voiceStage = byId<HTMLElement>('voice-stage');
const voiceJoinButton = byId<HTMLButtonElement>('voice-join-button');
const voiceLiveControls = byId<HTMLElement>('voice-live-controls');
const voiceMuteButton = byId<HTMLButtonElement>('voice-mute-button');
const voiceDeafenButton = byId<HTMLButtonElement>('voice-deafen-button');
const voiceMicVolumeInput = byId<HTMLInputElement>('voice-mic-volume');
const voiceMicVolumeValue = byId<HTMLElement>('voice-mic-volume-value');
const voiceDeafenVolumeInput = byId<HTMLInputElement>('voice-deafen-volume');
const voiceDeafenVolumeValue = byId<HTMLElement>('voice-deafen-volume-value');
const voiceHint = byId<HTMLElement>('voice-hint');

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
const closeChoiceModal = byId<HTMLElement>('close-choice-modal');
const closeChoiceExitButton =
    byId<HTMLButtonElement>('close-choice-exit-button');
const closeChoiceTrayButton =
    byId<HTMLButtonElement>('close-choice-tray-button');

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
let onlineUsers: OnlineUserInfo[] = [];
let presenceReceived = false;
let connectionReady = false;
let signalingState = 'disconnected';
let hasOlderMessages = false;
let loadingOlderMessages = false;
let olderLoadTimer: number | undefined;
let viewingVoice = false;
let activeVoiceChannelId = '';
let voiceState: VoiceStateInfo = {state: 'idle', participants: []};
let messageRenderScheduled = false;
let preserveMessageScrollOnRender = false;
let voiceInputVolume = loadStoredVolume('velo.voiceInputVolume', 1);
let voiceOutputVolume = loadStoredVolume('velo.voiceOutputVolume', 1);

const messagesByChannel = new Map<string, Map<string, MessageInfo>>();
const uploadTasks = new Map<string, TransferTask>();
const downloadTasks = new Map<string, TransferTask>();
const knownUsers = new Map<string, KnownUser>();
const emojiDisplayCache = new Map<string, string>();
const emojiRequests = new Set<string>();

let emojiPicker!: EmojiPicker;
const imageStore = new ImageStore(handler, () => {
  if (emojiPicker.isVisible()) {
    emojiPicker.render();
  }
});
emojiPicker = new EmojiPicker({
  backend: handler,
  imageStore,
  input: messageInput,
  canSendSticker: () => Boolean(activeChannelId && currentTextChannel()),
  setStatus: setChatStatus,
});

function setAvatarElement(element: HTMLElement, name: string,
                          avatarFileId?: string): void {
  element.textContent = avatarInitial(name);
  element.style.backgroundImage = '';
  element.classList.remove('has-image');
  delete element.dataset['imageKey'];
  if (avatarFileId) {
    imageStore.bind(
        element, avatarFileId, 'avatar', 'avatar', avatarInitial(name));
  }
}

function createAvatar(id: string, name: string, extraClass = '',
                      avatarFileId = ''): HTMLElement {
  const avatar = document.createElement('div');
  avatar.className =
      `avatar ${avatarVariantClass(id, currentUser?.id || '')} ${extraClass}`
          .trim();
  setAvatarElement(avatar, name || id, avatarFileId);
  return avatar;
}

function createStickerElement(attachment: AttachmentInfo): HTMLElement {
  const sticker = document.createElement('div');
  sticker.className = 'message-sticker';
  sticker.title = attachment.name || '表情';
  const fileId = attachment.file_id || '';
  if (!fileId) {
    sticker.textContent = '表情';
    return sticker;
  }
  const variant = preferredImageVariant(attachment.mime, attachment.name);
  imageStore.bind(sticker, fileId, variant, 'sticker', '表情加载中…');
  sticker.addEventListener('contextmenu', (event) => {
    showImageContextMenu(event, attachment);
  });
  return sticker;
}

function createAttachmentImage(attachment: AttachmentInfo): HTMLElement {
  const preview = document.createElement('div');
  preview.className = 'attachment-image';
  preview.title = attachment.name || '图片';
  if (attachment.file_id) {
    const variant = preferredImageVariant(attachment.mime, attachment.name);
    imageStore.bind(preview, attachment.file_id, variant, 'attachment',
        '图片加载中…');
  } else {
    preview.textContent = '图片';
  }
  preview.addEventListener('click', () => {
    void openAttachment(attachment);
  });
  preview.addEventListener('contextmenu', (event) => {
    showImageContextMenu(event, attachment);
  });
  return preview;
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
  renderWindowUser();
}

function updateWindowUserStatus(): void {
  const labels: Record<string, string> = {
    ready: '在线',
    connected: '在线',
    connecting: '连接中',
    authenticating: '认证中',
    reconnecting: '重连中',
    disconnected: '离线',
    offline: '离线',
  };
  const label = labels[signalingState] || signalingState || '离线';
  const online = signalingState === 'ready' || signalingState === 'connected';
  const connecting = signalingState === 'connecting' ||
      signalingState === 'authenticating' ||
      signalingState === 'reconnecting';
  windowUserStatusText.textContent = label;
  windowUserStatus.classList.toggle('online', online);
  windowUserStatus.classList.toggle('connecting', connecting);
  windowUserStatus.title = `连接状态：${label}`;
  windowUserStatus.setAttribute('aria-label', `在线状态：${label}`);
}

function renderWindowUser(): void {
  const visible = Boolean(currentUser) && authState === 'logged_in';
  windowUser.hidden = !visible;
  if (!visible || !currentUser) {
    return;
  }
  windowUserAvatar.className = 'avatar window-user-avatar';
  setAvatarElement(
      windowUserAvatar,
      currentUser.display_name || currentUser.username || 'Velo user',
      currentUser.avatar_file_id);
  updateWindowUserStatus();
}

function applyWindowMaximized(maximized: boolean): void {
  document.body.classList.toggle('window-maximized', maximized);
  const label = maximized ? '还原' : '最大化';
  windowMaximizeButton.title = label;
  windowMaximizeButton.setAttribute('aria-label', label);
}

function syncWindowMaximized(): void {
  void handler.windowIsMaximized().then(({maximized}) => {
    applyWindowMaximized(maximized);
  });
}

function toggleWindowMaximized(): void {
  void handler.windowToggleMaximize().then(({maximized}) => {
    applyWindowMaximized(maximized);
  });
}

function setupWindowChrome(): void {
  windowMinimizeButton.addEventListener('click', () => {
    handler.windowMinimize();
  });
  windowMaximizeButton.addEventListener('click', () => {
    toggleWindowMaximized();
  });
  windowCloseButton.addEventListener('click', () => {
    handler.windowClose();
  });
  windowTitlebar.addEventListener('mousedown', (event) => {
    if (event.button !== 0) {
      return;
    }
    const target = event.target as Element | null;
    if (target?.closest('.window-control-button')) {
      return;
    }
    event.preventDefault();
    if (event.detail >= 2) {
      toggleWindowMaximized();
      return;
    }
    handler.windowStartDrag();
  });
  window.addEventListener('resize', () => {
    syncWindowMaximized();
  });
  syncWindowMaximized();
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

function isEditableTarget(target: EventTarget | null): boolean {
  return target instanceof Element &&
      Boolean(target.closest('input, textarea, [contenteditable="true"]'));
}

interface ContextMenuItem {
  label: string;
  action: () => void;
}

function hideContextMenu(): void {
  contextMenu.hidden = true;
  contextMenu.replaceChildren();
}

function showContextMenu(event: MouseEvent, items: ContextMenuItem[]): void {
  event.preventDefault();
  event.stopPropagation();
  contextMenu.replaceChildren();
  for (const item of items) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'context-menu-item';
    button.setAttribute('role', 'menuitem');
    button.textContent = item.label;
    button.addEventListener('click', (clickEvent) => {
      clickEvent.preventDefault();
      clickEvent.stopPropagation();
      hideContextMenu();
      item.action();
    });
    contextMenu.append(button);
  }
  contextMenu.hidden = false;
  const rect = contextMenu.getBoundingClientRect();
  const left = Math.max(
      8, Math.min(event.clientX, window.innerWidth - rect.width - 8));
  const top = Math.max(
      8, Math.min(event.clientY, window.innerHeight - rect.height - 8));
  contextMenu.style.left = `${left}px`;
  contextMenu.style.top = `${top}px`;
}

async function writeClipboardText(text: string): Promise<boolean> {
  if (!text) {
    return false;
  }
  try {
    const {ok} = await handler.clipboardWriteText(text);
    return ok;
  } catch (error) {
    logEvent(`clipboard text failed: ${String(error)}`);
    return false;
  }
}

async function copyMessageBody(body: string): Promise<void> {
  let text = emojiDisplayCache.get(body) ?? body;
  if (!emojiDisplayCache.has(body) && body.includes('[')) {
    try {
      const result = await handler.getEmojiDisplayText(body);
      text = result.text;
    } catch {
      // Keep the raw message text when emoji expansion is unavailable.
    }
  }
  const ok = await writeClipboardText(text);
  setChatStatus(ok ? '已复制消息' : '复制失败');
}

function blobToBase64(blob: Blob): Promise<string> {
  return blob.arrayBuffer().then((buffer) => {
    const bytes = new Uint8Array(buffer);
    const chunkSize = 0x8000;
    let binary = '';
    for (let offset = 0; offset < bytes.length; offset += chunkSize) {
      const chunk = bytes.subarray(offset, offset + chunkSize);
      binary += String.fromCharCode(...chunk);
    }
    return btoa(binary);
  });
}

async function convertImageBlobToPng(blob: Blob): Promise<Blob> {
  const objectUrl = URL.createObjectURL(blob);
  try {
    const image = new Image();
    await new Promise<void>((resolve, reject) => {
      image.onload = () => resolve();
      image.onerror = () => reject(new Error('图片解码失败'));
      image.src = objectUrl;
    });
    const width = image.naturalWidth || image.width;
    const height = image.naturalHeight || image.height;
    if (!width || !height) {
      throw new Error('图片尺寸无效');
    }
    const canvas = document.createElement('canvas');
    canvas.width = width;
    canvas.height = height;
    const context = canvas.getContext('2d');
    if (!context) {
      throw new Error('无法创建画布');
    }
    context.drawImage(image, 0, 0, width, height);
    return await new Promise<Blob>((resolve, reject) => {
      canvas.toBlob((result) => {
        if (result) {
          resolve(result);
        } else {
          reject(new Error('图片转换失败'));
        }
      }, 'image/png');
    });
  } finally {
    URL.revokeObjectURL(objectUrl);
  }
}

async function copyImageAttachment(attachment: AttachmentInfo): Promise<void> {
  if (!attachment.file_id) {
    return;
  }
  setChatStatus('正在复制图片…');
  try {
    const url = await imageStore.loadDisplayUrl(
        attachment.file_id, 'original', 'attachment');
    if (!url) {
      throw new Error('图片尚未加载完成');
    }
    const response = await fetch(url);
    const blob = await response.blob();
    const pngBlob = blob.type === 'image/png' ?
        blob : await convertImageBlobToPng(blob);
    const base64 = await blobToBase64(pngBlob);
    const {ok} = await handler.clipboardWriteImagePng(base64);
    setChatStatus(ok ? '图片已复制' : '复制图片失败');
  } catch (error) {
    logEvent(`copy image failed: ${String(error)}`);
    setChatStatus('复制图片失败');
  }
}

function addAttachmentToStickers(attachment: AttachmentInfo): void {
  if (!attachment.file_id) {
    return;
  }
  handler.addSticker(attachment.file_id);
  setChatStatus('已添加到收藏表情');
}

function showImageContextMenu(event: MouseEvent,
                              attachment: AttachmentInfo): void {
  if (!attachment.file_id) {
    return;
  }
  showContextMenu(event, [
    {label: '复制', action: () => {
      void copyImageAttachment(attachment);
    }},
    {label: '另存为', action: () => {
      void saveAttachment(attachment);
    }},
    {label: '添加到表情', action: () => {
      addAttachmentToStickers(attachment);
    }},
  ]);
}

function showTextMessageContextMenu(event: MouseEvent, body: string): void {
  showContextMenu(event, [
    {label: '复制', action: () => {
      void copyMessageBody(body);
    }},
  ]);
}

function insertTextIntoMessageInput(text: string): void {
  const singleLine = text.replace(/\r\n?|\n/g, ' ');
  const start = messageInput.selectionStart ?? messageInput.value.length;
  const end = messageInput.selectionEnd ?? start;
  messageInput.value =
      messageInput.value.slice(0, start) + singleLine +
      messageInput.value.slice(end);
  const cursor = start + singleLine.length;
  messageInput.focus();
  messageInput.setSelectionRange(cursor, cursor);
}

async function uploadPastedImage(file: File): Promise<void> {
  if (!activeChannelId || !currentTextChannel()) {
    setChatStatus('请先打开一个文字频道');
    return;
  }
  const channelId = activeChannelId;
  setChatStatus('正在粘贴图片…');
  try {
    const pngBlob = file.type === 'image/png' ?
        file : await convertImageBlobToPng(file);
    const base64 = await blobToBase64(pngBlob);
    const {path} = await handler.savePastedImage(base64);
    if (!path) {
      throw new Error('保存粘贴图片失败');
    }
    const name = `粘贴图片-${Date.now()}.png`;
    const {id} = await handler.startUpload(path, name, 'image/png');
    if (Number(id) <= 0) {
      throw new Error('开始上传失败');
    }
    const key = String(id);
    uploadTasks.set(key, {
      id: key,
      type: 'upload',
      purpose: 'chat',
      name,
      status: 'starting',
      progress: 0,
      channelId,
      tempPath: path,
    });
    renderTasks();
    setChatStatus('');
  } catch (error) {
    logEvent(`paste image failed: ${String(error)}`);
    setChatStatus('粘贴图片失败');
  }
}

function setProfileStorageStatus(message: string): void {
  profileStorageStatus.textContent = message;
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
  signalingState = state;
  connectionStatus.textContent = labels[state] || state;
  const online = state === 'ready' || state === 'connected';
  connectionReady = online;
  connectionStatus.classList.toggle('online', online);
  connectionStatus.title = `连接状态：${state}`;
  updateWindowUserStatus();
}

function updateKnownUser(id: string, name: string, avatarFileId?: string): void {
  if (!id) {
    return;
  }
  const existing = knownUsers.get(id);
  knownUsers.set(id, {
    id,
    name: name || existing?.name || id,
    avatarFileId: avatarFileId === undefined ?
        (existing?.avatarFileId || '') : avatarFileId,
  });
}

function updateMessageSenderProfile(
    userId: string,
    displayName: string,
    avatarFileId?: string,
): void {
  for (const channelMessages of messagesByChannel.values()) {
    for (const message of channelMessages.values()) {
      if (message.sender_id !== userId) {
        continue;
      }
      if (displayName) {
        message.sender_name = displayName;
      }
      if (avatarFileId !== undefined) {
        message.sender_avatar_file_id = avatarFileId;
      }
    }
  }
}

function renderUser(): void {
  if (!currentUser) {
    profileName.textContent = 'Velo user';
    profileUsername.textContent = '@username';
    accountIdUsername.textContent = '@username';
    setAvatarElement(profileAvatar, 'V');
    renderWindowUser();
    return;
  }
  updateKnownUser(currentUser.id,
      currentUser.display_name || currentUser.username,
      currentUser.avatar_file_id);
  const displayName =
      currentUser.display_name || currentUser.username || 'Velo user';
  const username = currentUser.username || '';
  profileName.textContent = displayName;
  profileUsername.textContent = `@${username} · 在线`;
  accountIdUsername.textContent = `@${username}`;
  setAvatarElement(profileAvatar, displayName, currentUser.avatar_file_id);
  renderWindowUser();
}

function compareChannels(a: ChannelInfo, b: ChannelInfo): number {
  if (a.kind !== b.kind) {
    return a.kind === 'text' ? -1 : 1;
  }
  return (a.name || a.id).localeCompare(b.name || b.id, 'zh-CN');
}

function activeVoiceChannel(): ChannelInfo|undefined {
  return channels.find(
      (channel) => channel.id === activeVoiceChannelId &&
          channel.kind === 'voice');
}

function isVoiceSessionActive(): boolean {
  const state = voiceState.state || 'idle';
  return Boolean(voiceState.channel_id) &&
      (state === 'joining' || state === 'connected' ||
       state === 'reconnecting_signaling' || state === 'reconnecting_media');
}

function isVoiceSessionInChannel(channelId: string): boolean {
  return isVoiceSessionActive() && voiceState.channel_id === channelId;
}

function voiceParticipantsForChannel(
    channel: ChannelInfo|undefined): VoiceParticipantInfo[] {
  const participants = channel?.voice?.participants;
  if (!Array.isArray(participants)) {
    return [];
  }
  return participants.filter((participant) => Boolean(participant?.user_id));
}

function selfVoiceParticipant(): VoiceParticipantInfo|undefined {
  const participants = voiceState.participants || [];
  return participants.find((participant) => {
    if (voiceState.self_user_id &&
        participant.user_id === voiceState.self_user_id) {
      return true;
    }
    return Boolean(currentUser && participant.user_id === currentUser.id);
  });
}

function voiceStateLabel(state: string): string {
  const labels: Record<string, string> = {
    idle: '空闲',
    joining: '连接中',
    connected: '已连接',
    reconnecting_signaling: '重连中',
    reconnecting_media: '媒体重连',
    error: '连接失败',
    left: '已离开',
  };
  return labels[state] || state;
}

function clampVolume(volume: number): number {
  if (!Number.isFinite(volume)) {
    return 1;
  }
  return Math.round(Math.max(0, Math.min(1, volume)) * 100) / 100;
}

function loadStoredVolume(key: string, fallback: number): number {
  try {
    const stored = localStorage.getItem(key);
    if (stored !== null) {
      return clampVolume(Number(stored));
    }
  } catch {
    // Ignore storage failures.
  }
  return fallback;
}

function saveStoredVolume(key: string, volume: number): void {
  try {
    localStorage.setItem(key, String(volume));
  } catch {
    // Ignore storage failures.
  }
}

function updateVoiceVolumeUi(): void {
  const micPercent = Math.round(voiceInputVolume * 100);
  const outputPercent = Math.round(voiceOutputVolume * 100);
  voiceMicVolumeInput.value = String(micPercent);
  voiceMicVolumeValue.textContent = `${micPercent}%`;
  voiceDeafenVolumeInput.value = String(outputPercent);
  voiceDeafenVolumeValue.textContent = `${outputPercent}%`;

  const self = selfVoiceParticipant();
  const muted = Boolean(self?.self_muted);
  const deafened = Boolean(self?.deafened);
  const serverMuted = Boolean(self?.server_muted);
  voiceMuteButton.classList.toggle('muted', muted || serverMuted);
  voiceMuteButton.disabled = serverMuted;
  voiceMuteButton.setAttribute('aria-pressed', String(muted || serverMuted));
  voiceMuteButton.title = serverMuted ?
      '已被管理员禁音' :
      `${muted ? '取消静音' : '静音'} · 麦克风音量 ${micPercent}%（滚轮调节）`;
  voiceMuteButton.setAttribute(
      'aria-label', serverMuted ? '已被管理员禁音' : '静音');
  voiceDeafenButton.classList.toggle('muted', deafened);
  voiceDeafenButton.setAttribute('aria-pressed', String(deafened));
  voiceDeafenButton.title = deafened ?
      `取消耳麦静音 · 耳机音量 ${outputPercent}%（滚轮调节）` :
      `耳麦静音 · 耳机音量 ${outputPercent}%（滚轮调节）`;
  voiceDeafenButton.setAttribute('aria-label', '耳麦静音');
}

function setVoiceInputVolume(volume: number): void {
  voiceInputVolume = clampVolume(volume);
  saveStoredVolume('velo.voiceInputVolume', voiceInputVolume);
  handler.setVoiceInputVolume(voiceInputVolume);
  updateVoiceVolumeUi();
}

function setVoiceOutputVolume(volume: number): void {
  voiceOutputVolume = clampVolume(volume);
  saveStoredVolume('velo.voiceOutputVolume', voiceOutputVolume);
  handler.setVoiceOutputVolume(voiceOutputVolume);
  updateVoiceVolumeUi();
}

function adjustVoiceInputVolume(delta: number): void {
  setVoiceInputVolume(voiceInputVolume + delta);
}

function adjustVoiceOutputVolume(delta: number): void {
  setVoiceOutputVolume(voiceOutputVolume + delta);
}

function voiceErrorMessage(data: VoiceStateInfo): string {
  switch (data.error_code || '') {
    case 'audio_unavailable':
    case 'audio_init_failed':
      return '无法初始化音频设备，请检查麦克风和扬声器';
    case 'already_in_voice':
      return '当前账号已在其他设备加入语音';
    case 'channel_full':
      return '语音频道人数已满';
    case 'invalid_channel':
      return '语音频道不存在或已失效';
    case 'invalid_room':
      return '尚未加入房间';
    case 'forbidden':
      return '没有权限加入该语音频道';
    default:
      return data.error_message || '语音连接失败，请稍后重试';
  }
}

function updateMainPanelVisibility(): void {
  const showVoice = viewingVoice && Boolean(activeVoiceChannelId);
  chatPanel.hidden = showVoice;
  voicePanel.hidden = !showVoice;
  transferDivider.hidden = showVoice;
  transferHeader.hidden = showVoice;
  taskList.hidden = showVoice;
  if (showVoice) {
    renderVoicePanel();
  }
}

function renderVoicePanel(): void {
  if (!viewingVoice) {
    return;
  }
  const channel = activeVoiceChannel();
  if (!channel) {
    viewingVoice = false;
    activeVoiceChannelId = '';
    chatPanel.hidden = false;
    voicePanel.hidden = true;
    return;
  }
  const state = voiceState.state || 'idle';
  const activeSession = isVoiceSessionActive();
  const inThisChannel = isVoiceSessionInChannel(channel.id);
  const errorForThisChannel = state === 'error' &&
      (!voiceState.channel_id || voiceState.channel_id === channel.id);
  const participants = inThisChannel ?
      (voiceState.participants || []) :
      voiceParticipantsForChannel(channel);
  const count = participants.length;

  voiceTitle.textContent = channel.name || channel.id;
  const otherChannel = activeSession && !inThisChannel ?
      channels.find((item) => item.id === voiceState.channel_id) : undefined;
  voiceSubtitle.textContent = inThisChannel ?
      `${count} 人在麦` :
      (activeSession && otherChannel ?
           `当前正在 ${otherChannel.name || otherChannel.id} 语音` :
           `${count} 人在麦`);
  const pillState = errorForThisChannel ?
      'error' :
      (inThisChannel ? state : (activeSession ? 'joining' : 'idle'));
  voiceStatePill.className = `voice-state-pill ${pillState}`;
  voiceStatePill.textContent = errorForThisChannel ?
      voiceStateLabel('error') :
      (inThisChannel ? voiceStateLabel(state) :
       (activeSession ? '其他频道中' : '空闲'));

  if (errorForThisChannel) {
    voiceError.textContent = voiceErrorMessage(voiceState);
    voiceError.hidden = false;
  } else {
    voiceError.hidden = true;
  }
  voiceReconnect.hidden = !inThisChannel ||
      (state !== 'reconnecting_signaling' &&
       state !== 'reconnecting_media');

  if (errorForThisChannel) {
    voiceStageCount.textContent = '连接失败';
  } else if (inThisChannel &&
             (state === 'reconnecting_signaling' ||
              state === 'reconnecting_media')) {
    voiceStageCount.textContent = '连接恢复中';
  } else {
    voiceStageCount.textContent = `${count} 人`;
  }

  voiceStage.replaceChildren();
  if (participants.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'voice-empty';
    empty.textContent = inThisChannel && state === 'joining' ?
        '正在连接语音…' :
        '还没有人正在语音，点击下方按钮加入';
    voiceStage.append(empty);
  } else {
    for (const participant of participants) {
      const userId = participant.user_id;
      const known = knownUsers.get(userId);
      const name = participant.display_name || known?.name || userId;
      const reconnecting = participant.connection_state === 'reconnecting';
      const speaking = Boolean(participant.speaking) &&
          !participant.self_muted && !participant.server_muted &&
          !participant.deafened && !reconnecting;
      const isSelf = Boolean(
          (currentUser && userId === currentUser.id) ||
          (voiceState.self_user_id && userId === voiceState.self_user_id));
      const tile = document.createElement('div');
      tile.className = `voice-tile${speaking ? ' speaking' : ''}` +
          `${reconnecting ? ' reconnecting' : ''}`;
      if (isSelf) {
        const badge = document.createElement('span');
        badge.className = 'voice-self-badge';
        badge.textContent = '你';
        tile.append(badge);
      }
      tile.append(createAvatar(
          userId, name, 'voice-avatar', participant.avatar_file_id || ''));
      const nameElement = document.createElement('div');
      nameElement.className = 'voice-tile-name';
      nameElement.textContent = name;
      const meta = document.createElement('div');
      meta.className = 'voice-tile-meta';
      if (reconnecting) {
        meta.textContent = '重连中…';
        meta.classList.add('reconnecting');
      } else if (participant.server_muted) {
        meta.textContent = '已被管理员禁音';
        meta.classList.add('muted');
      } else if (participant.self_muted) {
        meta.textContent = '已静音';
        meta.classList.add('muted');
      } else if (participant.deafened) {
        meta.textContent = '已闭麦';
        meta.classList.add('muted');
      } else if (speaking) {
        meta.textContent = '说话中';
        meta.classList.add('speaking');
      } else {
        meta.textContent = inThisChannel ? '已连接' : '在麦';
      }
      tile.append(nameElement, meta);
      if (!isSelf && inThisChannel && voiceState.self_can_manage) {
        const manage = document.createElement('button');
        manage.type = 'button';
        manage.className = 'voice-manage-button';
        manage.textContent = participant.server_muted ? '解除禁言' : '禁言';
        manage.addEventListener('click', () => {
          handler.serverMuteVoice(
              participant.user_id, !participant.server_muted);
        });
        tile.append(manage);
      }
      voiceStage.append(tile);
    }
  }

  const connectedThis = inThisChannel &&
      (state === 'connected' || state === 'reconnecting_signaling' ||
       state === 'reconnecting_media');
  const joiningThis = inThisChannel && state === 'joining';
  voiceLeaveButton.hidden = !activeSession;
  if (joiningThis) {
    voiceJoinButton.hidden = false;
    voiceJoinButton.disabled = true;
    voiceJoinButton.textContent = '正在连接语音…';
    voiceLiveControls.hidden = true;
  } else if (connectedThis) {
    voiceJoinButton.hidden = true;
    voiceJoinButton.disabled = false;
    voiceJoinButton.textContent = '加入语音';
    voiceLiveControls.hidden = false;
  } else {
    voiceJoinButton.hidden = false;
    voiceJoinButton.disabled = false;
    voiceJoinButton.textContent = activeSession ? '切换到此语音' : '加入语音';
    voiceLiveControls.hidden = true;
  }

  const self = selfVoiceParticipant();
  updateVoiceVolumeUi();

  if (inThisChannel && state === 'connected') {
    const flags: string[] = [];
    if (self?.self_muted) {
      flags.push('已静音');
    }
    if (self?.deafened) {
      flags.push('耳麦静音');
    }
    if (self?.server_muted) {
      flags.push('被管理员禁音');
    }
    voiceHint.textContent = flags.length > 0 ?
        flags.join(' · ') : '已连接到语音频道';
  } else if (inThisChannel && state === 'joining') {
    voiceHint.textContent = '正在连接语音…';
  } else if (activeSession && otherChannel) {
    voiceHint.textContent = `当前正在 ${otherChannel.name || otherChannel.id}`;
  } else if (inThisChannel && state === 'reconnecting_signaling') {
    voiceHint.textContent = '信令重连中…';
  } else if (inThisChannel && state === 'reconnecting_media') {
    voiceHint.textContent = '媒体连接恢复中…';
  } else {
    voiceHint.textContent = '';
  }
}

function renderRoomHeader(): void {
  const name = room.name || room.id || 'SKTalk';
  roomNameElement.textContent = name;
  const textCount = channels.filter((c) => c.kind === 'text').length;
  const voiceCount = channels.filter((c) => c.kind !== 'text').length;
  const onlineMembers = collectActiveMembers().length;
  roomSubtitleElement.textContent =
      `${channels.length} 个频道 · ${onlineMembers} 人在线` +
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
    const active = isVoice ?
        (viewingVoice && channel.id === activeVoiceChannelId) :
        (!viewingVoice && channel.id === activeChannelId);
    button.className = `channel-item ${isVoice ? 'voice-item' : ''} ` +
        (active ? 'active' : '');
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
      const voiceCount = channel.voice?.count ??
          channel.voice?.participants?.length ?? channel.member_count ?? 0;
      const inCall = isVoiceSessionInChannel(channel.id);
      meta.textContent = inCall ?
          `正在语音 · ${voiceCount} 人在麦` :
          (voiceCount > 0 ? `${voiceCount} 人在麦 · 点击进入` :
                            '空闲 · 点击开始语音');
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
        viewingVoice = true;
        activeVoiceChannelId = channel.id;
        renderChannelList();
        if (currentTab !== 'channels') {
          selectTab('channels');
        } else {
          updateMainPanelVisibility();
        }
        renderVoicePanel();
        return;
      }
      viewingVoice = false;
      activeVoiceChannelId = '';
      activeChannelId = channel.id;
      pendingOpenChannelId = channel.id;
      updateChatHeader(channel);
      renderChannelList();
      updateMainPanelVisibility();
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
  const memberCountValue = collectActiveMembers().length ||
      active.member_count || 0;
  channelSubtitle.textContent =
      `文字频道 · ${memberCountValue > 0 ? memberCountValue + ' 人在线' : '默认打开'}`;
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
  if (presenceReceived) {
    for (const user of onlineUsers) {
      const known = knownUsers.get(user.id);
      result.set(user.id, {
        id: user.id,
        name: user.display_name || user.username || known?.name || user.id,
        avatarFileId: user.avatar_file_id || known?.avatarFileId || '',
        derived: false,
      });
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
  // Fallback for servers without presence support: current user + chatter list.
  if (currentUser) {
    const name =
        currentUser.display_name || currentUser.username || 'Velo user';
    result.set(currentUser.id, {
      id: currentUser.id,
      name,
      avatarFileId: currentUser.avatar_file_id,
      derived: false,
    });
  }
  const messages = getActiveMessages();
  for (const message of messages) {
    if (!message.sender_id) {
      continue;
    }
    const isSelf = Boolean(currentUser && message.sender_id === currentUser.id);
    if (isSelf) {
      continue;
    }
    const known = knownUsers.get(message.sender_id);
    result.set(message.sender_id, {
      id: message.sender_id,
      name: message.sender_name || known?.name || message.sender_id,
      avatarFileId: message.sender_avatar_file_id || known?.avatarFileId || '',
      derived: true,
    });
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
    item.className = `member-item ${member.derived ? 'derived' : ''}`;
    item.append(createAvatar(member.id, member.name, '', member.avatarFileId));
    const info = document.createElement('div');
    info.className = 'member-info';
    const name = document.createElement('div');
    name.className = 'member-name';
    name.textContent = member.name;
    const status = document.createElement('div');
    status.className = 'member-status';
    status.textContent = isSelf ? '你 · 在线' :
        (member.derived ? '近期发言' : '在线');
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
  element.dataset['emojiBody'] = body;
  if (!body || emojiRequests.has(body) || !body.includes('[')) {
    return;
  }
  emojiRequests.add(body);
  void handler.getEmojiDisplayText(body).then(({text}) => {
    emojiDisplayCache.set(body, text);
    emojiRequests.delete(body);
    document.querySelectorAll<HTMLElement>('[data-emoji-body]')
        .forEach((candidate) => {
          if (candidate.dataset['emojiBody'] === body) {
            candidate.textContent = text;
          }
        });
  }).catch(() => {
    emojiRequests.delete(body);
    // Keep the raw body when emoji expansion is unavailable.
  });
}

function scheduleMessagesRender(preserveScroll = false): void {
  preserveMessageScrollOnRender =
      preserveMessageScrollOnRender || preserveScroll;
  if (messageRenderScheduled) {
    return;
  }
  messageRenderScheduled = true;
  requestAnimationFrame(() => {
    messageRenderScheduled = false;
    const preserve = preserveMessageScrollOnRender;
    preserveMessageScrollOnRender = false;
    renderMessages(preserve);
  });
}

function renderMessages(preserveScroll = false): void {
  const previousScrollHeight = messagesElement.scrollHeight;
  const previousScrollTop = messagesElement.scrollTop;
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
    const senderAvatarFileId =
        message.sender_avatar_file_id ||
        knownUsers.get(message.sender_id)?.avatarFileId || '';
    updateKnownUser(message.sender_id, senderName, senderAvatarFileId);

    const row = document.createElement('div');
    row.className = `message-row ${mine ? 'mine' : ''}`;
    row.append(createAvatar(
        message.sender_id, senderName, '', senderAvatarFileId));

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
      row.addEventListener('contextmenu', (event) => {
        const target = event.target as Element | null;
        if (target?.closest('.attachment, .message-sticker')) {
          return;
        }
        showTextMessageContextMenu(event, message.body);
      });
    } else if (!message.attachments || message.attachments.length === 0) {
      const bubble = document.createElement('div');
      bubble.className = 'message-bubble';
      bubble.textContent = `[${message.kind || '消息'}]`;
      stack.append(bubble);
    }

    if (message.attachments && message.attachments.length > 0) {
      let attachmentList: HTMLElement|null = null;
      for (const attachment of message.attachments) {
        if (attachment.sticker) {
          stack.append(createStickerElement(attachment));
          continue;
        }
        if (!attachmentList) {
          attachmentList = document.createElement('div');
          attachmentList.className = 'attachment-list';
        }
        const item = document.createElement('div');
        item.className = 'attachment';
        const rawName = attachment.name || attachment.file_id;
        const extension = rawName.includes('.') ?
            rawName.split('.').pop()?.toUpperCase().slice(0, 4) || '' : '';
        const isImage = attachment.kind === 'image' ||
            (attachment.mime || '').startsWith('image/');
        if (isImage) {
          item.classList.add('image-attachment');
          item.append(createAttachmentImage(attachment));
        } else {
          const icon = document.createElement('div');
          icon.className = 'attachment-icon';
          icon.textContent = extension || 'FILE';
          item.append(icon);
        }

        const info = document.createElement('div');
        info.className = 'attachment-info';
        const name = document.createElement('div');
        name.className = 'attachment-name';
        name.textContent = rawName;
        const size = document.createElement('div');
        size.className = 'attachment-size';
        const sizeText = formatBytes(attachment.size || 0);
        size.textContent = sizeText || '文件';
        info.append(name, size);
        item.append(info);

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
        if (isImage && attachment.file_id) {
          const favorite = document.createElement('button');
          favorite.type = 'button';
          favorite.textContent = '收藏';
          favorite.title = '收藏为表情';
          favorite.addEventListener('click', () => {
            addAttachmentToStickers(attachment);
          });
          actions.append(favorite);
        }
        item.append(actions);
        attachmentList.append(item);
      }
      if (attachmentList) {
        stack.append(attachmentList);
      }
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
  if (preserveScroll) {
    messagesElement.scrollTop =
        messagesElement.scrollHeight - previousScrollHeight +
        previousScrollTop;
  } else {
    messagesElement.scrollTop = messagesElement.scrollHeight;
  }
}

function openChannelView(channel: ChannelInfo): void {
  activeChannelId = channel.id;
  pendingOpenChannelId = '';
  hasOlderMessages = false;
  loadingOlderMessages = false;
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
  scheduleMessagesRender();
  renderMembers();
}

function closeChannelView(channelId: string): void {
  if (channelId !== activeChannelId) {
    return;
  }
  activeChannelId = '';
  pendingOpenChannelId = '';
  hasOlderMessages = false;
  loadingOlderMessages = false;
  setChatStatus('');
  renderChannelList();
  ensureDefaultTextChannelOpen();
  scheduleMessagesRender();
  renderMembers();
}

function renderTasks(): void {
  renderTaskList(taskList, uploadTasks, downloadTasks, {
    onOpen: (localPath) => {
      handler.openLocalPath(localPath);
    },
    onDismiss: (task) => {
      if (task.type === 'upload') {
        if (task.tempPath) {
          handler.deleteTempFile(task.tempPath);
        }
        uploadTasks.delete(task.id);
      } else {
        downloadTasks.delete(task.id);
      }
      renderTasks();
    },
    onCancel: (task) => {
      if (task.type === 'upload') {
        handler.cancelUpload(BigInt(task.id));
      } else {
        handler.cancelDownload(BigInt(task.id));
      }
    },
  });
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
  document.body.dataset['tab'] = tab;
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
    updateMainPanelVisibility();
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
  closeModal(closeChoiceModal);
}

function openCloseChoiceModal(): void {
  closeAllModals();
  openModal(closeChoiceModal);
  closeChoiceTrayButton.focus();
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
    updateMainPanelVisibility();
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
    onlineUsers = [];
    presenceReceived = false;
    connectionReady = false;
    signalingState = 'disconnected';
    hasOlderMessages = false;
    loadingOlderMessages = false;
    viewingVoice = false;
    activeVoiceChannelId = '';
    voiceState = {state: 'idle', participants: []};
    messagesByChannel.clear();
    sessions = [];
    sessionsLoaded = false;
    sessionsLoading = false;
    knownUsers.clear();
    imageStore.clear();
    emojiPicker.reset();
    currentTab = 'channels';
    loginButton.disabled = false;
    registerButton.disabled = false;
    closeAllModals();
    renderUser();
    renderProfile();
    renderMessages();
    selectTab('channels');
    updateMainPanelVisibility();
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
      if (task.tempPath) {
        handler.deleteTempFile(task.tempPath);
        task.tempPath = undefined;
      }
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
      if (task?.tempPath) {
        handler.deleteTempFile(task.tempPath);
      }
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
  if (imageStore.handleDownloadEvent(type, data)) {
    return;
  }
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
      const user = parseJson<UserInfo>(payload, {
        id: '',
        username: '',
        display_name: '',
        avatar_file_id: '',
        password_change_required: false,
      });
      currentUser = user;
      updateKnownUser(user.id,
          user.display_name || user.username, user.avatar_file_id || '');
      if (user.id && onlineUsers.length > 0) {
        onlineUsers = onlineUsers.map((online) => {
          if (online.id !== user.id) {
            return online;
          }
          return {
            ...online,
            username: user.username || online.username,
            display_name: user.display_name || online.display_name,
            avatar_file_id: user.avatar_file_id || '',
          };
        });
      }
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
    case 'room.presence': {
      const data = parseJson<PresencePayload>(payload, {});
      onlineUsers = Array.isArray(data.users) ?
          data.users.filter((user) => Boolean(user.id)) : [];
      presenceReceived = true;
      for (const user of onlineUsers) {
        updateKnownUser(user.id,
            user.display_name || user.username || user.id,
            user.avatar_file_id || '');
      }
      renderMembers();
      renderRoomHeader();
      renderMessages();
      break;
    }
    case 'room.channels': {
      const data = parseJson<ChannelsPayload>(payload, {});
      if (Array.isArray(data.channels)) {
        channels = data.channels;
        renderChannelList();
        ensureDefaultTextChannelOpen();
        renderMembers();
        if (viewingVoice) {
          renderVoicePanel();
        }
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
      const senderAvatarFileId = message.sender_avatar_file_id ||
          knownUsers.get(message.sender_id)?.avatarFileId || '';
      updateKnownUser(message.sender_id,
          message.sender_name || message.sender_id, senderAvatarFileId);
      let channelMessages = messagesByChannel.get(message.channel_id);
      if (!channelMessages) {
        channelMessages = new Map<string, MessageInfo>();
        messagesByChannel.set(message.channel_id, channelMessages);
      }
      channelMessages.set(message.id, message);
      if (message.channel_id === activeChannelId) {
        scheduleMessagesRender();
        renderMembers();
      }
      break;
    }
    case 'chat.message.deleted': {
      const data = parseJson<MessageDeletedPayload>(payload, {});
      if (data.channel_id && data.message_id) {
        messagesByChannel.get(data.channel_id)?.delete(data.message_id);
        if (data.channel_id === activeChannelId) {
          scheduleMessagesRender();
          renderMembers();
        }
      }
      break;
    }
    case 'chat.sender.updated': {
      const data = parseJson<SenderUpdatedPayload>(payload, {});
      if (data.user_id) {
        const userId = data.user_id;
        const displayName = data.display_name || userId;
        const hasAvatar = typeof data.avatar_file_id === 'string';
        const avatarFileId = hasAvatar ? (data.avatar_file_id || '') : undefined;
        updateKnownUser(userId, displayName, avatarFileId);
        updateMessageSenderProfile(userId, displayName, avatarFileId);
        onlineUsers = onlineUsers.map((online) => {
          if (online.id !== userId) {
            return online;
          }
          return {
            ...online,
            display_name: data.display_name || online.display_name,
            avatar_file_id: hasAvatar ?
                (avatarFileId || '') : online.avatar_file_id,
          };
        });
        if (currentUser && currentUser.id === userId) {
          currentUser = {
            ...currentUser,
            display_name: data.display_name || currentUser.display_name,
            avatar_file_id: hasAvatar ?
                (avatarFileId || '') : currentUser.avatar_file_id,
          };
          renderUser();
          renderProfile();
        }
        scheduleMessagesRender();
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
      const data = parseJson<HistoryLoadedPayload>(payload, {});
      let preserveScroll = false;
      if (!data.channel_id || data.channel_id === activeChannelId) {
        hasOlderMessages = Boolean(data.has_older);
        if (loadingOlderMessages) {
          preserveScroll = true;
          loadingOlderMessages = false;
          if (olderLoadTimer !== undefined) {
            window.clearTimeout(olderLoadTimer);
            olderLoadTimer = undefined;
          }
        }
      }
      setChatStatus('');
      scheduleMessagesRender(preserveScroll);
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
    case 'voice.state': {
      const data = parseJson<VoiceStateInfo>(payload, {});
      voiceState = {
        ...data,
        participants: Array.isArray(data.participants) ?
            data.participants : [],
      };
      for (const participant of voiceState.participants || []) {
        updateKnownUser(participant.user_id,
            participant.display_name || participant.user_id,
            participant.avatar_file_id || '');
      }
      renderChannelList();
      if (viewingVoice) {
        renderVoicePanel();
      }
      break;
    }
    case 'signaling.state': {
      const data = parseJson<SignalingStatePayload>(payload, {});
      if (data.state) {
        setConnectionStatus(data.state);
        if (creatingChannel && !connectionReady) {
          finishCreateChannelRequest();
          if (!createChannelModal.hidden) {
            setModalError(createChannelError,
                '连接已断开，创建未完成，请重试');
          }
        }
      }
      break;
    }
    case 'stickers.updated': {
      emojiPicker.handleStickersUpdated(parseJson<StickersPayload>(payload, {}));
      break;
    }
    case 'window.close_requested': {
      openCloseChoiceModal();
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
          currentUser.display_name || currentUser.username,
          currentUser.avatar_file_id || '');
    }
    if (info.room) {
      room = info.room;
    }
    if (Array.isArray(info.channels)) {
      channels = info.channels;
    }
    if (Array.isArray(info.online_users)) {
      onlineUsers = info.online_users.filter((user) => Boolean(user.id));
      presenceReceived = true;
      for (const user of onlineUsers) {
        updateKnownUser(user.id,
            user.display_name || user.username || user.id,
            user.avatar_file_id || '');
      }
    }
    if (info.voice_state) {
      voiceState = {
        ...info.voice_state,
        participants: Array.isArray(info.voice_state.participants) ?
            info.voice_state.participants : [],
      };
      if (isVoiceSessionActive() && voiceState.channel_id &&
          channels.some((channel) => channel.id === voiceState.channel_id)) {
        activeVoiceChannelId = voiceState.channel_id;
        viewingVoice = true;
      }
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
  channelSearchInput.addEventListener('input', () => {
    channelSearch = channelSearchInput.value;
    renderChannelList();
  });

  byId<HTMLButtonElement>('add-text-channel').addEventListener('click', () => {
    openCreateChannelModal('text');
  });
  byId<HTMLButtonElement>('add-voice-channel').addEventListener('click', () => {
    openCreateChannelModal('voice');
  });

  composer.addEventListener('mousedown', (event) => {
    const target = event.target as Element | null;
    if (!target) {
      return;
    }
    if (target.closest('#attach-button, #emoji-button, .send-button')) {
      return;
    }
    if (target === messageInput) {
      return;
    }
    event.preventDefault();
    messageInput.focus();
  });

  composer.addEventListener('paste', (event) => {
    const clipboardData = event.clipboardData;
    if (!clipboardData) {
      return;
    }
    const text = clipboardData.getData('text/plain');
    const imageItem = [...clipboardData.items].find(
        (item) => item.kind === 'file' && item.type.startsWith('image/'));
    if (imageItem && !text) {
      const file = imageItem.getAsFile();
      if (!file) {
        return;
      }
      event.preventDefault();
      void uploadPastedImage(file);
      return;
    }
    if (text) {
      event.preventDefault();
      insertTextIntoMessageInput(text);
    }
  });

  composer.addEventListener('submit', (event) => {
    event.preventDefault();
    const body = messageInput.value.trim();
    if (!body || !activeChannelId || !currentTextChannel()) {
      messageInput.focus();
      return;
    }
    handler.sendChatMessage(body);
    messageInput.value = '';
    messageInput.focus();
  });

  attachButton.addEventListener('click', () => {
    void pickAndUploadAttachment();
  });

  voiceJoinButton.addEventListener('click', () => {
    if (activeVoiceChannelId) {
      handler.setVoiceInputVolume(voiceInputVolume);
      handler.setVoiceOutputVolume(voiceOutputVolume);
      handler.joinVoice(activeVoiceChannelId);
    }
  });
  voiceLeaveButton.addEventListener('click', () => {
    handler.leaveVoice();
  });
  voiceMuteButton.addEventListener('click', () => {
    const self = selfVoiceParticipant();
    const next = !Boolean(self?.self_muted);
    if (self) {
      self.self_muted = next;
    }
    handler.setVoiceMuted(next);
    renderVoicePanel();
  });
  voiceDeafenButton.addEventListener('click', () => {
    const self = selfVoiceParticipant();
    const next = !Boolean(self?.deafened);
    if (self) {
      self.deafened = next;
    }
    handler.setVoiceDeafened(next);
    renderVoicePanel();
  });
  voiceMicVolumeInput.addEventListener('input', () => {
    setVoiceInputVolume(Number(voiceMicVolumeInput.value) / 100);
  });
  voiceDeafenVolumeInput.addEventListener('input', () => {
    setVoiceOutputVolume(Number(voiceDeafenVolumeInput.value) / 100);
  });
  const micVolumeControl =
      voiceMuteButton.closest<HTMLElement>('.voice-volume-control');
  micVolumeControl?.addEventListener('wheel', (event) => {
    event.preventDefault();
    adjustVoiceInputVolume(event.deltaY < 0 ? 0.05 : -0.05);
  }, {passive: false});
  const outputVolumeControl =
      voiceDeafenButton.closest<HTMLElement>('.voice-volume-control');
  outputVolumeControl?.addEventListener('wheel', (event) => {
    event.preventDefault();
    adjustVoiceOutputVolume(event.deltaY < 0 ? 0.05 : -0.05);
  }, {passive: false});
  handler.setVoiceInputVolume(voiceInputVolume);
  handler.setVoiceOutputVolume(voiceOutputVolume);
  updateVoiceVolumeUi();

  messagesElement.addEventListener('scroll', () => {
    if (!activeChannelId || !hasOlderMessages || loadingOlderMessages ||
        messagesElement.scrollTop > 24) {
      return;
    }
    loadingOlderMessages = true;
    setChatStatus('正在加载更早消息…');
    handler.loadOlderMessages(activeChannelId);
    if (olderLoadTimer !== undefined) {
      window.clearTimeout(olderLoadTimer);
    }
    olderLoadTimer = window.setTimeout(() => {
      if (!loadingOlderMessages) {
        return;
      }
      loadingOlderMessages = false;
      olderLoadTimer = undefined;
      setChatStatus('');
    }, 8000);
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
    void writeClipboardText(text).then((ok) => {
      setProfileStorageStatus(ok ? '账号 ID 已复制' : `账号 ID：${text}`);
    });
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
    if (!connectionReady) {
      setModalError(createChannelError,
          signalingState === 'connecting' || signalingState === 'authenticating' ?
              '正在连接服务器，请稍后重试' :
              '当前未连接服务器，请确认服务已启动后重试');
      return;
    }
    setModalError(createChannelError, '');
    creatingChannel = true;
    createChannelSubmit.disabled = true;
    createChannelSubmit.textContent = '创建中…';
    handler.createChannel(name, createChannelKind.value);
  });

  closeChoiceTrayButton.addEventListener('click', () => {
    closeModal(closeChoiceModal);
    handler.windowHideToTray();
  });
  closeChoiceExitButton.addEventListener('click', () => {
    closeModal(closeChoiceModal);
    handler.windowQuit();
  });

  document.querySelectorAll<HTMLElement>('[data-close-modal]').forEach((button) => {
    button.addEventListener('click', () => {
      const id = button.dataset['closeModal'];
      if (id) {
        closeModal(byId<HTMLElement>(id));
      }
    });
  });

  for (const modal of [editProfileModal, changePasswordModal, createChannelModal, closeChoiceModal]) {
    modal.addEventListener('click', (event) => {
      if (event.target === modal) {
        closeModal(modal);
      }
    });
  }

  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') {
      closeAllModals();
      emojiPicker.setVisible(false);
      hideContextMenu();
    }
  });

  document.addEventListener('selectstart', (event) => {
    if (!isEditableTarget(event.target)) {
      event.preventDefault();
    }
  });
  document.addEventListener('dragstart', (event) => {
    if (!isEditableTarget(event.target)) {
      event.preventDefault();
    }
  });
  document.addEventListener('contextmenu', (event) => {
    hideContextMenu();
    if (!isEditableTarget(event.target)) {
      event.preventDefault();
    }
  });
  document.addEventListener('click', () => {
    hideContextMenu();
  });
  document.addEventListener('scroll', () => {
    hideContextMenu();
  }, true);
  window.addEventListener('blur', () => {
    hideContextMenu();
  });
  window.addEventListener('resize', () => {
    hideContextMenu();
  });
}

document.addEventListener('DOMContentLoaded', () => {
  loadRememberedAccount();
  setupEvents();
  setupWindowChrome();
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
  void emojiPicker.loadData();
});
