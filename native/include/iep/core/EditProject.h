#pragma once
#include "iep/core/PreviewAdjustments.h"
#include <QString>
#include <atomic>
#include <filesystem>

namespace iep::core {
struct EditProject {
    std::filesystem::path source;
    PreviewAdjustments settings;
    int page{0};
};
// A project travels in the same directory as its source.
QString saveEditProject(const QString& file, const EditProject& project);
QString loadEditProject(const QString& file, EditProject& project);
QString exportFullPng(const EditProject& project, const QString& output,
                      const std::string& expectedKey, const std::atomic_bool& cancel);
}
