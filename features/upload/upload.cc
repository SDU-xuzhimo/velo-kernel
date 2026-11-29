// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/upload/upload.h"

namespace velo {

std::string UploadKindToString(UploadKind kind) {
  switch (kind) {
    case UploadKind::kImage:
      return "image";
    case UploadKind::kVideo:
      return "video";
    case UploadKind::kFile:
      return "file";
  }
  return "file";
}

UploadKind UploadKindFromString(const std::string& value) {
  if (value == "image") {
    return UploadKind::kImage;
  }
  if (value == "video") {
    return UploadKind::kVideo;
  }
  return UploadKind::kFile;
}

UploadSource::UploadSource() = default;
UploadSource::UploadSource(const UploadSource&) = default;
UploadSource& UploadSource::operator=(const UploadSource&) = default;
UploadSource::~UploadSource() = default;

UploadedFile::UploadedFile() = default;
UploadedFile::UploadedFile(const UploadedFile&) = default;
UploadedFile& UploadedFile::operator=(const UploadedFile&) = default;
UploadedFile::~UploadedFile() = default;

UploadJob::UploadJob() = default;
UploadJob::UploadJob(const UploadJob&) = default;
UploadJob& UploadJob::operator=(const UploadJob&) = default;
UploadJob::~UploadJob() = default;

}  // namespace velo
