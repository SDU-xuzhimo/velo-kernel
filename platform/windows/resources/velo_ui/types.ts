// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

export interface DeviceInfo {
  id: string;
  name: string;
  platform: string;
}

export interface UserInfo {
  id: string;
  username: string;
  display_name: string;
  avatar_file_id: string;
  password_change_required: boolean;
}

export interface RoomInfo {
  joined?: boolean;
  id?: string;
  name?: string;
  domain_id?: string;
}

export interface ChannelInfo {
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
    joined?: boolean;
    joined_on_this_device?: boolean;
    device_name?: string | null;
    participants?: VoiceParticipantInfo[];
  };
}

export interface AttachmentInfo {
  file_id: string;
  kind?: string;
  name?: string;
  mime?: string;
  size?: number;
  sha256?: string;
  download_url?: string;
  sticker?: boolean;
}

export interface VoiceParticipantInfo {
  voice_session_id?: string;
  user_id: string;
  display_name?: string;
  avatar_file_id?: string;
  self_muted?: boolean;
  server_muted?: boolean;
  deafened?: boolean;
  speaking?: boolean;
  connection_state?: string;
  joined_at_ms?: number;
}

export interface VoiceStateInfo {
  state?: string;
  channel_id?: string;
  voice_session_id?: string;
  self_user_id?: string;
  self_can_manage?: boolean;
  error_code?: string;
  error_message?: string;
  participants?: VoiceParticipantInfo[];
}

export interface MessageInfo {
  id: string;
  channel_id: string;
  sender_id: string;
  sender_name: string;
  sender_avatar_file_id?: string;
  body: string;
  kind: string;
  attachments?: AttachmentInfo[];
  created_at_ms?: number;
  server_seq?: number;
  status?: string;
}

export interface OnlineUserInfo {
  id: string;
  username: string;
  display_name: string;
  avatar_file_id?: string;
}

export interface PresencePayload {
  room_id?: string;
  users?: OnlineUserInfo[];
}

export interface EmojiItemInfo {
  id: string;
  name?: string;
  text?: string;
  asset?: string;
}

export interface EmojiPackInfo {
  id: string;
  name?: string;
  items?: EmojiItemInfo[];
}

export interface EmojiCatalogInfo {
  packs?: EmojiPackInfo[];
}

export interface StickerInfo {
  id?: string;
  file_id: string;
  name?: string;
  mime?: string;
  size_bytes?: number;
  created_at?: number;
}

export interface StickersPayload {
  stickers?: StickerInfo[];
}

export interface SessionInfo {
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

export interface BootstrapInfo {
  auth_state?: string;
  base_url?: string;
  ws_url?: string;
  version?: string;
  device?: DeviceInfo;
  user?: UserInfo;
  room?: RoomInfo;
  channels?: ChannelInfo[];
  online_users?: OnlineUserInfo[];
  voice_state?: VoiceStateInfo;
}

export interface AuthStatePayload {
  state?: string;
}

export interface ErrorPayload {
  code?: string;
  message?: string;
  request_type?: string;
}

export interface ChannelsPayload {
  channels?: ChannelInfo[];
}

export interface ChannelPayload {
  channel?: ChannelInfo;
}

export interface ChannelClosedPayload {
  channel_id?: string;
}

export interface MessagePayload {
  message?: MessageInfo;
}

export interface MessageDeletedPayload {
  channel_id?: string;
  message_id?: string;
}

export interface RoomStatePayload {
  joined?: boolean;
  room_id?: string;
  room_name?: string;
  domain_id?: string;
}

export interface SignalingStatePayload {
  state?: string;
}

export interface SessionsPayload {
  sessions?: SessionInfo[];
}

export interface SessionRevokedPayload {
  id?: string;
}

export interface SenderUpdatedPayload {
  user_id?: string;
  display_name?: string;
  avatar_file_id?: string;
}

export interface ChannelActivityPayload {
  channel_id?: string;
  preview?: string;
  unread_count?: number;
}

export interface HistoryLoadedPayload {
  channel_id?: string;
  room_id?: string;
  count?: number;
  has_more?: boolean;
  has_older?: boolean;
}

export interface PickedFilePayload {
  path?: string;
  name?: string;
  mime?: string;
  size_bytes?: number;
}

export interface UploadEventPayload {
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

export interface DownloadEventPayload {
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

export type TaskType = 'upload'|'download';
export type DownloadPurpose = 'open'|'save';
export type UploadPurpose = 'chat'|'avatar';
export type TabName = 'channels'|'profile';

export interface TransferTask {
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
  tempPath?: string;
}

export interface KnownUser {
  id: string;
  name: string;
  avatarFileId?: string;
  derived?: boolean;
}
