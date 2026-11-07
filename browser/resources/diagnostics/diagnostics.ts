// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {DiagnosticsObserverInterface} from './diagnostics.mojom-webui.js';
import {Diagnostics, DiagnosticsObserverReceiver} from './diagnostics.mojom-webui.js';

const handler = Diagnostics.getRemote();

function log(line: string) {
  const el = document.getElementById('log')!;
  el.textContent = el.textContent + line + '\n';
}

class Observer implements DiagnosticsObserverInterface {
  onEvent(type: string, payload: string): void {
    log(`event ${type}: ${payload}`);
    // 回 ping 一次，便于在 native 日志里验证 browser -> page -> browser 往返。
    handler.ping('event:' + type);
  }
}

async function refresh() {
  const {json} = await handler.getSnapshot();
  log('snapshot: ' + json);
}

async function ping() {
  const {reply} = await handler.ping('hello from webui');
  log('ping: ' + reply);
}

document.addEventListener('DOMContentLoaded', () => {
  document.getElementById('refresh')!.addEventListener('click', refresh);
  document.getElementById('ping')!.addEventListener('click', ping);

  handler.subscribe(
      new DiagnosticsObserverReceiver(new Observer()).$.bindNewPipeAndPassRemote());
  refresh();
  ping();
});
