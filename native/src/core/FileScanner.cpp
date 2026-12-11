#include "iep/core/FileScanner.h"
#include <QByteArray>
#include <QImageReader>
#include <algorithm>
#include <cctype>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif

namespace iep::core {
bool FileScanner::isSupportedImage(const std::filesystem::path& path) {
    static const std::set<std::string> formats = [] {
        std::set<std::string> result;
        for (const QByteArray& format : QImageReader::supportedImageFormats()) {
            result.insert(format.toLower().toStdString());
        }
        return result;
    }();
    std::string extension = path.extension().string();
    if (extension.empty()) return false;
    if (extension.front() == '.') extension.erase(extension.begin());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (formats.contains(extension)) return true;
    if (extension == "jpg" || extension == "jpe" || extension == "jfif") return formats.contains("jpeg");
    if (extension == "tif") return formats.contains("tiff");
    return false;
}

bool FileScanner::isSymlink(const std::filesystem::directory_entry& entry) {
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(entry.path().c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return true;
    }
#endif
    std::error_code error;
    const auto status = entry.symlink_status(error);
    return !error && std::filesystem::is_symlink(status);
}

ScanSummary FileScanner::scan(
    const std::filesystem::path& root,
    const CandidateHandler& handler,
    const std::atomic_bool* cancel
) const {
    ScanSummary summary;
    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(root, error);
#ifdef _WIN32
    const DWORD rootAttributes = GetFileAttributesW(root.c_str());
    const bool rootIsReparsePoint = rootAttributes != INVALID_FILE_ATTRIBUTES &&
        (rootAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    const bool rootIsReparsePoint = std::filesystem::is_symlink(rootStatus);
#endif
    if (error || rootIsReparsePoint || !std::filesystem::is_directory(rootStatus)) {
        summary.fatalError = "The selected root is not an accessible, non-symbolic-link directory.";
        return summary;
    }

    // Honour cancellation even when the selected directory is empty and the iterator
    // would otherwise be equal to end before the traversal loop gets its first turn.
    if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
        summary.cancelled = true;
        return summary;
    }

    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    if (error) {
        summary.fatalError = error.message();
        return summary;
    }

    while (iterator != end) {
        if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
            summary.cancelled = true;
            break;
        }

        const auto entry = *iterator;
        std::error_code statusError;
        if (isSymlink(entry)) {
            iterator.disable_recursion_pending();
        } else if (entry.is_directory(statusError)) {
            if (!statusError) ++summary.directoriesVisited;
            else ++summary.errors;
        } else if (!statusError && entry.is_regular_file(statusError) && !statusError) {
            if (isSupportedImage(entry.path())) {
                ++summary.candidateImages;
                try {
                    if (handler && handler(entry.path())) ++summary.indexedImages;
                    else ++summary.errors;
                } catch (...) {
                    ++summary.errors;
                }
            }
        } else if (statusError) {
            ++summary.errors;
        }

        iterator.increment(error);
        if (error) {
            ++summary.errors;
            error.clear();
        }
    }
    return summary;
}
} // namespace iep::core
