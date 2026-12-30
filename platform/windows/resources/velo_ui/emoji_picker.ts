// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {ImageStore} from './image_store.js';
import {preferredImageVariant} from './image_store.js';
import type {
  EmojiCatalogInfo,
  EmojiPackInfo,
  StickerInfo,
  StickersPayload,
} from './types.js';
import {parseJson} from './ui_utils.js';

interface EmojiPickerBackend {
  getEmojiCatalogJson(): Promise<{json: string}>;
  getStickersJson(): Promise<{json: string}>;
  sendChatAttachment(
      fileId: string,
      kind: string,
      name: string,
      mime: string,
      sizeBytes: bigint,
      sticker: boolean): void;
  removeSticker(fileId: string): void;
}

export interface EmojiPickerOptions {
  backend: EmojiPickerBackend;
  imageStore: ImageStore;
  input: HTMLInputElement;
  canSendSticker: () => boolean;
  setStatus: (message: string) => void;
}

function requireElement<T extends HTMLElement>(id: string): T {
  const element = document.getElementById(id);
  if (!element) {
    throw new Error(`Missing UI element: ${id}`);
  }
  return element as T;
}

export class EmojiPicker {
  private readonly panel = requireElement<HTMLElement>('emoji-panel');
  private readonly content = requireElement<HTMLElement>('emoji-panel-content');
  private readonly tabBuiltin =
      requireElement<HTMLButtonElement>('emoji-tab-builtin');
  private readonly tabStickers =
      requireElement<HTMLButtonElement>('emoji-tab-stickers');
  private readonly button = requireElement<HTMLButtonElement>('emoji-button');

  private emojiPacks: EmojiPackInfo[] = [];
  private favoriteStickers: StickerInfo[] = [];
  private emojiDataLoaded = false;
  private stickersFromEvent = false;
  private visible = false;
  private tab: 'builtin'|'stickers' = 'builtin';

  constructor(private readonly options: EmojiPickerOptions) {
    this.button.addEventListener('click', () => {
      this.setVisible(!this.visible);
    });
    requireElement<HTMLButtonElement>('emoji-panel-close').addEventListener(
        'click', () => {
          this.setVisible(false);
        });
    this.tabBuiltin.addEventListener('click', () => {
      this.tab = 'builtin';
      this.render();
    });
    this.tabStickers.addEventListener('click', () => {
      this.tab = 'stickers';
      this.render();
    });
    document.addEventListener('click', (event) => {
      if (!this.visible) {
        return;
      }
      const target = event.target as Node | null;
      if (target &&
          (this.panel.contains(target) || this.button.contains(target))) {
        return;
      }
      this.setVisible(false);
    });
  }

  isVisible(): boolean {
    return this.visible;
  }

  setVisible(visible: boolean): void {
    this.visible = visible;
    this.panel.hidden = !visible;
    if (visible) {
      void this.loadData();
      this.render();
    }
  }

  async loadData(): Promise<void> {
    if (this.emojiDataLoaded) {
      return;
    }
    this.emojiDataLoaded = true;
    try {
      const [{json: catalogJson}, {json: stickersJson}] = await Promise.all([
        this.options.backend.getEmojiCatalogJson(),
        this.options.backend.getStickersJson(),
      ]);
      const catalog = parseJson<EmojiCatalogInfo>(catalogJson, {});
      this.emojiPacks = Array.isArray(catalog.packs) ? catalog.packs : [];
      if (!this.stickersFromEvent) {
        const stickers = parseJson<StickersPayload>(stickersJson, {});
        this.favoriteStickers = Array.isArray(stickers.stickers) ?
            stickers.stickers.filter((sticker) => Boolean(sticker.file_id)) : [];
      }
    } catch {
      this.emojiPacks = [];
    }
    if (this.visible) {
      this.render();
    }
  }

  handleStickersUpdated(data: StickersPayload): void {
    if (!Array.isArray(data.stickers)) {
      return;
    }
    this.favoriteStickers = data.stickers.filter(
        (sticker) => Boolean(sticker.file_id));
    this.stickersFromEvent = true;
    if (this.visible) {
      this.render();
    }
  }

  reset(): void {
    this.favoriteStickers = [];
    this.stickersFromEvent = false;
    this.setVisible(false);
  }

  private insertEmojiText(text: string): void {
    const input = this.options.input;
    const start = input.selectionStart ?? input.value.length;
    const end = input.selectionEnd ?? start;
    const next = input.value.slice(0, start) + text + input.value.slice(end);
    input.value = next;
    const cursor = start + text.length;
    input.focus();
    input.setSelectionRange(cursor, cursor);
    this.setVisible(false);
  }

  private sendSticker(sticker: StickerInfo): void {
    if (!this.options.canSendSticker()) {
      this.options.setStatus('请先打开一个文字频道');
      return;
    }
    this.options.backend.sendChatAttachment(
        sticker.file_id,
        'image',
        sticker.name || 'sticker',
        sticker.mime || 'image/png',
        BigInt(Math.max(0, Math.trunc(sticker.size_bytes || 0))),
        true);
    this.options.setStatus('');
    this.setVisible(false);
  }

  render(): void {
    this.tabBuiltin.classList.toggle('active', this.tab === 'builtin');
    this.tabStickers.classList.toggle('active', this.tab === 'stickers');
    this.tabBuiltin.setAttribute(
        'aria-selected', this.tab === 'builtin' ? 'true' : 'false');
    this.tabStickers.setAttribute(
        'aria-selected', this.tab === 'stickers' ? 'true' : 'false');
    this.content.replaceChildren();

    if (this.tab === 'builtin') {
      const grid = document.createElement('div');
      grid.className = 'emoji-grid';
      let count = 0;
      for (const pack of this.emojiPacks) {
        for (const item of pack.items || []) {
          if (!item.text) {
            continue;
          }
          const cell = document.createElement('button');
          cell.type = 'button';
          cell.className = 'emoji-cell';
          cell.textContent = item.text;
          cell.title = item.name || '';
          cell.addEventListener('click', () => {
            this.insertEmojiText(item.text || '');
          });
          grid.append(cell);
          count++;
        }
      }
      if (count === 0) {
        const empty = document.createElement('div');
        empty.className = 'emoji-empty';
        empty.textContent = '暂无可用表情';
        this.content.append(empty);
      } else {
        this.content.append(grid);
      }
      return;
    }

    if (this.favoriteStickers.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'emoji-empty';
      empty.textContent = '暂无收藏表情。在图片或表情上右键选择“添加到表情”即可添加。';
      this.content.append(empty);
      return;
    }
    const grid = document.createElement('div');
    grid.className = 'sticker-grid';
    for (const sticker of this.favoriteStickers) {
      const cell = document.createElement('div');
      cell.className = 'sticker-cell';
      cell.title = sticker.name || '收藏表情';
      const thumb = document.createElement('div');
      thumb.className = 'sticker-thumb';
      const variant = preferredImageVariant(sticker.mime, sticker.name);
      this.options.imageStore.bind(
          thumb, sticker.file_id, variant, 'sticker', '表情');
      const remove = document.createElement('button');
      remove.type = 'button';
      remove.className = 'sticker-remove';
      remove.title = '取消收藏';
      remove.textContent = '×';
      remove.addEventListener('click', (event) => {
        event.stopPropagation();
        this.options.backend.removeSticker(sticker.file_id);
      });
      cell.addEventListener('click', () => {
        this.sendSticker(sticker);
      });
      cell.append(thumb, remove);
      grid.append(cell);
    }
    this.content.append(grid);
  }
}
