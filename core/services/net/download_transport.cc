// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/net/download_transport.h"

namespace velo {

FileDownloadRequest::FileDownloadRequest() = default;
FileDownloadRequest::FileDownloadRequest(const FileDownloadRequest&) = default;
FileDownloadRequest& FileDownloadRequest::operator=(
    const FileDownloadRequest&) = default;
FileDownloadRequest::~FileDownloadRequest() = default;

}  // namespace velo
