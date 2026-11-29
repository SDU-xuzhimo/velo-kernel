// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_UPLOAD_UPLOAD_STORE_H_
#define VELO_FEATURES_UPLOAD_UPLOAD_STORE_H_

#include <cstdint>
#include <vector>

#include "base/functional/callback.h"
#include "velo/features/upload/upload.h"

namespace velo {

// 上传任务持久化接口。回调回到调用方 Sequence。
class UploadStore {
 public:
  using BoolCallback = base::OnceCallback<void(bool)>;
  using JobsCallback = base::OnceCallback<void(std::vector<UploadJob>)>;

  virtual ~UploadStore() = default;

  virtual void Initialize(BoolCallback callback) = 0;
  virtual void SaveJob(UploadJob job) = 0;
  virtual void DeleteJob(int64_t job_id) = 0;
  virtual void LoadPending(JobsCallback callback) = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_UPLOAD_UPLOAD_STORE_H_
