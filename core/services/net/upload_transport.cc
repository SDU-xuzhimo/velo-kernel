// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/net/upload_transport.h"

namespace velo {

FileUploadRequest::FileUploadRequest() = default;
FileUploadRequest::FileUploadRequest(const FileUploadRequest&) = default;
FileUploadRequest& FileUploadRequest::operator=(const FileUploadRequest&) =
    default;
FileUploadRequest::~FileUploadRequest() = default;

}  // namespace velo
