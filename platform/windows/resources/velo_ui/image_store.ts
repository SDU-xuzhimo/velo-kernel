// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {DownloadEventPayload} from './types.js';
import {normalizeId} from './ui_utils.js';

export type ImageKind = 'avatar'|'sticker'|'attachment';

interface ImageBackend {
  startCachedDownload(fileId: string, variant: string): Promise<{id: bigint}>;
  readImageFileAsDataUrl(path: string): Promise<{dataUrl: string}>;
}

interface ImageDownloadRequest {
  key: string;
  fileId: string;
  variant: string;
  kind: ImageKind;
  generation: number;
}

export function preferredImageVariant(mime?: string, name?: string): string {
  const lowerMime = (mime || '').toLowerCase();
  const lowerName = (name || '').toLowerCase();
  return lowerMime === 'image/gif' || lowerName.endsWith('.gif') ?
      'original' : 'thumb';
}

async function toDisplayUrl(dataUrl: string): Promise<string> {
  if (!dataUrl.startsWith('data:')) {
    return dataUrl;
  }
  try {
    const response = await fetch(dataUrl);
    const blob = await response.blob();
    return URL.createObjectURL(blob);
  } catch {
    return dataUrl;
  }
}

export class ImageStore {
  private readonly dataUrls = new Map<string, string>();
  private readonly blobUrls = new Set<string>();
  private readonly downloads = new Map<string, ImageDownloadRequest>();
  private readonly pendingByKey = new Map<string, ImageDownloadRequest>();
  private readonly requested = new Set<string>();
  private readonly waiters =
      new Map<string, Array<(url: string|null) => void>>();
  private generation = 0;

  constructor(
      private readonly backend: ImageBackend,
      private readonly onStickerReady: () => void = () => {}) {}

  key(variant: string, fileId: string): string {
    return `${variant}:${fileId}`;
  }

  loadDisplayUrl(fileId: string, variant: string, kind: ImageKind,
                 timeoutMs = 8000): Promise<string|null> {
    const key = this.key(variant, fileId);
    const existing = this.dataUrls.get(key);
    if (existing) {
      return Promise.resolve(existing);
    }
    this.ensure(fileId, variant, kind);
    return new Promise<string|null>((resolve) => {
      let settled = false;
      let timer = 0;
      const finish = (url: string|null): void => {
        if (settled) {
          return;
        }
        settled = true;
        if (timer) {
          window.clearTimeout(timer);
        }
        resolve(url);
      };
      const list = this.waiters.get(key) ?? [];
      list.push(finish);
      this.waiters.set(key, list);
      timer = window.setTimeout(() => {
        const current = this.waiters.get(key);
        if (current) {
          const index = current.indexOf(finish);
          if (index >= 0) {
            current.splice(index, 1);
          }
          if (current.length === 0) {
            this.waiters.delete(key);
          }
        }
        finish(this.dataUrls.get(key) ?? null);
      }, timeoutMs);
    });
  }

  private settleWaiters(key: string): void {
    const list = this.waiters.get(key);
    if (!list) {
      return;
    }
    this.waiters.delete(key);
    const url = this.dataUrls.get(key) ?? null;
    for (const resolve of list) {
      resolve(url);
    }
  }

  bind(element: HTMLElement, fileId: string, variant: string,
       kind: ImageKind, placeholder = ''): void {
    if (!fileId) {
      delete element.dataset['imageKey'];
      return;
    }
    const key = this.key(variant, fileId);
    element.dataset['imageKey'] = key;
    if (this.dataUrls.has(key)) {
      this.applyToElement(element, key);
      return;
    }
    if (placeholder) {
      element.textContent = placeholder;
    }
    this.ensure(fileId, variant, kind);
  }

  private applyToElement(element: HTMLElement, key: string): void {
    const url = this.dataUrls.get(key);
    if (!url) {
      return;
    }
    element.style.backgroundImage = `url("${url}")`;
    element.classList.add('has-image');
    element.textContent = '';
  }

  private applyToDom(key: string): void {
    document.querySelectorAll<HTMLElement>('[data-image-key]').forEach((element) => {
      if (element.dataset['imageKey'] === key) {
        this.applyToElement(element, key);
      }
    });
  }

  private ensure(fileId: string, variant: string, kind: ImageKind): void {
    if (!fileId) {
      return;
    }
    const key = this.key(variant, fileId);
    if (this.dataUrls.has(key) || this.requested.has(key)) {
      return;
    }
    const request: ImageDownloadRequest = {
      key,
      fileId,
      variant,
      kind,
      generation: this.generation,
    };
    this.requested.add(key);
    this.pendingByKey.set(key, request);
    void this.backend.startCachedDownload(fileId, variant).then(({id}) => {
      if (this.generation !== request.generation ||
          this.pendingByKey.get(key) !== request) {
        return;
      }
      const downloadId = String(id);
      if (Number(downloadId) <= 0) {
        this.pendingByKey.delete(key);
        this.requested.delete(key);
        this.settleWaiters(key);
        return;
      }
      this.downloads.set(downloadId, request);
    }).catch(() => {
      if (this.pendingByKey.get(key) === request) {
        this.pendingByKey.delete(key);
        this.requested.delete(key);
      }
      this.settleWaiters(key);
    });
  }

  // Returns true when the event belonged to an image-only request and should
  // not be shown in the user-facing transfer list.
  handleDownloadEvent(type: string, data: DownloadEventPayload): boolean {
    const key = normalizeId(data.download_id);
    let imageRequest = this.downloads.get(key);
    if (!imageRequest &&
        (type === 'download.completed' || type === 'download.failed' ||
         type === 'download.canceled')) {
      const fileId = data.file?.id || '';
      const variant = data.file?.variant || '';
      if (fileId && variant) {
        const pending = this.pendingByKey.get(this.key(variant, fileId));
        if (pending) {
          imageRequest = pending;
        }
      }
    }
    if (!imageRequest) {
      return false;
    }
    if (type !== 'download.completed' && type !== 'download.failed' &&
        type !== 'download.canceled') {
      return true;
    }
    this.downloads.delete(key);
    this.pendingByKey.delete(imageRequest.key);
    if (this.generation !== imageRequest.generation) {
      return true;
    }
    if (type === 'download.completed') {
      const localPath = data.file?.local_path || '';
      if (!localPath) {
        this.requested.delete(imageRequest.key);
        this.settleWaiters(imageRequest.key);
        return true;
      }
      const request = imageRequest;
      const generation = this.generation;
      void this.backend.readImageFileAsDataUrl(localPath)
          .then(async ({dataUrl}) => {
            if (this.generation !== generation) {
              return;
            }
            if (!dataUrl) {
              this.requested.delete(request.key);
              this.settleWaiters(request.key);
              return;
            }
            const displayUrl = await toDisplayUrl(dataUrl);
            if (this.generation !== generation) {
              if (displayUrl.startsWith('blob:')) {
                URL.revokeObjectURL(displayUrl);
              }
              return;
            }
            if (displayUrl.startsWith('blob:')) {
              this.blobUrls.add(displayUrl);
            }
            this.dataUrls.set(request.key, displayUrl);
            this.applyToDom(request.key);
            this.settleWaiters(request.key);
            if (request.kind === 'sticker') {
              this.onStickerReady();
            }
          }).catch(() => {
            if (this.generation === generation) {
              this.requested.delete(request.key);
              this.settleWaiters(request.key);
            }
          });
    } else if (type === 'download.failed' || type === 'download.canceled') {
      this.requested.delete(imageRequest.key);
      this.settleWaiters(imageRequest.key);
    }
    return true;
  }

  clear(): void {
    this.generation++;
    for (const url of this.blobUrls) {
      URL.revokeObjectURL(url);
    }
    this.blobUrls.clear();
    this.dataUrls.clear();
    this.downloads.clear();
    this.pendingByKey.clear();
    this.requested.clear();
    const waiters = [...this.waiters.values()];
    this.waiters.clear();
    for (const list of waiters) {
      for (const resolve of list) {
        resolve(null);
      }
    }
  }
}
