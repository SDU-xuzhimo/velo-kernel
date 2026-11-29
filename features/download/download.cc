// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/download/download.h"

namespace velo {

DownloadRequest::DownloadRequest() = default;
DownloadRequest::DownloadRequest(const DownloadRequest&) = default;
DownloadRequest& DownloadRequest::operator=(const DownloadRequest&) = default;
DownloadRequest::~DownloadRequest() = default;

DownloadedFile::DownloadedFile() = default;
DownloadedFile::DownloadedFile(const DownloadedFile&) = default;
DownloadedFile& DownloadedFile::operator=(const DownloadedFile&) = default;
DownloadedFile::~DownloadedFile() = default;

DownloadJob::DownloadJob() = default;
DownloadJob::DownloadJob(const DownloadJob&) = default;
DownloadJob& DownloadJob::operator=(const DownloadJob&) = default;
DownloadJob::~DownloadJob() = default;

}  // namespace velo
