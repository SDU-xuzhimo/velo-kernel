// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {ErrorPayload} from './types.js';

export function parseJson<T>(text: string, fallback: T): T {
  try {
    return JSON.parse(text) as T;
  } catch {
    return fallback;
  }
}

export function normalizeId(value: unknown): string {
  const number = Number(value ?? 0);
  return String(Math.trunc(Number.isFinite(number) ? number : 0));
}

export function formatBytes(bytes: number): string {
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

export function formatTime(ms?: number): string {
  if (!ms) {
    return '';
  }
  return new Date(ms).toLocaleTimeString([], {hour: '2-digit', minute: '2-digit'});
}

export function formatDateTime(ms?: number): string {
  if (!ms) {
    return '';
  }
  const date = new Date(ms);
  return `${date.getMonth() + 1}月${date.getDate()}日 ${formatTime(ms)}`;
}

export function avatarInitial(name: string): string {
  const trimmed = name.trim();
  return trimmed ? trimmed.slice(0, 1).toUpperCase() : '?';
}

export function avatarVariantClass(id: string, currentUserId = ''): string {
  if (currentUserId && id === currentUserId) {
    return '';
  }
  let hash = 0;
  for (let i = 0; i < id.length; i++) {
    hash = (hash * 31 + id.charCodeAt(i)) | 0;
  }
  return `alt-avatar-${Math.abs(hash) % 4 + 1}`;
}

export function formatErrorMessage(
    data: ErrorPayload, fallback: string): string {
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
