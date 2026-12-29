// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {TransferTask} from './types.js';

export interface TransferViewActions {
  onOpen(localPath: string): void;
  onDismiss(task: TransferTask): void;
  onCancel(task: TransferTask): void;
}

function renderTask(task: TransferTask, actions: TransferViewActions): HTMLElement {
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

  const taskActions = document.createElement('div');
  taskActions.className = 'task-actions';
  if (task.status === 'failed' || task.status === 'completed') {
    if (task.status === 'completed' && task.localPath) {
      const open = document.createElement('button');
      open.type = 'button';
      open.textContent = '打开';
      open.addEventListener('click', () => {
        if (task.localPath) {
          actions.onOpen(task.localPath);
        }
      });
      taskActions.append(open);
    }
    const dismiss = document.createElement('button');
    dismiss.type = 'button';
    dismiss.textContent = '移除';
    dismiss.addEventListener('click', () => {
      actions.onDismiss(task);
    });
    taskActions.append(dismiss);
  } else {
    const cancel = document.createElement('button');
    cancel.type = 'button';
    cancel.textContent = '取消';
    cancel.addEventListener('click', () => {
      actions.onCancel(task);
    });
    taskActions.append(cancel);
  }
  if (taskActions.childElementCount > 0) {
    row.append(taskActions);
  }
  return row;
}

export function renderTaskList(
    container: HTMLElement,
    uploadTasks: Map<string, TransferTask>,
    downloadTasks: Map<string, TransferTask>,
    actions: TransferViewActions): void {
  container.replaceChildren();
  const tasks = [...uploadTasks.values(), ...downloadTasks.values()];
  if (tasks.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-note';
    empty.textContent = '暂无传输任务';
    container.append(empty);
    return;
  }
  for (const task of tasks) {
    container.append(renderTask(task, actions));
  }
}
